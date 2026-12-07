#include "pico_reader_image_cache.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "read_pico_sd.h"
#else
#include "zlib.h"
#endif

#ifndef PICO_READER_IMAGE_DIR
#define PICO_READER_IMAGE_DIR "/sdcard/.kiikoread/inline"
#endif

enum { CACHE_SLOTS = 64, CACHE_WIDTH = 684, CACHE_HEIGHT = 1216, WRITE_CHUNK = 16 * 1024 };
#define IMAGE_MAGIC UINT32_C(0x3149524b)

typedef struct {
    uint64_t key;
    uint32_t magic, checksum;
    uint16_t width, height;
    uint32_t bytes;
} image_header_t;

// The ESP ROM routine uses the same reflected CRC-32 and incremental seed as zlib.
static uint32_t image_crc(uint32_t seed, const uint8_t *data, uint32_t length) {
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(seed, data, length);
#else
    return (uint32_t)crc32(seed, data, length);
#endif
}

static uint32_t image_checksum(const image_header_t *header) {
    uint32_t crc = image_crc(0, (const uint8_t *)header, offsetof(image_header_t, checksum));
    return image_crc(crc, (const uint8_t *)&header->width,
                           sizeof(*header) - offsetof(image_header_t, width));
}

static struct {
    FILE *file;
    char temp[sizeof(PICO_READER_IMAGE_DIR) + 15];
    char path[sizeof(PICO_READER_IMAGE_DIR) + 15];
    image_header_t header;
    size_t offset;
    uint32_t mount;
} s_write;

static bool cache_mount(uint32_t *mount) {
#ifdef ESP_PLATFORM
    uint32_t media;
    return read_pico_sd_cover_identity(&media, mount);
#else
    *mount = 1;
    return true;
#endif
}

static uint64_t hash_piece(uint64_t hash, const void *data, size_t bytes) {
    const uint8_t *p = data;
    for (size_t i = 0; i < bytes; ++i) hash = (hash ^ p[i]) * UINT64_C(1099511628211);
    return hash;
}

uint64_t pico_reader_image_key(const char *book, uint32_t size, int64_t modified,
                               size_t chapter, const char *source, int width, int height) {
    if (!book || strncmp(book, "/sdcard/", 8) || !source || !*source ||
        width <= 0 || height <= 0 || width > CACHE_WIDTH || height > CACHE_HEIGHT) return 0;
    uint64_t hash = hash_piece(UINT64_C(14695981039346656037), book, strlen(book) + 1);
    hash = hash_piece(hash, &size, sizeof(size));
    hash = hash_piece(hash, &modified, sizeof(modified));
    hash = hash_piece(hash, &chapter, sizeof(chapter));
    hash = hash_piece(hash, source, strlen(source) + 1);
    hash = hash_piece(hash, &width, sizeof(width));
    return hash_piece(hash, &height, sizeof(height));
}

static void cache_path(char *path, size_t capacity, uint64_t key, const char *ext) {
    snprintf(path, capacity, PICO_READER_IMAGE_DIR "/i-%02x.%s", (unsigned)(key % CACHE_SLOTS), ext);
}

uint8_t *pico_reader_image_read(uint64_t key, int max_width, int max_height, size_t max_bytes,
                               int *width, int *height) {
    uint32_t mount;
    if (!key || !cache_mount(&mount)) return NULL;
    char path[sizeof(PICO_READER_IMAGE_DIR) + 15];
    cache_path(path, sizeof(path), key, "bin");
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    image_header_t header;
    uint8_t *pixels = NULL;
    if (fread(&header, 1, sizeof(header), file) == sizeof(header) &&
        header.magic == IMAGE_MAGIC && header.key == key && header.width && header.height &&
        header.width <= max_width && header.height <= max_height &&
        header.width <= CACHE_WIDTH && header.height <= CACHE_HEIGHT &&
        header.bytes == (size_t)header.width * header.height && header.bytes <= max_bytes) {
#ifdef ESP_PLATFORM
        const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
        if (heap_caps_get_free_size(caps) >= 1024u * 1024u + header.bytes)
            pixels = heap_caps_malloc(header.bytes, caps);
#else
        pixels = malloc(header.bytes);
#endif
        uint32_t current_mount;
        if (pixels && (fread(pixels, 1, header.bytes, file) != header.bytes ||
            fgetc(file) != EOF || ferror(file) ||
            image_crc(image_checksum(&header), pixels, header.bytes) != header.checksum ||
            !cache_mount(&current_mount) || current_mount != mount)) {
            free(pixels);
            pixels = NULL;
        }
    }
    fclose(file);
    if (pixels) {
        *width = header.width;
        *height = header.height;
    }
    return pixels;
}

