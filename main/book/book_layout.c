/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：建立 PSRAM 页表并绘制章节，横排优先保留英文整词，中文沿用禁则折行。
 * English: Paginate and draw chapters in PSRAM, preferring whole English words horizontally while retaining CJK kinsoku wrapping.
 *
 * 冻结：原文由调用方持有；字体测量和绘制必须由调用方串行化。
 * Frozen: Caller owns source text and serializes all font measurement and drawing.
 */
#include "book_layout.h"
#include "book_font_size.h"
#include "english_hyphen.h"
#include "../font/text_glue.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "ttf_font.h"

#define PAGE_MAX 4096u
#define PSRAM_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

// 页内插图：图片序号、页内 y、显示宽高。平坦池按页顺序存放，每页用起点表切片，
// 这样大多数没有插图的页只花两个下标。
// Images placed on a page: index, y within the page, and display width/height. The pool is flat
// and ordered by page, sliced by a per-page start table, so a page without images costs two
// indices and nothing else.
typedef struct {
    int16_t image;
    int16_t y;
    int16_t width;
    int16_t height;
    int16_t x; ///< 行内图标为行末 x；-1 表示块级图居中 / Inline icon row-end x; -1 centres block images
} layout_image_t;

// 文字注号的版面矩形：文字注号没有图图标，命中区靠排版记下的行内位置。
// On-page rects for text markers: they carry no icon, so their tap targets come from layout.
typedef struct { size_t page, note; int x, y, w, h; unsigned row; } layout_note_marker_t;
#if KIIKO_PICO_RESCUE_LAYOUT
typedef struct { size_t offset; int y; } layout_ink_row_t;
#endif
typedef struct {
    int top, stretch;
    unsigned gaps;
#if KIIKO_PICO_RESCUE_LAYOUT
    bool ink_pending;
    layout_ink_row_t first, last;
#endif
} layout_page_spacing_t;

// 单章排版文档状态：活动排版与后台候选排版各持一份，互不干扰。
// Per-chapter layout document state: active and staged layouts each own an isolated instance.
typedef struct {
    const char *text;
    size_t len;
    size_t *pages;
    size_t count;
    size_t capacity;
    layout_page_spacing_t *spacing;
    int64_t page_text_bottom;
#if KIIKO_PICO_RESCUE_LAYOUT
    layout_ink_row_t first_ink_row, last_ink_row;
    int last_ink_bottom, ink_stroke;
#else
    int first_ink_top, last_ink_bottom;
#endif
    unsigned page_rows;
    bool page_has_text, page_has_heading;
    char *line;
    size_t line_capacity;
    EpdRect rect;
    int px;
    unsigned chapter_lead_width;
    size_t lead_skip;
    unsigned lead_height;
    const blk_t *blocks;
    size_t block_count;
    bool sparse_blocks;
    layout_image_t *images;
    size_t image_count;
    size_t image_capacity;
    uint32_t *page_img_start;
    int last_line_x_end, last_line_used;
    const html_note_t *inline_notes;
    size_t inline_note_count;
    layout_note_marker_t *note_markers;
    size_t note_marker_count, note_marker_capacity;
    book_layout_image_dims_fn dims_fn;
    void *dims_ctx;
    EpdRect image_rect;
    const html_run_t *runs;
    size_t run_count;
} book_layout_doc_t;

static book_layout_doc_t s_active;
static book_layout_doc_t *s_doc = &s_active;

#define s_text (s_doc->text)
#define s_len (s_doc->len)
#define s_pages (s_doc->pages)
#define s_count (s_doc->count)
#define s_capacity (s_doc->capacity)
#define s_page_spacing (s_doc->spacing)
#define s_page_text_bottom (s_doc->page_text_bottom)
#define s_page_has_text (s_doc->page_has_text)
#define s_line (s_doc->line)
#define s_line_capacity (s_doc->line_capacity)
#define s_rect (s_doc->rect)
#define s_px (s_doc->px)
#define s_chapter_lead_width (s_doc->chapter_lead_width)
#define s_lead_skip (s_doc->lead_skip)
#define s_lead_height (s_doc->lead_height)
#define s_blocks (s_doc->blocks)
#define s_block_count (s_doc->block_count)
#define s_sparse_blocks (s_doc->sparse_blocks)
#define s_images (s_doc->images)
#define s_image_count (s_doc->image_count)
#define s_image_capacity (s_doc->image_capacity)
#define s_page_img_start (s_doc->page_img_start)
#define s_last_line_x_end (s_doc->last_line_x_end)
#define s_last_line_used (s_doc->last_line_used)
#define s_inline_notes (s_doc->inline_notes)
#define s_inline_note_count (s_doc->inline_note_count)
#define s_note_markers (s_doc->note_markers)
#define s_note_marker_count (s_doc->note_marker_count)
#define s_note_marker_capacity (s_doc->note_marker_capacity)
#define s_dims_fn (s_doc->dims_fn)
#define s_dims_ctx (s_doc->dims_ctx)
#define s_image_rect (s_doc->image_rect)
#define s_runs (s_doc->runs)
#define s_run_count (s_doc->run_count)

// 阅读器可选的竖直留白策略；默认关闭，保持其他调用方的原始分页。
// Optional reader spacing policy, disabled by default to preserve other callers' pagination.
static bool s_vertical_balance, s_vertical_justify;
static bool s_reader_spacing;
static book_layout_draw_cursor_t *s_idle_draw;
static unsigned s_line_percent = 150;
static int s_paragraph_percent = 50;
static int s_tracking_px;
static unsigned s_first_line_indent_em = 2;
static int s_first_line_indent_adjust_px;
static unsigned s_reading_line;
#if !KIIKO_BOARD_METALIO47
enum { READING_LINE_TAIL = 6 };
#endif
static bool s_reading_line_full;
static int s_reading_line_offset;
static bool s_images_visible = true;
// 竖排：同一套折行与禁则逻辑，只是推进方向朝下、堆叠方向朝左。
// Vertical setting: the same wrapping and kinsoku logic, with the advance running down and the
// stack running leftward.
static bool s_vertical;
static book_heading_draw_fn s_heading_draw;
static book_heading_measure_fn s_heading_measure;
static int s_heading_extent;
// 布局代次：重排或释放后自增，页内位图缓存靠它失效。/ Bumped on rebuild or free so page bitmap caches expire.
static uint32_t s_generation;
static uint32_t s_stage_generation;
// 通栏宽度（整屏像素）。面板常量，重排不必跟着改；0 关闭。
// Full-bleed width in panel pixels. A panel constant, so re-layouts need not update it; 0 disables.
static int s_image_bleed_width;

// 块表是有序字节区间，二分查找当前行样式。/ Blocks are ordered byte ranges; binary-search the line style.
static const blk_t* block_at(size_t off) {
    if (!s_block_count) return NULL;
    size_t lo = 0, hi = s_block_count;
    while (lo + 1 < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s_blocks[mid].offset <= off) lo = mid;
        else hi = mid;
    }
    const blk_t *block = &s_blocks[lo];
    if (s_sparse_blocks && (off < block->offset || off - block->offset >= block->len)) return NULL;
    return block;
}

// 一行最多切几段字体。屏上一行十几个字，段数只由内联标签决定。
// How many face spans one line may carry: a line holds a dozen glyphs and spans only come
// from inline tags.
#if defined(ESP_PLATFORM) && KIIKO_BOARD_METALIO47
#include "esp_attr.h"
#define S31_LAYOUT_EXT_BSS EXT_RAM_BSS_ATTR
#else
#define S31_LAYOUT_EXT_BSS
#endif
#define LINE_RUN_MAX 64u
static S31_LAYOUT_EXT_BSS ttf_run_t s_line_runs[LINE_RUN_MAX];
static size_t s_line_run_count;
static size_t s_line_visible_off;

void book_layout_set_runs(const html_run_t* runs, size_t count) {
    s_runs = (runs != NULL && count > 0) ? runs : NULL;
    s_run_count = s_runs != NULL ? count : 0;
}

// 该字节属于哪个字体槽。没有 run 表就一律系统字体，排版与从前完全一致。
// Which face owns this byte. Without a run table everything is the system face and the
// layout behaves exactly as before.
static uint8_t slot_at(size_t off) {
    if (s_runs == NULL) return TTF_FONT_SLOT_SYSTEM;
    const blk_t* block = block_at(off);
    if (block == NULL || block->run_count == 0 || off < block->offset) return TTF_FONT_SLOT_SYSTEM;
    size_t rel = off - block->offset;
    size_t last = block->run_first + block->run_count;
    if (last > s_run_count) last = s_run_count;
    uint8_t slot = TTF_FONT_SLOT_SYSTEM;
    for (size_t i = block->run_first; i < last; ++i) {
        if (s_runs[i].offset > rel) break;
        slot = s_runs[i].slot;
    }
    return slot;
}

// 装载失败或没装载的槽一律退回系统字体：拿一张空字体去量宽会得到零。
// A slot that failed to load, or never loaded, falls back to the system face; measuring an
// empty face would return zero.
static uint8_t slot_ready_or_system(uint8_t slot) {
    if (slot != TTF_FONT_SLOT_SYSTEM && !ttf_font_slot_ready(slot)) return TTF_FONT_SLOT_SYSTEM;
    return slot;
}

static void slot_select_for(size_t off) {
    uint8_t slot = slot_ready_or_system(slot_at(off));
    if (slot != (uint8_t)ttf_font_selected()) ttf_font_select(slot);
}

static void line_run_push(size_t offset, uint8_t slot) {
    if (offset > UINT32_MAX) return;
    if (s_line_run_count) {
        ttf_run_t* prev = &s_line_runs[s_line_run_count - 1];
        if (prev->slot == slot) return;
        if (prev->offset == (uint32_t)offset) {
            prev->slot = slot;
            return;
        }
    }
    if (s_line_run_count >= LINE_RUN_MAX) return;
    s_line_runs[s_line_run_count].offset = (uint32_t)offset;
    s_line_runs[s_line_run_count].slot = slot;
    ++s_line_run_count;
}

// 把块内 run 平移到 s_line 的坐标系：s_line 从 visible_off 起，只覆盖这一行。
// Shift the block's runs into s_line coordinates; s_line starts at visible_off and covers
// this line only.
static void line_runs_build(const blk_t* block, size_t visible_off, size_t line_end) {
    s_line_run_count = 0;
    if (s_runs == NULL || block == NULL || block->run_count == 0) return;
    size_t block_end = block->offset + block->len;
    if (visible_off < block->offset || line_end > block_end || line_end <= visible_off) return;
    size_t base = visible_off - block->offset, stop = line_end - block->offset;
    size_t last = block->run_first + block->run_count;
    if (last > s_run_count) last = s_run_count;
    for (size_t i = block->run_first; i < last; ++i) {
        size_t from = s_runs[i].offset, to = from + s_runs[i].len;
        if (to <= base) continue;
        if (from >= stop) break;
        line_run_push(from > base ? from - base : 0, slot_ready_or_system(s_runs[i].slot));
    }
}

// 拒绝截断、过长编码、代理项和嵌入零字节。/ Reject truncation, overlong encodings, surrogates and embedded NUL.
static size_t codepoint_size(const char* text, size_t remaining) {    if (!remaining) return 0;
    const unsigned char* p = (const unsigned char*)text;
    if (p[0] > 0 && p[0] < 0x80) return 1;
    size_t n = p[0] >= 0xc2 && p[0] <= 0xdf ? 2 :
               p[0] >= 0xe0 && p[0] <= 0xef ? 3 :
               p[0] >= 0xf0 && p[0] <= 0xf4 ? 4 : 0;
    if (!n || n > remaining) return 0;
    for (size_t i = 1; i < n; i++) if ((p[i] & 0xc0) != 0x80) return 0;
    if ((p[0] == 0xe0 && p[1] < 0xa0) || (p[0] == 0xed && p[1] >= 0xa0) ||
        (p[0] == 0xf0 && p[1] < 0x90) || (p[0] == 0xf4 && p[1] >= 0x90)) return 0;
    return n;
}

static uint32_t codepoint_value(const char* text, size_t n) {
    const unsigned char* p = (const unsigned char*)text;
    if (n == 1) return p[0];
    uint32_t cp = p[0] & (0x7f >> n);
    for (size_t i = 1; i < n; ++i) cp = (cp << 6) | (p[i] & 63);
    return cp;
}

// 插图容器常带全角空白、零宽字符和换行实体；它们不是可阅读的独立段落。
// Image wrappers often contain fullwidth spaces, zero-width characters and line-break entities, not readable paragraphs.
static bool image_spacing_block(const blk_t* block) {
    if (!block || block->image >= 0) return false;
    size_t end = block->offset + block->len;
    for (size_t at = block->offset; at < end;) {
        size_t n = codepoint_size(s_text + at, end - at);
        if (!n) return false;
        uint32_t cp = codepoint_value(s_text + at, n);
        bool space = cp == ' ' || (cp >= '\t' && cp <= '\r') || cp == 0x85 || cp == 0xa0 ||
                     cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200b) || cp == 0x2028 ||
                     cp == 0x2029 || cp == 0x202f || cp == 0x205f || cp == 0x2060 ||
                     cp == 0x3000 || cp == 0xfeff;
        if (!space) return false;
        at += n;
    }
    return true;
}

// 跳过章首重复题头和插图边的空白，保留正文、TXT 空行和原偏移。
// Skip repeated headings and image spacers, retaining prose, TXT blank lines and source offsets.
static size_t skip_image_spacing(size_t off) {
    while (off < s_len && s_block_count) {
        const blk_t* block = block_at(off);
        if (!block || block->offset != off) break;
        size_t end = block->offset + block->len;
        if (block->repeated_heading) {
            off = end;
            if (off < s_len && s_text[off] == '\n') ++off;
            continue;
        } else if (block->image >= 0) {
            if (s_images_visible) break;
        } else {
            if (!image_spacing_block(block)) break;
            size_t first = (size_t)(block - s_blocks), last = first + 1;
            while (last < s_block_count && image_spacing_block(&s_blocks[last])) ++last;
            bool adjacent = (first > 0 && s_blocks[first - 1].image >= 0) ||
                            (last < s_block_count && s_blocks[last].image >= 0);
            if (!adjacent) break;
            end = s_blocks[last - 1].offset + s_blocks[last - 1].len;
        }
        off = end;
        if (off < s_len && s_text[off] == '\n') ++off;
    }
    return off;
}

// 阅读器统一段距后不再叠加原文空白段；书内明确排版的空白和插图保持。
// Reader paragraph spacing replaces redundant source blanks; preserve authored spacers and illustrations.
static size_t skip_reader_spacing(size_t off) {
    if (!s_reader_spacing) return off;
    while (off < s_len) {
        const blk_t *block = block_at(off);
        if (block && (block->image >= 0 || block->authored_style || block->page_break || block->reader_heading)) break;
        size_t end = block ? block->offset + block->len : s_len;
        size_t next = off;
        while (next < end) {
            size_t n = codepoint_size(s_text + next, end - next);
            if (!n) return off;
            uint32_t cp = codepoint_value(s_text + next, n);
            if (cp == '\r' || cp == '\n') break;
            if (cp != ' ' && cp != '\t' && cp != 0x3000 && cp != 0xa0 && cp != 0x200b && cp != 0xfeff) return off;
            next += n;
        }
        if (next < s_len && s_text[next] == '\r') ++next;
        if (next < s_len && s_text[next] == '\n') ++next;
        if (next <= off) break;
        off = next;
    }
    return off;
}

