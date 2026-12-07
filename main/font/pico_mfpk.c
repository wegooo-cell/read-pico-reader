/* SPDX-License-Identifier: Apache-2.0 */
#include "pico_mfpk.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "zlib.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "psa/crypto.h"
#else
#include "sha256.h"
#endif

enum {
    PACK_HEADER = 80, PACK_INDEX_BYTES = 24, PACK_BLOCK = 16384, PACK_SLOTS = 3,
    PACK_MAX_IMAGE = 12 * 1024 * 1024, PACK_MAX_SOURCE = 32 * 1024 * 1024,
    PACK_MAX_TABLES = 32
};
enum {
    PACK_READ_DONE = 12,
    PACK_WRITE_DONE = 72,
    PACK_SYNC_DONE = 80,
    PACK_VERIFY_DONE = 88,
};
static const uint8_t encoding[4] = {'K', 'R', 'P', '1'};
static const char *const outline_tables[] = {"cmap", "head", "hhea", "hmtx", "loca", "maxp", "glyf", "fvar", "gvar"};

typedef struct {
    uint32_t unpacked_offset, data_offset, unpacked_size, data_size, data_crc, raw_crc;
} pack_index_t;
typedef struct {
    uint8_t *bytes;
    uint32_t index, age;
} unpacked_block_t;

struct pico_mfpk {
    int fd;
    uint32_t length, count, clock;
    uint8_t sha[32];
    pack_index_t *index;
    uint8_t *input;
    unpacked_block_t blocks[PACK_SLOTS];
};

#ifdef ESP_PLATFORM
typedef psa_hash_operation_t pack_hash_t;
static bool pack_hash_init(pack_hash_t *hash) {
    *hash = (psa_hash_operation_t)PSA_HASH_OPERATION_INIT;
    return psa_crypto_init() == PSA_SUCCESS && psa_hash_setup(hash, PSA_ALG_SHA_256) == PSA_SUCCESS;
}
static bool pack_hash_update(pack_hash_t *hash, const uint8_t *bytes, size_t n) {
    return psa_hash_update(hash, bytes, n) == PSA_SUCCESS;
}
static bool pack_hash_finish(pack_hash_t *hash, uint8_t sha[32]) {
    size_t n = 0;
    return psa_hash_finish(hash, sha, 32, &n) == PSA_SUCCESS && n == 32;
}
static void pack_hash_close(pack_hash_t *hash) { psa_hash_abort(hash); }
static void *pack_alloc(size_t size) { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
#else
typedef SHA256_CTX pack_hash_t;
static bool pack_hash_init(pack_hash_t *hash) { sha256_init(hash); return true; }
static bool pack_hash_update(pack_hash_t *hash, const uint8_t *bytes, size_t n) {
    sha256_update(hash, bytes, n); return true;
}
static bool pack_hash_finish(pack_hash_t *hash, uint8_t sha[32]) { sha256_final(hash, sha); return true; }
static void pack_hash_close(pack_hash_t *hash) { (void)hash; }
static void *pack_alloc(size_t size) { return malloc(size); }
#endif

static uint16_t big16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t big32(const uint8_t *p) {
    return (uint32_t)big16(p) << 16 | big16(p + 2);
}
static void put_big16(uint8_t *p, uint16_t x) { p[0] = x >> 8; p[1] = x; }
static void put_big32(uint8_t *p, uint32_t x) { put_big16(p, x >> 16); put_big16(p + 2, x); }
static uint32_t little32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put_little32(uint8_t *p, uint32_t x) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(x >> (8 * i));
}
static uint32_t crc_bytes(const void *p, size_t len) { return (uint32_t)crc32(0, p, (uInt)len); }

static bool read_exact(int fd, uint32_t offset, void *out, size_t length) {
    uint8_t *dest = out;
    if (lseek(fd, (off_t)offset, SEEK_SET) != (off_t)offset) return false;
    while (length) {
        const ssize_t n = read(fd, dest, length);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        dest += n;
        length -= (size_t)n;
    }
    return true;
}

