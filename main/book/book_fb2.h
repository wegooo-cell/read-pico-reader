/* SPDX-License-Identifier: Apache-2.0
 * 中文：独立 FB2 (FictionBook 2.0) 书源，按 <section> 提供章节、标题、元数据、封面与内嵌 base64 图片。
 * English: Standalone FB2 (FictionBook 2.0) source exposing sections, titles, metadata, cover, and base64 images.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "html_text.h"

typedef struct book_fb2 book_fb2_t;

esp_err_t book_fb2_open(const char *path, book_fb2_t **out);
void book_fb2_close(book_fb2_t *book);
size_t book_fb2_chapter_count(const book_fb2_t *book);
esp_err_t book_fb2_chapter_title(const book_fb2_t *book, size_t index, char *buf, size_t cap);
esp_err_t book_fb2_load(book_fb2_t *book, size_t index, html_text_t *out);
esp_err_t book_fb2_image_bounded(book_fb2_t *book, const char *src,
                                 uint8_t **data, size_t *size, bool *is_png, size_t budget);
esp_err_t book_fb2_image_dimensions(book_fb2_t *book, const char *src,
                                    unsigned *width, unsigned *height);
uint32_t book_fb2_total_bytes(const book_fb2_t *book);
uint32_t book_fb2_chapter_byte_offset(const book_fb2_t *book, size_t index);
esp_err_t book_fb2_cover_bounded(const char *path, uint8_t **data, size_t *size,
                                 bool *is_png, size_t budget);
esp_err_t book_fb2_metadata(const char *path, char *title, size_t title_cap,
                            char *author, size_t author_cap);
