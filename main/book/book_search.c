/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：全书流式搜索实现（按时间片推进、不破坏当前阅读状态、支持大单章流式 EPUB 与 TXT/FB2/MOBI）。
 * English: Incremental streaming full-book search engine across EPUB, TXT, FB2, and MOBI.
 */
#include "book_search.h"
#include "book_source.h"
#include "esp_heap_caps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_timer.h"
static inline int64_t search_now_us(void) { return esp_timer_get_time(); }
#else
#include <time.h>
static inline int64_t search_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000LL + (int64_t)ts.tv_nsec / 1000LL;
}
#endif

static inline uint8_t ascii_lower(uint8_t c) {
    return (c >= 'A' && c <= 'Z') ? (uint8_t)(c + 32u) : c;
}

static inline size_t utf8_char_len(uint8_t lead) {
    if (lead < 0x80u) return 1;
    if ((lead & 0xe0u) == 0xc0u) return 2;
    if ((lead & 0xf0u) == 0xe0u) return 3;
    if ((lead & 0xf8u) == 0xf0u) return 4;
    return 1;
}

static void clean_one_line(char *dst, size_t cap, const char *src) {
    if (!dst || !cap) return;
    size_t out = 0;
    bool gap = false;
    if (!src) { dst[0] = 0; return; }
    const uint8_t *p = (const uint8_t *)src;
    while (*p && out + 1 < cap) {
        uint8_t c = *p;
        if (c <= 0x20u || c == 0x7fu) { gap = out != 0; ++p; continue; }
        if (gap && out + 2 < cap) dst[out++] = ' ';
        gap = false;
        size_t n = utf8_char_len(c);
        size_t avail = 0;
        while (avail < n && p[avail]) ++avail;
        if (out + avail >= cap) break;
        memcpy(dst + out, p, avail);
        out += avail;
        p += avail;
    }
    while (out && dst[out - 1] == ' ') --out;
    dst[out] = 0;
}

static bool match_at(const char *hay, size_t pos, size_t len, const char *q, size_t qlen) {
    if (!qlen || pos + qlen > len) return false;
    if (((uint8_t)hay[pos] & 0xc0u) == 0x80u) return false;
    for (size_t i = 0; i < qlen; ++i) {
        if (ascii_lower((uint8_t)hay[pos + i]) != ascii_lower((uint8_t)q[i])) return false;
    }
    return true;
}

static void append_ellipsis(char *out, size_t *out_len, size_t cap) {
    static const char k_ell[] = "\xe2\x80\xa6";
    if (*out_len + 3 < cap) {
        memcpy(out + *out_len, k_ell, 3);
        *out_len += 3;
    }
}

static bool is_fullwidth_space(const char *s, size_t pos, size_t len) {
    return pos + 3 <= len && (uint8_t)s[pos] == 0xe3u &&
           (uint8_t)s[pos + 1] == 0x80u && (uint8_t)s[pos + 2] == 0x80u;
}

