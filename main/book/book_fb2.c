/* SPDX-License-Identifier: Apache-2.0
 * 中文：FictionBook 2.0 (.fb2) 书源实现：按字节扫描 <section> 与 <binary>，章节按需转 HTML 复用 html_to_blocks。
 * English: FictionBook 2.0 (.fb2) reader: indexes <section> and <binary> offsets and converts sections to HTML on demand.
 */
#include "book_fb2.h"
#include "book_cover.h"
#include "gbk.h"
#include "esp_heap_caps.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define FB2_MAX_FILE_BYTES (32u * 1024u * 1024u)
#define FB2_MAX_CHAPTER_BYTES (2u * 1024u * 1024u)
#define FB2_MAX_CHAPTERS 4096u
#define FB2_MAX_BINARIES 1024u
#define FB2_META_SCAN_LIMIT (256u * 1024u)

typedef struct {
    uint32_t start;
    uint32_t end;
    uint32_t cumulative;
    char title[128];
} fb2_chapter_t;

typedef struct {
    char id[96];
    uint32_t start;
    uint32_t end;
    bool is_png;
} fb2_binary_t;

typedef enum {
    FB2_ENC_UTF8 = 0,
    FB2_ENC_CP1251 = 1,
    FB2_ENC_GBK = 2,
    FB2_ENC_LATIN1 = 3,
} fb2_encoding_t;

typedef struct {
    uint32_t start;
    uint32_t end;
} fb2_range_t;

struct book_fb2 {
    FILE *file;
    uint32_t file_size;
    uint32_t total_bytes;
    fb2_encoding_t encoding;
    fb2_chapter_t *chapters;
    size_t chapter_count;
    fb2_binary_t *binaries;
    size_t binary_count;
    fb2_range_t note_bodies[4];
    size_t note_body_count;
    char title[256];
    char author[128];
    char cover_id[96];
};

static void *fb2_malloc(size_t n) {
#ifdef ESP_PLATFORM
    return heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(n ? n : 1);
#endif
}
static void *fb2_realloc(void *p, size_t n) {
#ifdef ESP_PLATFORM
    return heap_caps_realloc(p, n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return realloc(p, n ? n : 1);
#endif
}

static char *fb2_str_append(char *buf, size_t *len, size_t *cap, const char *src, size_t n) {
    if (!n) return buf;
    if (*len + n + 1 > *cap) {
        size_t next = *cap ? *cap * 2 : 1024;
        while (next < *len + n + 1) next *= 2;
        if (next > HTML_TEXT_MAX_BYTES * 2) return NULL;
        char *grown = fb2_realloc(buf, next);
        if (!grown) return NULL;
        buf = grown;
        *cap = next;
    }
    memcpy(buf + *len, src, n);
    *len += n;
    buf[*len] = 0;
    return buf;
}

static void fb2_copy_utf8(char *dst, size_t cap, const char *src, size_t n) {
    if (!dst || !cap) return;
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void fb2_trim_ws(char *s) {
    size_t len = strlen(s);
    while (len && (unsigned char)s[len - 1] <= ' ') s[--len] = 0;
    size_t start = 0;
    while (s[start] && (unsigned char)s[start] <= ' ') ++start;
    if (start) memmove(s, s + start, strlen(s + start) + 1);
}

static int fb2_cp1251_to_utf8(uint8_t c, char out[4]) {
    static const uint16_t k_cp1251[128] = {
        0x0402,0x0403,0x201A,0x0453,0x201E,0x2026,0x2020,0x2021,0x20AC,0x2030,0x0409,0x2039,0x040A,0x040C,0x040B,0x040F,
        0x0452,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0020,0x2122,0x0459,0x203A,0x045A,0x045C,0x045B,0x045F,
        0x00A0,0x040E,0x045E,0x0408,0x00A4,0x0490,0x00A6,0x00A7,0x0401,0x00A9,0x0404,0x00AB,0x00AC,0x00AD,0x00AE,0x0407,
        0x00B0,0x00B1,0x0406,0x0456,0x0491,0x00B5,0x00B6,0x00B7,0x0451,0x2116,0x0454,0x00BB,0x0458,0x0405,0x0455,0x0457,
        0x0410,0x0411,0x0412,0x0413,0x0414,0x0415,0x0416,0x0417,0x0418,0x0419,0x041A,0x041B,0x041C,0x041D,0x041E,0x041F,
        0x0420,0x0421,0x0422,0x0423,0x0424,0x0425,0x0426,0x0427,0x0428,0x0429,0x042A,0x042B,0x042C,0x042D,0x042E,0x042F,
        0x0430,0x0431,0x0432,0x0433,0x0434,0x0435,0x0436,0x0437,0x0438,0x0439,0x043A,0x043B,0x043C,0x043D,0x043E,0x043F,
        0x0440,0x0441,0x0442,0x0443,0x0444,0x0445,0x0446,0x0447,0x0448,0x0449,0x044A,0x044B,0x044C,0x044D,0x044E,0x044F,
    };
    uint32_t cp = c < 0x80 ? c : k_cp1251[c - 0x80];
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xc0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3f)); return 2; }
    out[0] = (char)(0xe0 | (cp >> 12));
    out[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
    out[2] = (char)(0x80 | (cp & 0x3f));
    return 3;
}

