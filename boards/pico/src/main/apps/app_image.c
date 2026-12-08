/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 图片页：从 TF 卡读取 JPG/PNG，使用独立的完整灰阶刷新。
 * Image page: show SD JPG/PNG with a dedicated full-grayscale refresh.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "app.h"
#include "app_registry.h"
#include "app_content_open.h"
#include "book_cover.h"
#include "book_lock_bookmark.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "read_pico_sd.h"
#include "ui_gesture.h"
#include "ui_image_dither.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "settings.h"
#include "ui_glass.h"

#define IMAGE_MAX 512
#define IMAGE_BYTES_MAX BOOK_IMAGE_FILE_MAX
#define IMAGE_ROWS ((UI_LOCK_HEIGHT - 254) / 101)
extern const uint8_t display_test_png_start[] asm("_binary_display_test_png_start");
extern const uint8_t display_test_png_end[] asm("_binary_display_test_png_end");

typedef struct { char path[288]; bool png, xth; } image_item_t;
// 图片列表放 PSRAM，理由同文件列表：内部 RAM 留给只能用内部 RAM 的东西。
// The image list lives in PSRAM for the same reason as the file list: internal RAM is kept for
// what can only live there.
static image_item_t *s_items;

static bool items_alloc(void) {
    if (!s_items)
        s_items = heap_caps_calloc(IMAGE_MAX, sizeof(image_item_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_items != NULL;
}
static int s_count, s_page, s_selected;
static uint8_t *s_gray;
static unsigned s_width, s_height;
static char s_message[96];
static bool s_viewing;
static bool s_cover_pending;
static bool s_gallery_requested, s_return_to_folder;
static int s_gallery_selected;
#include "image_lock_menu.inc"
#define IMAGE_ACTION_REDRAW APP_REDRAW_PAGE
static char s_requested_path[288];
static int image_pages(void) {
    return s_count ? (s_count + IMAGE_ROWS - 1) / IMAGE_ROWS : 1;
}

bool app_image_request_open(const char *path) {
    if (!path || !path[0] || strnlen(path, sizeof(s_requested_path)) >= sizeof(s_requested_path)) return false;
    snprintf(s_requested_path, sizeof(s_requested_path), "%s", path);
    s_gallery_requested = false;
    s_requested_lock_mode = IMAGE_LOCK_ANY;
    return true;
}

static bool image_name(const char *name, bool *png, bool *xth) {
    if (!name[0] || name[0] == '.') return false; // 跳过 macOS 辅助文件。/ Skip macOS sidecar files.
    const char *ext = strrchr(name, '.');
    if (!ext) return false;
    *png = !strcasecmp(ext, ".png");
    // 星瞳云壁纸为 XTH（4 级灰阶），图片页同样支持查看/设为壁纸。
    // Xteink cloud wallpapers are XTH (4-level gray); the image page views/sets them too.
    *xth = !strcasecmp(ext, ".xth");
    // WebP 也收：解码入口按文件签名分派，png 标记只对 PNG 有意义。/ WebP is accepted too; the decoder dispatches on the file signature.
    return *png || *xth || !strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg") || !strcasecmp(ext, ".webp");
}

static const char *image_item_name(const image_item_t *item) {
    const char *name = strrchr(item->path, '/');
    return name ? name + 1 : "内置灰阶测试图";
}

static bool image_item_set(image_item_t *item, const char *path) {
    const char *name = path ? strrchr(path, '/') : NULL;
    if (!name || strnlen(path, sizeof(item->path)) >= sizeof(item->path) ||
        !image_name(name + 1, &item->png, &item->xth)) return false;
    strcpy(item->path, path);
    return true;
}

static image_lock_mode_t image_mode(uint8_t style) {
    switch (style) {
    case APP_LOCK_PNG_COVER: return IMAGE_LOCK_BOOKMARK;
    case APP_LOCK_WALLPAPER: return IMAGE_LOCK_WALLPAPER;
    case APP_LOCK_PRESS: return IMAGE_LOCK_PRESS;
    case APP_LOCK_RINGS: return IMAGE_LOCK_RINGS;
    default: return IMAGE_LOCK_ANY;
    }
}

bool app_image_request_gallery(const char *selected, uint8_t lock_style,
                               size_t count, app_image_path_at_t path_at) {
    if (!selected || !path_at || !items_alloc()) return false;
    int selected_index = -1;
    s_count = 0;
    // Files owns the ordering and filter. Copy its list while its storage is still alive.
    for (size_t i = 0; i < count && s_count < IMAGE_MAX; ++i) {
        const char *path = path_at(i);
        if (!image_item_set(&s_items[s_count], path)) continue;
        if (!strcmp(path, selected)) selected_index = s_count;
        ++s_count;
    }
    if (selected_index < 0) return false;
    s_gallery_selected = selected_index;
    s_gallery_requested = true;
    s_requested_path[0] = 0;
    s_requested_lock_mode = image_mode(lock_style);
    return true;
}

static void scan_dir(const char *root) {
    DIR *dir = opendir(root);
    if (!dir) return;
    struct dirent *entry;
    while (s_count < IMAGE_MAX && (entry = readdir(dir))) {
        char path[sizeof(s_items[0].path)];
        const int length = snprintf(path, sizeof(path), "%s/%s", root, entry->d_name);
        if (length < 0 || length >= (int)sizeof(path) || !image_item_set(&s_items[s_count], path)) continue;
        struct stat st;
        if (stat(path, &st) || !S_ISREG(st.st_mode)) continue;
        if (s_count && !strcmp(s_items[0].path, path)) continue;
        ++s_count;
    }
    closedir(dir);
}

static void scan_images(void) {
    s_count = 0;
    if (!items_alloc()) {
        snprintf(s_message, sizeof(s_message), "图片列表内存不足，请返回后重试");
        return;
    }
    if (s_requested_path[0]) {
        if (!image_item_set(&s_items[0], s_requested_path)) {
            snprintf(s_message, sizeof(s_message), "图片格式不支持");
            return;
        }
        s_count = 1;
        char dir[sizeof(s_requested_path)];
        strcpy(dir, s_requested_path);
        *strrchr(dir, '/') = 0;
        scan_dir(dir);
        return;
    }
    s_count = 1;
    s_items[0] = (image_item_t){.png = true};
    read_pico_sd_info_t sd = {0};
    read_pico_sd_get_info(&sd);
    if (sd.mounted) {
        scan_dir("/sdcard/pictures");
        scan_dir("/sdcard/images");
    }
}

static bool load_image(int index) {
    free(s_gray); s_gray = NULL;
    if (!s_items || index < 0 || index >= s_count) return false;
    s_selected = index;
    s_viewing = true;
    const image_item_t *item = &s_items[index];
    const uint8_t *data = display_test_png_start;
    size_t size = (size_t)(display_test_png_end - display_test_png_start);
    unsigned width = 0, height = 0;
    bool from_file = item->path[0] != 0;
    if (from_file) {
        struct stat st;
        if (stat(item->path, &st) || st.st_size <= 0 || (uint64_t)st.st_size > IMAGE_BYTES_MAX) {
            snprintf(s_message,sizeof(s_message),"%s","图片超过 50 MB 或无法读取"); return false;
        }
    }
    bool dimensions_ok = from_file
        ? (item->xth ? book_image_xth_dimensions(item->path, &width, &height)
                     : book_image_file_dimensions(item->path, item->png, &width, &height))
        : book_image_dimensions(data, size, item->png, &width, &height);
    if (!dimensions_ok || !width || !height) { snprintf(s_message,sizeof(s_message),"%s","图片格式不支持"); return false; }
    unsigned fit_w = UI_LOCK_WIDTH, fit_h = (uint64_t)height * fit_w / width;
    const unsigned image_height = UI_LOCK_HEIGHT;
    if (fit_h > image_height) { fit_h = image_height; fit_w = (uint64_t)width * fit_h / height; }
    if (!fit_w) fit_w = 1;
    if (!fit_h) fit_h = 1;
    s_gray = heap_caps_malloc((size_t)fit_w * fit_h, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool ok = s_gray && (from_file
        ? (item->xth ? book_image_file_xth_grayscale(item->path, fit_w, fit_h, s_gray)
                     : book_image_file_grayscale(item->path, item->png, fit_w, fit_h, s_gray))
        : book_image_grayscale(data, size, item->png, fit_w, fit_h, s_gray));
    if (!ok) { free(s_gray); s_gray = NULL; snprintf(s_message,sizeof(s_message),"%s","解码失败或内存不足"); return false; }
    const size_t pixels = (size_t)fit_w * fit_h;
    const int x0 = (UI_LOCK_WIDTH - fit_w) / 2, y0 = (UI_LOCK_HEIGHT - fit_h) / 2;
    for (size_t i = 0; i < pixels; i += 2) {
        const uint8_t hi = ui_image_dither_gray(s_gray[i], x0 + i % fit_w, y0 + i / fit_w);
        const uint8_t lo = i + 1 < pixels
            ? ui_image_dither_gray(s_gray[i + 1], x0 + (i + 1) % fit_w, y0 + (i + 1) / fit_w) : 0;
        s_gray[i / 2] = (hi & 0xf0) | (lo >> 4);
    }
    uint8_t *compact = heap_caps_realloc(s_gray, (pixels + 1) / 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (compact) s_gray = compact;
    s_width = fit_w;
    s_height = fit_h;
    s_message[0] = 0;
    return true;
}

static void render_content(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    if (s_viewing) {
        ui_status_mark_visible(NULL);
        if (s_gray) {
            const int x0 = (UI_LOCK_WIDTH - s_width) / 2, y0 = (UI_LOCK_HEIGHT - s_height) / 2;
            for (unsigned y = 0; y < s_height; ++y) {
                for (unsigned x = 0; x < s_width; ++x) {
                    const size_t at = (size_t)y * s_width + x;
                    const uint8_t pair = s_gray[at / 2];
                    epd_draw_pixel(x0 + x, y0 + y, at & 1 ? (pair & 15) << 4 : pair & 0xf0, fb);
                }
            }
        }
        if (s_lock_menu) image_lock_menu_draw(fb);
        else if (s_message[0]) {
            const EpdRect message = {60, s_gray ? 1109 : 567, 564, 49};
            ui_fill_round_rect_aa(fb, message, 16, UI_GRAY_WHITE);
            ui_text_box(fb, message, 23, s_message, EPD_DRAW_ALIGN_CENTER, false);
        }
        ui_nav_draw_image_keys(fb, s_lock_menu ? 0 : s_selected, s_lock_menu ? 1 : s_count);
        return;
    }
    ui_nav_status(fb);
    ui_text_vc(fb,342,107,34,s_lock_mode==IMAGE_LOCK_WALLPAPER?"壁纸锁屏":
        s_lock_mode==IMAGE_LOCK_BOOKMARK?"透明书封":"图片",EPD_DRAW_ALIGN_CENTER,false);
    char caption[64];
    snprintf(caption,sizeof(caption),"%d 张",s_count);
    ui_text(fb, 36, 165, 21, caption, EPD_DRAW_ALIGN_LEFT, false);
    ui_hairline(fb, 202, 36, 612, UI_GRAY_LIGHT);
    for (int row = 0; row < IMAGE_ROWS; ++row) {
        int idx = s_page * IMAGE_ROWS + row;
        if (idx >= s_count) break;
        EpdRect box = {36, 214 + row * 101, 612, 84};
        ui_fill_round_rect(fb, box, 17, UI_GRAY_WHITE);
        ui_text_box(fb, (EpdRect){58, box.y, 528, box.height}, 24,
                    image_item_name(&s_items[idx]), EPD_DRAW_ALIGN_LEFT, false);
        ui_text_vc(fb, 623, box.y + 42, 25, "›", EPD_DRAW_ALIGN_RIGHT, false);
    }
    if (s_message[0]) ui_text(fb, 36, UI_LOCK_HEIGHT-70, 21, s_message, EPD_DRAW_ALIGN_LEFT, false);
    ui_nav_draw_page_keys(fb, s_page, image_pages());

}
static void render(app_ctx_t *ctx,uint8_t *fb) {
    render_content(ctx,fb);
}


static bool present(app_ctx_t *ctx, app_redraw_t redraw) {
    if (redraw == APP_REDRAW_NONE) return true;
    if (!s_viewing) return false;
    render(ctx, ctx->fb);
    // One Pico-native gray difference for browsing/menu actions; explicit full refresh keeps its own route.
    enum EpdDrawError result=redraw==APP_REDRAW_FULL ? update_display_full(ctx->hl)
        : update_display_ui_surface(ctx->hl, (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT});
    guard_draw_result(ctx->hl,result);
    return true;
}
static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    s_cover_pending = s_lock_menu = s_viewing = false;
    s_lock_mode = s_requested_lock_mode;
    s_requested_lock_mode = IMAGE_LOCK_ANY;
    s_page = 0;
    s_message[0] = 0;
    s_return_to_folder = s_gallery_requested;
    if (s_gallery_requested) {
        s_gallery_requested = false;
        load_image(s_gallery_selected);
    } else {
        scan_images();
        if (s_requested_path[0] && s_count) load_image(0);
    }
    s_requested_path[0] = 0;
}
static void image_on_exit(app_ctx_t *ctx) {
    (void)ctx;
    s_cover_pending = s_lock_menu = s_viewing = s_return_to_folder = false;
    s_lock_mode = IMAGE_LOCK_ANY;
    free(s_gray); s_gray = NULL;
    free(s_items); s_items = NULL;
    s_count = 0;
}
static void on_media_lost(app_ctx_t *ctx) {
    (void)ctx;
    free(s_gray); s_gray = NULL;
    s_cover_pending = s_lock_menu = false;
    s_selected = s_count = 0;
    snprintf(s_message, sizeof(s_message), "TF 卡已移除");
    if (!s_return_to_folder) {
        s_viewing = false;
        s_page = 0;
        scan_images();
    }
}
static app_redraw_t image_on_tick(app_ctx_t *ctx) {
    if (!s_cover_pending || ctx->request_app) return APP_REDRAW_NONE;
    s_cover_pending = false;
    if (!s_items || !s_viewing || !s_lock_menu || s_selected < 0 || s_selected >= s_count)
        return APP_REDRAW_NONE;
    const char *path = s_items[s_selected].path;
    const bool converted = book_lock_bookmark_prepare(path);
    const bool saved = converted && app_settings_use_reader_bookmark(path);
    s_lock_menu = !saved;
    snprintf(s_message, sizeof(s_message), "%s", saved ? "已设为透明书封"
             : converted ? "书封保存失败，请重试" : "书封转换失败，请检查图片或存储卡");
    return IMAGE_ACTION_REDRAW;
}
static app_redraw_t move_image(int delta) {
    int next = s_selected + delta;
    if (next < 0 || next >= s_count) return APP_REDRAW_NONE;
    load_image(next);
    s_page = s_selected / IMAGE_ROWS;
    return IMAGE_ACTION_REDRAW;
}
static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (key == UI_KEY_2) {
        if (s_lock_menu) { s_cover_pending = false; s_lock_menu = false; s_message[0] = 0; return IMAGE_ACTION_REDRAW; }
        if (s_return_to_folder) {
            app_files_resume_image_folder();
            ctx->request_return = true;
            return APP_REDRAW_NONE;
        }
        if (s_viewing) {
            s_viewing = false; free(s_gray); s_gray = NULL;
            return APP_REDRAW_PAGE;
        }
        ctx->request_return = true;
        return APP_REDRAW_NONE;
    }
    if (s_lock_menu) return APP_REDRAW_NONE;
    const int current = s_viewing ? s_selected : s_page;
    const int next = ui_nav_page_key_step(key, current, s_viewing ? s_count : image_pages());
    if (next == current) return APP_REDRAW_NONE;
    if (s_viewing) return move_image(next - current);
    s_page = next;
    return APP_REDRAW_PAGE;
}
static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    if (event->type == UI_GESTURE_TAP) {
        const int key = ui_nav_page_key_hit(event->x0, event->y0);
        if (key >= 0 && key == ui_nav_page_key_hit(event->x, event->y)) return on_key(ctx, key);
    }
    if (s_viewing) {
        if(s_lock_menu){
            if(s_cover_pending || event->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
            if (event->y0 >= UI_NAV_BACK_TOP) return APP_REDRAW_NONE;
            const unsigned actions=image_lock_action_count();
            for(unsigned i=0;i<=actions;++i){
                const EpdRect button = image_lock_option(i);
                if (!ui_rect_hit(button, event->x0, event->y0) || !ui_rect_hit(button, event->x, event->y))
                    continue;
                if(i==actions){s_lock_menu=false;s_message[0]=0;return IMAGE_ACTION_REDRAW;}
                if(!s_items||s_selected<0||s_selected>=s_count||!s_gray||!s_items[s_selected].path[0]){
                    snprintf(s_message,sizeof(s_message),"当前图片无法设定");return IMAGE_ACTION_REDRAW;
                }
                const unsigned style=image_lock_style(i);
                if (style == APP_LOCK_PNG_COVER) {
                    s_cover_pending = true;
                    snprintf(s_message, sizeof(s_message), "正在转换书封");
                    return IMAGE_ACTION_REDRAW;
                }
                const char *path = s_items[s_selected].path;
                const bool wallpaper = style == APP_LOCK_WALLPAPER;
                const bool saved = wallpaper ? app_settings_use_lock_wallpaper(path)
                    : app_settings_set_lock_art_source(style, APP_LOCK_ART_IMAGE, path);
                if (!saved) {
                    snprintf(s_message, sizeof(s_message), "设定未完成，请重试");
                    return IMAGE_ACTION_REDRAW;
                }
                s_lock_menu = false;
                snprintf(s_message, sizeof(s_message), "%s", wallpaper ? "已设为壁纸锁屏" : "已设置锁屏图源");
                return IMAGE_ACTION_REDRAW;
            }
            s_lock_menu=false;s_message[0]=0;return IMAGE_ACTION_REDRAW;
        }
        if (event->type == UI_GESTURE_SWIPE_L) return move_image(1);
        if (event->type == UI_GESTURE_SWIPE_R) return move_image(-1);
        if (event->type != UI_GESTURE_TAP || event->y0 >= UI_NAV_BACK_TOP ||
            event->y >= UI_NAV_BACK_TOP || !s_gray || !s_items[s_selected].path[0]) return APP_REDRAW_NONE;
        s_lock_menu = true;
        s_message[0] = 0;
        return IMAGE_ACTION_REDRAW;
    }
    if (event->type == UI_GESTURE_SWIPE_L || event->type == UI_GESTURE_SWIPE_R)
        return on_key(ctx, event->type == UI_GESTURE_SWIPE_L ? UI_KEY_3 : UI_KEY_1);
    if (event->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    for (int row = 0; row < IMAGE_ROWS; ++row) {
        int idx = s_page * IMAGE_ROWS + row;
        if (idx >= s_count) break;
        if (ui_rect_hit((EpdRect){36, 214 + row * 101, 612, 84}, event->x0, event->y0)) {
            load_image(idx);
            return IMAGE_ACTION_REDRAW;
        }
    }
    return APP_REDRAW_NONE;
}
static bool menu_handle_enabled(app_ctx_t *ctx) { (void)ctx; return false; }
const app_desc_t app_image = {
    .binary_ui = false,
    .title = "图片对比 Images", .detail = "灰阶测试图 / TF 卡 JPG PNG XTH", .enter_full = false,
    .owns_keys = true, .menu_handle_enabled = menu_handle_enabled,
    .on_enter = on_enter, .on_exit = image_on_exit, .on_media_lost = on_media_lost,
    .render = render, .present = present, .on_key = on_key,
    .on_gesture = on_gesture, .on_tick = image_on_tick,
};