static void build_snippet(const char *utf8, size_t len, size_t match_pos, size_t qlen,
                          const char *prefix, char *out, size_t cap,
                          uint8_t *out_ms, uint8_t *out_ml) {
    if (!out || !cap) return;
    out[0] = 0;
    *out_ms = 0;
    *out_ml = 0;
    size_t used = 0;
    bool prev_space = true;

    if (prefix && *prefix) {
        size_t plen = strlen(prefix);
        if (plen < cap - 1) {
            memcpy(out, prefix, plen);
            used = plen;
            prev_space = false;
        }
    }

    size_t left_budget = prefix ? 18u : 30u;
    size_t left = match_pos > left_budget ? match_pos - left_budget : 0;
    while (left < match_pos && ((uint8_t)utf8[left] & 0xc0u) == 0x80u) ++left;
    // 若左侧预算内遇到换行，从该行行首开始更整洁。/ Prefer starting at a recent line break.
    for (size_t k = match_pos; k > left; --k) {
        if (utf8[k - 1] == '\n' || utf8[k - 1] == '\r') { left = k; break; }
    }
    while (left < match_pos) {
        uint8_t c = (uint8_t)utf8[left];
        if (c <= 0x20u || c == 0x7fu) { ++left; continue; }
        if (is_fullwidth_space(utf8, left, match_pos)) { left += 3; continue; }
        break;
    }
    if (!prefix && left > 0 && utf8[left - 1] != '\n' && utf8[left - 1] != '\r') {
        append_ellipsis(out, &used, cap);
        prev_space = false;
    }

    // 左侧上下文 / Left context
    for (size_t i = left; i < match_pos && used + 1 < cap;) {
        uint8_t c = (uint8_t)utf8[i];
        if (c <= 0x20u || c == 0x7fu) {
            if (!prev_space && used + 2 < cap) { out[used++] = ' '; prev_space = true; }
            ++i;
            continue;
        }
        if (is_fullwidth_space(utf8, i, match_pos)) {
            if (!prev_space && used + 2 < cap) { out[used++] = ' '; prev_space = true; }
            i += 3;
            continue;
        }
        size_t n = utf8_char_len(c);
        if (i + n > match_pos) break;
        if (used + n + 4 >= cap) break;
        memcpy(out + used, utf8 + i, n);
        used += n;
        prev_space = false;
        i += n;
    }

    // 命中关键词 / Matched keyword
    size_t ms = used;
    size_t match_end = match_pos + qlen;
    if (match_end > len) match_end = len;
    for (size_t i = match_pos; i < match_end && used + 1 < cap;) {
        uint8_t c = (uint8_t)utf8[i];
        if (c < 0x20u || c == 0x7fu) {
            if (used + 2 < cap) out[used++] = ' ';
            ++i;
            continue;
        }
        size_t n = utf8_char_len(c);
        if (i + n > match_end) n = match_end - i;
        if (used + n >= cap) break;
        memcpy(out + used, utf8 + i, n);
        used += n;
        i += n;
    }
    size_t ml = used - ms;
    prev_space = false;

    // 右侧上下文 / Right context
    size_t right_end = match_end;
    bool hit_tail_more = false;
    for (size_t i = match_end; i < len;) {
        uint8_t c = (uint8_t)utf8[i];
        if (c == '\r' || c == '\n') {
            // 已有足够右侧上下文时在段尾自然收束；否则折成空格继续。
            if (used > ms + ml + 42u) { right_end = i; break; }
            if (!prev_space && used + 5 < cap) { out[used++] = ' '; prev_space = true; }
            ++i;
            continue;
        }
        if (c <= 0x20u || c == 0x7fu) {
            if (!prev_space && used + 5 < cap) { out[used++] = ' '; prev_space = true; }
            ++i;
            continue;
        }
        if (is_fullwidth_space(utf8, i, len)) {
            if (!prev_space && used + 5 < cap) { out[used++] = ' '; prev_space = true; }
            i += 3;
            continue;
        }
        size_t n = utf8_char_len(c);
        if (i + n > len) break;
        if (used + n + 4 >= cap) { hit_tail_more = true; break; }
        memcpy(out + used, utf8 + i, n);
        used += n;
        prev_space = false;
        i += n;
        right_end = i;
    }
    while (used > ms + ml && out[used - 1] == ' ') --used;
    if (hit_tail_more && right_end < len) append_ellipsis(out, &used, cap);
    out[used] = 0;

    *out_ms = ms <= UINT8_MAX ? (uint8_t)ms : 0;
    *out_ml = ml <= UINT8_MAX ? (uint8_t)ml : 0;
}

static uint8_t calc_percent(const book_search_t *s, size_t chapter,
                            size_t byte_off, size_t text_len, uint32_t source_off) {
    uint32_t total = s->total_bytes;
    if (!total) {
        if (s->total_chapters <= 1) return 0;
        uint64_t pct = ((uint64_t)chapter * 100u + (s->total_chapters - 1u) / 2u) / (s->total_chapters - 1u);
        return pct > 100u ? 100u : (uint8_t)pct;
    }
    uint32_t ch_start = book_chapter_byte_offset(chapter);
    uint32_t ch_end = (chapter + 1u < s->total_chapters) ? book_chapter_byte_offset(chapter + 1u) : total;
    uint32_t ch_span = ch_end > ch_start ? ch_end - ch_start : 0;
    uint64_t delta = 0;
    if (source_off != UINT32_MAX) {
        delta = source_off < ch_span ? source_off : ch_span;
    } else if (text_len > 0) {
        uint64_t off = byte_off < text_len ? byte_off : text_len;
        delta = (off * ch_span) / text_len;
    }
    uint64_t pos = (uint64_t)ch_start + delta;
    if (pos > total) pos = total;
    uint64_t pct = (pos * 100u + total / 2u) / total;
    return pct > 100u ? 100u : (uint8_t)pct;
}

