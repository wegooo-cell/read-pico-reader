/* SPDX-License-Identifier: Apache-2.0
 * 中文：MOBI / AZW3 (KF8) 无 DRM 解析器：PalmDB + Record0/EXTH + PalmDOC/HUFF/CDIC + 按需章节解压。
 * English: DRM-free MOBI/AZW3 (KF8) reader: PalmDB + Record0/EXTH + PalmDOC/HUFF/CDIC + lazy chapter extraction.
 */
#include "book_mobi.h"
#include "book_cover.h"
#include "esp_heap_caps.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MOBI_MAX_RECORDS 32768u
#define MOBI_MAX_CHAPTERS 4096u
#define MOBI_TARGET_CHAPTER_BYTES (32u * 1024u)
#define MOBI_MAX_CHAPTER_BYTES (512u * 1024u)
#define MOBI_MAX_IMAGE_BYTES (4u * 1024u * 1024u)
#define MOBI_COMP_NONE 1u
#define MOBI_COMP_PALMDOC 2u
#define MOBI_COMP_HUFF 17480u
#define MOBI_NONE_INDEX UINT32_C(0xffffffff)

typedef struct {
    uint32_t offset;
    uint32_t length;
} mobi_rec_t;

typedef struct {
    uint32_t start;
    uint32_t end;
    uint32_t cumulative;
    char title[128];
} mobi_chapter_t;

typedef struct {
    uint32_t dict1[256];
    uint32_t dict2[64]; // min/max pairs for code lengths 1..32
    uint8_t *cdic_data[64];
    uint32_t cdic_len[64];
    uint16_t cdic_count;
    uint16_t code_length;
    uint32_t entries_per_cdic;
    bool valid;
} mobi_huff_t;

struct book_mobi {
    FILE *file;
    uint32_t file_size;
    mobi_rec_t *recs;
    uint32_t rec_count;
    uint32_t header_rec; // 0 for MOBI6/pure KF8, boundary record for combo KF8
    uint16_t compression;
    uint16_t record_size;
    uint32_t text_length;
    uint32_t text_rec_count;
    uint32_t encoding;
    uint32_t mobi_version;
    uint32_t first_image_index;
    uint32_t extra_flags;
    uint32_t cover_offset; // relative to first_image_index, or MOBI_NONE_INDEX
    uint32_t huff_offset;
    uint32_t huff_count;
    uint32_t fdst_index;
    uint32_t body_end_byte; // clipped to flow 0 end on KF8 when FDST present
    bool is_kf8;
    mobi_huff_t huff;
    // Record prefix-sum of decompressed sizes for fast random chapter seek
    uint32_t *rec_cum;
    mobi_chapter_t *chapters;
    size_t chapter_count;
    uint32_t total_bytes;
    char title[256];
    char author[128];
};

