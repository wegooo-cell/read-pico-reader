/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：无封面书籍使用三段灰阶封面，书名排在浅色区域。
 * English: Coverless books use three gray blocks, with the title on the light panel.
 */
#include "book_cover_auto.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "boot_state.h"
#include "epdiy.h"
#include "esp_heap_caps.h"
#include "read_pico_sd.h"
#include "settings.h"
#include "ttf_font.h"
#include "ui_font.h"
#include "ui_kit.h"

typedef struct {
    uint8_t *fb;
    unsigned stride;
} cover_canvas_t;

static bool physical_pixel(int x, int y, int *physical_x, int *physical_y) {
    int pw = epd_width(), ph = epd_height();
    switch (epd_get_rotation()) {
        case EPD_ROT_LANDSCAPE: *physical_x = x; *physical_y = y; break;
        case EPD_ROT_PORTRAIT: *physical_x = pw - y - 1; *physical_y = x; break;
        case EPD_ROT_INVERTED_LANDSCAPE:
            *physical_x = pw - x - 1; *physical_y = ph - y - 1; break;
        default: *physical_x = y; *physical_y = ph - x - 1; break;
    }
    return *physical_x >= 0 && *physical_y >= 0 && *physical_x < pw && *physical_y < ph;
}

static uint8_t get(const cover_canvas_t *c, int x, int y) {
    int px, py;
    if (!physical_pixel(x, y, &px, &py)) return 15;
    uint8_t value = c->fb[(size_t)py * c->stride + (unsigned)px / 2];
    return px & 1 ? value >> 4 : value & 15;
}


enum { COVER_TEXT_CAP = 256, COVER_TITLE_LINES = 2 };
enum { COVER_TOP = 0x50, COVER_TITLE = 0xd0, COVER_FOOT = 0x80, COVER_FORMAT_INK = 0xc0 };

static int title_top(int height) { return height * 49 / 100; }
static int title_bottom(int height) { return height * 86 / 100; }

static const char *cover_format(const char *path) {
    const char *ext = path ? strrchr(path, '.') : NULL;
    if (ext && !strcasecmp(ext, ".txt")) return "TXT";
    if (ext && !strcasecmp(ext, ".epub")) return "EPUB";
    if (ext && !strcasecmp(ext, ".mobi")) return "MOBI";
    if (ext && !strcasecmp(ext, ".azw3")) return "AZW3";
    if (ext && !strcasecmp(ext, ".fb2")) return "FB2";
    return "";
}

static const char *cover_font_path(void) {
    const char *system = app_settings_system_font_path();
    const char *reading = app_settings_font_path();
    return !ttf_font_path_is_builtin(system) ? system : reading;
}

uint64_t book_auto_cover_font_key(void) {
    const char *path = cover_font_path();
    // 三段灰阶模板和独立内建字体使用新的缓存标识。/ Version the three-tone template and standalone system fallback.
    const uint64_t revision = 2;
    if (ttf_font_path_is_builtin(path) || !pico_boot_asset_allowed(path)) return revision;
    uint64_t key = UINT64_C(14695981039346656037);
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p)
        key = (key ^ *p) * UINT64_C(1099511628211);
    return key ^ revision;
}

typedef struct {
    uint8_t *fb;
    EpdRect face;
    const char *title, *format;
    bool imported, mask;
} cover_draw_t;

static const char *next_glyph(const char *text, char glyph[5]) {
    size_t n = 1;
    while (n < 4 && text[n] && ((unsigned char)text[n] & 0xc0) == 0x80) ++n;
    memcpy(glyph, text, n);
    glyph[n] = 0;
    return text + n;
}

static bool cover_glyph_uses_ttf(const cover_draw_t *cover, const char *glyph) {
    const int slot = ttf_font_selected();
    return ttf_font_slot_ready(slot) &&
        ((cover->imported && ttf_font_slot_has_text(slot, glyph)) || !ui_font_has_text(glyph));
}

