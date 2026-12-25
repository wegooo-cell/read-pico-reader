/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 验证 ZIP 中央目录与本地头，用 ROM miniz 解压到调用方缓冲。
 * Validate ZIP central/local headers and inflate through ROM miniz into caller buffers.
 *
 * 冻结：只读文件，PSRAM 有界；支持单盘有界 ZIP64，拒绝加密、多磁盘、越界条目及重复文件。
 * Frozen: read-only files and bounded PSRAM; support bounded single-disk ZIP64; reject encryption, multi-disk, out-of-bounds entries and duplicate files.
 */
#include "zip_reader.h"
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if KIIKO_BOARD_METALIO47
#include <sys/stat.h>
#else
#endif
#include "esp_heap_caps.h"
#include "miniz.h"
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
#if KIIKO_BOARD_METALIO47
#include "metalio_memory.h"
#else
#endif

#define PSRAM (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define NAME_MAX_BYTES 1024U
#define DIRECTORY_MAX (6U * 1024U * 1024U)
#define ARCHIVE_ENTRY_MAX (256U * 1024U * 1024U)
#define CD_READ_BUF_SIZE (16U * 1024U)
#define INFLATE_CHUNK 32768U
#define TRAILING_WHITESPACE_MAX 4096U

typedef struct {
    uint32_t name_off;
    uint32_t offset, packed, unpacked, crc;
    uint16_t method, flags;
} zip_entry_t;

struct zip_reader {
    FILE* file;
#if KIIKO_BOARD_METALIO47
    bool io_suspended;
    struct stat io_stat;
#else
#endif
    zip_entry_t* entries;
    char* name_pool;
    uint16_t* slots;
    uint32_t slot_mask;
    uint32_t size, directory;
    uint16_t count;
#if KIIKO_BOARD_METALIO47
    uint8_t *prefetch;
    size_t prefetch_size,prefetch_read;
    uint32_t prefetch_offset;
    int prefetch_index;
    bool prefetch_ready;
    struct stat prefetch_stat;
#else
#endif
};

static uint32_t name_hash(const char* name) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char* p = (const unsigned char*)name; *p; ++p)
        hash = (hash ^ *p) * UINT32_C(16777619);
    return hash;
}

static uint16_t u16(const uint8_t* p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t u32(const uint8_t* p) { return (uint32_t)u16(p) | ((uint32_t)u16(p + 2) << 16); }
static uint64_t u64(const uint8_t* p) { return (uint64_t)u32(p) | ((uint64_t)u32(p + 4) << 32); }
static bool ascii_str_eq_ci(const char* a, const char* b) {
    for (;; ++a, ++b) {
        unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + 32);
        if (ca != cb) return false;
        if (!ca) return true;
    }
}
static bool read_at(zip_reader_t* z, uint32_t pos, void* dst, size_t size) {
#if KIIKO_BOARD_METALIO47
    if(z->prefetch_ready && pos>=z->prefetch_offset &&
       (size_t)(pos-z->prefetch_offset)<=z->prefetch_size &&
       size<=z->prefetch_size-(size_t)(pos-z->prefetch_offset)) {
        memcpy(dst,z->prefetch+pos-z->prefetch_offset,size);return true;
    }
    return z->file && pos <= z->size && size <= z->size - pos &&
#else
    return pos <= z->size && size <= z->size - pos &&
#endif
        fseek(z->file, (long)pos, SEEK_SET) == 0 && fread(dst, 1, size, z->file) == size;
}

typedef struct {
    FILE* file;
    uint8_t* buf;
    uint32_t buf_pos;
    size_t buf_len;
    size_t buf_cap;
    uint32_t limit;
} cd_reader_t;

static bool cd_read(cd_reader_t* r, uint32_t pos, void* dst, size_t size) {
    if (!size) return true;
    if (pos > r->limit || size > r->limit - pos) return false;
    if (r->buf && pos >= r->buf_pos && (size_t)(pos - r->buf_pos) <= r->buf_len &&
        size <= r->buf_len - (size_t)(pos - r->buf_pos)) {
        memcpy(dst, r->buf + (pos - r->buf_pos), size);
        return true;
    }
    if (r->buf && size <= r->buf_cap) {
        size_t avail = (size_t)(r->limit - pos);
        size_t take = avail < r->buf_cap ? avail : r->buf_cap;
        if (fseek(r->file, (long)pos, SEEK_SET) != 0 || fread(r->buf, 1, take, r->file) != take) {
            r->buf_len = 0;
            return false;
        }
        r->buf_pos = pos;
        r->buf_len = take;
        memcpy(dst, r->buf, size);
        return true;
    }
    return fseek(r->file, (long)pos, SEEK_SET) == 0 && fread(dst, 1, size, r->file) == size;
}