static bool write_exact(int fd, const void *data, size_t length) {
    const uint8_t *source = data;
    while (length) {
        const ssize_t n = write(fd, source, length);
        if (n < 0 && errno == EINTR) continue;
        if (n == 0) errno = ENOSPC;
        if (n <= 0) return false;
        source += n;
        length -= (size_t)n;
    }
    return true;
}

static esp_err_t write_failure(void) {
    return errno == ENOSPC ? PICO_MFPK_ERR_NO_SPACE : ESP_FAIL;
}

static void index_write(uint8_t out[PACK_INDEX_BYTES], const pack_index_t *item) {
    put_little32(out, item->unpacked_offset);
    put_little32(out + 4, item->data_offset);
    put_little32(out + 8, item->unpacked_size);
    put_little32(out + 12, item->data_size);
    put_little32(out + 16, item->data_crc);
    put_little32(out + 20, item->raw_crc);
}
static pack_index_t index_read(const uint8_t *in) {
    return (pack_index_t){little32(in), little32(in + 4), little32(in + 8),
                          little32(in + 12), little32(in + 16), little32(in + 20)};
}

bool pico_mfpk_name(const char *name) {
    const size_t n = name ? strlen(name) : 0;
    return n > 5 && !strcasecmp(name + n - 5, ".mfpk");
}

void pico_mfpk_release_blocks(pico_mfpk_t *pack) {
    if (!pack) return;
    for (unsigned i = 0; i < PACK_SLOTS; ++i) {
        free(pack->blocks[i].bytes);
        pack->blocks[i] = (unpacked_block_t){0};
    }
    free(pack->input);
    pack->input = NULL;
    pack->clock = 0;
}
void pico_mfpk_close(pico_mfpk_t *pack) {
    if (!pack) return;
    pico_mfpk_release_blocks(pack);
    free(pack->index);
    free(pack);
}

static void conversion_yield(uint32_t block) {
#ifdef ESP_PLATFORM
    if ((block & 7u) == 7u) vTaskDelay(1);
#else
    (void)block;
#endif
}

static voidpf zlib_alloc(voidpf opaque, uInt count, uInt size) {
    (void)opaque;
    return pack_alloc((size_t)count * size);
}

static void zlib_free(voidpf opaque, voidpf address) {
    (void)opaque;
    free(address);
}

static void report_progress(pico_mfpk_progress_fn progress, unsigned start, unsigned end,
                            uint32_t done, uint32_t total) {
    if (progress) progress(start + (end - start) * done / total);
}

static bool check_body(int fd, uint32_t first, uint32_t total, uint32_t expected,
                       pico_mfpk_progress_fn progress) {
    uint8_t *buffer = pack_alloc(PACK_BLOCK);
    if (!buffer) return false;
    uLong sum = crc32(0, NULL, 0);
    bool ok = true;
    uint32_t block = 0;
    const uint32_t start = first;
    while (first < total) {
        const uint32_t count = total - first < PACK_BLOCK ? total - first : PACK_BLOCK;
        if (!read_exact(fd, first, buffer, count)) { ok = false; break; }
        sum = crc32(sum, buffer, count);
        first += count;
        if (first < total) report_progress(progress, PACK_SYNC_DONE, PACK_VERIFY_DONE, first - start, total - start);
        conversion_yield(block++);
    }
    free(buffer);
    return ok && (uint32_t)sum == expected;
}