static int glyph_width(const cover_draw_t *cover, int px, const char *glyph) {
    return cover_glyph_uses_ttf(cover, glyph)
        ? ttf_text_width_px(px, glyph) : ui_font_text_width_px(px, glyph);
}

static void draw_line(const cover_draw_t *cover, const char *text, int center_y, int px,
                      uint8_t foreground, uint8_t background) {
    int above = 0, below = 0;
    for (const char *at = text; *at;) {
        char glyph[5]; at = next_glyph(at, glyph);
        int a = 0, b = 0;
        if (cover_glyph_uses_ttf(cover, glyph)) ttf_measure_line_px(px, glyph, &a, &b);
        else ui_font_measure_line_px(px, glyph, &a, &b);
        if (a > above) above = a;
        if (b > below) below = b;
    }
    int x = cover->face.x + cover->face.width * 14 / 100;
    const int baseline = center_y + (above - below) / 2;
    const uint8_t fg = cover->mask ? 0 : ui_contrast_gray(foreground) >> 4;
    const uint8_t bg = cover->mask ? 15 : ui_contrast_gray(background) >> 4;
    while (*text) {
        char glyph[5]; text = next_glyph(text, glyph);
        if (cover_glyph_uses_ttf(cover, glyph))
            ttf_draw_text_px(cover->fb, x, baseline, px, glyph, EPD_DRAW_ALIGN_LEFT, fg, bg);
        else
            ui_font_draw_text_px(cover->fb, x, baseline, px, glyph, EPD_DRAW_ALIGN_LEFT, fg, bg, false);
        x += glyph_width(cover, px, glyph);
    }
}

// 长标题按完整字符折行；最后一行预留省略号。/ Wrap complete characters, reserving space for an ellipsis on the last line.
static int wrap_title(const cover_draw_t *cover, const char *text, int px, int max_width,
                      char lines[][COVER_TEXT_CAP], int max_lines) {
    int line = 0;
    while (*text && line < max_lines) {
        char *out = lines[line++];
        size_t used = 0;
        int width = 0;
        while (*text) {
            char glyph[5];
            const char *next = next_glyph(text, glyph);
            const int space = glyph_width(cover, px, glyph);
            const bool last = line == max_lines && *next;
            const int reserve = last ? glyph_width(cover, px, "…") : 0;
            if (used + (size_t)(next - text) + sizeof("…") > COVER_TEXT_CAP ||
                (used && width + space + reserve > max_width)) break;
            memcpy(out + used, text, (size_t)(next - text));
            used += (size_t)(next - text);
            width += space;
            text = next;
        }
        out[used] = 0;
        if (*text && line == max_lines) memcpy(out + used, "…", sizeof("…"));
    }
    return line;
}

static bool draw_cover_text(void *context) {
    const cover_draw_t *cover = context;
    const int width = cover->face.width, height = cover->face.height;
    const int short_side = width < height ? width : height;
    const int band = title_bottom(height) - title_top(height);
    const int preferred_px = short_side * 17 / 100;
    const int two_line_limit = band * 44 / 100;
    int title_px = preferred_px < two_line_limit ? preferred_px : two_line_limit;
    // 轻微缩字可保留单行，较长的书名以大字分两行。/ Fit one line with a small reduction, otherwise wrap at the larger size.
    int width_at_size = 0;
    for (const char *at = cover->title; *at;) {
        char glyph[5]; at = next_glyph(at, glyph);
        width_at_size += glyph_width(cover, title_px, glyph);
    }
    const int line_width = width * 72 / 100;
    if (width_at_size > line_width) {
        const int fitted = title_px * line_width / width_at_size;
        if (fitted >= short_side * 15 / 100) title_px = fitted;
    }
    const int line_step = title_px + short_side / 35;
    char lines[COVER_TITLE_LINES][COVER_TEXT_CAP];
    const int count = wrap_title(cover, cover->title, title_px, line_width, lines, COVER_TITLE_LINES);
    const int center_y = cover->face.y + (title_top(height) + title_bottom(height)) / 2;
    const int first_y = center_y - (count - 1) * line_step / 2;
    const bool antialias = ttf_get_antialias();
    ttf_set_antialias(true);
    const int format_px = short_side * 12 / 100;
    draw_line(cover, cover->format, cover->face.y + height * 12 / 100,
              format_px < 9 ? 9 : format_px, COVER_FORMAT_INK, COVER_TOP);
    for (int i = 0; i < count; ++i)
        draw_line(cover, lines[i], first_y + i * line_step, title_px, 0, COVER_TITLE);
    ttf_set_antialias(antialias);
    return true;
}