static bool push_hit(book_search_t *s, const book_search_hit_t *hit) {
    if (!s->hits || s->count >= s->capacity) {
        s->truncated = true;
        s->running = false;
        return false;
    }
    s->hits[s->count++] = *hit;
    ++s->chapter_hits;
    if (s->count >= s->capacity) {
        s->truncated = true;
        s->running = false;
        return false;
    }
    return s->chapter_hits < s->per_chapter_cap;
}

static bool is_duplicate_heading_hit(const book_search_t *s, size_t chapter,
                                     const char *utf8, size_t len, size_t pos,
                                     uint32_t src_off) {
    if (!s->count) return false;
    // 检查当前章最近添加的章题命中，避免同一标题行重复出现一次章题、一次正文。
    // Avoid reporting the exact same chapter heading line twice (once as title, once as body).
    for (size_t i = s->count; i > 0; --i) {
        const book_search_hit_t *prev = &s->hits[i - 1];
        if (prev->chapter != (uint16_t)chapter) break;
        if (prev->chapter_occ != 0) continue;
        if (src_off != UINT32_MAX && prev->source_offset != UINT32_MAX) {
            if (src_off >= prev->source_offset && src_off - prev->source_offset < 96u) return true;
        }
        // TXT / 无 source_offset 时对比所在整行是否与该章题完全一致。
        size_t ls = pos;
        while (ls > 0 && utf8[ls - 1] != '\n' && utf8[ls - 1] != '\r') --ls;
        size_t le = pos;
        while (le < len && utf8[le] != '\n' && utf8[le] != '\r') ++le;
        if (le > ls && le - ls < BOOK_SEARCH_TITLE_CAP + 16u) {
            char line[BOOK_SEARCH_TITLE_CAP];
            size_t copy_n = le - ls;
            if (copy_n >= sizeof(line)) copy_n = sizeof(line) - 1;
            char raw_line[BOOK_SEARCH_TITLE_CAP];
            memcpy(raw_line, utf8 + ls, copy_n);
            raw_line[copy_n] = 0;
            clean_one_line(line, sizeof(line), raw_line);
            if (line[0] && !strcmp(line, prev->title)) return true;
        }
    }
    return false;
}

typedef struct {
    book_search_t *s;
    size_t chapter;
} chunk_ctx_t;

static bool search_chunk_cb(const char *utf8, size_t len,
                            const uint32_t *source_offsets,
                            size_t chunk_base_offset,
                            size_t scan_start, size_t scan_limit,
                            void *user) {
    chunk_ctx_t *ctx = (chunk_ctx_t *)user;
    book_search_t *s = ctx->s;
    if (!s->running || s->count >= s->capacity || s->chapter_hits >= s->per_chapter_cap) return false;
    if (!utf8 || !len || !s->query_len || scan_limit > len) return true;
    const uint8_t q0 = ascii_lower((uint8_t)s->query[0]);

    for (size_t pos = scan_start; pos < scan_limit && pos + s->query_len <= len;) {
        if (ascii_lower((uint8_t)utf8[pos]) != q0 || !match_at(utf8, pos, len, s->query, s->query_len)) {
            ++pos;
            continue;
        }
        uint32_t src_off = source_offsets ? source_offsets[pos] : UINT32_MAX;
        size_t byte_off = source_offsets ? 0 : (chunk_base_offset + pos);
        if (is_duplicate_heading_hit(s, ctx->chapter, utf8, len, pos, src_off)) {
            pos += s->query_len;
            continue;
        }
        book_search_hit_t hit;
        memset(&hit, 0, sizeof(hit));
        hit.chapter = (uint16_t)ctx->chapter;
        hit.chapter_occ = (uint16_t)(++s->chapter_body_hits);
        hit.offset = (uint32_t)byte_off;
        hit.source_offset = src_off;
        hit.percent = calc_percent(s, ctx->chapter, byte_off, len, src_off);
        char raw_title[160] = "";
        (void)book_source_search_title(ctx->chapter, byte_off,
                                       src_off == UINT32_MAX ? SIZE_MAX : (size_t)src_off,
                                       raw_title, sizeof(raw_title));
        clean_one_line(hit.title, sizeof(hit.title), raw_title);
        if (!hit.title[0]) snprintf(hit.title, sizeof(hit.title), "第 %u 节", (unsigned)ctx->chapter + 1);
        build_snippet(utf8, len, pos, s->query_len, NULL,
                      hit.snippet, sizeof(hit.snippet), &hit.match_start, &hit.match_len);
        if (!push_hit(s, &hit)) return false;
        pos += s->query_len;
    }
    return s->running && s->count < s->capacity && s->chapter_hits < s->per_chapter_cap;
}

