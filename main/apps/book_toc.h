/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读目录独立页面的布局、绘制与命中定义。
 * English: Layout, rendering and hit testing for the standalone reading directory.
 */
#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "epdiy.h"
#include "book_search.h"

#define BOOK_TOC_ROWS 7
#define BOOK_TOC_SEARCH_ROWS 5
#define BOOK_TOC_BACK (-2)
#define BOOK_TOC_PREV (-3)
#define BOOK_TOC_NEXT (-4)
#define BOOK_TOC_SKIP_PREV (-5)
#define BOOK_TOC_SKIP_NEXT (-6)
#define BOOK_TOC_JUMP (-7)
#define BOOK_TOC_JUMP_CANCEL (-8)
#define BOOK_TOC_JUMP_CONFIRM (-9)
#define BOOK_TOC_JUMP_TRACK (-10)
#define BOOK_TOC_SELECT_VOLUME (-11)
#define BOOK_TOC_PREV_TWO (-12)
#define BOOK_TOC_NEXT_TWO (-13)
#define BOOK_TOC_SEARCH (-14)
#define BOOK_TOC_SEARCH_BACK (-20)
#define BOOK_TOC_SEARCH_REINPUT (-21)
#define BOOK_TOC_SEARCH_STOP (-22)
#define BOOK_TOC_SEARCH_PREV (-23)
#define BOOK_TOC_SEARCH_NEXT (-24)
#define BOOK_TOC_SEARCH_PREV_TWO (-25)
#define BOOK_TOC_SEARCH_NEXT_TWO (-26)

int book_toc_pages(size_t chapters);
/// 进入目录时仅展开当前卷，返回当前章节所在页。/ Open only the current volume and return its selected chapter page.
int book_toc_open(size_t current);
/// 卷行只展开/折叠，不跳读正文；按新布局定位卷行。/ Toggle a volume without loading text and reposition its header.
bool book_toc_toggle(int target, int *page);
/// 一级目录选择只读取当前页卷名，取消恢复原页。/ The root picker reads only visible volume titles; cancelling restores the old page.
bool book_toc_picker_toggle(int *page);
bool book_toc_picker_close(int *page);
int book_toc_hit(uint16_t x, uint16_t y, int page, size_t chapters);
int book_toc_jump_hit(uint16_t x, uint16_t y);
int book_toc_jump_percent(uint16_t x);
int book_toc_page_from_percent(int percent, int pages);
size_t book_toc_target_from_percent(int percent, size_t chapters);
int book_toc_percent_for_page(int page, size_t chapters);
bool book_toc_jump_to_percent(size_t chapters, int percent, int *page);
EpdRect book_toc_row_rect(int row);
void book_toc_set_body_jump(bool enabled, int current_percent, size_t chapters);
void book_toc_render(uint8_t *fb, const char *book_title, size_t chapters,
                     size_t current, int page, const char *message);
void book_toc_render_jump(uint8_t *fb, size_t chapters, int percent);
/// 全书搜索进度与结果页的命中检测与绘制（>=0 返回命中索引）。
/// Hit testing and rendering for the full-book search progress/results screen (>=0 returns hit index).
int book_toc_search_hit(uint16_t x, uint16_t y, int page, const book_search_t *search);
void book_toc_render_search(uint8_t *fb, const book_search_t *search, int page);
