#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify the Pico reader sample page and the independent wallpaper preview."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'boards/pico/src/main/book/book_ticket.c'
unit = r'''
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define BOOK_COVER_W 176
#define BOOK_COVER_H 240
#define UI_GRAY_WHITE 255
#define UI_MAIN_MODULE_GRAY 224
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
enum { EPD_DRAW_ALIGN_LEFT, EPD_DRAW_ALIGN_CENTER, EPD_DRAW_ALIGN_RIGHT };
typedef struct { int x, y, width, height; } EpdRect;
static uint8_t pixels[UI_LOCK_WIDTH * UI_LOCK_HEIGHT];
static bool force_oom;
static unsigned body_lines, wallpaper_calls, covers, tickets, latest_tickets;
static bool has_latest;
typedef struct {char path[288];} ticket_book_t;
static uint8_t pixel(int x, int y) { return pixels[y * UI_LOCK_WIDTH + x]; }
static void *heap_caps_malloc(size_t size, int caps) {
    assert(caps == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return force_oom ? NULL : malloc(size);
}
static void epd_draw_pixel(int x, int y, uint8_t gray, uint8_t *fb) {
    assert(x >= 0 && x < UI_LOCK_WIDTH && y >= 0 && y < UI_LOCK_HEIGHT);
    fb[y * UI_LOCK_WIDTH + x] = gray;
}
static uint8_t ui_read_pixel(const uint8_t *fb, int x, int y) { (void)fb; return pixel(x, y) >> 4; }
static uint8_t ui_image_dither_gray(uint8_t gray, int x, int y) { (void)x; (void)y; return gray; }
static void ui_clear_page(uint8_t *fb) { memset(fb, 255, sizeof(pixels)); }
static void ui_fill_rect_fast(EpdRect r, uint8_t gray, uint8_t *fb) {
    for (int y = r.y; y < r.y + r.height; ++y)
        for (int x = r.x; x < r.x + r.width; ++x) epd_draw_pixel(x, y, gray, fb);
}
static int ui_text_fixed_context_width_px(int px, const char *text, const char *sample) {
    assert(text == sample);
    unsigned count = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        if ((*p & 0xc0) != 0x80) ++count;
    return (px + 2) * count;
}
static void ui_text_fixed_ink_vc(uint8_t *fb, int x, int y, int px, const char *text, int align, uint8_t ink) {
    (void)px;
    assert(*text);
    epd_draw_pixel(x - (align == EPD_DRAW_ALIGN_RIGHT), y, ink, fb);
}
static void ui_text_fixed_context_aa_vc(uint8_t *fb, int x, int y, int px, const char *text,
                                      const char *sample, int align, uint8_t ink, uint8_t background) {
    assert(align == EPD_DRAW_ALIGN_LEFT && background == 255);
    const int width = ui_text_fixed_context_width_px(px, text, sample);
    assert(width <= UI_LOCK_WIDTH - 32 - x);
    ui_fill_rect_fast((EpdRect){x, y, width, 1}, ink, fb);
    ++body_lines;
}
static bool book_ticket_draw(uint8_t *fb, bool reader_background) {
    assert(fb && !reader_background);
    ++wallpaper_calls;
    memset(fb, 0xaa, sizeof(pixels));
    return true;
}
static bool ticket_select_book(ticket_book_t *book, bool live) {
    assert(!live);
    if (has_latest) strcpy(book->path, "/sdcard/books/latest.epub");
    return has_latest;
}
static bool ticket_draw_book(uint8_t *fb, const ticket_book_t *book, bool background, bool live) {
    assert(!strcmp(book->path, "/sdcard/books/latest.epub") && background && !live);
    assert(pixel(0, 0) == 255 && pixel(32, 144) == 0x40);
    ++latest_tickets;
    epd_draw_pixel(342, 400, 0x50, fb);
    return true;
}
static void book_auto_cover_draw_placeholder(uint8_t *fb, EpdRect rect, const char *path, const char *title) {
    assert(!strcmp(title, "河边记事") && strstr(path, ".epub"));
    ++covers;
    ui_fill_rect_fast(rect, 0x70, fb);
}
'''
source = SOURCE.read_text()
unit += source[source.index('enum {\n    TICKET_LEFT'):source.index('static int ticket_notch(')]
for name in ('ticket_notch', 'ticket_shape', 'shadow_overlap', 'shadow_row', 'shadow_alpha',
             'ticket_paper_column', 'ticket_paper', 'ticket_cover_rect'):
    unit += function(name, SOURCE) + '\n'
unit += r'''
typedef struct { char bytes[128]; } ticket_quote_work_t;
typedef union { ticket_paper_work_t paper; ticket_quote_work_t quote; } ticket_draw_work_t;
'''
unit += source[source.index('typedef struct {\n    const char *title, *author'):source.index('static void ticket_details_draw(')]
unit += r'''
static void ticket_details_draw(uint8_t *fb, const ticket_details_t *sample, ticket_quote_work_t *work) {
    (void)fb; (void)work;
    assert(!strcmp(sample->title, "河边记事") && strstr(sample->chapter, "河边清晨") && *sample->excerpt);
    assert(!strcmp(sample->elapsed, "—") && !sample->read);
    ++tickets;
}
'''
for name in ('book_ticket_draw_preview_background', 'book_ticket_draw_preview'):
    unit += function(name, SOURCE) + '\n'
unit += r'''
int main(void) {
    assert(!book_ticket_draw_preview(NULL, true));
    assert(book_ticket_draw_preview(pixels, false) && wallpaper_calls == 1 && pixel(0, 0) == 0xaa);
    assert(!body_lines && !covers && !tickets);
    force_oom = true;
    assert(!book_ticket_draw_preview(pixels, true));
    assert(pixel(0, 0) == 255 && body_lines == 24 && !covers);
    force_oom = false;
    body_lines = 0;
    assert(book_ticket_draw_preview(pixels, true));
    assert(wallpaper_calls == 1 && covers == 1 && tickets == 1 && body_lines == 24);
    assert(pixel(0, 0) == 255 && pixel(32, 53) == 0x40 && pixel(32, 144) == 0x40);
    assert(pixel(342, 400) == 0x70 && pixel(342, 710) == UI_MAIN_MODULE_GRAY);
    assert(pixel(342, 1173) == 0x60);
    has_latest = true;
    assert(book_ticket_draw_preview(pixels, true));
    assert(latest_tickets == 1 && covers == 1 && tickets == 1 && pixel(342, 400) == 0x50);
    puts("PASS: Pico ticket preview shares the sample background, uses recent book artwork when available, and falls back without reading history");
}
'''

with tempfile.TemporaryDirectory() as folder:
    c, binary = Path(folder) / 'ticket.c', Path(folder) / 'ticket'
    c.write_text(unit)
    subprocess.run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    str(c), '-lm', '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
