/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：单实例 TXT/EPUB 书源与章节进度接口。
 * English: Singleton TXT/EPUB source and chapter progress interface.
 * 冻结：正文由调用方释放；不依赖 UI。
 * Frozen: The caller frees loaded text; no UI dependencies.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "html_text.h"
#include "book_volume.h"
typedef enum {
    BOOK_KIND_TXT, ///< 文本 / Plain text
    BOOK_KIND_EPUB, ///< EPUB 容器 / EPUB container
    BOOK_KIND_MOBI, ///< MOBI / PalmDOC 电子书 / MOBI container
    BOOK_KIND_AZW3, ///< AZW3 / KF8 电子书 / AZW3 (KF8) container
    BOOK_KIND_FB2, ///< FB2 / FictionBook 2.0 XML
} book_kind_t;
static inline bool book_kind_is_structured(book_kind_t kind) {
    return kind == BOOK_KIND_EPUB || kind == BOOK_KIND_MOBI ||
           kind == BOOK_KIND_AZW3 || kind == BOOK_KIND_FB2;
}
/// 打开并替换当前书源。/ Open and replace the current source.
esp_err_t book_open(const char *path);
/// 关闭书源并释放目录。/ Close the source and free its index.
void book_close(void);
/// 当前书是 EPUB 时切换书内自带字体；TXT 无事发生。改动在下一章解析时生效。
/// Toggle embedded faces when the open book is an EPUB; a no-op for TXT. The change takes
/// effect when the next chapter is parsed.
void book_set_embedded_fonts(bool on);
/// 返回章节数。/ Return the chapter count.
size_t book_chapter_count(void);
/// 可见目录保留已核对的书内导航；需要时从正文题头补出，进度继续使用原始 spine 索引。
/// Keep corroborated authored navigation, recovering weak indexes from body headings while retaining spine progress.
/// TXT目录按需读标题并定位到旧阅读分段内，保留已有进度/书签编号。/ TXT titles load on demand and target offsets inside legacy reading segments, preserving progress/bookmark IDs.
size_t book_navigation_count(void);
bool book_navigation_is_fallback(void);
size_t book_navigation_chapter(size_t position);
esp_err_t book_navigation_title(size_t position, char *buf, size_t cap);
const char *book_navigation_anchor(size_t position);
size_t book_navigation_source_offset(size_t position);
/// TXT按当前正文UTF8位置选目录；EPUB保留其原映射流程。/ Select TXT navigation by current UTF8 position; EPUB retains its existing mapping.
size_t book_navigation_position(size_t chapter,size_t text_offset);
/// 卷范围使用原可见目录索引；没有可靠分卷时返回零。/ Volumes use original navigation indices; zero means a flat TOC.
size_t book_navigation_volume_count(void);
bool book_navigation_volume(size_t index, book_volume_t *out);
size_t book_navigation_volume_for(size_t position);
esp_err_t book_navigation_volume_title(size_t index, char *buf, size_t cap);
/// 复制 UTF-8 标题，空间不足返回错误。/ Copy a UTF-8 title, failing if capacity is insufficient.
esp_err_t book_chapter_title(size_t i, char *buf, size_t cap);
/// 加载 NUL 结尾的 PSRAM UTF-8；调用方 free。/ Load NUL-terminated PSRAM UTF-8; caller frees it.
esp_err_t book_chapter_load(size_t i, char **utf8, size_t *len);
/// 保留 EPUB 标题/段落块；TXT 的 blocks 为 NULL，调用方 html_text_free。
/// Preserve EPUB blocks and detected TXT headings; caller uses html_text_free.
esp_err_t book_chapter_load_blocks(size_t i, html_text_t *out);
esp_err_t book_chapter_load_blocks_anchor(size_t i, const char *anchor,
                                           size_t *anchor_offset, html_text_t *out);
esp_err_t book_chapter_load_blocks_target(size_t i, const char *anchor,
                                           size_t source_offset, size_t *text_offset,
                                           html_text_t *out);
/// 候选章节附带的 TXT 目录映射快照；EPUB 为空，准备阶段不改变当前章状态。
/// TXT navigation mapping snapshot for a staged chapter; empty for EPUB, keeping active chapter state intact.
typedef struct {
    size_t chapter, begin, end, title;
    bool mapped;
} book_chapter_map_t;
/// 预解析候选章节而不改变当前章映射或分段流状态；调用方 html_text_free。
/// Pre-parse a candidate chapter without mutating active chapter mapping or part streams; caller frees with html_text_free.
esp_err_t book_chapter_preload(size_t chapter, html_text_t *out, book_chapter_map_t *map);
/// 确认候选章节后提交其 TXT 目录映射；EPUB 或空快照无操作。
/// Commit a staged chapter's TXT navigation mapping on adoption; no-op for EPUB or empty maps.
void book_chapter_commit_map(const book_chapter_map_t *map);
esp_err_t book_chapter_load_part(size_t chapter, size_t offset, bool last, const char *anchor,
                                 size_t source_offset, size_t *local, html_text_t *out);
