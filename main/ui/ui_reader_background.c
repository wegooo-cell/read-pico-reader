/* SPDX-License-Identifier: Apache-2.0 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ui_reader_background.h"
#include "settings.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "book_cover.h"
#include "esp_heap_caps.h"
#include "ui_kit.h"
#include "ui_image_dither.h"
static uint8_t *s_gray;
static unsigned s_width, s_height;
static char s_path[288];
static off_t s_size;
static time_t s_mtime;
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
static EpdRect s_frame;
// Single lazy FB-layout 4bpp cache (<=415872B PSRAM) keyed on (fit_top, w, h, rot) to eliminate per-turn portrait stride thrashing.
static uint8_t *s_fb_cache;
static unsigned s_fb_w, s_fb_h;
static int s_fb_fit_top = -1;
static enum EpdRotation s_fb_rot;
static uint8_t s_blend_lut[256];
static bool s_blend_lut_ready;

static void background_init_blend_lut(void) {
    if (s_blend_lut_ready) return;
    for (unsigned g = 0; g < 16; ++g) {
        for (unsigned k = 0; k < 16; ++k) {
            s_blend_lut[(g << 4) | k] = (uint8_t)(g == 15 ? k : (g * k + 7) / 15);
        }
    }
    s_blend_lut_ready = true;
}

static void background_release_fb_cache(void) {
    free(s_fb_cache);
    s_fb_cache = NULL;
    s_fb_w = s_fb_h = 0;
    s_fb_fit_top = -1;
}

static bool reader_frame_rail(const uint8_t *gray, int width, int height, int x, uint8_t ink) {
    unsigned found = 0;
    const int top = height * 23 / 100, bottom = height * 77 / 100;
    for (int y = top; y < bottom; ++y) {
        const uint8_t *row = gray + (size_t)y * width;
        found += row[x - 1] < ink || row[x] < ink || row[x + 1] < ink;
    }
    return found * 100 >= (unsigned)(bottom - top) * 54;
}

static bool reader_frame_art_row(const uint16_t *counts, int height, int y, unsigned threshold) {
    if (counts[y] < threshold) return false;
    for (int n = y - 2; n <= y + 2; ++n)
        if (n >= 0 && n < height && n != y && counts[n] >= threshold) return true;
    return false;
}

static EpdRect reader_frame_detect(const uint8_t *gray, int width, int height) {
    const EpdRect empty = {0};
    if (!gray || width < 150 || height < 250 || height > 1216) return empty;
    unsigned histogram[256] = {0};
    for (size_t at = 0, length = (size_t)width * height; at < length; ++at) ++histogram[gray[at]];
    const unsigned target = (unsigned)(width * height) * 8 / 10;
    unsigned sum = 0, paper = 0;
    while (paper < 255 && (sum += histogram[paper]) < target) ++paper;
    if (paper < 176) return empty;
    const uint8_t ink = paper - 58;

    // Only accept a continuous pair of side rails. Find the innermost line on each side.
    int left = width * 22 / 100, right = width * 78 / 100;
    while (left > 1 && !reader_frame_rail(gray, width, height, left, ink)) --left;
    while (right < width - 2 && !reader_frame_rail(gray, width, height, right, ink)) ++right;
    if (left <= 1 || right >= width - 2 || right - left < width * 58 / 100) return empty;
    const int pad_x = width * 4 / 100 > 16 ? width * 4 / 100 : 16;
    left += pad_x;
    right -= pad_x;
    if (right - left < width * 54 / 100) return empty;

    // Explore the caps inside the rails. Reject a busy center before offering automatic margins.
    uint16_t *counts = heap_caps_malloc((size_t)height * sizeof(*counts),
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!counts) return empty;
    for (int y = 0; y < height; ++y) {
        const uint8_t *row = gray + (size_t)y * width;
        unsigned count = 0;
        for (int x = left; x < right; ++x) count += row[x] < ink;
        counts[y] = count;
    }
    const unsigned threshold = (right - left) / 78 > 5 ? (unsigned)(right - left) / 78 : 5u;
    int top = height * 36 / 100 - 1, bottom = height * 64 / 100;
    while (top >= 0 && !reader_frame_art_row(counts, height, top, threshold)) --top;
    while (bottom < height && !reader_frame_art_row(counts, height, bottom, threshold)) ++bottom;
    const int pad_y = height * 17 / 1000 > 16 ? height * 17 / 1000 : 16;
    EpdRect frame = empty;
    if (top >= 0 && bottom < height) {
        top += pad_y;
        bottom -= pad_y;
        if (bottom - top >= height * 43 / 100) {
            unsigned busy = 0;
            for (int y = top; y < bottom; ++y) busy += counts[y];
            if (busy * 1000u <= (unsigned)((bottom - top) * (right - left)) * 3u)
                frame = (EpdRect){left, top, right - left, bottom - top};
        }
    }
    free(counts);
    return frame;
}

bool ui_reader_background_frame(const char *path, EpdRect *frame) {
    if (!path || !frame || !s_gray || strcmp(path, s_path) || s_frame.width <= 0) return false;
    *frame = s_frame;
    return true;
}
#endif

void ui_reader_background_release(void) {
    free(s_gray); s_gray = NULL; s_path[0] = 0; s_width = s_height = 0;
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    background_release_fb_cache();
    s_frame = (EpdRect){0};
#endif
}

#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
bool ui_reader_background_matches_loaded(const char *path) {
    if (!path || !path[0] || !s_gray) return false;
    return !strcmp(path, s_path) &&
           s_width == (unsigned)epd_rotated_display_width() &&
           s_height == (unsigned)epd_rotated_display_height();
}
#endif
bool ui_reader_background_prepare(const char *path) {
    struct stat st = {0};
    if (!path || strnlen(path, sizeof(s_path)) >= sizeof(s_path) ||
        (strncmp(path, "/sdcard/pictures/", 17) || stat(path, &st) ||
         !S_ISREG(st.st_mode) || st.st_size <= 0 || (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX)) {
        ui_reader_background_release(); return false;
    }
    const unsigned w = epd_rotated_display_width(), h = epd_rotated_display_height();
    if (!w || !h || w > 1216 || h > 1216 || (uint64_t)w * h > 684u * 1216u) {
        ui_reader_background_release(); return false;
    }
    if (!strcmp(path, s_path) && s_gray && st.st_size == s_size && st.st_mtime == s_mtime &&
        s_width == w && s_height == h) return true;
    ui_reader_background_release(); // 仅一个选中背景，不保留两份图片。/ One selected wallpaper, never two image caches.
    const char *ext = strrchr(path, '.');
    const bool png = ext && !strcasecmp(ext, ".png");
    // 星瞳云壁纸为 XTH，和 JPG/PNG 一样可作为阅读背景。
    // Xteink cloud wallpapers are XTH and work as reader backgrounds like JPG/PNG.
    const bool xth = ext && !strcasecmp(ext, ".xth");
    unsigned source_w = 0, source_h = 0;
    if (!ext || (!png && !xth && strcasecmp(ext, ".jpg") && strcasecmp(ext, ".jpeg")) ||
        !(xth ? book_image_xth_dimensions(path, &source_w, &source_h)
              : book_image_file_dimensions(path, png, &source_w, &source_h)) || !source_w || !source_h) return false;
    const size_t pixels = (size_t)w * h, packed = (pixels + 1) / 2;
    const unsigned caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    // 按屏幕尺寸解码一次，再原位压缩为16灰阶，保留细线和原图层次。
    // Decode once at display resolution, then compact in place to native 16-gray pixels.
    // 临时8位平面最多831744B，常驻4位背景最多415872B。
    // The temporary byte plane is <=831744B; the sole resident wallpaper is <=415872B.
    if (heap_caps_get_free_size(caps) < pixels + 1024u * 1024u ||
        heap_caps_get_largest_free_block(caps) < pixels) return false;
    s_gray = heap_caps_malloc(pixels, caps);
    if (!s_gray) return false;
    const bool decoded = xth ? book_image_file_xth_grayscale(path, w, h, s_gray)
                  : book_image_file_grayscale(path, png, w, h, s_gray);
    if (!decoded) { ui_reader_background_release(); return false; }
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    s_frame = reader_frame_detect(s_gray, (int)w, (int)h);
#endif
    for (size_t i = 0; i < pixels; i += 2) {
        const uint8_t first = ui_image_dither_gray(s_gray[i], i % w, i / w);
        const uint8_t second = i + 1 < pixels
            ? ui_image_dither_gray(s_gray[i+1], (i+1) % w, (i+1) / w) >> 4 : 15;
        s_gray[i/2] = (first & 0xf0) | second;
    }
    uint8_t *compact = heap_caps_realloc(s_gray, packed, caps);
    if (!compact) { ui_reader_background_release(); return false; }
    s_gray = compact;
    s_width = w; s_height = h; s_size = st.st_size; s_mtime = st.st_mtime;
    strcpy(s_path, path); return true;
}

static uint8_t read_pixel(const uint8_t *fb, int x, int y) {
    int px = x, py = y;
    switch (epd_get_rotation()) {
        case EPD_ROT_PORTRAIT: px = epd_width() - y - 1; py = x; break;
        case EPD_ROT_INVERTED_LANDSCAPE: px = epd_width() - x - 1; py = epd_height() - y - 1; break;
        case EPD_ROT_INVERTED_PORTRAIT: px = y; py = epd_height() - x - 1; break;
        default: break;
    }
    return epd_get_pixel(px, py, epd_width(), epd_height(), fb);
}

#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
static bool background_area_fits(EpdRect area) {
    return s_gray && s_width == (unsigned)epd_rotated_display_width() &&
        s_height == (unsigned)epd_rotated_display_height() && area.x >= 0 && area.y >= 0 &&
        area.width > 0 && area.height > 0 && (unsigned)area.x + area.width <= s_width &&
        (unsigned)area.y + area.height <= s_height;
}

static int background_fb_steps(EpdRect area, int *dx, int *dy) {
    const EpdRect point = {area.x, area.y, 1, 1};
    const EpdRect first = ui_rotate_rect_to_fb(point);
    const EpdRect across = ui_rotate_rect_to_fb((EpdRect){area.x + 1, area.y, 1, 1});
    const EpdRect down = ui_rotate_rect_to_fb((EpdRect){area.x, area.y + 1, 1, 1});
    const int stride = (epd_width() + 1) & ~1;
    const int origin = first.y * stride + first.x;
    *dx = across.y * stride + across.x - origin;
    *dy = down.y * stride + down.x - origin;
    return origin;
}

static unsigned background_sample_fit_gray(int sx, int sy0, int sy1) {
    const size_t p0 = (size_t)sy0 * s_width + (unsigned)sx;
    const uint8_t b0 = s_gray[p0 >> 1];
    unsigned g = (p0 & 1) ? (b0 & 15) : (b0 >> 4);
    for (int sy = sy0 + 1; sy < sy1; ++sy) {
        // When multiple source rows collapse into one destination row, keep the darker tone so thin 1px borders never vanish.
        const size_t p = (size_t)sy * s_width + (unsigned)sx;
        const uint8_t b = s_gray[p >> 1];
        const unsigned gn = (p & 1) ? (b & 15) : (b >> 4);
        if (gn < g) g = gn;
    }
    return g;
}

static bool background_ensure_fb_cache(int fit_top) {
    if (!s_gray) return false;
    if (fit_top < 0) fit_top = 0;
    const int pw = epd_width(), ph = epd_height();
    if (pw <= 0 || ph <= 0 || (pw & 1)) return false;
    const enum EpdRotation rot = epd_get_rotation();
    if (s_fb_cache && s_fb_w == (unsigned)pw && s_fb_h == (unsigned)ph &&
        s_fb_rot == rot && s_fb_fit_top == fit_top) return true;
    background_release_fb_cache();
    if (fit_top >= (int)s_height) return false;
    const size_t packed = (size_t)(pw / 2) * (size_t)ph;
    const unsigned caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    if (heap_caps_get_free_size(caps) < packed + 1024u * 1024u ||
        heap_caps_get_largest_free_block(caps) < packed) return false;
    uint8_t *cache = heap_caps_malloc(packed, caps);
    if (!cache) return false;
    memset(cache, 0xff, packed);

    background_init_blend_lut();
    const int dst_h = (int)s_height - fit_top;
    int dx, dy;
    const int origin = background_fb_steps((EpdRect){0, fit_top, 1, 1}, &dx, &dy);
    const bool col_major = (dy == 1 || dy == -1);
    if (fit_top == 0 && col_major) {
        for (int x = 0; x < (int)s_width; ++x) {
            int target = origin + x * dx;
            size_t source = (size_t)x;
            for (int y = 0; y < (int)s_height; ++y, source += s_width, target += dy) {
                const uint8_t pair = s_gray[source >> 1];
                const unsigned gray = (source & 1) ? (pair & 15u) : (pair >> 4);
                if (gray == 15u) continue;
                uint8_t *out = cache + (target >> 1);
                const unsigned shift = (unsigned)(target & 1) * 4u;
                *out = (uint8_t)((*out & ~(15u << shift)) | (gray << shift));
            }
        }
    } else if (col_major) {
        const size_t rows = (size_t)s_height;
        uint16_t *sy0_tab = heap_caps_malloc(rows * 2 * sizeof(*sy0_tab), caps);
        if (!sy0_tab) {
            free(cache);
            return false;
        }
        uint16_t *sy1_tab = sy0_tab + rows;
        for (int y = fit_top; y < (int)s_height; ++y) {
            const int rel = y - fit_top;
            int sy0 = (int)((int64_t)rel * s_height / dst_h);
            int sy1 = (int)((int64_t)(rel + 1) * s_height / dst_h);
            if (sy0 >= (int)s_height) sy0 = (int)s_height - 1;
            if (sy1 > (int)s_height) sy1 = (int)s_height;
            sy0_tab[y] = (uint16_t)sy0;
            sy1_tab[y] = (uint16_t)sy1;
        }
        for (int x = 0; x < (int)s_width; ++x) {
            int target = origin + x * dx;
            for (int y = fit_top; y < (int)s_height; ++y, target += dy) {
                const unsigned gray = background_sample_fit_gray(x, sy0_tab[y], sy1_tab[y]);
                if (gray == 15u) continue;
                uint8_t *out = cache + (target >> 1);
                const unsigned shift = (unsigned)(target & 1) * 4u;
                *out = (uint8_t)((*out & ~(15u << shift)) | (gray << shift));
            }
        }
        free(sy0_tab);
    } else {
        for (int y = fit_top; y < (int)s_height; ++y) {
            int sy0 = y, sy1 = y + 1;
            if (fit_top > 0) {
                const int rel = y - fit_top;
                sy0 = (int)((int64_t)rel * s_height / dst_h);
                sy1 = (int)((int64_t)(rel + 1) * s_height / dst_h);
                if (sy0 >= (int)s_height) sy0 = (int)s_height - 1;
                if (sy1 > (int)s_height) sy1 = (int)s_height;
            }
            int target = origin + (y - fit_top) * dy;
            for (int x = 0; x < (int)s_width; ++x, target += dx) {
                const unsigned gray = fit_top > 0
                    ? background_sample_fit_gray(x, sy0, sy1)
                    : ((x & 1) ? (s_gray[((size_t)y * s_width + (unsigned)x) >> 1] & 15u)
                               : (s_gray[((size_t)y * s_width + (unsigned)x) >> 1] >> 4));
                if (gray == 15u) continue;
                uint8_t *out = cache + (target >> 1);
                const unsigned shift = (unsigned)(target & 1) * 4u;
                *out = (uint8_t)((*out & ~(15u << shift)) | (gray << shift));
            }
        }
    }
    s_fb_cache = cache;
    s_fb_w = (unsigned)pw;
    s_fb_h = (unsigned)ph;
    s_fb_rot = rot;
    s_fb_fit_top = fit_top;
    return true;
}

static inline uint8_t blend_pair_lut(uint8_t ink, uint8_t bg) {
    if (bg == 0xffu || ink == 0x00u) return ink;
    if (ink == 0xffu) return bg;
    const unsigned lo = s_blend_lut[((bg & 0x0fu) << 4) | (ink & 0x0fu)];
    const unsigned hi = s_blend_lut[(bg & 0xf0u) | (ink >> 4)];
    return (uint8_t)(lo | (hi << 4));
}

static void background_blend_row_from_cache(uint8_t *dst_row, const uint8_t *src_row, const uint8_t *bg_row,
                                            int px0, int px1) {
    if (px0 >= px1) return;
    if (px0 & 1) {
        const size_t bi = (size_t)(px0 >> 1);
        const uint8_t ink = src_row[bi];
        const uint8_t hi = (uint8_t)(s_blend_lut[(bg_row[bi] & 0xf0u) | (ink >> 4)] << 4);
        dst_row[bi] = (uint8_t)((dst_row[bi] & 0x0fu) | hi);
        ++px0;
    }
    const int byte_start = px0 >> 1;
    const int byte_end = px1 >> 1;
    if (dst_row == src_row) {
        for (int i = byte_start; i < byte_end; ++i) {
            const uint8_t bg = bg_row[i];
            if (bg == 0xffu) continue;
            const uint8_t ink = dst_row[i];
            if (ink == 0x00u) continue;
            dst_row[i] = ink == 0xffu ? bg : blend_pair_lut(ink, bg);
        }
    } else {
        for (int i = byte_start; i < byte_end; ++i) {
            dst_row[i] = blend_pair_lut(src_row[i], bg_row[i]);
        }
    }
    if (px1 & 1) {
        const size_t bi = (size_t)(px1 >> 1);
        const uint8_t ink = src_row[bi];
        const uint8_t lo = s_blend_lut[((bg_row[bi] & 0x0fu) << 4) | (ink & 0x0fu)];
        dst_row[bi] = (uint8_t)((dst_row[bi] & 0xf0u) | lo);
    }
}

static void background_copy_span(uint8_t *dst_row, const uint8_t *src_row, int px0, int px1) {
    if (dst_row == src_row || px0 >= px1) return;
    if (px0 & 1) {
        const size_t bi = (size_t)(px0 >> 1);
        dst_row[bi] = (uint8_t)((dst_row[bi] & 0x0fu) | (src_row[bi] & 0xf0u));
        ++px0;
    }
    const int byte_start = px0 >> 1;
    const int byte_end = px1 >> 1;
    if (byte_end > byte_start) {
        memcpy(dst_row + byte_start, src_row + byte_start, (size_t)(byte_end - byte_start));
    }
    if (px1 & 1) {
        const size_t bi = (size_t)(px1 >> 1);
        dst_row[bi] = (uint8_t)((dst_row[bi] & 0xf0u) | (src_row[bi] & 0x0fu));
    }
}

static void background_blend_pico(uint8_t *fb, EpdRect area) {
    if (background_ensure_fb_cache(0)) {
        const EpdRect phys = ui_rotate_rect_to_fb(area);
        const size_t stride = (size_t)(epd_width() / 2);
        for (int py = phys.y; py < phys.y + phys.height; ++py) {
            const size_t off = (size_t)py * stride;
            background_blend_row_from_cache(fb + off, fb + off, s_fb_cache + off,
                                            phys.x, phys.x + phys.width);
        }
        return;
    }
    background_init_blend_lut();
    int dx, dy;
    int first = background_fb_steps(area, &dx, &dy);
    if (dy == 1 || dy == -1) {
        for (int x = 0; x < area.width; ++x) {
            int target = first + x * dx;
            size_t source = (size_t)area.y * s_width + (unsigned)(area.x + x);
            for (int y = 0; y < area.height; ++y, source += s_width, target += dy) {
                const uint8_t pair = s_gray[source >> 1];
                const unsigned gray = (source & 1) ? (pair & 15u) : (pair >> 4);
                if (gray == 15u) continue;
                uint8_t *out = fb + (target >> 1);
                const unsigned shift = (unsigned)(target & 1) * 4u;
                const unsigned ink = (*out >> shift) & 15u;
                if (!ink) continue;
                const unsigned blend = s_blend_lut[(gray << 4) | ink];
                *out = (uint8_t)((*out & ~(15u << shift)) | (blend << shift));
            }
        }
        return;
    }
    for (int y = 0; y < area.height; ++y, first += dy) {
        size_t source = (size_t)(area.y + y) * s_width + area.x;
        int target = first;
        for (int x = 0; x < area.width; ++x, ++source, target += dx) {
            const uint8_t pair = s_gray[source >> 1];
            if (pair == 0xff && !(source & 1) && x + 1 < area.width) {
                ++source; target += dx; ++x;
                continue;
            }
            const unsigned gray = source & 1 ? pair & 15 : pair >> 4;
            if (gray == 15) continue;
            uint8_t *out = fb + (target >> 1);
            const unsigned shift = (target & 1) * 4;
            const unsigned ink = (*out >> shift) & 15;
            if (!ink) continue;
            const unsigned blend = s_blend_lut[(gray << 4) | ink];
            *out = (*out & ~(15u << shift)) | (blend << shift);
        }
    }
}

static void background_blend_pico_fit(uint8_t *fb, EpdRect area, int fit_top) {
    if (fit_top <= 0) {
        background_blend_pico(fb, area);
        return;
    }
    if (fit_top >= (int)s_height) return;
    if (background_ensure_fb_cache(fit_top)) {
        const EpdRect phys = ui_rotate_rect_to_fb(area);
        const size_t stride = (size_t)(epd_width() / 2);
        for (int py = phys.y; py < phys.y + phys.height; ++py) {
            const size_t off = (size_t)py * stride;
            background_blend_row_from_cache(fb + off, fb + off, s_fb_cache + off,
                                            phys.x, phys.x + phys.width);
        }
        return;
    }
    background_init_blend_lut();
    const int dst_h = (int)s_height - fit_top;
    int dx, dy;
    int first = background_fb_steps(area, &dx, &dy);
    if (dy == 1 || dy == -1) {
        const int y_start = area.y < fit_top ? fit_top - area.y : 0;
        if (y_start >= area.height) return;
        const size_t rows = (size_t)area.height;
        uint16_t *sy0_tab = heap_caps_malloc(rows * 2 * sizeof(*sy0_tab), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (sy0_tab) {
            uint16_t *sy1_tab = sy0_tab + rows;
            for (int y = y_start; y < area.height; ++y) {
                const int rel = area.y + y - fit_top;
                int sy0 = (int)((int64_t)rel * s_height / dst_h);
                int sy1 = (int)((int64_t)(rel + 1) * s_height / dst_h);
                if (sy0 >= (int)s_height) sy0 = (int)s_height - 1;
                if (sy1 > (int)s_height) sy1 = (int)s_height;
                sy0_tab[y] = (uint16_t)sy0;
                sy1_tab[y] = (uint16_t)sy1;
            }
            for (int x = 0; x < area.width; ++x) {
                int target = first + x * dx + y_start * dy;
                for (int y = y_start; y < area.height; ++y, target += dy) {
                    const unsigned gray = background_sample_fit_gray(area.x + x, sy0_tab[y], sy1_tab[y]);
                    if (gray == 15u) continue;
                    uint8_t *out = fb + (target >> 1);
                    const unsigned shift = (unsigned)(target & 1) * 4u;
                    const unsigned ink = (*out >> shift) & 15u;
                    if (!ink) continue;
                    const unsigned blend = s_blend_lut[(gray << 4) | ink];
                    *out = (uint8_t)((*out & ~(15u << shift)) | (blend << shift));
                }
            }
            free(sy0_tab);
            return;
        }
    }
    for (int y = 0; y < area.height; ++y, first += dy) {
        const int dy_screen = area.y + y;
        if (dy_screen < fit_top) continue;
        const int rel = dy_screen - fit_top;
        int sy0 = (int)((int64_t)rel * s_height / dst_h);
        int sy1 = (int)((int64_t)(rel + 1) * s_height / dst_h);
        if (sy0 >= (int)s_height) sy0 = (int)s_height - 1;
        if (sy1 > (int)s_height) sy1 = (int)s_height;
        int target = first;
        for (int x = 0; x < area.width; ++x, target += dx) {
            const unsigned gray = background_sample_fit_gray(area.x + x, sy0, sy1);
            if (gray == 15) continue;
            uint8_t *out = fb + (target >> 1);
            const unsigned shift = (target & 1) * 4;
            const unsigned ink = (*out >> shift) & 15;
            if (!ink) continue;
            const unsigned blend = s_blend_lut[(gray << 4) | ink];
            *out = (*out & ~(15u << shift)) | (blend << shift);
        }
    }
}

bool ui_reader_background_copy_blend_fit(uint8_t *dst, const uint8_t *src, size_t bytes, int fit_top, int min_y) {
    if (!s_gray || !dst || !src) return false;
    const unsigned lw = (unsigned)epd_rotated_display_width();
    const unsigned lh = (unsigned)epd_rotated_display_height();
    const int pw = epd_width(), ph = epd_height();
    if (s_width != lw || s_height != lh || pw <= 0 || ph <= 0 || (pw & 1)) return false;
    const size_t stride = (size_t)(pw / 2);
    if (bytes != stride * (size_t)ph) return false;
    if (min_y < 0) min_y = 0;
    if (min_y >= (int)s_height || fit_top >= (int)s_height) {
        if (dst != src) memcpy(dst, src, bytes);
        return true;
    }
    if (!background_ensure_fb_cache(fit_top)) return false;
    const EpdRect phys = ui_rotate_rect_to_fb((EpdRect){0, min_y, (int)s_width, (int)s_height - min_y});
    const int py0 = phys.y, py1 = phys.y + phys.height;
    const int px0 = phys.x, px1 = phys.x + phys.width;
    if (dst != src && py0 > 0) memcpy(dst, src, (size_t)py0 * stride);
    for (int py = py0; py < py1; ++py) {
        const size_t off = (size_t)py * stride;
        uint8_t *dr = dst + off;
        const uint8_t *sr = src + off;
        background_copy_span(dr, sr, 0, px0);
        background_blend_row_from_cache(dr, sr, s_fb_cache + off, px0, px1);
        background_copy_span(dr, sr, px1, pw);
    }
    if (dst != src && py1 < ph) {
        memcpy(dst + (size_t)py1 * stride, src + (size_t)py1 * stride, (size_t)(ph - py1) * stride);
    }
    return true;
}

void ui_reader_background_paint_fit(uint8_t *fb, EpdRect area, int fit_top) {
    if (!s_gray || !fb || area.x < 0 || area.y < 0 || area.width <= 0 || area.height <= 0 ||
        area.x + area.width > epd_rotated_display_width() || area.y + area.height > epd_rotated_display_height()) return;
    if (s_width != (unsigned)epd_rotated_display_width() ||
        s_height != (unsigned)epd_rotated_display_height()) return;
    background_blend_pico_fit(fb, area, fit_top);
}

bool ui_reader_background_changes_on_white(const uint8_t *front, const uint8_t *back, EpdRect area) {
    if (!front || !back || !background_area_fits(area)) return false;
    int dx, dy;
    int first = background_fb_steps(area, &dx, &dy);
    for (int y = 0; y < area.height; ++y, first += dy) {
        size_t source = (size_t)(area.y + y) * s_width + area.x;
        int target = first;
        for (int x = 0; x < area.width; ++x, ++source, target += dx) {
            const uint8_t pair = s_gray[source >> 1];
            if (pair == 0xff && !(source & 1) && x + 1 < area.width) {
                ++source; target += dx; ++x;
                continue;
            }
            const unsigned gray = source & 1 ? pair & 15 : pair >> 4;
            if (gray != 15 && ((front[target >> 1] ^ back[target >> 1]) & (15u << ((target & 1) * 4))))
                return false;
        }
    }
    return true;
}

bool ui_reader_background_changes_on_white_fit(const uint8_t *front, const uint8_t *back, EpdRect area, int fit_top) {
    if (!front || !back || !background_area_fits(area)) return false;
    if (fit_top <= 0) return ui_reader_background_changes_on_white(front, back, area);
    if (fit_top >= (int)s_height) return true;
    const int dst_h = (int)s_height - fit_top;
    int dx, dy;
    int first = background_fb_steps(area, &dx, &dy);
    for (int y = 0; y < area.height; ++y, first += dy) {
        const int dy_screen = area.y + y;
        if (dy_screen < fit_top) continue;
        const int rel = dy_screen - fit_top;
        int sy0 = (int)((int64_t)rel * s_height / dst_h);
        int sy1 = (int)((int64_t)(rel + 1) * s_height / dst_h);
        if (sy0 >= (int)s_height) sy0 = (int)s_height - 1;
        if (sy1 > (int)s_height) sy1 = (int)s_height;
        int target = first;
        for (int x = 0; x < area.width; ++x, target += dx) {
            const unsigned gray = background_sample_fit_gray(area.x + x, sy0, sy1);
            if (gray != 15 && ((front[target >> 1] ^ back[target >> 1]) & (15u << ((target & 1) * 4))))
                return false;
        }
    }
    return true;
}

#endif

void ui_reader_background_paint(uint8_t *fb, EpdRect area, bool blend) {
    if (!s_gray || !fb || area.x < 0 || area.y < 0 || area.width <= 0 || area.height <= 0 ||
        area.x + area.width > epd_rotated_display_width() || area.y + area.height > epd_rotated_display_height()) return;
    if (blend && (s_width != (unsigned)epd_rotated_display_width() ||
                  s_height != (unsigned)epd_rotated_display_height())) return;
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    if (blend) {
        background_blend_pico(fb, area);
        return;
    }
#endif
    for (int y = 0; y < area.height; ++y) for (int x = 0; x < area.width; ++x) {
        // 正文按真实屏幕坐标叠加，只有小预览缩小；不随边距重新缩放。
        // Reading uses exact screen pixels. Only the thumbnail preview is reduced.
        const unsigned sx = blend ? (unsigned)(area.x+x) : (uint64_t)x * s_width / area.width;
        const unsigned sy = blend ? (unsigned)(area.y+y) : (uint64_t)y * s_height / area.height;
        const size_t pixel = (size_t)sy * s_width + sx;
        const uint8_t byte = s_gray[pixel/2];
        unsigned gray = pixel & 1 ? byte & 15 : byte >> 4;
        if (blend) {
            // 保留原图灰度并叠加正文，不强制洗白或制造字形白边。
            // Keep the source tones; composite black/antialiased ink without a white wash or halo.
            const unsigned ink = read_pixel(fb, area.x+x, area.y+y) >> 4;
            if (!ink) continue;
            gray = (gray * ink + 7) / 15;
        }
        epd_draw_pixel(area.x+x, area.y+y, gray << 4, fb);
    }
}
