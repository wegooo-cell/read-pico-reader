/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * Simple OS 的新版首页回迁至 PICO，旧表盘由新时钟组件承接。
 * Backport the Simple OS home to PICO and use the new clock widgets.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "app.h"
#include "../ui/ui_root_raw.h"
#include "app_content_open.h"
#include "ui/ui_night.h"
#include "book_cover.h"
#include "book_cover_auto.h"
#include "book_cover_jobs.h"
#include "book_epub.h"
#include "book_file_path.h"
#include "book_library.h"
#include "book_progress.h"
#include "book_store.h"
#include "book_title.h"
#include "book_weread_cover.h"
#include "boot_state.h"
#include "cJSON.h"
#include "display.h"
#include "e0470_epaper_waveform.h"
#include "display_main_waveform.h"
#include "esp_attr.h"
#include "miniz.h"
#include "read_pico_pmu.h"
#include "book_ticket.h"
#include "ui_home_goal_layout.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_http_client.h"
#if KIIKO_S31_SINGLE_READER
#include "esp_log.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "kiiko_board_config.h"
#include "nvs.h"
#include "read_pico_sd.h"
#include "read_pico_transfer.h"
#include "settings.h"
#include "setup_state.h"
#include "ui_gesture.h"
#include "ui_image_dither.h"
#include "ui_keyboard.h"
#include "ui_kit.h"
#include "ui_nav.h"
#include "ui_menu.h"

#include "dashboard_widgets.inc"

extern const app_desc_t app_dashboard;
static const app_desc_t s_home_widget_settings;

bool app_home_weather_busy(void) {
    return s_weather_connecting || s_weather_job_pending;
}

void app_home_weather_poll(int64_t now, const app_desc_t *current, bool allow_start) {
    const bool preview = current == &s_home_widget_settings && s_widget_menu == HOME_WIDGET_LAYOUT;
    const bool city_picker = current == &s_home_widget_settings && s_widget_menu == HOME_WIDGET_CITIES;
    const app_home_widget_mode_t mode = preview || city_picker ? s_widget_draft : app_settings_home_widget_mode();
    const bool active = city_picker || home_widget_has(mode, HOME_ELEMENT_WEATHER);
    if (!active && !app_home_weather_busy()) return;
    const bool start = allow_start && (preview || (city_picker && !ui_keyboard_visible()) || current == &app_dashboard);
    if (home_weather_tick(now, active, start, false)) s_weather_dirty = true;
}

enum { HOME_RECENT_LIMIT = 4, HOME_BOOK_LIMIT = HOME_RECENT_LIMIT + 1, HOME_COVER_WAIT_MS = 120 };
enum { HOME_MODULE_X = 36, HOME_MODULE_WIDTH = UI_LOCK_WIDTH - 2 * HOME_MODULE_X };
enum { HOME_CONTINUE_RADIUS = 40, HOME_RECENT_RADIUS = 48, HOME_RECENT_TITLE_INSET = 32 };
enum {
    HOME_CONTINUE_TOP = 554, HOME_CONTINUE_HEIGHT = 83,
    HOME_RECENT_TOP = HOME_CONTINUE_TOP + HOME_CONTINUE_HEIGHT + 46,
    HOME_RECENT_BOTTOM = 1024, HOME_MINI_AREA_HEIGHT = 244,
};
enum { HOME_MINI_WIDTH = 142, HOME_MINI_HEIGHT = 210, HOME_MINI_STROKE = 4 };

typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    char title[128];
    char author[128];
    book_progress_t progress;
    uint8_t *cover;
    bool cover_fast, cover_generated;
    uint16_t cover_width, cover_height;
} home_book_t;

static EXT_RAM_BSS_ATTR home_book_t s_books[HOME_BOOK_LIMIT], s_incoming[HOME_BOOK_LIMIT];
static char s_opened_path[BOOK_STORE_PATH_MAX];
static book_progress_t s_opened_progress;

void app_home_note_book_opened(const char *path, uint32_t size, uint8_t percent) {
    snprintf(s_opened_path, sizeof(s_opened_path), "%s", path);
    s_opened_progress = (book_progress_t){.file_size = size, .pct = percent};
}
static unsigned s_book_count, s_home_art_revision;
static unsigned s_progress_revision, s_store_revision, s_cover_revision;
static uint32_t s_history_media, s_history_mount;
static bool s_history_media_valid, s_history_library_pending;
static uint64_t s_cover_font_key;
static bool s_refresh_pending = true, s_force_full_once;
static bool s_widget_return_full, s_city_keyboard_presented;
static bool s_dot_clock_pending;
static int64_t s_dot_clock_next_minute;
static enum { WIDGET_REFRESH_NORMAL, WIDGET_REFRESH_CONTENT, WIDGET_REFRESH_PAGE, WIDGET_REFRESH_DOTS } s_widget_refresh;
static uint8_t *s_widget_preview_fb;
static int64_t s_retry_at_ms;
static unsigned s_cover_failed, s_cover_changed;
static int64_t s_cover_paint_at;
static unsigned s_cover_refresh_mask, s_widget_dirty_slots;
static const EpdRect s_hero = {203, 86, 278, 412};

static EpdRect home_continue_rect(void) {
    return (EpdRect){HOME_MODULE_X, HOME_CONTINUE_TOP, HOME_MODULE_WIDTH, HOME_CONTINUE_HEIGHT};
}

static EpdRect home_recent_rect(void) {
    return (EpdRect){HOME_MODULE_X, HOME_RECENT_TOP, HOME_MODULE_WIDTH, HOME_RECENT_BOTTOM - HOME_RECENT_TOP};
}

static EpdRect home_recent_covers_rect(EpdRect recent) {
    return (EpdRect){68, recent.y + recent.height - HOME_MINI_AREA_HEIGHT,
                     UI_LOCK_WIDTH - 136, HOME_MINI_AREA_HEIGHT};
}

typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    char title[128];
    char author[128];
    off_t size;
    time_t modified;
    uint8_t *pixels;
    bool fast, generated;
    uint16_t width,height;
} home_cover_cache_t;
static EXT_RAM_BSS_ATTR home_cover_cache_t s_cover_cache[HOME_BOOK_LIMIT];

static void clear_cover_cache(void) {
    ++s_home_art_revision;
    for (unsigned i = 0; i < HOME_BOOK_LIMIT; ++i) {
        free(s_cover_cache[i].pixels);
        memset(&s_cover_cache[i], 0, sizeof(s_cover_cache[i]));
        s_books[i].cover = NULL;
    }
    s_cover_failed = s_cover_changed = 0;
}

void app_home_cover_mode_changed(void) {
    clear_cover_cache();
}

static void restore_cover_cache(void) {
    bool used[HOME_BOOK_LIMIT] = {0};
    int match[HOME_BOOK_LIMIT];
    for (int i = 0; i < HOME_BOOK_LIMIT; ++i) {
        home_book_t *book = &s_books[i];
        struct stat st;
        book->cover = NULL;
        match[i] = -1;
        if (!book->path[0] || stat(book->path, &st) || !S_ISREG(st.st_mode)) continue;
        for (int j = 0; j < HOME_BOOK_LIMIT; ++j) {
            home_cover_cache_t *cached = &s_cover_cache[j];
            if (used[j] || !cached->pixels || strcmp(book->path, cached->path) ||
                (cached->generated &&
                 (strcmp(book->title, cached->title) || strcmp(book->author, cached->author))) ||
                st.st_size != cached->size || st.st_mtime != cached->modified) continue;
            match[i] = j;
            used[j] = true;
            break;
        }
    }
    for (int j = 0; j < HOME_BOOK_LIMIT; ++j) if (!used[j]) {
        if (s_cover_cache[j].pixels) ++s_home_art_revision;
        free(s_cover_cache[j].pixels);
        memset(&s_cover_cache[j], 0, sizeof(s_cover_cache[j]));
    }
    for (int i = 0; i < HOME_BOOK_LIMIT; ++i) {
        int j = match[i];
        if (j < 0) {
            for (j = i; j < HOME_BOOK_LIMIT && s_cover_cache[j].pixels; ++j) {}
        }
        if (j < HOME_BOOK_LIMIT && j != i) {
            home_cover_cache_t swap = s_cover_cache[i];
            s_cover_cache[i] = s_cover_cache[j];
            s_cover_cache[j] = swap;
            for (int k = i + 1; k < HOME_BOOK_LIMIT; ++k) {
                if (match[k] == i) match[k] = j;
                else if (match[k] == j) match[k] = i;
            }
        }
        s_books[i].cover = s_cover_cache[i].pixels;
        s_books[i].cover_fast = s_cover_cache[i].fast;
        s_books[i].cover_generated = s_cover_cache[i].generated;
        s_books[i].cover_width=s_cover_cache[i].width;
        s_books[i].cover_height=s_cover_cache[i].height;
    }
}

static unsigned s_cover_generation;
static bool enqueue_cover(const home_book_t *item, unsigned slot) {
    book_cover_job_t request={.list=true,.natural=true,.fast=app_settings_main_fast_refresh(),.internal_cover=true,
        .contrast=app_settings_system_contrast(),.phase=17};
    snprintf(request.path,sizeof(request.path),"%s",item->path);
    snprintf(request.title,sizeof(request.title),"%s",item->title);
    snprintf(request.author,sizeof(request.author),"%s",item->author);
    return book_cover_jobs_submit(s_cover_generation, slot, &request);
}