/// 读取当前 EPUB 章内图片。/ Read an image from the current EPUB chapter.
esp_err_t book_chapter_image(size_t chapter, const char *src, uint8_t **data, size_t *size, bool *png);
/// TXT 为源文件字节；EPUB 为 spine 原始 HTML 未压缩累计字节，不是 ZIP 文件大小。
/// TXT uses source-file bytes; EPUB uses cumulative uncompressed spine HTML bytes, not ZIP file size.
uint32_t book_total_bytes(void);
/// TXT 为原文件章起点；EPUB 为前序 spine 原始 HTML 字节总和。
/// TXT uses original chapter offsets; EPUB uses the sum of preceding spine source HTML bytes.
uint32_t book_chapter_byte_offset(size_t i);
/// 当前类型；关闭时默认 TXT。/ Current kind, defaulting to TXT when closed.
book_kind_t book_kind(void);

esp_err_t book_chapter_image_dimensions(size_t chapter, const char *src, unsigned *width, unsigned *height);
#if defined(ESP_PLATFORM) && (!KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER)
/// PICO 正文直接 PNG 的探测和逐行解码。/ Pico inline direct-PNG probe and row decode.
esp_err_t book_chapter_png_info(size_t chapter, const char *src, size_t *bytes, unsigned *width, unsigned *height);
esp_err_t book_chapter_png_grayscale(size_t chapter, const char *src, unsigned width, unsigned height, uint8_t *out);
#endif
#if KIIKO_BOARD_METALIO47

/// 浅睡仅暂停只读文件，不释放排版和章节索引。/ Pause read handles without discarding layout/indexes.
esp_err_t book_suspend_io(void);
bool book_io_pending(void);
esp_err_t book_resume_io(void);
/// 空闲时有界准备下一章压缩数据，不加载字体或改变当前排版。
/// Bounded idle preparation of the next compressed chapter, without loading faces/changing layout.
int book_chapter_prefetch_step(size_t chapter);
#else
#endif

/// 优先读小型章节摘要，缺失时只校验已有索引并保存摘要；不解析书籍，未知返回0。
/// Prefer tiny summaries; otherwise validate an existing index and save its count, without parsing a book; unknown returns zero.
uint16_t book_cached_chapter_count(const char *path,uint32_t size,int64_t modified);

/// 流式全书搜索回调：返回 true 继续扫描，返回 false 提前结束当前章。
/// Streaming search chunk callback: return true to continue, false to stop this chapter early.
typedef bool (*book_search_chunk_cb_t)(const char *utf8, size_t len,
                                       const uint32_t *source_offsets,
                                       size_t chunk_base_offset,
                                       size_t scan_start, size_t scan_limit,
                                       void *user);
typedef struct book_source_search_stream book_source_search_stream_t;
/// 打开单章流式搜索（仅 EPUB 需分片流式；其他格式返回 NULL 并由 book_source_search_chapter 一次扫描）。
/// Open incremental per-chapter search stream (used for EPUB); returns NULL if unsupported/non-EPUB.
esp_err_t book_source_search_stream_open(size_t chapter, book_source_search_stream_t **out);
/// 推进流式章扫描最多 max_raw_bytes 源字节；返回 1=未完、0=本章完成或提前停、-1=出错。
int book_source_search_stream_step(book_source_search_stream_t *stream, size_t max_raw_bytes,
                                   book_search_chunk_cb_t cb, void *user, size_t *raw_advanced);
void book_source_search_stream_close(book_source_search_stream_t *stream);
/// 整章只读扫描（TXT/FB2/MOBI，保留当前阅读章节映射不变）。
esp_err_t book_source_search_chapter(size_t chapter, book_search_chunk_cb_t cb, void *user,
                                     size_t *chapter_text_len);
/// 根据命中的章节与偏移解析真实章节展示标题（EPUB 按 source_offset，TXT 按 byte_off）。
esp_err_t book_source_search_title(size_t chapter, size_t byte_offset, size_t source_offset,
                                   char *buf, size_t cap);
