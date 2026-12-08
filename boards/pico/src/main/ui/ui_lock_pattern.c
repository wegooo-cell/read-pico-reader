/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_lock_pattern.h"
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <sys/stat.h>
#include "app_content_open.h"
#include "book_cover.h"
#include "book_cover_auto.h"
#include "book_epub.h"
#include "book_progress.h"
#include "book_title.h"
#include "book_weread_cover.h"
#include "boot_state.h"
#include "esp_heap_caps.h"
#include "read_pico_sd.h"
#include "ui_kit.h"

bool ui_lock_pattern_art(uint8_t style, const uint8_t *gray, unsigned width, unsigned height,
                         bool preserve_cover, ui_dot_lock_pixel_fn pixel, void *canvas) {
    if (style == APP_LOCK_PRESS) return ui_lock_press_art(gray, width, height, preserve_cover, pixel, canvas);
    if (style == APP_LOCK_RINGS) return ui_lock_rings_art(gray, width, height, preserve_cover, pixel, canvas);
    return false;
}

static void lock_pixel(void *frame, int x, int y, uint8_t gray) { epd_draw_pixel(x, y, gray, frame); }

static uint8_t *wallpaper_pixels(const char *path, unsigned *width, unsigned *height) {
    const char *ext = strrchr(path, '.');
    if (!ext) return NULL;
    const bool png = !strcasecmp(ext, ".png");
    const bool xth = !strcasecmp(ext, ".xth");
    if (!png && !xth && strcasecmp(ext, ".jpg") && strcasecmp(ext, ".jpeg") && strcasecmp(ext, ".webp"))
        return NULL;
    *width = PICO_DOT_LOCK_WIDTH;
    *height = PICO_DOT_LOCK_HEIGHT;
    uint8_t *gray = heap_caps_malloc((size_t)*width * *height, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!gray) return NULL;
    const bool ok = xth ? book_image_file_xth_grayscale(path, *width, *height, gray) :
                          book_image_file_grayscale(path, png, *width, *height, gray);
    if (!ok) { free(gray); return NULL; }
    return gray;
}

static uint8_t *cover_pixels(const char *path, unsigned *width, unsigned *height) {
    const char *ext = strrchr(path, '.');
    if (!ext || (strcasecmp(ext, ".epub") && strcasecmp(ext, ".txt"))) return NULL;
    if (!strcasecmp(ext, ".epub")) {
        uint8_t *image = NULL;
        size_t bytes = 0;
        bool png = false;
        unsigned w = 0, h = 0;
        uint8_t *gray = NULL;
        if (book_epub_cover_bounded(path, &image, &bytes, &png, 4u * 1024u * 1024u) == ESP_OK &&
            book_image_dimensions(image, bytes, png, &w, &h) && w && h) {
            while (w > PICO_DOT_LOCK_WIDTH || h > PICO_DOT_LOCK_HEIGHT) {
                w = (w + 1) / 2;
                h = (h + 1) / 2;
            }
            gray = heap_caps_malloc((size_t)w * h, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (gray && !book_image_grayscale(image, bytes, png, w, h, gray)) {
                free(gray);
                gray = NULL;
            }
        }
        free(image);
        if (gray) { *width = w; *height = h; return gray; }
    }
    char title[128] = {0}, author[128] = {0};
    (void)book_display_name_from_path(path, title, sizeof(title), author, sizeof(author));
    uint8_t *gray = heap_caps_malloc(BOOK_COVER_W * BOOK_COVER_H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!gray) return NULL;
    *width = BOOK_COVER_W;
    *height = BOOK_COVER_H;
    if (book_weread_cover_is_txt(path) && book_weread_cover_read(path, gray, *width, *height)) return gray;
    if (book_cover_load_list_gray(path, title, author, gray, false, NULL, width, height)) return gray;
    *width = BOOK_COVER_W;
    *height = BOOK_COVER_H;
    if (title[0] && book_auto_cover_render_for_path(path, title, *width, *height, gray)) return gray;
    free(gray);
    return NULL;
}

bool ui_lock_pattern_draw(uint8_t *frame, uint8_t style, app_lock_art_source_t source, const char *path) {
    if (!frame || !ui_lock_pattern_style(style) || (unsigned)source > APP_LOCK_ART_BOOK ||
        !path || !path[0] || !read_pico_sd_io_ready() || !pico_boot_asset_allowed(path)) return false;
    struct stat info;
    if (stat(path, &info) != 0 || !S_ISREG(info.st_mode)) return false;
    unsigned width = 0, height = 0;
    uint8_t *gray = source == APP_LOCK_ART_BOOK ? cover_pixels(path, &width, &height) :
                                                 wallpaper_pixels(path, &width, &height);
    if (!gray) return false;
    memset(frame, 0xff, PICO_DOT_LOCK_WIDTH * PICO_DOT_LOCK_HEIGHT / 2u);
    const bool ok = ui_lock_pattern_art(style, gray, width, height, source == APP_LOCK_ART_BOOK, lock_pixel, frame);
    free(gray);
    return ok;
}

uint8_t ui_lock_pattern_effective_style(bool reader) {
    const uint8_t style = app_settings_lock_style();
    if (!reader) return style;
    const uint8_t reader_style = app_settings_reader_lock_style();
    if (reader_style == APP_LOCK_PNG_COVER && app_settings_bookmark_path()[0]) return reader_style;
    if (ui_lock_pattern_style(style) && app_settings_lock_art_source(style) == APP_LOCK_ART_BOOK)
        return style;
    return reader_style;
}

bool ui_lock_pattern_source_path(uint8_t style, app_lock_art_source_t *source, char *path, size_t capacity) {
    if (!path || !capacity || !source) return false;
    path[0] = 0;
    if (!ui_lock_pattern_style(style)) return false;
    *source = app_settings_lock_art_source(style);
    if (*source == APP_LOCK_ART_BOOK) {
        bool fullscreen;
        if (app_book_reading_active() && app_book_resume_context(path, capacity, &fullscreen))
            return true;
        return book_progress_last_path(path, capacity);
    }
    const char *wallpaper = app_settings_lock_art_wallpaper(style);
    const size_t length = strlen(wallpaper);
    if (!length || length >= capacity) return false;
    memcpy(path, wallpaper, length + 1);
    return true;
}

bool ui_lock_pattern_draw_selected(uint8_t *frame, uint8_t style) {
    app_lock_art_source_t source;
    char path[UI_LOCK_PATTERN_PATH_MAX];
    return ui_lock_pattern_source_path(style, &source, path, sizeof(path)) &&
        ui_lock_pattern_draw(frame, style, source, path);
}