static void accept_cover(home_book_t *item, unsigned slot, book_cover_result_t result) {
    ++s_home_art_revision;
    home_cover_cache_t *cached=&s_cover_cache[slot];free(cached->pixels);
    snprintf(cached->path,sizeof(cached->path),"%s",item->path);
    snprintf(cached->title,sizeof(cached->title),"%s",item->title);
    snprintf(cached->author,sizeof(cached->author),"%s",item->author);
    cached->size=result.size;cached->modified=result.modified;cached->pixels=result.pixels;
    cached->fast=result.fast;cached->generated=result.generated;cached->width=result.width;cached->height=result.height;
    item->cover=result.pixels;item->cover_fast=result.fast;item->cover_generated=result.generated;item->cover_width=result.width;item->cover_height=result.height;
}

static bool covers_pending(bool show_hero) {
    for (unsigned i = show_hero ? 0 : 1; i < s_book_count; ++i)
        if (!s_books[i].cover && !(s_cover_failed & (1u << i))) return true;
    return false;
}

static unsigned collect_covers(bool show_hero, bool ready_only) {
    unsigned pending = 0;
    const bool card_ready = read_pico_sd_io_ready();
    for (unsigned i = show_hero ? 0 : 1; i < s_book_count; ++i) {
        const unsigned bit = 1u << i;
        if (s_books[i].cover || (s_cover_failed & bit)) continue;
        if (!card_ready && !strncmp(s_books[i].path, "/sdcard/", 8)) continue;
        if (pico_boot_asset_allowed(s_books[i].path)) pending |= bit;
        else s_cover_failed |= bit;
    }
    if (!pending) return 0;
    if (!s_cover_generation) s_cover_generation = book_cover_jobs_begin();

    // Queue the visible group before polling results so the worker can continue
    // straight into the next cover while the main loop is servicing touch.
    unsigned failed = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        failed = 0;
        for (unsigned i = 0; i < s_book_count; ++i)
            if ((pending & (1u << i)) && !enqueue_cover(&s_books[i], i)) failed |= 1u << i;
        if (!failed || attempt == 1) break;
        s_cover_generation = book_cover_jobs_begin();
    }
    s_cover_failed |= failed;
    pending &= ~failed;
    unsigned ready = 0;
    for (unsigned i = 0; i < s_book_count; ++i) {
        const unsigned bit = 1u << i;
        if (!(pending & bit)) continue;
        book_cover_result_t result = {0};
        const int state = ready_only ? book_cover_jobs_take_ready(s_cover_generation, i, &result)
                                     : book_cover_jobs_take(s_cover_generation, i, &result);
        if (!state) continue;
        home_book_t *item = &s_books[i];
        if (state > 0 && result.pixels) {
            accept_cover(item, i, result);
            ready |= bit;
        } else {
            free(result.pixels);
            if (!item->cover) s_cover_failed |= bit;
        }
    }
    return ready;
}

void app_home_prepare_shelf_return(void) {
    if (s_refresh_pending || !s_book_count || !read_pico_sd_io_ready()) return;
    const bool show_hero = home_widget_has(app_settings_home_widget_mode(), HOME_ELEMENT_COVER);
    if (!covers_pending(show_hero)) return;
    // 短等后台可用图，首帧已包含所有卡片。慢卡或无图则先用书名封面。
    // Briefly collect worker-ready art for the first composed frame. Slow or missing art gets a title cover.
    const int64_t deadline = esp_timer_get_time() + HOME_COVER_WAIT_MS * 1000;
    do {
#if KIIKO_S31_SINGLE_READER
        s_cover_changed |= collect_covers(show_hero, true);
#else
        collect_covers(show_hero, true);
#endif
        if (!covers_pending(show_hero)) break;
        vTaskDelay(1);
    } while (esp_timer_get_time() < deadline);
}

static void identify_book(home_book_t *book) {
    if (!book_name_from_path(book->path, book->title, sizeof(book->title), book->author, sizeof(book->author)))
        snprintf(book->title, sizeof(book->title), "%s", "未命名");
    (void)book_weread_cover_metadata(book->path, book->title, sizeof(book->title),
                                    book->author, sizeof(book->author));
    char title[256], author[128];
    if (book_epub_metadata_cached(book->path, title, sizeof(title), author, sizeof(author)) == ESP_OK) {
        if (title[0]) snprintf(book->title, sizeof(book->title), "%s", title);
        if (author[0]) {
            book_author_clean_display(author, sizeof(author));
            if (author[0]) snprintf(book->author, sizeof(book->author), "%s", author);
        }
    }
}

typedef struct {
    char last_path[BOOK_STORE_PATH_MAX];
    bool transient_error;
} recent_scan_t;

static bool collect_recent(const char *path, const book_progress_t *progress, void *context) {
    recent_scan_t *scan = context;
    if (!book_file_path_supported(path) || !app_book_shelf_contains_prepared(path)) return true;
    struct stat st;
    if (stat(path, &st)) {
        if (errno != ENOENT && errno != ENOTDIR) scan->transient_error = true;
        return true;
    }
    if (!S_ISREG(st.st_mode) || st.st_size < 0 || (uint64_t)st.st_size != progress->file_size)
        return true;
    for (unsigned i = 0; i < HOME_BOOK_LIMIT; ++i)
        if (!strcmp(s_incoming[i].path, path)) return true;

    unsigned slot = 0;
    for (; slot < HOME_BOOK_LIMIT; ++slot) {
        const home_book_t *other = &s_incoming[slot];
        if (!other->path[0] || !strcmp(path, scan->last_path) ||
            (strcmp(other->path, scan->last_path) &&
             (progress->last_open_s > other->progress.last_open_s ||
              (progress->last_open_s == other->progress.last_open_s && strcmp(path, other->path) < 0)))) break;
    }
    if (slot == HOME_BOOK_LIMIT) return true;
    memmove(&s_incoming[slot + 1], &s_incoming[slot],
            (HOME_BOOK_LIMIT - slot - 1) * sizeof(s_incoming[0]));
    home_book_t *book = &s_incoming[slot];
    memset(book, 0, sizeof(*book));
    snprintf(book->path, sizeof(book->path), "%s", path);
    book->progress = *progress;
    return true;
}

// 先查已打开的那一本，历史遍历失败时仍可更新上方封面。
// Resolve the opened book first, even if the complete history cannot be enumerated.
static void collect_featured(recent_scan_t *scan) {
    (void)book_progress_last_path(scan->last_path, sizeof(scan->last_path));
    if (scan->last_path[0] && !app_book_shelf_contains_prepared(scan->last_path))
        scan->last_path[0] = 0;
    if (s_opened_path[0] && !app_book_shelf_contains_prepared(s_opened_path))
        s_opened_path[0] = 0;
    struct stat st;
    bool live = false, saved_latest = false;
    if (s_opened_path[0]) {
        const int result = stat(s_opened_path, &st);
        if (!result) {
            live = S_ISREG(st.st_mode) && st.st_size >= 0 &&
                (uint64_t)st.st_size == s_opened_progress.file_size;
            if (!live) s_opened_path[0] = 0;
        } else if ((errno == ENOENT || errno == ENOTDIR) &&
                   (strncmp(s_opened_path, "/sdcard/", 8) || read_pico_sd_io_ready())) {
            s_opened_path[0] = 0;
        }
        if (live) {
            saved_latest = !strcmp(scan->last_path, s_opened_path);
            strcpy(scan->last_path, s_opened_path);
        }
    }
    if (!live && (!scan->last_path[0] || stat(scan->last_path, &st) || !S_ISREG(st.st_mode) ||
                  st.st_size < 0 || (uint64_t)st.st_size > UINT32_MAX)) return;

    book_progress_t progress;
    if (book_progress_load(scan->last_path, (uint32_t)st.st_size, &progress)) {
        collect_recent(scan->last_path, &progress, scan);
        if (saved_latest) s_opened_path[0] = 0;
    } else if (live) {
        collect_recent(scan->last_path, &s_opened_progress, scan);
    }
}

static bool reload_books(void) {
    s_refresh_pending = true;
    if (read_pico_sd_space_busy()) return false;
    read_pico_sd_info_t card;
    if (read_pico_sd_get_info(&card) == ESP_ERR_NOT_FINISHED) return false;
    memset(s_incoming, 0, sizeof(s_incoming));
    bool complete = true;
    const bool library_pending = app_setup_library_pending();
    if (!library_pending) {
        if (book_library_prepare(NULL, NULL) != ESP_OK) return false;
        recent_scan_t scan = {0};
        collect_featured(&scan);
        complete = book_progress_list(collect_recent, &scan) == ESP_OK && !scan.transient_error;
        if (!complete) {
            bool shelf_changed = false;
            for (unsigned i = 0; i < s_book_count; ++i) {
                if (!app_book_shelf_contains_prepared(s_books[i].path)) {
                    shelf_changed = true;
                    break;
                }
            }
            if (!shelf_changed) {
                if (!s_incoming[0].path[0] || strcmp(s_incoming[0].path, scan.last_path) ||
                    (s_book_count && !strcmp(s_incoming[0].path, s_books[0].path) &&
                     s_incoming[0].progress.pct == s_books[0].progress.pct)) return false;
                memset(s_incoming + 1, 0, sizeof(s_incoming) - sizeof(s_incoming[0]));
            }
            // Retry the history scan later, but immediately drop entries that left the shelf.
            for (unsigned i = 0; i < s_book_count; ++i)
                collect_recent(s_books[i].path, &s_books[i].progress, &scan);
        }
    }
    s_refresh_pending = !complete;
#if KIIKO_S31_SINGLE_READER
    const unsigned previous_count = s_book_count;
#endif
    s_book_count = 0;
    while (s_book_count < HOME_BOOK_LIMIT && s_incoming[s_book_count].path[0])
        identify_book(&s_incoming[s_book_count++]);
#if KIIKO_S31_SINGLE_READER
    bool art_changed = s_book_count != previous_count;
    for (unsigned i = 0; !art_changed && i < s_book_count; ++i)
        art_changed = strcmp(s_books[i].path, s_incoming[i].path) ||
            strcmp(s_books[i].title, s_incoming[i].title) || strcmp(s_books[i].author, s_incoming[i].author);
    if (art_changed) ++s_home_art_revision;
#else
    ++s_home_art_revision;
#endif
    memcpy(s_books, s_incoming, sizeof(s_books));
    restore_cover_cache();
    book_cover_jobs_cancel(s_cover_generation);
    s_cover_generation = book_cover_jobs_begin();
    s_cover_failed = s_cover_changed = 0;
    s_progress_revision = book_progress_revision();
    s_store_revision = book_store_revision();
    s_history_library_pending = library_pending;
    s_history_media_valid = read_pico_sd_cover_identity(&s_history_media, &s_history_mount);
    return true;
}