static void *mobi_malloc(size_t n) {
#ifdef ESP_PLATFORM
    return heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(n ? n : 1);
#endif
}
static void *mobi_realloc(void *p, size_t n) {
#ifdef ESP_PLATFORM
    return heap_caps_realloc(p, n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return realloc(p, n ? n : 1);
#endif
}

static uint16_t rd_be16(const uint8_t *p) { return (uint16_t)(((uint16_t)p[0] << 8) | p[1]); }
static uint32_t rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static uint32_t rd_le32(const uint8_t *p) {
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void mobi_copy_utf8(char *dst, size_t cap, const char *src, size_t n) {
    if (!dst || !cap) return;
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

static char *mobi_cp1252_to_utf8(const char *src, size_t len, size_t *out_len) {
    static const uint16_t k_cp1252_ext[32] = {
        0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0160,0x2039,0x0152,0x008D,0x017D,0x008F,
        0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0x009D,0x017E,0x0178,
    };
    size_t cap = len * 3 + 4, used = 0;
    char *out = mobi_malloc(cap);
    if (!out) return NULL;
    for (size_t i = 0; i < len; ++i) {
        uint8_t c = (uint8_t)src[i];
        uint32_t cp = c < 0x80 ? c : (c < 0xA0 ? k_cp1252_ext[c - 0x80] : c);
        if (cp < 0x80) out[used++] = (char)cp;
        else if (cp < 0x800) { out[used++] = (char)(0xc0 | (cp >> 6)); out[used++] = (char)(0x80 | (cp & 0x3f)); }
        else { out[used++] = (char)(0xe0 | (cp >> 12)); out[used++] = (char)(0x80 | ((cp >> 6) & 0x3f)); out[used++] = (char)(0x80 | (cp & 0x3f)); }
    }
    out[used] = 0;
    *out_len = used;
    return out;
}

static uint8_t *mobi_read_record(book_mobi_t *b, uint32_t idx, uint32_t *out_len) {
    if (!b || idx >= b->rec_count) return NULL;
    uint32_t len = b->recs[idx].length;
    if (len > MOBI_MAX_IMAGE_BYTES) return NULL;
    uint8_t *buf = mobi_malloc(len ? len : 1);
    if (!buf) return NULL;
    if (len && (fseek(b->file, (long)b->recs[idx].offset, SEEK_SET) != 0 ||
                fread(buf, 1, len, b->file) != len)) {
        free(buf);
        return NULL;
    }
    if (out_len) *out_len = len;
    return buf;
}

static size_t mobi_strip_extra_bytes(const uint8_t *data, size_t size, uint32_t flags) {
    if (!flags || !size) return size;
    size_t orig = size;
    for (int bit = 15; bit >= 1; --bit) {
        if (!(flags & (1u << bit))) continue;
        if (!size) return orig;
        uint32_t val = 0, shift = 0;
        size_t pos = size;
        while (pos > 0) {
            uint8_t c = data[--pos];
            val |= (uint32_t)(c & 0x7f) << shift;
            shift += 7;
            if ((c & 0x80) || shift >= 28) break;
        }
        size_t skip = (size_t)val;
        if (skip > size) return orig;
        size -= skip;
    }
    if (flags & 1u) {
        if (!size) return orig;
        size_t mb = (size_t)(data[size - 1] & 0x03) + 1;
        if (mb > size) return orig;
        size -= mb;
    }
    return size;
}

static size_t mobi_palmdoc_decompress(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_cap) {
    size_t si = 0, di = 0;
    while (si < src_len && di < dst_cap) {
        uint8_t c = src[si++];
        if (c == 0) {
            dst[di++] = 0;
        } else if (c <= 8) {
            for (uint8_t i = 0; i < c && si < src_len && di < dst_cap; ++i) dst[di++] = src[si++];
        } else if (c <= 0x7f) {
            dst[di++] = c;
        } else if (c <= 0xbf) {
            if (si >= src_len) break;
            uint16_t pair = (uint16_t)(((uint16_t)c << 8) | src[si++]);
            uint16_t dist = (uint16_t)((pair >> 3) & 0x07ff);
            uint16_t len = (uint16_t)((pair & 0x07) + 3);
            if (dist == 0 || dist > di) continue;
            for (uint16_t i = 0; i < len && di < dst_cap; ++i) {
                dst[di] = dst[di - dist];
                ++di;
            }
        } else {
            dst[di++] = ' ';
            if (di < dst_cap) dst[di++] = (uint8_t)(c ^ 0x80);
        }
    }
    return di;
}

static void mobi_huff_free(mobi_huff_t *h) {
    for (int i = 0; i < 64; ++i) { free(h->cdic_data[i]); h->cdic_data[i] = NULL; h->cdic_len[i] = 0; }
    h->valid = false;
}

static bool mobi_huff_init(book_mobi_t *b) {
    if (b->compression != MOBI_COMP_HUFF) return true;
    if (b->huff_count < 2 || b->huff_offset + b->huff_count > b->rec_count) return false;
    uint32_t hlen = 0;
    uint8_t *h0 = mobi_read_record(b, b->huff_offset, &hlen);
    if (!h0 || hlen < 24 || memcmp(h0, "HUFF", 4) != 0) { free(h0); return false; }
    uint32_t off1 = rd_be32(h0 + 16), off2 = rd_be32(h0 + 20);
    if (off1 + 1024 > hlen || off2 + 512 > hlen) { free(h0); return false; }
    for (int i = 0; i < 256; ++i) b->huff.dict1[i] = rd_le32(h0 + off1 + i * 4);
    for (int i = 0; i < 64; ++i) b->huff.dict2[i] = rd_le32(h0 + off2 + i * 4);
    free(h0);

    uint32_t cdics = b->huff_count - 1;
    if (cdics > 64) cdics = 64;
    b->huff.cdic_count = (uint16_t)cdics;
    for (uint32_t i = 0; i < cdics; ++i) {
        uint32_t clen = 0;
        uint8_t *cd = mobi_read_record(b, b->huff_offset + 1 + i, &clen);
        if (!cd || clen < 16 || memcmp(cd, "CDIC", 4) != 0) { free(cd); mobi_huff_free(&b->huff); return false; }
        if (i == 0) {
            uint32_t code_len = rd_be32(cd + 12);
            if (code_len == 0 || code_len > 31) { free(cd); mobi_huff_free(&b->huff); return false; }
            b->huff.code_length = (uint16_t)code_len;
            b->huff.entries_per_cdic = 1u << code_len;
        }
        b->huff.cdic_data[i] = cd;
        b->huff.cdic_len[i] = clen;
    }
    b->huff.valid = true;
    return true;
}

static bool mobi_huff_decode_rec(const mobi_huff_t *h, const uint8_t *src, size_t src_len,
                                 uint8_t *dst, size_t dst_cap, size_t *out_len, int depth) {
    if (depth > 8) return false;
    size_t bit_pos = 0, total_bits = src_len * 8;
    while (bit_pos < total_bits && *out_len < dst_cap) {
        size_t byte_i = bit_pos >> 3;
        int bit_off = (int)(bit_pos & 7);
        uint64_t window = 0;
        for (int k = 0; k < 8; ++k) {
            uint8_t v = (byte_i + k < src_len) ? src[byte_i + k] : 0;
            window = (window << 8) | v;
        }
        uint32_t code = (uint32_t)((window >> (32 - bit_off)) & 0xffffffffu);
        uint32_t entry = h->dict1[code >> 24];
        uint32_t clen = entry & 0x1f;
        uint32_t maxcode = 0;
        if (entry & 0x80) {
            maxcode = ((entry >> 8) + 1) << (32 - clen);
        } else {
            if (clen == 0) {
                while (clen < 32 && code < h->dict2[clen * 2]) ++clen;
                if (clen >= 32) break;
            }
            maxcode = h->dict2[clen * 2 + 1];
        }
        if (clen == 0 || bit_pos + clen > total_bits) break;
        bit_pos += clen;
        uint32_t idx = (maxcode - code) >> (32 - clen);
        uint32_t cd_i = idx >> h->code_length;
        uint32_t ent_i = idx & (h->entries_per_cdic - 1);
        if (cd_i >= h->cdic_count || !h->cdic_data[cd_i]) return false;
        const uint8_t *cd = h->cdic_data[cd_i];
        uint32_t cd_len = h->cdic_len[cd_i];
        if (16 + ent_i * 2 + 2 > cd_len) return false;
        uint32_t off = rd_be16(cd + 16 + ent_i * 2);
        if (16 + off + 2 > cd_len) return false;
        uint16_t raw_len = rd_be16(cd + 16 + off);
        bool terminal = (raw_len & 0x8000u) != 0;
        uint16_t slen = raw_len & 0x7fffu;
        if (16 + off + 2 + slen > cd_len) return false;
        const uint8_t *slice = cd + 16 + off + 2;
        if (terminal) {
            size_t copy = slen;
            if (*out_len + copy > dst_cap) copy = dst_cap - *out_len;
            memcpy(dst + *out_len, slice, copy);
            *out_len += copy;
        } else {
            if (!mobi_huff_decode_rec(h, slice, slen, dst, dst_cap, out_len, depth + 1)) return false;
        }
    }
    return true;
}

static size_t mobi_decode_text_record(book_mobi_t *b, uint32_t text_idx, uint8_t *dst, size_t dst_cap) {
    uint32_t rec_idx = b->header_rec + 1 + text_idx;
    uint32_t raw_len = 0;
    uint8_t *raw = mobi_read_record(b, rec_idx, &raw_len);
    if (!raw) return 0;
    size_t usable = mobi_strip_extra_bytes(raw, raw_len, b->extra_flags);
    size_t out = 0;
    if (b->compression == MOBI_COMP_NONE) {
        out = usable < dst_cap ? usable : dst_cap;
        memcpy(dst, raw, out);
    } else if (b->compression == MOBI_COMP_PALMDOC) {
        out = mobi_palmdoc_decompress(raw, usable, dst, dst_cap);
    } else if (b->compression == MOBI_COMP_HUFF && b->huff.valid) {
        (void)mobi_huff_decode_rec(&b->huff, raw, usable, dst, dst_cap, &out, 0);
    }
    free(raw);
    return out;
}

static esp_err_t mobi_parse_palmdb(book_mobi_t *b) {
    uint8_t hdr[78];
    if (fseek(b->file, 0, SEEK_SET) != 0 || fread(hdr, 1, sizeof(hdr), b->file) != sizeof(hdr))
        return ESP_ERR_INVALID_RESPONSE;
    uint16_t count = rd_be16(hdr + 76);
    if (count < 2 || count > MOBI_MAX_RECORDS) return ESP_ERR_INVALID_RESPONSE;
    b->recs = mobi_malloc((size_t)count * sizeof(*b->recs));
    if (!b->recs) return ESP_ERR_NO_MEM;
    uint8_t entry[8];
    for (uint16_t i = 0; i < count; ++i) {
        if (fread(entry, 1, 8, b->file) != 8) return ESP_ERR_INVALID_RESPONSE;
        b->recs[i].offset = rd_be32(entry);
        b->recs[i].length = 0;
    }
    for (uint16_t i = 0; i < count; ++i) {
        uint32_t next = (i + 1 < count) ? b->recs[i + 1].offset : b->file_size;
        if (b->recs[i].offset > b->file_size || next < b->recs[i].offset)
            return ESP_ERR_INVALID_RESPONSE;
        b->recs[i].length = next - b->recs[i].offset;
    }
    b->rec_count = count;
    // Fallback title from PalmDB header name[0..31]
    size_t nlen = strnlen((const char *)hdr, 32);
    mobi_copy_utf8(b->title, sizeof(b->title), (const char *)hdr, nlen);
    for (char *p = b->title; *p; ++p) if (*p == '_') *p = ' ';
    return ESP_OK;
}

static esp_err_t mobi_parse_header_at(book_mobi_t *b, uint32_t rec_idx, uint32_t *out_kf8_boundary) {
    if (out_kf8_boundary) *out_kf8_boundary = MOBI_NONE_INDEX;
    uint32_t len = 0;
    uint8_t *r = mobi_read_record(b, rec_idx, &len);
    if (!r || len < 16) { free(r); return ESP_ERR_INVALID_RESPONSE; }
    uint16_t comp = rd_be16(r);
    uint16_t enc = rd_be16(r + 12);
    if (enc != 0) { free(r); return ESP_ERR_NOT_SUPPORTED; } // DRM encrypted
    if (comp != MOBI_COMP_NONE && comp != MOBI_COMP_PALMDOC && comp != MOBI_COMP_HUFF) {
        free(r);
        return ESP_ERR_NOT_SUPPORTED;
    }
    b->header_rec = rec_idx;
    b->compression = comp;
    b->text_length = rd_be32(r + 4);
    b->text_rec_count = rd_be16(r + 8);
    b->record_size = rd_be16(r + 10);
    if (b->record_size < 1024 || b->record_size > 16384) b->record_size = 4096;
    b->encoding = 1252;
    b->first_image_index = MOBI_NONE_INDEX;
    b->cover_offset = MOBI_NONE_INDEX;
    b->fdst_index = MOBI_NONE_INDEX;
    b->extra_flags = 0;

    if (len >= 132 && memcmp(r + 16, "MOBI", 4) == 0) {
        uint32_t hlen = rd_be32(r + 20);
        b->encoding = rd_be32(r + 28);
        b->mobi_version = rd_be32(r + 36);
        b->is_kf8 = b->mobi_version >= 8;
        uint32_t fn_off = rd_be32(r + 84), fn_len = rd_be32(r + 88);
        if (fn_len && fn_off + fn_len <= len) {
            if (b->encoding == 65001) mobi_copy_utf8(b->title, sizeof(b->title), (const char *)(r + fn_off), fn_len);
            else {
                size_t ul = 0; char *u = mobi_cp1252_to_utf8((const char *)(r + fn_off), fn_len, &ul);
                if (u) { mobi_copy_utf8(b->title, sizeof(b->title), u, ul); free(u); }
            }
        }
        if (hlen >= 96 && len >= 112) b->first_image_index = rd_be32(r + 108);
        if (hlen >= 108 && len >= 120) {
            b->huff_offset = rd_be32(r + 112);
            b->huff_count = rd_be32(r + 116);
        }
        if (hlen >= 0xe4 && len >= 244) b->extra_flags = rd_be16(r + 242);
        if (b->is_kf8 && len >= 196) b->fdst_index = rd_be32(r + 192);

        uint32_t exth_flags = (hlen >= 116 && len >= 132) ? rd_be32(r + 128) : 0;
        uint32_t exth_off = 16 + hlen;
        if ((exth_flags & 0x40u) && exth_off + 12 <= len && memcmp(r + exth_off, "EXTH", 4) == 0) {
            uint32_t elen = rd_be32(r + exth_off + 4);
            uint32_t ecount = rd_be32(r + exth_off + 8);
            uint32_t pos = exth_off + 12;
            uint32_t limit = exth_off + elen;
            if (limit > len) limit = len;
            uint32_t thumb_off = MOBI_NONE_INDEX;
            for (uint32_t i = 0; i < ecount && pos + 8 <= limit; ++i) {
                uint32_t etype = rd_be32(r + pos);
                uint32_t esize = rd_be32(r + pos + 4);
                if (esize < 8 || pos + esize > limit) break;
                const uint8_t *val = r + pos + 8;
                uint32_t vlen = esize - 8;
                if (etype == 100 && vlen) {
                    if (b->encoding == 65001) mobi_copy_utf8(b->author, sizeof(b->author), (const char *)val, vlen);
                    else {
                        size_t ul = 0; char *u = mobi_cp1252_to_utf8((const char *)val, vlen, &ul);
                        if (u) { mobi_copy_utf8(b->author, sizeof(b->author), u, ul); free(u); }
                    }
                } else if (etype == 503 && vlen) {
                    if (b->encoding == 65001) mobi_copy_utf8(b->title, sizeof(b->title), (const char *)val, vlen);
                    else {
                        size_t ul = 0; char *u = mobi_cp1252_to_utf8((const char *)val, vlen, &ul);
                        if (u) { mobi_copy_utf8(b->title, sizeof(b->title), u, ul); free(u); }
                    }
                } else if (etype == 201 && vlen == 4) {
                    b->cover_offset = rd_be32(val);
                } else if (etype == 202 && vlen == 4) {
                    thumb_off = rd_be32(val);
                } else if (etype == 121 && vlen == 4 && out_kf8_boundary) {
                    *out_kf8_boundary = rd_be32(val);
                }
                pos += esize;
            }
            if (b->cover_offset == MOBI_NONE_INDEX && thumb_off != MOBI_NONE_INDEX)
                b->cover_offset = thumb_off;
        }
    }
    free(r);
    return ESP_OK;
}

static bool mobi_add_chapter(book_mobi_t *b, uint32_t start, uint32_t end, const char *title) {
    if (end <= start || b->chapter_count >= MOBI_MAX_CHAPTERS) return false;
    mobi_chapter_t *grown = mobi_realloc(b->chapters, (b->chapter_count + 1) * sizeof(*grown));
    if (!grown) return false;
    b->chapters = grown;
    mobi_chapter_t *ch = &b->chapters[b->chapter_count++];
    ch->start = start;
    ch->end = end;
    ch->cumulative = b->total_bytes;
    b->total_bytes += end - start;
    if (title && title[0]) snprintf(ch->title, sizeof(ch->title), "%s", title);
    else snprintf(ch->title, sizeof(ch->title), "第 %u 节", (unsigned)b->chapter_count);
    return true;
}

// 扫描解压流以建立章节边界和每条记录的累计字节偏移，仅占用 ~16KB 工作缓冲区。
static esp_err_t mobi_index_text(book_mobi_t *b) {
    b->body_end_byte = b->text_length;
    if (b->is_kf8 && b->fdst_index != MOBI_NONE_INDEX && b->fdst_index < b->rec_count) {
        uint32_t flen = 0;
        uint8_t *fd = mobi_read_record(b, b->fdst_index, &flen);
        if (fd && flen >= 20 && memcmp(fd, "FDST", 4) == 0) {
            uint32_t f0_end = rd_be32(fd + 16);
            if (f0_end > 0 && f0_end < b->body_end_byte) b->body_end_byte = f0_end;
        }
        free(fd);
    }
    if (b->text_rec_count == 0 || b->header_rec + 1 + b->text_rec_count > b->rec_count)
        return ESP_ERR_INVALID_RESPONSE;
    b->rec_cum = mobi_malloc((b->text_rec_count + 1) * sizeof(uint32_t));
    if (!b->rec_cum) return ESP_ERR_NO_MEM;
    size_t work_cap = (size_t)b->record_size * 4;
    if (work_cap < 16384) work_cap = 16384;
    uint8_t *work = mobi_malloc(work_cap);
    if (!work) return ESP_ERR_NO_MEM;

    uint32_t total = 0, ch_start = 0;
    b->rec_cum[0] = 0;
    for (uint32_t i = 0; i < b->text_rec_count; ++i) {
        size_t n = mobi_decode_text_record(b, i, work, work_cap);
        uint32_t rec_start = total;
        total += (uint32_t)n;
        b->rec_cum[i + 1] = total;
        if (rec_start >= b->body_end_byte) continue;
        size_t scan = n;
        if (rec_start + scan > b->body_end_byte) scan = b->body_end_byte - rec_start;
        for (size_t p = 0; p < scan; ++p) {
            uint32_t cur = rec_start + (uint32_t)p;
            if (cur - ch_start < 1024) continue;
            bool split = false;
            if (work[p] == '<') {
                if (p + 14 < scan && !strncasecmp((const char *)(work + p), "<mbp:pagebreak", 14)) split = true;
                else if (p + 20 < scan && !strncasecmp((const char *)(work + p), "<div class=\"mbp_page", 20)) split = true;
                else if (cur - ch_start >= MOBI_TARGET_CHAPTER_BYTES &&
                         ((p + 3 < scan && !strncasecmp((const char *)(work + p), "</p", 3)) ||
                          (p + 5 < scan && !strncasecmp((const char *)(work + p), "</div", 5)))) {
                    const char *gt = memchr(work + p, '>', scan - p);
                    if (gt) { cur = rec_start + (uint32_t)(gt - (const char *)work + 1); split = true; }
                }
            }
            if (split) {
                (void)mobi_add_chapter(b, ch_start, cur, NULL);
                ch_start = cur;
            }
        }
    }
    free(work);
    uint32_t end = total < b->body_end_byte ? total : b->body_end_byte;
    if (end > ch_start) (void)mobi_add_chapter(b, ch_start, end, NULL);
    if (!b->chapter_count) return ESP_ERR_INVALID_RESPONSE;
    return ESP_OK;
}

static bool mobi_detect_image(const uint8_t *d, size_t n, bool *is_png) {
    if (n < 12) return false;
    if (d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') { *is_png = true; return true; }
    if (d[0] == 0xff && d[1] == 0xd8 && d[2] == 0xff) { *is_png = false; return true; }
    if (d[0] == 'R' && d[1] == 'I' && d[2] == 'F' && d[3] == 'F' && !memcmp(d + 8, "WEBP", 4)) {
        *is_png = false; return true;
    }
    return false;
}

static int mobi_base32_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'V') return 10 + (c - 'A');
    if (c >= 'a' && c <= 'v') return 10 + (c - 'a');
    return -1;
}

static uint32_t mobi_parse_image_index(const char *src) {
    if (!src) return 0;
    if (!strncmp(src, "mobi-img-", 9)) {
        unsigned long v = strtoul(src + 9, NULL, 10);
        return v > 0 ? (uint32_t)v : 0;
    }
    return 0;
}

static bool mobi_extract_img_attr(const char *tag, size_t tlen, const char *attr, char *out, size_t cap) {
    size_t alen = strlen(attr);
    for (size_t i = 0; i + alen + 2 < tlen; ++i) {
        if ((i && !isspace((unsigned char)tag[i - 1])) || strncasecmp(tag + i, attr, alen) != 0) continue;
        size_t j = i + alen;
        while (j < tlen && isspace((unsigned char)tag[j])) ++j;
        if (j >= tlen || tag[j] != '=') continue;
        ++j;
        while (j < tlen && isspace((unsigned char)tag[j])) ++j;
        if (j >= tlen) continue;
        char q = (tag[j] == '"' || tag[j] == '\'') ? tag[j++] : 0;
        size_t start = j;
        while (j < tlen && (q ? tag[j] != q : !isspace((unsigned char)tag[j]) && tag[j] != '>')) ++j;
        mobi_copy_utf8(out, cap, tag + start, j - start);
        return true;
    }
    return false;
}

esp_err_t book_mobi_open(const char *path, book_mobi_t **out) {
    if (!path || !out) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 78 ||
        (uint64_t)st.st_size > UINT32_MAX) return ESP_ERR_INVALID_SIZE;
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    book_mobi_t *b = mobi_malloc(sizeof(*b));
    if (!b) { fclose(f); return ESP_ERR_NO_MEM; }
    memset(b, 0, sizeof(*b));
    b->file = f;
    b->file_size = (uint32_t)st.st_size;
    b->cover_offset = MOBI_NONE_INDEX;
    b->first_image_index = MOBI_NONE_INDEX;
    b->fdst_index = MOBI_NONE_INDEX;

    esp_err_t err = mobi_parse_palmdb(b);
    uint32_t boundary = MOBI_NONE_INDEX;
    if (err == ESP_OK) err = mobi_parse_header_at(b, 0, &boundary);
    if (err == ESP_OK && boundary != MOBI_NONE_INDEX && boundary < b->rec_count) {
        // Combo MOBI6+KF8: switch cleanly to KF8 record 0 if valid and unencrypted.
        char saved_title[256], saved_author[128];
        memcpy(saved_title, b->title, sizeof(saved_title));
        memcpy(saved_author, b->author, sizeof(saved_author));
        uint32_t saved_cover = b->cover_offset;
        if (mobi_parse_header_at(b, boundary, NULL) != ESP_OK) {
            (void)mobi_parse_header_at(b, 0, NULL);
        } else {
            if (!b->title[0]) memcpy(b->title, saved_title, sizeof(saved_title));
            if (!b->author[0]) memcpy(b->author, saved_author, sizeof(saved_author));
            if (b->cover_offset == MOBI_NONE_INDEX) b->cover_offset = saved_cover;
        }
    }
    if (err == ESP_OK && !mobi_huff_init(b)) err = ESP_ERR_NOT_SUPPORTED;
    if (err == ESP_OK) err = mobi_index_text(b);
    if (err != ESP_OK) { book_mobi_close(b); return err; }
    *out = b;
    return ESP_OK;
}

void book_mobi_close(book_mobi_t *b) {
    if (!b) return;
    if (b->file) fclose(b->file);
    mobi_huff_free(&b->huff);
    free(b->recs);
    free(b->rec_cum);
    free(b->chapters);
    free(b);
}

bool book_mobi_is_kf8(const book_mobi_t *b) { return b && b->is_kf8; }
size_t book_mobi_chapter_count(const book_mobi_t *b) { return b ? b->chapter_count : 0; }

esp_err_t book_mobi_chapter_title(const book_mobi_t *b, size_t index, char *buf, size_t cap) {
    if (!b || !buf || !cap || index >= b->chapter_count) return ESP_ERR_INVALID_ARG;
    int n = snprintf(buf, cap, "%s", b->chapters[index].title);
    return n >= 0 && (size_t)n < cap ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

esp_err_t book_mobi_load(book_mobi_t *b, size_t index, html_text_t *out) {
    if (!b || !out || index >= b->chapter_count) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    const mobi_chapter_t *ch = &b->chapters[index];
    size_t span = ch->end - ch->start;
    if (span > MOBI_MAX_CHAPTER_BYTES) span = MOBI_MAX_CHAPTER_BYTES;
    char *raw = mobi_malloc(span + 1);
    if (!raw) return ESP_ERR_NO_MEM;
    size_t work_cap = (size_t)b->record_size * 4;
    if (work_cap < 16384) work_cap = 16384;
    uint8_t *work = mobi_malloc(work_cap);
    if (!work) { free(raw); return ESP_ERR_NO_MEM; }

    size_t copied = 0;
    for (uint32_t i = 0; i < b->text_rec_count && copied < span; ++i) {
        if (b->rec_cum[i + 1] <= ch->start) continue;
        if (b->rec_cum[i] >= ch->end) break;
        size_t n = mobi_decode_text_record(b, i, work, work_cap);
        size_t from = ch->start > b->rec_cum[i] ? ch->start - b->rec_cum[i] : 0;
        if (from >= n) continue;
        size_t avail = n - from;
        if (avail > span - copied) avail = span - copied;
        memcpy(raw + copied, work + from, avail);
        copied += avail;
    }
    free(work);
    raw[copied] = 0;

    char *utf = NULL;
    size_t ulen = 0;
    if (b->encoding == 65001) { utf = raw; ulen = copied; }
    else {
        utf = mobi_cp1252_to_utf8(raw, copied, &ulen);
        free(raw);
        if (!utf) return ESP_ERR_NO_MEM;
    }

    // Rewrite MOBI recindex= / KF8 kindle:embed: image tags so html_to_blocks keeps them.
    char *html = mobi_malloc(ulen + 512);
    if (!html) { free(utf); return ESP_ERR_NO_MEM; }
    size_t hcap = ulen + 512, hlen = 0;
    for (size_t i = 0; i < ulen;) {
        if (utf[i] == '<' && i + 4 < ulen && !strncasecmp(utf + i, "<img", 4) &&
            isspace((unsigned char)utf[i + 4])) {
            const char *gt = memchr(utf + i, '>', ulen - i);
            if (gt) {
                size_t tlen = (size_t)(gt - (utf + i) + 1);
                char val[48];
                uint32_t img_idx = 0;
                if (mobi_extract_img_attr(utf + i, tlen, "recindex", val, sizeof(val))) {
                    img_idx = (uint32_t)strtoul(val, NULL, 10);
                } else if (mobi_extract_img_attr(utf + i, tlen, "src", val, sizeof(val)) &&
                           !strncasecmp(val, "kindle:embed:", 13)) {
                    const char *p = val + 13;
                    uint32_t id = 0;
                    for (int k = 0; k < 8 && *p && *p != '?'; ++k, ++p) {
                        int d = mobi_base32_val(*p);
                        if (d < 0) break;
                        id = (id << 5) | (uint32_t)d;
                    }
                    img_idx = id;
                }
                if (img_idx > 0) {
                    char rep[64];
                    int rl = snprintf(rep, sizeof(rep), "<img src=\"mobi-img-%u\"/>", (unsigned)img_idx);
                    if (hlen + (size_t)rl + 1 > hcap) {
                        hcap = hlen + (size_t)rl + 1024;
                        char *g = mobi_realloc(html, hcap);
                        if (!g) { free(html); free(utf); return ESP_ERR_NO_MEM; }
                        html = g;
                    }
                    memcpy(html + hlen, rep, (size_t)rl);
                    hlen += (size_t)rl;
                    i += tlen;
                    continue;
                }
            }
        }
        if (hlen + 2 > hcap) {
            hcap *= 2;
            char *g = mobi_realloc(html, hcap);
            if (!g) { free(html); free(utf); return ESP_ERR_NO_MEM; }
            html = g;
        }
        html[hlen++] = utf[i++];
    }
    html[hlen] = 0;
    free(utf);

    esp_err_t err = html_to_blocks(html, hlen, out);
    free(html);
    return err;
}

esp_err_t book_mobi_image_bounded(book_mobi_t *b, const char *src,
                                  uint8_t **data, size_t *size, bool *is_png, size_t budget) {
    if (!b || !src || !data || !size || !is_png || b->first_image_index == MOBI_NONE_INDEX)
        return ESP_ERR_NOT_FOUND;
    *data = NULL; *size = 0; *is_png = false;
    uint32_t one_based = mobi_parse_image_index(src);
    if (!one_based) return ESP_ERR_NOT_FOUND;
    uint32_t rec = b->first_image_index + (one_based - 1);
    if (rec >= b->rec_count || b->recs[rec].length > budget) return ESP_ERR_NOT_FOUND;
    uint32_t rlen = 0;
    uint8_t *buf = mobi_read_record(b, rec, &rlen);
    if (!buf) return ESP_ERR_NO_MEM;
    if (!mobi_detect_image(buf, rlen, is_png)) { free(buf); return ESP_ERR_NOT_FOUND; }
    *data = buf;
    *size = rlen;
    return ESP_OK;
}

esp_err_t book_mobi_image_dimensions(book_mobi_t *b, const char *src,
                                     unsigned *width, unsigned *height) {
    uint8_t *data = NULL; size_t size = 0; bool is_png = false;
    esp_err_t err = book_mobi_image_bounded(b, src, &data, &size, &is_png, 2u * 1024u * 1024u);
    if (err != ESP_OK) return err;
    bool ok = book_image_dimensions(data, size, is_png, width, height);
    free(data);
    return ok ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

uint32_t book_mobi_total_bytes(const book_mobi_t *b) { return b ? b->total_bytes : 0; }
uint32_t book_mobi_chapter_byte_offset(const book_mobi_t *b, size_t index) {
    return (b && index < b->chapter_count) ? b->chapters[index].cumulative : 0;
}

static esp_err_t mobi_open_header_only(const char *path, book_mobi_t **out) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 78 ||
        (uint64_t)st.st_size > UINT32_MAX) return ESP_ERR_INVALID_SIZE;
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    book_mobi_t *b = mobi_malloc(sizeof(*b));
    if (!b) { fclose(f); return ESP_ERR_NO_MEM; }
    memset(b, 0, sizeof(*b));
    b->file = f; b->file_size = (uint32_t)st.st_size;
    b->cover_offset = MOBI_NONE_INDEX; b->first_image_index = MOBI_NONE_INDEX;
    esp_err_t err = mobi_parse_palmdb(b);
    uint32_t boundary = MOBI_NONE_INDEX;
    if (err == ESP_OK) err = mobi_parse_header_at(b, 0, &boundary);
    if (err == ESP_OK && boundary != MOBI_NONE_INDEX && boundary < b->rec_count) {
        char stitle[256], sauth[128];
        memcpy(stitle, b->title, sizeof(stitle)); memcpy(sauth, b->author, sizeof(sauth));
        uint32_t scover = b->cover_offset;
        if (mobi_parse_header_at(b, boundary, NULL) != ESP_OK) (void)mobi_parse_header_at(b, 0, NULL);
        else {
            if (!b->title[0]) memcpy(b->title, stitle, sizeof(stitle));
            if (!b->author[0]) memcpy(b->author, sauth, sizeof(sauth));
            if (b->cover_offset == MOBI_NONE_INDEX) b->cover_offset = scover;
        }
    }
    if (err != ESP_OK) { book_mobi_close(b); return err; }
    *out = b;
    return ESP_OK;
}

esp_err_t book_mobi_cover_bounded(const char *path, uint8_t **data, size_t *size,
                                  bool *is_png, size_t budget) {
    if (!path || !data || !size || !is_png) return ESP_ERR_INVALID_ARG;
    *data = NULL; *size = 0; *is_png = false;
    book_mobi_t *b = NULL;
    esp_err_t err = mobi_open_header_only(path, &b);
    if (err != ESP_OK) return err;
    if (b->first_image_index == MOBI_NONE_INDEX) { book_mobi_close(b); return ESP_ERR_NOT_FOUND; }
    uint32_t start = b->cover_offset != MOBI_NONE_INDEX
        ? b->first_image_index + b->cover_offset : b->first_image_index;
    esp_err_t res = ESP_ERR_NOT_FOUND;
    if (start < b->rec_count && b->recs[start].length <= budget) {
        uint32_t rlen = 0;
        uint8_t *buf = mobi_read_record(b, start, &rlen);
        if (buf && mobi_detect_image(buf, rlen, is_png)) {
            *data = buf; *size = rlen; res = ESP_OK;
        } else free(buf);
    }
    book_mobi_close(b);
    return res;
}

esp_err_t book_mobi_metadata(const char *path, char *title, size_t title_cap,
                             char *author, size_t author_cap) {
    if (title && title_cap) title[0] = 0;
    if (author && author_cap) author[0] = 0;
    book_mobi_t *b = NULL;
    esp_err_t err = mobi_open_header_only(path, &b);
    if (err != ESP_OK) return err;
    if (title && title_cap) snprintf(title, title_cap, "%s", b->title);
    if (author && author_cap) snprintf(author, author_cap, "%s", b->author);
    book_mobi_close(b);
    return (title && title[0]) || (author && author[0]) ? ESP_OK : ESP_ERR_NOT_FOUND;
}