static char *fb2_to_utf8(const char *src, size_t len, fb2_encoding_t enc, size_t *out_len) {
    if (enc == FB2_ENC_UTF8) {
        char *copy = fb2_malloc(len + 1);
        if (!copy) return NULL;
        memcpy(copy, src, len);
        copy[len] = 0;
        *out_len = len;
        return copy;
    }
    if (enc == FB2_ENC_GBK) {
        size_t need = len * 3 + 4;
        char *out = fb2_malloc(need);
        if (!out) return NULL;
        size_t n = gbk_to_utf8(src, len, out, need);
        *out_len = n;
        return out;
    }
    size_t cap = len * 3 + 4, used = 0;
    char *out = fb2_malloc(cap);
    if (!out) return NULL;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (enc == FB2_ENC_LATIN1) {
            if (c < 0x80) out[used++] = (char)c;
            else { out[used++] = (char)(0xc0 | (c >> 6)); out[used++] = (char)(0x80 | (c & 0x3f)); }
        } else {
            char tmp[4];
            int k = fb2_cp1251_to_utf8(c, tmp);
            memcpy(out + used, tmp, (size_t)k);
            used += (size_t)k;
        }
    }
    out[used] = 0;
    *out_len = used;
    return out;
}

static fb2_encoding_t fb2_detect_encoding(const char *hdr, size_t n) {
    if (n >= 3 && (unsigned char)hdr[0] == 0xef && (unsigned char)hdr[1] == 0xbb && (unsigned char)hdr[2] == 0xbf)
        return FB2_ENC_UTF8;
    const char *end = memchr(hdr, '>', n);
    size_t scan = end ? (size_t)(end - hdr) : (n < 256 ? n : 256);
    char low[260];
    if (scan >= sizeof(low)) scan = sizeof(low) - 1;
    for (size_t i = 0; i < scan; ++i) low[i] = (char)tolower((unsigned char)hdr[i]);
    low[scan] = 0;
    if (strstr(low, "windows-1251") || strstr(low, "cp1251")) return FB2_ENC_CP1251;
    if (strstr(low, "gbk") || strstr(low, "gb18030") || strstr(low, "gb2312")) return FB2_ENC_GBK;
    if (strstr(low, "iso-8859-1") || strstr(low, "latin1") || strstr(low, "windows-1252")) return FB2_ENC_LATIN1;
    return FB2_ENC_UTF8;
}

static bool fb2_extract_attr(const char *tag, size_t tag_len, const char *attr, char *out, size_t cap) {
    if (!out || !cap) return false;
    out[0] = 0;
    size_t alen = strlen(attr);
    for (size_t i = 0; i + alen + 2 < tag_len; ++i) {
        bool boundary = (i == 0) || isspace((unsigned char)tag[i - 1]) || tag[i - 1] == ':';
        if (!boundary || strncasecmp(tag + i, attr, alen) != 0) continue;
        size_t j = i + alen;
        while (j < tag_len && isspace((unsigned char)tag[j])) ++j;
        if (j >= tag_len || tag[j] != '=') continue;
        ++j;
        while (j < tag_len && isspace((unsigned char)tag[j])) ++j;
        if (j >= tag_len || (tag[j] != '"' && tag[j] != '\'')) continue;
        char q = tag[j++];
        size_t start = j;
        while (j < tag_len && tag[j] != q) ++j;
        fb2_copy_utf8(out, cap, tag + start, j - start);
        return true;
    }
    return false;
}

static void fb2_decode_entities_inplace(char *s) {
    char *r = s, *w = s;
    while (*r) {
        if (*r != '&') { *w++ = *r++; continue; }
        if (!strncmp(r, "&lt;", 4)) { *w++ = '<'; r += 4; }
        else if (!strncmp(r, "&gt;", 4)) { *w++ = '>'; r += 4; }
        else if (!strncmp(r, "&amp;", 5)) { *w++ = '&'; r += 5; }
        else if (!strncmp(r, "&quot;", 6)) { *w++ = '"'; r += 6; }
        else if (!strncmp(r, "&apos;", 6)) { *w++ = '\''; r += 6; }
        else *w++ = *r++;
    }
    *w = 0;
}

