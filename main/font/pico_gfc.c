/* SPDX-License-Identifier: Apache-2.0 */
#include "pico_gfc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "zlib.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#ifndef PICO_GFC_ROOT
#define PICO_GFC_ROOT "/sdcard/fonts/cache"
#endif

enum {
    GFC_HEADER = 24, GFC_RECORD = 22, GFC_BITMAP_LIMIT = 0x2400,
    GFC_FILE_LIMIT = 1024 * 1024, GFC_PENDING_LIMIT = 24 * 1024,
    GFC_BUCKETS = 4, GFC_MAX_GLYPHS = 2048, GFC_INDEX_SIZE = 4096,
    GFC_RENDERER_REV = 1
};
typedef struct { uint32_t key, offset; } gfc_index_t;
typedef struct {
    uint64_t face;
    uint32_t media, mount, end;
    unsigned count, pending_bytes;
    gfc_index_t *index;
    uint8_t *pending;
    bool scanned, readable;
} gfc_cache_t;
static gfc_cache_t s_cache[2];

static void *cache_alloc(size_t size) {
#ifdef ESP_PLATFORM
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(size);
#endif
}

static void put16(uint8_t *p, uint16_t n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}
static void put32(uint8_t *p, uint32_t n) {
    put16(p, (uint16_t)n);
    put16(p + 2, (uint16_t)(n >> 16));
}
static uint16_t get16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)get16(p) | ((uint32_t)get16(p + 2) << 16);
}

static uint64_t hash64(uint64_t hash, const void *data, size_t size) {
    const uint8_t *bytes = data;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

uint64_t pico_gfc_face_key(int fd, const char *path, const uint8_t *source_sha) {
    // Keep the profile, renderer revision and source kind in the cache identity.
    const uint8_t revision[] = {'K','R','G','F', GFC_RENDERER_REV, source_sha != NULL};
    uint64_t hash = hash64(UINT64_C(14695981039346656037), revision, sizeof(revision));
    if (source_sha) return hash64(hash, source_sha, 32);
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) return 0;
    hash = hash64(hash, path, strlen(path));
    hash = hash64(hash, &st.st_size, sizeof(st.st_size));
    hash = hash64(hash, &st.st_mtime, sizeof(st.st_mtime));
    // Sample both ends without reading a large TF font on startup.
    uint8_t sample[512];
    size_t length = st.st_size < (off_t)sizeof(sample) ? (size_t)st.st_size : sizeof(sample);
    if (lseek(fd, 0, SEEK_SET) < 0 || read(fd, sample, length) != (ssize_t)length) return 0;
    hash = hash64(hash, sample, length);
    if (lseek(fd, st.st_size - (off_t)length, SEEK_SET) < 0 ||
        read(fd, sample, length) != (ssize_t)length) return 0;
    return hash64(hash, sample, length);
}

static void cache_path(const gfc_cache_t *cache, char path[sizeof(PICO_GFC_ROOT) + 26]) {
    snprintf(path, sizeof(PICO_GFC_ROOT) + 26, "%s/kr-%08x.gfc", PICO_GFC_ROOT,
             (unsigned)(cache - s_cache) * GFC_BUCKETS + (unsigned)(cache->face % GFC_BUCKETS));
}

static void header_for(uint64_t face, uint8_t out[GFC_HEADER]) {
    memset(out, 0, GFC_HEADER);
    memcpy(out, "GFC4", 4);
    put16(out + 4, 1);
    memcpy(out + 8, "KRG1", 4);
    put32(out + 12, (uint32_t)face);
    put32(out + 16, (uint32_t)(face >> 32));
    put32(out + 20, (uint32_t)crc32(0, out, 20));
}

static uint32_t record_size(uint32_t bytes) {
    return (GFC_RECORD + bytes + 3U) & ~UINT32_C(3);
}

static bool valid_record(const uint8_t *record, uint32_t left) {
    uint32_t bytes = get32(record + 18);
    return get32(record) <= 0x10ffff && get16(record + 4) > 0 &&
           bytes <= GFC_BITMAP_LIMIT &&
           (uint32_t)get16(record + 14) * get16(record + 16) == bytes &&
           record_size(bytes) <= left;
}

static uint32_t key_for(uint32_t cp, uint16_t px, uint16_t style) {
    uint32_t key = cp * UINT32_C(0x9e3779b1) ^ (uint32_t)px * UINT32_C(0x85ebca6b) ^
                   (uint32_t)style * UINT32_C(0xc2b2ae35);
    return key ^ (key >> 16);
}