static esp_err_t open_pack(int fd, bool verify_body, pico_mfpk_t **out, pico_mfpk_progress_fn progress) {
    *out = NULL;
    struct stat st;
    uint8_t header[PACK_HEADER];
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < PACK_HEADER ||
        st.st_size > PACK_MAX_IMAGE || !read_exact(fd, 0, header, sizeof(header))) return ESP_ERR_INVALID_SIZE;
    // MFPK v2 common envelope. KRP1 describes the KiikoRead virtual-SFNT block profile.
    if (memcmp(header, "MFPK\x02\x00\x50\x00", 8) || memcmp(header + 72, encoding, sizeof(encoding)) ||
        little32(header + 48) != PACK_HEADER) return ESP_ERR_NOT_SUPPORTED;
    if (little32(header + 64) != crc_bytes(header, 64)) return ESP_ERR_INVALID_CRC;
    const uint32_t length = little32(header + 12), count = little32(header + 52);
    const uint32_t data_start = little32(header + 56), total = little32(header + 60);
    if (length < 524 || length > PACK_MAX_SOURCE || count != (length + PACK_BLOCK - 1) / PACK_BLOCK ||
        !count || data_start != PACK_HEADER + count * PACK_INDEX_BYTES ||
        total != (uint32_t)st.st_size || total <= data_start) return ESP_ERR_INVALID_SIZE;

    pico_mfpk_t *pack = calloc(1, sizeof(*pack));
    if (!pack) return ESP_ERR_NO_MEM;
    const size_t bytes = count * sizeof(pack_index_t);
    pack->index = pack_alloc(bytes);
    uint8_t *wire = pack_alloc(count * PACK_INDEX_BYTES);
    if (!pack->index || !wire) { free(wire); pico_mfpk_close(pack); return ESP_ERR_NO_MEM; }
    esp_err_t result = ESP_ERR_INVALID_CRC;
    if (!read_exact(fd, PACK_HEADER, wire, count * PACK_INDEX_BYTES) ||
        little32(header + 76) != crc_bytes(wire, count * PACK_INDEX_BYTES)) goto failed;
    uint32_t at = data_start;
    for (uint32_t i = 0; i < count; ++i) {
        const pack_index_t item = index_read(wire + i * PACK_INDEX_BYTES);
        const uint32_t logical = i * PACK_BLOCK;
        const uint32_t size = length - logical < PACK_BLOCK ? length - logical : PACK_BLOCK;
        if (item.unpacked_offset != logical || item.unpacked_size != size || item.data_offset != at ||
            !item.data_size || item.data_size > size || item.data_size > total - at) {
            result = ESP_ERR_INVALID_SIZE;
            goto failed;
        }
        pack->index[i] = item;
        at += item.data_size;
    }
    if (total != at || (verify_body && !check_body(fd, PACK_HEADER, total, little32(header + 68), progress))) goto failed;
    pack->fd = fd;
    pack->length = length;
    pack->count = count;
    memcpy(pack->sha, header + 16, sizeof(pack->sha));
    *out = pack;
    free(wire);
    return ESP_OK;
failed:
    free(wire);
    pico_mfpk_close(pack);
    return result;
}

esp_err_t pico_mfpk_open(int fd, bool verify_body, pico_mfpk_t **out) {
    return open_pack(fd, verify_body, out, NULL);
}

static const uint8_t *unpack(pico_mfpk_t *pack, uint32_t block) {
    unpacked_block_t *chosen = &pack->blocks[0];
    for (unsigned i = 0; i < PACK_SLOTS; ++i) {
        unpacked_block_t *slot = &pack->blocks[i];
        if (slot->age && slot->index == block) {
            slot->age = ++pack->clock;
            return slot->bytes;
        }
        if (slot->age < chosen->age) chosen = slot;
    }
    const pack_index_t *item = &pack->index[block];
    if (!chosen->bytes) chosen->bytes = pack_alloc(PACK_BLOCK);
    if (!chosen->bytes) return NULL;
    chosen->age = 0;
    if (item->data_size == item->unpacked_size) {
        if (!read_exact(pack->fd, item->data_offset, chosen->bytes, item->data_size) ||
            crc_bytes(chosen->bytes, item->data_size) != item->data_crc) return NULL;
    } else {
        if (!pack->input) pack->input = pack_alloc(PACK_BLOCK);
        if (!pack->input || !read_exact(pack->fd, item->data_offset, pack->input, item->data_size) ||
            crc_bytes(pack->input, item->data_size) != item->data_crc) return NULL;
        z_stream stream = {
            .zalloc = zlib_alloc, .zfree = zlib_free,
            .next_in = pack->input, .avail_in = item->data_size,
            .next_out = chosen->bytes, .avail_out = item->unpacked_size,
        };
        if (inflateInit(&stream) != Z_OK) return NULL;
        const int status = inflate(&stream, Z_FINISH);
        const bool exact = stream.total_out == item->unpacked_size && stream.avail_in == 0;
        inflateEnd(&stream);
        if (status != Z_STREAM_END || !exact) return NULL;
    }
    if (crc_bytes(chosen->bytes, item->unpacked_size) != item->raw_crc) return NULL;
    chosen->index = block;
    chosen->age = ++pack->clock;
    return chosen->bytes;
}