static void fb2_strip_tags_text(const char *xml, size_t len, fb2_encoding_t enc, char *out, size_t cap) {
    if (!out || !cap) return;
    out[0] = 0;
    size_t ulen = 0;
    char *utf = fb2_to_utf8(xml, len, enc, &ulen);
    if (!utf) return;
    bool in_tag = false;
    size_t used = 0;
    bool last_sp = true;
    for (size_t i = 0; i < ulen && used + 1 < cap; ++i) {
        unsigned char c = (unsigned char)utf[i];
        if (c == '<') { in_tag = true; if (!last_sp) { out[used++] = ' '; last_sp = true; } continue; }
        if (c == '>') { in_tag = false; continue; }
        if (in_tag) continue;
        if (c <= ' ') { if (!last_sp) { out[used++] = ' '; last_sp = true; } continue; }
        out[used++] = (char)c;
        last_sp = false;
    }
    out[used] = 0;
    free(utf);
    fb2_decode_entities_inplace(out);
    fb2_trim_ws(out);
}

static const char *fb2_find_tag_ci(const char *buf, size_t len, const char *needle) {
    size_t nlen = strlen(needle);
    if (!nlen || len < nlen) return NULL;
    for (size_t i = 0; i + nlen <= len; ++i) {
        if (tolower((unsigned char)buf[i]) != tolower((unsigned char)needle[0])) continue;
        if (!strncasecmp(buf + i, needle, nlen)) return buf + i;
    }
    return NULL;
}

static void fb2_parse_metadata_buf(const char *buf, size_t len, fb2_encoding_t enc,
                                   char *title, size_t title_cap,
                                   char *author, size_t author_cap,
                                   char *cover_id, size_t cover_cap) {
    if (title && title_cap) title[0] = 0;
    if (author && author_cap) author[0] = 0;
    if (cover_id && cover_cap) cover_id[0] = 0;
    const char *ti = fb2_find_tag_ci(buf, len, "<title-info");
    if (!ti) return;
    const char *ti_end = fb2_find_tag_ci(ti, len - (size_t)(ti - buf), "</title-info>");
    size_t ti_len = ti_end ? (size_t)(ti_end - ti) : len - (size_t)(ti - buf);
    if (title && title_cap) {
        const char *bt = fb2_find_tag_ci(ti, ti_len, "<book-title>");
        if (bt) {
            bt += 12;
            const char *bte = fb2_find_tag_ci(bt, ti_len - (size_t)(bt - ti), "</book-title>");
            if (bte) fb2_strip_tags_text(bt, (size_t)(bte - bt), enc, title, title_cap);
        }
    }
    if (author && author_cap) {
        const char *au = fb2_find_tag_ci(ti, ti_len, "<author>");
        if (au) {
            const char *aue = fb2_find_tag_ci(au, ti_len - (size_t)(au - ti), "</author>");
            if (aue) {
                char fn[48] = {0}, mn[48] = {0}, ln[48] = {0};
                size_t alen = (size_t)(aue - au);
                const char *p, *pe;
                if ((p = fb2_find_tag_ci(au, alen, "<first-name>")) &&
                    (pe = fb2_find_tag_ci(p + 12, alen - (size_t)(p + 12 - au), "</first-name>")))
                    fb2_strip_tags_text(p + 12, (size_t)(pe - (p + 12)), enc, fn, sizeof(fn));
                if ((p = fb2_find_tag_ci(au, alen, "<middle-name>")) &&
                    (pe = fb2_find_tag_ci(p + 13, alen - (size_t)(p + 13 - au), "</middle-name>")))
                    fb2_strip_tags_text(p + 13, (size_t)(pe - (p + 13)), enc, mn, sizeof(mn));
                if ((p = fb2_find_tag_ci(au, alen, "<last-name>")) &&
                    (pe = fb2_find_tag_ci(p + 11, alen - (size_t)(p + 11 - au), "</last-name>")))
                    fb2_strip_tags_text(p + 11, (size_t)(pe - (p + 11)), enc, ln, sizeof(ln));
                char combined[160] = {0};
                if (fn[0]) snprintf(combined, sizeof(combined), "%s", fn);
                if (mn[0]) snprintf(combined + strlen(combined), sizeof(combined) - strlen(combined), "%s%s", combined[0] ? " " : "", mn);
                if (ln[0]) snprintf(combined + strlen(combined), sizeof(combined) - strlen(combined), "%s%s", combined[0] ? " " : "", ln);
                if (!combined[0]) fb2_strip_tags_text(au + 8, alen > 8 ? alen - 8 : 0, enc, combined, sizeof(combined));
                fb2_copy_utf8(author, author_cap, combined, strlen(combined));
            }
        }
    }
    if (cover_id && cover_cap) {
        const char *cp = fb2_find_tag_ci(ti, ti_len, "<coverpage");
        if (cp) {
            const char *cpe = fb2_find_tag_ci(cp, ti_len - (size_t)(cp - ti), "</coverpage>");
            size_t clen = cpe ? (size_t)(cpe - cp) : ti_len - (size_t)(cp - ti);
            const char *img = fb2_find_tag_ci(cp, clen, "<image");
            if (img) {
                const char *imge = memchr(img, '>', clen - (size_t)(img - cp));
                if (imge) {
                    char href[112];
                    if (fb2_extract_attr(img, (size_t)(imge - img), "href", href, sizeof(href))) {
                        const char *id = href[0] == '#' ? href + 1 : href;
                        fb2_copy_utf8(cover_id, cover_cap, id, strlen(id));
                    }
                }
            }
        }
    }
}