// 中文排版禁则：右标点不得出现在行首，左标点不得停在行尾。
// CJK kinsoku: closing punctuation may not start a line; opening punctuation may not end one.
static bool prohibited_line_start(uint32_t cp) {
    switch (cp) {
        case 0x0021: case 0x0025: case 0x0029: case 0x002c: case 0x002e: case 0x003a:
        case 0x003b: case 0x003f: case 0x005d: case 0x007d:
        case 0x2019: case 0x201d: case 0x2026: case 0x3001: case 0x3002: case 0x3009:
        case 0x300b: case 0x300d: case 0x300f: case 0x3011: case 0x3015: case 0x3017:
        case 0x3019: case 0x301b: case 0xff01: case 0xff05: case 0xff09: case 0xff0c:
        case 0xff0e: case 0xff1a: case 0xff1b: case 0xff1f: case 0xff3d: case 0xff5d:
            return true;
        default: return false;
    }
}

static bool prohibited_line_end(uint32_t cp) {
    switch (cp) {
        case 0x0028: case 0x005b: case 0x007b: case 0x2018: case 0x201c: case 0x3008:
        case 0x300a: case 0x300c: case 0x300e: case 0x3010: case 0x3014: case 0x3016:
        case 0x3018: case 0x301a: case 0xff08: case 0xff3b: case 0xff5b:
            return true;
        default: return false;
    }
}

uint32_t book_layout_generation(void) { return s_generation; }

static void doc_release_buffers(book_layout_doc_t *doc) {
    if (!doc) return;
    free(doc->pages);
    free(doc->spacing);
    doc->spacing = NULL;
    doc->page_text_bottom = 0;
    doc->page_has_text = false;
    free(doc->line);
    free(doc->images);
    free(doc->page_img_start);
    free(doc->note_markers);
    doc->pages = NULL;
    doc->line = NULL;
    doc->line_capacity = 0;
    doc->images = NULL;
    doc->page_img_start = NULL;
    doc->image_count = doc->image_capacity = 0;
    doc->note_markers = NULL;
    doc->note_marker_count = doc->note_marker_capacity = 0;
    doc->text = NULL;
    doc->count = doc->capacity = doc->len = 0;
    doc->px = 0;
    doc->blocks = NULL;
    doc->block_count = 0;
    doc->image_rect = (EpdRect){0, 0, 0, 0};
}

void book_layout_free(void) {
    ++s_generation;
    doc_release_buffers(&s_active);
}

static int s_chapter_height, s_chapter_top;

static bool reader_heading_at(size_t off) {
    const blk_t *block = block_at(off);
    return block && block->offset == off && block->reader_heading;
}

static bool page_break_at(size_t off) {
    const blk_t *block = block_at(off);
    if (!block || block->offset != off) return false;
    return block->reader_heading || (block->page_break & HTML_BREAK_BEFORE) ||
           (block != s_blocks && (block[-1].page_break & HTML_BREAK_AFTER));
}

static bool chapter_page(size_t page) {
    return page < s_count &&
           ((!page && (s_lead_height || s_chapter_lead_width)) || reader_heading_at(s_pages[page]));
}

static bool volume_page(size_t page) {
    const blk_t *block = page < s_count ? block_at(s_pages[page]) : NULL;
    return block && block->reader_heading && block->volume_start;
}

static int line_height_for(int px) { return (int)((unsigned)px * s_line_percent / 100); }
// 独立题头的空行使用本次排版正文行高，字号预览和回滚不会沿用上一档行高。
// Standalone heading gaps use this build's body pitch, including size previews and rollback.
static int chapter_lead_extent(void) {
    return (int)s_lead_height + (s_lead_height && s_heading_measure ? line_height_for(s_px) : 0);
}

void book_layout_set_chapter_viewport(int height, int top_padding) {
    s_chapter_height = height;
    s_chapter_top = top_padding;
}

static int chapter_content_height(void) {
    return s_chapter_height > 0 && s_chapter_height < s_rect.height ? s_chapter_height : s_rect.height;
}

static int chapter_row_padding(int height) {
    const int row = line_height_for(s_px);
    return row <= (height - chapter_lead_extent()) / 2 ? row : 0;
}

int book_layout_page_content_height(size_t page) {
    if (volume_page(page)) return s_rect.height;
    if (!chapter_page(page)) return s_rect.height;
    const int height = chapter_content_height();
    return height - chapter_row_padding(height);
}

void book_layout_set_vertical_balance(bool enabled) { s_vertical_balance=enabled; }
void book_layout_set_vertical_justify(bool enabled) { s_vertical_justify = enabled; }
void book_layout_set_reader_spacing(bool enabled) { s_reader_spacing=enabled; }
#if KIIKO_PICO_RESCUE_LAYOUT
static void resolve_page_ink(layout_page_spacing_t *spacing);
#endif
int book_layout_page_top_padding(size_t page) {
    if (volume_page(page)) return 0;
    if (chapter_page(page)) return s_chapter_top + chapter_row_padding(chapter_content_height());
    if (!s_page_spacing || page >= s_count) return 0;
#if KIIKO_PICO_RESCUE_LAYOUT
    resolve_page_ink(&s_page_spacing[page]);
#endif
    return s_page_spacing[page].top;
}

void book_layout_set_spacing(unsigned line_percent, int paragraph_percent) {
    s_line_percent = line_percent >= BOOK_READER_LINE_MIN && line_percent <= BOOK_READER_LINE_MAX ? line_percent : 150;
    s_paragraph_percent = paragraph_percent >= BOOK_READER_PARAGRAPH_MIN && paragraph_percent <= BOOK_READER_PARAGRAPH_MAX ? paragraph_percent : 50;
}
void book_layout_set_typography(int tracking_px) {
    s_tracking_px = tracking_px >= -15 && tracking_px <= 15 ? tracking_px : 0;
}
void book_layout_set_first_line_indent(unsigned em) {
    s_first_line_indent_em = em <= 3 ? em : 2;
}
void book_layout_set_first_line_indent_adjust(int px) {
    s_first_line_indent_adjust_px = px >= -100 && px <= 100 ? px : 0;
}
EpdRect book_layout_balanced_rect(EpdRect outer, int px, int tracking_px) {
    if (px <= 0 || outer.width < px || tracking_px < -15 || tracking_px > 15) return outer;
    int step = px + tracking_px;
    if (step <= 0) return outer;
    int columns = 1 + (outer.width - px) / step;
    int used = px + (columns - 1) * step;
    outer.x += (outer.width - used) / 2;
    outer.width = used;
    return outer;
}
void book_layout_set_reading_line(unsigned style) {
    s_reading_line = style <= 2 ? style : 0;
}
void book_layout_set_reading_line_full(bool full) {
    s_reading_line_full = full;
}
void book_layout_set_reading_line_offset(int offset_px) {
    s_reading_line_offset = offset_px < -8 ? -8 : offset_px > 8 ? 8 : offset_px;
}
void book_layout_set_images_visible(bool visible) { s_images_visible = visible; }
void book_layout_set_vertical(bool vertical) { s_vertical = vertical; }
bool book_layout_vertical(void) { return s_vertical; }
void book_layout_set_chapter_lead_width(unsigned width_px) { s_chapter_lead_width = width_px; }
void book_layout_set_chapter_lead(size_t skip_bytes, unsigned height_px) {
    s_lead_skip = skip_bytes;
    s_lead_height = height_px;
}
void book_layout_set_heading_draw(book_heading_draw_fn draw) { s_heading_draw = draw; }
void book_layout_set_heading_measure(book_heading_measure_fn measure) { s_heading_measure = measure; }
void book_layout_set_heading_extent(int extent) { s_heading_extent = extent; }

static size_t heading_text_end(const blk_t *block);

static int heading_extent(const blk_t *block, size_t off, EpdRect rect) {
    if (!s_heading_draw || !block || !block->reader_heading || block->offset != off || block->len > 192)
        return 0;
    if (block->volume_start) return s_vertical ? rect.width : rect.height;
    int extent = s_heading_extent;
    if (!s_vertical && s_heading_measure) {
        int measured = s_heading_measure(rect, s_text + block->offset, heading_text_end(block) - block->offset);
        if (measured > 0 && measured < rect.height) extent = measured + line_height_for(s_px);
    }
    return extent < (s_vertical ? rect.width : rect.height) ? extent : 0;
}

static size_t heading_text_end(const blk_t *block) {
    if (block + 1 < s_blocks + s_block_count && block[1].heading_subtitle) ++block;
    return block->offset + block->len;
}

static size_t heading_end(const blk_t *block) {
    size_t next = heading_text_end(block);
    if (next < s_len && s_text[next] == '\r') ++next;
    if (next < s_len && s_text[next] == '\n') ++next;
    return next;
}

static void draw_flow_heading(uint8_t *fb, EpdRect rect, int used, int extent, const blk_t *block) {
    if (s_vertical) {
        rect.x += rect.width - used - extent;
        rect.width = extent;
    } else {
        rect.y += used;
        rect.height = extent;
    }
    s_heading_draw(fb, rect, s_text + block->offset, heading_text_end(block) - block->offset, s_vertical, block->volume_start);
}
static int begin_heading_weight(const blk_t *block) {
    if (!block || !block->font_weight || !block->authored_style ||
        (!block->heading && !block->chapter_start)) return 0;
    int old = ttf_get_weight();
    int weight = block->font_weight * 100;
    if (old == weight) return 0;
    ttf_set_weight(weight);
    return old;
}

static bool s_show_footnotes = true;
void book_layout_set_inline_images(const html_note_t* notes, size_t count) {
    s_inline_notes = notes;
    s_inline_note_count = count;
}
void book_layout_set_show_footnotes(bool show) {
    s_show_footnotes = show;
}
void book_layout_set_image_dims(book_layout_image_dims_fn fn, void* ctx) {
    s_dims_fn = fn;
    s_dims_ctx = ctx;
}

void book_layout_set_image_bleed_width(int screen_width) {
    s_image_bleed_width = screen_width > 0 ? screen_width : 0;
}

EpdRect book_layout_image_rect(void) {
    return s_image_rect.width > 0 ? s_image_rect : s_rect;
}

// 每次重排由正文栏推出插图区域：宽度换成整屏并与正文栏同心，其余保持原样。
// Derive the illustration region from the body column on every re-layout: the width becomes the
// panel's, concentric with the column, and everything else stays put.
static void resolve_image_rect(void) {
    s_image_rect = s_rect;
    if (s_image_bleed_width > s_rect.width) {
        s_image_rect.x = s_rect.x + (s_rect.width - s_image_bleed_width) / 2;
        s_image_rect.width = s_image_bleed_width;
    }
}