bool pico_mfpk_read(pico_mfpk_t *pack, uint32_t offset, void *data, size_t length) {
    if (!pack || offset > pack->length || length > pack->length - offset) return false;
    uint8_t *out = data;
    while (length) {
        const uint32_t block = offset / PACK_BLOCK;
        const uint32_t skip = offset % PACK_BLOCK;
        size_t count = pack->index[block].unpacked_size - skip;
        if (count > length) count = length;
        const uint8_t *bytes = unpack(pack, block);
        if (!bytes) return false;
        memcpy(out, bytes + skip, count);
        out += count;
        length -= count;
        offset += (uint32_t)count;
    }
    return true;
}

uint32_t pico_mfpk_length(const pico_mfpk_t *pack) { return pack->length; }
const uint8_t *pico_mfpk_sha(const pico_mfpk_t *pack) { return pack->sha; }

typedef struct {
    const char *tag;
    uint32_t source, dest, length;
} font_table_t;
typedef struct {
    uint8_t sfnt[12 + 16 * sizeof(outline_tables) / sizeof(outline_tables[0])];
    font_table_t tables[sizeof(outline_tables) / sizeof(outline_tables[0])];
    unsigned count;
    uint32_t length;
} font_plan_t;

static bool plan_font(int fd, uint32_t source_size, font_plan_t *plan) {
    uint8_t sfnt[12 + PACK_MAX_TABLES * 16] = {0};
    if (!read_exact(fd, 0, sfnt, 12) ||
        (big32(sfnt) != 0x10000 && memcmp(sfnt, "true", 4))) return false;
    const unsigned count = big16(sfnt + 4);
    if (!count || count > PACK_MAX_TABLES || !read_exact(fd, 12, sfnt + 12, count * 16)) return false;
    for (unsigned i = 0; i < sizeof(outline_tables) / sizeof(outline_tables[0]); ++i) {
        const char *tag = outline_tables[i];
        font_table_t table = {.tag = tag};
        for (unsigned j = 0; j < count; ++j) {
            const uint8_t *entry = sfnt + 12 + 16 * j;
            if (memcmp(entry, tag, 4)) continue;
            table.source = big32(entry + 8);
            table.length = big32(entry + 12);
            if (table.source > source_size || table.length > source_size - table.source) return false;
            break;
        }
        if (!table.length && i < 7) return false;
        if (table.length) plan->tables[plan->count++] = table;
    }

    uint8_t head[54], maxp[6], hhea[36];
    if (plan->tables[1].length < sizeof(head) || plan->tables[5].length < sizeof(maxp) ||
        plan->tables[2].length < sizeof(hhea) ||
        !read_exact(fd, plan->tables[1].source, head, sizeof(head)) ||
        !read_exact(fd, plan->tables[5].source, maxp, sizeof(maxp)) ||
        !read_exact(fd, plan->tables[2].source, hhea, sizeof(hhea))) return false;
    const uint32_t glyphs = big16(maxp + 4), metrics = big16(hhea + 34);
    const uint16_t loca_kind = big16(head + 50);
    if (!glyphs || !metrics || metrics > glyphs || loca_kind > 1 || big32(head + 12) != 0x5f0f3cf5 ||
        plan->tables[3].length < metrics * 4 + (glyphs - metrics) * 2 ||
        plan->tables[4].length < (glyphs + 1) * (loca_kind ? 4 : 2)) return false;

    put_big32(plan->sfnt, 0x10000);
    put_big16(plan->sfnt + 4, plan->count);
    put_big16(plan->sfnt + 6, 16u * (plan->count >= 8 ? 8 : 4));
    put_big16(plan->sfnt + 8, plan->count >= 8 ? 3 : 2);
    put_big16(plan->sfnt + 10, 16u * (plan->count - (plan->count >= 8 ? 8 : 4)));
    plan->length = 12 + plan->count * 16;
    for (unsigned i = 0; i < plan->count; ++i) {
        font_table_t *table = &plan->tables[i];
        table->dest = plan->length;
        const uint32_t padded = (table->length + 3u) & ~3u;
        if (padded > PACK_MAX_SOURCE - plan->length) return false;
        plan->length += padded;
        uint8_t *entry = plan->sfnt + 12 + 16 * i;
        memcpy(entry, table->tag, 4);
        put_big32(entry + 8, table->dest);
        put_big32(entry + 12, table->length);
    }
    if (plan->length < 524) plan->length = 524;
    return true;
}