static void insert(gfc_cache_t *cache, const uint8_t *record, uint32_t offset) {
    uint32_t key = key_for(get32(record), get16(record + 4), get16(record + 6));
    unsigned slot = key & (GFC_INDEX_SIZE - 1);
    while (cache->index[slot].offset) slot = (slot + 1) & (GFC_INDEX_SIZE - 1);
    cache->index[slot] = (gfc_index_t){key, offset};
    ++cache->count;
}

static bool read_header(FILE *file, uint64_t face) {
    uint8_t expected[GFC_HEADER], readback[GFC_HEADER];
    header_for(face, expected);
    return fread(readback, 1, sizeof(readback), file) == sizeof(readback) &&
           memcmp(expected, readback, sizeof(expected)) == 0;
}

static void scan(gfc_cache_t *cache) {
    cache->scanned = true;
    cache->end = GFC_HEADER;
    char path[sizeof(PICO_GFC_ROOT) + 26];
    cache_path(cache, path);
    FILE *file = fopen(path, "rb");
    if (!file) return;
    struct stat st;
    cache->readable = fstat(fileno(file), &st) == 0 && st.st_size >= GFC_HEADER &&
                      st.st_size <= GFC_FILE_LIMIT && read_header(file, cache->face);
    if (cache->readable) {
        uint8_t record[GFC_RECORD];
        while (cache->count < GFC_MAX_GLYPHS && cache->end + GFC_RECORD <= (uint32_t)st.st_size) {
            if (fseek(file, (long)cache->end, SEEK_SET) != 0 ||
                fread(record, 1, sizeof(record), file) != sizeof(record) ||
                !valid_record(record, (uint32_t)st.st_size - cache->end)) break;
            insert(cache, record, cache->end);
            cache->end += record_size(get32(record + 18));
        }
    }
    fclose(file);
}

static gfc_cache_t *select_cache(bool reader, uint64_t face, uint32_t media, uint32_t mount) {
    if (!face) return NULL;
    gfc_cache_t *cache = &s_cache[reader];
    if (!cache->index) cache->index = cache_alloc(sizeof(*cache->index) * GFC_INDEX_SIZE);
    if (!cache->index) return NULL;
    if (!cache->scanned || cache->face != face || cache->media != media || cache->mount != mount) {
        cache->face = face;
        cache->media = media;
        cache->mount = mount;
        cache->readable = false;
        cache->count = cache->pending_bytes = 0;
        memset(cache->index, 0, sizeof(*cache->index) * GFC_INDEX_SIZE);
        scan(cache);
    }
    return cache;
}

static bool matches(const uint8_t *record, uint32_t cp, uint16_t px, uint16_t style) {
    return get32(record) == cp && get16(record + 4) == px && get16(record + 6) == style;
}

bool pico_gfc_get(bool reader, uint64_t face, uint32_t media, uint32_t mount,
                  uint32_t cp, uint16_t px, uint16_t style,
                  pico_gfc_metrics_t *metrics, uint8_t **bitmap) {
    gfc_cache_t *cache = select_cache(reader, face, media, mount);
    if (!cache || !cache->readable) return false;
    uint32_t key = key_for(cp, px, style);
    unsigned slot = key & (GFC_INDEX_SIZE - 1);
    FILE *file = NULL;
    bool hit = false;
    *bitmap = NULL;
    for (; cache->index[slot].offset; slot = (slot + 1) & (GFC_INDEX_SIZE - 1)) {
        if (cache->index[slot].key != key) continue;
        if (!file) {
            char path[sizeof(PICO_GFC_ROOT) + 26];
            cache_path(cache, path);
            file = fopen(path, "rb");
            if (!file) break;
        }
        uint8_t record[GFC_RECORD];
        uint32_t offset = cache->index[slot].offset;
        if (fseek(file, (long)offset, SEEK_SET) != 0 ||
            fread(record, 1, sizeof(record), file) != sizeof(record) ||
            !valid_record(record, cache->end - offset)) break;
        if (!matches(record, cp, px, style)) continue;
        uint32_t bytes = get32(record + 18);
        uint8_t *data = bytes ? cache_alloc(bytes) : NULL;
        if (bytes && (!data || fread(data, 1, bytes, file) != bytes)) {
            free(data);
            break;
        }
        *metrics = (pico_gfc_metrics_t){(int16_t)get16(record + 8), (int16_t)get16(record + 10),
            (int16_t)get16(record + 12), get16(record + 14), get16(record + 16)};
        *bitmap = data;
        hit = true;
        break;
    }
    if (file) fclose(file);
    return hit;
}

