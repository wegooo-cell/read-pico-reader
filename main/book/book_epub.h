/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：独立 EPUB 书源，按 OPF spine 顺序提供章节与文本块。
 * English: Independent EPUB source exposing chapters and text blocks in OPF spine order.
 *
 * 冻结：进度使用 spine 原始 HTML 未压缩字节的累计值，不是 ZIP 物理偏移；不接入主循环。
 * Frozen: Progress uses cumulative uncompressed source HTML bytes, not physical ZIP offsets; no event-loop integration.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "html_text.h"
#include "book_volume.h"
#include "zip_reader.h"

typedef struct book_epub book_epub_t;
/// 打开 EPUB；失败时 out 置空，成功后由 close 释放。/ Open EPUB; clear out on failure, close owns successful cleanup.
esp_err_t book_epub_open(const char *path, book_epub_t **out);
/// 关闭 ZIP 并释放目录，可传 NULL。/ Close ZIP and free the index; NULL is allowed.
void book_epub_close(book_epub_t *book);
/// 是否使用书内自带字体（CSS @font-face 或包内 TTF）；默认开启。关掉后正文回到系统字体，
/// 已经装进槽的字体要等关书才还回去。/ Whether to use embedded faces (CSS @font-face or a
/// packaged TTF); on by default. Turning it off puts body text back on the system face; faces
/// already in a slot are handed back when the book closes.
void book_epub_set_fonts_enabled(book_epub_t *book, bool on);
/// 返回 spine 章节数，上限 8192。/ Return the spine chapter count, at most 8192.
size_t book_epub_chapter_count(const book_epub_t *book);
/// 该章是否超过窗口阈值，需要按分段流加载。/ Whether this chapter exceeds the window threshold and uses streaming parts.
bool book_epub_chapter_windowed(const book_epub_t *book, size_t index);
/// 保留已核对的书内导航，缺少可靠目录时用正文题头补全；目录位置映射到原 spine。
/// Keep corroborated authored navigation and recover weak indexes from body headings; retain spine positions.
size_t book_epub_navigation_count(book_epub_t *book);
size_t book_epub_navigation_chapter(book_epub_t *book, size_t position);
esp_err_t book_epub_navigation_title(book_epub_t *book, size_t position, char *buf, size_t cap);
const char *book_epub_navigation_anchor(book_epub_t *book, size_t position);
size_t book_epub_navigation_source_offset(book_epub_t *book, size_t position);
size_t book_epub_navigation_volume_count(book_epub_t *book);
bool book_epub_navigation_volume(book_epub_t *book, size_t index, book_volume_t *out);
/// 复制 UTF-8 标题，容量不足报错而不截断。/ Copy a UTF-8 title; report insufficient capacity instead of truncating.
esp_err_t book_epub_chapter_title(book_epub_t *book, size_t index, char *buf, size_t cap);
/// 加载 UTF-8 与标题/段落块；调用方 html_text_free。/ Load UTF-8 and heading/paragraph blocks; caller uses html_text_free.
esp_err_t book_epub_load(book_epub_t *book, size_t index, html_text_t *out);
esp_err_t book_epub_load_anchor(book_epub_t *book, size_t index, const char *anchor,
                                 size_t *anchor_offset, html_text_t *out);
esp_err_t book_epub_load_part(book_epub_t *book, size_t index, size_t offset, bool last,
                              const char *anchor, size_t source_offset, size_t *local_offset,
                              html_text_t *out);
esp_err_t book_epub_image_info(book_epub_t *book, size_t chapter, const char *src,
                             unsigned *width, unsigned *height, size_t *bytes);
esp_err_t book_epub_load_target(book_epub_t *book, size_t index, const char *anchor,
                                 size_t source_offset, size_t *text_offset, html_text_t *out);
/// 加载章内 JPEG/PNG/WebP；仅允许 ZIP 内相对路径，调用方释放数据。/ Load an in-book JPEG/PNG/WebP from a relative path; caller frees data.
esp_err_t book_epub_image(book_epub_t *book, size_t chapter, const char *src, uint8_t **data, size_t *size, bool *png);
esp_err_t book_epub_image_bounded(book_epub_t *book, size_t chapter, const char *src,
                                 uint8_t **data, size_t *size, bool *png, size_t budget);