static bool home_history_current(void) {
    uint32_t media, mount;
    return !s_refresh_pending && !s_opened_path[0] && s_history_media_valid &&
        (s_history_library_pending == app_setup_library_pending()) &&
        s_progress_revision == book_progress_revision() && s_store_revision == book_store_revision() &&
        read_pico_sd_cover_identity(&media, &mount) && media == s_history_media && mount == s_history_mount;
}

static void shorten(char *text, const char *sample, int px, int width) {
    size_t length = strlen(text);
    if (ui_text_fixed_context_width_px(px, text, sample) <= width) return;
    const int usable = width - ui_text_fixed_context_width_px(px, "...", sample);
    while (length && ui_text_fixed_context_width_px(px, text, sample) > usable) {
        do { --length; } while (length && ((uint8_t)text[length] & 0xc0) == 0x80);
        text[length] = 0;
    }
    strcpy(text + length, "...");
}

static void draw_cover(uint8_t *fb, const home_book_t *book, EpdRect box) {
    ui_book_cover_corners_t corners;
    ui_book_cover_begin(fb, box, &corners);
    if (book->cover && !book->cover_generated && book->cover_width && book->cover_height) {
        const unsigned w = book->cover_width, h = book->cover_height;
        const book_crop_t crop = book_cover_crop(w, h, (unsigned)box.width, (unsigned)box.height);
        const bool preserve = app_settings_night_mode() &&
            !ui_cover_is_light(book->cover, book->cover_fast ? (w + 7) / 8 : w, book->cover_fast, crop);
        uint8_t *scaled = NULL;
        if (!book->cover_fast && (w != (unsigned)box.width || h != (unsigned)box.height)) {
            scaled = heap_caps_malloc((size_t)box.width * box.height, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (scaled && !book_cover_resample_gray(book->cover, w, h, box.width, box.height, scaled)) {
                free(scaled);
                scaled = NULL;
            }
        }
        for (int y = 0; y < box.height; ++y) {
            const unsigned sy = crop.y + (uint64_t)(unsigned)y * crop.height / (unsigned)box.height;
            for (int x = 0; x < box.width; ++x) {
                const unsigned sx = crop.x + (uint64_t)(unsigned)x * crop.width / (unsigned)box.width;
                const uint8_t gray = book->cover_fast
                    ? (book->cover[sy * ((w + 7) / 8) + sx / 8] & (1u << (sx & 7)) ? 255 : 0)
                    : ui_image_dither_gray(ui_contrast_gray(scaled ? scaled[(size_t)y * box.width + x]
                                                                    : book->cover[sy * w + sx]),
                                           box.x + x, box.y + y);
                epd_draw_pixel(box.x + x, box.y + y, preserve ? (uint8_t)(255 - gray) : gray, fb);
            }
        }
        free(scaled);
    } else {
        ui_book_cover_placeholder(fb, box, book->path, book->title);
    }
    ui_book_cover_end(fb, box, &corners);
}

static void draw_continue_base(uint8_t *fb, EpdRect card) {
    ui_fill_round_rect(fb, card, HOME_CONTINUE_RADIUS, ui_main_module_gray());
    ui_fill_round_rect_aa(fb, (EpdRect){57, card.y + 15, 52, 52}, 26, ui_contrast_gray(0x30));
    ui_draw_icon(fb, 83, card.y + 41, 27, UI_ICON_CHEVRON_RIGHT, UI_GRAY_WHITE);
    ui_fill_round_rect(fb, (EpdRect){126, card.y + 57, 419, 6}, 3, 0x80);
}

static void draw_continue_progress(uint8_t *fb, EpdRect card, const home_book_t *book) {
    char label[160], shown[sizeof(label) + 3], percent[8];
    snprintf(label, sizeof(label), "继续阅读《%s》", book->title);
    strcpy(shown, label);
    shorten(shown, label, 25, 486);
    ui_text_fixed_context_vc(fb, 126, card.y + 28, 25, shown, label, EPD_DRAW_ALIGN_LEFT, false);
    const unsigned pct = book->progress.pct > 100 ? 100 : book->progress.pct;
    snprintf(percent, sizeof(percent), "%u%%", pct);
    const EpdRect track = {126, card.y + 57, 419, 6};
    const int fill = (track.width * pct + 50) / 100;
    if (fill) ui_fill_round_rect(fb, (EpdRect){track.x, track.y, fill, track.height}, 3, 0x30);
    ui_text_fixed_ink_vc(fb, 612, card.y + 60, 24, percent, EPD_DRAW_ALIGN_RIGHT, 0x30);
}

typedef struct { int x, above_bottom; float sine, cosine; } home_mini_t;
static const home_mini_t s_mini[HOME_RECENT_LIMIT] = {
    {152, 83, -.086f, .996f}, {274, 108, -.025f, 1.f},
    {405, 85, .042f, .999f}, {531, 106, .082f, .997f},
};
enum { HOME_MINI_LIFT = 16 };

static bool inside_round(float x, float y, int width, int height, int radius) {
    if (x < 0 || y < 0 || x >= width || y >= height) return false;
    const float dx = fmaxf(radius - x, x - (width - radius));
    const float dy = fmaxf(radius - y, y - (height - radius));
    return dx <= 0 || dy <= 0 || dx * dx + dy * dy <= radius * radius;
}

static bool recent_card_contains(EpdRect card, int x, int y) {
    return inside_round(x - card.x + .5f, y - card.y + .5f, card.width,
                        card.height, HOME_RECENT_RADIUS);
}

static bool cover_ready(const home_book_t *book) {
    return book->cover && book->cover_width && book->cover_height;
}

static void mini_coordinates(const home_mini_t *slot, int bottom, int x, int y, float *u, float *v) {
    const float dx = x - slot->x + .5f, dy = y - bottom + slot->above_bottom + .5f;
    *u = HOME_MINI_WIDTH / 2 + slot->cosine * dx + slot->sine * dy;
    *v = HOME_MINI_HEIGHT / 2 - slot->sine * dx + slot->cosine * dy;
}

// Signed distance in cover coordinates gives both the face and its white rim the same edge coverage.
static float mini_face_distance(float u, float v) {
    const float radius = u < HOME_MINI_WIDTH / 2 ? 5.f : 10.f;
    const float dx = u < HOME_MINI_WIDTH / 2 ? radius - u : u - (HOME_MINI_WIDTH - radius);
    const float dy = v < HOME_MINI_HEIGHT / 2 ? radius - v : v - (HOME_MINI_HEIGHT - radius);
    if (dx <= 0.f || dy <= 0.f) return (dx > dy ? dx : dy) - radius;
    return sqrtf(dx * dx + dy * dy) - radius;
}

static void draw_mini(uint8_t *fb, EpdRect recent, EpdRect covers,
                      const home_book_t *book, const home_mini_t *slot) {
#if KIIKO_S31_SINGLE_READER
    const bool ready = cover_ready(book) && !covers_pending(false);
#else
    const bool ready = cover_ready(book);
#endif
    const unsigned w = book->cover_width, h = book->cover_height;
    const book_crop_t crop = ready ? book_cover_crop(w, h, HOME_MINI_WIDTH, HOME_MINI_HEIGHT) : (book_crop_t){0};
    const bool preserve = ready && !book->cover_generated && app_settings_night_mode() &&
        !ui_cover_is_light(book->cover, book->cover_fast ? (w + 7) / 8 : w, book->cover_fast, crop);
    const int min_x = covers.x, max_x = min_x + covers.width;
    const int reach = (int)(slot->cosine * (HOME_MINI_WIDTH / 2 + HOME_MINI_STROKE) +
                           fabsf(slot->sine) * (HOME_MINI_HEIGHT / 2 + HOME_MINI_STROKE) + 1.f);
    const int left = slot->x - reach > min_x ? slot->x - reach : min_x;
    const int right = slot->x + reach < max_x ? slot->x + reach : max_x;
    const int bottom = covers.y + covers.height;
    for (int y = covers.y; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            if (y >= bottom - HOME_RECENT_RADIUS && !recent_card_contains(recent, x, y)) continue;
            float u, v;
            mini_coordinates(slot, bottom, x, y, &u, &v);
            const float distance = mini_face_distance(u, v);
            if (distance >= .5f) {
                if (distance >= HOME_MINI_STROKE + .5f) continue;
                if (distance <= HOME_MINI_STROKE - .5f) epd_draw_pixel(x, y, UI_GRAY_WHITE, fb);
                else ui_blend_pixel(x, y, UI_GRAY_WHITE,
                                    (uint8_t)((HOME_MINI_STROKE + .5f - distance) * 255.f + .5f), fb);
                continue;
            }
            uint8_t gray = 0xcc;
            if (ready) {
                // The coverage ramp is under one pixel wide; clamp samples at the far edges.
                const unsigned cover_x = u >= HOME_MINI_WIDTH ? HOME_MINI_WIDTH - 1 : (int)u;
                const unsigned cover_y = v >= HOME_MINI_HEIGHT ? HOME_MINI_HEIGHT - 1 : (int)v;
                const unsigned sx = crop.x + cover_x * crop.width / HOME_MINI_WIDTH;
                const unsigned sy = crop.y + cover_y * crop.height / HOME_MINI_HEIGHT;
                gray = book->cover_fast
                    ? (book->cover[sy * ((w + 7) / 8) + sx / 8] & (1u << (sx & 7)) ? 255 : 0)
                    : ui_contrast_gray(book->cover[sy * w + sx]);
                if (preserve) gray = 255 - gray;
            }
            if (distance > -.5f) gray = (uint8_t)(255.f - (255u - gray) * (.5f - distance) + .5f);
            epd_draw_pixel(x, y, gray, fb);
        }
    }
    if (!ready) {
        char title[sizeof(book->title) + 3];
        strcpy(title, book->title);
        shorten(title, book->title, 17, HOME_MINI_WIDTH - 24);
        ui_text_fixed_context_vc(fb, slot->x, bottom - slot->above_bottom - 53, 17, title, book->title,
                                 EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void draw_recent_base(uint8_t *fb, EpdRect card) {
    ui_fill_round_rect(fb, card, HOME_RECENT_RADIUS, ui_main_module_gray());
    ui_text_fixed_vc(fb, card.x + HOME_RECENT_TITLE_INSET, card.y + 40, 31,
                     "最近阅读", EPD_DRAW_ALIGN_LEFT, false);
}

static void draw_recent_pose(uint8_t *fb, EpdRect card, unsigned lifted) {
    if (s_book_count < 2) return;
    draw_recent_base(fb, card);
    const EpdRect covers = home_recent_covers_rect(card);
    for (unsigned i = 1; i < s_book_count; ++i) {
        if (i == lifted) continue;
        draw_mini(fb, card, covers, &s_books[i], &s_mini[i - 1]);
    }
    if (lifted) {
        home_mini_t slot = s_mini[lifted - 1];
        slot.above_bottom += HOME_MINI_LIFT;
        draw_mini(fb, card, covers, &s_books[lifted], &slot);
    }
}
static void draw_recent(uint8_t *fb, EpdRect card) {
    draw_recent_pose(fb, card, 0);
}

static EpdRect home_mini_bounds(EpdRect covers, unsigned index, bool lifted) {
    const home_mini_t *slot = &s_mini[index - 1];
    const int half_w = HOME_MINI_WIDTH / 2 + HOME_MINI_STROKE;
    const int half_h = HOME_MINI_HEIGHT / 2 + HOME_MINI_STROKE;
    const int dx = (int)ceilf(slot->cosine * half_w + fabsf(slot->sine) * half_h + 1);
    const int dy = (int)ceilf(slot->cosine * half_h + fabsf(slot->sine) * half_w + 1);
    int x0 = slot->x - dx, x1 = slot->x + dx;
    const int bottom = covers.y + covers.height;
    const int center = bottom - slot->above_bottom;
    int y0 = center - dy - (lifted ? HOME_MINI_LIFT : 0), y1 = center + dy;
    if (x0 < covers.x) x0 = covers.x;
    if (x1 > covers.x + covers.width) x1 = covers.x + covers.width;
    if (y0 < covers.y) y0 = covers.y;
    if (y1 > bottom) y1 = bottom;
    return (EpdRect){x0, y0, x1 - x0, y1 - y0};
}

static void present_recent_lift(app_ctx_t *ctx, EpdRect card, EpdRect covers, unsigned index) {
    draw_recent_pose(ctx->fb, card, index);
    guard_draw_result(ctx->hl,
        update_display_ui_surface(ctx->hl, home_mini_bounds(covers, index, true)));
}

static EpdRect hero_cover_bounds(app_home_widget_mode_t mode, int slot) {
    if (!home_widget_pair(mode)) return s_hero;
    const EpdRect card = home_widget_card(mode, slot);
    const int width = 192, height = 285;
    return (EpdRect){card.x + (card.width - width) / 2, card.y + (card.height - height) / 2,
                     width, height};
}

static void draw_home_cover_widget(uint8_t *fb, app_home_widget_mode_t mode, int slot, bool background) {
    const bool pair = home_widget_pair(mode);
    const EpdRect card = home_widget_card(mode, slot);
    const int center = card.x + card.width / 2;
    if (background) ui_fill_round_rect(fb, card, 42, ui_main_module_gray());
    if (s_book_count) {
        const home_book_t *book = &s_books[0];
        draw_cover(fb, book, hero_cover_bounds(mode, slot));
        if (!pair && book->author[0]) {
            char author[sizeof(book->author) + 3];
            strcpy(author, book->author);
            shorten(author, book->author, 27, 460);
            ui_text_fixed_ink_vc(fb, 342, 518, 27, author, EPD_DRAW_ALIGN_CENTER, 0x50);
        }
    } else {
        ui_draw_icon(fb, center, card.y + card.height * 2 / 5, pair ? 56 : 84, UI_ICON_BOOK_OPEN, 0x70);
        ui_text_fixed_vc(fb, center, card.y + card.height * 2 / 3, pair ? 21 : 28,
                         s_refresh_pending ? "正在读取阅读记录" : "还没有阅读记录",
                         EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void draw_home_elements(uint8_t *fb, app_home_widget_mode_t mode, bool background,
                               home_clock_style_t clock, bool dot_weather, int64_t minute, bool static_ready,
                               unsigned slots) {
    if (!slots) return;
    if (home_widget_has(mode, HOME_ELEMENT_WEATHER))
        (void)home_weather_sync_selection(esp_timer_get_time() / 1000);
    if (static_ready) background = false;
    if (mode == APP_HOME_WIDGET_WEATHER_WIDE) {
        draw_home_weather_wide(fb, home_widget_card(mode, 0), background);
        return;
    }
    if (mode == APP_HOME_WIDGET_CLOCK_WIDE) {
        draw_home_wide_clock(fb, home_widget_card(mode, 0), minute, background);
        return;
    }
    for (int slot = 0; slot < (home_widget_pair(mode) ? 2 : 1); ++slot) {
        if (!(slots & (1u << slot))) continue;
        const EpdRect card = home_widget_card(mode, slot);
        switch (s_widget_elements[mode][slot]) {
            case HOME_ELEMENT_COVER:
                if (!static_ready) draw_home_cover_widget(fb, mode, slot, background);
                break;
            case HOME_ELEMENT_CLOCK:
                if (clock == HOME_CLOCK_DOT) {
                    const EpdRect clock_card = home_widget_clock_card(mode, slot, dot_weather);
                    if (background) {
                        if (clock_card.width == clock_card.height)
                            ui_fill_round_rect_aa(fb, clock_card, 32, ui_main_module_gray());
                        else ui_fill_round_rect(fb, clock_card, 42, ui_main_module_gray());
                    }
                    draw_home_dot_clock_points(fb, clock_card, minute, minute, true);
                } else if (clock == HOME_CLOCK_ROUND) draw_home_round_clock(fb, card, minute, background, !static_ready);
                else draw_home_clock(fb, card, minute, background, !static_ready);
                break;
            case HOME_ELEMENT_WEATHER:
                if (dot_weather) draw_home_dot_weather(fb, card, background);
                else draw_home_weather(fb, card, home_widget_pair(mode), background);
                break;
            case HOME_ELEMENT_EMPTY: break;
        }
    }
}

static void draw_home_content(uint8_t *fb, app_home_widget_mode_t mode, bool background,
                              home_clock_style_t clock, bool dot_weather, int64_t minute) {
    draw_home_elements(fb, mode, background, clock, dot_weather, minute, false, 3u);
    if (s_book_count) {
        draw_continue_base(fb, home_continue_rect());
        draw_continue_progress(fb, home_continue_rect(), &s_books[0]);
        draw_recent(fb, home_recent_rect());
    } else if (!home_widget_has(mode, HOME_ELEMENT_COVER)) {
        ui_text_box(fb, home_continue_rect(), 24,
                    s_refresh_pending ? "正在读取阅读记录" : "还没有阅读记录",
                    EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void draw_home_art_step(uint8_t *fb, unsigned id, unsigned step) {
    (void)id;
    if (step == 2) {
        if (s_book_count) draw_continue_base(fb, home_continue_rect());
        return;
    }
    if (step >= 3) {
        if (s_book_count < 2) return;
        const EpdRect card = home_recent_rect();
        const unsigned index = step - 3;
        if (index == 0) draw_recent_base(fb, card);
        else if (index < s_book_count)
            draw_mini(fb, card, home_recent_covers_rect(card), &s_books[index], &s_mini[index - 1]);
        return;
    }
    const app_home_widget_mode_t mode = app_settings_home_widget_mode();
    if (step && !home_widget_pair(mode)) return;
    const bool background = app_settings_home_widget_background();
    const bool dot_weather = app_settings_home_dot_weather();
    const EpdRect card = home_widget_card(mode, step);
    const home_element_t element = s_widget_elements[mode][step];
    if (element == HOME_ELEMENT_COVER) {
        draw_home_cover_widget(fb, mode, step, background);
    } else if (element == HOME_ELEMENT_CLOCK) {
        const home_clock_style_t clock = home_widget_clock_style(mode, app_settings_home_compact_clock());
        if (clock == HOME_CLOCK_ROUND) draw_home_round_clock_face(fb, card, background);
        else if (clock != HOME_CLOCK_WIDE && clock != HOME_CLOCK_DOT) draw_home_clock_face(fb, card, background);
        else if (background) {
            const EpdRect face = home_widget_clock_card(mode, step, dot_weather);
            if (clock == HOME_CLOCK_DOT && face.width == face.height)
                ui_fill_round_rect_aa(fb, face, 32, ui_main_module_gray());
            else ui_fill_round_rect(fb, face, 42, ui_main_module_gray());
        }
    } else if (element == HOME_ELEMENT_WEATHER && background) {
        if (mode == APP_HOME_WIDGET_WEATHER_WIDE) ui_fill_round_rect_aa(fb, card, 42, ui_main_module_gray());
        else if (dot_weather) draw_home_dot_weather_base(fb, home_widget_dot_square(card));
        else ui_fill_round_rect(fb, card, 42, ui_main_module_gray());
    }
}

static ui_root_raw_art_t home_art(void) {
    const uint32_t style = (unsigned)app_settings_home_widget_mode() |
        ((unsigned)app_settings_home_compact_clock() << 8) |
        ((unsigned)app_settings_home_widget_background() << 16) |
        ((unsigned)app_settings_home_dot_weather() << 17) | ((unsigned)s_refresh_pending << 18) |
        ((unsigned)app_settings_night_mode() << 19)
#if KIIKO_S31_SINGLE_READER
        | ((unsigned)covers_pending(false) << 20)
#endif
        ;
    return (ui_root_raw_art_t){
        .id = UI_ROOT_RAW_HOME_ART, .area = {0,80,UI_LOCK_WIDTH,HOME_RECENT_BOTTOM-80},
        .steps = 3 + (s_book_count > 1 ? s_book_count : 0),
        .draw_step = draw_home_art_step, .revision = ((uint64_t)s_home_art_revision << 32) | style,
        .white_background = true,
    };
}

bool app_home_prime_root(void) {
    const ui_root_raw_art_t art = home_art();
    return ui_root_raw_prime(&art);
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    const ui_root_raw_art_t art = home_art();
    ui_root_raw_draw(fb, &art);
    ui_nav_status(fb);
    s_widget_clock_minute = ui_nav_clock_minute();
    const app_home_widget_mode_t mode = app_settings_home_widget_mode();
    draw_home_elements(fb, mode, false, app_settings_home_compact_clock(),
                       app_settings_home_dot_weather(), s_widget_clock_minute, true, 3u);
    if (s_book_count) draw_continue_progress(fb, home_continue_rect(), &s_books[0]);
    else if (!home_widget_has(mode, HOME_ELEMENT_COVER))
        ui_text_box(fb, home_continue_rect(), 24,
                    s_refresh_pending ? "正在读取阅读记录" : "还没有阅读记录",
                    EPD_DRAW_ALIGN_CENTER, false);
    ui_nav_draw(fb, 0);
}

#if KIIKO_S31_SINGLE_READER
enum { HOME_WIDGET_CLEAN_EVERY = 4 };
static unsigned s_widget_scans[2], s_preview_scans;

static enum EpdDrawError present_home_widget(EpdiyHighlevelState *hl, EpdRect dirty, EpdRect card,
                                            unsigned *scans) {
    const bool clean = *scans + 1 >= HOME_WIDGET_CLEAN_EVERY;
    const enum EpdDrawError result = update_display_home_widget_surface(hl, clean ? card : dirty, clean);
    if (result == EPD_DRAW_SUCCESS) *scans = clean ? 0 : *scans + 1;
    return result;
}
#endif

static bool present(app_ctx_t *ctx, app_redraw_t redraw) {
    const app_home_widget_mode_t mode = app_settings_home_widget_mode();
    const EpdRect widget = home_widget_region(mode);
    const bool dot_clock = home_widget_has(mode, HOME_ELEMENT_CLOCK) &&
        home_widget_clock_style(mode, app_settings_home_compact_clock()) == HOME_CLOCK_DOT;
    const bool dot_weather = app_settings_home_dot_weather() && mode != APP_HOME_WIDGET_WEATHER_WIDE;
    if (redraw == APP_REDRAW_PAGE && display_main_root_switch_active()) {
        const EpdRect artwork = s_book_count ? ui_rect_union(widget, home_recent_rect()) : widget;
#if KIIKO_S31_SINGLE_READER
        const int top = artwork.y & ~1;
        const int bottom = (artwork.y + artwork.height + 1) & ~1;
        const EpdRect band = {0, top, UI_LOCK_WIDTH, bottom - top};
        display_main_transition_gray_bands(&band, 1);
#else
        display_main_transition_gray_bands(&artwork, 1);
#endif
    }
    if (s_dot_clock_pending) {
        s_dot_clock_pending = false;
        if (redraw == APP_REDRAW_AREA && dot_clock && !ctx->request_app) {
            const int slot = s_widget_elements[mode][1] == HOME_ELEMENT_CLOCK;
            const EpdRect card = home_widget_clock_card(mode, slot, dot_weather);
            const EpdRect dirty = draw_home_dot_clock_points(ctx->fb, card, s_dot_clock_next_minute,
                                                            s_widget_clock_minute, false);
            enum EpdDrawError result = EPD_DRAW_SUCCESS;
            if (dirty.width > 0) {
                // 点阵只改写变色的圆点，保持组件底色及相同笔画。
                // Update only dots that change color, holding the panel and unchanged strokes.
                display_main_transition_cancel();
#if KIIKO_S31_SINGLE_READER
                result = present_home_widget(ctx->hl, dirty, card, &s_widget_scans[slot]);
#else
                result = update_display_ui_surface(ctx->hl, dirty);
#endif
                guard_draw_result(ctx->hl, result);
            }
            if (result == EPD_DRAW_SUCCESS) s_widget_clock_minute = s_dot_clock_next_minute;
            return true;
        }
    }
    if (s_widget_dirty_slots) {
        const unsigned dirty_slots = s_widget_dirty_slots;
        s_widget_dirty_slots = 0;
        if (redraw == APP_REDRAW_AREA && !ctx->request_app) {
            const bool background = app_settings_home_widget_background();
            const home_clock_style_t clock = app_settings_home_compact_clock();
            EpdRect areas[2];
            unsigned count = 0;
#if KIIKO_S31_SINGLE_READER
            unsigned slots[2];
#endif
            for (int slot = 0; slot < 2; ++slot) {
                if (!(dirty_slots & (1u << slot))) continue;
                const EpdRect card = home_widget_card(mode, slot);
                ui_fill_rect_fast(card, UI_GRAY_WHITE, ctx->fb);
                draw_home_elements(ctx->fb, mode, background, clock, dot_weather,
                                   s_widget_clock_minute, false, 1u << slot);
#if KIIKO_S31_SINGLE_READER
                slots[count] = slot;
#endif
                areas[count++] = card;
            }
#if KIIKO_S31_SINGLE_READER
            enum EpdDrawError result = EPD_DRAW_SUCCESS;
            for (unsigned i = 0; i < count && result == EPD_DRAW_SUCCESS; ++i)
                result = present_home_widget(ctx->hl, areas[i], areas[i], &s_widget_scans[slots[i]]);
            guard_draw_result(ctx->hl, result);
#else
            guard_draw_result(ctx->hl, update_display_ui_rects(ctx->hl, areas, count, false));
#endif
            return true;
        }
    }
    if (redraw == APP_REDRAW_AREA && s_cover_refresh_mask) {
        EpdRect areas[sizeof(s_books) / sizeof(s_books[0])];
        unsigned count = 0;
        if ((s_cover_refresh_mask & 1u) && home_widget_has(mode, HOME_ELEMENT_COVER)) {
            const int slot = s_widget_elements[mode][1] == HOME_ELEMENT_COVER;
            draw_home_cover_widget(ctx->fb, mode, slot, false);
            areas[count++] = hero_cover_bounds(mode, slot);
        }
        if ((s_cover_refresh_mask & ~1u) && s_book_count > 1) {
            const EpdRect recent = home_recent_rect();
            const EpdRect covers = home_recent_covers_rect(recent);
            draw_recent(ctx->fb, recent);
#if KIIKO_S31_SINGLE_READER
            // Overlapping covers are already composited; emit their exact differences together.
            areas[count++] = covers;
#else
            for (unsigned i = 1; i < s_book_count; ++i) {
                if (s_cover_refresh_mask & (1u << i))
                    areas[count++] = home_mini_bounds(covers, i, false);
            }
#endif
        }
        s_cover_refresh_mask = 0;
        guard_draw_result(ctx->hl, update_display_ui_rects(ctx->hl, areas, count, false));
        return true;
    }
    s_cover_refresh_mask = 0;
    if ((redraw == APP_REDRAW_PAGE && s_force_full_once) ||
        ((redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL) && s_widget_return_full)) {
        const bool returning_from_widgets = s_widget_return_full;
        s_force_full_once = false;
        s_widget_return_full = false;
        if (!returning_from_widgets && display_main_root_switch_active()) return false;
        display_main_transition_cancel();
        render(ctx, ctx->fb);
        const enum EpdDrawError result = returning_from_widgets
            ? update_display_area_full_with(ctx->hl, &E0470_FULL_WAVEFORM, MODE_GC16,
                                           (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT})
            : update_display_full(ctx->hl);
        guard_draw_result(ctx->hl, result);
        return true;
    }
    if (redraw == APP_REDRAW_FULL) {
        s_force_full_once = false;
#if KIIKO_S31_SINGLE_READER
        memset(s_widget_scans, 0, sizeof(s_widget_scans));
#endif
    }
    return false;
}

static void on_enter(app_ctx_t *ctx) {
    s_widget_menu = HOME_WIDGET_CLOSED;
    s_widget_dirty_slots = 0;
    s_dot_clock_pending = false;
    s_widget_clock_minute = ui_nav_clock_minute();
    s_force_full_once = app_settings_home_full_refresh();
    const unsigned revision = book_weread_cover_revision();
    const uint64_t font = book_auto_cover_font_key();
    const bool cover_changed = revision != s_cover_revision || font != s_cover_font_key;
    if (cover_changed) {
        clear_cover_cache();
        s_cover_revision = revision;
        s_cover_font_key = font;
    }
    // 同一张卡且历史没变时，复用上次已排序的记录和封面。
    // Reuse ordered history and covers while the mounted media and revisions still match.
    if (cover_changed || !home_history_current()) (void)reload_books();
#if KIIKO_S31_SINGLE_READER
    app_home_prepare_shelf_return();
    if (!covers_pending(false)) s_cover_changed &= 1u;
    if (s_books[0].cover) s_cover_changed &= ~1u;
#endif
    s_retry_at_ms = ctx->now_ms + 500;
}

static void home_exit(app_ctx_t *ctx) {
    (void)ctx;
    app_book_shelf_prefetch_cancel();
    book_cover_jobs_cancel(s_cover_generation);
    s_cover_generation = 0;
    s_widget_dirty_slots = 0;
    s_dot_clock_pending = false;
}

static void on_media_lost(app_ctx_t *ctx) {
    (void)ctx;
    if (!strncmp(s_opened_path, "/sdcard/", 8)) s_opened_path[0] = 0;
    book_cover_jobs_cancel(s_cover_generation);
    s_cover_generation = 0;
    clear_cover_cache();
    memset(s_books, 0, sizeof(s_books));
    s_book_count = 0;
    s_refresh_pending = true;
}

static void on_media_ready(app_ctx_t *ctx) {
    s_refresh_pending = true;
    s_retry_at_ms = ctx->now_ms;
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (ctx->consumed || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    if (ctx->now_ms >= s_retry_at_ms && (s_refresh_pending ||
        book_progress_revision() != s_progress_revision || book_store_revision() != s_store_revision)) {
        s_retry_at_ms = ctx->now_ms + 1200;
        if (reload_books()) return APP_REDRAW_PAGE;
    }
    const app_home_widget_mode_t mode = app_settings_home_widget_mode();
    if (mode != APP_HOME_WIDGET_COVER) {
        const int64_t minute = ui_nav_clock_minute();
        const bool time_changed = home_widget_time_changed(mode, minute);
        if (time_changed && home_widget_clock_style(mode, app_settings_home_compact_clock()) == HOME_CLOCK_DOT) {
            s_dot_clock_next_minute = minute;
            s_dot_clock_pending = true;
            return APP_REDRAW_AREA;
        }
        const bool weather_changed = home_widget_has(mode, HOME_ELEMENT_WEATHER) && s_weather_dirty;
        s_weather_dirty = false;
        s_widget_clock_minute = minute;
        if (time_changed || weather_changed) {
            for (int slot = 0; slot < (home_widget_pair(mode) ? 2 : 1); ++slot) {
                const home_element_t element = s_widget_elements[mode][slot];
                if ((element == HOME_ELEMENT_CLOCK && time_changed) ||
                    (element == HOME_ELEMENT_WEATHER && weather_changed)) s_widget_dirty_slots |= 1u << slot;
            }
            if (s_widget_dirty_slots) return APP_REDRAW_AREA;
        }
    }
    const bool show_hero = home_widget_has(mode, HOME_ELEMENT_COVER);
#if KIIKO_S31_SINGLE_READER
    const bool recent_waiting = covers_pending(false);
#endif
    const unsigned loaded = collect_covers(show_hero, false);
    if (loaded && !s_cover_changed) s_cover_paint_at = ctx->now_ms + HOME_COVER_WAIT_MS;
    s_cover_changed |= loaded;
#if KIIKO_S31_SINGLE_READER
    unsigned ready = s_cover_changed & 1u;
    if (!covers_pending(false)) {
        ready |= s_cover_changed & ~1u;
        if (recent_waiting && s_book_count > 1) ready |= 1u << 1;
    }
    if (ready) {
        s_cover_refresh_mask = ready;
        s_cover_changed &= ~ready;
        return APP_REDRAW_AREA;
    }
#else
    if (s_cover_changed && (!covers_pending(show_hero) || ctx->now_ms >= s_cover_paint_at)) {
        s_cover_refresh_mask = s_cover_changed;
        s_cover_changed = 0;
        return APP_REDRAW_AREA;
    }
#endif
    return APP_REDRAW_NONE;
}

static app_redraw_t open_book(app_ctx_t *ctx, unsigned index) {
    if (index < s_book_count && app_book_request_open_from_home(s_books[index].path))
        ui_nav_request(ctx, 1);
    return APP_REDRAW_NONE;
}

static size_t widget_preview_bytes(void) {
    return (size_t)epd_width() * epd_height() / 2;
}

static void draw_widget_home_preview(uint8_t *fb, int64_t minute) {
    const EpdRect card = home_widget_preview_card();
    ui_fill_round_rect(fb, card, 22, ui_main_module_gray());
    if (!s_widget_preview_fb) {
        ui_text_box(fb, card, 21, "暂无法预览", EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    memset(s_widget_preview_fb, 0xff, widget_preview_bytes());
    draw_home_content(s_widget_preview_fb, s_widget_draft, s_widget_draft_background,
                      s_widget_draft_clock, s_widget_draft_dot_weather, minute);
    const int source_top = 68;
    const int source_height = 1114;
    const int height = card.height - 26;
    const int width = height * UI_LOCK_WIDTH / source_height;
    const EpdRect box = {card.x + (card.width - width) / 2, card.y + 13, width, height};
    for (int y = 0; y < box.height; ++y) {
        const int sy = source_top + y * source_height / box.height;
        for (int x = 0; x < box.width; ++x) {
            const int sx = x * UI_LOCK_WIDTH / box.width;
            const unsigned levels = ui_read_pixel(s_widget_preview_fb, sx, sy) +
                ui_read_pixel(s_widget_preview_fb, sx + 1, sy) +
                ui_read_pixel(s_widget_preview_fb, sx, sy + 1) +
                ui_read_pixel(s_widget_preview_fb, sx + 1, sy + 1);
            epd_draw_pixel(box.x + x, box.y + y, ((levels + 2) / 4) * 17, fb);
        }
    }
}

static const EpdRect s_city_field = {36, 189, 464, 72};
static const EpdRect s_city_save_button = {516, 189, 132, 72};
static const EpdRect s_city_retry_button = {516, 277, 132, 54};
static char s_city_submitted[sizeof(s_city_query)];
static app_weather_location_t s_city_failed_choice;
static app_redraw_t widget_settings_back(app_ctx_t *ctx, int key);

static EpdRect home_city_result_rect(unsigned row) {
    return (EpdRect){36, 353 + 82 * row, 612, 66};
}

static void home_city_open(void) {
    s_city_query[0] = 0;
    s_city_submitted[0] = 0;
    if (!app_settings_home_weather_location()->province[0]) {
        snprintf(s_city_query, sizeof(s_city_query), "%s", home_weather_place());
        snprintf(s_city_submitted, sizeof(s_city_submitted), "%s", s_city_query);
    }
    s_city_matches = (home_city_matches_t){0};
    s_city_failed_choice = (app_weather_location_t){0};
    s_widget_notice = NULL;
    ui_text_edit_init(&s_city_input, s_city_query, sizeof(s_city_query));
    ui_keyboard_begin(&s_city_input, false);
    ui_keyboard_allow_raw_done(true);
}

static void home_city_close(void) {
    ui_keyboard_end();
}

static bool home_city_show_matches(void) {
    return s_city_submitted[0] && !strcmp(s_city_submitted, s_city_query);
}

static bool home_city_can_retry(void) {
    return !ui_keyboard_visible() && (s_city_failed_choice.city[0] || home_city_show_matches() ||
        (app_settings_home_weather_location()->province[0] && !app_home_weather_busy()));
}

static const app_weather_location_t *home_city_visible_places(unsigned *count) {
    if (home_city_show_matches() && s_city_matches.count) {
        *count = s_city_matches.count;
        return s_city_matches.places;
    }
    return app_settings_home_weather_recents(count);
}

static void draw_home_city_search(uint8_t *fb) {
    (void)home_weather_sync_selection(esp_timer_get_time() / 1000);
    ui_keyboard_draw_field(fb, &s_city_input, s_city_field, 27, false, NULL);
    if (!s_city_query[0] && !ui_keyboard_visible())
        ui_text_fixed_ink_vc(fb, s_city_field.x + 22, s_city_field.y + s_city_field.height / 2,
                             25, "城市、区县或拼音", EPD_DRAW_ALIGN_LEFT, UI_GRAY_LIGHT);
    draw_home_widget_choice(fb, s_city_save_button, "搜索", true);

    const app_weather_location_t *selected = app_settings_home_weather_location();
    const bool retry = home_city_can_retry();
    unsigned count = 0;
    const app_weather_location_t *places = home_city_visible_places(&count);
    for (unsigned i = 0; !ui_keyboard_visible() && i < count; ++i) {
        const app_weather_location_t *place = &places[i];
        char label[3 * sizeof(place->city) + 16];
        const bool distinct = strcmp(place->province, place->city) != 0;
        snprintf(label, sizeof(label), "%s%s%s%s%s", place->province, distinct ? " · " : "",
                 distinct ? place->city : "", place->county[0] ? " · " : "", place->county);
        draw_home_widget_choice(fb, home_city_result_rect(i), label, home_city_same(selected, place));
    }
    const char *notice = s_widget_notice;
    if (!notice && home_city_show_matches()) notice = "地点待识别";
    if (!notice && selected->province[0] && (app_home_weather_busy() ||
        (s_weather_schedule_revision == app_settings_home_weather_revision() && s_weather_state != HOME_WEATHER_READY)))
        notice = home_weather_status();
    if (!notice && count) notice = "最近使用";
    if (notice) ui_text_box(fb, (EpdRect){36, 277, retry ? 464 : 612, 54}, 22, notice, EPD_DRAW_ALIGN_CENTER, false);
    if (retry) draw_home_widget_choice(fb, s_city_retry_button, "重试", false);
    ui_text_box(fb, (EpdRect){36, 897, 612, 42}, 18, "天气数据 · 中国天气网", EPD_DRAW_ALIGN_CENTER, false);
    ui_keyboard_draw(fb, UI_SYSTEM_KEYBOARD_TOP);
}

static app_redraw_t home_city_paint(app_ctx_t *ctx, bool field) {
    s_city_input_update = ui_keyboard_update(ctx->fb, UI_SYSTEM_KEYBOARD_TOP, s_city_field, 27, false, NULL, field);
    return ui_keyboard_update_pending(&s_city_input_update) ? APP_REDRAW_AREA : APP_REDRAW_NONE;
}

static app_redraw_t home_city_choose(app_ctx_t *ctx, const app_weather_location_t *place) {
    if (app_settings_set_home_weather_location(place))
        return widget_settings_back(ctx, UI_KEY_3);
    s_city_failed_choice = *place;
    s_widget_notice = "保存地点失败";
    return APP_REDRAW_PAGE;
}

static app_redraw_t home_city_submit(app_ctx_t *ctx) {
    if (ui_keyboard_pending() && !ui_keyboard_commit_raw()) {
        s_widget_notice = "请先选择候选字";
        return APP_REDRAW_PAGE;
    }
    const char *start = s_city_query;
    while (*start == ' ') ++start;
    size_t length = strlen(start);
    while (length && start[length - 1] == ' ') --length;
    if (!length) {
        s_widget_notice = "请输入地点";
        return APP_REDRAW_PAGE;
    }
    app_weather_location_t pending = {0};
    memcpy(pending.city, start, length);
    s_city_failed_choice = (app_weather_location_t){0};
    ui_keyboard_end();
    memcpy(s_city_query, pending.city, sizeof(s_city_query));
    memcpy(s_city_submitted, pending.city, sizeof(s_city_submitted));
    ui_text_edit_init(&s_city_input, s_city_query, sizeof(s_city_query));
    ui_keyboard_begin(&s_city_input, false);
    ui_keyboard_allow_raw_done(true);

    const bool found = home_city_lookup(s_city_query, &s_city_matches);
    if (found && s_city_matches.exact_count == 1)
        return home_city_choose(ctx, &s_city_matches.places[0]);
    if (found && s_city_matches.count) {
        s_widget_notice = s_city_matches.more ? "匹配较多，可补充城市或区名" : "选择地点";
        return APP_REDRAW_PAGE;
    }
    if (!app_settings_home_weather_location()->province[0] &&
        !app_settings_set_home_weather_location(&pending)) s_widget_notice = "保存地点失败";
    else s_widget_notice = found ? "未找到地点" : "地点列表暂不可用";
    return APP_REDRAW_PAGE;
}

static app_redraw_t home_city_retry(app_ctx_t *ctx) {
    if (s_city_failed_choice.city[0]) return home_city_choose(ctx, &s_city_failed_choice);
    if (home_city_show_matches()) return home_city_submit(ctx);
    s_widget_notice = NULL;
    (void)home_weather_tick(ctx->now_ms, true, true, true);
    return APP_REDRAW_PAGE;
}

static void widget_settings_enter(app_ctx_t *ctx) {
    (void)ctx;
    s_widget_refresh = WIDGET_REFRESH_PAGE;
    s_city_keyboard_presented = false;
    if (s_widget_menu == HOME_WIDGET_LAYOUT)
        s_widget_preview_fb = heap_caps_malloc(widget_preview_bytes(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_widget_menu == HOME_WIDGET_CITIES) home_city_open();
}

static void widget_settings_exit(app_ctx_t *ctx) {
    (void)ctx;
    free(s_widget_preview_fb);
    s_widget_preview_fb = NULL;
    home_city_close();
    book_cover_jobs_cancel(s_cover_generation);
    s_cover_generation = 0;
}

static app_redraw_t widget_settings_tick(app_ctx_t *ctx) {
    if (s_widget_menu == HOME_WIDGET_CITIES) {
        const bool touching = ctx->touch && ctx->touch->touched;
        if (ui_keyboard_hold_tick(touching && ctx->touch->count == 1, touching ? ctx->touch->x : 0,
                                  touching ? ctx->touch->y : 0, ctx->now_ms) == UI_KEYBOARD_CHANGED ||
            ui_keyboard_idle_tick(touching, ctx->now_ms) == UI_KEYBOARD_CHANGED)
            return home_city_paint(ctx, false);
        if (s_weather_dirty && !touching && !ui_keyboard_visible()) {
            s_weather_dirty = false;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_widget_menu != HOME_WIDGET_LAYOUT || ctx->consumed || app_touch_input_pending(ctx)) return APP_REDRAW_NONE;
    const bool books_changed = s_refresh_pending && ctx->now_ms >= s_retry_at_ms && reload_books();
    if (s_refresh_pending && ctx->now_ms >= s_retry_at_ms) s_retry_at_ms = ctx->now_ms + 1200;
    const bool weather_changed = home_widget_has(s_widget_draft, HOME_ELEMENT_WEATHER) && s_weather_dirty;
    s_weather_dirty = false;
    const unsigned covers = collect_covers(home_widget_has(s_widget_draft, HOME_ELEMENT_COVER), false);
    const int64_t minute = ui_nav_clock_minute();
    const bool time_changed = home_widget_time_changed(s_widget_draft, minute);
    s_widget_clock_minute = minute;
    if (time_changed && !books_changed && !weather_changed && !covers &&
        home_widget_clock_style(s_widget_draft, s_widget_draft_clock) == HOME_CLOCK_DOT)
        s_widget_refresh = WIDGET_REFRESH_DOTS;
    return books_changed || weather_changed || covers || time_changed ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
}

static void widget_settings_render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    ui_nav_status(fb);
    draw_home_widget_menu(fb);
    if (s_widget_menu == HOME_WIDGET_LAYOUT) draw_widget_home_preview(fb, ui_nav_clock_minute());
    if (s_widget_menu == HOME_WIDGET_CITIES) draw_home_city_search(fb);
    if (s_widget_menu != HOME_WIDGET_CITIES || !ui_keyboard_visible()) ui_nav_draw_back_hint(fb);
}

static bool widget_settings_present(app_ctx_t *ctx, app_redraw_t redraw) {
    if (redraw == APP_REDRAW_AREA && s_widget_menu == HOME_WIDGET_CITIES) {
        s_city_keyboard_presented = ui_keyboard_visible();
        ui_keyboard_present(ctx->hl, &s_city_input_update);
        return true;
    }
    if ((redraw != APP_REDRAW_PAGE && redraw != APP_REDRAW_FULL) || ctx->request_return) return false;
    widget_settings_render(ctx, ctx->fb);
    enum EpdDrawError status;
    if (redraw == APP_REDRAW_FULL || s_widget_refresh == WIDGET_REFRESH_PAGE) {
        display_main_transition_cancel();
        status = update_display_full(ctx->hl);
#if KIIKO_S31_SINGLE_READER
        if (status == EPD_DRAW_SUCCESS) s_preview_scans = 0;
#endif
    } else if (s_widget_menu == HOME_WIDGET_CITIES && ui_keyboard_visible() != s_city_keyboard_presented) {
        const EpdRect area = {0, 189, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - 189};
        status = update_display_main_turn(ctx->hl, area, ui_keyboard_visible() ? E0470_TURN_BTT : E0470_TURN_TTB);
    } else if (s_widget_refresh == WIDGET_REFRESH_CONTENT) {
        const EpdRect controls_and_preview = {0, 152, UI_LOCK_WIDTH, 869};
#if KIIKO_S31_SINGLE_READER
        status = update_display_home_widget_surface(ctx->hl, controls_and_preview, false);
        if (status == EPD_DRAW_SUCCESS && ++s_preview_scans >= HOME_WIDGET_CLEAN_EVERY) {
            status = update_display_home_widget_surface(ctx->hl, home_widget_preview_card(), true);
            if (status == EPD_DRAW_SUCCESS) s_preview_scans = 0;
        }
#else
        status = update_display_ui_surface(ctx->hl, controls_and_preview);
#endif
    } else if (s_widget_refresh == WIDGET_REFRESH_DOTS || s_widget_menu == HOME_WIDGET_LAYOUT) {
#if KIIKO_S31_SINGLE_READER
        const EpdRect preview = home_widget_preview_card();
        status = present_home_widget(ctx->hl, preview, preview, &s_preview_scans);
#else
        status = update_display_ui_surface(ctx->hl, home_widget_preview_card());
#endif
    } else {
        status = update_display_ui_surface(ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT});
    }
    s_city_keyboard_presented = s_widget_menu == HOME_WIDGET_CITIES && ui_keyboard_visible();
    s_widget_refresh = WIDGET_REFRESH_NORMAL;
    guard_draw_result(ctx->hl, status);
    return true;
}

static app_redraw_t widget_settings_back(app_ctx_t *ctx, int key) {
    if (key != UI_KEY_1 && key != UI_KEY_3) return APP_REDRAW_NONE;
    s_widget_notice = NULL;
    if (s_widget_menu == HOME_WIDGET_CITIES && ui_keyboard_visible()) {
        ui_keyboard_begin(&s_city_input, false);
        ui_keyboard_allow_raw_done(true);
        return APP_REDRAW_PAGE;
    }
    if (s_widget_menu == HOME_WIDGET_CITIES && s_city_return_menu == HOME_WIDGET_LAYOUT) {
        home_city_close();
        s_widget_menu = HOME_WIDGET_LAYOUT;
        s_widget_refresh = WIDGET_REFRESH_PAGE;
        return APP_REDRAW_PAGE;
    }
    s_widget_return_full = true;
    ctx->request_return = true;
    return APP_REDRAW_NONE;
}

static app_redraw_t home_city_gesture(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    const int x = event->x0, y = event->y0;
    if (event->type == UI_GESTURE_PRESS) {
        ui_keyboard_press(x, y, UI_SYSTEM_KEYBOARD_TOP, ctx->now_ms);
        return APP_REDRAW_NONE;
    }
    if (event->type != UI_GESTURE_LONG_PRESS) ui_keyboard_release();
    if (event->type == UI_GESTURE_SWIPE_L || event->type == UI_GESTURE_SWIPE_R) {
        const bool page = ui_keyboard_page(event->type == UI_GESTURE_SWIPE_L ? 1 : -1);
        return page ? home_city_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if (event->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (ui_rect_hit(s_city_save_button, x, y)) return home_city_submit(ctx);
    if (home_city_can_retry() && ui_rect_hit(s_city_retry_button, x, y)) return home_city_retry(ctx);
    if (ui_keyboard_field_tap(&s_city_input, s_city_field, 27, false, NULL, x, y)) {
        s_city_failed_choice = (app_weather_location_t){0};
        return home_city_paint(ctx, true);
    }
    if (ui_keyboard_visible()) {
        const ui_keyboard_result_t result = ui_keyboard_tap(x, y, UI_SYSTEM_KEYBOARD_TOP, ctx->now_ms);
        if (result == UI_KEYBOARD_DONE) return home_city_submit(ctx);
        return result == UI_KEYBOARD_CHANGED ? home_city_paint(ctx, false) : APP_REDRAW_NONE;
    }
    unsigned count;
    const app_weather_location_t *places = home_city_visible_places(&count);
    for (unsigned i = 0; i < count; ++i) {
        if (ui_rect_hit(home_city_result_rect(i), x, y)) return home_city_choose(ctx, &places[i]);
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t widget_settings_gesture(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    if (event->type == UI_GESTURE_TAP &&
        (s_widget_menu != HOME_WIDGET_CITIES || !ui_keyboard_visible()) &&
        ui_nav_back_hint_contains(event->x0, event->y0) && ui_nav_back_hint_contains(event->x, event->y))
        return widget_settings_back(ctx, UI_KEY_3);
    if (s_widget_menu == HOME_WIDGET_CITIES) return home_city_gesture(ctx, event);
    if (event->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    const int x = event->x0, y = event->y0;
    s_widget_notice = NULL;
    for (home_layout_t layout = HOME_LAYOUT_SINGLE; layout < HOME_LAYOUT_COUNT; ++layout) {
        if (!ui_rect_hit(home_widget_layout_button(layout), x, y)) continue;
        const app_home_widget_mode_t choice = home_widget_select_layout(s_widget_draft, layout);
        if (choice == s_widget_draft) return APP_REDRAW_NONE;
        s_widget_draft = choice;
        s_widget_refresh = WIDGET_REFRESH_CONTENT;
        return APP_REDRAW_PAGE;
    }
    const bool pair = home_widget_pair(s_widget_draft);
    for (int slot = 0; slot < (pair ? 2 : 1); ++slot) {
        for (home_element_t item = HOME_ELEMENT_COVER; item <= HOME_ELEMENT_WEATHER; ++item) {
            if (!ui_rect_hit(home_widget_element_button(slot, item), x, y)) continue;
            const app_home_widget_mode_t choice = home_widget_choose(s_widget_draft, slot, item);
            if (choice == s_widget_draft) return APP_REDRAW_NONE;
            s_widget_draft = choice;
            s_widget_refresh = WIDGET_REFRESH_CONTENT;
            return APP_REDRAW_PAGE;
        }
    }
    for (home_element_t item = HOME_ELEMENT_CLOCK; item <= HOME_ELEMENT_WEATHER; ++item) {
        if (!home_widget_has(s_widget_draft, item)) continue;
        const int count = home_widget_style_count(item);
        for (int style = 0; style < count; ++style) {
            if (!ui_rect_hit(home_widget_style_button(item, style, count), x, y)) continue;
            if (item == HOME_ELEMENT_CLOCK) {
                if (home_widget_clock_style(s_widget_draft, s_widget_draft_clock) == style) return APP_REDRAW_NONE;
                s_widget_draft = home_widget_choose_clock_style(s_widget_draft, style, &s_widget_draft_clock);
            } else {
                if (home_widget_weather_style() == style) return APP_REDRAW_NONE;
                home_widget_select_weather_style(style);
            }
            s_widget_refresh = WIDGET_REFRESH_CONTENT;
            return APP_REDRAW_PAGE;
        }
    }
    if (ui_rect_hit(s_widget_background, x, y)) {
        s_widget_draft_background = !s_widget_draft_background;
        s_widget_refresh = WIDGET_REFRESH_CONTENT;
    } else if (home_widget_has(s_widget_draft, HOME_ELEMENT_WEATHER) && ui_rect_hit(s_widget_city_button, x, y)) {
        s_city_return_menu = HOME_WIDGET_LAYOUT;
        s_widget_menu = HOME_WIDGET_CITIES;
        s_widget_refresh = WIDGET_REFRESH_PAGE;
        home_city_open();
    } else if (ui_rect_hit(s_widget_apply, x, y)) {
        if (app_settings_set_home_widgets(s_widget_draft, s_widget_draft_background, s_widget_draft_clock,
                                          s_widget_draft_dot_weather))
            return widget_settings_back(ctx, UI_KEY_3);
        s_widget_notice = "保存组件设置失败";
    } else {
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_PAGE;
}

static const app_desc_t s_home_widget_settings = {
    .title = "首页组件", .owns_keys = true,
    .on_enter = widget_settings_enter, .on_exit = widget_settings_exit,
    .on_media_ready = on_media_ready, .on_media_lost = on_media_lost, .on_tick = widget_settings_tick,
    .render = widget_settings_render, .present = widget_settings_present,
    .on_gesture = widget_settings_gesture, .on_key = widget_settings_back,
};

static app_redraw_t open_widget_settings(app_ctx_t *ctx, home_widget_menu_t menu) {
    s_widget_menu = menu;
    s_city_return_menu = HOME_WIDGET_CLOSED;
    s_widget_notice = NULL;
    s_widget_draft = app_settings_home_widget_mode();
    s_widget_draft_background = app_settings_home_widget_background();
    s_widget_draft_clock = app_settings_home_compact_clock();
    s_widget_draft_dot_weather = app_settings_home_dot_weather();
    ctx->request_app = &s_home_widget_settings;
    return APP_REDRAW_NONE;
}

void app_home_request_widgets(app_ctx_t *ctx) {
    (void)open_widget_settings(ctx, HOME_WIDGET_LAYOUT);
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    const int x = event->x0, y = event->y0;
    const app_home_widget_mode_t mode = app_settings_home_widget_mode();
    if (event->type == UI_GESTURE_LONG_PRESS &&
        ui_rect_hit(mode == APP_HOME_WIDGET_COVER && s_book_count ? s_hero : home_widget_region(mode), x, y))
        return open_widget_settings(ctx, HOME_WIDGET_LAYOUT);
    if (event->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (ui_rect_hit(home_continue_rect(), x, y)) return open_book(ctx, 0);
    for (int slot = 0; slot < (home_widget_pair(mode) ? 2 : 1); ++slot) {
        const home_element_t item = s_widget_elements[mode][slot];
        if (item == HOME_ELEMENT_COVER && ui_rect_hit(hero_cover_bounds(mode, slot), x, y)) return open_book(ctx, 0);
        if (item == HOME_ELEMENT_WEATHER && ui_rect_hit(home_widget_card(mode, slot), x, y))
            return open_widget_settings(ctx, HOME_WIDGET_CITIES);
    }
    const EpdRect recent = home_recent_rect();
    const EpdRect covers = home_recent_covers_rect(recent);
    if (ui_rect_hit(covers, x, y) && recent_card_contains(recent, x, y)) {
        for (unsigned i = s_book_count; i > 1; --i) {
            const home_mini_t *slot = &s_mini[i - 2];
            float u, v;
            mini_coordinates(slot, covers.y + covers.height, x, y, &u, &v);
            if (mini_face_distance(u, v) <= HOME_MINI_STROKE) {
                if (app_book_request_open_from_home(s_books[i - 1].path)) {
                    present_recent_lift(ctx, recent, covers, i - 1);
                    ui_nav_request(ctx, 1);
                }
                return APP_REDRAW_NONE;
            }
        }
    }
    return APP_REDRAW_NONE;
}

static bool home_menu_handle(app_ctx_t *ctx) {
    (void)ctx;
    return false;
}

static bool main_page_visible(app_ctx_t *ctx) {
    (void)ctx;
    return true;
}

const app_desc_t app_dashboard = {
    .title = "首页 Home", .detail = "最近阅读",
    .main_page_visible = main_page_visible, .persistent_navigation = true,
    .menu_handle_enabled = home_menu_handle,
    .on_enter = on_enter, .on_exit = home_exit, .on_media_lost = on_media_lost,
    .on_media_ready = on_media_ready, .render = render, .present = present,
    .on_tick = on_tick, .on_gesture = on_gesture,
};