// 有界解析中央目录 ZIP64 扩展（0x0001）：仅允许单盘且数值在既有边界内，拒绝截断、重复或不一致载荷。
// Parse bounded central-directory ZIP64 extra (0x0001); enforce single-disk and existing size limits.
static bool cd_extras_parse(cd_reader_t* cd, uint32_t pos, uint16_t len,
                            uint32_t* unpacked, uint32_t* packed, uint32_t* offset,
                            uint16_t* disk, uint32_t dir_start, esp_err_t* err) {
    bool z64_seen = false;
    while (len) {
        uint8_t h[4];
        if (len < 4 || !cd_read(cd, pos, h, 4)) { *err = ESP_ERR_INVALID_SIZE; return false; }
        uint16_t tag = u16(h), dlen = u16(h + 2);
        if (dlen > len - 4) { *err = ESP_ERR_INVALID_SIZE; return false; }
        if (tag == 1) {
            if (z64_seen || dlen > 28) { *err = ESP_ERR_INVALID_SIZE; return false; }
            uint8_t data[28];
            if (dlen && !cd_read(cd, pos + 4, data, dlen)) { *err = ESP_ERR_INVALID_SIZE; return false; }
            const bool need_unp = *unpacked == UINT32_MAX;
            const bool need_pkd = *packed == UINT32_MAX;
            const bool need_off = *offset == UINT32_MAX;
            const bool need_dsk = *disk == UINT16_MAX;
            const uint16_t need = (uint16_t)((need_unp ? 8u : 0u) + (need_pkd ? 8u : 0u) +
                                             (need_off ? 8u : 0u) + (need_dsk ? 4u : 0u));
            size_t at = 0;
            if (need && dlen == need) {
                if (need_unp) {
                    uint64_t v = u64(data + at); at += 8;
                    if (v > ARCHIVE_ENTRY_MAX) { *err = ESP_ERR_NOT_SUPPORTED; return false; }
                    *unpacked = (uint32_t)v;
                }
                if (need_pkd) {
                    uint64_t v = u64(data + at); at += 8;
                    if (v > ARCHIVE_ENTRY_MAX) { *err = ESP_ERR_NOT_SUPPORTED; return false; }
                    *packed = (uint32_t)v;
                }
                if (need_off) {
                    uint64_t v = u64(data + at); at += 8;
                    if (v >= dir_start) { *err = ESP_ERR_INVALID_SIZE; return false; }
                    *offset = (uint32_t)v;
                }
                if (need_dsk) {
                    uint32_t v = u32(data + at);
                    if (v != 0) { *err = ESP_ERR_NOT_SUPPORTED; return false; }
                    *disk = 0;
                }
            } else if (dlen == 0 && !need) {
                /* Empty ZIP64 extra block with no sentinel fields. */
            } else if (dlen == 16 || dlen == 24 || dlen == 28) {
                if ((need_off && dlen < 24) || (need_dsk && dlen < 28)) {
                    *err = ESP_ERR_INVALID_SIZE; return false;
                }
                uint64_t unp64 = u64(data);
                uint64_t pkd64 = u64(data + 8);
                if (unp64 > ARCHIVE_ENTRY_MAX || pkd64 > ARCHIVE_ENTRY_MAX) {
                    *err = ESP_ERR_NOT_SUPPORTED; return false;
                }
                if (!need_unp && unp64 != *unpacked) { *err = ESP_ERR_INVALID_SIZE; return false; }
                if (!need_pkd && pkd64 != *packed) { *err = ESP_ERR_INVALID_SIZE; return false; }
                *unpacked = (uint32_t)unp64;
                *packed = (uint32_t)pkd64;
                if (dlen >= 24) {
                    uint64_t off64 = u64(data + 16);
                    if (off64 >= dir_start) { *err = ESP_ERR_INVALID_SIZE; return false; }
                    if (!need_off && off64 != *offset) { *err = ESP_ERR_INVALID_SIZE; return false; }
                    *offset = (uint32_t)off64;
                }
                if (dlen == 28) {
                    uint32_t dsk32 = u32(data + 24);
                    if (dsk32 != 0 || (!need_dsk && dsk32 != *disk)) {
                        *err = ESP_ERR_NOT_SUPPORTED; return false;
                    }
                    *disk = 0;
                }
            } else {
                *err = ESP_ERR_INVALID_SIZE;
                return false;
            }
            z64_seen = true;
        }
        uint32_t step = 4U + dlen;
        pos += step;
        len = (uint16_t)(len - step);
    }
    if (*unpacked == UINT32_MAX || *packed == UINT32_MAX ||
        *offset == UINT32_MAX || *disk == UINT16_MAX) {
        *err = ESP_ERR_NOT_SUPPORTED;
        return false;
    }
    return true;
}