/// 直接非交错 PNG 的顺序流；stream 为 NULL 时只读头。/ Open direct PNG; NULL stream probes only.
esp_err_t book_epub_png_open(book_epub_t *book, size_t chapter, const char *src,
                             zip_stream_t **stream, size_t *bytes, unsigned *width, unsigned *height);
/// spine 原始 HTML 未压缩字节总量，不等于 EPUB 文件大小。/ Total uncompressed source HTML bytes in the spine, not EPUB file size.
uint32_t book_epub_total_bytes(const book_epub_t *book);
/// 该章之前所有 spine 原始 HTML 字节累计值。/ Sum of source HTML bytes preceding this chapter in the spine.
uint32_t book_epub_chapter_byte_offset(const book_epub_t *book, size_t index);
/// 从 OPF 封面声明读取 JPEG/PNG 原始数据；调用方 free。/ Read declared EPUB cover bytes; caller frees data.
esp_err_t book_epub_cover(const char *path, uint8_t **data, size_t *size, bool *is_png);
/// 在分配封面前检查调用方的内存预算；不改变阅读器原有封面接口。
/// Check the caller's cover budget before allocating, preserving the reader's existing API.
esp_err_t book_epub_cover_bounded(const char *path, uint8_t **data, size_t *size,
                                  bool *is_png, size_t budget);
/// 只读 OPF 的书名和作者；供书架显示。/ Read OPF title and creator for the shelf.
esp_err_t book_epub_metadata(const char *path, char *title, size_t title_cap, char *author, size_t author_cap);
/// 只读取已有元数据缓存，锁屏路径不打开和解析 EPUB。
/// Read an existing metadata cache only; the lock path must not open or parse an EPUB.
esp_err_t book_epub_metadata_cached(const char *path, char *title, size_t title_cap,
                                    char *author, size_t author_cap);
/// 目录已核验普通文件时复用大小/时间读取同一元数据缓存，不重新stat或解析EPUB。
/// Reuse directory-validated size/mtime for the same metadata cache without another stat or EPUB parse.
esp_err_t book_epub_metadata_cached_for_file(const char *path, uint64_t size, int64_t modified,
                                             char *title, size_t title_cap, char *author, size_t author_cap);


/// PNG先读32字节，JPEG按需扩头；SVG/晚帧头保留有界完整回退。
/// Probe PNG with32 bytes and grow JPEG headers on demand; retain bounded full fallback for SVG/late frames.
esp_err_t book_epub_image_dimensions(book_epub_t *book, size_t chapter, const char *src, unsigned *width, unsigned *height);
#if KIIKO_BOARD_METALIO47

esp_err_t book_epub_suspend_io(book_epub_t *book);
esp_err_t book_epub_resume_io(book_epub_t *book);
int book_epub_prefetch_step(book_epub_t *book,size_t chapter);
#else
#endif

/// 只读与文件身份匹配的已有索引；未知/过期/损坏返回0，不打开或解析书籍。
/// Read an identity-matching existing index only; unknown/stale/corrupt returns zero without parsing a book.
uint16_t book_epub_cached_chapter_count(const char *path,uint32_t size,int64_t modified);

typedef struct book_epub_search book_epub_search_t;
typedef bool (*book_epub_search_cb_t)(const char *utf8, size_t len,
                                      const uint32_t *source_offsets,
                                      size_t chunk_base_offset,
                                      size_t scan_start, size_t scan_limit,
                                      void *user);
/// 以独立 zip_stream 流式检索单章纯文本，不触碰 book->parts / CSS / 字体状态。
/// Stream-search one XHTML chapter via an independent zip_stream without touching book->parts/CSS/fonts.
esp_err_t book_epub_search_open(book_epub_t *book, size_t chapter, book_epub_search_t **out);
int book_epub_search_step(book_epub_search_t *sc, size_t max_raw_bytes,
                          book_epub_search_cb_t cb, void *user, size_t *raw_advanced);
void book_epub_search_close(book_epub_search_t *sc);
/// 按 spine 章节与原始 XHTML 偏移解析最匹配的目录标题（含大单章内分节）。
esp_err_t book_epub_search_title(book_epub_t *book, size_t chapter, size_t source_offset,
                                 char *buf, size_t cap);