static bool read_virtual(int fd, const font_plan_t *plan, uint32_t offset, uint8_t *data, uint32_t length) {
    const uint32_t last = offset + length;
    const uint32_t head = 12 + plan->count * 16;
    memset(data, 0, length);
    if (offset < head) memcpy(data, plan->sfnt + offset, (last < head ? last : head) - offset);
    for (unsigned i = 0; i < plan->count; ++i) {
        const font_table_t *table = &plan->tables[i];
        const uint32_t end = table->dest + table->length;
        const uint32_t left = offset > table->dest ? offset : table->dest;
        const uint32_t right = last < end ? last : end;
        if (left < right && !read_exact(fd, table->source + left - table->dest,
                                        data + left - offset, right - left)) return false;
    }
    return true;
}

static bool hash_source(int fd, uint32_t length, uint8_t *buffer, uint8_t sha[32],
                        pico_mfpk_progress_fn progress) {
    pack_hash_t hash;
    if (!pack_hash_init(&hash)) return false;
    bool ok = true;
    for (uint32_t offset = 0, block = 0; offset < length; ++block) {
        const uint32_t count = length - offset < PACK_BLOCK ? length - offset : PACK_BLOCK;
        if (!read_exact(fd, offset, buffer, count) || !pack_hash_update(&hash, buffer, count)) {
            ok = false;
            break;
        }
        offset += count;
        report_progress(progress, 0, PACK_READ_DONE, offset, length);
        conversion_yield(block);
    }
    if (ok) ok = pack_hash_finish(&hash, sha);
    pack_hash_close(&hash);
    return ok;
}

bool pico_mfpk_matches_source(const char *installed, const char *source) {
    int old = open(installed, O_RDONLY);
    if (old < 0) return false;
    pico_mfpk_t *pack = NULL;
    bool match = false;
    if (pico_mfpk_open(old, false, &pack) == ESP_OK) {
        int input = open(source, O_RDONLY);
        if (input >= 0) {
            struct stat st;
            uint8_t magic[4];
            if (!fstat(input, &st) && S_ISREG(st.st_mode) && st.st_size >= PACK_HEADER &&
                st.st_size <= PACK_MAX_SOURCE && read_exact(input, 0, magic, sizeof(magic))) {
                if (memcmp(magic, "MFPK", sizeof(magic)) == 0) {
                    pico_mfpk_t *replacement = NULL;
                    if (pico_mfpk_open(input, true, &replacement) == ESP_OK)
                        match = !memcmp(pack->sha, replacement->sha, sizeof(pack->sha));
                    pico_mfpk_close(replacement);
                } else if (big32(magic) == 0x10000 || !memcmp(magic, "true", 4)) {
                    uint8_t *buffer = pack_alloc(PACK_BLOCK);
                    uint8_t sha[32];
                    match = buffer && hash_source(input, (uint32_t)st.st_size, buffer, sha, NULL) &&
                        !memcmp(pack->sha, sha, sizeof(sha));
                    free(buffer);
                }
            }
            close(input);
        }
    }
    pico_mfpk_close(pack);
    close(old);
    return match;
}