static bool fb2_add_chapter(book_fb2_t *book, uint32_t start, uint32_t end, const char *title) {
    if (end <= start || book->chapter_count >= FB2_MAX_CHAPTERS) return false;
    fb2_chapter_t *grown = fb2_realloc(book->chapters, (book->chapter_count + 1) * sizeof(*grown));
    if (!grown) return false;
    book->chapters = grown;
    fb2_chapter_t *ch = &book->chapters[book->chapter_count++];
    ch->start = start;
    ch->end = end;
    ch->cumulative = book->total_bytes;
    book->total_bytes += end - start;
    if (title && title[0]) snprintf(ch->title, sizeof(ch->title), "%s", title);
    else snprintf(ch->title, sizeof(ch->title), "第 %u 节", (unsigned)book->chapter_count);
    return true;
}

static bool fb2_add_binary(book_fb2_t *book, const char *id, uint32_t start, uint32_t end, bool is_png) {
    if (!id[0] || end <= start || book->binary_count >= FB2_MAX_BINARIES) return false;
    fb2_binary_t *grown = fb2_realloc(book->binaries, (book->binary_count + 1) * sizeof(*grown));
    if (!grown) return false;
    book->binaries = grown;
    fb2_binary_t *b = &book->binaries[book->binary_count++];
    fb2_copy_utf8(b->id, sizeof(b->id), id, strlen(id));
    b->start = start;
    b->end = end;
    b->is_png = is_png;
    return true;
}

