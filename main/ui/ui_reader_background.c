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
    s_frame = (EpdRect){0};
#endif
}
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

static void background_blend_pico(uint8_t *fb, EpdRect area) {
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
            if (gray == 15) continue;
            uint8_t *out = fb + (target >> 1);
            const unsigned shift = (target & 1) * 4;
            const unsigned ink = (*out >> shift) & 15;
            if (!ink) continue;
            const unsigned blend = ink == 15 ? gray : (gray * ink + 7) / 15;
            *out = (*out & ~(15u << shift)) | (blend << shift);
        }
    }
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

static void background_blend_pico_fit(uint8_t *fb, EpdRect area, int fit_top) {
    if (fit_top <= 0) {
        background_blend_pico(fb, area);
        return;
    }
    if (fit_top >= (int)s_height) return;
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
            if (gray == 15) continue;
            uint8_t *out = fb + (target >> 1);
            const unsigned shift = (target & 1) * 4;
            const unsigned ink = (*out >> shift) & 15;
            if (!ink) continue;
            const unsigned blend = ink == 15 ? gray : (gray * ink + 7) / 15;
            *out = (*out & ~(15u << shift)) | (blend << shift);
        }
    }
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