void pico_gfc_put(bool reader, uint64_t face, uint32_t media, uint32_t mount,
                  uint32_t cp, uint16_t px, uint16_t style,
                  const pico_gfc_metrics_t *metrics, const uint8_t *bitmap) {
    uint32_t bytes = (uint32_t)metrics->width * metrics->height;
    if (bytes > GFC_BITMAP_LIMIT || (bytes && !bitmap)) return;
    gfc_cache_t *cache = select_cache(reader, face, media, mount);
    uint32_t total = record_size(bytes);
    if (!cache || total + cache->pending_bytes + cache->end > GFC_FILE_LIMIT ||
        total + cache->pending_bytes > GFC_PENDING_LIMIT || cache->count >= GFC_MAX_GLYPHS) return;
    for (unsigned at = 0; at < cache->pending_bytes;) {
        const uint8_t *old = cache->pending + at;
        if (matches(old, cp, px, style)) return;
        at += record_size(get32(old + 18));
    }
    if (!cache->pending) cache->pending = cache_alloc(GFC_PENDING_LIMIT);
    if (!cache->pending) return;
    uint8_t *record = cache->pending + cache->pending_bytes;
    memset(record, 0, total);
    put32(record, cp);
    put16(record + 4, px);
    put16(record + 6, style);
    put16(record + 8, (uint16_t)metrics->left);
    put16(record + 10, (uint16_t)metrics->top);
    put16(record + 12, (uint16_t)metrics->advance);
    put16(record + 14, metrics->width);
    put16(record + 16, metrics->height);
    put32(record + 18, bytes);
    if (bytes) memcpy(record + GFC_RECORD, bitmap, bytes);
    cache->pending_bytes += total;
}

static void flush_cache(gfc_cache_t *cache) {
    char path[sizeof(PICO_GFC_ROOT) + 26];
    cache_path(cache, path);
    (void)mkdir("/sdcard/fonts", 0775);
    (void)mkdir(PICO_GFC_ROOT, 0775);
    FILE *file = cache->readable ? fopen(path, "r+b") : NULL;
    if (file && !read_header(file, cache->face)) {
        fclose(file);
        file = NULL;
    }
    if (!file) {
        cache->end = GFC_HEADER;
        cache->count = 0;
        memset(cache->index, 0, sizeof(*cache->index) * GFC_INDEX_SIZE);
        file = fopen(path, "wb+");
        if (!file) return;
        uint8_t header[GFC_HEADER];
        header_for(cache->face, header);
        cache->readable = fwrite(header, 1, sizeof(header), file) == sizeof(header);
    }
    if (cache->readable && fseek(file, (long)cache->end, SEEK_SET) == 0) {
        unsigned keep = 0, count = cache->count;
        while (keep < cache->pending_bytes && count < GFC_MAX_GLYPHS) {
            keep += record_size(get32(cache->pending + keep + 18));
            ++count;
        }
        bool committed = fwrite(cache->pending, 1, keep, file) == keep && fflush(file) == 0;
        if (committed) {
            for (unsigned at = 0; at < keep;) {
                const uint8_t *record = cache->pending + at;
                insert(cache, record, cache->end + at);
                at += record_size(get32(record + 18));
            }
            cache->end += keep;
            // Drop any incomplete or invalid tail after an interrupted append.
            struct stat st;
            if (fstat(fileno(file), &st) == 0 && st.st_size > (off_t)cache->end)
                (void)ftruncate(fileno(file), (off_t)cache->end);
        }
    }
    fclose(file);
}

void pico_gfc_flush(uint32_t media, uint32_t mount) {
    for (unsigned i = 0; i < 2; ++i) {
        gfc_cache_t *cache = &s_cache[i];
        if (!cache->pending_bytes) continue;
        if (cache->media == media && cache->mount == mount) flush_cache(cache);
        cache->pending_bytes = 0;
    }
}

void pico_gfc_release(void) {
    for (unsigned i = 0; i < 2; ++i) {
        free(s_cache[i].index);
        free(s_cache[i].pending);
    }
    memset(s_cache, 0, sizeof(s_cache));
}