// 简易单次状态机流式扫描 FB2 的 <section> 和 <binary>，支持大文件而无需整文件载入 RAM。
static esp_err_t fb2_index_file(book_fb2_t *book) {
    char *buf = fb2_malloc(16384);
    if (!buf) return ESP_ERR_NO_MEM;
    if (fseek(book->file, 0, SEEK_SET) != 0) { free(buf); return ESP_FAIL; }
    uint32_t pos = 0;
    size_t carry = 0;
    bool in_body = false, first_body_done = false, in_notes_body = false, in_bin = false;
    int sec_depth = 0;
    uint32_t sec_starts[16] = {0};
    bool sec_has_child[16] = {0};
    uint32_t body_start = 0, body_end = 0, notes_start = 0;
    char cur_bin_id[96] = {0};
    bool cur_bin_png = false;
    uint32_t cur_bin_start = 0;

    for (;;) {
        size_t got = fread(buf + carry, 1, 16383 - carry, book->file);
        if (!got) break;
        size_t avail = carry + got;
        buf[avail] = 0;
        const char *p = buf, *end = buf + avail;
        while (p < end) {
            const char *lt = memchr(p, '<', (size_t)(end - p));
            if (!lt) { p = end; break; }
            const char *gt = memchr(lt, '>', (size_t)(end - lt));
            if (!gt) {
                carry = (size_t)(end - lt);
                if (carry > 4096) { carry = 0; p = end; break; }
                memmove(buf, lt, carry);
                pos += (uint32_t)(lt - buf);
                goto next_chunk;
            }
            uint32_t tag_off = pos + (uint32_t)(lt - buf);
            uint32_t after_off = pos + (uint32_t)(gt + 1 - buf);
            size_t tlen = (size_t)(gt - lt + 1);
            if (!in_bin) {
                if (!first_body_done && tlen >= 5 && !strncasecmp(lt, "<body", 5) &&
                    (lt[5] == '>' || isspace((unsigned char)lt[5]))) {
                    in_body = true;
                    body_start = after_off;
                } else if (first_body_done && !in_notes_body && tlen >= 5 && !strncasecmp(lt, "<body", 5) &&
                           isspace((unsigned char)lt[5])) {
                    char bname[48];
                    if (fb2_extract_attr(lt, tlen, "name", bname, sizeof(bname)) &&
                        (!strcasecmp(bname, "notes") || !strcasecmp(bname, "footnotes") ||
                         !strcasecmp(bname, "comments"))) {
                        in_notes_body = true;
                        notes_start = after_off;
                    }
                } else if (in_notes_body && tlen >= 7 && !strncasecmp(lt, "</body>", 7)) {
                    in_notes_body = false;
                    if (book->note_body_count < 4 && tag_off > notes_start)
                        book->note_bodies[book->note_body_count++] = (fb2_range_t){notes_start, tag_off};
                } else if (in_body && tlen >= 7 && !strncasecmp(lt, "</body>", 7)) {
                    in_body = false;
                    first_body_done = true;
                    body_end = tag_off;
                } else if (in_body && tlen >= 8 && !strncasecmp(lt, "<section", 8) &&
                           (lt[8] == '>' || isspace((unsigned char)lt[8]))) {
                    if (sec_depth > 0 && sec_depth <= 16) sec_has_child[sec_depth - 1] = true;
                    if (sec_depth < 16) {
                        sec_starts[sec_depth] = after_off;
                        sec_has_child[sec_depth] = false;
                    }
                    ++sec_depth;
                } else if (in_body && sec_depth > 0 && tlen >= 10 && !strncasecmp(lt, "</section>", 10)) {
                    --sec_depth;
                    if (sec_depth < 16 && !sec_has_child[sec_depth]) {
                        fb2_add_chapter(book, sec_starts[sec_depth], tag_off, NULL);
                    }
                } else if (tlen >= 7 && !strncasecmp(lt, "<binary", 7) &&
                           isspace((unsigned char)lt[7])) {
                    char ct[64] = {0};
                    fb2_extract_attr(lt, tlen, "id", cur_bin_id, sizeof(cur_bin_id));
                    fb2_extract_attr(lt, tlen, "content-type", ct, sizeof(ct));
                    cur_bin_png = strstr(ct, "png") != NULL;
                    cur_bin_start = after_off;
                    in_bin = true;
                }
            } else if (tlen >= 9 && !strncasecmp(lt, "</binary>", 9)) {
                (void)fb2_add_binary(book, cur_bin_id, cur_bin_start, tag_off, cur_bin_png);
                in_bin = false;
                cur_bin_id[0] = 0;
            }
            p = gt + 1;
        }
        carry = 0;
        pos += (uint32_t)avail;
    next_chunk:
        continue;
    }
    free(buf);

    if (!book->chapter_count && body_end > body_start)
        fb2_add_chapter(book, body_start, body_end, book->title);
    if (!book->chapter_count) return ESP_ERR_INVALID_RESPONSE;

    // 仅为每章提取前 1024 字节里的 <title>
    char head[1024];
    for (size_t i = 0; i < book->chapter_count; ++i) {
        fb2_chapter_t *ch = &book->chapters[i];
        size_t span = ch->end - ch->start;
        if (span > sizeof(head) - 1) span = sizeof(head) - 1;
        if (fseek(book->file, (long)ch->start, SEEK_SET) == 0 &&
            fread(head, 1, span, book->file) == span) {
            head[span] = 0;
            const char *t = fb2_find_tag_ci(head, span, "<title>");
            if (t) {
                t += 7;
                const char *te = fb2_find_tag_ci(t, span - (size_t)(t - head), "</title>");
                if (te) {
                    char extracted[128];
                    fb2_strip_tags_text(t, (size_t)(te - t), book->encoding, extracted, sizeof(extracted));
                    if (extracted[0]) snprintf(ch->title, sizeof(ch->title), "%s", extracted);
                }
            }
        }
    }
    return ESP_OK;
}

static int fb2_b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static esp_err_t fb2_decode_binary(FILE *f, const fb2_binary_t *bin,
                                   uint8_t **data, size_t *size, bool *is_png, size_t budget) {
    *data = NULL; *size = 0; *is_png = bin->is_png;
    size_t raw_len = bin->end - bin->start;
    size_t est = (raw_len * 3) / 4 + 4;
    if (!raw_len || est > budget || est > 4u * 1024u * 1024u) return ESP_ERR_NO_MEM;
    uint8_t *out = fb2_malloc(est);
    if (!out) return ESP_ERR_NO_MEM;
    if (fseek(f, (long)bin->start, SEEK_SET) != 0) { free(out); return ESP_FAIL; }
    char chunk[1024];
    size_t left = raw_len, out_n = 0;
    int q[4], qn = 0;
    while (left > 0) {
        size_t want = left < sizeof(chunk) ? left : sizeof(chunk);
        size_t got = fread(chunk, 1, want, f);
        if (!got) break;
        left -= got;
        for (size_t i = 0; i < got; ++i) {
            unsigned char c = (unsigned char)chunk[i];
            if (c == '=') { qn = 0; continue; }
            int v = fb2_b64_val(c);
            if (v < 0) continue;
            q[qn++] = v;
            if (qn == 2) {
                if (out_n < est) out[out_n++] = (uint8_t)((q[0] << 2) | (q[1] >> 4));
            } else if (qn == 3) {
                if (out_n < est) out[out_n++] = (uint8_t)(((q[1] & 15) << 4) | (q[2] >> 2));
            } else if (qn == 4) {
                if (out_n < est) out[out_n++] = (uint8_t)(((q[2] & 3) << 6) | q[3]);
                qn = 0;
            }
        }
    }
    if (out_n < 8) { free(out); return ESP_ERR_INVALID_RESPONSE; }
    if (out[0] == 0x89 && out[1] == 'P' && out[2] == 'N' && out[3] == 'G') *is_png = true;
    else if (out[0] == 0xff && out[1] == 0xd8) *is_png = false;
    *data = out;
    *size = out_n;
    return ESP_OK;
}

