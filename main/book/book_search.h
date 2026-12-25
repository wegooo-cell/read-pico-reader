/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：全书流式搜索接口（支持 TXT / EPUB / FB2 / MOBI，不修改当前阅读状态）。
 * English: Streaming full-book search engine (TXT / EPUB / FB2 / MOBI, non-mutating).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define BOOK_SEARCH_MAX_RESULTS 100
#define BOOK_SEARCH_QUERY_MAX 64
#define BOOK_SEARCH_TITLE_CAP 96
#define BOOK_SEARCH_SNIPPET_CAP 144

typedef struct {
    uint16_t chapter;       ///< 书源章节索引 / Source chapter index
    uint16_t chapter_occ;   ///< 0=章题命中，>=1=本章第N处正文命中 / 0=title hit, >=1=body hit index
    uint32_t offset;        ///< 正文 UTF-8 字节偏移（TXT/FB2/MOBI）/ Chapter UTF-8 byte offset
    uint32_t source_offset; ///< 原始源字节偏移（EPUB XHTML 或目录项），无效时为 UINT32_MAX / Source byte offset or UINT32_MAX
    uint8_t percent;        ///< 命中在全书中的百分比（0..100）/ Overall book progress percentage
    uint8_t match_start;    ///< 关键词在 snippet 中的字节起点 / Match byte offset inside snippet
    uint8_t match_len;      ///< 关键词在 snippet 中的字节长度 / Match byte length inside snippet
    char title[BOOK_SEARCH_TITLE_CAP];     ///< 章节标题 / Chapter display title
    char snippet[BOOK_SEARCH_SNIPPET_CAP]; ///< 单行上下文摘录 / Single-line context snippet
} book_search_hit_t;

typedef struct {
    book_search_hit_t *hits;
    size_t count;
    size_t capacity;
    size_t next_chapter;
    size_t scanned_chapters;
    size_t total_chapters;
    size_t per_chapter_cap;
    size_t chapter_hits;
    size_t chapter_body_hits;
    size_t nav_cursor;
    size_t nav_count;
    uint32_t scanned_bytes;
    uint32_t total_bytes;
    char query[BOOK_SEARCH_QUERY_MAX + 1];
    size_t query_len;
    bool running;
    bool stopped;
    bool truncated;
    bool chapter_titles_done;
    esp_err_t error;
    void *stream_ctx;
} book_search_t;

/// 初始化搜索状态（零初始化）。/ Initialize search state.
void book_search_init(book_search_t *s);
/// 释放结果与流式扫描缓冲。/ Release result array and streaming workspace.
void book_search_reset(book_search_t *s);
/// 开始一次新的全书搜索（空关键词返回 ESP_ERR_INVALID_ARG）。/ Start a full-book search.
esp_err_t book_search_start(book_search_t *s, const char *query);
/// 按时间预算推进流式扫描；返回 true 表示仍在扫描，false 表示已完成/已停止。
/// Advance incremental search within budget_us; returns true while still scanning.
bool book_search_step(book_search_t *s, int64_t budget_us);
/// 提前停止扫描并保留已命中的结果。/ Stop scanning early while keeping collected hits.
void book_search_stop(book_search_t *s);

static inline bool book_search_active(const book_search_t *s) {
    return s && s->running;
}
static inline size_t book_search_count(const book_search_t *s) {
    return s ? s->count : 0;
}
static inline const book_search_hit_t *book_search_hit(const book_search_t *s, size_t index) {
    return (s && s->hits && index < s->count) ? &s->hits[index] : NULL;
}
static inline int book_search_pages(const book_search_t *s, int rows_per_page) {
    if (!s || !s->count || rows_per_page <= 0) return 1;
    return (int)(1u + (s->count - 1u) / (size_t)rows_per_page);
}
static inline int book_search_progress_percent(const book_search_t *s) {
    if (!s) return 0;
    if (!s->running) return 100;
    if (s->total_bytes > 0) {
        uint64_t pct = ((uint64_t)s->scanned_bytes * 100u) / s->total_bytes;
        return pct > 100u ? 100 : (int)pct;
    }
    if (s->total_chapters > 0) {
        uint64_t pct = ((uint64_t)s->scanned_chapters * 100u) / s->total_chapters;
        return pct > 100u ? 100 : (int)pct;
    }
    return 0;
}