void pico_reader_image_save_cancel(void) {
    if (s_write.file) {
        fclose(s_write.file);
        uint32_t mount;
        if (cache_mount(&mount) && mount == s_write.mount) remove(s_write.temp);
    }
    memset(&s_write, 0, sizeof(s_write));
}

bool pico_reader_image_save_step(uint64_t key, const uint8_t *pixels, int width, int height) {
    uint32_t mount;
    if (!key || !pixels || width <= 0 || height <= 0 ||
        width > CACHE_WIDTH || height > CACHE_HEIGHT || !cache_mount(&mount)) {
        pico_reader_image_save_cancel();
        return false;
    }
    if (s_write.file && s_write.mount != mount) {
        pico_reader_image_save_cancel();
        return false;
    }
    if (s_write.file && s_write.header.key != key) pico_reader_image_save_cancel();
    if (!s_write.file) {
#ifdef ESP_PLATFORM
        (void)mkdir("/sdcard/.kiikoread", 0755);
#endif
        (void)mkdir(PICO_READER_IMAGE_DIR, 0755);
        cache_path(s_write.path, sizeof(s_write.path), key, "bin");
        cache_path(s_write.temp, sizeof(s_write.temp), key, "tmp");
        s_write.file = fopen(s_write.temp, "wb");
        if (!s_write.file) return false;
        s_write.mount = mount;
        s_write.header = (image_header_t){.key = key, .magic = IMAGE_MAGIC,
            .width = (uint16_t)width, .height = (uint16_t)height, .bytes = (uint32_t)(width * height)};
        s_write.header.checksum = image_checksum(&s_write.header);
        if (fwrite(&s_write.header, 1, sizeof(s_write.header), s_write.file) != sizeof(s_write.header)) {
            pico_reader_image_save_cancel();
            return false;
        }
    }
    size_t chunk = s_write.header.bytes - s_write.offset;
    if (chunk > WRITE_CHUNK) chunk = WRITE_CHUNK;
    const uint8_t *data = pixels + s_write.offset;
    if (fwrite(data, 1, chunk, s_write.file) != chunk) {
        pico_reader_image_save_cancel();
        return false;
    }
    s_write.header.checksum = image_crc(s_write.header.checksum, data, chunk);
    s_write.offset += chunk;
    if (s_write.offset < s_write.header.bytes) return true;

    bool ok = fseek(s_write.file, 0, SEEK_SET) == 0 &&
              fwrite(&s_write.header, 1, sizeof(s_write.header), s_write.file) == sizeof(s_write.header);
    ok = fclose(s_write.file) == 0 && ok;
    s_write.file = NULL;
    uint32_t current_mount;
    if (cache_mount(&current_mount) && current_mount == mount) {
        if (ok && rename(s_write.temp, s_write.path) != 0) {
            // FAT 的 rename 可能不覆盖；只替换可再生的同槽缓存。
            // FAT may refuse replacement; only a regenerable entry in this slot may be retired.
            ok = errno == EEXIST && remove(s_write.path) == 0 &&
                 rename(s_write.temp, s_write.path) == 0;
        }
        if (!ok) remove(s_write.temp);
    }
    memset(&s_write, 0, sizeof(s_write));
    return false;
}