esp_err_t book_fb2_open(const char *path, book_fb2_t **out) {
    if (!path || !out) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        (uint64_t)st.st_size > FB2_MAX_FILE_BYTES) return ESP_ERR_INVALID_SIZE;
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    book_fb2_t *book = fb2_malloc(sizeof(*book));
    if (!book) { fclose(f); return ESP_ERR_NO_MEM; }
    memset(book, 0, sizeof(*book));
    book->file = f;
    book->file_size = (uint32_t)st.st_size;

    size_t meta_len = book->file_size < FB2_META_SCAN_LIMIT ? book->file_size : FB2_META_SCAN_LIMIT;
    char *meta = fb2_malloc(meta_len + 1);
    if (!meta) { book_fb2_close(book); return ESP_ERR_NO_MEM; }
    if (fread(meta, 1, meta_len, f) != meta_len) { free(meta); book_fb2_close(book); return ESP_FAIL; }
    meta[meta_len] = 0;
    book->encoding = fb2_detect_encoding(meta, meta_len);
    fb2_parse_metadata_buf(meta, meta_len, book->encoding,
                           book->title, sizeof(book->title),
                           book->author, sizeof(book->author),
                           book->cover_id, sizeof(book->cover_id));
    free(meta);

    esp_err_t err = fb2_index_file(book);
    if (err != ESP_OK) { book_fb2_close(book); return err; }
    *out = book;
    return ESP_OK;
}

void book_fb2_close(book_fb2_t *book) {
    if (!book) return;
    if (book->file) fclose(book->file);
    free(book->chapters);
    free(book->binaries);
    free(book);
}

size_t book_fb2_chapter_count(const book_fb2_t *book) {
    return book ? book->chapter_count : 0;
}