// 按插图区域等比缩放、不超过区域高、不放大——与参考实现同一套规则。
// Aspect-fit to the illustration region, never taller than it, never upscaled, matching the
// reference implementations.
static bool image_display_size(int image, int* out_w, int* out_h) {
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (!s_dims_fn) return false;
    int w = 0, h = 0;
    if (!s_dims_fn(s_dims_ctx, image, &w, &h) || w <= 0 || h <= 0) return false;
    int64_t cw = s_image_rect.width, ch = s_image_rect.height;
    if (cw <= 0 || ch <= 0) return false;
    if (w > cw) { h = (int)((int64_t)h * cw / w); w = (int)cw; }
    if (h > ch) { w = (int)((int64_t)w * ch / h); h = (int)ch; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return true;
}

// 按正文偏移找行内注号图标的大小；不是注号或取不到尺寸时返回 false。
// Look up an inline footnote icon by text offset; false when not a marker or no dimensions.
static bool inline_icon_at(size_t offset, int* image, int* w, int* h) {
    for (size_t i = 0; i < s_inline_note_count; ++i) {
        if (s_inline_notes[i].marker_offset != offset) continue;
        int iw = 0, ih = 0;
        if (!s_dims_fn || !s_dims_fn(s_dims_ctx, s_inline_notes[i].image, &iw, &ih) || iw <= 0 || ih <= 0)
            return false;
        if (image) *image = s_inline_notes[i].image;
        if (w) *w = iw;
        if (h) *h = ih;
        return true;
    }
    return false;
}

static bool note_cp_is_wrapper_char(uint32_t cp) {
    return cp <= ' ' || cp == 0xa0 || cp == 0x200b || cp == 0x200c || cp == 0x200d ||
           cp == 0x2060 || cp == 0xfeff || cp == 0x3000 ||
           cp == '[' || cp == ']' || cp == '(' || cp == ')' || cp == '{' || cp == '}' ||
           cp == 0x3014 || cp == 0x3015 || cp == 0xff08 || cp == 0xff09 ||
           cp == 0x3010 || cp == 0x3011 || cp == 0x300c || cp == 0x300d ||
           cp == 0xff3b || cp == 0xff3d;
}

static bool note_cp_is_hws(uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == 0xa0 || cp == 0x3000 ||
           (cp >= 0x2000 && cp <= 0x200a) || cp == 0x202f || cp == 0x205f;
}

// Compute compact circular-badge slot width (matching reader_footnote_badge_pill in app_book.c).
// Returns 0 for non-badge phrase markers so they stay rendered inline with an underline.
static int inline_badge_slot_width(const char* src, size_t len, int px) {
    if (!src || !len || len > 32) return 0;
    uint32_t cps[8];
    int count = 0;
    for (size_t i = 0; i < len && count < 8;) {
        size_t step = codepoint_size(src + i, len - i);
        if (!step) return 0;
        uint32_t cp = codepoint_value(src + i, step);
        i += step;
        if (note_cp_is_wrapper_char(cp)) continue;
        cps[count++] = cp;
    }
    if (!count || count > 4) return 0;
    int chars = 0;
    if (count == 1) {
        uint32_t c = cps[0];
        if ((c >= 0x2460 && c <= 0x2468) || (c >= 0x2474 && c <= 0x247c) ||
            (c >= 0x2488 && c <= 0x2490) || (c >= 0x2776 && c <= 0x277e) ||
            (c >= '0' && c <= '9') || (c >= 0xff10 && c <= 0xff19) ||
            c == '*' || c == 0x2020 || c == 0x2021 || c == 0x203b || c == 0x00a7 || c == 0x6ce8) {
            chars = 1;
        } else if ((c >= 0x2469 && c <= 0x2473) || (c >= 0x247d && c <= 0x2487) ||
                   (c >= 0x2491 && c <= 0x249b) || c == 0x277f) {
            chars = 2;
        } else return 0;
    } else {
        int start = (cps[0] == 0x6ce8) ? 1 : 0;
        if (count - start <= 0 || count - start > 3) return 0;
        int val = 0;
        for (int k = start; k < count; ++k) {
            int d = -1;
            if (cps[k] >= '0' && cps[k] <= '9') d = (int)(cps[k] - '0');
            else if (cps[k] >= 0xff10 && cps[k] <= 0xff19) d = (int)(cps[k] - 0xff10);
            if (d < 0) return 0;
            val = val * 10 + d;
        }
        if (val > 999) return 0;
        chars = val >= 100 ? 3 : (val >= 10 ? 2 : 1);
    }
    int d = (px > 0 ? px : 44) * 60 / 100;
    if (d < 24) d = 24;
    if (d > 30) d = 30;
    int pw = chars >= 3 ? d + 16 : (chars >= 2 ? d + 8 : d);
    return pw + 4; // tight 2 px horizontal padding on each side, matching Option A mockup
}

static bool inline_badge_bounds_for_note(size_t ni, size_t min_off, size_t max_off, int px,
                                         size_t* out_start, size_t* out_end, int* out_slot_w) {
    if (s_vertical || ni >= s_inline_note_count || s_inline_notes[ni].image >= 0) return false;
    const size_t moff = s_inline_notes[ni].marker_offset;
    const size_t mlen = s_inline_notes[ni].marker_len;
    if (!mlen || moff < min_off || moff + mlen > max_off || moff + mlen > s_len) return false;
    int slot_w = inline_badge_slot_width(s_text + moff, mlen, px);
    if (slot_w <= 0) return false;
    size_t start = moff;
    size_t scan = start;
    size_t floor_off = (start > min_off && start - min_off > 6) ? start - 6 : min_off;
    while (scan > floor_off) {
        size_t p = scan;
        do { --p; } while (p > floor_off && ((unsigned char)s_text[p] & 0xc0) == 0x80);
        size_t step = codepoint_size(s_text + p, scan - p);
        if (!step || p + step != scan) break;
        if (!note_cp_is_hws(codepoint_value(s_text + p, step))) break;
        start = p;
        scan = p;
    }
    size_t end = moff + mlen;
    if (end < max_off && end < s_len) {
        size_t step = codepoint_size(s_text + end, max_off - end);
        if (step && note_cp_is_hws(codepoint_value(s_text + end, step))) {
            size_t after = end + step;
            if (after <= max_off && after < s_len) {
                size_t astep = codepoint_size(s_text + after, s_len - after);
                if (astep) {
                    uint32_t acp = codepoint_value(s_text + after, astep);
                    if (acp >= 0x2e80 && acp <= 0xffef) end = after;
                }
            }
        }
    }
    if (out_start) *out_start = start;
    if (out_end) *out_end = end;
    if (out_slot_w) *out_slot_w = s_show_footnotes ? slot_w : -1;
    return true;
}

static bool inline_badge_at_pos(size_t pos, size_t min_off, size_t limit, int px,
                                size_t* out_len, int* out_slot_w) {
    if (s_vertical || !s_inline_note_count || !s_inline_notes) return false;
    unsigned char c = (unsigned char)s_text[pos];
    if (c >= 0x80) {
        size_t n = codepoint_size(s_text + pos, limit - pos);
        if (!n) return false;
        uint32_t cp = codepoint_value(s_text + pos, n);
        if (!note_cp_is_wrapper_char(cp) && !note_cp_is_hws(cp) &&
            !(cp >= 0xff10 && cp <= 0xff19) &&
            !(cp >= 0x2460 && cp <= 0x249b) && !(cp >= 0x2776 && cp <= 0x277f) &&
            cp != 0x6ce8 && cp != 0x2020 && cp != 0x2021 && cp != 0x203b && cp != 0x00a7) {
            return false;
        }
    } else if (!(c == '[' || c == '(' || c == '{' || c == ' ' || c == '\t' ||
                 c == '*' || (c >= '0' && c <= '9'))) {
        return false;
    }
    for (size_t ni = 0; ni < s_inline_note_count; ++ni) {
        if (s_inline_notes[ni].image >= 0) continue;
        const size_t moff = s_inline_notes[ni].marker_offset;
        if (moff < pos || moff - pos > 6) continue;
        size_t bs = 0, be = 0;
        int sw = 0;
        if (!inline_badge_bounds_for_note(ni, min_off, limit, px, &bs, &be, &sw)) continue;
        if (bs == pos && be > pos) {
            if (out_len) *out_len = be - bs;
            if (out_slot_w) *out_slot_w = sw;
            return true;
        }
    }
    return false;
}

static bool record_page_image(int image, int x, int y, int w, int h) {
    if (s_image_count == s_image_capacity) {
        size_t cap = s_image_capacity ? s_image_capacity * 2 : 16;
        if (cap > PAGE_MAX * 4) return false;
        layout_image_t* grown = heap_caps_realloc(s_images, cap * sizeof(*grown), PSRAM_CAPS);
        if (!grown) return false;
        s_images = grown;
        s_image_capacity = cap;
    }
    layout_image_t* rec = &s_images[s_image_count++];
    rec->image = (int16_t)image;
    rec->x = (int16_t)x;
    rec->y = (int16_t)y;
    rec->width = (int16_t)w;
    rec->height = (int16_t)h;
    if (s_page_img_start && s_count) s_page_img_start[s_count] = (uint32_t)s_image_count;
    return true;
}

static int distributed_leading(size_t page, unsigned row) {
    if (!s_page_spacing || page >= s_count) return 0;
    layout_page_spacing_t *spacing = &s_page_spacing[page];
#if KIIKO_PICO_RESCUE_LAYOUT
    resolve_page_ink(spacing);
#endif
    return spacing->gaps ? (int)((row * (unsigned)spacing->stretch + spacing->gaps / 2) / spacing->gaps) : 0;
}

static bool record_note_marker(size_t page, size_t note, int x, int y, int w, int h) {
    if (s_note_marker_count == s_note_marker_capacity) {
        size_t cap = s_note_marker_capacity ? s_note_marker_capacity * 2 : 16;
        if (cap > PAGE_MAX * 4) return false;
        layout_note_marker_t* grown = heap_caps_realloc(s_note_markers, cap * sizeof(*grown), PSRAM_CAPS);
        if (!grown) return false;
        s_note_markers = grown;
        s_note_marker_capacity = cap;
    }
    s_note_markers[s_note_marker_count++] = (layout_note_marker_t){page, note, x, y, w, h, s_doc->page_rows};
    return true;
}

int book_layout_page_note_marker_count(size_t page) {
    int n = 0;
    for (size_t i = 0; i < s_note_marker_count; ++i)
        if (s_note_markers[i].page == page) ++n;
    return n;
}

bool book_layout_page_note_marker_rect(size_t page, int i, int* note, int* x, int* y, int* w, int* h) {
    int seen = 0;
    for (size_t k = 0; k < s_note_marker_count; ++k) {
        if (s_note_markers[k].page != page) continue;
        if (seen++ != i) continue;
        if (note) *note = (int)s_note_markers[k].note;
        if (x) *x = s_note_markers[k].x;
        // y 在排版里是相对正文区的，命中矩形要给整屏坐标，和 x 一样加上正文原点。
        // The stored y is body-relative; return panel coordinates like x, adding the body origin.
        if (y) *y = s_rect.y + s_note_markers[k].y + book_layout_page_top_padding(page) + distributed_leading(page, s_note_markers[k].row);
        if (w) *w = s_note_markers[k].w;
        if (h) *h = s_note_markers[k].h;
        return true;
    }
    return false;
}

int book_layout_page_image_count(size_t page) {
    if (page >= s_count || !s_page_img_start) return 0;
    return (int)(s_page_img_start[page + 1] - s_page_img_start[page]);
}

bool book_layout_page_image_at(size_t page, int i, int* image, int* y, int* width, int* height) {
    if (page >= s_count || !s_page_img_start || i < 0) return false;
    uint32_t a = s_page_img_start[page];
    if ((uint32_t)i >= s_page_img_start[page + 1] - a) return false;
    const layout_image_t* rec = &s_images[a + (uint32_t)i];
    if (image) *image = rec->image;
    if (y) *y = rec->y + book_layout_page_top_padding(page);
    if (width) *width = rec->width;
    if (height) *height = rec->height;
    return true;
}

// 取本页第 i 张图的原始 x（行内图标为行末坐标，块级图为 -1）。越界返回 false。
// Raw x of image i on the page (row-end x for inline icons, -1 for block images); false when out of range.
bool book_layout_page_image_rect(size_t page, int i, int* image, int* x, int* y, int* width, int* height) {
    if (page >= s_count || !s_page_img_start || i < 0) return false;
    uint32_t a = s_page_img_start[page];
    if ((uint32_t)i >= s_page_img_start[page + 1] - a) return false;
    const layout_image_t* rec = &s_images[a + (uint32_t)i];
    if (image) *image = rec->image;
    if (x) *x = rec->x;
    if (y) *y = rec->y + book_layout_page_top_padding(page);
    if (width) *width = rec->width;
    if (height) *height = rec->height;
    return true;
}

int book_layout_page_image(size_t page) {
    if (page >= s_count || !s_block_count) return -1;
    const blk_t* block = block_at(s_pages[page]);
    if (!block || block->offset != s_pages[page] || block->image < 0) return -1;
    // 图片流进正文之后，插图常常正好落在页首，只判断"页首是图片块"会把普通文字页也算成整页插图。
    // 这里要求这一页的范围【只覆盖这一个图片块】，才是真正需要强刷的整页灰阶图。
    // Once images flow into the page an inline image often sits at the top, so testing only the
    // page start also matched ordinary text pages. Require the page to span exactly this image
    // block: that is a whole-page gray bitmap, the case the forced refresh exists for.
    size_t after = block->offset + block->len;
    if (after < s_len && s_text[after] == '\n') ++after;
    size_t page_end = page + 1 < s_count ? s_pages[page + 1] : s_len;
    return page_end == after ? block->image : -1;
}

static int gap_for(int height, bool heading, int px) {
    int gap = height * s_paragraph_percent / (heading ? 150 : 100);
    // 负段距只压缩行间空白，不让相邻字格重叠。/ Negative gaps compress leading without overlapping adjacent type cells.
    int minimum = px - height;
    return gap < minimum ? minimum : gap;
}

static int line_leading(const blk_t *block, int margin, int64_t used, int room) {
    if (used || !margin) return margin;
    // 原书题头保留页首段前距。预留一行空间，避免过大的段距生成空白页。
    // Preserve authored heading margins at page start, keeping room for at least one line.
    if (!block || block->reader_heading || !block->authored_heading_layout ||
        (!block->heading_level && !block->chapter_start) || room<=0) return 0;
    return margin<room ? margin : room;
}

static int block_line_px(const blk_t *block, bool heading) {
    if (block && block->authored_style && block->font_percent && (heading || block->chapter_start)) {
        uint64_t scaled = (uint64_t)s_px * block->font_percent / 100;
        return scaled < 16 ? 16 : scaled > 120 ? 120 : (int)scaled;
    }
    return s_px + (heading ? 8 : 0);
}

#if !KIIKO_BOARD_METALIO47
static int horizontal_guide_tail_room(int ink_height, int pitch) {
    const int room = (pitch - ink_height - 1) / 2 + 2;
    return room > READING_LINE_TAIL ? room : READING_LINE_TAIL;
}

static int horizontal_guide_stretch(int slack, unsigned gaps, int ink_height) {
    slack -= horizontal_guide_tail_room(ink_height, line_height_for(s_px));
    if (slack <= 0) return slack;
    // 页尾也保留半份均摊增加的行距。/ Reserve half a share of the distributed leading below the last row.
    const int64_t shares = 2 * (int64_t)gaps;
    return (int)(slack * shares / (shares + 1));
}
#endif

// 最后一行只要求字形格及阅读线完整可见，不为行后的空行距占位。
// The final row reserves its glyph cell and guide, without unused leading after it.
static int line_fit_height(int px,int pitch) {
    if(!s_vertical_balance||s_vertical||!s_line||!s_line[0]||strstr(s_line,"\xEF\xBF\xBC"))return pitch;
    int height=px+4;
    if(height>pitch)height=pitch;
#if KIIKO_BOARD_METALIO47
    if(s_reading_line) {
        int guide=px+(pitch-px)/2+s_reading_line_offset+2;
        if(guide>height)height=guide;
    }
#else
    if (s_reading_line) height += horizontal_guide_tail_room(px, pitch);
#endif
    return height;
}
// 仅在页尾名义字格放不下时量实际字形；其余行沿原测宽路径，避免整章提前栅格化。
// Measure actual ink only when the nominal tail cell overflows, avoiding eager glyph rasterization for the chapter.
static void measure_pagination_line(int px, int *above, int *below) {
#if KIIKO_PICO_RESCUE_LAYOUT
    ttf_measure_layout_line_px(px, s_line, above, below);
#else
    ttf_measure_line_px(px, s_line, above, below);
#endif
}

static int line_page_height(int px,int pitch,size_t off,int64_t top,int height_limit) {
    int height=line_fit_height(px,pitch);
    if(!s_vertical_balance||s_vertical||top+height<=height_limit||top>=height_limit||
       !s_line||!s_line[0]||strstr(s_line,"\xEF\xBF\xBC"))return height;
    slot_select_for(off);int baseline=ttf_ascender_px(px),above=0,below=0;
#if KIIKO_PICO_RESCUE_LAYOUT
    // 实际字形至少需要基线和尾部留白。肯定装不下时直接换页。/ Skip glyph I/O if even the baseline and tail padding cannot fit.
    if (baseline >= 0 && height <= s_rect.height && top + baseline + 2 > height_limit) {
        ttf_font_select(TTF_FONT_SLOT_SYSTEM);
        return height;
    }
#endif
    ttf_draw_set_runs(s_line_run_count?s_line_runs:NULL,s_line_run_count);
    measure_pagination_line(px,&above,&below);
    ttf_draw_set_runs(NULL,0);ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    if(above+below>0) {
        int actual=baseline+below+2;
#if KIIKO_BOARD_METALIO47
        if(s_reading_line) {
            int guide=px+(pitch-px)/2+s_reading_line_offset+2;
            if(guide>actual)actual=guide;
        }
#else
        if (s_reading_line) actual = baseline + below + horizontal_guide_tail_room(above + below, pitch);
#endif
        if(actual>0&&actual<height)height=actual;
    }
    return height;
}
static void finish_balanced_page(bool full) {
    if (!s_vertical_balance || s_vertical || !s_count || !s_page_spacing || !s_page_has_text ||
        chapter_page(s_count - 1) || s_image_count > s_page_img_start[s_count - 1]) return;
    layout_page_spacing_t *spacing = &s_page_spacing[s_count - 1];
    int64_t slack = (int64_t)s_rect.height - s_page_text_bottom;
    if (slack > 0) spacing->top = (int)(slack / 2);
    if (s_vertical_justify && full && !s_doc->page_has_heading && s_doc->page_rows > 1) {
#if KIIKO_PICO_RESCUE_LAYOUT
        spacing->first = s_doc->first_ink_row;
        spacing->last = s_doc->last_ink_row;
        spacing->stretch = s_doc->last_ink_bottom;
        spacing->gaps = s_doc->page_rows - 1;
        spacing->ink_pending = true;
#else
        int stretch = s_rect.height - (s_doc->last_ink_bottom - s_doc->first_ink_top);
#if !KIIKO_BOARD_METALIO47
        if (s_reading_line) stretch = horizontal_guide_stretch(stretch, s_doc->page_rows - 1, s_px);
#endif
        if (stretch >= 0)
            *spacing = (layout_page_spacing_t){-s_doc->first_ink_top, stretch, s_doc->page_rows - 1};
#endif
    }
}

static bool append_page(size_t off, bool full) {
    if (s_count == PAGE_MAX) return false;
    const blk_t *following=block_at(off);
    if (!following || following->image < 0) finish_balanced_page(full);
    if (s_count == s_capacity) {
        size_t cap = s_capacity ? s_capacity * 2 : 16;
        size_t* pages = heap_caps_realloc(s_pages, cap * sizeof(*pages), PSRAM_CAPS);
        if (!pages) return false;
        s_pages = pages;
        // 起点表要多一项：第 page 页的插图区间是 [start[page], start[page+1])。
        // The start table needs one extra slot: page `page` owns [start[page], start[page+1]).
        uint32_t* starts = heap_caps_realloc(s_page_img_start, (cap + 1) * sizeof(*starts), PSRAM_CAPS);
        if (!starts) return false;
        s_page_img_start = starts;
        if(s_vertical_balance&&!s_vertical) {
            layout_page_spacing_t *spacing = heap_caps_realloc(s_page_spacing, cap * sizeof(*spacing), PSRAM_CAPS);
            if (!spacing) return false;
            s_page_spacing = spacing;
        }
        s_capacity = cap;
    }
    s_pages[s_count] = off;
    if (s_page_spacing) s_page_spacing[s_count] = (layout_page_spacing_t){0};
    s_page_text_bottom = 0;
    s_page_has_text = s_doc->page_has_heading = false;
    s_doc->page_rows = 0;
#if KIIKO_PICO_RESCUE_LAYOUT
    s_doc->first_ink_row = s_doc->last_ink_row = (layout_ink_row_t){SIZE_MAX, 0};
    s_doc->last_ink_bottom = 0;
#else
    s_doc->first_ink_top = s_doc->last_ink_bottom = 0;
#endif
    s_last_line_x_end = 0;
    s_last_line_used = 0;
    s_page_img_start[s_count] = (uint32_t)s_image_count;
    ++s_count;
    s_page_img_start[s_count] = (uint32_t)s_image_count;
    return true;
}

// 段首的全角/半角空白不参与排版，缩进由阅读设置决定；返回第一个可见字节。
// Leading blanks of a paragraph take no part in typesetting -- the reader setting owns the
// indent -- so return the first visible byte.
static size_t visible_start(size_t off, size_t limit) {
    while (off < limit) {
        size_t n = codepoint_size(s_text + off, limit - off);
        if (!n) break;
        uint32_t cp = codepoint_value(s_text + off, n);
        if (cp == ' ' || cp == '\t' || cp == 0xa0 || cp == 0x1680 ||
            (cp >= 0x2000 && cp <= 0x200b) || cp == 0x202f || cp == 0x205f ||
            cp == 0x2060 || cp == 0x3000 || cp == 0xfeff) {
            off += n; continue;
        }
        break;
    }
    return off;
}

// 折行时保留原文字节位置；CRLF 算一个段落边界。advance_limit 是行宽（竖排是列高），
// hang_margin 是允许标点悬挂的外侧留白（竖排为 0，列底没有可悬挂的空白）。
// Preserve source offsets while wrapping; CRLF is one paragraph boundary. advance_limit is the
// line width (the column height vertically) and hang_margin is the outer slack a hanging mark may
// use (0 vertically: a column has no bottom margin to hang into).
// 行缓冲按实际UTF-8长度增长，包含零宽字符的长行仍可安全扩容；失败保留原指针。
// Grow by actual UTF-8 line bytes, including long zero-width runs; failed growth keeps the old allocation.
static bool line_append(size_t at, const char *text, size_t bytes) {
    if (at > s_len || bytes > s_len - at) return false;
    size_t need = at + bytes + 1;
    if (need > s_line_capacity) {
        size_t capacity = s_line_capacity ? s_line_capacity : 256;
        while (capacity < need) {
            if (capacity > (s_len + 1) / 2) { capacity = s_len + 1; break; }
            capacity *= 2;
        }
        if (capacity > s_len + 1) capacity = s_len + 1;
        char *next = heap_caps_realloc(s_line, capacity, PSRAM_CAPS);
        if (!next) return false;
        s_line = next; s_line_capacity = capacity;
    }
    if (bytes) memcpy(s_line + at, text, bytes);
    s_line[at + bytes] = 0;
    return true;
}

// 英文词含数字、重音字母和组合音标；词内撇号、不换行空格/连字符随词移动。
// English tokens include digits, accented Latin and combining marks; internal apostrophes and nonbreaking spaces/hyphens stay with the token.
static bool latin_letter(uint32_t cp) {
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
        (cp >= 0xc0 && cp <= 0xd6) || (cp >= 0xd8 && cp <= 0xf6) ||
        (cp >= 0xf8 && cp <= 0x2af) || (cp >= 0x1e00 && cp <= 0x1eff);
}
static bool latin_part(uint32_t cp) {
    return latin_letter(cp) || (cp >= '0' && cp <= '9') || (cp >= 0x300 && cp <= 0x36f);
}
static bool latin_member(uint32_t cp, uint32_t previous, size_t at, size_t n, size_t limit) {
    if (latin_part(cp)) return true;
    if (cp != '\'' && cp != 0x2019 && cp != 0x2011 && cp != 0xa0 && cp != 0x202f) return false;
    if (!latin_part(previous) || at + n >= limit) return false;
    size_t size = codepoint_size(s_text + at + n, limit - at - n);
    return size && latin_part(codepoint_value(s_text + at + n, size));
}
static size_t previous_codepoint(size_t at, size_t start) {
    if (at > start) --at;
    while (at > start && ((unsigned char)s_text[at] & 0xc0) == 0x80) --at;
    return at;
}

// 只探查一个有界完整词；不把英语规则施加到缩写、法语重音字或连接词上。
// Probe one bounded whole word; do not apply English patterns to acronyms, accented languages or joined tokens.
static bool word_hyphen_points(size_t word, size_t limit, uint8_t *points) {
    size_t start = word;
    while (start && word - start <= ENGLISH_HYPHEN_MAX && latin_part((unsigned char)s_text[start-1])) --start;
    if (word - start > ENGLISH_HYPHEN_MAX) return false;
    size_t at = start;
    while (at < limit && at - start <= ENGLISH_HYPHEN_MAX) {
        size_t n = codepoint_size(s_text + at, limit - at);
        if (!n) return false;
        uint32_t cp = codepoint_value(s_text + at, n);
        if (!latin_member(cp, at > start ? (unsigned char)s_text[at-1] : 0, at, n, limit)) break;
        if (n != 1 || !((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z'))) return false;
        at += n;
    }
    if (at < word || at - start > ENGLISH_HYPHEN_MAX) return false;
    uint8_t original[ENGLISH_HYPHEN_MAX + 1];
    if (!english_hyphen_points(s_text + start, at - start, original)) return false;
    memset(points, 0, ENGLISH_HYPHEN_MAX + 1);
    memcpy(points, original + (word - start), at - word + 1);
    return true;
}

// 用词间胶水的三次方代价评价本行；不是整段Knuth–Plass，不建立整段节点表。
// Score this line by cubic word-space badness; this is not paragraph-wide Knuth–Plass and builds no paragraph node list.
static int line_badness(int64_t delta, int64_t stretch, int64_t shrink) {
    int64_t capacity = delta < 0 ? shrink : stretch;
    if (!delta) return 0;
    if (delta < 0) delta = -delta;
    if (capacity <= 0 || delta >= capacity * 5) return 10000;
    int64_t ratio = delta * 256 / capacity;
    int64_t bad = (100 * ratio * ratio * ratio + (INT64_C(1) << 23)) >> 24;
    return bad < 10000 ? (int)bad : 10000;
}

// 只在字表允许的原文字节处添加显示连字符，按空格代价选择；不修改原文或书签偏移。
// Add display-only hyphens at pattern-approved source offsets, choosing by space badness without changing source/bookmark offsets.
static bool hyphenate_line(size_t visible, size_t word, size_t limit, int px,
                           int available, int64_t stretch, int64_t shrink, int best_cost,
                           size_t *end, int64_t *width) {
    uint8_t points[ENGLISH_HYPHEN_MAX + 1];
    if (!word_hyphen_points(word, limit, points)) return false;
    size_t cut = *end, chosen = 0;
    int64_t advance = *width, chosen_width = 0;
    while (cut > word) {
        size_t previous = previous_codepoint(cut, visible);
        slot_select_for(previous);
        int64_t fitted = advance + ttf_text_width_px(px, "-") + s_tracking_px;
        if (cut - word >= 2 && cut - word <= ENGLISH_HYPHEN_MAX && points[cut-word] && fitted >= 0 &&
            fitted <= available + shrink) {
            int cost = line_badness(available - fitted, stretch, shrink) + 50;
            if (cost < best_cost) { best_cost = cost; chosen = cut; chosen_width = fitted; }
        }
        char glyph[5];
        memcpy(glyph, s_text + previous, cut - previous); glyph[cut - previous] = 0;
        advance -= ttf_text_width_px(px, glyph) + (previous > visible ? s_tracking_px : 0);
        cut = previous;
    }
    if (!chosen || !line_append(chosen - visible, "-", 1)) return false;
    *end = chosen; *width = chosen_width;
    return true;
}
static bool take_line(size_t off, int advance_limit, int hang_margin, size_t* next,
                      bool* paragraph_end, int* px, bool* heading,
                      int* line_width, int* indent, uint8_t* align,
                      int* margin_before, int* margin_after) {
    const blk_t* block = block_at(off);
    *heading = block && (block->heading || (block->chapter_start && block->authored_style));
    *px = block_line_px(block,*heading);
    bool first_line = block ? off == block->offset :
        off == 0 || s_text[off - 1] == '\n' || s_text[off - 1] == '\r';
    *align = block ? block->align : 0;
    // 首行缩进由阅读设置统一控制；书内标题和对齐块仍保持原本的位置。
    // The reader setting controls paragraph indent; headings and aligned blocks keep their placement.
    *indent = 0;
    if (first_line && !*heading && !*align) {
        // 缩进按当前字体真实全角字宽和字间距计算，不把行高当字宽。
        // Indent by actual full-width advances plus tracking, not by the font's line height.
        slot_select_for(off);
        // 全角空格在部分字体中不是一个汉字宽，使用正文汉字的实际推进量。
        // Some faces have a narrow ideographic space; use an actual CJK advance instead.
        int advance = ttf_text_width_px(*px, "一");
        if (advance <= 0) advance = *px;
        advance += s_tracking_px;
        if (advance < 1) advance = 1;
        *indent = advance * (int)s_first_line_indent_em;
        if (s_first_line_indent_em) *indent += s_first_line_indent_adjust_px;
        if (*indent < 0) *indent = 0;
    }
    if (*indent >= advance_limit) *indent = advance_limit > 1 ? advance_limit - 1 : 0;
    if (*indent + *px > advance_limit) *indent = 0;
    *margin_before = first_line && block ? (int)((unsigned)*px * block->margin_before_percent / 100) : 0;
    *margin_after = block ? (int)((unsigned)*px * block->margin_after_percent / 100) : 0;
    size_t limit = block ? block->offset + block->len : s_len;
    // 纸书常把全角空格写进段首；统一由阅读设置决定缩进，原文偏移仍保留。
    // Printed-book source often contains leading spaces; the reader setting owns the visual indent.
    size_t visible_off = off;
    if (first_line && !*heading && !*align) visible_off = visible_start(off, limit);
    if (!s_vertical && !first_line)
        while (visible_off < limit && (s_text[visible_off] == ' ' || s_text[visible_off] == '\t')) ++visible_off;
    if (first_line && !*heading && !*align) {
        if (visible_off < limit && *indent > 0) {
            size_t n = codepoint_size(s_text + visible_off, limit - visible_off);
            if (!n) return false;
            uint32_t cp = codepoint_value(s_text + visible_off, n);
            if (prohibited_line_end(cp)) {
                // 段首开标点自身常有半字留白，向缩进区悬挂，保持可见左边缘对齐。
                // Hang an opener's own leading whitespace into the indent, keeping its ink edge aligned.
                char glyph[5]; memcpy(glyph, s_text + visible_off, n); glyph[n] = 0;
                slot_select_for(visible_off);
                int bearing = ttf_text_left_bearing_px(*px, glyph);
                if (bearing > *indent) bearing = *indent;
                if (bearing > 0) *indent -= bearing;
            }
        }
    }
    int available = advance_limit - *indent;
    size_t end = visible_off;
    size_t last_start = visible_off;
    uint32_t last_cp = 0;
    int64_t width = 0;
    int64_t last_width = 0;
    int glyph_count = 0;
    size_t word_start = visible_off, wrap_next = visible_off, wrap_end = visible_off;
    size_t ink_end = visible_off, before_last_ink = visible_off, resume = SIZE_MAX;
    int64_t wrap_width = 0, ink_width = 0, before_last_ink_width = 0;
    bool previous_word = false, english_line = true;
    int64_t stretch = 0, shrink = 0, ink_stretch = 0, ink_shrink = 0;
    int64_t wrap_stretch = 0, wrap_shrink = 0;
    s_line[0] = 0;
    *paragraph_end = false;
    while (end < limit && s_text[end] != '\r' && s_text[end] != '\n') {
        size_t n = codepoint_size(s_text + end, s_len - end);
        if (!n) return false;
        uint32_t cp = codepoint_value(s_text + end, n);
        bool word = !s_vertical && latin_member(cp, last_cp, end, n, limit);
        if (word && !previous_word) {
            word_start = end;
            // 开括号跟随首词；普通连字符自身保留在上一行。
            // An opener follows its word; an ordinary hyphen stays at the previous line end.
            bool opener = prohibited_line_end(last_cp);
            wrap_next = opener ? last_start : end;
            wrap_end = opener ? before_last_ink : ink_end;
            wrap_width = opener ? before_last_ink_width : ink_width;
            wrap_stretch = ink_stretch; wrap_shrink = ink_shrink;
        }
        if (cp >= 0x2e80 && cp <= 0xffef) english_line = false;
        // 字体逐字取整后累加 advance；单字测量避免反复扫描整行前缀。
        // Font advances are rounded per glyph and summed; measure each glyph once instead of every prefix.
        char glyph[5];
        memcpy(glyph, s_text + end, n);
        glyph[n] = 0;
        // 行内注号占位符按图标宽度算进行宽；超出可用宽度时把图标移到下一行。
        // Charge the inline marker's icon width to the line; when it does not fit, move the icon
        // to the next line.
        if (cp == 0xFFFC) {
            int iw = 0, ih = 0;
            bool is_icon = inline_icon_at(end, NULL, &iw, &ih);
            if (is_icon && !s_show_footnotes) {
                if (!line_append(end - visible_off, glyph, n)) return false;
                last_width = width;
                last_start = end;
                end += n;
                before_last_ink = ink_end; before_last_ink_width = ink_width;
                ink_end = end; ink_width = width; ink_stretch = stretch; ink_shrink = shrink;
                previous_word = false;
                continue;
            }
            if (!is_icon) iw = *px;
            int64_t cand = width + iw + (glyph_count > 0 && !*heading ? s_tracking_px : 0);
            if (cand < 0) return false;
            if (cand > available && end != visible_off) {
                s_line[end - visible_off] = 0;
                break;
            }
            last_width = width;
            width = cand;
            ++glyph_count;
            last_start = end;
            last_cp = cp;
            if (!line_append(end - visible_off, glyph, n)) return false;
            end += n;
            before_last_ink = ink_end; before_last_ink_width = ink_width;
            ink_end = end; ink_width = width; ink_stretch = stretch; ink_shrink = shrink;
            previous_word = false;
            continue;
        }
        // 短注号角标按紧凑圆丸槽宽排版，跳过原文字形及紧贴的空白，避免前后出现大段留白。
        // Reserve the compact pill width for short footnote badges so surrounding prose stays tight.
        {
            size_t badge_len = 0;
            int badge_w = 0;
            if (inline_badge_at_pos(end, visible_off, limit, *px, &badge_len, &badge_w)) {
                const bool hidden = badge_w < 0;
                const int eff_w = hidden ? 0 : badge_w;
                int64_t cand = width + eff_w + (!hidden && glyph_count > 0 && !*heading ? s_tracking_px : 0);
                if (cand < 0) return false;
                if (cand > available && end != visible_off) {
                    s_line[end - visible_off] = 0;
                    break;
                }
                if (!line_append(end - visible_off, s_text + end, badge_len)) return false;
                last_width = width;
                width = cand;
                if (!hidden) {
                    ++glyph_count;
                    last_cp = 0xFFFC;
                }
                last_start = end;
                end += badge_len;
                before_last_ink = ink_end; before_last_ink_width = ink_width;
                ink_end = end; ink_width = width; ink_stretch = stretch; ink_shrink = shrink;
                previous_word = false;
                continue;
            }
        }
        // 每个字都按自己那一段的字体量宽：行宽、字距和对齐算法一个字没改。
        // Every glyph is measured in its own span's face; width, tracking and alignment math
        // are untouched.
        slot_select_for(end);
        int glyph_advance = ttf_text_width_px(*px, glyph);
        int64_t candidate = width + glyph_advance +
                            (glyph_count > 0 && !*heading ? s_tracking_px : 0);
        if (candidate < 0) return false;
        bool english_body = !s_vertical && !*heading && !*align && english_line;
        if (candidate > available && !(english_body && candidate <= available + shrink)) {
            if (end == visible_off) return false;
            if (!s_vertical && (word || (previous_word && prohibited_line_start(cp)))) {
                if (wrap_end > visible_off) {
                    size_t split = end;
                    int64_t split_width = width;
                    int whole_cost = line_badness(available - wrap_width, wrap_stretch, wrap_shrink);
                    if (word && english_body && hyphenate_line(visible_off, word_start, limit,
                            *px, available, stretch, shrink, whole_cost, &split, &split_width)) {
                        end = split; width = split_width;
                        break;
                    }
                    resume = wrap_next;
                    end = wrap_end; width = wrap_width;
                    s_line[end - visible_off] = 0;
                    break;
                }
                if (word && english_body && hyphenate_line(visible_off, word_start, limit, *px,
                        available, stretch, shrink, 10051, &end, &width)) break;
            }
            // 优先让行尾正文对齐，再允许右标点小幅悬挂到留白；超出安全宽度才回退前一字。
            // Align the text edge first, hang a closing mark slightly into the margin, then roll back only if needed.
            if (prohibited_line_start(cp) || (!s_vertical && (cp == '-' || cp == 0x2010))) {
                // 竖排传 0：列底没有可悬挂的留白，标点一律回退到下一列。
                // Vertical setting passes 0: a column has no bottom slack to hang into, so the
                // mark always rolls back to the next column.
                int hang = hang_margin > 4 ? *px / 3 : 0;
                if (hang > hang_margin - 4) hang = hang_margin - 4;
                if (hang < 0) hang = 0;
                int squeeze = glyph_count > 1 ? (glyph_count - 1) * 3 : 0;
                size_t after_n = end + n < limit
                    ? codepoint_size(s_text + end + n, limit - (end + n)) : 0;
                const bool chained_closer = after_n &&
                    prohibited_line_start(codepoint_value(s_text + end + n, after_n));
                // 若后一字符仍禁作行首（如 。” 或 ……”），不单独悬挂当前标点，避免右引号孤立落到下一行首。
                if (!chained_closer && candidate <= (int64_t)available + hang + squeeze) {
                    if (!line_append(end - visible_off, glyph, n)) return false;
                    width = candidate;
                    end += n;
                    break;
                }
                if (last_start > visible_off) {
                    end = last_start;
                    s_line[end - visible_off] = 0;
                    width = last_width;
                    break;
                }
                // 极窄行容不下两个字时才保留悬挂，避免出现以标点开头的死循环。
                // Only a one-glyph-wide line may hang punctuation to avoid a non-progressing wrap.
                if (candidate <= (int64_t)available + *px * 2) {
                    if (!line_append(end - visible_off, glyph, n)) return false;
                    width = candidate;
                    end += n;
                    break;
                }
            }
            // 若最后一个字是左括号，将它回退到下一行；极窄行则让括号和首字成组悬挂。
            // Move a trailing opener to the next line; on a one-glyph line keep the pair together.
            if (prohibited_line_end(last_cp)) {
                if (last_start > visible_off) {
                    end = last_start;
                    s_line[end - visible_off] = 0;
                    width = last_width;
                } else if (candidate <= (int64_t)available + *px * 2) {
                    if (!line_append(end - visible_off, glyph, n)) return false;
                    width = candidate;
                    end += n;
                }
            }
            break;
        }
        last_width = width;
        width = candidate;
        ++glyph_count;
        last_start = end;
        last_cp = cp;
        if (!line_append(end - visible_off, glyph, n)) return false;
        end += n;
        before_last_ink = ink_end; before_last_ink_width = ink_width;
        if (cp == ' ' || cp == '\t') {
            stretch += text_space_stretch(glyph_advance);
            shrink += text_space_shrink(glyph_advance);
        } else {
            ink_end = end; ink_width = width; ink_stretch = stretch; ink_shrink = shrink;
        }
        previous_word = word;
    }
    if (!s_vertical && end > ink_end && (s_text[end - 1] == ' ' || s_text[end - 1] == '\t')) {
        if (resume == SIZE_MAX) resume = end;
        end = ink_end; width = ink_width; s_line[end - visible_off] = 0;
    }
    s_line_visible_off = visible_off;
    line_runs_build(block, visible_off, end);
    *line_width = (int)width;
    *next = resume == SIZE_MAX ? end : resume;
    if (!s_vertical)
        while (*next < limit && (s_text[*next] == ' ' || s_text[*next] == '\t')) ++*next;
    if (*next < s_len && (s_text[*next] == '\r' || s_text[*next] == '\n')) {
        size_t newline = *next;
        *next = newline + 1;
        if (s_text[newline] == '\r' && *next < s_len && s_text[*next] == '\n') (*next)++;
        *paragraph_end = !block || !block->line_break_after;
    }
    return *next > off;
}

#if KIIKO_PICO_RESCUE_LAYOUT
static bool measure_ink_row(layout_ink_row_t row, int *top, int *bottom) {
    size_t next;
    bool paragraph_end, heading;
    int px, width, indent, before, after;
    uint8_t align;
    if (row.offset == SIZE_MAX ||
        !take_line(row.offset, s_rect.width, s_rect.x, &next, &paragraph_end, &px,
                   &heading, &width, &indent, &align, &before, &after)) return false;

    slot_select_for(row.offset);
    const int baseline = row.y + ttf_ascender_px(px);
    int above = 0, below = 0;
    ttf_draw_set_runs(s_line_run_count ? s_line_runs : NULL, s_line_run_count);
    measure_pagination_line(px, &above, &below);
    ttf_draw_set_runs(NULL, 0);
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    if (above + below <= 0) return false;
    if (top) *top = baseline - above;
    if (bottom) *bottom = baseline + below;
    return true;
}

static void resolve_page_ink(layout_page_spacing_t *spacing) {
    if (!spacing->ink_pending) return;
    // 只在使用该页时测首末行字形；分页断点已经确定。/ Measure first and last ink only when this page is used.
    int first_top = 0;
    int last_bottom = spacing->stretch;
    int last_top = last_bottom - s_px;
    const int old_stroke = ttf_layout_measure_stroke(s_doc->ink_stroke);
    measure_ink_row(spacing->first, &first_top, NULL);
    measure_ink_row(spacing->last, &last_top, &last_bottom);
    ttf_layout_measure_stroke(old_stroke);
    int stretch = s_rect.height - (last_bottom - first_top);
#if !KIIKO_BOARD_METALIO47
    if (s_reading_line) stretch = horizontal_guide_stretch(stretch, spacing->gaps, last_bottom - last_top);
#endif
    spacing->ink_pending = false;
    if (stretch < 0) {
        spacing->gaps = 0;
        return;
    }
    spacing->top = -first_top;
    spacing->stretch = stretch;
}
#endif

// Discard blank paragraphs immediately before a heading. Keep other blank lines and all source offsets.
static size_t skip_heading_spacing(size_t off, size_t *checked) {
    if (!s_block_count || off < *checked) return off;
    size_t next = off;
    while (next < s_len) {
        if (reader_heading_at(next)) return next;
        size_t rest = visible_start(next, s_len);
        if (rest == s_len || (s_text[rest] != '\r' && s_text[rest] != '\n')) break;
        next = rest + 1;
        if (s_text[rest] == '\r' && next < s_len && s_text[next] == '\n') ++next;
    }
    *checked = next;
    return off;
}

// 卷后只略去空行和已判定的重复题头，正文、引文和插图留到下一页。
// Skip only blank lines and verified repeats after a volume; preserve prose, epigraphs and art on the next page.
static size_t after_volume(size_t off) {
    off = skip_image_spacing(off);
    while (off < s_len) {
        size_t next = visible_start(off, s_len);
        if (next == s_len) return next;
        if (s_text[next] != '\r' && s_text[next] != '\n') break;
        off = next + 1;
        if (s_text[next] == '\r' && off < s_len && s_text[off] == '\n') ++off;
        off = skip_image_spacing(off);
    }
    return off;
}


/* ---- 竖排 / Vertical setting ---- */

static int vertical_column_fit_width(int px, int pitch) {
#if !KIIKO_BOARD_METALIO47
    const int inset = (pitch - px) / 2;
    if (s_reading_line && inset < 2) return pitch + 2 - inset;
#else
    (void)px;
#endif
    return pitch;
}

// 竖排分页：整页自右向左铺列，列内自上而下；插图独占一页，前后各断一次。
// 每字是正立、抬到字格右上角还是转 90°，由字体引擎的竖排绘制统一决定。
// Vertical pagination: columns fill the page right to left and each column runs down; an
// illustration takes a page of its own, breaking both before and after it. Whether a glyph stands
// upright, lifts into the cell's corner or turns 90° is the font engine's vertical drawing rule.
static int layout_step_vertical(size_t *off_io, size_t *checked, int64_t *used_io) {
    size_t off = *off_io;
    const size_t len = s_len;
    if (off >= len) return 1;
    int64_t used = *used_io;
    size_t visible_off = skip_reader_spacing(skip_image_spacing(off));
    if (visible_off != off) {
        *off_io = visible_off;
        return visible_off >= len ? 1 : 0;
    }
    off = skip_heading_spacing(off, checked);
    if (off > s_pages[s_count - 1] && page_break_at(off)) {
        if (!used) s_pages[s_count - 1] = off;
        else if (!append_page(off, false)) return -1;
        used = 0;
    }
    const blk_t *block = block_at(off);
    int extent = heading_extent(block, off, s_rect);
    if (extent) {
        used += extent;
        off = skip_reader_spacing(heading_end(block));
        if (block->volume_start) {
            off = after_volume(off);
            if (off < len && !append_page(off, false)) return -1;
            used = 0;
        }
        *off_io = off;
        *used_io = used;
        return off >= len ? 1 : 0;
    }
    if (block && block->image >= 0 && off == block->offset) {
        int img_w = 0, img_h = 0;
        // 首页题头占的就是顶部这一条，插图不能在题头上开画。
        // The first page's heading owns the top band, so an illustration may not start there.
        bool heading_band = s_count == 1 && s_lead_height > 0;
        if (image_display_size(block->image, &img_w, &img_h)) {
            if ((used || heading_band) && !append_page(off, false)) return -1;
            if (!record_page_image(block->image, -1, 0, img_w, img_h)) return -1;
            off = block->offset + block->len;
            if (off < len && s_text[off] == '\n') ++off;
            // 图后另起一页给正文，图页自己只剩这一张图。
            // Start a fresh page for the text so the image page holds nothing else.
            if (off < len && !append_page(off, false)) return -1;
            used = 0;
        } else {
            if ((used || heading_band) && !append_page(off, false)) return -1;
            used = s_rect.width;
            off = block->offset + block->len;
            if (off < len && s_text[off] == '\n') ++off;
        }
        *off_io = off;
        *used_io = used;
        return off >= len ? 1 : 0;
    }
    int lead = s_count == 1 ? chapter_lead_extent() : 0;
    size_t next;
    bool paragraph_end, heading;
    int px, run_height, indent, margin_before, margin_after;
    uint8_t align;
    if (!take_line(off, book_layout_page_content_height(s_count - 1) - lead, 0, &next, &paragraph_end, &px, &heading,
                   &run_height, &indent, &align, &margin_before, &margin_after)) return -1;
    int pitch = line_height_for(px);
    if (pitch > s_rect.width) return -1;
    int leading = line_leading(block, margin_before, used, s_rect.width - pitch);
    const int fit = vertical_column_fit_width(px, pitch);
    if (used + leading + (fit <= s_rect.width ? fit : pitch) > s_rect.width) {
        if (!append_page(off, false)) return -1;
        *off_io = off;
        *used_io = 0;
        return 0;
    }
    used += leading + pitch;
    if (paragraph_end) used += gap_for(pitch, heading, px) + margin_after;
    off = next;
    *off_io = off;
    *used_io = used;
    return off >= len ? 1 : 0;
}

bool book_layout_build(const char* utf8, size_t len, EpdRect rect, int px) {
    return book_layout_build_blocks(utf8, len, NULL, 0, rect, px);
}

static const blk_t *banner_heading(const blk_t *image) {
    if (image+1==s_blocks+s_block_count || (image->page_break & HTML_BREAK_AFTER)) return NULL;
    const blk_t *next = image+1;
    return next->chapter_start && !next->reader_heading && !(next->page_break & HTML_BREAK_BEFORE) ? next : NULL;
}

static bool layout_prepare_doc(const char *utf8, size_t len, const blk_t *blocks, size_t count,
                               EpdRect rect, int px, size_t *out_off, size_t *out_checked,
                               int64_t *out_used, int *out_line_height) {
    if ((!utf8 && len) || len == SIZE_MAX || s_lead_skip > len || s_lead_height >= (unsigned)rect.height ||
        px <= 0 || px > INT_MAX / 3 ||
        rect.width <= 0 || rect.height <= 0 || rect.x < 0 || rect.y < 0 ||
        rect.x > INT_MAX - rect.width || rect.y > INT_MAX - rect.height) return false;
    int line_height = line_height_for(px);
    if (line_height > rect.height) return false;
#if KIIKO_PICO_RESCUE_LAYOUT
    s_doc->ink_stroke = ttf_get_stroke_adjust_fine();
#endif
    for (size_t off = 0; off < len;) {
        size_t n = codepoint_size(utf8 + off, len - off);
        if (!n) return false;
        off += n;
    }
    bool sparse = blocks && count && blocks[0].reader_heading == BOOK_HEADING_TXT;
    if (count) {
        if (!blocks || count > HTML_TEXT_MAX_BLOCKS) return false;
        size_t expected = 0;
        for (size_t i = 0; i < count; ++i) {
            const blk_t *b = &blocks[i];
            if ((sparse ? b->offset < expected || b->reader_heading != BOOK_HEADING_TXT :
                          b->offset != expected) ||
                b->offset >= len || !b->len || b->len > len - b->offset ||
                ((unsigned char)utf8[b->offset] & 0xc0) == 0x80) return false;
            size_t end = b->offset + b->len;
            if (sparse) {
                if (end < len && utf8[end] != '\n' && utf8[end] != '\r') return false;
                expected = end;
                continue;
            }
            if (i + 1 < count) {
                if (end >= len || utf8[end] != '\n') return false;
                expected = end + 1;
            } else if (end != len) return false;
        }
    }
    s_blocks = blocks;
    s_block_count = count;
    s_sparse_blocks = sparse;
    s_text = utf8;
    s_len = len;
    s_px = px;
    s_rect = rect;
    resolve_image_rect();
    s_line_capacity = len + 1 < 256 ? len + 1 : 256;
    s_line = heap_caps_malloc(s_line_capacity, PSRAM_CAPS);
    if (!s_line) return false;
    size_t off = skip_reader_spacing(s_lead_skip);
    size_t visible_off = skip_reader_spacing(skip_image_spacing(off));
    if (visible_off < len) off = visible_off;
    else if (!s_images_visible) {
        // 纯插图章节仍保留可检测的插图页，让跨章跳过逻辑继续前进。
        // Image-only chapters keep a detectable image page for the chapter-skip path.
        for (size_t i = 0; i < count; ++i)
            if (blocks[i].image >= 0 && blocks[i].offset >= off) { off = blocks[i].offset; break; }
    }
    size_t checked = 0;
    off = skip_heading_spacing(off, &checked);
    if (!append_page(off, false)) return false;
    *out_off = off;
    *out_checked = checked;
    *out_line_height = line_height;
    if (s_vertical) {
        *out_used = s_count == 1 && s_chapter_lead_width < (unsigned)s_rect.width
            ? (int64_t)s_chapter_lead_width : 0;
    } else {
        *out_used = chapter_lead_extent();
    }
    return true;
}

static int layout_step_horizontal(size_t *off_io, size_t *checked, int64_t *used_io, int *line_height_io) {
    size_t off = *off_io;
    const size_t len = s_len;
    if (off >= len) return 1;
    int64_t used = *used_io;
    int line_height = *line_height_io;
    const EpdRect rect = s_rect;
    const int px = s_px;
    const char *utf8 = s_text;
    size_t visible = skip_reader_spacing(skip_image_spacing(off));
    if (visible != off) {
        *off_io = visible;
        return visible >= len ? 1 : 0;
    }
    off = skip_heading_spacing(off, checked);
    if (off > s_pages[s_count - 1] && page_break_at(off)) {
        if (!used) s_pages[s_count - 1] = off;
        else if (!append_page(off, false)) return -1;
        used = 0;
    }
    const blk_t *block = block_at(off);
    const int height = book_layout_page_content_height(s_count - 1);
    EpdRect page_rect = rect;
    page_rect.height = height;
    int extent = heading_extent(block, off, page_rect);
    if (extent) {
        used += extent;
        s_page_has_text = true;
        s_page_text_bottom = used;
        s_last_line_x_end = 0;
        off = skip_reader_spacing(heading_end(block));
        if (block->volume_start) {
            off = after_volume(off);
            if (off < len && !append_page(off, false)) return -1;
            used = 0;
        }
        *off_io = off;
        *used_io = used;
        return off >= len ? 1 : 0;
    }
    if (block && block->image >= 0 && off == block->offset) {
        int img_w = 0, img_h = 0;
        if (image_display_size(block->image, &img_w, &img_h)) {
            // 小图标（注号等）贴着上一行末尾画，不占新行；其余插图按块级流排。
            // Small icons (footnote markers) attach to the end of the previous line instead of
            // claiming a new line; other illustrations stay block-level.
            const blk_t *title = banner_heading(block);
            const bool inline_icon = !title && s_last_line_x_end > 0 && line_height > 0 &&
                img_h <= line_height * 2 && img_w <= s_rect.width / 2 &&
                s_last_line_x_end + img_w + 4 <= s_rect.x + s_rect.width;
            if (inline_icon) {
                int iy = s_last_line_used + (line_height - img_h) / 2;
                if (iy < 0) iy = 0;
                if (!record_page_image(block->image, s_last_line_x_end + 2, iy, img_w, img_h)) return -1;
            } else {
                // 图是页面流里的一个块：放得下就留在本页，文字接着图下面排；放不下才翻页。
                // An image is one block in the page flow: keep it on this page when it fits and
                // let the text continue below it; only start a new page when it does not fit.
                int need = img_h;
                if (title) {
                    const int title_px = block_line_px(title, title->heading || title->authored_style);
                    const int together = img_h + px / 2 + line_height_for(title_px) +
                        title_px * title->margin_before_percent / 100;
                    if (together <= rect.height) need = together;
                }
                if (used && used + need > height) {
                    if (!append_page(off, false)) return -1;
                    used = 0;
                }
                if (!record_page_image(block->image, -1, (int)used, img_w, img_h)) return -1;
                used += img_h + px / 2; // 图下留半个行高 / half a line under the image
            }
        } else {
            // 取不到尺寸时退回整页显示，保证纯插图章节仍可被跨章跳过逻辑识别。
            // Without dimensions, fall back to a whole-page image so an image-only chapter
            // stays detectable by the chapter-skip path.
            if (used && !append_page(off, false)) return -1;
            used = rect.height;
        }
        off = block->offset + block->len;
        if (off < len && utf8[off] == '\n') ++off;
        *off_io = off;
        *used_io = used;
        return off >= len ? 1 : 0;
    }
    size_t next;
    bool paragraph_end, heading;
    int line_px, line_width, indent, margin_before, margin_after;
    uint8_t align;
    if (!take_line(off, s_rect.width, s_rect.x, &next, &paragraph_end, &line_px, &heading,
                   &line_width, &indent, &align, &margin_before, &margin_after)) return -1;
    (void)line_width; (void)indent; (void)align;
    line_height = line_height_for(line_px);
    *line_height_io = line_height;
    int leading = line_leading(block, margin_before, used, height - line_height);
    int fit_height = line_page_height(line_px, line_height, off, used + leading, height);
    if (fit_height > rect.height) return -1;
    if (used + leading + fit_height > height) {
        if (!append_page(off, true)) return -1;
        used = 0;
        leading = line_leading(block, margin_before, 0,
            book_layout_page_content_height(s_count - 1) - line_height);
        fit_height = line_fit_height(line_px, line_height);
    }
    // 记下这一行里的行内注号图标：x 用行内前缀宽度估算，y 落在该行内。
    // Record inline markers on this line: x from the measured prefix, y inside the line.
    for (size_t p = off; p + 3 <= next; ++p) {
        if ((uint8_t)s_text[p] != 0xEF || (uint8_t)s_text[p + 1] != 0xBF || (uint8_t)s_text[p + 2] != 0xBC)
            continue;
        int image = -1, iw = 0, ih = 0;
        if (!s_show_footnotes || !inline_icon_at(p, &image, &iw, &ih)) continue;
        char prefix[256];
        size_t plen = p - off;
        if (plen >= sizeof(prefix)) plen = sizeof(prefix) - 1;
        memcpy(prefix, s_text + off, plen);
        prefix[plen] = 0;
        int px_w = 0;
        if (plen) {
            slot_select_for(off);
            px_w = ttf_text_width_px(line_px, prefix);
            int points = 0;
            for (size_t pi = 0; pi < plen; ++pi)
                if (((unsigned char)prefix[pi] & 0xc0) != 0x80) ++points;
            if (points > 0) px_w += s_tracking_px * points;
        }
        int icon_x = rect.x + indent + px_w;
        int icon_y = (int)used + leading + (line_height - ih) / 2;
        if (icon_y < 0) icon_y = 0;
        if (!record_page_image(image, icon_x, icon_y, iw, ih)) return -1;
    }
    // 文字注号没有图标占位，按行内位置记下命中矩形（含字距补偿与实际注号宽度）。
    // Text markers carry no placeholder; record their in-line rect with tracking and marker width.
    for (size_t ni = 0; ni < s_inline_note_count; ++ni) {
        if (s_inline_notes[ni].image >= 0) continue;
        const size_t base_off = (s_line_visible_off >= off && s_line_visible_off < next) ? s_line_visible_off : off;
        size_t marker = s_inline_notes[ni].marker_offset;
        if (marker < base_off || marker >= next) continue;
        size_t badge_start = marker, badge_end = marker;
        int badge_slot_w = 0;
        (void)inline_badge_bounds_for_note(ni, base_off, next, line_px,
                                           &badge_start, &badge_end, &badge_slot_w);
        char prefix[256];
        size_t plen = badge_start - base_off;
        if (plen >= sizeof(prefix)) continue;
        memcpy(prefix, s_text + base_off, plen);
        prefix[plen] = 0;
        int px_w = 0;
        if (plen) {
            slot_select_for(base_off);
            px_w = ttf_text_width_px(line_px, prefix);
            int points = 0;
            for (size_t pi = 0; pi < plen; ++pi)
                if (((unsigned char)prefix[pi] & 0xc0) != 0x80) ++points;
            if (points > 0) px_w += s_tracking_px * points;
        }
        int marker_x = rect.x + indent + px_w;
        int marker_w = badge_slot_w > 0 ? badge_slot_w : (badge_slot_w < 0 ? 0 : line_px);
        size_t mlen = s_inline_notes[ni].marker_len;
        if (badge_slot_w == 0 && mlen > 0 && marker < next) {
            size_t avail = next - marker;
            if (mlen > avail) mlen = avail;
            char mstr[128];
            if (mlen < sizeof(mstr)) {
                memcpy(mstr, s_text + marker, mlen);
                mstr[mlen] = 0;
                slot_select_for(marker);
                int mw = ttf_text_width_px(line_px, mstr);
                int mpts = 0;
                for (size_t mi = 0; mi < mlen; ++mi)
                    if (((unsigned char)mstr[mi] & 0xc0) != 0x80) ++mpts;
                if (mpts > 1) mw += s_tracking_px * (mpts - 1);
                if (mw > 0) marker_w = mw;
            }
        }
        if (badge_slot_w >= 0 && marker_w < line_px / 2) marker_w = line_px / 2;
        if (marker_x < rect.x) marker_x = rect.x;
        int max_w = rect.x + rect.width - marker_x;
        if (max_w > 0 && marker_w > max_w) marker_w = max_w;
        int marker_y = (int)used + leading;
        if (marker_y < 0) marker_y = 0;
        if (!record_note_marker(s_count ? s_count - 1 : 0, ni, marker_x, marker_y,
                                marker_w, fit_height)) return -1;
    }
    if (s_line[0]) {
        s_page_has_text = true;
        s_page_text_bottom = used + leading + fit_height;
        if (s_vertical_justify) {
            s_doc->page_has_heading |= heading || (block && (block->heading_level || block->chapter_start));
            if (!s_doc->page_has_heading && s_image_count == s_page_img_start[s_count - 1]) {
                const int y = (int)(used + leading);
                s_doc->last_ink_bottom = y + fit_height;
#if KIIKO_PICO_RESCUE_LAYOUT
                if (!s_doc->page_rows) s_doc->first_ink_row = (layout_ink_row_t){off, y};
                s_doc->last_ink_row = (layout_ink_row_t){height - y <= line_height * 4 ? off : SIZE_MAX, y};
#else
                // Probe the first line and likely last lines without rasterizing the entire chapter.
                if (!s_doc->page_rows || height - y <= line_height * 4) {
                    slot_select_for(off);
                    const int baseline = ttf_ascender_px(line_px);
                    int above = 0, below = 0;
                    ttf_draw_set_runs(s_line_run_count ? s_line_runs : NULL, s_line_run_count);
                    measure_pagination_line(line_px, &above, &below);
                    ttf_draw_set_runs(NULL, 0);
                    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
                    if (above + below > 0) {
                        if (!s_doc->page_rows) s_doc->first_ink_top = y + baseline - above;
#if KIIKO_BOARD_METALIO47
                        if (!s_reading_line)
#endif
                            s_doc->last_ink_bottom = y + baseline + below;
                    }
                }
#endif
            }
            ++s_doc->page_rows;
        }
    }
    s_last_line_used = (int)used + leading;
    s_last_line_x_end = s_rect.x + indent + line_width;
    used += leading + line_height;
    if (paragraph_end) used += gap_for(line_height, heading, line_px) + margin_after;
    off = next;
    *off_io = off;
    *used_io = used;
    return off >= len ? 1 : 0;
}

static void layout_finish_horizontal(void) {
    // 整页只有一张插图时把它上下居中：贴顶会让插图页看起来像被裁掉了下半页。
    // Center a sheet that holds one illustration and no text: top alignment left the lower half
    // empty and read like a cropped page. A recorded offset above zero means a chapter heading
    // already owns that band, so those pages keep their image where the flow put it.
    for (size_t page = 0; page < s_count; ++page) {
        if (book_layout_page_image_count(page) != 1) continue;
        layout_image_t *rec = &s_images[s_page_img_start[page]];
        if (rec->y != 0 || rec->height >= s_image_rect.height) continue;
        size_t end = page + 1 < s_count ? s_pages[page + 1] : s_len;
        bool text = false;
        for (size_t i = 0; i < s_block_count && !text; ++i) {
            const blk_t *block = &s_blocks[i];
            if (block->image >= 0 || block->offset < s_pages[page] || block->offset >= end) continue;
            for (size_t k = 0; k < block->len; ++k) {
                char c = s_text[block->offset + k];
                if (c != ' ' && c != '\t' && c != '\r' && c != '\n') { text = true; break; }
            }
        }
        if (!text) rec->y = (int16_t)((s_image_rect.height - rec->height) / 2);
    }
}

bool book_layout_build_blocks(const char* utf8, size_t len, const blk_t* blocks, size_t count, EpdRect rect, int px) {
    book_layout_free();
    s_doc = &s_active;
    size_t off = 0, checked = 0;
    int64_t used = 0;
    int line_height = 0;
    if (!layout_prepare_doc(utf8, len, blocks, count, rect, px, &off, &checked, &used, &line_height))
        goto fail;
    if (s_vertical) {
        while (off < len) {
            if (layout_step_vertical(&off, &checked, &used) < 0) goto fail;
        }
        ttf_font_select(TTF_FONT_SLOT_SYSTEM);
        return true;
    }
    while (off < len) {
        if (layout_step_horizontal(&off, &checked, &used, &line_height) < 0) goto fail;
    }
    layout_finish_horizontal();
    // 测量会按 run 移动游标；还回去，后面的界面与状态栏仍从系统字体起。
    // Measuring moves the cursor across spans; hand it back so the UI and status bar still
    // start from the system face.
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    return true;
fail:
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    book_layout_free();
    return false;
}

size_t book_layout_page_count(void) { return s_count; }

size_t book_layout_page_start_offset(size_t page) {
    return page < s_count ? s_pages[page] : s_len;
}

size_t book_layout_page_for_offset(size_t off) {
    size_t lo = 0, hi = s_count;
    while (lo + 1 < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s_pages[mid] <= off) lo = mid;
        else hi = mid;
    }
    return lo;
}

// 两种范围都跳过空白行，不在没有文字的行上画阅读线。
// Whitespace-only lines get no guides in either span mode.
static bool line_has_ink(const char* line) {
    for (const char* at = line; at && *at; ++at)
        if (*at != ' ' && *at != '\t' && *at != '\r' && *at != '\n') return true;
    return false;
}

#if !KIIKO_BOARD_METALIO47
// 按实际字形留白画线，窄缝只画一个像素。/ Fit the guide to the ink gap, using one pixel in narrow gaps.
static void draw_guide_gap(uint8_t *fb, EpdRect body, EpdRect band, int start, int end, bool vertical) {
    const int row_start = vertical ? body.x : body.y;
    const int row_end = row_start + (vertical ? body.width : body.height);
    if (start < row_start) start = row_start;
    if (end > row_end) end = row_end;
    if (end <= start) return;
    const int thickness = end - start > 1 ? 2 : 1;
    const int center = start + (end - start - thickness + 1) / 2;

    const int edge = vertical ? body.y : body.x;
    const int bound = edge + (vertical ? body.height : body.width);
    int ink_start = s_reading_line_full ? edge : (vertical ? band.y : band.x);
    int ink_end = s_reading_line_full ? bound : ink_start + (vertical ? band.height : band.width);
    if (ink_start < edge) ink_start = edge;
    if (ink_end > bound) ink_end = bound;
    if (ink_end <= ink_start) return;
    const int dash = s_reading_line == 1 ? 19 : 2;
    const int period = s_reading_line == 1 ? 31 : 13;
    bool drew = false;
    for (int pos = edge; pos < ink_end; pos += period) {
        const int first = pos < ink_start ? ink_start : pos;
        const int last = pos + dash < ink_end ? pos + dash : ink_end;
        if (last <= first) continue;
        epd_fill_rect(vertical ? (EpdRect){center, first, thickness, last - first}
                               : (EpdRect){first, center, last - first, thickness}, 0x50, fb);
        drew = true;
    }
    if (!drew) {
        const int length = ink_end - ink_start < dash ? ink_end - ink_start : dash;
        epd_fill_rect(vertical ? (EpdRect){center, ink_start, thickness, length}
                               : (EpdRect){ink_start, center, length, thickness}, 0x50, fb);
    }
}

static void draw_guide_between(uint8_t *fb, EpdRect body, EpdRect previous, EpdRect current,
                               bool vertical, int paragraph_space) {
    if (previous.width <= 0 || previous.height <= 0 || current.width <= 0 || current.height <= 0) return;
    const int start = vertical ? current.x + current.width : previous.y + previous.height;
    int end = vertical ? previous.x : current.y;
    if (paragraph_space > 0 && end > start) {
        // 段前后附加留白放在线下，紧排也保留实际可用的画线空间。
        // Keep extra paragraph space below the guide, with room for the stroke in tight layouts.
        const int minimum = end - start < 2 ? end : start + 2;
        end -= paragraph_space;
        if (end < minimum) end = minimum;
    }
    draw_guide_gap(fb, body, previous, start, end, vertical);
}

static void draw_vertical_guide_tail(uint8_t *fb, EpdRect body, EpdRect band, int pitch) {
    if (!s_reading_line || band.width <= 0 || band.height <= 0) return;
    const int blank = pitch - band.width;
    const int gap = blank > READING_LINE_TAIL ? blank : READING_LINE_TAIL;
    draw_guide_gap(fb, body, band, band.x - gap, band.x, true);
}

static void draw_horizontal_guide_tail(uint8_t *fb, EpdRect body, EpdRect band, int pitch) {
    if (!s_reading_line || band.width <= 0 || band.height <= 0) return;
    const int floor = band.y + band.height;
    int end = floor + horizontal_guide_tail_room(band.height, pitch);
    const int page_end = body.y + body.height;
    if (end > page_end) end = page_end;
    const int start = end - floor > 2 ? end - 2 : floor;
    draw_guide_gap(fb, body, band, start, end, false);
}

static EpdRect prior_guide_band(void) {
    return s_idle_draw && s_idle_draw->started ? s_idle_draw->previous_guide_band : (EpdRect){0};
}
#endif

// 画一列：字格居中于列宽，列内自上而下逐字；转 90° 的字走旋转绘制，右上角标点抬高半格。
// 完整列把余量摊到字间，和横排的两端对齐同一套规则。
// Draw one column: em boxes are centered across the column pitch and glyphs run downward.
// Rotated glyphs use the rotated draw and corner marks lift half a cell. A complete column
// spreads its slack between glyphs, mirroring horizontal justification.
static void draw_vertical_column(uint8_t* fb, EpdRect rect, int left, int pitch, int lead,
                                 int px, int indent, uint8_t align, int run_height,
                                 bool justify, EpdRect *previous_band) {
    const int cell = left + (pitch - px) / 2;
    const int available = rect.height - lead;
    const size_t line_len = strlen(s_line);
    int y = rect.y + lead + indent;
    // 竖排里的居中与右对齐是列内的纵向对齐，和横排的行内对齐一一对应。
    // Centering and end alignment in vertical setting line the column up vertically, mirroring
    // their horizontal meaning inside a line.
    if (align == 1) y += (available - indent - run_height) / 2;
    else if (align == 2) y += available - indent - run_height;
    int extra = 0;
    int glyph_count = 0;
    for (size_t at = 0; at < line_len;) {
        size_t n = codepoint_size(s_line + at, line_len - at);
        if (!n) break;
        ++glyph_count;
        at += n;
    }
    if (justify) {
        int slack = available - indent - run_height;
        if (glyph_count > 1 && slack > 0) extra = slack / (glyph_count - 1);
    }
#if KIIKO_BOARD_METALIO47
    (void)previous_band;
    if (s_reading_line && line_has_ink(s_line)) {
        // 阅读线跟着列走，位置在列的右侧：把整页逆时针转 90° 来读这一列，横排的「字下」正落在这里。
        // 原先画在列中线上（cell + px/2），等于穿字而过，看上去就是错乱。
        // 上下位置滑杆在竖排里横着移动这条线；再往里就压字了，所以夹在字格右边。
        // The guide follows the column and runs down its right side: turn the page 90° counter-clockwise
        // to read the column as a horizontal line and the horizontal "under the glyphs" lands here. It
        // used to sit on the column's centre line, straight through the glyphs. The offset slider moves
        // it sideways; it is clamped to the right of the glyph cell so it can never bite into the text.
        const int cell_left = left + (pitch - px) / 2;
        int guide_x = left + pitch - 2 + s_reading_line_offset;
        if (guide_x < cell_left + px + 1) guide_x = cell_left + px + 1;
        const int dash = s_reading_line == 1 ? 19 : 2;
        const int period = s_reading_line == 1 ? 31 : 13;
        // 虚实节奏从页上边起算，每列一致；整列铺满正文高度，跟随文字保留列首/列尾留白。
        // Count dashes from the page top for a shared rhythm; full columns span the body height,
        // while following text preserves leading/trailing blanks.
        const int ink_top = s_reading_line_full ? rect.y : y;
        int ink_bottom = s_reading_line_full ? rect.y + rect.height :
            y + ttf_vertical_text_height_px(px, s_line, s_tracking_px + extra);
        if (ink_bottom > rect.y + rect.height) ink_bottom = rect.y + rect.height;
        for (int pos = rect.y; pos < rect.y + rect.height; pos += period) {
            int top = pos, bottom = pos + dash;
            if (bottom > rect.y + rect.height) bottom = rect.y + rect.height;
            if (top < ink_top) top = ink_top;
            if (bottom > ink_bottom) bottom = ink_bottom;
            if (bottom > top) epd_fill_rect((EpdRect){guide_x, top, 2, bottom - top}, 0x50, fb);
        }
    }
#else
    EpdRect band = {0};
    if (s_reading_line && line_has_ink(s_line)) {
        band = (EpdRect){cell, y, px, ttf_vertical_text_height_px(px, s_line, s_tracking_px + extra)};
        draw_guide_between(fb, rect, *previous_band, band, true, 0);
    }
    *previous_band = band;
#endif
    // 整列一次交给字体引擎：它按 run 换字体，并按竖排规则决定每字正立、抬角还是转 90°。
    // Hand the whole column to the font engine: it follows the run table for faces and decides
    // per glyph whether it stands upright, lifts into the corner or turns 90°.
    ttf_draw_set_runs(s_line_run_count ? s_line_runs : NULL, s_line_run_count);
    (void)ttf_draw_text_px_vertical(fb, cell, y, px, s_line, s_tracking_px + extra, 0, 15);
    // 画完把游标还回去：页面其它文字、界面和状态栏都按系统字体走。
    // Hand the cursor back: every other page, the UI and the status bar use the system face.
    ttf_draw_set_runs(NULL, 0);
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
}

// 竖排绘制：与 build_vertical 走同样的折列与页界，只是这里落笔。
// Vertical drawing: the same column walk and page boundaries as build_vertical, inking as it goes.
static void draw_vertical_page(uint8_t* fb, size_t page, EpdRect rect) {
    size_t off = s_pages[page];
    size_t end = page + 1 < s_count ? s_pages[page + 1] : s_len;
    int64_t used = page == 0 && s_chapter_lead_width < (unsigned)rect.width
        ? (int64_t)s_chapter_lead_width : 0;
    uint32_t img_at = s_page_img_start ? s_page_img_start[page] : 0;
    const uint32_t img_end = s_page_img_start ? s_page_img_start[page + 1] : 0;
    if (s_idle_draw && s_idle_draw->started) {
        off=s_idle_draw->offset;used=s_idle_draw->used;img_at=s_idle_draw->image_at;
    }
    EpdRect previous_band = {0};
#if !KIIKO_BOARD_METALIO47
    previous_band = prior_guide_band();
    int tail_pitch = s_idle_draw ? s_idle_draw->last_guide_pitch : 0;
    EpdRect tail_band = s_idle_draw ? s_idle_draw->last_guide_band : (EpdRect){0};
#endif
    while (off < end) {
        size_t visible = skip_reader_spacing(skip_image_spacing(off));
        if (visible != off) { off = visible; continue; }
        const blk_t* image_block = block_at(off);
        int extent = heading_extent(image_block, off, rect);
        if (extent) {
            previous_band = (EpdRect){0};
#if !KIIKO_BOARD_METALIO47
            tail_band = (EpdRect){0};
#endif
            draw_flow_heading(fb, rect, (int)used, extent, image_block);
            used += extent;
            off = image_block->volume_start ? end : skip_reader_spacing(heading_end(image_block));
            if (!s_idle_draw) continue;
            s_idle_draw->offset=off;s_idle_draw->used=used;s_idle_draw->image_at=img_at;
#if !KIIKO_BOARD_METALIO47
            s_idle_draw->previous_guide_band = previous_band;
            s_idle_draw->last_guide_band = tail_band;
            s_idle_draw->last_guide_pitch = tail_pitch;
#endif
            s_idle_draw->started=true;s_idle_draw->complete=off>=end;
            return;
        }
        if (image_block && image_block->image >= 0 && off == image_block->offset) {
            previous_band = (EpdRect){0};
#if !KIIKO_BOARD_METALIO47
            tail_band = (EpdRect){0};
#endif
            // 插图独占一页，位置由调用方按整页图绘制；记录只用于识别这一页。
            // The illustration owns its page and the caller draws it whole; the record only marks
            // the page.
            while (img_at < img_end && s_images[img_at].image != image_block->image) ++img_at;
            if (img_at < img_end) ++img_at;
            off = image_block->offset + image_block->len;
            if (off < end && s_text[off] == '\n') ++off;
            continue;
        }
        int lead = page == 0 ? chapter_lead_extent() : 0;
        size_t next;
        bool paragraph_end, heading;
        int px, run_height, indent, margin_before, margin_after;
        uint8_t align;
        if (!take_line(off, rect.height - lead, 0, &next, &paragraph_end, &px, &heading,
                       &run_height, &indent, &align, &margin_before, &margin_after)) { if(s_idle_draw)s_idle_draw->failed=true; return; }
        int pitch = line_height_for(px);
        int leading = line_leading(image_block,margin_before,used,rect.width-pitch);
        const int fit = vertical_column_fit_width(px, pitch);
        if (used + leading + (fit <= rect.width ? fit : pitch) > rect.width) break;
        used += leading;
        if (s_line[0]) {
            const blk_t* block = block_at(off);
            bool final_column = paragraph_end || next >= s_len ||
                (block && next >= block->offset + block->len);
            int saved_weight = begin_heading_weight(block);
            if (block && block->reader_heading) align = 0;
            draw_vertical_column(fb, rect, rect.x + rect.width - (int)used - pitch, pitch, lead,
                                 px, indent, align, run_height,
                                 !heading && !align &&
                                 (!final_column || run_height > rect.height - lead - indent), &previous_band);
            if (saved_weight) ttf_set_weight(saved_weight);
        } else previous_band = (EpdRect){0};
#if !KIIKO_BOARD_METALIO47
        if (previous_band.width > 0 && previous_band.height > 0) {
            tail_band = previous_band;
            tail_pitch = pitch;
        }
#endif
        used += pitch;
        if (paragraph_end) used += gap_for(pitch, heading, px) + margin_after;
        off = next;
        if (s_idle_draw && off < end) {
            s_idle_draw->offset=off;s_idle_draw->used=used;s_idle_draw->image_at=img_at;
#if !KIIKO_BOARD_METALIO47
            s_idle_draw->previous_guide_band = previous_band;
            s_idle_draw->last_guide_band = tail_band;
            s_idle_draw->last_guide_pitch = tail_pitch;
#endif
            s_idle_draw->started=true;s_idle_draw->complete=false;
            return;
        }
    }
#if !KIIKO_BOARD_METALIO47
    draw_vertical_guide_tail(fb, rect, tail_band, tail_pitch);
#endif
}

// 构造带行内注号图标的行：按占位符切段绘字，图标位置留给 app 覆盖绘制。
// Draw a line that carries inline footnote icons: split at placeholders and leave the icon gaps.
static void draw_line_with_icons(uint8_t* fb, int x, int baseline, int line_px,
                                 size_t off, size_t next) {
    static S31_LAYOUT_EXT_BSS char seg[512];
    const char *p = s_line;
    size_t source = off;
    int cursor = x;
    while (*p) {
        const char *q = strstr(p, "\xEF\xBF\xBC");
        size_t len = q ? (size_t)(q - p) : strlen(p);
        if (len) {
            if (len >= sizeof(seg)) len = sizeof(seg) - 1;
            memcpy(seg, p, len);
            seg[len] = 0;
            int width = ttf_text_width_px(line_px, seg);
            int points = 0;
            for (size_t i = 0; i < len; ++i)
                if (((unsigned char)seg[i] & 0xc0) != 0x80) ++points;
            if (points > 1) width += s_tracking_px * (points - 1);
            ttf_draw_text_px(fb, cursor, baseline, line_px, seg, EPD_DRAW_ALIGN_LEFT, 0, 15);
            cursor += width;
        }
        if (!q) break;
        // 占位符在正文里的位置按顺序对应注表，图标宽度取排版同一次探测的结果。
        // Placeholders map to the note table in order; the icon width comes from the same probe.
        size_t icon_off = SIZE_MAX;
        while (source + 3 <= next) {
            if ((uint8_t)s_text[source] == 0xEF && (uint8_t)s_text[source + 1] == 0xBF &&
                (uint8_t)s_text[source + 2] == 0xBC) {
                icon_off = source;
                source += 3;
                break;
            }
            ++source;
        }
        int iw = 0, ih = 0;
        if (icon_off != SIZE_MAX && inline_icon_at(icon_off, NULL, &iw, &ih)) cursor += s_show_footnotes ? iw : 0;
        else cursor += line_px;
        p = q + 3;
    }
}

static bool line_has_inline_icon(const char* line) { return strstr(line, "\xEF\xBF\xBC") != NULL; }

void book_layout_draw_page(uint8_t* fb, size_t page, EpdRect rect, int px) {
    if (!fb || page >= s_count || px != s_px || rect.width != s_rect.width ||
        rect.height != s_rect.height || rect.x < 0 || rect.y < 0 ||
        rect.x > INT_MAX - rect.width || rect.y > INT_MAX - rect.height) return;
    // 走回退路径的"整页插图"没有图片记录：这里没有文字可画，那张图由调用方绘制，直接返回。
    // 有记录时说明图片已经流进正文，文字和图一起排。
    // A whole-page image from the fallback path has no record: there is no text to draw here and
    // the caller draws that image, so return. With records the image flowed into the page and the
    // text lays out alongside it.
    if (book_layout_page_image(page) >= 0 && book_layout_page_image_count(page) == 0) return;
#if !KIIKO_BOARD_METALIO47
    const EpdRect guide_body = rect;
#endif
    rect.height = book_layout_page_content_height(page);
    rect.y += book_layout_page_top_padding(page);
    if (s_vertical) { draw_vertical_page(fb, page, rect); return; }
    size_t off = s_pages[page];
    size_t end = page + 1 < s_count ? s_pages[page + 1] : s_len;
    int64_t used = page == 0 ? chapter_lead_extent() : 0;
    // 本页插图按出现顺序排在池里，游标走到哪个块就用哪条记录，不必再查表。
    // This page's images sit in the pool in encounter order, so the walk just consumes them in
    // turn instead of looking each one up.
    uint32_t img_at = s_page_img_start ? s_page_img_start[page] : 0;
    const uint32_t img_end = s_page_img_start ? s_page_img_start[page + 1] : 0;
    unsigned row = 0;
    if (s_idle_draw && s_idle_draw->started) {
        off=s_idle_draw->offset;used=s_idle_draw->used;img_at=s_idle_draw->image_at;
        row = s_idle_draw->text_rows;
    }
#if !KIIKO_BOARD_METALIO47
    int tail_pitch = s_idle_draw ? s_idle_draw->last_guide_pitch : 0;
    int tail_paragraph_space = s_idle_draw ? s_idle_draw->last_guide_paragraph_space : 0;
    EpdRect tail_band = s_idle_draw ? s_idle_draw->last_guide_band : (EpdRect){0};
#endif
    while (off < end) {
        size_t visible = skip_reader_spacing(skip_image_spacing(off));
        if (visible != off) { off = visible; continue; }
        const blk_t* image_block = block_at(off);
        int extent = heading_extent(image_block, off, rect);
        if (extent) {
#if !KIIKO_BOARD_METALIO47
            tail_band = (EpdRect){0};
#endif
            draw_flow_heading(fb, rect, (int)used, extent, image_block);
            used += extent;
            off = image_block->volume_start ? end : skip_reader_spacing(heading_end(image_block));
            if (!s_idle_draw) continue;
            s_idle_draw->offset=off;s_idle_draw->used=used;s_idle_draw->image_at=img_at;
#if !KIIKO_BOARD_METALIO47
            s_idle_draw->last_guide_band = tail_band;
#endif
            s_idle_draw->started=true;s_idle_draw->complete=off>=end;
            return;
        }
        if (image_block && image_block->image >= 0 && off == image_block->offset) {
#if !KIIKO_BOARD_METALIO47
            tail_band = (EpdRect){0};
#endif
            while (img_at < img_end && s_images[img_at].image != image_block->image) ++img_at;
            if (img_at < img_end) {
                const layout_image_t* rec = &s_images[img_at++];
                used = (int64_t)rec->y + rec->height + s_px / 2;
            }
            off = image_block->offset + image_block->len;
            if (off < end && s_text[off] == '\n') ++off;
            continue;
        }
        size_t next;
        bool paragraph_end, heading;
        int line_px, line_width, indent, margin_before, margin_after;
        uint8_t align;
        if (!take_line(off, s_rect.width, s_rect.x, &next, &paragraph_end, &line_px, &heading,
                       &line_width, &indent, &align, &margin_before, &margin_after)) { if(s_idle_draw)s_idle_draw->failed=true; return; }
        int line_height = line_height_for(line_px);
        int leading = line_leading(image_block,margin_before,used,rect.height-line_height);
        if (used + leading + line_page_height(line_px,line_height,off,used+leading,rect.height) > rect.height) break;
        used += leading;
        const int paragraph_space = paragraph_end ? gap_for(line_height, heading, line_px) + margin_after : 0;
#if !KIIKO_BOARD_METALIO47
        EpdRect band = {0};
#endif
        if (s_line[0]) {
            int x = rect.x + indent;
            int available = rect.width - indent;
            if (align == 1) x += (available - line_width) / 2;
            else if (align == 2) x += available - line_width;
            // 行基线整行共用，取行首那一段的字体，免得同一行上下浮动。
            // The baseline is shared by the whole line, so take it from the span the line
            // starts in and keep the line from floating.
            slot_select_for(off);
            const int row_leading = distributed_leading(page, row++);
            int row_y = rect.y + (int)used + row_leading;
            int baseline = row_y + ttf_ascender_px(line_px);
            const blk_t *line_block = block_at(off);
            bool final_line = paragraph_end || next >= s_len ||
                (line_block && next >= line_block->offset + line_block->len);
            // 完整正文行对齐到统一右边界；悬挂标点最多使用少量右侧留白。
            // Justify complete body lines; a hanging closer may use a small part of the right margin.
            const bool fitted = !heading && !align && (!final_line || line_width > available);
            int line_extent = line_width > 0 ? line_width : 0;
            if (fitted) {
                int hang = s_rect.x > 4 ? line_px / 3 : 0;
                if (hang > s_rect.x - 4) hang = s_rect.x - 4;
                line_extent = line_width > available ? available + hang : available;
            }
#if KIIKO_BOARD_METALIO47
            // 跟随文字保留缩进、行尾和对齐留白；整行模式铺满正文宽度。
            // 两种范围均从页左边起算虚实节奏，不改变文字布局。
            // Follow text preserves indent, trailing and alignment blanks; full-row spans the body.
            // Both count dashes from the page's left edge without changing text layout.
            if (s_reading_line && line_has_ink(s_line)) {
                int guide_y = row_y + line_px + (line_height - line_px) / 2 +
                              s_reading_line_offset;
                int dash = s_reading_line == 1 ? 19 : 2;
                int period = s_reading_line == 1 ? 31 : 13;
                const int ink_left = s_reading_line_full ? rect.x : x;
                const int ink_right = s_reading_line_full ? rect.x + rect.width : x + line_extent;
                for (int dx = 0; dx < rect.width; dx += period) {
                    int left = rect.x + dx, right = rect.x + dx + dash;
                    if (right > rect.x + rect.width) right = rect.x + rect.width;
                    if (left < ink_left) left = ink_left;
                    if (right > ink_right) right = ink_right;
                    if (right > left)
                        epd_fill_rect((EpdRect){left, guide_y, right - left, 2}, 0x50, fb);
                }
            }
#endif
            // 绘制按 run 换字体：行宽、字距、两端对齐的算法一个字没动，只有取字形的槽跟着走。
            // Drawing follows the runs: width, tracking and justification math are untouched,
            // only the slot each glyph comes from changes.
            int saved_weight = begin_heading_weight(line_block);
            ttf_draw_set_runs(s_line_run_count ? s_line_runs : NULL, s_line_run_count);
#if defined(ESP_PLATFORM)
            size_t probe_starts[16], probe_ends[16], probe_rec[16];
            int probe_slots[16], probe_x0[16], probe_x1[16], probe_count = 0;
            const bool probe_ok = s_note_marker_count && s_inline_notes && !line_has_inline_icon(s_line);
            if (probe_ok) {
                const size_t line_len = strlen(s_line);
                const size_t base_off = (s_line_visible_off >= off && s_line_visible_off < next) ? s_line_visible_off : off;
                for (size_t k = 0; k < s_note_marker_count && probe_count < 16; ++k) {
                    if (s_note_markers[k].page != page) continue;
                    const size_t ni = s_note_markers[k].note;
                    if (ni >= s_inline_note_count || s_inline_notes[ni].image >= 0) continue;
                    const size_t moff = s_inline_notes[ni].marker_offset;
                    if (moff < base_off || moff >= next) continue;
                    size_t bs = moff, be = moff + s_inline_notes[ni].marker_len;
                    int slot_w = 0;
                    if (!inline_badge_bounds_for_note(ni, base_off, next, line_px, &bs, &be, &slot_w)) {
                        bs = moff;
                        be = moff + s_inline_notes[ni].marker_len;
                        slot_w = 0;
                    }
                    if (be <= bs) continue;
                    size_t start = bs - base_off;
                    size_t mlen = be - bs;
                    if (start >= line_len) continue;
                    if (mlen > line_len - start) mlen = line_len - start;
                    if (memcmp(s_line + start, s_text + bs, mlen) != 0) continue;
                    probe_starts[probe_count] = start;
                    probe_ends[probe_count] = start + mlen;
                    probe_slots[probe_count] = slot_w;
                    probe_x0[probe_count] = INT_MAX;
                    probe_x1[probe_count] = INT_MIN;
                    probe_rec[probe_count] = k;
                    ++probe_count;
                }
                if (probe_count)
                    ttf_draw_set_span_probe(probe_starts, probe_ends, probe_slots,
                                            probe_x0, probe_x1, probe_count);
            }
#endif
            if (line_has_inline_icon(s_line))
                draw_line_with_icons(fb, x, baseline, line_px, off, next);
            else if (fitted)
                ttf_draw_text_px_fitted(fb, x, baseline, line_px, s_line, s_tracking_px,
                                        line_extent, 0, 15);
            else if (s_tracking_px && !heading)
                ttf_draw_text_px_spaced(fb, x, baseline, line_px, s_line, s_tracking_px, 0, 15);
            else
                ttf_draw_text_px(fb, x, baseline, line_px, s_line, EPD_DRAW_ALIGN_LEFT, 0, 15);
#if defined(ESP_PLATFORM)
            if (probe_count) {
                ttf_draw_set_span_probe(NULL, NULL, NULL, NULL, NULL, 0);
                for (int j = 0; j < probe_count; ++j) {
                    if (probe_slots[j] < 0) continue;
                    if (probe_x0[j] == INT_MAX || probe_x1[j] == INT_MIN || probe_x1[j] <= probe_x0[j]) continue;
                    int x0 = probe_x0[j] < 0 ? 0 : probe_x0[j];
                    int x1 = probe_x1[j];
                    if (x1 > x0) {
                        s_note_markers[probe_rec[j]].x = x0;
                        s_note_markers[probe_rec[j]].w = x1 - x0;
                    }
                }
            }
#endif
#if !KIIKO_BOARD_METALIO47
            if (s_reading_line && line_has_ink(s_line)) {
                int above = 0, below = 0;
                ttf_measure_line_px(line_px, s_line, &above, &below);
                band = above + below > 0
                    ? (EpdRect){x, baseline - above, line_extent, above + below}
                    : (EpdRect){x, row_y, line_extent, line_px};
                draw_guide_between(fb, guide_body, tail_band, band, false, tail_paragraph_space + leading);
                if (band.width > 0 && band.height > 0) {
                    tail_band = band;
                    tail_pitch = line_height + distributed_leading(page, row) - row_leading;
                    tail_paragraph_space = paragraph_space;
                }
            }
#endif
            // 画完把游标还回去：页面其它文字、界面和状态栏都按系统字体走。
            // Hand the cursor back: every other page, the UI and the status bar use the system
            // face.
            ttf_draw_set_runs(NULL, 0);
            ttf_font_select(TTF_FONT_SLOT_SYSTEM);
            if (saved_weight) ttf_set_weight(saved_weight);
        }
#if !KIIKO_BOARD_METALIO47
        if (band.width <= 0 || band.height <= 0) {
            draw_horizontal_guide_tail(fb, guide_body, tail_band, tail_pitch);
            tail_band = (EpdRect){0};
        }
#endif
        used += line_height + paragraph_space;
        off = next;
        if (s_idle_draw && off < end) {
            s_idle_draw->offset=off;s_idle_draw->used=used;s_idle_draw->image_at=img_at;
            s_idle_draw->text_rows = row;
#if !KIIKO_BOARD_METALIO47
            s_idle_draw->last_guide_band = tail_band;
            s_idle_draw->last_guide_pitch = tail_pitch;
            s_idle_draw->last_guide_paragraph_space = tail_paragraph_space;
#endif
            s_idle_draw->started=true;s_idle_draw->complete=false;
            return;
        }
    }
#if !KIIKO_BOARD_METALIO47
    draw_horizontal_guide_tail(fb, guide_body, tail_band, tail_pitch);
#endif
}

int book_layout_draw_slice(uint8_t *fb,size_t page,EpdRect rect,int px,book_layout_draw_cursor_t *cursor) {
    if(!cursor||!fb||s_idle_draw||page>=s_count||px!=s_px||rect.width!=s_rect.width||rect.height!=s_rect.height)return -1;
    if(!cursor->generation){cursor->generation=s_generation;cursor->page=page;}
    if(cursor->generation!=s_generation||cursor->page!=page||cursor->failed)return -1;
    if(cursor->complete)return 1;
    cursor->complete=true;
    s_idle_draw=cursor;
    book_layout_draw_page(fb,page,rect,px);
    s_idle_draw=NULL;
    ttf_draw_set_runs(NULL,0);ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    return cursor->failed?-1:cursor->complete?1:0;
}

struct book_layout_stage {
    book_layout_doc_t doc;
    size_t off;
    size_t checked;
    int64_t used;
    int line_height;
    uint32_t draw_generation;
    bool vertical;
    bool done;
    bool failed;
};

book_layout_stage_t *book_layout_stage_begin(const book_layout_stage_params_t *params) {
    if (!params) return NULL;
    book_layout_stage_t *stage = heap_caps_malloc(sizeof(*stage), PSRAM_CAPS);
    if (!stage) return NULL;
    memset(stage, 0, sizeof(*stage));
    stage->doc.runs = (params->runs && params->run_count) ? params->runs : NULL;
    stage->doc.run_count = stage->doc.runs ? params->run_count : 0;
    stage->doc.inline_notes = params->inline_notes;
    stage->doc.inline_note_count = params->inline_note_count;
    stage->doc.dims_fn = params->dims_fn;
    stage->doc.dims_ctx = params->dims_ctx;
    stage->doc.lead_skip = params->lead_skip;
    stage->doc.lead_height = params->lead_height;
    stage->doc.chapter_lead_width = params->lead_width;
    stage->vertical = s_vertical;
    if (++s_stage_generation == 0) ++s_stage_generation;
    stage->draw_generation = s_stage_generation;

    book_layout_doc_t *prev = s_doc;
    s_doc = &stage->doc;
    bool ok = layout_prepare_doc(params->utf8, params->len, params->blocks, params->block_count,
                                 params->rect, params->px, &stage->off, &stage->checked,
                                 &stage->used, &stage->line_height);
    if (ok && stage->off >= stage->doc.len) {
        if (!stage->vertical) layout_finish_horizontal();
        stage->done = true;
    }
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    s_doc = prev;
    if (!ok) {
        doc_release_buffers(&stage->doc);
        free(stage);
        return NULL;
    }
    return stage;
}

int book_layout_stage_step(book_layout_stage_t *stage, unsigned max_steps) {
    if (!stage || stage->failed) return -1;
    if (stage->done) return 1;
    if (!max_steps) max_steps = 1;
    book_layout_doc_t *prev = s_doc;
    s_doc = &stage->doc;
    int result = 0;
    for (unsigned step = 0; step < max_steps; ++step) {
        result = stage->vertical
            ? layout_step_vertical(&stage->off, &stage->checked, &stage->used)
            : layout_step_horizontal(&stage->off, &stage->checked, &stage->used, &stage->line_height);
        if (result != 0) break;
    }
    if (result < 0) {
        doc_release_buffers(&stage->doc);
        stage->failed = true;
    } else if (result > 0) {
        if (!stage->vertical) layout_finish_horizontal();
        stage->done = true;
    }
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    s_doc = prev;
    return result;
}

size_t book_layout_stage_page_count(const book_layout_stage_t *stage) {
    return stage && !stage->failed ? stage->doc.count : 0;
}

int book_layout_stage_page_image_count(const book_layout_stage_t *stage, size_t page) {
    if (!stage || stage->failed || page >= stage->doc.count || !stage->doc.page_img_start) return 0;
    return (int)(stage->doc.page_img_start[page + 1] - stage->doc.page_img_start[page]);
}

int book_layout_stage_page_image(const book_layout_stage_t *stage, size_t page) {
    if (!stage || stage->failed || page >= stage->doc.count || !stage->doc.block_count) return -1;
    book_layout_doc_t *prev = s_doc;
    s_doc = (book_layout_doc_t *)&stage->doc;
    int image = book_layout_page_image(page);
    s_doc = prev;
    return image;
}

int book_layout_stage_draw_slice(book_layout_stage_t *stage, uint8_t *fb, size_t page,
                                 EpdRect rect, int px, book_layout_draw_cursor_t *cursor) {
    if (!stage || !stage->done || stage->failed || !cursor || !fb || s_idle_draw ||
        page >= stage->doc.count || px != stage->doc.px ||
        rect.width != stage->doc.rect.width || rect.height != stage->doc.rect.height) {
        return -1;
    }
    if (!cursor->generation) {
        cursor->generation = stage->draw_generation;
        cursor->page = page;
    }
    if (cursor->generation != stage->draw_generation || cursor->page != page || cursor->failed) {
        return -1;
    }
    if (cursor->complete) return 1;
    cursor->complete = true;
    book_layout_doc_t *prev = s_doc;
    s_doc = &stage->doc;
    s_idle_draw = cursor;
    book_layout_draw_page(fb, page, rect, px);
    s_idle_draw = NULL;
    s_doc = prev;
    ttf_draw_set_runs(NULL, 0);
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    return cursor->failed ? -1 : cursor->complete ? 1 : 0;
}

bool book_layout_stage_commit(book_layout_stage_t *stage, void *dims_ctx) {
    if (!stage || !stage->done || stage->failed) return false;
    doc_release_buffers(&s_active);
    s_active = stage->doc;
    s_active.dims_ctx = dims_ctx;
    s_doc = &s_active;
    ++s_generation;
    free(stage);
    return true;
}

void book_layout_stage_free(book_layout_stage_t *stage) {
    if (!stage) return;
    if (s_doc == &stage->doc) s_doc = &s_active;
    doc_release_buffers(&stage->doc);
    free(stage);
}