static void scan_chapter_titles(book_search_t *s, size_t chapter) {
    if (!s->running || s->count >= s->capacity || s->chapter_hits >= s->per_chapter_cap) return;
    if (s->nav_count > 0) {
        while (s->nav_cursor < s->nav_count) {
            size_t nav_ch = book_navigation_chapter(s->nav_cursor);
            if (nav_ch == SIZE_MAX || nav_ch < chapter) { ++s->nav_cursor; continue; }
            if (nav_ch > chapter) break;
            size_t pos = s->nav_cursor++;
            char raw[160] = "", clean[BOOK_SEARCH_TITLE_CAP] = "";
            if (book_navigation_title(pos, raw, sizeof(raw)) != ESP_OK || !raw[0]) continue;
            clean_one_line(clean, sizeof(clean), raw);
            size_t clen = strlen(clean);
            if (clen < s->query_len) continue;
            for (size_t k = 0; k + s->query_len <= clen; ++k) {
                if (!match_at(clean, k, clen, s->query, s->query_len)) continue;
                size_t nav_off = book_navigation_source_offset(pos);
                uint32_t src_off = (nav_off == SIZE_MAX || nav_off > UINT32_MAX) ? UINT32_MAX : (uint32_t)nav_off;
                book_search_hit_t hit;
                memset(&hit, 0, sizeof(hit));
                hit.chapter = (uint16_t)chapter;
                hit.chapter_occ = 0;
                hit.offset = 0;
                hit.source_offset = src_off;
                hit.percent = calc_percent(s, chapter, 0, 0, src_off);
                snprintf(hit.title, sizeof(hit.title), "%s", clean);
                build_snippet(clean, clen, k, s->query_len, "【章题】",
                              hit.snippet, sizeof(hit.snippet), &hit.match_start, &hit.match_len);
                if (!push_hit(s, &hit)) return;
                break;
            }
        }
        return;
    }
    char raw[160] = "", clean[BOOK_SEARCH_TITLE_CAP] = "";
    if (book_chapter_title(chapter, raw, sizeof(raw)) != ESP_OK || !raw[0]) return;
    clean_one_line(clean, sizeof(clean), raw);
    size_t clen = strlen(clean);
    if (clen < s->query_len) return;
    for (size_t k = 0; k + s->query_len <= clen; ++k) {
        if (!match_at(clean, k, clen, s->query, s->query_len)) continue;
        book_search_hit_t hit;
        memset(&hit, 0, sizeof(hit));
        hit.chapter = (uint16_t)chapter;
        hit.chapter_occ = 0;
        hit.offset = 0;
        hit.source_offset = UINT32_MAX;
        hit.percent = calc_percent(s, chapter, 0, 0, UINT32_MAX);
        snprintf(hit.title, sizeof(hit.title), "%s", clean);
        build_snippet(clean, clen, k, s->query_len, "【章题】",
                      hit.snippet, sizeof(hit.snippet), &hit.match_start, &hit.match_len);
        (void)push_hit(s, &hit);
        break;
    }
}

static void finish_chapter(book_search_t *s) {
    if (s->stream_ctx) {
        book_source_search_stream_close((book_source_search_stream_t *)s->stream_ctx);
        s->stream_ctx = NULL;
    }
    ++s->next_chapter;
    ++s->scanned_chapters;
    s->chapter_hits = 0;
    s->chapter_body_hits = 0;
    s->chapter_titles_done = false;
    if (s->next_chapter < s->total_chapters) {
        uint32_t next_off = book_chapter_byte_offset(s->next_chapter);
        if (next_off > s->scanned_bytes) s->scanned_bytes = next_off;
    } else {
        s->scanned_bytes = s->total_bytes;
        s->running = false;
    }
}

void book_search_init(book_search_t *s) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
}