static esp_err_t encode(int fd, uint32_t source_size, int out, size_t limit, pico_mfpk_progress_fn progress) {
    font_plan_t plan = {0};
    if (!plan_font(fd, source_size, &plan)) return ESP_ERR_INVALID_RESPONSE;
    const uint32_t count = (plan.length + PACK_BLOCK - 1) / PACK_BLOCK;
    const size_t index_bytes = count * PACK_INDEX_BYTES;
    const uint32_t first = PACK_HEADER + index_bytes;
    if (first >= limit) return PICO_MFPK_ERR_NO_SPACE;
    uint8_t *raw = pack_alloc(PACK_BLOCK), *encoded = pack_alloc(compressBound(PACK_BLOCK));
    uint8_t *index = pack_alloc(index_bytes);
    uint8_t header[PACK_HEADER] = {0};
    z_stream deflater = {.zalloc = zlib_alloc, .zfree = zlib_free};
    esp_err_t result = ESP_ERR_NO_MEM;
    if (!raw || !encoded || !index ||
        deflateInit2(&deflater, 4, Z_DEFLATED, 14, 5, Z_DEFAULT_STRATEGY) != Z_OK) goto done;

    result = ESP_FAIL;
    if (!hash_source(fd, source_size, raw, header + 16, progress)) goto done;
    // Reserve the header and directory with real writes before writing the block stream.
    memset(raw, 0, PACK_BLOCK);
    for (uint32_t left = first; left;) {
        const uint32_t step = left < PACK_BLOCK ? left : PACK_BLOCK;
        if (!write_exact(out, raw, step)) { result = write_failure(); goto done; }
        left -= step;
    }
    uint32_t dest = first;
    uLong body = crc32(0, NULL, 0);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t offset = i * PACK_BLOCK;
        const uint32_t size = plan.length - offset < PACK_BLOCK ? plan.length - offset : PACK_BLOCK;
        if (!read_virtual(fd, &plan, offset, raw, size)) goto done;
        if (deflateReset(&deflater) != Z_OK) goto done;
        deflater.next_in = raw;
        deflater.avail_in = size;
        deflater.next_out = encoded;
        deflater.avail_out = (uInt)compressBound(PACK_BLOCK);
        const bool compressed = deflate(&deflater, Z_FINISH) == Z_STREAM_END && deflater.total_out < size;
        const uint8_t *bytes = compressed ? encoded : raw;
        const uint32_t stored = compressed ? (uint32_t)deflater.total_out : size;
        if (stored > limit - dest) { result = PICO_MFPK_ERR_NO_SPACE; goto done; }
        index_write(index + i * PACK_INDEX_BYTES, &(pack_index_t){
            offset, dest, size, stored, crc_bytes(bytes, stored), crc_bytes(raw, size)});
        if (!write_exact(out, bytes, stored)) { result = write_failure(); goto done; }
        body = crc32(body, bytes, stored);
        dest += stored;
        report_progress(progress, PACK_READ_DONE, PACK_WRITE_DONE, offset + size, plan.length);
        conversion_yield(i);
    }
    // The body seal includes the ordered index as well as the compressed bytes.
    body = crc32_combine(crc_bytes(index, index_bytes), body, (z_off_t)(dest - first));

    memcpy(header, "MFPK\x02\x00\x50\x00", 8);
    header[8] = 2;
    put_little32(header + 12, plan.length);
    put_little32(header + 48, PACK_HEADER);
    put_little32(header + 52, count);
    put_little32(header + 56, first);
    put_little32(header + 60, dest);
    put_little32(header + 64, crc_bytes(header, 64));
    put_little32(header + 68, (uint32_t)body);
    memcpy(header + 72, encoding, sizeof(encoding));
    put_little32(header + 76, crc_bytes(index, index_bytes));
    if (lseek(out, 0, SEEK_SET) == 0)
        result = write_exact(out, header, sizeof(header)) && write_exact(out, index, index_bytes) ?
            ESP_OK : write_failure();
