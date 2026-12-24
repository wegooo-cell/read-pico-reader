/* SPDX-License-Identifier: Apache-2.0
 * 中文：独立 MOBI / AZW3 (KF8) 书源（支持无 DRM 的 PalmDOC LZ77、未压缩及 HUFF/CDIC），提供元数据、封面、章节与内嵌图。
 * English: Standalone DRM-free MOBI/AZW3 (KF8) source supporting uncompressed, PalmDOC LZ77, and HUFF/CDIC.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "html_text.h"

typedef struct book_mobi book_mobi_t;

esp_err_t book_mobi_open(const char *path, book_mobi_t **out);
void book_mobi_close(book_mobi_t *book);
bool book_mobi_is_kf8(const book_mobi_t *book);
size_t book_mobi_chapter_count(const book_mobi_t *book);
esp_err_t book_mobi_chapter_title(const book_mobi_t *book, size_t index, char *buf, size_t cap);
esp_err_t book_mobi_load(book_mobi_t *book, size_t index, html_text_t *out);
esp_err_t book_mobi_image_bounded(book_mobi_t *book, const char *src,
                                  uint8_t **data, size_t *size, bool *is_png, size_t budget);
esp_err_t book_mobi_image_dimensions(book_mobi_t *book, const char *src,
                                     unsigned *width, unsigned *height);
uint32_t book_mobi_total_bytes(const book_mobi_t *book);
uint32_t book_mobi_chapter_byte_offset(const book_mobi_t *book, size_t index);
esp_err_t book_mobi_cover_bounded(const char *path, uint8_t **data, size_t *size,
                                  bool *is_png, size_t budget);
esp_err_t book_mobi_metadata(const char *path, char *title, size_t title_cap,
                             char *author, size_t author_cap);