void book_search_reset(book_search_t *s) {
    if (!s) return;
    if (s->stream_ctx) {
        book_source_search_stream_close((book_source_search_stream_t *)s->stream_ctx);
        s->stream_ctx = NULL;
    }
    free(s->hits);
    memset(s, 0, sizeof(*s));
}

void book_search_stop(book_search_t *s) {
    if (!s || !s->running) return;
    if (s->stream_ctx) {
        book_source_search_stream_close((book_source_search_stream_t *)s->stream_ctx);
        s->stream_ctx = NULL;
    }
    s->running = false;
    s->stopped = true;
}

esp_err_t book_search_start(book_search_t *s, const char *query) {
    if (!s || !query) return ESP_ERR_INVALID_ARG;
    const char *start = query;
    while (*start && ((uint8_t)*start <= 0x20u)) ++start;
    size_t len = strlen(start);
    while (len && ((uint8_t)start[len - 1] <= 0x20u)) --len;
    if (len > BOOK_SEARCH_QUERY_MAX) {
        len = BOOK_SEARCH_QUERY_MAX;
        while (len && ((uint8_t)start[len] & 0xc0u) == 0x80u) --len;
    }
    if (!len) return ESP_ERR_INVALID_ARG;

    book_search_reset(s);
    memcpy(s->query, start, len);
    s->query[len] = 0;
    s->query_len = len;
    s->total_chapters = book_chapter_count();
    s->total_bytes = book_total_bytes();
    s->nav_count = book_navigation_count();
    if (!s->total_chapters) {
        s->running = false;
        return ESP_OK;
    }
    s->hits = heap_caps_malloc(BOOK_SEARCH_MAX_RESULTS * sizeof(*s->hits),
                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s->hits) {
        s->error = ESP_ERR_NO_MEM;
        return ESP_ERR_NO_MEM;
    }
    s->capacity = BOOK_SEARCH_MAX_RESULTS;
    s->per_chapter_cap = s->total_chapters <= 1u ? BOOK_SEARCH_MAX_RESULTS
                       : (s->total_chapters <= 8u ? 32u : 12u);
    s->running = true;
    return ESP_OK;
}

bool book_search_step(book_search_t *s, int64_t budget_us) {
    if (!s || !s->running) return false;
    if (budget_us <= 0) budget_us = 100000;
    const int64_t t0 = search_now_us();

    while (s->running && s->next_chapter < s->total_chapters) {
        size_t ch = s->next_chapter;
        if (!s->chapter_titles_done) {
            scan_chapter_titles(s, ch);
            s->chapter_titles_done = true;
            if (!s->running) break;
            if (s->chapter_hits >= s->per_chapter_cap) {
                finish_chapter(s);
                if (search_now_us() - t0 >= budget_us) break;
                continue;
            }
        }

        chunk_ctx_t ctx = {.s = s, .chapter = ch};
        if (book_kind() == BOOK_KIND_EPUB) {
            if (!s->stream_ctx) {
                book_source_search_stream_t *stream = NULL;
                esp_err_t err = book_source_search_stream_open(ch, &stream);
                if (err == ESP_ERR_NO_MEM) {
                    s->error = err;
                    book_search_stop(s);
                    break;
                }
                if (err != ESP_OK || !stream) {
                    finish_chapter(s);
                    if (search_now_us() - t0 >= budget_us) break;
                    continue;
                }
                s->stream_ctx = stream;
            }
            size_t adv = 0;
            int step = book_source_search_stream_step((book_source_search_stream_t *)s->stream_ctx,
                                                      64u * 1024u, search_chunk_cb, &ctx, &adv);
            uint64_t next_bytes = (uint64_t)s->scanned_bytes + adv;
            s->scanned_bytes = next_bytes > s->total_bytes ? s->total_bytes : (uint32_t)next_bytes;
            if (step <= 0) finish_chapter(s);
        } else {
            size_t text_len = 0;
            esp_err_t err = book_source_search_chapter(ch, search_chunk_cb, &ctx, &text_len);
            if (err == ESP_ERR_NO_MEM) {
                s->error = err;
                book_search_stop(s);
                break;
            }
            finish_chapter(s);
        }
        if (search_now_us() - t0 >= budget_us) break;
    }

    if (s->running && s->next_chapter >= s->total_chapters) {
        s->running = false;
        s->scanned_bytes = s->total_bytes;
    }
    return s->running;
}