done:
    if (deflater.state) deflateEnd(&deflater);
    free(raw);
    free(encoded);
    free(index);
    return result;
}

static esp_err_t copy_pack(int fd, uint32_t size, int out, size_t limit, pico_mfpk_progress_fn progress) {
    pico_mfpk_t *source = NULL;
    const esp_err_t status = pico_mfpk_open(fd, false, &source);
    if (status != ESP_OK) return status;
    pico_mfpk_close(source);
    if (size > limit) return PICO_MFPK_ERR_NO_SPACE;
    uint8_t *buffer = pack_alloc(PACK_BLOCK);
    if (!buffer) return ESP_ERR_NO_MEM;
    esp_err_t result = ESP_OK;
    for (uint32_t at = 0; at < size;) {
        const uint32_t count = size - at < PACK_BLOCK ? size - at : PACK_BLOCK;
        if (!read_exact(fd, at, buffer, count)) { result = ESP_FAIL; break; }
        if (!write_exact(out, buffer, count)) { result = write_failure(); break; }
        conversion_yield(at / PACK_BLOCK);
        at += count;
        report_progress(progress, 0, PACK_WRITE_DONE, at, size);
    }
    free(buffer);
    return result;
}

esp_err_t pico_mfpk_install_with_progress(const char *source, const char *destination, size_t limit,
                                        pico_mfpk_progress_fn progress) {
    const int fd = open(source, O_RDONLY);
    if (fd < 0) return ESP_ERR_NOT_FOUND;

    struct stat st;
    uint8_t magic[4];
    esp_err_t result = ESP_ERR_INVALID_RESPONSE;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < PACK_HEADER ||
        !read_exact(fd, 0, magic, sizeof(magic))) goto close_source;
    if (st.st_size > PACK_MAX_SOURCE) {
        result = ESP_ERR_NOT_SUPPORTED;
        goto close_source;
    }
    const bool packed = memcmp(magic, "MFPK", sizeof(magic)) == 0;
    if (!packed && big32(magic) != 0x10000 && memcmp(magic, "true", 4)) {
        result = ESP_ERR_NOT_SUPPORTED;
        goto close_source;
    }
    if (limit > PACK_MAX_IMAGE) limit = PACK_MAX_IMAGE;
    const int handle = open(destination, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (handle < 0) {
        result = write_failure();
        goto close_source;
    }
    result = packed ? copy_pack(fd, (uint32_t)st.st_size, handle, limit, progress)
                    : encode(fd, (uint32_t)st.st_size, handle, limit, progress);
    if (result == ESP_OK && fsync(handle)) result = write_failure();
    if (close(handle) && result == ESP_OK) result = ESP_FAIL;

    if (result == ESP_OK) {
        if (progress) progress(PACK_SYNC_DONE);
        // Check the committed volume through the same read-only path used by the renderer.
        const int committed = open(destination, O_RDONLY);
        if (committed >= 0) {
            pico_mfpk_t *check = NULL;
            result = open_pack(committed, true, &check, progress);
            pico_mfpk_close(check);
            close(committed);
        } else result = ESP_FAIL;
    }
    if (result == ESP_OK && progress) progress(PACK_VERIFY_DONE);
    if (result != ESP_OK) remove(destination);

close_source:
    close(fd);
#ifdef ESP_PLATFORM
    if (result != ESP_OK)
        ESP_LOGW("pico_mfpk", "font install failed: %s (space %lu)",
                 result == PICO_MFPK_ERR_NO_SPACE ? "partition full" : esp_err_to_name(result), (unsigned long)limit);
#endif
    return result;
}

esp_err_t pico_mfpk_install(const char *source, const char *destination, size_t limit) {
    return pico_mfpk_install_with_progress(source, destination, limit, NULL);
}