// 校验本地头扩展字段：兼容全零 16 字节预留占位及与中央目录一致的有界 ZIP64 尺寸字段。
// Validate local extras: accept a zero-filled 16-byte placeholder or consistent bounded ZIP64 sizes.
static bool local_extras_valid(zip_reader_t* z, uint32_t pos, uint16_t len,
                               const zip_entry_t* entry,
                               uint32_t local_packed, uint32_t local_unpacked) {
    const bool dd = (entry->flags & 8u) != 0;
    const bool sentinel_pkd = local_packed == UINT32_MAX;
    const bool sentinel_unp = local_unpacked == UINT32_MAX;
    bool z64_seen = false;
    while (len) {
        uint8_t h[4];
        if (len < 4 || !read_at(z, pos, h, 4)) return false;
        uint16_t tag = u16(h), dlen = u16(h + 2);
        if (dlen > len - 4) return false;
        if (tag == 1) {
            if (z64_seen) return false;
            if (sentinel_pkd || sentinel_unp) {
                uint8_t data[16];
                if (dlen != sizeof(data) || !read_at(z, pos + 4, data, sizeof(data))) return false;
                uint64_t unp64 = u64(data), pkd64 = u64(data + 8);
                if (!dd) {
                    if (unp64 != entry->unpacked || pkd64 != entry->packed) return false;
                } else {
                    const bool zeros = unp64 == 0 && pkd64 == 0;
                    const bool exact = unp64 == entry->unpacked && pkd64 == entry->packed;
                    if (!zeros && !exact) return false;
                }
            } else {
                if (dd) return false;
                if (dlen == 16) {
                    uint8_t data[16];
                    if (!read_at(z, pos + 4, data, sizeof(data))) return false;
                    uint64_t unp64 = u64(data), pkd64 = u64(data + 8);
                    const bool zeros = unp64 == 0 && pkd64 == 0;
                    const bool exact = unp64 == entry->unpacked && pkd64 == entry->packed;
                    if (!zeros && !exact) return false;
                } else if (dlen != 0) {
                    return false;
                }
            }
            z64_seen = true;
        }
        uint32_t step = 4U + dlen;
        pos += step;
        len = (uint16_t)(len - step);
    }
    if ((sentinel_pkd || sentinel_unp) && !z64_seen) return false;
    return true;
}

static uint32_t zip_crc_update(uint32_t crc, const uint8_t* data, size_t len) {
    while (len--) {
        crc ^= *data++;
        for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0U - (crc & 1U)));
    }
    return crc;
}

static bool trailing_whitespace(const uint8_t* data, size_t len) {
    if (len > TRAILING_WHITESPACE_MAX) return false;
    for (size_t i = 0; i < len; ++i)
        if (data[i] != ' ' && data[i] != '\t' && data[i] != '\r' && data[i] != '\n') return false;
    return true;
}

