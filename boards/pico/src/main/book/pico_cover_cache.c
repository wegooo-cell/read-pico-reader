/* SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0 */
#include "pico_cover_cache.h"

#include <stdlib.h>
#include <string.h>

#include "book_cover.h"
#include "book_store.h"
#include "book_weread_cover.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "ota_online.h"
#include "read_pico_sd.h"

// 单本记录仍占六扇区，沿用旧记录位置并启用其后的空槽。
// Keep the six-sector record format and enable the spare slots after the existing records.
enum { PARTITION_BYTES = 0x2ee000, SLOT_BYTES = 6 * 4096,
       SLOTS = PARTITION_BYTES / SLOT_BYTES, RESERVED_HOME = 5 };
enum { CACHE_SUBTYPE = 0x40, CACHE_MAGIC = 0x3143564b };
typedef struct {
    uint64_t path_hash, art_stamp;
    int64_t size, modified;
    uint32_t media, sequence, pixels_crc;
    uint16_t width, height;
    uint32_t magic, home, header_crc;
} cover_record_t;
typedef struct {
    cover_record_t record;
    uint32_t used, mount, store, artwork;
    bool checked;
} cover_slot_t;

static const esp_partition_t *s_partition;
static bool s_partition_checked, s_index_ready;
static EXT_RAM_BSS_ATTR cover_slot_t s_slots[SLOTS];
static uint32_t s_sequence;
// The five most recently used Home slots are protected from shelf eviction.
static uint8_t s_home[RESERVED_HOME];
static struct {
    cover_record_t record;
    uint8_t *data;
    size_t bytes;
    unsigned slot, mount, store, artwork;
    bool home, card;
} s_pending;

static uint64_t path_hash(const char *path) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    return hash;
}

bool pico_cover_cache_available(void) {
    if (!s_partition_checked) {
        const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                               CACHE_SUBTYPE, "cover_cache");
        if (part && part->address == 0xd12000 && part->size == PARTITION_BYTES &&
            !part->encrypted && !part->readonly) s_partition = part;
        s_partition_checked = true;
    }
    return s_partition != NULL;
}

bool pico_cover_cache_can_fill(void) {
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    return heap_caps_get_free_size(internal) >= 48 * 1024u &&
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) >= 16 * 1024u &&
        heap_caps_get_free_size(psram) >= 1536 * 1024u + BOOK_COVER_W * BOOK_COVER_H;
}

static bool index_ready(void) {
    if (s_index_ready) return true;
    if (!pico_cover_cache_available() || !pico_online_display_begin()) return false;
    for (unsigned i = 0; i < SLOTS; ++i) {
        cover_record_t *record = &s_slots[i].record;
        if (esp_partition_read(s_partition, i * SLOT_BYTES, record, sizeof(*record)) != ESP_OK ||
            record->magic != CACHE_MAGIC || !record->sequence || record->size < 0 ||
            !record->width || record->width > BOOK_COVER_W ||
            !record->height || record->height > BOOK_COVER_H ||
            record->header_crc != esp_rom_crc32_le(0, (const uint8_t *)record,
                                                   offsetof(cover_record_t, header_crc))) {
            record->sequence = 0;
            continue;
        }
        s_slots[i].used = record->sequence;
        if (record->sequence > s_sequence) s_sequence = record->sequence;
        if (record->home) {
            for (unsigned j = 0; j < RESERVED_HOME; ++j) {
                if (s_home[j] && s_slots[s_home[j] - 1].used > record->sequence) continue;
                for (unsigned k = RESERVED_HOME - 1; k > j; --k) s_home[k] = s_home[k - 1];
                s_home[j] = i + 1;
                break;
            }
        }
    }
    pico_online_display_end(true);
    s_index_ready = true;
    return true;
}

static bool location(const char *path, uint32_t *media, uint32_t *mount) {
    if (!strncmp(path, "/sdcard/", 8)) return read_pico_sd_cover_identity(media, mount);
    *media = *mount = 0;
    return !strncmp(path, "/flash/", 7);
}

static void touch(unsigned slot, bool home) {
    s_slots[slot].used = ++s_sequence;
    if (!home) return;
    unsigned i = 0;
    while (i + 1 < RESERVED_HOME && s_home[i] && s_home[i] != slot + 1) ++i;
    while (i > 0) { s_home[i] = s_home[i - 1]; --i; }
    s_home[0] = slot + 1;
}