void book_auto_cover_draw_placeholder(uint8_t *fb, EpdRect rect, const char *path, const char *title) {
    const int top = title_top(rect.height), bottom = title_bottom(rect.height);
    ui_fill_rect_fast(rect, ui_contrast_gray(COVER_FOOT), fb);
    ui_fill_rect_fast((EpdRect){rect.x, rect.y, rect.width, top}, ui_contrast_gray(COVER_TOP), fb);
    ui_fill_rect_fast((EpdRect){rect.x, rect.y + top, rect.width, bottom - top}, ui_contrast_gray(COVER_TITLE), fb);
    cover_draw_t cover = {.fb = fb, .face = rect, .title = title && *title ? title : "未命名",
                          .format = cover_format(path)};
    draw_cover_text(&cover);
}

bool book_auto_cover_render_for_path(const char *path, const char *title, unsigned width, unsigned height, uint8_t *out) {
    if (!out || !title || !*title || width < 96 || height < 128 ||
        width > 320 || height > 440 || width >= (unsigned)epd_rotated_display_width() ||
        height > (unsigned)epd_rotated_display_height()) return false;
    const unsigned stride = (unsigned)epd_width() / 2;
    const size_t bytes = (size_t)stride * epd_height();
    uint8_t *scratch = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!scratch) return false;
    memset(scratch, 0xff, bytes);
    const cover_canvas_t canvas = {scratch, stride};
    cover_draw_t cover = {.fb = scratch, .face = {0, 0, width, height}, .title = title,
                          .format = cover_format(path), .imported = true, .mask = true};
    const char *font_path = cover_font_path();
    bool drawn = false;
    if (!ttf_font_path_is_builtin(font_path) && pico_boot_asset_allowed(font_path) &&
        (strncmp(font_path, "/sdcard/", 8) || read_pico_sd_io_ready()))
        drawn = ttf_font_draw_with_path(font_path, draw_cover_text, &cover);
    if (!drawn) {
        cover.imported = false;
        if (!*ttf_font_path() || !ttf_font_draw_with_path(ttf_font_path(), draw_cover_text, &cover))
            draw_cover_text(&cover);
    }

    const unsigned top = (unsigned)title_top((int)height);
    const unsigned bottom = (unsigned)title_bottom((int)height);
    memset(out + (size_t)width * bottom, COVER_FOOT, (size_t)width * (height - bottom));
    for (unsigned y = 0; y < bottom; ++y) {
        const int background = y < top ? COVER_TOP : COVER_TITLE;
        const int foreground = y < top ? COVER_FORMAT_INK : 0;
        for (unsigned x = 0; x < width; ++x) {
            const int ink = 15 - get(&canvas, (int)x, (int)y);
            out[(size_t)y * width + x] = (uint8_t)((background * (15 - ink) + foreground * ink + 7) / 15);
        }
    }
    free(scratch);
    return true;
}


bool book_auto_cover_render(const char *title, const char *author,
                            unsigned width, unsigned height, uint8_t *out) {
    (void)author;
    return book_auto_cover_render_for_path(NULL, title, width, height, out);
}