// 尾部容忍：空白（历史行为）、短打包器标记，以及 Metalio 用户书中已知的 [*AT*]+32 hex。
// Trailing tolerance: whitespace (existing), a short packer tag, and the known Metalio
// [*AT*]+32-hex marker. Central-directory/entry bounds and CRC checks are unchanged.
#define TRAILING_PADDING_MAX 64U
static bool trailing_padding(const uint8_t* data, size_t len) {
    if (trailing_whitespace(data, len)) return true;
    if (len <= TRAILING_PADDING_MAX) return true;
#if KIIKO_BOARD_METALIO47
    if (len > TRAILING_WHITESPACE_MAX) return false;
    size_t at = 0;
    while (at < len && (data[at] == ' ' || data[at] == '\t' || data[at] == '\r' || data[at] == '\n')) ++at;
    if (len - at < 38 || memcmp(data + at, "[*AT*]", 6)) return false;
    for (size_t i = at + 6; i < at + 38; i++) {
        uint8_t c = data[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    return trailing_whitespace(data + at + 38, len - at - 38);
#else
    return false;
#endif
}
void zip_close(zip_reader_t* z) {
    if (!z) return;
#if KIIKO_BOARD_METALIO47
    zip_prefetch_clear(z);
#else
#endif
    if (z->file) fclose(z->file);
    free(z->name_pool);
    free(z->entries);
    free(z->slots);
    free(z);
#if KIIKO_BOARD_METALIO47
}

esp_err_t zip_suspend_io(zip_reader_t *z) {
    if (!z || z->io_suspended) return ESP_OK;
    zip_prefetch_clear(z);
    if (!z->file || fstat(fileno(z->file), &z->io_stat)) return ESP_FAIL;
    int result = fclose(z->file);
    z->file = NULL;
    z->io_suspended = true;
    return result ? ESP_FAIL : ESP_OK;
}

esp_err_t zip_resume_io(zip_reader_t *z, const char *path) {
    if (!z || !z->io_suspended) return ESP_OK;
    FILE *file = path && *path ? fopen(path, "rb") : NULL;
    struct stat now;
    if (!file || fstat(fileno(file), &now) || now.st_size != z->io_stat.st_size ||
        now.st_mtime != z->io_stat.st_mtime) {
        if (file) fclose(file);
        return ESP_FAIL;
    }
    z->file = file;
    z->io_suspended = false;
    return ESP_OK;
#else
#endif
}

esp_err_t zip_open(const char* path, zip_reader_t** out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    if (!path || !*path) return ESP_ERR_INVALID_ARG;
    zip_reader_t* z = calloc(1, sizeof(*z));
    if (!z) return ESP_ERR_NO_MEM;
    esp_err_t err = ESP_ERR_INVALID_SIZE;
    uint8_t* tail = NULL;
    uint8_t* cd_buf = NULL;
    z->file = fopen(path, "rb");
    if (!z->file) { err = ESP_ERR_NOT_FOUND; goto fail; }
    if (fseek(z->file, 0, SEEK_END)) goto fail;
    long size = ftell(z->file);
    if (size < 22 || (uint64_t)size > UINT32_MAX || (uint64_t)size > INT32_MAX) goto fail;
    z->size = (uint32_t)size;
    size_t tail_len = z->size < 22U + UINT16_MAX + TRAILING_WHITESPACE_MAX ?
        z->size : 22U + UINT16_MAX + TRAILING_WHITESPACE_MAX;
    tail = heap_caps_malloc(tail_len, PSRAM);
    if (!tail) { err = ESP_ERR_NO_MEM; goto fail; }
    uint32_t tail_pos = z->size - tail_len;
    if (!read_at(z, tail_pos, tail, tail_len)) goto fail;
    size_t end = tail_len - 22;
    for (;;) {
        if (u32(tail + end) == UINT32_C(0x06054b50)) {
            size_t declared_end = end + 22U + u16(tail + end + 20);
            if (declared_end <= tail_len &&
                trailing_padding(tail + declared_end, tail_len - declared_end)) break;
        }
        if (!end) goto fail;
        --end;
    }
    const uint8_t* eocd = tail + end;
    uint32_t eocd_pos = tail_pos + (uint32_t)end;
    uint16_t disk_this = u16(eocd + 4), disk_cd = u16(eocd + 6);
    uint16_t entries_disk = u16(eocd + 8), entries_total = u16(eocd + 10);
    uint32_t dir_size = u32(eocd + 12), dir_off = u32(eocd + 16);
    uint32_t cd_end = eocd_pos;
    uint16_t total_records = entries_total;
    bool zip64_eocd = false;
    const bool needs_zip64 = disk_this == UINT16_MAX || disk_cd == UINT16_MAX ||
        entries_disk == UINT16_MAX || entries_total == UINT16_MAX ||
        dir_size == UINT32_MAX || dir_off == UINT32_MAX ||
        dir_off > eocd_pos || dir_size != eocd_pos - dir_off;
    if (needs_zip64 && eocd_pos >= 76U) {
        uint8_t loc[20];
        bool loc_ok = end >= sizeof(loc)
            ? (memcpy(loc, tail + end - sizeof(loc), sizeof(loc)), true)
            : read_at(z, eocd_pos - (uint32_t)sizeof(loc), loc, sizeof(loc));
        if (loc_ok && u32(loc) == UINT32_C(0x07064b50)) {
            uint32_t loc_disk = u32(loc + 4), loc_disks = u32(loc + 16);
            uint64_t z64_off = u64(loc + 8);
            uint32_t loc_pos = eocd_pos - (uint32_t)sizeof(loc);
            err = ESP_ERR_NOT_SUPPORTED;
            if (loc_disk != 0 || loc_disks != 1) goto fail;
            err = ESP_ERR_INVALID_SIZE;
            if (z64_off > loc_pos || loc_pos - z64_off < 56U) goto fail;
            uint8_t z64[56];
            if (!read_at(z, (uint32_t)z64_off, z64, sizeof(z64)) ||
                u32(z64) != UINT32_C(0x06064b50)) goto fail;
            uint64_t z64_rem = u64(z64 + 4);
            if (z64_rem < 44U || z64_rem > (uint64_t)(loc_pos - z64_off) - 12U ||
                12U + z64_rem != (uint64_t)(loc_pos - z64_off)) goto fail;
            err = ESP_ERR_NOT_SUPPORTED;
            uint32_t z64_disk_this = u32(z64 + 16), z64_disk_cd = u32(z64 + 20);
            uint64_t z64_disk_cnt = u64(z64 + 24), z64_total_cnt = u64(z64 + 32);
            uint64_t z64_dir_size = u64(z64 + 40), z64_dir_off = u64(z64 + 48);
            if (z64_disk_this != 0 || z64_disk_cd != 0 ||
                z64_disk_cnt != z64_total_cnt || z64_total_cnt > ZIP_ENTRY_MAX ||
                (disk_this != 0 && disk_this != UINT16_MAX) ||
                (disk_cd != 0 && disk_cd != UINT16_MAX) ||
                (entries_disk != UINT16_MAX && entries_disk != z64_total_cnt) ||
                (entries_total != UINT16_MAX && entries_total != z64_total_cnt) ||
                (dir_size != UINT32_MAX && dir_size != z64_dir_size) ||
                (dir_off != UINT32_MAX && dir_off != z64_dir_off)) goto fail;
            err = ESP_ERR_INVALID_SIZE;
            if (z64_dir_size > DIRECTORY_MAX || z64_dir_off > z64_off ||
                z64_dir_size != z64_off - z64_dir_off) goto fail;
            total_records = (uint16_t)z64_total_cnt;
            dir_off = (uint32_t)z64_dir_off;
            dir_size = (uint32_t)z64_dir_size;
            cd_end = (uint32_t)z64_off;
            zip64_eocd = true;
        }
    }
    if (!zip64_eocd) {
        err = ESP_ERR_NOT_SUPPORTED;
        if (disk_this || disk_cd || entries_disk != entries_total ||
            entries_total > ZIP_ENTRY_MAX || dir_size == UINT32_MAX || dir_off == UINT32_MAX) goto fail;
        err = ESP_ERR_INVALID_SIZE;
        if (dir_size > DIRECTORY_MAX || dir_off > cd_end || dir_size != cd_end - dir_off) goto fail;
    }
    z->directory = dir_off;
    free(tail); tail = NULL;
    size_t pool_cap = 0, pool_used = 0;
    if (total_records) {
        z->entries = heap_caps_calloc(total_records, sizeof(*z->entries), PSRAM);
        uint32_t slots = 16;
        while (slots < (uint32_t)total_records * 2U) slots *= 2U;
        z->slots = heap_caps_calloc(slots, sizeof(*z->slots), PSRAM);
        z->slot_mask = slots - 1U;
        // 每条中央目录记录至少 46 字节定长头 + name_len，故全部 (name_len+1) 总和必不超过 dir_size - 45*N。
        // Each CD record has 46 fixed bytes + name_len, so sum(name_len+1) <= dir_size - 45*N.
        pool_cap = dir_size > (uint32_t)total_records * 45U ?
            (size_t)(dir_size - (uint32_t)total_records * 45U) : (size_t)total_records * 2U;
        z->name_pool = heap_caps_malloc(pool_cap ? pool_cap : 1U, PSRAM);
        if (!z->entries || !z->slots || !z->name_pool) { err = ESP_ERR_NO_MEM; goto fail; }
    }
    size_t cd_buf_cap = dir_size < CD_READ_BUF_SIZE ? dir_size : CD_READ_BUF_SIZE;
    if (cd_buf_cap) cd_buf = heap_caps_malloc(cd_buf_cap, PSRAM);
    cd_reader_t cd = {.file = z->file, .buf = cd_buf, .buf_cap = cd_buf ? cd_buf_cap : 0, .limit = cd_end};
    uint32_t pos = z->directory;
    unsigned stored = 0;
    for (unsigned i = 0; i < total_records; ++i) {
#ifdef ESP_PLATFORM
        if ((i & 511U) == 511U) vTaskDelay(1);
#endif
        uint8_t h[46];
        err = ESP_ERR_INVALID_SIZE;
        if (pos > cd_end || cd_end - pos < sizeof(h) || !cd_read(&cd, pos, h, sizeof(h)) ||
            u32(h) != UINT32_C(0x02014b50)) goto fail;
        zip_entry_t* entry = &z->entries[stored];
        entry->flags = u16(h + 8); entry->method = u16(h + 10);
        entry->crc = u32(h + 16); entry->packed = u32(h + 20); entry->unpacked = u32(h + 24); entry->offset = u32(h + 42);
        uint16_t name_len = u16(h + 28), extra_len = u16(h + 30), comment_len = u16(h + 32), entry_disk = u16(h + 34);
        uint32_t record_len = (uint32_t)sizeof(h) + (uint32_t)name_len + extra_len + comment_len;
        if (!name_len || name_len > NAME_MAX_BYTES || record_len > cd_end - pos) goto fail;
        if (!cd_extras_parse(&cd, pos + 46U + name_len, extra_len,
                             &entry->unpacked, &entry->packed, &entry->offset,
                             &entry_disk, z->directory, &err)) goto fail;
        err = ESP_ERR_NOT_SUPPORTED;
        // 部分制作工具为普通存储或 DEFLATE 条目设置 bit 4；内容仍按 method 与 CRC 验证。
        // Some EPUB packagers set bit 4 on stored/DEFLATE entries; method and CRC still validate the payload.
        if ((entry->flags & ~UINT16_C(0x081e)) || entry_disk ||
            (entry->method != 0 && entry->method != 8) ||
            entry->packed > ARCHIVE_ENTRY_MAX || entry->unpacked > ARCHIVE_ENTRY_MAX) goto fail;
        err = ESP_ERR_INVALID_SIZE;
        if (entry->offset >= z->directory || z->directory - entry->offset < 30 ||
            entry->packed > z->directory - entry->offset - 30 ||
            (entry->method == 0 && entry->packed != entry->unpacked)) goto fail;
        if (pool_used + (size_t)name_len + 1U > pool_cap) goto fail;
        entry->name_off = (uint32_t)pool_used;
        char* name_ptr = z->name_pool + pool_used;
        if (!cd_read(&cd, pos + 46U, name_ptr, name_len) || memchr(name_ptr, 0, name_len)) goto fail;
        name_ptr[name_len] = 0;
        bool duplicate_dir = false;
        uint32_t slot = name_hash(name_ptr) & z->slot_mask;
        while (z->slots[slot]) {
            const zip_entry_t* prev = &z->entries[z->slots[slot] - 1];
            if (!strcmp(name_ptr, z->name_pool + prev->name_off)) {
                if (name_ptr[name_len - 1] == '/' && entry->packed == 0 && entry->unpacked == 0 &&
                    prev->packed == 0 && prev->unpacked == 0) {
                    duplicate_dir = true;
                    break;
                }
                goto fail;
            }
            slot = (slot + 1U) & z->slot_mask;
        }
        if (!duplicate_dir) {
            pool_used += (size_t)name_len + 1U;
            z->slots[slot] = (uint16_t)(stored + 1U);
            ++stored;
        }
        pos += record_len;
    }
    if (pos != cd_end) goto fail;
    free(cd_buf); cd_buf = NULL;
    z->count = (uint16_t)stored;
    if (z->name_pool && pool_cap > pool_used + 32768U) {
        char* shrunk = heap_caps_realloc(z->name_pool, pool_used ? pool_used : 1U, PSRAM);
        if (shrunk) z->name_pool = shrunk;
    }
    *out = z;
    return ESP_OK;
fail:
    free(cd_buf);
    free(tail);
    zip_close(z);
    return err;
}

int zip_find(const zip_reader_t* z, const char* name) {
    if (z && name && z->slots && z->name_pool) {
        uint32_t slot = name_hash(name) & z->slot_mask;
        while (z->slots[slot]) {
            int index = z->slots[slot] - 1;
            if (!strcmp(z->name_pool + z->entries[index].name_off, name)) return index;
            slot = (slot + 1U) & z->slot_mask;
        }
    }
    return -1;
}

int zip_find_ci(const zip_reader_t* z, const char* name) {
    if (!z || !name || !*name || !z->name_pool) return -1;
    int exact = zip_find(z, name);
    if (exact >= 0) return exact;
    for (unsigned i = 0; i < z->count; ++i) {
        if (ascii_str_eq_ci(z->name_pool + z->entries[i].name_off, name)) return (int)i;
    }
    return -1;
}

const char* zip_entry_name(const zip_reader_t* z, int index) {
    return z && z->name_pool && index >= 0 && index < z->count ? z->name_pool + z->entries[index].name_off : NULL;
}

size_t zip_entry_count(const zip_reader_t* z) { return z ? z->count : 0; }

size_t zip_entry_size(const zip_reader_t* z, int index) {
    return z && index >= 0 && index < z->count ? z->entries[index].unpacked : 0;
}

static esp_err_t entry_data_offset(zip_reader_t *z, const zip_entry_t *entry, uint32_t *data_pos) {
    uint8_t h[30];
    if (!read_at(z, entry->offset, h, sizeof(h)) || u32(h) != UINT32_C(0x04034b50) ||
        u16(h + 6) != entry->flags || u16(h + 8) != entry->method) return ESP_ERR_INVALID_SIZE;
    uint32_t local_crc = u32(h + 14), local_packed = u32(h + 18), local_unpacked = u32(h + 22);
    uint16_t name_len = u16(h + 26), extra_len = u16(h + 28);
    uint32_t header_size = 30U + name_len + extra_len;
    const char* entry_name = z->name_pool + entry->name_off;
    if (name_len != strlen(entry_name) || header_size > z->directory - entry->offset ||
        entry->packed > z->directory - entry->offset - header_size) return ESP_ERR_INVALID_SIZE;
    if (!(entry->flags & 8)) {
        if (local_crc != entry->crc ||
            (local_packed != UINT32_MAX && local_packed != entry->packed) ||
            (local_unpacked != UINT32_MAX && local_unpacked != entry->unpacked))
            return ESP_ERR_INVALID_SIZE;
    }
    // 名字最长 1024 字节；留在栈上的话下面的 inflate 就顶着它跑，放 PSRAM，用完立刻还。
    // The name runs to 1024 bytes; on the stack the inflate below would sit on top of it, so it
    // lives in PSRAM and is handed back before the inflate starts.
    uint8_t* name = heap_caps_malloc(NAME_MAX_BYTES, PSRAM);
    if (name == NULL) return ESP_ERR_NO_MEM;
    bool name_ok = read_at(z, entry->offset + 30, name, name_len) &&
                   memcmp(name, entry_name, name_len) == 0 &&
                   local_extras_valid(z, entry->offset + 30 + name_len, extra_len, entry,
                                      local_packed, local_unpacked);
    free(name);
    if (!name_ok) return ESP_ERR_INVALID_SIZE;
    *data_pos = entry->offset + header_size;
    return ESP_OK;
}

static esp_err_t extract_impl(zip_reader_t* z, int index, void* dst, size_t cap, bool prefix) {
    if (!z || index < 0 || index >= z->count) return ESP_ERR_INVALID_ARG;
#if KIIKO_BOARD_METALIO47
    if(z->prefetch_ready) {
        struct stat now;
        if(!z->file||fstat(fileno(z->file),&now)||now.st_size!=z->prefetch_stat.st_size||
           now.st_mtime!=z->prefetch_stat.st_mtime)zip_prefetch_clear(z);
    }
#else
#endif
    const zip_entry_t* entry = &z->entries[index];
    if ((!prefix && (entry->unpacked > ZIP_OUTPUT_MAX || entry->packed > ZIP_INPUT_MAX)) ||
        (!prefix && cap < entry->unpacked) || (prefix && (!cap || cap > 65536)) || (!dst && entry->unpacked)) return ESP_ERR_INVALID_SIZE;
    uint32_t data_pos;
    esp_err_t err = entry_data_offset(z, entry, &data_pos);
    if (err != ESP_OK) return err;
    size_t target = prefix && cap < entry->unpacked ? cap : entry->unpacked;
    uint8_t empty_output;
    uint8_t* output = dst ? dst : &empty_output;
    if (entry->method == 0) {
        if (!read_at(z, data_pos, output, target)) return ESP_FAIL;
    } else {
        // 尺寸探测用小输入块，避免32字节输出也从TF读满32KiB；完整提取保留原吞吐。
        // Use small input chunks for advisory probes; full extraction retains its bulk read size and CRC.
        const size_t input_cap = prefix ? (target <= 512 ? 512 : 4096) : INFLATE_CHUNK;
        uint8_t* input = heap_caps_malloc(input_cap, PSRAM);
        tinfl_decompressor* state = heap_caps_malloc(sizeof(*state), PSRAM);
        if (!input || !state) { free(input); free(state); return ESP_ERR_NO_MEM; }
#if KIIKO_BOARD_METALIO47
        const uint8_t *packed=z->prefetch_ready&&z->prefetch_index==index?
            z->prefetch+data_pos-z->prefetch_offset:NULL;
        bool ok = packed || fseek(z->file, (long)data_pos, SEEK_SET) == 0;
#else
        bool ok = fseek(z->file, (long)data_pos, SEEK_SET) == 0;
#endif
        if (ok) {
            tinfl_init(state);
            size_t remaining = entry->packed, buffered = 0, consumed = 0, produced = 0;
            while (ok) {
                if (consumed == buffered && remaining) {
                    buffered = remaining < input_cap ? remaining : input_cap;
#if KIIKO_BOARD_METALIO47
                    if(packed)memcpy(input,packed+entry->packed-remaining,buffered);
                    else if (fread(input, 1, buffered, z->file) != buffered) { ok = false; break; }
#else
                    if (fread(input, 1, buffered, z->file) != buffered) { ok = false; break; }
#endif
                    remaining -= buffered;
                    consumed = 0;
                }
                size_t in_size = buffered - consumed;
                size_t out_size = target - produced;
                tinfl_status status = tinfl_decompress(state, input + consumed, &in_size,
                    output, output + produced, &out_size,
                    TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF |
                    (remaining ? TINFL_FLAG_HAS_MORE_INPUT : 0));
                consumed += in_size;
                produced += out_size;
                if (prefix && produced == target && status >= 0) { ok = true; break; }
                if (status == TINFL_STATUS_DONE) {
                    ok = !remaining && consumed == buffered && produced == entry->unpacked;
                    break;
                }
                if (status < 0 || (status == TINFL_STATUS_NEEDS_MORE_INPUT &&
                                   !remaining && consumed == buffered) ||
                    (status == TINFL_STATUS_HAS_MORE_OUTPUT && produced == entry->unpacked) ||
                    (!in_size && !out_size && consumed != buffered)) {
                    ok = false; break;
                }
            }
        }
        free(input); free(state);
        if (!ok) return ESP_ERR_INVALID_SIZE;
    }
    if (prefix && target < entry->unpacked) return ESP_OK;
    return (~zip_crc_update(UINT32_MAX, output, entry->unpacked)) == entry->crc ? ESP_OK : ESP_ERR_INVALID_CRC;
}

esp_err_t zip_extract(zip_reader_t *z, int index, void *dst, size_t cap) { return extract_impl(z, index, dst, cap, false); }
esp_err_t zip_extract_prefix(zip_reader_t *z, int index, void *dst, size_t cap) { return extract_impl(z, index, dst, cap, true); }
#define ZIP_STREAM_WINDOW 32768u
#define ZIP_STREAM_INPUT 4096u

struct zip_stream {
    zip_reader_t *reader;
    const zip_entry_t *entry;
    uint32_t data, packed, crc;
    size_t in_at, in_len, produced, out_at, out_len;
    bool done, failed;
    tinfl_decompressor inflate;
    uint8_t input[ZIP_STREAM_INPUT], window[ZIP_STREAM_WINDOW];
};

esp_err_t zip_stream_open(zip_reader_t *z, int index, zip_stream_t **out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    if (!z || index < 0 || index >= z->count) return ESP_ERR_INVALID_ARG;
    const zip_entry_t *entry = &z->entries[index];
    if (entry->packed > ZIP_STREAM_INPUT_MAX || entry->unpacked > ZIP_STREAM_MAX) return ESP_ERR_INVALID_SIZE;
    uint32_t data;
    esp_err_t err = entry_data_offset(z, entry, &data);
    if (err != ESP_OK) return err;
    zip_stream_t *stream = heap_caps_calloc(1, sizeof(*stream), PSRAM);
    if (!stream) return ESP_ERR_NO_MEM;
    stream->reader = z;
    stream->entry = entry;
    stream->data = data;
    stream->crc = UINT32_MAX;
    tinfl_init(&stream->inflate);
    *out = stream;
    return ESP_OK;
}

void zip_stream_close(zip_stream_t *stream) { free(stream); }

static esp_err_t stream_fill(zip_stream_t *s) {
    s->out_at = s->out_len = 0;
    if (s->entry->method == 0) {
        size_t n = s->entry->unpacked - s->produced;
        if (n > sizeof(s->window)) n = sizeof(s->window);
        if (!read_at(s->reader, s->data + s->produced, s->window, n)) return ESP_FAIL;
        s->out_len = n;
        s->done = s->produced + n == s->entry->unpacked;
    } else {
        // Keep the preceding 32 KiB dictionary in the wrapping inflate window.
        while (s->out_len < sizeof(s->window) && !s->done) {
            if (s->in_at == s->in_len && s->packed < s->entry->packed) {
                size_t n = s->entry->packed - s->packed;
                if (n > sizeof(s->input)) n = sizeof(s->input);
                if (!read_at(s->reader, s->data + s->packed, s->input, n)) return ESP_FAIL;
                s->packed += n;
                s->in_at = 0;
                s->in_len = n;
            }
            size_t consumed = s->in_len - s->in_at;
            size_t generated = sizeof(s->window) - s->out_len;
            tinfl_status status = tinfl_decompress(&s->inflate, s->input + s->in_at, &consumed,
                s->window, s->window + s->out_len, &generated,
                s->packed < s->entry->packed ? TINFL_FLAG_HAS_MORE_INPUT : 0);
            s->in_at += consumed;
            s->out_len += generated;
            if (status == TINFL_STATUS_DONE) {
                if (s->in_at != s->in_len || s->packed != s->entry->packed) return ESP_ERR_INVALID_SIZE;
                s->done = true;
            } else if (status < 0 || (!consumed && !generated)) return ESP_ERR_INVALID_SIZE;
        }
    }
    if (s->out_len > s->entry->unpacked - s->produced) return ESP_ERR_INVALID_SIZE;
    s->crc = zip_crc_update(s->crc, s->window, s->out_len);
    s->produced += s->out_len;
    if (s->done && s->produced != s->entry->unpacked) return ESP_ERR_INVALID_SIZE;
    if (s->done && ~s->crc != s->entry->crc) return ESP_ERR_INVALID_CRC;
    return ESP_OK;
}

esp_err_t zip_stream_read(zip_stream_t *s, void *dst, size_t cap, size_t *received) {
    if (!s || !dst || !received || s->failed) return ESP_ERR_INVALID_ARG;
    *received = 0;
    while (*received < cap) {
        if (s->out_at == s->out_len) {
            if (s->done) break;
            esp_err_t err = stream_fill(s);
            if (err != ESP_OK) { s->failed = true; return err; }
        }
        size_t n = s->out_len - s->out_at;
        if (n > cap - *received) n = cap - *received;
        memcpy((uint8_t *)dst + *received, s->window + s->out_at, n);
        s->out_at += n;
        *received += n;
    }
    if (!s->done && s->produced == s->entry->unpacked && s->out_at == s->out_len) {
        esp_err_t err = stream_fill(s);
        if (err != ESP_OK) { s->failed = true; return err; }
    }
    return ESP_OK;
}

#if KIIKO_BOARD_METALIO47

void zip_prefetch_clear(zip_reader_t *z) {
    if(!z)return;
    free(z->prefetch);z->prefetch=NULL;z->prefetch_size=z->prefetch_read=0;
    z->prefetch_index=-1;z->prefetch_ready=false;
}
int zip_prefetch_step(zip_reader_t *z,int index) {
    if(!z||!z->file||index<0||index>=z->count)return -1;
    if(z->prefetch&&z->prefetch_index==index&&z->prefetch_ready)return 1;
    if(!z->prefetch||z->prefetch_index!=index) {
        zip_prefetch_clear(z);
        const zip_entry_t *e=&z->entries[index];uint8_t h[30];
        if(!read_at(z,e->offset,h,sizeof(h))||u32(h)!=UINT32_C(0x04034b50))return -1;
        size_t header=30u+u16(h+26)+u16(h+28);
        if(e->offset>z->directory||header>z->directory-e->offset||
           e->packed>z->directory-e->offset-header)return -1;
        size_t need=header+e->packed;
        if(need>KIIKO_BOARD_ZIP_PREFETCH_KB*1024u||!metalio_cache_can_grow(need))return -1;
        if(fstat(fileno(z->file),&z->prefetch_stat))return -1;
        z->prefetch=heap_caps_malloc(need,PSRAM);if(!z->prefetch)return -1;
        z->prefetch_size=need;z->prefetch_index=index;z->prefetch_offset=e->offset;
    }
    size_t remaining=z->prefetch_size-z->prefetch_read;
    size_t n=remaining>4096?4096:remaining;
    if(!read_at(z,z->prefetch_offset+z->prefetch_read,z->prefetch+z->prefetch_read,n)) {
        zip_prefetch_clear(z);return -1;
    }
    z->prefetch_read+=n;
    if(z->prefetch_read==z->prefetch_size) {
        struct stat now;
        if(fstat(fileno(z->file),&now)||now.st_size!=z->prefetch_stat.st_size||
           now.st_mtime!=z->prefetch_stat.st_mtime){zip_prefetch_clear(z);return -1;}
        z->prefetch_ready=true;return 1;
    }
    return 0;
}
#else
#endif