esp_err_t book_fb2_chapter_title(const book_fb2_t *book, size_t index, char *buf, size_t cap) {
    if (!book || !buf || !cap || index >= book->chapter_count) return ESP_ERR_INVALID_ARG;
    int n = snprintf(buf, cap, "%s", book->chapters[index].title);
    return n >= 0 && (size_t)n < cap ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

// 从 FB2 章节 HTML 收集 "#id" 链接，再从 <body name="notes|footnotes|comments"> 提取注释文本。
// Collect "#id" anchors referenced in the chapter HTML and resolve them from FB2 note bodies.
#define FB2_EXT_NOTE_MAX 96u
#define FB2_NOTES_BODY_MAX (1024u * 1024u)
typedef struct {
    char href[72];
    char *text;
    size_t len;
} fb2_ext_note_t;

static size_t fb2_collect_notes(const book_fb2_t *book, const char *html, size_t hlen,
                                fb2_ext_note_t *ext, size_t max) {
    if (!book->note_body_count || !html || !hlen || !max) return 0;
    size_t count = 0;
    for (size_t i = 0; i + 4 < hlen && count < max; ++i) {
        if (html[i] != '<' || (html[i + 1] != 'a' && html[i + 1] != 'A') ||
            !isspace((unsigned char)html[i + 2])) continue;
        const char *gt = memchr(html + i + 2, '>', hlen - i - 2);
        if (!gt) break;
        size_t tlen = (size_t)(gt - (html + i) + 1);
        char href[72];
        if (fb2_extract_attr(html + i, tlen, "href", href, sizeof(href)) &&
            href[0] == '#' && href[1]) {
            bool dup = false;
            for (size_t k = 0; k < count && !dup; ++k) dup = !strcmp(ext[k].href, href);
            if (!dup) {
                snprintf(ext[count].href, sizeof(ext[count].href), "%s", href);
                ext[count].text = NULL;
                ext[count].len = 0;
                ++count;
            }
        }
        i = (size_t)(gt - html);
    }
    if (!count) return 0;
    for (size_t bi = 0; bi < book->note_body_count; ++bi) {
        size_t nlen = book->note_bodies[bi].end - book->note_bodies[bi].start;
        if (!nlen || nlen > FB2_NOTES_BODY_MAX) continue;
        char *raw = fb2_malloc(nlen + 1);
        if (!raw) continue;
        if (fseek(book->file, (long)book->note_bodies[bi].start, SEEK_SET) != 0 ||
            fread(raw, 1, nlen, book->file) != nlen) {
            free(raw);
            continue;
        }
        raw[nlen] = 0;
        size_t ulen = 0;
        char *utf = fb2_to_utf8(raw, nlen, book->encoding, &ulen);
        free(raw);
        if (!utf) continue;
        for (size_t k = 0; k < count; ++k) {
            if (ext[k].text) continue;
            size_t tlen = 0;
            char *text = html_extract_id_text(utf, ulen, ext[k].href + 1, &tlen);
            if (text && tlen >= 2 && tlen <= 8192) {
                ext[k].text = text;
                ext[k].len = tlen;
            } else {
                free(text);
            }
        }
        free(utf);
    }
    size_t used = 0;
    for (size_t k = 0; k < count; ++k) {
        if (!ext[k].text) continue;
        if (used != k) ext[used] = ext[k];
        ++used;
    }
    return used;
}

// 把 FB2 章节 XML 片段转成干净 HTML，直接复用现有的 html_to_blocks_with_css_notes() 排版内核。
esp_err_t book_fb2_load(book_fb2_t *book, size_t index, html_text_t *out) {
    if (!book || !out || index >= book->chapter_count) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    const fb2_chapter_t *ch = &book->chapters[index];
    size_t raw_len = ch->end - ch->start;
    if (raw_len > FB2_MAX_CHAPTER_BYTES) raw_len = FB2_MAX_CHAPTER_BYTES;
    char *raw = fb2_malloc(raw_len + 1);
    if (!raw) return ESP_ERR_NO_MEM;
    if (fseek(book->file, (long)ch->start, SEEK_SET) != 0 ||
        fread(raw, 1, raw_len, book->file) != raw_len) {
        free(raw);
        return ESP_FAIL;
    }
    raw[raw_len] = 0;
    size_t ulen = 0;
    char *utf = fb2_to_utf8(raw, raw_len, book->encoding, &ulen);
    free(raw);
    if (!utf) return ESP_ERR_NO_MEM;

    char *html = NULL;
    size_t hlen = 0, hcap = 0;
    bool in_title = false, in_subtitle = false;
    for (size_t i = 0; i < ulen;) {
        if (utf[i] != '<') {
            size_t j = i;
            while (j < ulen && utf[j] != '<') ++j;
            char *next = fb2_str_append(html, &hlen, &hcap, utf + i, j - i);
            if (!next) { free(html); free(utf); return ESP_ERR_NO_MEM; }
            html = next;
            i = j;
            continue;
        }
        const char *gt = memchr(utf + i, '>', ulen - i);
        if (!gt) break;
        const char *tag = utf + i;
        size_t tlen = (size_t)(gt - tag + 1);
        i += tlen;
        const char *rep = NULL;
        char img_buf[192];
        if (!strncasecmp(tag, "<title>", 7) || !strncasecmp(tag, "<title ", 7)) { in_title = true; rep = "<h1>"; }
        else if (!strncasecmp(tag, "</title>", 8)) { in_title = false; rep = "</h1>"; }
        else if (!strncasecmp(tag, "<subtitle", 9)) { in_subtitle = true; rep = "<h2>"; }
        else if (!strncasecmp(tag, "</subtitle>", 11)) { in_subtitle = false; rep = "</h2>"; }
        else if (!strncasecmp(tag, "<p>", 3) || !strncasecmp(tag, "<p ", 3)) {
            if (in_title || in_subtitle) rep = " ";
            else {
                char pid[68];
                if (fb2_extract_attr(tag, tlen, "id", pid, sizeof(pid)) && pid[0]) {
                    snprintf(img_buf, sizeof(img_buf), "<p id=\"%s\">", pid);
                    rep = img_buf;
                } else rep = "<p>";
            }
        }
        else if (!strncasecmp(tag, "</p>", 4)) rep = (in_title || in_subtitle) ? " " : "</p>";
        else if (!strncasecmp(tag, "<a ", 3) || !strncasecmp(tag, "<a\n", 3) || !strncasecmp(tag, "<a\t", 3)) {
            char href[72];
            if (fb2_extract_attr(tag, tlen, "href", href, sizeof(href)) && href[0] == '#' && href[1]) {
                snprintf(img_buf, sizeof(img_buf), "<a href=\"%s\">", href);
                rep = img_buf;
            }
        }
        else if (!strncasecmp(tag, "</a>", 4)) rep = "</a>";
        else if (!strncasecmp(tag, "<v>", 3) || !strncasecmp(tag, "<text-author", 12) || !strncasecmp(tag, "<date", 5)) rep = "<p>";
        else if (!strncasecmp(tag, "</v>", 4) || !strncasecmp(tag, "</text-author>", 14) || !strncasecmp(tag, "</date>", 7)) rep = "</p>";
        else if (!strncasecmp(tag, "<empty-line", 11)) rep = "<br/>";
        else if (!strncasecmp(tag, "<emphasis", 9)) rep = "<em>";
        else if (!strncasecmp(tag, "</emphasis>", 11)) rep = "</em>";
        else if (!strncasecmp(tag, "<strong", 7)) rep = "<strong>";
        else if (!strncasecmp(tag, "</strong>", 9)) rep = "</strong>";
        else if (!strncasecmp(tag, "<image", 6)) {
            char href[112];
            if (fb2_extract_attr(tag, tlen, "href", href, sizeof(href))) {
                const char *id = href[0] == '#' ? href + 1 : href;
                snprintf(img_buf, sizeof(img_buf), "<img src=\"%s\"/>", id);
                rep = img_buf;
            }
        }
        if (rep) {
            char *next = fb2_str_append(html, &hlen, &hcap, rep, strlen(rep));
            if (!next) { free(html); free(utf); return ESP_ERR_NO_MEM; }
            html = next;
        }
    }
    free(utf);
    fb2_ext_note_t *ext = NULL;
    html_ext_note_t *ext_map = NULL;
    size_t ext_count = 0;
    if (html && hlen && book->note_body_count) {
        ext = fb2_malloc(FB2_EXT_NOTE_MAX * sizeof(*ext));
        ext_map = ext ? fb2_malloc(FB2_EXT_NOTE_MAX * sizeof(*ext_map)) : NULL;
        if (ext && ext_map) {
            ext_count = fb2_collect_notes(book, html, hlen, ext, FB2_EXT_NOTE_MAX);
            for (size_t k = 0; k < ext_count; ++k)
                ext_map[k] = (html_ext_note_t){ext[k].href, ext[k].text, ext[k].len};
        }
    }
    esp_err_t err = html
        ? html_to_blocks_with_css_notes(html, hlen, NULL, 0, NULL, NULL, SIZE_MAX,
                                        ext_count ? ext_map : NULL, ext_count, NULL, out)
        : html_to_blocks("", 0, out);
    for (size_t k = 0; k < ext_count; ++k) free(ext[k].text);
    free(ext_map);
    free(ext);
    free(html);
    return err;
}

static const fb2_binary_t *fb2_find_binary(const book_fb2_t *book, const char *src) {
    if (!book || !src || !src[0]) return NULL;
    if (src[0] == '#') ++src;
    for (size_t i = 0; i < book->binary_count; ++i)
        if (!strcmp(book->binaries[i].id, src)) return &book->binaries[i];
    return NULL;
}

esp_err_t book_fb2_image_bounded(book_fb2_t *book, const char *src,
                                 uint8_t **data, size_t *size, bool *is_png, size_t budget) {
    const fb2_binary_t *bin = fb2_find_binary(book, src);
    if (!bin) return ESP_ERR_NOT_FOUND;
    return fb2_decode_binary(book->file, bin, data, size, is_png, budget);
}

esp_err_t book_fb2_image_dimensions(book_fb2_t *book, const char *src,
                                    unsigned *width, unsigned *height) {
    uint8_t *data = NULL; size_t size = 0; bool is_png = false;
    esp_err_t err = book_fb2_image_bounded(book, src, &data, &size, &is_png, 2u * 1024u * 1024u);
    if (err != ESP_OK) return err;
    bool ok = book_image_dimensions(data, size, is_png, width, height);
    free(data);
    return ok ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

uint32_t book_fb2_total_bytes(const book_fb2_t *book) { return book ? book->total_bytes : 0; }
uint32_t book_fb2_chapter_byte_offset(const book_fb2_t *book, size_t index) {
    return (book && index < book->chapter_count) ? book->chapters[index].cumulative : 0;
}

esp_err_t book_fb2_cover_bounded(const char *path, uint8_t **data, size_t *size,
                                 bool *is_png, size_t budget) {
    if (!path || !data || !size || !is_png) return ESP_ERR_INVALID_ARG;
    *data = NULL; *size = 0; *is_png = false;
    book_fb2_t *book = NULL;
    esp_err_t err = book_fb2_open(path, &book);
    if (err != ESP_OK) return err;
    const fb2_binary_t *bin = book->cover_id[0] ? fb2_find_binary(book, book->cover_id) : NULL;
    if (!bin && book->binary_count) bin = &book->binaries[0];
    err = bin ? fb2_decode_binary(book->file, bin, data, size, is_png, budget) : ESP_ERR_NOT_FOUND;
    book_fb2_close(book);
    return err;
}

esp_err_t book_fb2_metadata(const char *path, char *title, size_t title_cap,
                            char *author, size_t author_cap) {
    if (title && title_cap) title[0] = 0;
    if (author && author_cap) author[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    char *buf = fb2_malloc(FB2_META_SCAN_LIMIT + 1);
    if (!buf) { fclose(f); return ESP_ERR_NO_MEM; }
    size_t got = fread(buf, 1, FB2_META_SCAN_LIMIT, f);
    fclose(f);
    buf[got] = 0;
    fb2_encoding_t enc = fb2_detect_encoding(buf, got);
    fb2_parse_metadata_buf(buf, got, enc, title, title_cap, author, author_cap, NULL, 0);
    free(buf);
    return (title && title[0]) || (author && author[0]) ? ESP_OK : ESP_ERR_NOT_FOUND;
}