bool pico_cover_cache_read(const char *path, bool home, uint8_t *gray,
                           unsigned *width, unsigned *height, struct stat *source) {
    uint32_t media, mount;
    if (!location(path, &media, &mount) || !index_ready()) return false;
    const uint64_t hash = path_hash(path);
    for (unsigned i = 0; i < SLOTS; ++i) {
        cover_slot_t *slot = &s_slots[i];
        cover_record_t *record = &slot->record;
        if (!record->sequence || record->media != media || record->path_hash != hash) continue;
        const unsigned store = book_store_revision();
        const unsigned artwork = book_weread_cover_revision();
        if (!slot->checked || mount != slot->mount || store != slot->store || artwork != slot->artwork) {
            struct stat current;
            if (stat(path, &current) || !S_ISREG(current.st_mode) || current.st_size != record->size ||
                current.st_mtime != record->modified || book_weread_cover_stamp(path) != record->art_stamp)
                return false;
            slot->checked = true;
            slot->mount = mount;
            slot->store = store;
            slot->artwork = artwork;
        }
        const size_t pixels = (size_t)record->width * record->height;
        const size_t packed = (pixels + 1) / 2;
        if (!pico_online_display_begin()) return false;
        const esp_err_t error = esp_partition_read(s_partition, i * SLOT_BYTES + sizeof(*record), gray, packed);
        pico_online_display_end(true);
        if (error != ESP_OK || esp_rom_crc32_le(0, gray, packed) != record->pixels_crc) {
            record->sequence = 0;
            return false;
        }
        for (size_t n = pixels; n > 0; --n) {
            const size_t p = n - 1;
            gray[p] = ((gray[p / 2] >> (4 * (p % 2))) & 15) * 17;
        }
        *width = record->width;
        *height = record->height;
        source->st_size = record->size;
        source->st_mtime = record->modified;
        touch(i, home);
        return true;
    }
    return false;
}

static unsigned replacement(uint64_t hash, uint32_t media) {
    unsigned oldest = SLOTS, empty = SLOTS;
    for (unsigned i = 0; i < SLOTS; ++i) {
        const cover_slot_t *slot = &s_slots[i];
        if (!slot->record.sequence) { if (empty == SLOTS) empty = i; continue; }
        if (slot->record.path_hash == hash && slot->record.media == media) return i;
        bool protected = false;
        for (unsigned j = 0; j < RESERVED_HOME; ++j) protected |= s_home[j] == i + 1;
        if (!protected && (oldest == SLOTS || slot->used < s_slots[oldest].used)) oldest = i;
    }
    return empty != SLOTS ? empty : oldest;
}

void pico_cover_cache_stage(const char *path, bool home, const struct stat *source,
                            const uint8_t *gray, unsigned width, unsigned height, uint64_t art_stamp) {
    uint32_t media, mount;
    if (s_pending.data || !width || width > BOOK_COVER_W || !height || height > BOOK_COVER_H ||
        !location(path, &media, &mount) || !pico_cover_cache_can_fill() || !index_ready()) return;
    const uint64_t hash = path_hash(path);
    const unsigned i = replacement(hash, media);
    if (i == SLOTS) return;
    const size_t pixels = (size_t)width * height;
    const size_t packed = (pixels + 1) / 2;
    uint8_t *data = heap_caps_malloc(packed, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data) return;
    for (size_t p = 0; p < pixels; p += 2) {
        const unsigned low = (gray[p] + 8) / 17;
        const unsigned high = p + 1 < pixels ? (gray[p + 1] + 8) / 17 : 0;
        data[p / 2] = low | (high << 4);
    }
    cover_record_t record = {
        .path_hash = hash, .art_stamp = art_stamp, .media = media,
        .size = source->st_size, .modified = source->st_mtime, .sequence = ++s_sequence,
        .pixels_crc = esp_rom_crc32_le(0, data, packed), .width = width, .height = height,
        .magic = CACHE_MAGIC, .home = home,
    };
    record.header_crc = esp_rom_crc32_le(0, (const uint8_t *)&record, offsetof(cover_record_t, header_crc));
    s_pending.record = record;
    s_pending.data = data;
    s_pending.bytes = packed;
    s_pending.slot = i;
    s_pending.home = home;
    s_pending.card = !strncmp(path, "/sdcard/", 8);
    s_pending.mount = mount;
    s_pending.store = book_store_revision();
    s_pending.artwork = book_weread_cover_revision();
}

void pico_cover_cache_flush(bool keep) {
    if (!s_pending.data) return;
    uint32_t media = 0, mount = 0;
    const bool same_media = !s_pending.card || (read_pico_sd_cover_identity(&media, &mount) &&
        media == s_pending.record.media && mount == s_pending.mount);
    if (keep && same_media && s_pending.store == book_store_revision() &&
        s_pending.artwork == book_weread_cover_revision() && pico_cover_cache_can_fill() &&
        pico_online_display_begin()) {
        const unsigned i = s_pending.slot;
        const cover_record_t *record = &s_pending.record;
        const size_t offset = i * SLOT_BYTES;
        s_slots[i].record.sequence = 0;
        // Commit the header last. An interrupted write leaves only an expendable cache miss.
        const bool written = esp_partition_erase_range(s_partition, offset, SLOT_BYTES) == ESP_OK &&
            esp_partition_write(s_partition, offset + sizeof(*record), s_pending.data, s_pending.bytes) == ESP_OK &&
            esp_partition_write(s_partition, offset, record, sizeof(*record)) == ESP_OK;
        pico_online_display_end(true);
        if (written) {
            s_slots[i] = (cover_slot_t){.record = *record, .checked = true, .mount = mount,
                                      .store = s_pending.store, .artwork = s_pending.artwork};
            touch(i, s_pending.home);
        }
    }
    free(s_pending.data);
    s_pending.data = NULL;
}
