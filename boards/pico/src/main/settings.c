/*
 * 用户2026-11-11追加：补齐加载提示、贴顶小收藏、封面进度开关、调色板同页入口及进度/升降排序；保留已完成首页与阅读功能。
 * 阅读修订取代旧自动暂停约束：0–10秒±1秒，切换全屏/操作不关闭开关，安全菜单暂缓计时；离书/锁屏/书末保留安全停止。两板原按键页、状态栏避让、控件对齐及黑框提示一并修复。
 * User2026-11-11: complete the remaining shelf previews and retain existing Home/reader work. Auto turns use0–10s steps, keep enabled across fullscreen/manual input, defer in menus and stop at lifecycle/end boundaries. Restore native board-specific key pages, aligned controls, protected touch headers and black notice outlines.
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * NVS 读写。打开失败就用深睡默认值，不擦除整个分区。
 *
 * 用户修订：底部上滑是固定工具栏入口，短按和长按可自由设置；启动与恢复不再强制改成工具栏，提交失败仍保留原映射。
 * User revision: bottom-edge swipes provide a permanent toolbar entry, freeing all short/hold mappings. Boot/restore no longer force a toolbar key; failed commits retain previous mappings.
 * 用户修订：三键短按映射单独持久化；备份v11追加长按映射，旧备份缺少长按映射时恢复返回首页。
 * User revision: persist short key mappings; backup v11 adds a checked hold action; older backups without a hold mapping default to home. Five reading stroke levels are sealed in backup v13.
 * 用户修订：首行缩进微调-20..20px单独持久化，备份v12追加校验块；旧备份恢复0，不更改密码凭据。
 * User revision: persist a -20..20px indent adjustment; v12 adds a checked block, legacy backups default to zero and leave PIN credentials intact.
 * NVS load/store. A failed open keeps the deep-sleep default; the
 * partition is not erased.
 */

#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "settings.h"
#include "book_lock_bookmark.h"
#include "setup_state.h"
#include "kiiko_board_config.h"
#define READER_TURN_EFFECT_MAX KIIKO_BOARD_READER_TURN_EFFECT_MAX
#include "book/book_font_size.h"

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "read_pico_sd.h"
#include "read_pico_transfer.h"
#include "book/book_history_backup.h"
#include "book/book_progress.h"

#define TAG "settings"
#define NVS_NS KIIKO_BOARD_SETTINGS_NAMESPACE
#include "settings_reader_controls.inc"
#include "settings_shelf_followup.inc"
#define NVS_KEY_SLEEP "sleep"
#define NVS_KEY_SHUTDOWN_MODE "shutdown"
#define NVS_KEY_WAKE_PRESSES "wake_press"
#define NVS_KEY_PIN_GRACE "pin_grace"
#define NVS_KEY_PIN_LOCK_AT "pin_lck_at"
#define NVS_KEY_HOME_FULL "home_full"
#define NVS_KEY_CLOCK_12H "clk12"
#define NVS_KEY_NAV_STYLE "nav_style"
#define NVS_KEY_HOME_COMPONENT "home_widget"
#define NVS_KEY_SOUND_FEEDBACK "sound_feedback"
#define NVS_KEY_BATTERY_PERCENT "battery_percent"
#define NVS_KEY_NIGHT_MODE "night_mode"
#define NVS_KEY_NIGHT_HOURS "night_hours"
#define NVS_KEY_HOME_WIDGET_MODE "home_wg_v2"
#define NVS_KEY_HOME_WEATHER_CITY "home_w_city"
#define NVS_KEY_HOME_WEATHER_LOCATION "home_w_loc"
#define NVS_KEY_HOME_WEATHER_STATE "home_w_v2"
#define NVS_KEY_HOME_GOAL "home_goal"
#define NVS_KEY_MAIN_REFRESH "main_mode"
#define NVS_KEY_AUTO_LOCK "idle_lock"
#define NVS_KEY_DEVICE_NAME "dev_name"
#define NVS_KEY_AVATAR "dev_avatar"
#define NVS_KEY_STATUS_SIGNATURE "status_sig"
#define NVS_KEY_FONT "font"
#define NVS_KEY_SYS_FONT "sys_font"
#define NVS_KEY_SYS_SIZE "sys_size"
#define NVS_KEY_SYS_CONTRAST "sys_contrast"
#define NVS_KEY_LOCK_STYLE "lock_ui"
#define NVS_KEY_READER_LOCK_STYLE "rd_lock_ui"
#define NVS_KEY_WALLPAPER "wallpaper"
#define NVS_KEY_BOOKMARK "lock_png"
#define NVS_KEY_WAKE "lwake"
#define NVS_KEY_BOOT "lboot"
#define NVS_KEY_PICKUP "pickup"
#define NVS_KEY_BOOK_PX "bk_px"
#define NVS_KEY_BOOK_WEIGHT "bk_weight"
#define NVS_KEY_BOOK_WEIGHT_FINE "bk_wfine"
#define NVS_KEY_BOOK_AA "bk_aa"
#define NVS_KEY_BOOK_BACKGROUND "bk_bg"
#define NVS_KEY_READER_FULL "rd_gc16"
#define NVS_KEY_READER_CLEAN "rd_clean"
#define NVS_KEY_FULL_OFF_MIGRATION "gc16off"
#define NVS_KEY_READER_TURN "rd_turn"
#define NVS_KEY_POWER_TURN "rd_power"
#define NVS_KEY_IMMERSIVE "rd_immersive"
#define NVS_KEY_DEFAULT_FULLSCREEN "rd_full_start"
#define NVS_KEY_EQUAL_MARGINS "rd_equal"
#define NVS_KEY_HIDE_IMAGES "rd_no_image"
#define NVS_KEY_HOLD_REFRESH "rd_hold_full"
#define NVS_KEY_HOLD_ACTION "rd_key_hold"
#define NVS_KEY_READER_KEYS_V2 "rd_keys_v2"
#define NVS_KEY_VERTICAL_TURN "rd_vertical"
#define NVS_KEY_BLE_TURNER "ble_turn"
#define NVS_KEY_BLE_REVERSE "ble_reverse"
#define NVS_KEY_SHELF_RECENT "shelf_recent"
#define NVS_KEY_BOOK_LINE "bk_line"
#define NVS_KEY_BOOK_LINE_FULL "bk_line_full"
#define NVS_KEY_BOOK_PARA_FULL "bk_para_full"
#define NVS_KEY_BOOK_PARA "bk_para"
#define NVS_KEY_BOOK_MARGIN "bk_margin"
#define NVS_KEY_BOOK_MARGIN_Y "bk_margin_y"
#define NVS_KEY_BOOK_EDGES "bk_edges"
#define NVS_KEY_BOOK_TRACK "bk_track"
#define NVS_KEY_BOOK_INDENT "bk_indent"
#define NVS_KEY_BOOK_INDENT_ADJUST "bk_indent_adj"
#define NVS_KEY_BOOK_RULE "bk_rule"
#define NVS_KEY_BOOK_RULE_OFFSET "bk_rule_y"
#define NVS_KEY_BOOK_RULE_FULL "bk_rule_full"
#define NVS_KEY_SHELF_STYLE "shelf_ui"
#define NVS_KEY_SHELF_V22 "shelf_v22"
#define NVS_KEY_BOOKS_DIR "books_dir"
#define NVS_KEY_FONTS_DIR "fonts_dir"
#define NVS_KEY_BOOK_FONTS "bk_fonts"
#define NVS_KEY_BOOK_VERTICAL "bk_vert"
#define FONT_PATH_MAX 160
#define MEDIA_DIR_MAX 96

static app_sleep_mode_t s_sleep = APP_SLEEP_DEEP;
static bool s_staged_shutdown;
#if KIIKO_BOARD_METALIO47
static bool s_deep_sleep_now;
#define NVS_KEY_FAST_CHARGE "fast_chg"
#define NVS_KEY_LOW_GHOST "lowghost"
static bool s_fast_charge = true, s_low_ghost;
static app_ai_action_t s_ai_short;
#endif
static uint8_t s_wake_presses = 1;
static uint8_t s_pin_grace_code_v;  // 0-4 档位码，NVS 存码不存分钟 / 0-4 step code, NVS stores the code not minutes
static uint32_t s_pin_locked_at;    // 最近一次带密码锁屏的 unix 秒 / last PIN-enabled lock, unix seconds
static bool s_home_full_refresh = true;
static bool s_clock_12h;
static app_nav_style_t s_nav_style = APP_NAV_ROUNDED;
static app_home_component_t s_home_component = APP_HOME_MOON;
enum {
    HOME_WIDGET_BACKGROUND = 0x80,
    HOME_WIDGET_ROUND_CLOCK = 0x40,
    HOME_WIDGET_DOT_CLOCK = 0x20,
    HOME_WIDGET_DOT_WEATHER = 0x10,
    HOME_WIDGET_MODE_MASK = 0x0f,
};
_Static_assert(APP_HOME_WIDGET_MODE_COUNT <= HOME_WIDGET_MODE_MASK + 1, "home widget mode overlaps option flags");
static uint8_t s_home_widget_options;
static bool s_sound_feedback, s_battery_percent, s_night_mode;
static app_night_mode_t s_night_preference;
enum { NIGHT_MINUTES_PER_DAY = 1440, NIGHT_DEFAULT_DAY = 360, NIGHT_DEFAULT_NIGHT = 1080 };
static unsigned s_night_day_start, s_night_night_start;
static int64_t s_night_utc_minute;
typedef struct {
    app_weather_location_t active;
    app_weather_location_t recent[APP_WEATHER_RECENT_LIMIT];
    uint8_t count;
} home_weather_settings_t;
static home_weather_settings_t s_home_weather;
static uint32_t s_home_weather_revision;
static const app_weather_location_t s_legacy_weather_cities[] = {
    { .province = "北京", .city = "北京" }, { .province = "上海", .city = "上海" },
    { .province = "浙江", .city = "杭州" }, { .province = "广东", .city = "广州" },
    { .province = "广东", .city = "深圳" }, { .province = "江苏", .city = "南京" },
    { .province = "四川", .city = "成都" }, { .province = "重庆", .city = "重庆" },
    { .province = "湖北", .city = "武汉" }, { .province = "陕西", .city = "西安" },
    { .province = "江苏", .city = "苏州" }, { .province = "福建", .city = "厦门" },
};
static bool weather_location_valid(const app_weather_location_t *location) {
    // 省、区都为空时，同一条记录保存待识别的输入。/ An empty province and county mark a saved unresolved query.
    return location && location->city[0] && (location->province[0] || !location->county[0]) &&
        memchr(location->province, 0, sizeof(location->province)) &&
        memchr(location->city, 0, sizeof(location->city)) &&
        memchr(location->county, 0, sizeof(location->county));
}

static bool weather_location_equal(const app_weather_location_t *a, const app_weather_location_t *b) {
    return !strcmp(a->province, b->province) && !strcmp(a->city, b->city) && !strcmp(a->county, b->county);
}

static bool weather_settings_valid(const home_weather_settings_t *weather) {
    if (weather->count > APP_WEATHER_RECENT_LIMIT || !weather_location_valid(&weather->active)) return false;
    for (unsigned i = 0; i < weather->count; ++i)
        if (!weather->recent[i].province[0] || !weather_location_valid(&weather->recent[i])) return false;
    return true;
}

static void home_weather_load(nvs_handle_t h) {
    size_t size = sizeof(s_home_weather);
    if (nvs_get_blob(h, NVS_KEY_HOME_WEATHER_STATE, &s_home_weather, &size) != ESP_OK ||
        size != sizeof(s_home_weather) || !weather_settings_valid(&s_home_weather)) {
        s_home_weather = (home_weather_settings_t){0};
        size = sizeof(s_home_weather.active);
        if (nvs_get_blob(h, NVS_KEY_HOME_WEATHER_LOCATION, &s_home_weather.active, &size) != ESP_OK ||
            size != sizeof(s_home_weather.active) || !weather_location_valid(&s_home_weather.active)) {
            s_home_weather.active = (app_weather_location_t){0};
            uint8_t legacy_city = 0;
            if (nvs_get_u8(h, NVS_KEY_HOME_WEATHER_CITY, &legacy_city) == ESP_OK &&
                legacy_city > 0 && legacy_city <= sizeof(s_legacy_weather_cities) / sizeof(s_legacy_weather_cities[0]))
                s_home_weather.active = s_legacy_weather_cities[legacy_city - 1];
        }
        if (s_home_weather.active.province[0]) {
            s_home_weather.recent[0] = s_home_weather.active;
            s_home_weather.count = 1;
        }
    }
    if (s_home_weather.active.city[0]) s_home_weather_revision = 1;
}
static uint8_t s_home_goal_minutes = 30;
static app_main_refresh_mode_t s_main_refresh;
static char s_device_name[64] = "kiikoread";
static char s_avatar[288];
static char s_status_signature[96];
static char s_font[FONT_PATH_MAX];
static char s_system_font[FONT_PATH_MAX];
static uint8_t s_system_size = 120;

typedef struct {
    uint8_t source;
    char wallpaper[288];
} lock_art_setting_t;

// Retain the NVS layout from the fixed-cover firmware for upgrades and downgrades.
typedef struct {
    lock_art_setting_t setting;
    char legacy_book_path[288];
} lock_art_record_t;
static lock_art_setting_t s_lock_art[2];
static const char *const s_lock_art_keys[] = {"lck_press", "lck_rings"};

static bool valid_lock_style(uint8_t style) {
    return style <= APP_LOCK_COLLAGE || style == APP_LOCK_PRESS || style == APP_LOCK_RINGS;
}

static bool valid_lock_art_path(const char *path) {
    return path && !strncmp(path, "/sdcard/", 8) && path[8] && !strstr(path, "/../");
}

static void load_lock_art(nvs_handle_t h) {
    for (unsigned i = 0; i < sizeof(s_lock_art) / sizeof(*s_lock_art); ++i) {
        lock_art_record_t record;
        size_t size = sizeof(record);
        if (nvs_get_blob(h, s_lock_art_keys[i], &record, &size) != ESP_OK || size != sizeof(record) ||
            record.setting.source > APP_LOCK_ART_BOOK) {
            s_lock_art[i] = (lock_art_setting_t){0};
            continue;
        }
        lock_art_setting_t *entry = &record.setting;
        if (!memchr(entry->wallpaper, 0, sizeof(entry->wallpaper)) || !valid_lock_art_path(entry->wallpaper))
            entry->wallpaper[0] = 0;
        s_lock_art[i] = *entry;
    }
}

static uint8_t s_lock_style, s_reader_lock_style;
static char s_wallpaper[288];
static char s_bookmark[288];
static uint8_t s_last_wake;
static uint8_t s_last_boot;
static bool s_pickup_wake;
static uint8_t s_book_px = 48;
static uint8_t s_book_weight = 2;
static int8_t s_book_weight_fine;
static bool s_book_antialias = true;
static bool reader_background_path_valid(const char *path) {
    return path && (!*path ||
           (!strncmp(path, "/sdcard/pictures/", 17) && !strstr(path, "/../")));
}
static char s_book_background[288];
static uint8_t s_reader_full_pages = 15;
static bool s_reader_soft_cleanup = true;
static uint8_t s_reader_turn_effect;
static int s_book_line = 130;
static int s_book_para = 50;
static uint8_t s_book_margin = 24;
static uint8_t s_book_margin_y;
static uint32_t s_book_edges = 0x1818;

static bool reader_edges_valid(uint32_t edges) {
    for (unsigned side = 0; side < 4; ++side)
        if (reader_edge(edges, side) > reader_edge_limit(side)) return false;
    return true;
}
static uint8_t edge_pair_projection(uint32_t edges, unsigned side) {
    unsigned half = (reader_edge(edges, side) + reader_edge(edges, side + 1)) / 2;
    return half > 48 ? 48 : (uint8_t)half;
}
static bool s_reader_power_turn;
static bool s_reader_immersive = true;
static bool s_reader_default_fullscreen = true;
static bool s_reader_equal_margins;
static bool s_reader_hide_images;
static bool s_reader_hold_refresh;
static const char *s_reader_key_names[] = {"rd_key_l", "rd_key_m", "rd_key_r"};
static uint8_t s_reader_hold_action = APP_READER_KEY_HOME;
static uint8_t s_reader_keys[3] = {APP_READER_KEY_PREV, APP_READER_KEY_TOOLS, APP_READER_KEY_NEXT};
static bool s_reader_vertical_turn;
static bool s_ble_turner, s_ble_reverse;
static bool s_shelf_recent_sort;
static uint8_t s_shelf_order;
// 书内自带字体默认开启：多数带字体的书排版就是靠它才对得上版。
// Embedded book faces are on by default: most books that ship a face only typeset correctly
// with it.
static bool s_book_fonts = true;
// 竖排默认关：只有台湾、日本等竖排读者会主动打开，横排排版不受影响。
// Vertical setting defaults off: only readers who want it turn it on, and horizontal type is
// untouched.
static bool s_book_vertical;
static uint8_t s_book_tracking = -APP_BOOK_TRACK_MIN, s_book_reading_line, s_book_rule_offset = 4;
static bool s_book_rule_full;
#include "settings_reading_line.inc"
static uint8_t s_book_indent = 2;
static uint8_t s_book_indent_adjust = 20;
static uint8_t s_auto_lock_minutes;
static uint8_t s_shelf_style = 6;
static char s_books_dir[MEDIA_DIR_MAX] = "/sdcard/books";
static char s_fonts_dir[MEDIA_DIR_MAX] = "/sdcard/fonts";
static void nvs_put_u8(const char* key, uint8_t value);
static void nvs_put_u32(const char* key, uint32_t value);
static void book_layout_presets_load(nvs_handle_t h);

static bool valid_media_dir(const char* path) {
    if (!path || strncmp(path, "/sdcard/", 8) || !path[8] ||
        strlen(path) >= MEDIA_DIR_MAX || path[strlen(path) - 1] == '/') return false;
    const char *segment = path + 8;
    for (const unsigned char *p = (const unsigned char *)segment; *p; ++p) {
        if (*p < 32 || *p == 127 || *p == '\\' || *p == ':') return false;
        if (*p == '/' && (p == (const unsigned char *)segment || p[-1] == '/')) return false;
    }
    for (const char *p = segment; *p;) {
        const char *end = strchr(p, '/');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if ((n == 1 && p[0] == '.') || (n == 2 && p[0] == '.' && p[1] == '.')) return false;
        if (!end) break;
        p = end + 1;
    }
    return true;
}

static bool set_media_dir(char *dst, const char *key, const char *path) {
    if (!valid_media_dir(path)) return false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_str(h, key, path);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    strlcpy(dst, path, MEDIA_DIR_MAX);
    return true;
}

static uint8_t valid_book_px(uint8_t px) {
    return px >= BOOK_READER_PX_MIN && px <= BOOK_READER_PX_MAX ? px : 48;
}

// 一次性全刷迁移只在标记确实缺失时执行，写入失败留待下次重试。
// Run the one-time refresh migration only for a missing marker; failed writes remain retryable.
static void migrate_reader_full_off(nvs_handle_t read) {
    uint8_t migrated = 0;
    if (nvs_get_u8(read, NVS_KEY_FULL_OFF_MIGRATION, &migrated) != ESP_ERR_NVS_NOT_FOUND) return;
    s_reader_full_pages = 0;
    nvs_handle_t write;
    if (nvs_open(NVS_NS, NVS_READWRITE, &write) != ESP_OK) return;
    esp_err_t err = nvs_set_u8(write, NVS_KEY_READER_FULL, 0);
    if (err == ESP_OK) err = nvs_set_u8(write, NVS_KEY_FULL_OFF_MIGRATION, 1);
    if (err == ESP_OK) err = nvs_commit(write);
    nvs_close(write);
}

static esp_err_t home_preference_save(const char *key, uint8_t value);

void app_settings_init(void) {
    s_sound_feedback = true;
    s_battery_percent = false;
    s_night_mode = false;
    s_night_preference = APP_NIGHT_OFF;
    s_night_day_start = NIGHT_DEFAULT_DAY;
    s_night_night_start = NIGHT_DEFAULT_NIGHT;
    s_night_utc_minute = -1;
    s_home_widget_options = APP_HOME_WIDGET_CLOCK | HOME_WIDGET_BACKGROUND | HOME_WIDGET_DOT_CLOCK;
    s_reader_immersive = s_reader_default_fullscreen = true;
    s_reader_soft_cleanup = true;
    s_staged_shutdown = true;
#if KIIKO_BOARD_METALIO47
    s_deep_sleep_now = false;
#endif
    s_lock_style = s_reader_lock_style = APP_LOCK_TICKET;
    memset(s_lock_art, 0, sizeof(s_lock_art));
    s_home_weather = (home_weather_settings_t){0};
    s_home_weather_revision = 0;
    s_reader_controls_loaded=false;s_shelf_badges=true;
    s_book_heading_style = BOOK_HEADING_DEFAULT_STYLE;
    s_book_heading_align = BOOK_HEADING_DEFAULT_ALIGN;
    s_book_heading_size = APP_BOOK_HEADING_SIZE_DEFAULT;
    // 缺省与读取失败采用新默认，随后仅由有效的已保存选择覆盖。
    // Use current defaults on missing/failed reads, then apply valid saved preferences.
    s_home_full_refresh = true;
    s_home_component = APP_HOME_MOON;
    s_shelf_style = 6;
    s_nav_style = APP_NAV_ROUNDED;
    esp_err_t err = nvs_flash_init();
    // 设置分区异常时保留原数据供恢复，绝不因空间不足自动擦除用户资料。
    // Preserve settings on NVS errors; a full partition must never silently erase profile data.
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs init %s, use deep sleep", esp_err_to_name(err));
        return;
    }

#ifdef ESP_PLATFORM
    (void)app_settings_restore_recover();
#endif
    app_setup_init();
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t raw = APP_SLEEP_DEEP;
    if (nvs_get_u8(h, NVS_KEY_SLEEP, &raw) == ESP_OK && raw <= APP_SLEEP_OFF) {
        s_sleep = (app_sleep_mode_t)raw;
    }
    raw = 0;
    if (nvs_get_u8(h, NVS_KEY_SHUTDOWN_MODE, &raw) == ESP_OK) {
#if KIIKO_BOARD_METALIO47
        s_deep_sleep_now = raw == 3;
        if (raw == 2) s_sleep = APP_SLEEP_LIGHT;
        s_staged_shutdown = raw == 1 || raw == 2;
#else
        s_staged_shutdown = raw == 1;
#endif
    }
#if KIIKO_BOARD_METALIO47
    s_fast_charge = nvs_get_u8(h, NVS_KEY_FAST_CHARGE, &raw) != ESP_OK || raw != 0;
    s_low_ghost = nvs_get_u8(h, NVS_KEY_LOW_GHOST, &raw) == ESP_OK && raw != 0;
    s_ai_short = nvs_get_u8(h, "ai_short", &raw) == ESP_OK && raw < APP_AI_ACTION_COUNT ? raw : APP_AI_NONE;
#endif
    raw = 1;
    if (nvs_get_u8(h, NVS_KEY_WAKE_PRESSES, &raw) != ESP_OK || (raw != 1 && raw != 2)) raw = 1;
    s_wake_presses = raw;
    raw = 0;
    s_pin_grace_code_v = 0;
    if (nvs_get_u8(h, NVS_KEY_PIN_GRACE, &raw) == ESP_OK && raw <= 4) s_pin_grace_code_v = raw;
    s_pin_locked_at = 0;
    {
        uint32_t locked_at = 0;
        if (nvs_get_u32(h, NVS_KEY_PIN_LOCK_AT, &locked_at) == ESP_OK) s_pin_locked_at = locked_at;
    }
    raw = 1;
    if (nvs_get_u8(h, NVS_KEY_HOME_FULL, &raw) == ESP_OK && raw <= 1) s_home_full_refresh = raw == 1;
    raw = 0;
    if (nvs_get_u8(h, NVS_KEY_CLOCK_12H, &raw) == ESP_OK) s_clock_12h = raw != 0;
    raw = 0;
    if (nvs_get_u8(h, NVS_KEY_NAV_STYLE, &raw) == ESP_OK && raw < APP_NAV_STYLE_COUNT) s_nav_style = (app_nav_style_t)raw;
    raw = 0;
    s_home_component = nvs_get_u8(h, NVS_KEY_HOME_COMPONENT, &raw) == ESP_OK && raw < APP_HOME_COMPONENT_COUNT
        ? (raw == 3 ? APP_HOME_CLOCK : (app_home_component_t)raw) : APP_HOME_MOON;
    if (s_home_component == APP_HOME_FOLDER) s_home_widget_options = APP_HOME_WIDGET_COVER;
    if (nvs_get_u8(h, NVS_KEY_SOUND_FEEDBACK, &raw) == ESP_OK && raw <= 1) s_sound_feedback = raw == 1;
    if (nvs_get_u8(h, NVS_KEY_BATTERY_PERCENT, &raw) == ESP_OK) s_battery_percent = raw == 1;
    bool clear_night = false;
    if (nvs_get_u8(h, NVS_KEY_NIGHT_MODE, &raw) == ESP_OK && raw <= APP_NIGHT_AUTO) {
#if KIIKO_S31_SINGLE_READER
        s_night_preference = APP_NIGHT_OFF;
        s_night_mode = false;
        if (raw != APP_NIGHT_OFF) clear_night = true;
#else
        s_night_preference = (app_night_mode_t)raw;
        s_night_mode = raw == APP_NIGHT_ON;
#endif
    }
    uint32_t night_hours;
    if (nvs_get_u32(h, NVS_KEY_NIGHT_HOURS, &night_hours) == ESP_OK) {
        const unsigned day = night_hours & 0xffffu, night = night_hours >> 16;
        if (day < NIGHT_MINUTES_PER_DAY && night < NIGHT_MINUTES_PER_DAY && day != night) {
            s_night_day_start = day;
            s_night_night_start = night;
        }
    }
    if (nvs_get_u8(h, NVS_KEY_HOME_WIDGET_MODE, &raw) == ESP_OK &&
        (raw & HOME_WIDGET_MODE_MASK) < APP_HOME_WIDGET_MODE_COUNT)
        s_home_widget_options = raw;
    home_weather_load(h);
    raw = 30;
    s_home_goal_minutes = nvs_get_u8(h, NVS_KEY_HOME_GOAL, &raw) == ESP_OK && raw >= 5 && raw <= 180 && raw % 5 == 0 ? raw : 30;
    raw = 0;
    s_main_refresh = nvs_get_u8(h, NVS_KEY_MAIN_REFRESH, &raw) == ESP_OK && raw == APP_MAIN_REFRESH_WATER
        ? APP_MAIN_REFRESH_WATER : APP_MAIN_REFRESH_NORMAL;
    raw = 0;

    raw = 0;
    if (nvs_get_u8(h, NVS_KEY_AUTO_LOCK, &raw) == ESP_OK && (raw == 1 || raw == 5 || raw == 10)) s_auto_lock_minutes = raw;
    size_t value_len = sizeof(s_device_name);
    if (nvs_get_str(h, NVS_KEY_DEVICE_NAME, s_device_name, &value_len) != ESP_OK || !s_device_name[0])
        strlcpy(s_device_name, "kiikoread", sizeof(s_device_name));
    // 仅迁移旧默认名字，保留用户填写的姓名。/ Migrate only the old default, preserving custom names.
    if (!strcmp(s_device_name, "Pico")) strlcpy(s_device_name, "kiikoread", sizeof(s_device_name));
    value_len = sizeof(s_avatar);
    if (nvs_get_str(h, NVS_KEY_AVATAR, s_avatar, &value_len) != ESP_OK ||
        (s_avatar[0] && strncmp(s_avatar, "/sdcard/", 8))) s_avatar[0] = 0;
    value_len = sizeof(s_status_signature);
    if (nvs_get_str(h, NVS_KEY_STATUS_SIGNATURE, s_status_signature, &value_len) != ESP_OK)
        s_status_signature[0] = 0;
    size_t dir_len=sizeof(s_books_dir);
    if(nvs_get_str(h,NVS_KEY_BOOKS_DIR,s_books_dir,&dir_len)!=ESP_OK||!valid_media_dir(s_books_dir))
        strlcpy(s_books_dir,"/sdcard/books",sizeof(s_books_dir));
    dir_len=sizeof(s_fonts_dir);
    if(nvs_get_str(h,NVS_KEY_FONTS_DIR,s_fonts_dir,&dir_len)!=ESP_OK||!valid_media_dir(s_fonts_dir))
        strlcpy(s_fonts_dir,"/sdcard/fonts",sizeof(s_fonts_dir));
    size_t font_len = sizeof(s_font);
    if (nvs_get_str(h, NVS_KEY_FONT, s_font, &font_len) != ESP_OK) {
        s_font[0] = '\0';
    }
    font_len = sizeof(s_system_font);
    if (nvs_get_str(h, NVS_KEY_SYS_FONT, s_system_font, &font_len) != ESP_OK)
        s_system_font[0] = 0;
    uint8_t system_size = 120;
    if (nvs_get_u8(h, NVS_KEY_SYS_SIZE, &system_size) == ESP_OK &&
        system_size >= 100 && system_size <= 200 && system_size % 10 == 0)
        s_system_size = system_size;
    uint8_t lock_style = 0;
    if (nvs_get_u8(h, NVS_KEY_LOCK_STYLE, &lock_style) == ESP_OK) {
        if (valid_lock_style(lock_style)) s_lock_style = lock_style;
        else if (lock_style == APP_LOCK_PNG_COVER) s_reader_lock_style = APP_LOCK_PNG_COVER;
    }
    if (nvs_get_u8(h, NVS_KEY_READER_LOCK_STYLE, &lock_style) == ESP_OK &&
        (lock_style == APP_LOCK_TICKET || lock_style == APP_LOCK_PNG_COVER))
        s_reader_lock_style = lock_style;
    load_lock_art(h);
    size_t wallpaper_len = sizeof(s_wallpaper);
    if (nvs_get_str(h, NVS_KEY_WALLPAPER, s_wallpaper, &wallpaper_len) != ESP_OK ||
        strncmp(s_wallpaper, "/sdcard/", 8)) s_wallpaper[0] = 0;
    size_t bookmark_len = sizeof(s_bookmark);
    if (nvs_get_str(h,NVS_KEY_BOOKMARK,s_bookmark,&bookmark_len)!=ESP_OK || strncmp(s_bookmark,"/sdcard/",8)) s_bookmark[0]=0;
    uint8_t wake = 0;
    if (nvs_get_u8(h, NVS_KEY_WAKE, &wake) == ESP_OK) s_last_wake = wake;
    uint8_t boot = 0;
    if (nvs_get_u8(h, NVS_KEY_BOOT, &boot) == ESP_OK) s_last_boot = boot;
    uint8_t pickup = 0;
    if (nvs_get_u8(h, NVS_KEY_PICKUP, &pickup) == ESP_OK) s_pickup_wake = pickup != 0;
    uint8_t weight = 2;
    s_book_weight = nvs_get_u8(h, NVS_KEY_BOOK_WEIGHT, &weight) == ESP_OK && weight <= 4 ? weight : 2;
    s_book_weight_fine = ((int)s_book_weight-2)*APP_BOOK_WEIGHT_SUBSTEPS;
    uint8_t fine = 32;
    if(nvs_get_u8(h,NVS_KEY_BOOK_WEIGHT_FINE,&fine)==ESP_OK && fine<=64)
        s_book_weight_fine=(int)fine-APP_BOOK_WEIGHT_FINE_MAX;
    uint8_t antialias = 1;
    s_book_antialias = nvs_get_u8(h, NVS_KEY_BOOK_AA, &antialias) != ESP_OK || antialias != 0;
    uint8_t book_px = 48;
    if (nvs_get_u8(h, NVS_KEY_BOOK_PX, &book_px) == ESP_OK) s_book_px = valid_book_px(book_px >= 18 && book_px < BOOK_READER_PX_MIN ? BOOK_READER_PX_MIN : book_px);
    size_t background_len = sizeof(s_book_background);
    if (nvs_get_str(h, NVS_KEY_BOOK_BACKGROUND, s_book_background, &background_len) != ESP_OK ||
        !reader_background_path_valid(s_book_background)) s_book_background[0] = 0;
    uint8_t reader_full_pages = 15;
    if (nvs_get_u8(h, NVS_KEY_READER_FULL, &reader_full_pages) == ESP_OK &&
        (reader_full_pages == 0 || reader_full_pages == 5 || reader_full_pages == 10 ||
         reader_full_pages == 15 || reader_full_pages == 30))
        s_reader_full_pages = reader_full_pages;
    migrate_reader_full_off(h);
    uint8_t reader_soft_clean = 1;
    s_reader_soft_cleanup = nvs_get_u8(h, NVS_KEY_READER_CLEAN, &reader_soft_clean) != ESP_OK || reader_soft_clean != 0;
    uint8_t reader_turn_effect = 0;
    s_reader_turn_effect = nvs_get_u8(h, NVS_KEY_READER_TURN, &reader_turn_effect) == ESP_OK &&
        reader_turn_effect <= READER_TURN_EFFECT_MAX ? reader_turn_effect : 0;
    uint8_t power_turn = 0;
    if (nvs_get_u8(h, NVS_KEY_POWER_TURN, &power_turn) == ESP_OK) s_reader_power_turn = power_turn == 1;
    uint8_t immersive = 0;
    if (nvs_get_u8(h, NVS_KEY_IMMERSIVE, &immersive) == ESP_OK) s_reader_immersive = immersive == 1;
    uint8_t default_fullscreen=0;
    if (nvs_get_u8(h, NVS_KEY_DEFAULT_FULLSCREEN, &default_fullscreen) == ESP_OK)
        s_reader_default_fullscreen = default_fullscreen == 1;
    uint8_t equal_margins=0;
    s_reader_equal_margins=nvs_get_u8(h,NVS_KEY_EQUAL_MARGINS,&equal_margins)==ESP_OK&&equal_margins==1;
    uint8_t hold_refresh = 0;
    if (nvs_get_u8(h, NVS_KEY_HOLD_REFRESH, &hold_refresh) == ESP_OK) s_reader_hold_refresh = hold_refresh == 1;
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t value;
        if (nvs_get_u8(h, s_reader_key_names[i], &value) == ESP_OK && value < APP_READER_KEY_COUNT)
            s_reader_keys[i] = value;
    }
    uint8_t hold_action = APP_READER_KEY_HOME;
    s_reader_hold_action = nvs_get_u8(h, NVS_KEY_HOLD_ACTION, &hold_action) == ESP_OK && hold_action < APP_READER_KEY_COUNT
        ? hold_action : APP_READER_KEY_HOME;
    uint8_t keys_v2 = 0;
    bool migrate_reader_defaults = nvs_get_u8(h, NVS_KEY_READER_KEYS_V2, &keys_v2) != ESP_OK || keys_v2 != 1;
    bool old_default_hold = migrate_reader_defaults && s_reader_hold_action == APP_READER_KEY_REFRESH &&
        s_reader_keys[0] == APP_READER_KEY_PREV && s_reader_keys[1] == APP_READER_KEY_TOOLS &&
        s_reader_keys[2] == APP_READER_KEY_NEXT;
    uint8_t vertical_turn = 0;
    if (nvs_get_u8(h, NVS_KEY_VERTICAL_TURN, &vertical_turn) == ESP_OK) s_reader_vertical_turn = vertical_turn == 1;
    uint8_t hide_images = 0, recent_sort = 0, ble_turner = 0, book_fonts = 1, book_vertical = 0;
    if (nvs_get_u8(h, NVS_KEY_HIDE_IMAGES, &hide_images) == ESP_OK) s_reader_hide_images = hide_images == 1;
    if (nvs_get_u8(h, NVS_KEY_BLE_TURNER, &ble_turner) == ESP_OK) s_ble_turner = ble_turner == 1;
    uint8_t ble_reverse;
    s_ble_reverse = nvs_get_u8(h, NVS_KEY_BLE_REVERSE, &ble_reverse) == ESP_OK && ble_reverse == 1;
    s_shelf_order = 0;
    if (nvs_get_u8(h, NVS_KEY_SHELF_RECENT, &recent_sort) == ESP_OK) s_shelf_order = recent_sort < 8 ? recent_sort : 0;
    s_shelf_recent_sort = s_shelf_order == 1 || s_shelf_order == 3;
    uint8_t badges=1;if(nvs_get_u8(h,"shelf_badges",&badges)==ESP_OK&&badges<=1)s_shelf_badges=badges;
    if (nvs_get_u8(h, NVS_KEY_BOOK_FONTS, &book_fonts) == ESP_OK) s_book_fonts = book_fonts == 1;
    if (nvs_get_u8(h, NVS_KEY_BOOK_VERTICAL, &book_vertical) == ESP_OK) s_book_vertical = book_vertical == 1;
    s_book_tracking = -APP_BOOK_TRACK_MIN;
    uint8_t tracking = 2, reading_line = 0, rule_offset = 4, indent = 2, indent_adjust = 20;
    if (nvs_get_u8(h, NVS_KEY_BOOK_TRACK, &tracking) == ESP_OK) {
        if(tracking<=4)s_book_tracking=(uint8_t)((int)tracking*2-4-APP_BOOK_TRACK_MIN);
        else if(tracking>=128 && tracking<=148) {
            int px=(int)tracking-128-4;
            if(px>APP_BOOK_TRACK_MAX)px=APP_BOOK_TRACK_MAX;
            s_book_tracking=(uint8_t)(px-APP_BOOK_TRACK_MIN);
        } else if(tracking>=192 && tracking<192+APP_BOOK_TRACK_COUNT)s_book_tracking=tracking-192;
    }
    if (nvs_get_u8(h, NVS_KEY_BOOK_RULE, &reading_line) == ESP_OK && reading_line <= 2)
        s_book_reading_line = reading_line;
    book_heading_style_load(h);
    book_layout_presets_load(h);
    uint8_t rule_full = 0;
    s_book_rule_full = nvs_get_u8(h, NVS_KEY_BOOK_RULE_FULL, &rule_full) == ESP_OK && rule_full == 1;
    if (nvs_get_u8(h, NVS_KEY_BOOK_RULE_OFFSET, &rule_offset) == ESP_OK && rule_offset <= 8)
        s_book_rule_offset = rule_offset;
    book_rule_saved_load(h);
    if (nvs_get_u8(h, NVS_KEY_BOOK_INDENT, &indent) == ESP_OK && indent <= 3)
        s_book_indent = indent;
    s_book_indent_adjust = nvs_get_u8(h, NVS_KEY_BOOK_INDENT_ADJUST, &indent_adjust) == ESP_OK && indent_adjust <= 200
        ? indent_adjust : 20;
    uint8_t line = 130, para = 50, margin = 24;
    if (nvs_get_u8(h, NVS_KEY_BOOK_LINE, &line) == ESP_OK) {
        if (line >= 110 && line <= 150) s_book_line = line;
        else if (line == 180) s_book_line = 150;
    }
    if (nvs_get_u8(h, NVS_KEY_BOOK_PARA, &para) == ESP_OK && book_reader_legacy_paragraph(para) == para)
        s_book_para = app_settings_book_paragraph_value(app_settings_book_paragraph_level(para));
    // 新值与旧值投影配对；旧固件改变旧键后不回放过期扩展。/ Pair new values with legacy projections; a legacy edit invalidates a stale extension.
    uint8_t full_line = 0, full_para = 0;
    if (nvs_get_u8(h,NVS_KEY_BOOK_LINE_FULL,&full_line)==ESP_OK && full_line<=200 &&
        line==book_reader_legacy_line(full_line+100)) s_book_line=full_line+100;
    if (nvs_get_u8(h,NVS_KEY_BOOK_PARA_FULL,&full_para)==ESP_OK && full_para<=200 && full_para%10==0 &&
        para==book_reader_legacy_paragraph((int)full_para-100)) s_book_para=(int)full_para-100;
    if (nvs_get_u8(h, NVS_KEY_BOOK_MARGIN, &margin) != ESP_OK || margin > 60) margin = 24;
    s_book_margin = margin > 48 ? 48 : margin;
    if (nvs_get_u8(h, NVS_KEY_BOOK_MARGIN_Y, &s_book_margin_y) != ESP_OK || s_book_margin_y > 48) {
        // Old firmware applied its single margin along the direction of text.
        s_book_margin_y = s_book_vertical ? s_book_margin : 0;
        if (s_book_vertical) s_book_margin = 24;
    }
    s_book_edges = reader_edges_symmetric(s_book_margin, s_book_margin_y);
    uint32_t edges;
    if (nvs_get_u32(h, NVS_KEY_BOOK_EDGES, &edges) == ESP_OK && reader_edges_valid(edges) &&
        edge_pair_projection(edges, READER_EDGE_LEFT) == s_book_margin &&
        edge_pair_projection(edges, READER_EDGE_TOP) == s_book_margin_y)
        s_book_edges = edges;
    uint8_t shelf_style = 6;
    const bool saved_shelf = nvs_get_u8(h, NVS_KEY_SHELF_STYLE, &shelf_style) == ESP_OK && shelf_style >= 1 && shelf_style <= 6;
    if (saved_shelf) s_shelf_style = shelf_style == 3 || shelf_style == 4 ? 2 : shelf_style;
    uint8_t shelf_v22 = 0;
    bool migrate_shelf = nvs_get_u8(h, NVS_KEY_SHELF_V22, &shelf_v22) != ESP_OK || shelf_v22 != 1;
    bool retired_shelf = saved_shelf && (shelf_style == 3 || shelf_style == 4);
    // 固定媒体根目录；忽略旧版自定义目录键。/ Fixed media roots ignore retired custom-directory keys.
    nvs_close(h);
    if (clear_night) home_preference_save(NVS_KEY_NIGHT_MODE, APP_NIGHT_OFF);
    if ((migrate_shelf || retired_shelf) && nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        // 旧标记只补齐迁移记录，不覆盖有效样式；无配置时持久保存液态玻璃默认。
        // Complete the legacy marker without overriding valid choices; persist liquid glass for an unconfigured shelf.
        esp_err_t saved = nvs_set_u8(h, NVS_KEY_SHELF_STYLE, s_shelf_style);
        if (saved == ESP_OK) saved = nvs_set_u8(h, NVS_KEY_SHELF_V22, 1);
        if (saved == ESP_OK) (void)nvs_commit(h);
        nvs_close(h);
    }
    // Migrate only the former default preset once; keep all other user mappings.
    // Committed marker makes a later explicit full-refresh choice remain untouched.
    if (migrate_reader_defaults && nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        esp_err_t saved = old_default_hold ? nvs_set_u8(h, NVS_KEY_HOLD_ACTION, APP_READER_KEY_HOME) : ESP_OK;
        if (saved == ESP_OK) saved = nvs_set_u8(h, NVS_KEY_READER_KEYS_V2, 1);
        if (saved == ESP_OK) saved = nvs_commit(h);
        nvs_close(h);
        if (saved == ESP_OK && old_default_hold) s_reader_hold_action = APP_READER_KEY_HOME;
    }
    ESP_LOGI(
        TAG, "sleep mode %s, font %s, reader weight %d, middle hold %u",
        app_sleep_mode_name(s_sleep),
        s_font[0] != '\0' ? s_font : "(builtin)",
        app_settings_book_weight(), (unsigned)s_reader_hold_action
    );
}

app_sleep_mode_t app_settings_sleep_mode(void) {
    return s_sleep;
}

const char* app_sleep_mode_name(app_sleep_mode_t mode) {
    switch (mode) {
        case APP_SLEEP_LIGHT: return "light";
        case APP_SLEEP_DEEP: return "deep";
        case APP_SLEEP_OFF: return "off";
        default: return "?";
    }
}

void app_settings_set_sleep_mode(app_sleep_mode_t mode) {
    if (mode > APP_SLEEP_OFF) mode = APP_SLEEP_DEEP;
    s_sleep = mode;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, NVS_KEY_SLEEP, (uint8_t)mode);
    nvs_commit(h);
    nvs_close(h);
}

#if KIIKO_BOARD_METALIO47
app_lock_sleep_mode_t app_settings_lock_sleep_mode(void) {
    if (s_deep_sleep_now) return APP_LOCK_SLEEP_DEEP_NOW;
    return s_sleep==APP_SLEEP_LIGHT?APP_LOCK_SLEEP_KEEP_LIGHT:
        s_staged_shutdown?APP_LOCK_SLEEP_TIMED:APP_LOCK_SLEEP_OFF;
}
bool app_settings_keep_light_sleep(void) { return app_settings_lock_sleep_mode()==APP_LOCK_SLEEP_KEEP_LIGHT; }
esp_err_t app_settings_set_lock_sleep_mode(app_lock_sleep_mode_t mode) {
    if(mode<APP_LOCK_SLEEP_TIMED || mode>APP_LOCK_SLEEP_DEEP_NOW)return ESP_ERR_INVALID_ARG;
    if(mode==app_settings_lock_sleep_mode())return ESP_OK;
    nvs_handle_t h;esp_err_t err=nvs_open(NVS_NS,NVS_READWRITE,&h);
    if(err!=ESP_OK)return err;
    // 一个已存在的键保存四态；0彻底断电、1浅睡后深睡、2保持浅睡、3锁屏即深睡，提交成功才更新当前策略。
    // One existing key stores all four states (0=off, 1=timed deep, 2=keep light, 3=deep now); commit before updating live state.
    uint8_t raw=mode==APP_LOCK_SLEEP_KEEP_LIGHT?2:mode==APP_LOCK_SLEEP_TIMED?1:mode==APP_LOCK_SLEEP_DEEP_NOW?3:0;
    err=nvs_set_u8(h,NVS_KEY_SHUTDOWN_MODE,raw);
    if(err==ESP_OK)err=nvs_commit(h);
    nvs_close(h);
    if(err==ESP_OK){
        s_deep_sleep_now=mode==APP_LOCK_SLEEP_DEEP_NOW;
        s_sleep=mode==APP_LOCK_SLEEP_KEEP_LIGHT?APP_SLEEP_LIGHT:APP_SLEEP_DEEP;
        s_staged_shutdown=raw==1||raw==2;
    }
    return err;
}
#endif
bool app_settings_staged_shutdown(void) { return s_staged_shutdown; }
void app_settings_set_staged_shutdown(bool staged) {
#if KIIKO_BOARD_METALIO47
    (void)app_settings_set_lock_sleep_mode(staged?APP_LOCK_SLEEP_TIMED:APP_LOCK_SLEEP_OFF);
#else
    if (staged == s_staged_shutdown) return;
    s_staged_shutdown = staged;
    nvs_put_u8(NVS_KEY_SHUTDOWN_MODE, staged ? 1 : 0);
#endif
}
uint8_t app_settings_wake_presses(void) { return s_wake_presses; }
void app_settings_set_wake_presses(uint8_t presses) {
    if (presses != 2) presses = 1;
    if (presses == s_wake_presses) return;
    s_wake_presses = presses;
    nvs_put_u8(NVS_KEY_WAKE_PRESSES, presses);
}
// 密码宽限期：档位码存储避免分钟值超出 u8；480/1440 装不进去。
// PIN grace: the step code avoids minute values that no longer fit a u8.
uint8_t app_settings_pin_grace_code(void) { return s_pin_grace_code_v; }
void app_settings_set_pin_grace_code(uint8_t code) {
    if (code > 4) code = 0;
    if (code == s_pin_grace_code_v) return;
    s_pin_grace_code_v = code;
    nvs_put_u8(NVS_KEY_PIN_GRACE, code);
}
unsigned app_settings_pin_grace_minutes(void) {
    static const unsigned minutes[5] = {0, 5, 60, 480, 1440};
    return s_pin_grace_code_v < 5 ? minutes[s_pin_grace_code_v] : 0;
}
uint32_t app_settings_pin_locked_at(void) { return s_pin_locked_at; }
void app_settings_record_pin_lock(uint32_t unix_seconds) {
    // 时钟无效不记录，判定端安全回落要密码。/ An invalid clock records nothing; the check falls back to the PIN.
    if (unix_seconds < 1704067200) return;
    if (unix_seconds == s_pin_locked_at) return;
    s_pin_locked_at = unix_seconds;
    nvs_put_u32(NVS_KEY_PIN_LOCK_AT, unix_seconds);
}

app_home_component_t app_settings_home_component(void) { return s_home_component; }
uint8_t app_settings_home_goal_minutes(void) { return s_home_goal_minutes; }
static esp_err_t home_preference_save(const char *key, uint8_t value) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_u8(h, key, value);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
bool app_settings_battery_percent(void) {
    return s_battery_percent;
}

bool app_settings_set_battery_percent(bool enabled) {
    if (enabled == s_battery_percent) return true;
    if (home_preference_save(NVS_KEY_BATTERY_PERCENT, enabled) != ESP_OK) return false;
    s_battery_percent = enabled;
    return true;
}

#if KIIKO_BOARD_METALIO47
bool app_settings_low_ghost(void) { return s_low_ghost; }
void app_settings_set_low_ghost(bool enabled) {
    if (enabled != s_low_ghost && shelf_preference_put(NVS_KEY_LOW_GHOST, enabled)) s_low_ghost = enabled;
}
#else
bool app_settings_low_ghost(void) { return false; }
#endif

#if KIIKO_S31_SINGLE_READER
bool app_settings_night_mode(void) { return false; }
app_night_mode_t app_settings_night_preference(void) { return APP_NIGHT_OFF; }
unsigned app_settings_night_start(bool night) { return night ? s_night_night_start : s_night_day_start; }

bool app_settings_night_tick(int64_t utc_minute) {
    s_night_utc_minute = utc_minute;
    s_night_mode = false;
    s_night_preference = APP_NIGHT_OFF;
    return false;
}

bool app_settings_set_night_preference(app_night_mode_t mode) {
    (void)mode;
    s_night_preference = APP_NIGHT_OFF;
    s_night_mode = false;
    return mode == APP_NIGHT_OFF;
}
#else
bool app_settings_night_mode(void) { return s_night_mode; }
app_night_mode_t app_settings_night_preference(void) { return s_night_preference; }
unsigned app_settings_night_start(bool night) { return night ? s_night_night_start : s_night_day_start; }

bool app_settings_night_tick(int64_t utc_minute) {
    s_night_utc_minute = utc_minute;
    const bool previous = s_night_mode;
    if (s_night_preference != APP_NIGHT_AUTO) s_night_mode = s_night_preference == APP_NIGHT_ON;
    else if (utc_minute >= 0) {
        // Match the status clock's Beijing time. The chosen ranges may wrap midnight.
        const unsigned local = (unsigned)((utc_minute % NIGHT_MINUTES_PER_DAY + 480) % NIGHT_MINUTES_PER_DAY);
        const unsigned day = s_night_day_start, night = s_night_night_start;
        const bool daylight = day < night ? local >= day && local < night : local >= day || local < night;
        s_night_mode = !daylight;
    }
    return previous != s_night_mode;
}

bool app_settings_set_night_preference(app_night_mode_t mode) {
    if ((unsigned)mode > APP_NIGHT_AUTO) return false;
    if (mode != s_night_preference && home_preference_save(NVS_KEY_NIGHT_MODE, mode) != ESP_OK) return false;
    s_night_preference = mode;
    (void)app_settings_night_tick(s_night_utc_minute);
    return true;
}
#endif

bool app_settings_set_night_start(bool night, unsigned minute) {
    const unsigned day_start = night ? s_night_day_start : minute;
    const unsigned night_start = night ? minute : s_night_night_start;
    if (minute >= NIGHT_MINUTES_PER_DAY || day_start == night_start) return false;
    if (day_start == s_night_day_start && night_start == s_night_night_start) return true;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return false;
    err = nvs_set_u32(h, NVS_KEY_NIGHT_HOURS, day_start | (night_start << 16));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    s_night_day_start = day_start;
    s_night_night_start = night_start;
    (void)app_settings_night_tick(s_night_utc_minute);
    return true;
}

bool app_settings_sound_feedback(void) {
    return s_sound_feedback;
}
bool app_settings_set_sound_feedback(bool enabled) {
    if (enabled == s_sound_feedback) return true;
    if (home_preference_save(NVS_KEY_SOUND_FEEDBACK, enabled) != ESP_OK) return false;
    s_sound_feedback = enabled;
    return true;
}
esp_err_t app_settings_set_home_component(app_home_component_t component) {
    if ((unsigned)component >= APP_HOME_COMPONENT_COUNT || component == 3) return ESP_ERR_INVALID_ARG;
    esp_err_t err = home_preference_save(NVS_KEY_HOME_COMPONENT, component);
    if (err == ESP_OK) s_home_component = component;
    return err;
}
esp_err_t app_settings_set_home_goal_minutes(uint8_t minutes) {
    if (minutes < 5 || minutes > 180 || minutes % 5) return ESP_ERR_INVALID_ARG;
    esp_err_t err = home_preference_save(NVS_KEY_HOME_GOAL, minutes);
    if (err == ESP_OK) s_home_goal_minutes = minutes;
    return err;
}

bool app_settings_home_full_refresh(void) { return s_home_full_refresh; }
app_home_widget_mode_t app_settings_home_widget_mode(void) {
    return s_home_widget_options & HOME_WIDGET_MODE_MASK;
}
bool app_settings_home_widget_background(void) {
    return (s_home_widget_options & HOME_WIDGET_BACKGROUND) != 0;
}
home_clock_style_t app_settings_home_compact_clock(void) {
    if (s_home_widget_options & HOME_WIDGET_DOT_CLOCK) return HOME_CLOCK_DOT;
    return (s_home_widget_options & HOME_WIDGET_ROUND_CLOCK) ? HOME_CLOCK_ROUND : HOME_CLOCK_FLOWER;
}
bool app_settings_home_dot_weather(void) {
    return (s_home_widget_options & HOME_WIDGET_DOT_WEATHER) != 0;
}
const app_weather_location_t *app_settings_home_weather_location(void) { return &s_home_weather.active; }
const app_weather_location_t *app_settings_home_weather_recents(unsigned *count) {
    if (count) *count = s_home_weather.count;
    return s_home_weather.recent;
}
uint32_t app_settings_home_weather_revision(void) { return s_home_weather_revision; }

bool app_settings_set_home_widgets(app_home_widget_mode_t mode, bool background, home_clock_style_t compact_clock,
                                   bool dot_weather) {
    if ((unsigned)mode >= APP_HOME_WIDGET_MODE_COUNT || (unsigned)compact_clock >= HOME_CLOCK_WIDE) return false;
    const uint8_t options = mode | (background ? HOME_WIDGET_BACKGROUND : 0) |
        (compact_clock == HOME_CLOCK_ROUND ? HOME_WIDGET_ROUND_CLOCK : 0) |
        (compact_clock == HOME_CLOCK_DOT ? HOME_WIDGET_DOT_CLOCK : 0) |
        (dot_weather ? HOME_WIDGET_DOT_WEATHER : 0);
    if (options == s_home_widget_options) return true;
    if (home_preference_save(NVS_KEY_HOME_WIDGET_MODE, options) != ESP_OK) return false;
    s_home_widget_options = options;
    return true;
}

bool app_settings_set_home_weather_location(const app_weather_location_t *location) {
    if (!weather_location_valid(location)) return false;
    const bool changed = !weather_location_equal(location, &s_home_weather.active);
    home_weather_settings_t next = s_home_weather;
    next.active = *location;
    bool reordered = false;
    if (location->province[0]) {
        unsigned index = 0;
        while (index < next.count && !weather_location_equal(location, &next.recent[index])) ++index;
        reordered = index != 0 || next.count == 0;
        if (index == next.count && next.count < APP_WEATHER_RECENT_LIMIT) ++next.count;
        if (index == APP_WEATHER_RECENT_LIMIT) --index;
        memmove(next.recent + 1, next.recent, index * sizeof(*next.recent));
        next.recent[0] = *location;
    }
    if (!changed && !reordered) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t result = nvs_set_blob(h, NVS_KEY_HOME_WEATHER_STATE, &next, sizeof(next));
    if (result == ESP_OK) result = nvs_commit(h);
    nvs_close(h);
    if (result != ESP_OK) return false;
    s_home_weather = next;
    if (changed && ++s_home_weather_revision == 0) s_home_weather_revision = 1;
    return true;
}

bool app_settings_clock_12h(void){return s_clock_12h;}
void app_settings_set_clock_12h(bool enabled){
    if(enabled!=s_clock_12h&&shelf_preference_put(NVS_KEY_CLOCK_12H,enabled))s_clock_12h=enabled;
}
app_nav_style_t app_settings_nav_style(void) { return s_nav_style; }
bool app_settings_set_nav_style(app_nav_style_t style) {
    if ((unsigned)style >= APP_NAV_STYLE_COUNT) return false;
    if (style == s_nav_style) return true;
    if (!shelf_preference_put(NVS_KEY_NAV_STYLE, (uint8_t)style)) return false;
    s_nav_style = style;
    return true;
}

app_main_refresh_mode_t app_settings_main_refresh_mode(void) { return s_main_refresh; }
bool app_settings_main_fast_refresh(void) { return false; }
void app_settings_set_main_refresh_mode(app_main_refresh_mode_t mode) {
    if ((mode != APP_MAIN_REFRESH_NORMAL && mode != APP_MAIN_REFRESH_WATER) || mode == s_main_refresh) return;
    s_main_refresh = mode;
    nvs_put_u8(NVS_KEY_MAIN_REFRESH, (uint8_t)mode);
}
uint8_t app_settings_auto_lock_minutes(void) { return s_auto_lock_minutes; }
void app_settings_set_auto_lock_minutes(uint8_t minutes) {
    if (minutes != 0 && minutes != 1 && minutes != 5 && minutes != 10) return;
    if (s_auto_lock_minutes == minutes) return;
    s_auto_lock_minutes = minutes;
    nvs_put_u8(NVS_KEY_AUTO_LOCK, minutes);
}

void app_settings_set_home_full_refresh(bool enabled) {
    if (enabled == s_home_full_refresh) return;
    s_home_full_refresh = enabled;
    nvs_put_u8(NVS_KEY_HOME_FULL, enabled ? 1 : 0);
}

static bool nvs_put_str(const char *key, const char *value) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) { ESP_LOGE(TAG, "save %s open: %s", key, esp_err_to_name(err)); return false; }
    err = nvs_set_str(h, key, value);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) ESP_LOGE(TAG, "save %s: %s", key, esp_err_to_name(err));
    return err == ESP_OK;
}

const char *app_settings_device_name(void) { return s_device_name; }
void app_settings_set_device_name(const char *name) {
    if (!name || !name[0] || strnlen(name, sizeof(s_device_name)) >= sizeof(s_device_name)) return;
    if (nvs_put_str(NVS_KEY_DEVICE_NAME, name)) strlcpy(s_device_name, name, sizeof(s_device_name));
}
const char *app_settings_avatar_path(void) { return s_avatar; }
void app_settings_set_avatar_path(const char *path) {
    if (!path || (path[0] && strncmp(path, "/sdcard/", 8)) ||
        strnlen(path, sizeof(s_avatar)) >= sizeof(s_avatar)) return;
    if (nvs_put_str(NVS_KEY_AVATAR, path)) strlcpy(s_avatar, path, sizeof(s_avatar));
}
const char *app_settings_status_signature(void) { return s_status_signature; }
void app_settings_set_status_signature(const char *signature) {
    if (!signature || strnlen(signature, sizeof(s_status_signature)) >= sizeof(s_status_signature)) return;
    if (nvs_put_str(NVS_KEY_STATUS_SIGNATURE, signature))
        strlcpy(s_status_signature, signature, sizeof(s_status_signature));
}

const char* app_settings_font_path(void) {
    return s_font;
}

const char* app_settings_system_font_path(void) { return s_system_font; }
void app_settings_set_system_font_path(const char* path) {
    if(!path)path="";
    if(strnlen(path,sizeof(s_system_font))>=sizeof(s_system_font))return;
    if(nvs_put_str(NVS_KEY_SYS_FONT,path))strlcpy(s_system_font,path,sizeof(s_system_font));
}

uint8_t app_settings_system_font_size(void) { return s_system_size; }
void app_settings_set_system_font_size(uint8_t percent) {
    if (percent < 100 || percent > 200 || percent % 10 || percent == s_system_size) return;
    nvs_handle_t h;
    if(nvs_open(NVS_NS,NVS_READWRITE,&h)!=ESP_OK)return;
    esp_err_t err=nvs_set_u8(h,NVS_KEY_SYS_SIZE,percent);
    if(err==ESP_OK)err=nvs_commit(h);
    nvs_close(h);
    if(err==ESP_OK)s_system_size=percent;
}
uint8_t app_settings_system_contrast(void) { return 100; }
void app_settings_set_system_contrast(uint8_t percent) { (void)percent; }
uint8_t app_settings_lock_style(void) { return s_lock_style; }
uint8_t app_settings_reader_lock_style(void) { return s_reader_lock_style; }

void app_settings_set_lock_style(uint8_t style) {
    if (!valid_lock_style(style) || style == s_lock_style) return;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_READER_LOCK_STYLE, s_reader_lock_style);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_LOCK_STYLE, style);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) s_lock_style = style;
}

bool app_settings_set_reader_lock_style(uint8_t style) {
    if (style != APP_LOCK_TICKET && style != APP_LOCK_PNG_COVER) return false;
    if (style == s_reader_lock_style) return true;
    if (!shelf_preference_put(NVS_KEY_READER_LOCK_STYLE, style)) return false;
    s_reader_lock_style = style;
    return true;
}

app_lock_art_source_t app_settings_lock_art_source(uint8_t style) {
    if (style != APP_LOCK_PRESS && style != APP_LOCK_RINGS) return APP_LOCK_ART_IMAGE;
    return (app_lock_art_source_t)s_lock_art[style - APP_LOCK_PRESS].source;
}

const char *app_settings_lock_art_wallpaper(uint8_t style) {
    if (style != APP_LOCK_PRESS && style != APP_LOCK_RINGS) return "";
    return s_lock_art[style - APP_LOCK_PRESS].wallpaper;
}

bool app_settings_set_lock_art_source(uint8_t style, app_lock_art_source_t source, const char *path) {
    if ((style != APP_LOCK_PRESS && style != APP_LOCK_RINGS) ||
        (unsigned)source > APP_LOCK_ART_BOOK) return false;
    const unsigned index = style - APP_LOCK_PRESS;
    const lock_art_setting_t *previous = &s_lock_art[index];
    if (source == APP_LOCK_ART_IMAGE &&
        (!valid_lock_art_path(path) || strnlen(path, sizeof(previous->wallpaper)) >= sizeof(previous->wallpaper)))
        return false;
    if (previous->source == source &&
        (source == APP_LOCK_ART_BOOK || !strcmp(previous->wallpaper, path))) return true;

    lock_art_record_t record = {.setting = *previous};
    record.setting.source = source;
    if (source == APP_LOCK_ART_IMAGE)
        strlcpy(record.setting.wallpaper, path, sizeof(record.setting.wallpaper));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t error = nvs_set_blob(h, s_lock_art_keys[index], &record, sizeof(record));
    if (error == ESP_OK) error = nvs_commit(h);
    nvs_close(h);
    if (error != ESP_OK) return false;
    s_lock_art[index] = record.setting;
    return true;
}

const char* app_settings_bookmark_path(void) { return s_bookmark; }
bool app_settings_use_reader_bookmark(const char *path) {
    if (!path || strncmp(path, "/sdcard/", 8) || !book_lock_bookmark_source_supported(path) ||
        strnlen(path, sizeof(s_bookmark)) >= sizeof(s_bookmark)) return false;
    const bool same_path = !strcmp(path, s_bookmark);
    if (same_path && s_reader_lock_style == APP_LOCK_PNG_COVER) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = same_path ? ESP_OK : nvs_set_str(h, NVS_KEY_BOOKMARK, path);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_READER_LOCK_STYLE, APP_LOCK_PNG_COVER);
    if (err == ESP_OK) err = nvs_commit(h);
    if (err != ESP_OK) {
        if (!same_path) (void)nvs_set_str(h, NVS_KEY_BOOKMARK, s_bookmark);
        (void)nvs_set_u8(h, NVS_KEY_READER_LOCK_STYLE, s_reader_lock_style);
        (void)nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) return false;
    if (!same_path) strlcpy(s_bookmark, path, sizeof(s_bookmark));
    s_reader_lock_style = APP_LOCK_PNG_COVER;
    return true;
}
const char* app_settings_wallpaper_path(void) { return s_wallpaper; }
bool app_settings_use_lock_wallpaper(const char *path) {
    if (!valid_lock_art_path(path) || strnlen(path, sizeof(s_wallpaper)) >= sizeof(s_wallpaper)) return false;
    const bool same_path = !strcmp(path, s_wallpaper);
    if (same_path && s_lock_style == APP_LOCK_WALLPAPER) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_READER_LOCK_STYLE, s_reader_lock_style);
    if (err == ESP_OK && !same_path) err = nvs_set_str(h, NVS_KEY_WALLPAPER, path);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_LOCK_STYLE, APP_LOCK_WALLPAPER);
    if (err == ESP_OK) err = nvs_commit(h);
    if (err != ESP_OK) {
        if (!same_path) (void)nvs_set_str(h, NVS_KEY_WALLPAPER, s_wallpaper);
        (void)nvs_set_u8(h, NVS_KEY_LOCK_STYLE, s_lock_style);
        (void)nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) return false;
    if (!same_path) strlcpy(s_wallpaper, path, sizeof(s_wallpaper));
    s_lock_style = APP_LOCK_WALLPAPER;
    return true;
}

void app_settings_set_wallpaper_path(const char* path) {
    if (!path || (path[0] && strncmp(path, "/sdcard/", 8)) ||
        strnlen(path, sizeof(s_wallpaper)) >= sizeof(s_wallpaper)) return;
    strlcpy(s_wallpaper, path, sizeof(s_wallpaper));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, NVS_KEY_WALLPAPER, s_wallpaper);
    nvs_commit(h);
    nvs_close(h);
}

static void nvs_put_u8(const char* key, uint8_t value) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, key, value);
    nvs_commit(h);
    nvs_close(h);
}

static void nvs_put_u32(const char* key, uint32_t value) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u32(h, key, value);
    nvs_commit(h);
    nvs_close(h);
}

uint8_t app_settings_last_wake(void) {
    return s_last_wake;
}

void app_settings_set_last_wake(uint8_t src) {
    if (src == s_last_wake) return;
    s_last_wake = src;
    nvs_put_u8(NVS_KEY_WAKE, src);
}

uint8_t app_settings_last_boot(void) {
    return s_last_boot;
}

void app_settings_set_last_boot(uint8_t reason) {
    if (reason == 0 || reason == s_last_boot) return;
    s_last_boot = reason;
    nvs_put_u8(NVS_KEY_BOOT, reason);
}

bool app_settings_pickup_wake(void) {
    return s_pickup_wake;
}

void app_settings_set_pickup_wake(bool on) {
    if (s_pickup_wake == on) return;
    s_pickup_wake = on;
    nvs_put_u8(NVS_KEY_PICKUP, on ? 1 : 0);
}

void app_settings_set_font_path(const char* path) {
    if(!path)path="";
    if(strnlen(path,sizeof(s_font))>=sizeof(s_font))return;
    if(nvs_put_str(NVS_KEY_FONT,path))strlcpy(s_font,path,sizeof(s_font));
}

int8_t app_settings_book_weight(void) { return (int8_t)s_book_weight - 2; }
bool app_settings_book_antialias(void) { return s_book_antialias; }
bool app_settings_set_book_antialias(bool enabled) {
    if (enabled == s_book_antialias) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_BOOK_AA, enabled ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) s_book_antialias = enabled;
    return err == ESP_OK;
}
int8_t app_settings_book_weight_fine(void) {return s_book_weight_fine;}
bool app_settings_set_book_weight_fine(int8_t steps) {
    if(steps < -APP_BOOK_WEIGHT_FINE_MAX || steps > APP_BOOK_WEIGHT_FINE_MAX)return false;
    if(steps==s_book_weight_fine)return true;
    uint8_t legacy=(uint8_t)(steps/APP_BOOK_WEIGHT_SUBSTEPS+2);
    nvs_handle_t h;
    if(nvs_open(NVS_NS,NVS_READWRITE,&h)!=ESP_OK)return false;
    esp_err_t err=nvs_set_u8(h,NVS_KEY_BOOK_WEIGHT_FINE,steps+APP_BOOK_WEIGHT_FINE_MAX);
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_BOOK_WEIGHT,legacy);
    if(err==ESP_OK)err=nvs_commit(h);
    nvs_close(h);
    if(err==ESP_OK){s_book_weight=legacy;s_book_weight_fine=steps;}
    return err==ESP_OK;
}
bool app_settings_set_book_weight(int8_t level) {
    return level>=-2&&level<=2&&app_settings_set_book_weight_fine(level*APP_BOOK_WEIGHT_SUBSTEPS);
}

uint8_t app_settings_book_px(void) {
    return s_book_px;
}

void app_settings_set_book_px(uint8_t px) {
    px = valid_book_px(px);
    if (s_book_px == px) return;
    s_book_px = px;
    nvs_put_u8(NVS_KEY_BOOK_PX, px);
}

const char *app_settings_book_background_path(void) { return s_book_background; }
bool app_settings_set_book_background_path(const char *path) {
    if (!path || strnlen(path, sizeof(s_book_background)) >= sizeof(s_book_background) ||
        !reader_background_path_valid(path)) return false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_str(h, NVS_KEY_BOOK_BACKGROUND, path);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    strlcpy(s_book_background, path, sizeof(s_book_background));
    return true;
}

static esp_err_t reader_write_background_edges(nvs_handle_t h, uint32_t edges) {
    esp_err_t err = nvs_set_u8(h, NVS_KEY_BOOK_MARGIN, edge_pair_projection(edges, READER_EDGE_LEFT));
    if (err == ESP_OK)
        err = nvs_set_u8(h, NVS_KEY_BOOK_MARGIN_Y, edge_pair_projection(edges, READER_EDGE_TOP));
    if (err == ESP_OK) err = nvs_set_u32(h, NVS_KEY_BOOK_EDGES, edges);
    return err;
}

bool app_settings_try_book_background_layout(const char *path, uint32_t edges) {
    if (edges == s_book_edges) return app_settings_set_book_background_path(path);
    if (!path || strnlen(path, sizeof(s_book_background)) >= sizeof(s_book_background) ||
        !reader_background_path_valid(path) || !reader_edges_valid(edges)) return false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = reader_write_background_edges(h, edges);
    if (err == ESP_OK) err = nvs_set_str(h, NVS_KEY_BOOK_BACKGROUND, path);
    if (err == ESP_OK) err = nvs_commit(h);
    if (err != ESP_OK) {
        (void)reader_write_background_edges(h, s_book_edges);
        (void)nvs_set_str(h, NVS_KEY_BOOK_BACKGROUND, s_book_background);
        (void)nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) return false;
    strlcpy(s_book_background, path, sizeof(s_book_background));
    s_book_edges = edges;
    s_book_margin = edge_pair_projection(edges, READER_EDGE_LEFT);
    s_book_margin_y = edge_pair_projection(edges, READER_EDGE_TOP);
    return true;
}

uint8_t app_settings_reader_full_pages(void) { return s_reader_full_pages; }
void app_settings_set_reader_full_pages(uint8_t pages) {
    if ((pages != 0 && pages != 5 && pages != 10 && pages != 15 && pages != 30) ||
        pages == s_reader_full_pages) return;
    s_reader_full_pages = pages;
    nvs_put_u8(NVS_KEY_READER_FULL, pages);
}
bool app_settings_reader_soft_cleanup(void) { return s_reader_soft_cleanup; }
void app_settings_set_reader_soft_cleanup(bool soft) {
    if (soft == s_reader_soft_cleanup) return;
    s_reader_soft_cleanup = soft;
    nvs_put_u8(NVS_KEY_READER_CLEAN, soft ? 1 : 0);
}
uint8_t app_settings_reader_turn_effect(void) { return s_reader_turn_effect; }
void app_settings_set_reader_turn_effect(uint8_t effect) {
    if (effect == 2) effect = 3; // 旧速读黑白迁移到快速，保留原3灰阶ID。/ Retire FastBW into fast while retaining gray ID3.
    if (effect > READER_TURN_EFFECT_MAX || effect == s_reader_turn_effect) return;
    s_reader_turn_effect = effect;
    nvs_put_u8(NVS_KEY_READER_TURN, effect);
}
bool app_settings_reader_power_turn(void) { return s_reader_power_turn; }
void app_settings_set_reader_power_turn(bool on) {
    if (s_reader_power_turn == on) return;
    s_reader_power_turn = on;
    nvs_put_u8(NVS_KEY_POWER_TURN, on ? 1 : 0);
}
bool app_settings_reader_default_fullscreen(void) {
#if KIIKO_S31_SINGLE_READER
    return true;
#else
    return s_reader_default_fullscreen;
#endif
}
bool app_settings_set_reader_default_fullscreen(bool on) {
    if (on == s_reader_default_fullscreen) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_DEFAULT_FULLSCREEN, on ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    s_reader_default_fullscreen = on;
    return true;
}
bool app_settings_reader_equal_margins(void) { return s_reader_equal_margins; }
bool app_settings_set_reader_equal_margins(bool on) {
    if(on==s_reader_equal_margins)return true;
    nvs_handle_t h;
    if(nvs_open(NVS_NS,NVS_READWRITE,&h)!=ESP_OK)return false;
    esp_err_t err=nvs_set_u8(h,NVS_KEY_EQUAL_MARGINS,on?1:0);
    if(err==ESP_OK)err=nvs_commit(h);
    nvs_close(h);
    if(err!=ESP_OK)return false;
    s_reader_equal_margins=on;
    return true;
}
bool app_settings_reader_immersive(void) { return s_reader_immersive; }
void app_settings_set_reader_immersive(bool on) {
    if (s_reader_immersive == on) return;
    s_reader_immersive = on;
    nvs_put_u8(NVS_KEY_IMMERSIVE, on ? 1 : 0);
}
bool app_settings_reader_hide_images(void) { return s_reader_hide_images; }
void app_settings_set_reader_hide_images(bool on) {
    if (s_reader_hide_images == on) return;
    s_reader_hide_images = on;
    nvs_put_u8(NVS_KEY_HIDE_IMAGES, on ? 1 : 0);
}
bool app_settings_book_fonts(void) { return s_book_fonts; }
void app_settings_set_book_fonts(bool on) {
    if (s_book_fonts == on) return;
    s_book_fonts = on;
    nvs_put_u8(NVS_KEY_BOOK_FONTS, on ? 1 : 0);
}
bool app_settings_book_vertical(void) { return s_book_vertical; }
void app_settings_set_book_vertical(bool on) {
    if (s_book_vertical == on) return;
    // Pin both physical axes before changing the direction used for legacy migration.
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_BOOK_MARGIN, s_book_margin);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_MARGIN_Y, s_book_margin_y);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_VERTICAL, on);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) s_book_vertical = on;
}
bool app_settings_ble_turner(void) { return s_ble_turner; }
bool app_settings_ble_reverse(void) { return s_ble_reverse; }
void app_settings_set_ble_reverse(bool reverse) {
    if (s_ble_reverse == reverse) return;
    s_ble_reverse = reverse;
    nvs_put_u8(NVS_KEY_BLE_REVERSE, reverse);
}
app_reader_key_action_t app_settings_reader_key_action(unsigned key) {
    const app_reader_key_action_t action = key < 3 ? (app_reader_key_action_t)s_reader_keys[key] : APP_READER_KEY_NONE;
#if KIIKO_S31_SINGLE_READER
    return action == APP_READER_KEY_FULLSCREEN ? APP_READER_KEY_TOOLS : action;
#else
    return action;
#endif
}
bool app_settings_reader_key_action_allowed(unsigned key, app_reader_key_action_t action) {
#if KIIKO_S31_SINGLE_READER
    if (action == APP_READER_KEY_FULLSCREEN) return false;
#endif
    return key < 4 && action >= 0 && action < APP_READER_KEY_COUNT;
}
bool app_settings_set_reader_key_action(unsigned key, app_reader_key_action_t action) {
    if (key >= 3 || !app_settings_reader_key_action_allowed(key, action)) return false;
    if (s_reader_keys[key] == action) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u8(h, s_reader_key_names[key], action);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) s_reader_keys[key] = action;
    return err == ESP_OK;
}
app_reader_key_action_t app_settings_reader_hold_action(void) {
#if KIIKO_S31_SINGLE_READER
    if (s_reader_hold_action == APP_READER_KEY_FULLSCREEN) return APP_READER_KEY_TOOLS;
#endif
    return (app_reader_key_action_t)s_reader_hold_action;
}
bool app_settings_set_reader_hold_action(app_reader_key_action_t action) {
    if (!app_settings_reader_key_action_allowed(3, action)) return false;
    if (s_reader_hold_action == action) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_HOLD_ACTION, action);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) s_reader_hold_action = action;
    return err == ESP_OK;
}
void app_settings_set_reader_key_preset(unsigned preset) {
    static const uint8_t values[2][3] = {
        {APP_READER_KEY_PREV, APP_READER_KEY_TOOLS, APP_READER_KEY_NEXT},
#if KIIKO_S31_SINGLE_READER
        {APP_READER_KEY_HOME, APP_READER_KEY_TOOLS, APP_READER_KEY_REFRESH}
#else
        {APP_READER_KEY_HOME, APP_READER_KEY_FULLSCREEN, APP_READER_KEY_TOOLS}
#endif
    };
    if (preset < 1 || preset > 2) return;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return;
    for (unsigned i = 0; i < 3 && err == ESP_OK; ++i) err = nvs_set_u8(h, s_reader_key_names[i], values[preset - 1][i]);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_HOLD_ACTION, preset == 1 ? APP_READER_KEY_HOME : APP_READER_KEY_REFRESH);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        memcpy(s_reader_keys, values[preset - 1], sizeof(s_reader_keys));
        s_reader_hold_action = preset == 1 ? APP_READER_KEY_HOME : APP_READER_KEY_REFRESH;
    }
}

bool app_settings_reader_hold_refresh(void) { return s_reader_hold_refresh; }
bool app_settings_reader_vertical_turn(void) { return s_reader_vertical_turn; }
void app_settings_set_reader_vertical_turn(bool on) {
    if (s_reader_vertical_turn == on) return;
    s_reader_vertical_turn = on;
    nvs_put_u8(NVS_KEY_VERTICAL_TURN, on ? 1 : 0);
}
void app_settings_set_reader_hold_refresh(bool on) {
    if (s_reader_hold_refresh == on) return;
    s_reader_hold_refresh = on;
    nvs_put_u8(NVS_KEY_HOLD_REFRESH, on ? 1 : 0);
}
void app_settings_set_ble_turner(bool on) {
    if (s_ble_turner == on) return;
    s_ble_turner = on;
    nvs_put_u8(NVS_KEY_BLE_TURNER, on ? 1 : 0);
}
bool app_settings_shelf_recent_sort(void) { return s_shelf_recent_sort; }
uint8_t app_settings_shelf_order(void) { return s_shelf_order; }
bool app_settings_try_shelf_order(uint8_t order){
    if(order>=8)return false;
    if(order==s_shelf_order)return true;
    if(!shelf_preference_put(NVS_KEY_SHELF_RECENT,order))return false;
    s_shelf_order=order;s_shelf_recent_sort=order==1||order==3;return true;
}
void app_settings_set_shelf_order(uint8_t order){(void)app_settings_try_shelf_order(order);}
void app_settings_set_shelf_recent_sort(bool on) {
    app_settings_set_shelf_order(on ? 1 : 0);
}
uint8_t app_settings_book_tracking(void) { return s_book_tracking; }
void app_settings_set_book_tracking(uint8_t index) {
    if (index >= APP_BOOK_TRACK_COUNT || index == s_book_tracking) return;
    s_book_tracking = index;
    nvs_put_u8(NVS_KEY_BOOK_TRACK, 192+index);
}
uint8_t app_settings_book_indent(void) { return s_book_indent; }
void app_settings_set_book_indent(uint8_t em) {
    if (em > 3 || em == s_book_indent) return;
    s_book_indent = em;
    nvs_put_u8(NVS_KEY_BOOK_INDENT, em);
}
int8_t app_settings_book_indent_adjust(void) { return s_book_indent_adjust <= 120 ? (int8_t)((int)s_book_indent_adjust - 20) : (int8_t)(100 - (int)s_book_indent_adjust); }
void app_settings_set_book_indent_adjust(int8_t px) {
    if (px < -100 || px > 100 || px == app_settings_book_indent_adjust()) return;
    // 0..40保留旧配置语义，扩展负值使用121..200。/ Preserve legacy 0..40 encoding; extended negatives use 121..200.
    s_book_indent_adjust = (uint8_t)(px >= -20 ? px + 20 : 100 - px);
    nvs_put_u8(NVS_KEY_BOOK_INDENT_ADJUST, s_book_indent_adjust);
}
uint8_t app_settings_book_reading_line(void) { return s_book_reading_line; }
void app_settings_set_book_reading_line(uint8_t style) {
    if (style > 2 || style == s_book_reading_line) return;
    (void)book_rule_set_format(style, s_book_rule_full);
}
bool app_settings_book_reading_line_full(void) { return s_book_rule_full; }
bool app_settings_set_book_reading_line_full(bool full) {
    if (full == s_book_rule_full) return true;
    return book_rule_set_format(s_book_reading_line, full);
}
int8_t app_settings_book_reading_line_offset(void) { return (int8_t)((int)s_book_rule_offset - 4) * 2; }
void app_settings_set_book_reading_line_offset(int8_t offset_px) {
    if (offset_px < -8 || offset_px > 8 || offset_px % 2) return;
    uint8_t index = (uint8_t)(offset_px / 2 + 4);
    if (index == s_book_rule_offset) return;
    s_book_rule_offset = index;
    nvs_put_u8(NVS_KEY_BOOK_RULE_OFFSET, index);
}
int app_settings_book_line_spacing(void) { return s_book_line; }
void app_settings_set_book_line_spacing(int percent) {
    if(percent<BOOK_READER_LINE_MIN || percent>BOOK_READER_LINE_MAX || s_book_line==percent)return;
    (void)app_settings_try_book_layout(s_book_px,s_book_margin,percent,s_book_para,s_book_margin_y);
}
uint8_t app_settings_book_margin(void) { return s_book_margin; }
uint8_t app_settings_book_margin_y(void) { return s_book_margin_y; }
void app_settings_set_book_margin(uint8_t px) {
    if (px > 48 || s_book_margin == px) return;
    (void)app_settings_try_book_layout(s_book_px, px, s_book_line, s_book_para, s_book_margin_y);
}
// 线性21档，0%位于滑杆中点；旧档位按最近10%迁移。/ Twenty-one linear stops put 0% at the center; migrate old stops to the nearest 10%.
int app_settings_book_paragraph_value(uint8_t level) {
    if(level>=APP_BOOK_PARAGRAPH_COUNT)level=APP_BOOK_PARAGRAPH_COUNT-1;
    return BOOK_READER_PARAGRAPH_MIN+level*BOOK_READER_PARAGRAPH_STEP;
}
uint8_t app_settings_book_paragraph_level(int percent) {
    if(percent<BOOK_READER_PARAGRAPH_MIN)percent=BOOK_READER_PARAGRAPH_MIN;
    if(percent>BOOK_READER_PARAGRAPH_MAX)percent=BOOK_READER_PARAGRAPH_MAX;
    return (percent-BOOK_READER_PARAGRAPH_MIN+BOOK_READER_PARAGRAPH_STEP/2)/BOOK_READER_PARAGRAPH_STEP;
}
int app_settings_book_paragraph_spacing(void) { return s_book_para; }
void app_settings_set_book_paragraph_spacing(int percent) {
    if(percent<BOOK_READER_PARAGRAPH_MIN || percent>BOOK_READER_PARAGRAPH_MAX || percent%BOOK_READER_PARAGRAPH_STEP || s_book_para==percent)return;
    (void)app_settings_try_book_layout(s_book_px,s_book_margin,s_book_line,percent,s_book_margin_y);
}
uint32_t app_settings_book_edges(void) { return s_book_edges; }

bool app_settings_try_book_layout(uint8_t px, uint8_t margin, int line, int paragraph, uint8_t margin_y) {
    if (margin > 48 || margin_y > 48) return false;
    uint32_t edges = s_book_edges;
    const uint32_t symmetric = reader_edges_symmetric(margin, margin_y);
    if (margin != s_book_margin) edges = (edges & 0xffff0000u) | (symmetric & 0xffffu);
    if (margin_y != s_book_margin_y) edges = (edges & 0xffffu) | (symmetric & 0xffff0000u);
    return app_settings_try_book_layout_edges(px, line, paragraph, edges);
}

bool app_settings_try_book_layout_edges(uint8_t px, int line, int paragraph, uint32_t edges) {
    if(px<BOOK_READER_PX_MIN || px>BOOK_READER_PX_MAX || !reader_edges_valid(edges) ||
       line<BOOK_READER_LINE_MIN || line>BOOK_READER_LINE_MAX ||
       paragraph<BOOK_READER_PARAGRAPH_MIN || paragraph>BOOK_READER_PARAGRAPH_MAX || paragraph%10)return false;
    nvs_handle_t h;
    if(nvs_open(NVS_NS,NVS_READWRITE,&h)!=ESP_OK)return false;
    esp_err_t error=nvs_set_u8(h,NVS_KEY_BOOK_PX,px);
#define LAYOUT_PUT(key,value) do {if(error==ESP_OK)error=nvs_set_u8(h,key,value);} while(0)
    uint8_t margin = edge_pair_projection(edges, READER_EDGE_LEFT);
    uint8_t margin_y = edge_pair_projection(edges, READER_EDGE_TOP);
    LAYOUT_PUT(NVS_KEY_BOOK_MARGIN,margin);
    LAYOUT_PUT(NVS_KEY_BOOK_MARGIN_Y,margin_y);
    if (error == ESP_OK && edges != s_book_edges) error = nvs_set_u32(h, NVS_KEY_BOOK_EDGES, edges);
    LAYOUT_PUT(NVS_KEY_BOOK_LINE,book_reader_legacy_line(line));
    LAYOUT_PUT(NVS_KEY_BOOK_LINE_FULL,line-100);
    LAYOUT_PUT(NVS_KEY_BOOK_PARA,book_reader_legacy_paragraph(paragraph));
    LAYOUT_PUT(NVS_KEY_BOOK_PARA_FULL,paragraph+100);
#undef LAYOUT_PUT
    if(error==ESP_OK)error=nvs_commit(h);
    nvs_close(h);
    if(error!=ESP_OK)return false;
    s_book_px=px;s_book_margin=margin;s_book_margin_y=margin_y;s_book_line=line;s_book_para=paragraph;
    s_book_edges = edges;
    return true;
}
uint8_t app_settings_shelf_style(void) { return s_shelf_style; }
void app_settings_set_shelf_style(uint8_t style) {
    if (style < 1 || style > 6) return;
    if (style == 3 || style == 4) style = 2;
    if (s_shelf_style == style) return;
    if(shelf_preference_put(NVS_KEY_SHELF_STYLE,style))s_shelf_style=style;
}
const char* app_settings_books_dir(void) { return s_books_dir; }
const char* app_settings_fonts_dir(void) { return s_fonts_dir; }
bool app_settings_set_books_dir(const char* path) { return set_media_dir(s_books_dir,NVS_KEY_BOOKS_DIR,path); }
bool app_settings_set_fonts_dir(const char* path) { return set_media_dir(s_fonts_dir,NVS_KEY_FONTS_DIR,path); }

#include "settings_layout_presets.inc"

#ifndef APP_SETTINGS_BACKUP_ROOT
#define APP_SETTINGS_BACKUP_ROOT "/sdcard"
#endif
// 新版本统一写同一个备份名；两板旧名仍可恢复，同一张卡可直接换板。
// New builds share one backup name; both boards' legacy names stay restorable so one card can move.
#define BACKUP_FILE APP_SETTINGS_BACKUP_ROOT "/Kiikoread-settings.backup"
#define BACKUP_TEMP APP_SETTINGS_BACKUP_ROOT "/Kiikoread-settings.backup.tmp"
#define BACKUP_PREVIOUS APP_SETTINGS_BACKUP_ROOT "/Kiikoread-settings.backup.previous"
// 恢复顺序：统一名 → 本板旧名 → 另一板旧名；每个名字先主文件再 .previous。
// Restore order: unified, this board's legacy, the other board's legacy; primary before .previous.
#define BACKUP_LEGACY_OWN APP_SETTINGS_BACKUP_ROOT "/Pico-settings.backup"
#define BACKUP_LEGACY_OWN_PREVIOUS APP_SETTINGS_BACKUP_ROOT "/Pico-settings.backup.previous"
#define BACKUP_LEGACY_OTHER APP_SETTINGS_BACKUP_ROOT "/Metalio-S31-settings.backup"
#define BACKUP_LEGACY_OTHER_PREVIOUS APP_SETTINGS_BACKUP_ROOT "/Metalio-S31-settings.backup.previous"
static const char *const BACKUP_RESTORE_FILES[] = {
    BACKUP_FILE, BACKUP_PREVIOUS,
    BACKUP_LEGACY_OWN, BACKUP_LEGACY_OWN_PREVIOUS,
    BACKUP_LEGACY_OTHER, BACKUP_LEGACY_OTHER_PREVIOUS,
};

// All fields are bytes, so the v1 disk layout is independent of structure padding.
// 所有字段均为字节，v1 磁盘格式不依赖编译器的结构体填充。
typedef struct {
    char magic[8];
    uint8_t flags[17];
    char font[FONT_PATH_MAX];
    char system_font[FONT_PATH_MAX];
    char wallpaper[288];
    char books_dir[MEDIA_DIR_MAX];
    char fonts_dir[MEDIA_DIR_MAX];
    uint8_t checksum[4];
} settings_backup_v1_t;

typedef struct {
    char device_name[64];
    char avatar[288];
    char status_signature[96];
    uint8_t home_full_refresh;
    uint8_t checksum[4];
} settings_backup_profile_t;

typedef struct {
    read_pico_transfer_wifi_backup_t credentials;
    uint8_t checksum[4];
} settings_backup_wifi_t;

// PICOSETA为第10版八字节标识；映射块独立校验，不改旧网络/阅读数据块。
// PICOSETA is the eight-byte v10 identifier; independently check mappings without changing old network/history blocks.
typedef struct { uint8_t actions[3], checksum[4]; } settings_backup_keys_t;
static uint32_t backup_keys_checksum(const settings_backup_keys_t *keys) {
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < 3; ++i) hash = (hash ^ keys->actions[i]) * 16777619u;
    return hash;
}
static bool backup_keys_valid(const settings_backup_keys_t *keys) {
    uint32_t stored = 0;
    for (unsigned i = 0; i < 4; ++i) stored |= (uint32_t)keys->checksum[i] << (8 * i);
    for (unsigned i = 0; i < 3; ++i) if (keys->actions[i] >= APP_READER_KEY_COUNT) return false;
    return stored == backup_keys_checksum(keys);
}

typedef struct { uint8_t action, checksum[4]; } settings_backup_hold_t;
static uint32_t backup_hold_checksum(const settings_backup_hold_t *hold) {
    return (2166136261u ^ hold->action) * 16777619u;
}
static bool backup_hold_valid(const settings_backup_hold_t *hold) {
    uint32_t stored = 0;
    for (unsigned i = 0; i < 4; ++i) stored |= (uint32_t)hold->checksum[i] << (8 * i);
    return hold->action < APP_READER_KEY_COUNT && stored == backup_hold_checksum(hold);
}
// v26复用五字节校验块保存阅读线预设，不改变旧字段偏移。/ V26 seals the guide preset in five bytes without moving legacy fields.

static bool backup_guide_valid(const settings_backup_hold_t *guide) {
    uint32_t sum=0;for(unsigned i=0;i<4;++i)sum|=(uint32_t)guide->checksum[i]<<(8*i);
    return book_rule_saved_valid(guide->action)&&sum==backup_hold_checksum(guide);
}
// v12 追加独立校验的微调块，保留旧字段偏移与旧备份读取。/ V12 appends a sealed adjustment block, preserving legacy fields and readers.
typedef struct { uint8_t encoded, checksum[4]; } settings_backup_indent_adjust_t;
static uint32_t backup_indent_adjust_checksum(const settings_backup_indent_adjust_t *adjust) {
    return (2166136261u ^ adjust->encoded) * 16777619u;
}
static bool backup_indent_adjust_valid(const settings_backup_indent_adjust_t *adjust) {
    uint32_t stored = 0;
    for (unsigned i = 0; i < 4; ++i) stored |= (uint32_t)adjust->checksum[i] << (8 * i);
    return adjust->encoded <= 200 && stored == backup_indent_adjust_checksum(adjust);
}
// v13 adds a checked reading-weight block; older backups restore native strokes.
typedef struct { uint8_t encoded, checksum[4]; } settings_backup_weight_t;
static uint32_t backup_weight_checksum(const settings_backup_weight_t *weight) {
    return (2166136261u ^ weight->encoded) * 16777619u;
}
static bool backup_weight_valid(const settings_backup_weight_t *weight) {
    uint32_t stored = 0;
    for (unsigned i = 0; i < 4; ++i) stored |= (uint32_t)weight->checksum[i] << (8 * i);
    return (weight->encoded <= 4 || (weight->encoded>=128&&weight->encoded<=192)) && stored == backup_weight_checksum(weight);
}
typedef struct { char path[288]; uint8_t checksum[4]; } settings_backup_background_t;
static uint32_t backup_background_checksum(const settings_backup_background_t *background) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof(background->path); ++i) hash = (hash ^ (uint8_t)background->path[i]) * 16777619u;
    return hash;
}
static bool backup_image_checksum_valid(const settings_backup_background_t *background) {
    uint32_t stored = 0;
    for (unsigned i = 0; i < 4; ++i) stored |= (uint32_t)background->checksum[i] << (i * 8);
    return strnlen(background->path, sizeof(background->path)) < sizeof(background->path) &&
        stored == backup_background_checksum(background);
}
typedef struct { uint8_t component, minutes, checksum[4]; } settings_backup_home_t;
static uint32_t backup_home_checksum(const settings_backup_home_t *v) {
    return ((2166136261u ^ v->component) * 16777619u ^ v->minutes) * 16777619u;
}
static bool backup_home_valid(const settings_backup_home_t *v) {
    uint32_t crc = 0;
    for (unsigned i = 0; i < 4; ++i) crc |= (uint32_t)v->checksum[i] << (8*i);
    return v->component < APP_HOME_COMPONENT_COUNT && v->minutes >= 5 && v->minutes <= 180 && !(v->minutes % 5) && crc == backup_home_checksum(v);
}
static unsigned backup_version(const settings_backup_v1_t *backup) {
    if (memcmp(backup->magic, "PICOSET", 7)) return 0;
    unsigned char c = backup->magic[7];
    return c >= '1' && c <= '9' ? c - '0' : c >= 'A' && c <= 'V' ? c - 'A' + 10 : 0;
}

static void backup_erase_secret(void *ptr, size_t size) {
    volatile uint8_t *bytes = ptr;
    while (size--) *bytes++ = 0;
}

static uint32_t backup_wifi_checksum(const settings_backup_wifi_t *wifi) {
    const uint8_t *bytes = (const uint8_t *)wifi;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < offsetof(settings_backup_wifi_t, checksum); ++i)
        hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

static void backup_wifi_seal(settings_backup_wifi_t *wifi) {
    uint32_t hash = backup_wifi_checksum(wifi);
    for (int i = 0; i < 4; ++i) wifi->checksum[i] = (uint8_t)(hash >> (i * 8));
}

static bool backup_wifi_valid(const settings_backup_wifi_t *wifi) {
    uint32_t stored = 0;
    for (int i = 0; i < 4; ++i) stored |= (uint32_t)wifi->checksum[i] << (i * 8);
    return stored == backup_wifi_checksum(wifi) &&
           read_pico_transfer_wifi_backup_valid(&wifi->credentials);
}

enum {
    BK_SLEEP, BK_PICKUP, BK_SYS_SIZE, BK_SYS_CONTRAST, BK_LOCK,
    BK_BOOK_PX, BK_SHAKE, BK_FULL_PAGES, BK_TURN, BK_POWER_TURN,
    BK_IMMERSIVE, BK_TRACKING, BK_READING_LINE, BK_LINE_SPACING,
    BK_MARGIN, BK_PARAGRAPH, BK_SHELF,
};

static uint32_t backup_checksum(const settings_backup_v1_t *backup) {
    const uint8_t *data = (const uint8_t *)backup;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < offsetof(settings_backup_v1_t, checksum); ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static uint32_t backup_indent_checksum(const settings_backup_v1_t *backup, uint8_t indent) {
    const uint8_t *data = (const uint8_t *)backup;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof(*backup); ++i) hash = (hash ^ data[i]) * 16777619u;
    return (hash ^ indent) * 16777619u;
}
static uint32_t backup_rule_offset_checksum(const settings_backup_v1_t *backup, uint8_t indent,
                                            uint8_t rule_offset) {
    return (backup_indent_checksum(backup, indent) ^ rule_offset) * 16777619u;
}
static uint32_t backup_shutdown_checksum(const settings_backup_v1_t *backup, uint8_t indent,
                                         uint8_t rule_offset, uint8_t staged_shutdown) {
    return (backup_rule_offset_checksum(backup, indent, rule_offset) ^ staged_shutdown) * 16777619u;
}
static uint32_t backup_profile_checksum(const settings_backup_v1_t *backup, uint8_t indent,
                                        uint8_t rule_offset, uint8_t staged_shutdown,
                                        const settings_backup_profile_t *profile) {
    uint32_t hash = backup_shutdown_checksum(backup, indent, rule_offset, staged_shutdown);
    const uint8_t *data = (const uint8_t *)profile;
    for (size_t i = 0; i < offsetof(settings_backup_profile_t, checksum); ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static void backup_seal(settings_backup_v1_t *backup) {
    uint32_t value = backup_checksum(backup);
    for (int i = 0; i < 4; ++i) backup->checksum[i] = (uint8_t)(value >> (i * 8));
}

static bool backup_card_ready(void) {
    read_pico_sd_info_t info = {0};
    return read_pico_sd_get_info(&info) == ESP_OK && info.mounted;
}

// 备份先写进调用方给的流：TF 卡和内存导出共用同一份字节。
// Write into a caller-owned stream so the card and memory exports share one byte layout.
#include "settings_backup_extensions.inc"

static esp_err_t backup_write_stream(FILE *file, bool rotate, bool compatible) {
    settings_backup_v1_t backup = {0};
    memcpy(backup.magic, compatible ? "PICOSETP" : "PICOSETV", sizeof(backup.magic));
    uint8_t *f = backup.flags;
    f[BK_SLEEP] = s_sleep;
    f[BK_PICKUP] = s_pickup_wake;
    f[BK_SYS_SIZE] = s_system_size;
    f[BK_SYS_CONTRAST] = app_settings_system_contrast();
    f[BK_LOCK] = compatible && s_lock_style == APP_LOCK_TICKET && s_reader_lock_style == APP_LOCK_PNG_COVER
        ? APP_LOCK_PNG_COVER : s_lock_style <= APP_LOCK_COLLAGE ? s_lock_style : APP_LOCK_TICKET;
    f[BK_BOOK_PX] = compatible && s_book_px>90 ? 90 : s_book_px;
    // v15复用已退役的晃动标志保存关闭抗锯齿；旧备份始终恢复开启。
    // v15 reuses the retired shake flag for disabled AA; older backups always restore AA on.
    f[BK_SHAKE] = s_book_antialias ? 0 : 1;
    f[BK_FULL_PAGES] = compatible && s_reader_full_pages == 20 ? 15 : s_reader_full_pages;
    f[BK_TURN] = s_reader_turn_effect;
    f[BK_POWER_TURN] = s_reader_power_turn;
    // v22：独立入口与沉浸位，保留固定布局与旧版读取。/ Independent entry/immersion bits; retain layout and legacy decoding.
    f[BK_IMMERSIVE] = (uint8_t)s_reader_immersive + 2*(uint8_t)s_reader_default_fullscreen + 4*(uint8_t)s_reader_equal_margins;
    f[BK_TRACKING] = s_book_tracking;
    // v21把范围与样式封在同一校验字段，旧版本0..2始终跟随文字。
    // V21 seals span and style together; legacy0..2 always follow text.
    f[BK_READING_LINE] = s_book_reading_line + (s_book_rule_full ? 3 : 0);
    f[BK_LINE_SPACING] = compatible ? book_reader_legacy_line(s_book_line) : s_book_line-100;
    f[BK_MARGIN] = compatible && s_book_vertical ? s_book_margin_y : s_book_margin;
    f[BK_PARAGRAPH] = compatible ? book_reader_legacy_paragraph(s_book_para) : s_book_para+100;
    f[BK_SHELF] = s_shelf_style;
    strlcpy(backup.font, !strcmp(s_font, "builtin") ? "" : s_font, sizeof(backup.font));
    strlcpy(backup.system_font, s_system_font, sizeof(backup.system_font));
    strlcpy(backup.wallpaper, s_wallpaper, sizeof(backup.wallpaper));
    strlcpy(backup.books_dir, s_books_dir, sizeof(backup.books_dir));
    strlcpy(backup.fonts_dir, s_fonts_dir, sizeof(backup.fonts_dir));
    backup_seal(&backup);
    uint8_t idle_index = s_auto_lock_minutes == 1 ? 1 : s_auto_lock_minutes == 5 ? 2 : s_auto_lock_minutes == 10 ? 3 : 0;
    uint8_t extension[7] = {s_book_indent, s_book_rule_offset, (s_staged_shutdown ? 1 : 0) | (idle_index << 1) | ((uint8_t)s_main_refresh << 3)};
    uint32_t extension_hash = backup_shutdown_checksum(&backup, s_book_indent,
                                                        s_book_rule_offset, extension[2]);
    for (int i = 0; i < 4; ++i) extension[i + 3] = (uint8_t)(extension_hash >> (i * 8));
    settings_backup_profile_t profile = {0};
    strlcpy(profile.device_name, s_device_name, sizeof(profile.device_name));
    strlcpy(profile.avatar, s_avatar, sizeof(profile.avatar));
    strlcpy(profile.status_signature, s_status_signature, sizeof(profile.status_signature));
    // v5 及之后复用此字段的预留位；v7 在其后追加 WiFi 与阅读资料。
    // V5+ use reserved bits here; v7 appends WiFi/reading records, and v9 stores main mode in the extension.
    profile.home_full_refresh = (s_home_full_refresh ? 1 : 0) |
                                (s_reader_hide_images ? 2 : 0) |
                                (s_shelf_recent_sort ? 4 : 0) |
                                (s_ble_turner ? 8 : 0) |
                                (s_reader_hold_refresh ? 16 : 0) |
                                (s_reader_vertical_turn ? 32 : 0) |
                                (s_clock_12h ? 64 : 0) |
                                (app_settings_main_fast_refresh() ? 128 : 0);
    uint32_t profile_hash = backup_profile_checksum(&backup, extension[0], extension[1], extension[2], &profile);
    for (int i = 0; i < 4; ++i) profile.checksum[i] = (uint8_t)(profile_hash >> (i * 8));

    settings_backup_keys_t keys = {0};
    memcpy(keys.actions, s_reader_keys, sizeof(keys.actions));
    uint32_t keys_hash = backup_keys_checksum(&keys);
    for (unsigned i = 0; i < 4; ++i) keys.checksum[i] = (uint8_t)(keys_hash >> (8 * i));
    settings_backup_hold_t hold = {.action = s_reader_hold_action};
    uint32_t hold_hash = backup_hold_checksum(&hold);
    for (unsigned i = 0; i < 4; ++i) hold.checksum[i] = (uint8_t)(hold_hash >> (8 * i));
    settings_backup_indent_adjust_t adjust = {.encoded = s_book_indent_adjust};
    uint32_t adjust_hash = backup_indent_adjust_checksum(&adjust);
    for (unsigned i = 0; i < 4; ++i) adjust.checksum[i] = (uint8_t)(adjust_hash >> (8 * i));
    settings_backup_weight_t weight = {.encoded = 128+s_book_weight_fine+APP_BOOK_WEIGHT_FINE_MAX};
    uint32_t weight_hash = backup_weight_checksum(&weight);
    for (unsigned i = 0; i < 4; ++i) weight.checksum[i] = (uint8_t)(weight_hash >> (8 * i));
    settings_backup_wifi_t wifi = {0};
    esp_err_t wifi_err = read_pico_transfer_export_wifi_backup(&wifi.credentials);
    // 没存过网络时导出返回未找到；备份仍可用，只是一条 WiFi 记录都不带。
    // An unconfigured device reports not-found; keep the backup usable without a WiFi record.
    if (wifi_err == ESP_ERR_NOT_FOUND || wifi_err == ESP_ERR_NVS_NOT_FOUND) {
        memset(&wifi, 0, sizeof(wifi));
        wifi_err = ESP_OK;
    }
    if (wifi_err != ESP_OK) { backup_erase_secret(&wifi, sizeof(wifi)); fclose(file); return wifi_err; }
    backup_wifi_seal(&wifi);
    settings_backup_background_t background = {0};
    strlcpy(background.path, s_book_background, sizeof(background.path));
    uint32_t background_hash = backup_background_checksum(&background);
    for (unsigned i = 0; i < 4; ++i) background.checksum[i] = (uint8_t)(background_hash >> (8 * i));

    bool ok = fwrite(&backup, 1, sizeof(backup), file) == sizeof(backup);
    if (ok) ok = fwrite(extension, 1, sizeof(extension), file) == sizeof(extension);
    if (ok) ok = fwrite(&profile, 1, sizeof(profile), file) == sizeof(profile);
    if (ok) ok = fwrite(&keys, 1, sizeof(keys), file) == sizeof(keys);
    if (ok) ok = fwrite(&hold, 1, sizeof(hold), file) == sizeof(hold);
    if (ok) ok = fwrite(&adjust, 1, sizeof(adjust), file) == sizeof(adjust);
    if (ok) ok = fwrite(&weight, 1, sizeof(weight), file) == sizeof(weight);
    if (ok) ok = fwrite(&wifi, 1, sizeof(wifi), file) == sizeof(wifi);
    if (ok) ok = fwrite(&background, 1, sizeof(background), file) == sizeof(background);
    settings_backup_home_t home = {.component=s_home_component, .minutes=s_home_goal_minutes};
    uint32_t home_hash = backup_home_checksum(&home);
    for (unsigned i = 0; i < 4; ++i) home.checksum[i] = home_hash >> (8*i);
    if (ok) ok = fwrite(&home, 1, sizeof(home), file) == sizeof(home);
    settings_backup_background_t bookmark = {0};
    strlcpy(bookmark.path,s_bookmark,sizeof(bookmark.path));
    uint32_t bookmark_hash=backup_background_checksum(&bookmark);
    for(unsigned i=0;i<4;++i)bookmark.checksum[i]=bookmark_hash>>(8*i);
    if(ok)ok=fwrite(&bookmark,1,sizeof(bookmark),file)==sizeof(bookmark);
    backup_erase_secret(&wifi, sizeof(wifi));
    reader_controls_config_t controls=*app_settings_reader_controls();
    if(ok)ok=fwrite(&controls,1,sizeof(controls),file)==sizeof(controls);
    settings_backup_shelf_t shelf=backup_shelf_make(s_shelf_order,s_shelf_badges);
    if(ok)ok=fwrite(&shelf,1,sizeof(shelf),file)==sizeof(shelf);
    settings_backup_hold_t guide={.action=s_book_rule_saved};
    uint32_t guide_hash=backup_hold_checksum(&guide);
    for(unsigned i=0;i<4;++i)guide.checksum[i]=guide_hash>>(8*i);
    if(ok && !compatible)ok=fwrite(&guide,1,sizeof(guide),file)==sizeof(guide);
    if (ok && !compatible) {
        uint32_t edges[] = {s_book_edges, ~s_book_edges};
        const uint8_t nav[] = {(uint8_t)s_nav_style, (uint8_t)~s_nav_style};
        ok = backup_extra_write(file) && fwrite(edges, sizeof(edges), 1, file) == 1 &&
             fwrite(nav, sizeof(nav), 1, file) == 1;
    }

    if (ok) ok = book_history_backup_write(file) == ESP_OK;
    if (ok) ok = fflush(file) == 0;
    // memstream 没有文件描述符；只有卡上的文件需要 fsync。
    // A memstream has no descriptor; only the card file needs fsync.
    if (ok && fileno(file) >= 0) ok = fsync(fileno(file)) == 0;
    if (fclose(file) != 0) ok = false;
    if (!rotate) return ok ? ESP_OK : ESP_FAIL;
    bool rotated = false;
    if (ok && remove(BACKUP_PREVIOUS) != 0 && errno != ENOENT) ok = false;
    if (ok && rename(BACKUP_FILE, BACKUP_PREVIOUS) == 0) rotated = true;
    else if (ok && errno != ENOENT) ok = false;
    if (ok && rename(BACKUP_TEMP, BACKUP_FILE) != 0) ok = false;
    if (!ok && rotated) (void)rename(BACKUP_PREVIOUS, BACKUP_FILE);
    // Retain the last complete interchange generation for corruption recovery.
    if (!ok) { if (rotate) (void)remove(BACKUP_TEMP); return ESP_FAIL; }
    return ESP_OK;
}

#include "settings_backup_pair.inc"

esp_err_t app_settings_backup_save(void) {
    if (!backup_card_ready()) return ESP_ERR_INVALID_STATE;
    FILE *file = fopen(BACKUP_FULL_TEMP, "wb");
    if (!file) return ESP_FAIL;
    esp_err_t error = backup_write_stream(file, false, false);
    if (error != ESP_OK) return error;
    file = fopen(BACKUP_TEMP, "wb");
    if (!file) return ESP_FAIL;
    error = backup_write_stream(file, true, true);
    if (error == ESP_OK) error = backup_pair_commit();
    return error;
}

// 内存导出：调用方拿到 malloc 的整段字节，长度由接收端随会话带过来。
// Memory export: the caller owns the malloc'ed stream; the receiver learns its length
// from the session announcement.
esp_err_t app_settings_sync_export(uint8_t **data, size_t *length) {
    if (!data || !length) return ESP_ERR_INVALID_ARG;
    *data = NULL;
    *length = 0;
    char *buffer = NULL;
    size_t size = 0;
    FILE *file = open_memstream(&buffer, &size);
    if (!file) return ESP_ERR_NO_MEM;
    esp_err_t error = backup_write_stream(file, false, false);
    if (error != ESP_OK || !buffer || !size) { free(buffer); return error == ESP_OK ? ESP_FAIL : error; }
    *data = (uint8_t *)buffer;
    *length = size;
    return ESP_OK;
}

static bool backup_path_valid(const char *path, size_t capacity) {
    size_t len = strnlen(path, capacity);
    if (len == capacity) return false;
    if (!len) return true;
    if (strncmp(path, "/sdcard/", 8) || !path[8]) return false;
    for (size_t i = 8; i < len; ++i)
        if ((unsigned char)path[i] < 32 || path[i] == '\\' || path[i] == ':') return false;
    for (const char *part = path + 8; *part;) {
        const char *end = strchr(part, '/');
        size_t n = end ? (size_t)(end - part) : strlen(part);
        if (!n || (n == 1 && part[0] == '.') || (n == 2 && part[0] == '.' && part[1] == '.')) return false;
        if (!end) break;
        part = end + 1;
    }
    return true;
}

static bool backup_valid(const settings_backup_v1_t *backup) {
    const uint8_t *f = backup->flags;
    uint32_t checksum = 0;
    for (int i = 0; i < 4; ++i) checksum |= (uint32_t)backup->checksum[i] << (i * 8);
    if (!backup_version(backup) || checksum != backup_checksum(backup)) return false;
    if (f[BK_SLEEP] > APP_SLEEP_OFF || f[BK_PICKUP] > 1 ||
        f[BK_SYS_SIZE] < 100 || f[BK_SYS_SIZE] > 200 || f[BK_SYS_SIZE] % 10 ||
        f[BK_SYS_CONTRAST] < 100 || f[BK_SYS_CONTRAST] > 140 || f[BK_SYS_CONTRAST] % 10 ||
        f[BK_LOCK] > 3 || f[BK_BOOK_PX] < (backup_version(backup)>=27 ? BOOK_READER_PX_MIN : 18) || f[BK_BOOK_PX] > (backup_version(backup)>=27 ? BOOK_READER_PX_MAX : 90) ||
        f[BK_SHAKE] > 1 || (f[BK_FULL_PAGES] != 0 && f[BK_FULL_PAGES] != 5 &&
                            f[BK_FULL_PAGES] != 10 && f[BK_FULL_PAGES] != 15 && f[BK_FULL_PAGES] != 20 &&
                            f[BK_FULL_PAGES] != 30) ||
        f[BK_TURN] > 3 || f[BK_POWER_TURN] > 1 || f[BK_IMMERSIVE] > (backup_version(backup)>=23 ? 7 : backup_version(backup)>=22 ? 3 : 1) ||
        f[BK_TRACKING] > (backup_version(backup)>=20 ? APP_BOOK_TRACK_COUNT-1 : backup_version(backup)==19 ? 20 : 4) || f[BK_READING_LINE] > (backup_version(backup) >= 21 ? 5 : 2) ||
        (backup_version(backup)>=27 ? f[BK_LINE_SPACING]>200 : f[BK_LINE_SPACING]<110 || f[BK_LINE_SPACING]>150) ||
        f[BK_MARGIN] > (backup_version(backup)>=28 ? 48 : 60) ||
        (backup_version(backup)>=27 ? f[BK_PARAGRAPH]>200 || f[BK_PARAGRAPH]%10 : backup_version(backup)>=20 ?
         book_reader_legacy_paragraph(f[BK_PARAGRAPH]) != f[BK_PARAGRAPH] :
         f[BK_PARAGRAPH] > 75 || f[BK_PARAGRAPH] % 25) ||
        f[BK_SHELF] < 1 || f[BK_SHELF] > 6) return false;
    if (strnlen(backup->books_dir, sizeof(backup->books_dir)) == sizeof(backup->books_dir) ||
        strnlen(backup->fonts_dir, sizeof(backup->fonts_dir)) == sizeof(backup->fonts_dir)) return false;
    return backup_path_valid(backup->font, sizeof(backup->font)) &&
           backup_path_valid(backup->system_font, sizeof(backup->system_font)) &&
           backup_path_valid(backup->wallpaper, sizeof(backup->wallpaper)) &&
           valid_media_dir(backup->books_dir) && valid_media_dir(backup->fonts_dir);
}

static bool backup_file_exists(const char *path, bool directory) {
    struct stat st;
    return stat(path, &st) == 0 && (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}

// 应用一个只读备份流：卡上的文件与内存里收到的一段字节走同一条校验/写入路径。
// Apply one read-only backup stream; the card file and the received memory block share
// this validation and write path.
static esp_err_t backup_apply_stream_raw(FILE *file, bool apply) {
    settings_backup_v1_t backup;
    bool ok = fread(&backup, 1, sizeof(backup), file) == sizeof(backup);
    unsigned version = ok ? backup_version(&backup) : 0;
    settings_backup_hold_t hold = {.action = APP_READER_KEY_HOME};
    uint8_t indent = 2, rule_offset = 4, staged_shutdown = 0;
    settings_backup_indent_adjust_t adjust = {.encoded = 20};
    settings_backup_weight_t weight = {.encoded = 2};
    settings_backup_profile_t profile = {.device_name = "kiikoread"};
    settings_backup_keys_t keys = {.actions = {APP_READER_KEY_PREV, APP_READER_KEY_TOOLS, APP_READER_KEY_NEXT}};
    settings_backup_wifi_t wifi = {0};
    bool has_wifi = false;
    settings_backup_background_t background = {0}, bookmark = {0};
    settings_backup_home_t home = {.component=APP_HOME_FOLDER, .minutes=30};
    app_main_refresh_mode_t main_refresh = APP_MAIN_REFRESH_NORMAL;
    if (ok && !memcmp(backup.magic, "PICOSET2", 8)) {
        uint8_t extension[5];
        ok = fread(extension, 1, sizeof(extension), file) == sizeof(extension);
        if (ok) {
            indent = extension[0];
            uint32_t stored = 0;
            for (int i = 0; i < 4; ++i) stored |= (uint32_t)extension[i + 1] << (i * 8);
            ok = indent <= 3 && stored == backup_indent_checksum(&backup, indent);
        }
    } else if (ok && !memcmp(backup.magic, "PICOSET3", 8)) {
        uint8_t extension[6];
        ok = fread(extension, 1, sizeof(extension), file) == sizeof(extension);
        if (ok) {
            indent = extension[0]; rule_offset = extension[1];
            uint32_t stored = 0;
            for (int i = 0; i < 4; ++i) stored |= (uint32_t)extension[i + 2] << (i * 8);
            ok = indent <= 3 && rule_offset <= 8 &&
                 stored == backup_rule_offset_checksum(&backup, indent, rule_offset);
        }
    } else if (ok && (version >= 4)) {
        uint8_t extension[7];
        ok = fread(extension, 1, sizeof(extension), file) == sizeof(extension);
        if (ok) {
            indent = extension[0]; rule_offset = extension[1]; staged_shutdown = extension[2];
            uint32_t stored = 0;
            for (int i = 0; i < 4; ++i) stored |= (uint32_t)extension[i + 3] << (i * 8);
            ok = indent <= 3 && rule_offset <= 8 && staged_shutdown <= ((version >= 9) ? 23 : !memcmp(backup.magic, "PICOSET8", 8) ? 7 : 1) &&
                 stored == backup_shutdown_checksum(&backup, indent, rule_offset, staged_shutdown);
        }
        if (ok && (version >= 5)) {
            ok = fread(&profile, 1, sizeof(profile), file) == sizeof(profile);
            if (ok) {
                uint32_t stored = 0;
                for (int i = 0; i < 4; ++i) stored |= (uint32_t)profile.checksum[i] << (i * 8);
                ok = stored == backup_profile_checksum(&backup, indent, rule_offset,
                                                        staged_shutdown, &profile) &&
                     strnlen(profile.device_name, sizeof(profile.device_name)) < sizeof(profile.device_name) &&
                     profile.device_name[0] &&
                     strnlen(profile.status_signature, sizeof(profile.status_signature)) < sizeof(profile.status_signature) &&
                     // 位6仍忽略旧实验模式；v9 在校验扩展内保存三种主页刷新模式。/ Bit 6 still ignores the retired experiment; v9 stores all three main modes in its checked extension.
                     backup_path_valid(profile.avatar, sizeof(profile.avatar));
            }
        }
    }
    if (ok && (version >= 9)) main_refresh = (app_main_refresh_mode_t)(staged_shutdown >> 3);
    else if (ok && (profile.home_full_refresh & 128)) main_refresh = APP_MAIN_REFRESH_FAST;
    if (ok && version >= 10)
        ok = fread(&keys, 1, sizeof(keys), file) == sizeof(keys) && backup_keys_valid(&keys);
    if (ok && version >= 11)
        ok = fread(&hold, 1, sizeof(hold), file) == sizeof(hold) && backup_hold_valid(&hold);
    if (ok && version >= 12)
        ok = fread(&adjust, 1, sizeof(adjust), file) == sizeof(adjust) && backup_indent_adjust_valid(&adjust);
    if (ok && version >= 13)
        ok = fread(&weight, 1, sizeof(weight), file) == sizeof(weight) && backup_weight_valid(&weight) && (version>=17 || weight.encoded<=4);
    long history_position = -1;
    has_wifi = ok && version >= 7;
    if (has_wifi) ok = fread(&wifi, 1, sizeof(wifi), file) == sizeof(wifi) && backup_wifi_valid(&wifi);
    if (ok && version >= 14) ok = fread(&background, 1, sizeof(background), file) == sizeof(background) &&
        backup_image_checksum_valid(&background) &&
        (!strcmp(background.path, "@builtin/wide-frame") ||
         ((!background.path[0] || !strncmp(background.path, "/sdcard/pictures/", 17)) &&
          backup_path_valid(background.path, sizeof(background.path))));
    if (ok && version >= 16) ok = fread(&home, 1, sizeof(home), file) == sizeof(home) && backup_home_valid(&home);
    if(ok && version>=18)ok=fread(&bookmark,1,sizeof(bookmark),file)==sizeof(bookmark)&&
        backup_image_checksum_valid(&bookmark) && backup_path_valid(bookmark.path, sizeof(bookmark.path)) &&
        (!bookmark.path[0] || book_lock_bookmark_source_supported(bookmark.path));
    reader_controls_config_t controls=reader_controls_defaults(KIIKO_BOARD_METALIO47);
    if(ok&&version>=24)ok=fread(&controls,1,sizeof(controls),file)==sizeof(controls)&&reader_controls_valid(&controls);
    reader_controls_normalize(&controls);
    settings_backup_shelf_t shelf=backup_shelf_make((profile.home_full_refresh&4)?1:0,true);
    if(ok&&version>=25)ok=fread(&shelf,1,sizeof(shelf),file)==sizeof(shelf)&&backup_shelf_valid(&shelf);
    settings_backup_hold_t guide={0};
    if(ok&&version>=26)ok=fread(&guide,1,sizeof(guide),file)==sizeof(guide)&&backup_guide_valid(&guide);
    settings_backup_extra_t extra = {0};
    if (ok) ok = backup_extra_read(file, version >= 30 ? 29 : version, &extra);
    uint32_t edges[2] = {0};
    if (ok && version >= 30)
        ok = fread(edges, sizeof(edges), 1, file) == 1 && edges[0] == ~edges[1] &&
             reader_edges_valid(edges[0]) &&
             edge_pair_projection(edges[0], READER_EDGE_LEFT) == backup.flags[BK_MARGIN] &&
             edge_pair_projection(edges[0], READER_EDGE_TOP) == extra.margin_y;
    uint8_t nav[2] = {0};
    if (ok && version >= 31)
        ok = fread(nav, sizeof(nav), 1, file) == 1 && nav[0] < APP_NAV_STYLE_COUNT &&
             (nav[0] ^ nav[1]) == 0xff;

    bool has_history = ok && version >= 6;
    if (has_history) {
        history_position = ftell(file);
        ok = history_position >= 0 && book_history_backup_validate(file);
    } else if (ok) ok = fgetc(file) == EOF && !ferror(file);
    if (!ok || !backup_valid(&backup)) {
        backup_erase_secret(&wifi, sizeof(wifi));
        return ESP_ERR_INVALID_RESPONSE;
    }

    if (!apply) { backup_erase_secret(&wifi, sizeof(wifi)); return ESP_OK; }
    int restored_line=version>=27 ? (int)backup.flags[BK_LINE_SPACING]+100 : backup.flags[BK_LINE_SPACING];
    int restored_para=version>=27 ? (int)backup.flags[BK_PARAGRAPH]-100 :
        app_settings_book_paragraph_value(app_settings_book_paragraph_level(backup.flags[BK_PARAGRAPH]));
    if(backup.flags[BK_BOOK_PX]<BOOK_READER_PX_MIN)backup.flags[BK_BOOK_PX]=BOOK_READER_PX_MIN;
    // The wire accepts Pico fast-gray; receivers without that effect use ordinary turns.
    if (backup.flags[BK_TURN] > READER_TURN_EFFECT_MAX) backup.flags[BK_TURN] = 0;
    if (backup.flags[BK_FULL_PAGES] == 20) backup.flags[BK_FULL_PAGES] = 15;

#ifdef ESP_PLATFORM
    // 先确认阅读记录可写，再改配置；避免恢复进行一半才遇到延迟挂载内存不足。
    // Preflight storage before changing settings, rather than failing midway through history restore.
    if (has_history) {
        esp_err_t storage = book_progress_prepare_storage();
        if (storage != ESP_OK) {
            backup_erase_secret(&wifi, sizeof(wifi));
            return storage;
        }
    }
#endif

    if(version<20) {
        int px=version<19?(int)backup.flags[BK_TRACKING]*2-4:(int)backup.flags[BK_TRACKING]-4;
        if(px>APP_BOOK_TRACK_MAX)px=APP_BOOK_TRACK_MAX;
        backup.flags[BK_TRACKING]=(uint8_t)(px-APP_BOOK_TRACK_MIN);
    }
    backup.flags[BK_MARGIN] = backup.flags[BK_MARGIN] > 48 ? 48 : backup.flags[BK_MARGIN];
    uint8_t margin_y = extra.margin_y;
    if (!extra.has_margin_y && s_book_vertical) {
        margin_y = backup.flags[BK_MARGIN];
        backup.flags[BK_MARGIN] = 24;
    }
    if (version < 15) backup.flags[BK_SHAKE] = 0; // 旧晃动标志不改变AA。/ Old shake flags never affect AA.
    // 已删除组件的备份仍可恢复，其余字段不受影响。/ Restore retired widget backups without rejecting other preferences.
    if (home.component == 3) home.component = APP_HOME_CLOCK;
    // The backup contains paths, not the corresponding font or image bytes.
    // 备份只含资源路径；资源已被删除时回退到安全的内建选项。
    if (backup.font[0] && !backup_file_exists(backup.font, false)) backup.font[0] = 0;
    if (backup.system_font[0] && !backup_file_exists(backup.system_font, false)) backup.system_font[0] = 0;
    if (backup.wallpaper[0] && !backup_file_exists(backup.wallpaper, false)) {
        backup.wallpaper[0] = 0;
        if (backup.flags[BK_LOCK] == 1) backup.flags[BK_LOCK] = 0;
    }
    if (!backup.wallpaper[0] && backup.flags[BK_LOCK] == 1) backup.flags[BK_LOCK] = 0;
    // 已移除的书架样式保留旧编号的读取兼容，恢复时改为默认亚克力。
    // Accept retired IDs from old backups and restore the default acrylic style.
    if (backup.flags[BK_SHELF] == 3 || backup.flags[BK_SHELF] == 4) backup.flags[BK_SHELF] = 2;
    if (profile.avatar[0] && !backup_file_exists(profile.avatar, false)) profile.avatar[0] = 0;
    if(!backup_file_exists(backup.books_dir,true))strlcpy(backup.books_dir,"/sdcard/books",sizeof(backup.books_dir));
    if(!backup_file_exists(backup.fonts_dir,true))strlcpy(backup.fonts_dir,"/sdcard/fonts",sizeof(backup.fonts_dir));

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) { backup_erase_secret(&wifi, sizeof(wifi)); return err; }
#define BACKUP_SET_U8(key, index) do { if (err == ESP_OK) err = nvs_set_u8(h, key, backup.flags[index]); } while (0)
#define BACKUP_SET_STR(key, value) do { if (err == ESP_OK) err = nvs_set_str(h, key, value); } while (0)
    for (unsigned i = 0; i < 3 && err == ESP_OK; ++i) err = nvs_set_u8(h, s_reader_key_names[i], keys.actions[i]);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_HOLD_ACTION, hold.action);
    BACKUP_SET_U8(NVS_KEY_SLEEP, BK_SLEEP);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_SHUTDOWN_MODE, staged_shutdown & 1);
    uint8_t idle_values[] = {0, 1, 5, 10};
    uint8_t idle_minutes = idle_values[(staged_shutdown >> 1) & 3];
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_AUTO_LOCK, idle_minutes);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BLE_TURNER, (profile.home_full_refresh & 8) != 0);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_HOLD_REFRESH, (profile.home_full_refresh & 16) != 0);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_VERTICAL_TURN, (profile.home_full_refresh & 32) != 0);

    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_HOME_FULL, profile.home_full_refresh & 1);
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_CLOCK_12H,(profile.home_full_refresh&64)!=0);
    if (err == ESP_OK && version >= 31) err = nvs_set_u8(h, NVS_KEY_NAV_STYLE, nav[0]);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_MAIN_REFRESH, (uint8_t)main_refresh);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_HOME_COMPONENT, home.component);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_HOME_GOAL, home.minutes);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_HIDE_IMAGES, (profile.home_full_refresh & 2) != 0);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_SHELF_RECENT, shelf.order);
    if (err == ESP_OK) err = nvs_set_str(h, NVS_KEY_DEVICE_NAME, profile.device_name);
    if (err == ESP_OK) err = nvs_set_str(h, NVS_KEY_AVATAR, profile.avatar);
    if (err == ESP_OK) err = nvs_set_str(h, NVS_KEY_STATUS_SIGNATURE, profile.status_signature);
    BACKUP_SET_U8(NVS_KEY_PICKUP, BK_PICKUP);
    BACKUP_SET_U8(NVS_KEY_SYS_SIZE, BK_SYS_SIZE);
    BACKUP_SET_U8(NVS_KEY_SYS_CONTRAST, BK_SYS_CONTRAST);
    BACKUP_SET_U8(NVS_KEY_LOCK_STYLE, BK_LOCK);
    BACKUP_SET_U8(NVS_KEY_BOOK_PX, BK_BOOK_PX);

    BACKUP_SET_U8(NVS_KEY_READER_FULL, BK_FULL_PAGES);
    // 已明确恢复的全刷频率不再触发首次迁移。/ An explicitly restored interval is already migrated.
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_FULL_OFF_MIGRATION,1);
    BACKUP_SET_U8(NVS_KEY_READER_TURN, BK_TURN);
    BACKUP_SET_U8(NVS_KEY_POWER_TURN, BK_POWER_TURN);
    if (err == ESP_OK) err = nvs_set_u8(h,NVS_KEY_IMMERSIVE,backup.flags[BK_IMMERSIVE]&1);
    if (err == ESP_OK) err = nvs_set_u8(h,NVS_KEY_DEFAULT_FULLSCREEN,version>=22 && (backup.flags[BK_IMMERSIVE]&2)!=0);
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_EQUAL_MARGINS,version>=23 && (backup.flags[BK_IMMERSIVE]&4)!=0);
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_BOOK_TRACK,192+backup.flags[BK_TRACKING]);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_INDENT, indent);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_INDENT_ADJUST, adjust.encoded);
    int fine_weight=weight.encoded<=4?((int)weight.encoded-2)*APP_BOOK_WEIGHT_SUBSTEPS:(int)weight.encoded-128-APP_BOOK_WEIGHT_FINE_MAX;
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_WEIGHT, fine_weight/APP_BOOK_WEIGHT_SUBSTEPS+2);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_WEIGHT_FINE, fine_weight+APP_BOOK_WEIGHT_FINE_MAX);
    const bool antialias = version < 15 || backup.flags[BK_SHAKE] == 0;
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_AA, antialias ? 1 : 0);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_RULE, backup.flags[BK_READING_LINE] % 3);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_RULE_FULL, version >= 21 && backup.flags[BK_READING_LINE] >= 3);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_RULE_OFFSET, rule_offset);
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_BOOK_LINE,book_reader_legacy_line(restored_line));
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_BOOK_LINE_FULL,restored_line-100);
    BACKUP_SET_U8(NVS_KEY_BOOK_MARGIN, BK_MARGIN);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_BOOK_MARGIN_Y, margin_y);
    if (err == ESP_OK) err = nvs_set_u32(h, NVS_KEY_BOOK_EDGES,
        version >= 30 ? edges[0] : reader_edges_symmetric(backup.flags[BK_MARGIN], margin_y));
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_BOOK_PARA,book_reader_legacy_paragraph(restored_para));
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_BOOK_PARA_FULL,restored_para+100);
    BACKUP_SET_U8(NVS_KEY_SHELF_STYLE, BK_SHELF);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_SHELF_V22, 1);
    if (background.path[0] && (!reader_background_path_valid(background.path) ||
        !backup_file_exists(background.path, false))) background.path[0] = 0;
    BACKUP_SET_STR(NVS_KEY_BOOK_BACKGROUND, background.path);
    BACKUP_SET_STR(NVS_KEY_FONT, backup.font);
    BACKUP_SET_STR(NVS_KEY_SYS_FONT, backup.system_font);
    if(bookmark.path[0] && !backup_file_exists(bookmark.path,false))bookmark.path[0]=0;
    const uint8_t reader_lock = bookmark.path[0] &&
        (extra.reader_lock == APP_LOCK_PNG_COVER + 1 ||
         (!extra.reader_lock && backup.flags[BK_LOCK] == APP_LOCK_PNG_COVER))
        ? APP_LOCK_PNG_COVER : APP_LOCK_TICKET;
    if (backup.flags[BK_LOCK] == APP_LOCK_PNG_COVER) backup.flags[BK_LOCK] = APP_LOCK_TICKET;
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_READER_LOCK_STYLE, reader_lock);
    BACKUP_SET_STR(NVS_KEY_BOOKMARK, bookmark.path);
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_LOCK_STYLE,backup.flags[BK_LOCK]);
    BACKUP_SET_STR(NVS_KEY_WALLPAPER, backup.wallpaper);
    BACKUP_SET_STR(NVS_KEY_BOOKS_DIR, backup.books_dir);
    BACKUP_SET_STR(NVS_KEY_FONTS_DIR, backup.fonts_dir);
#undef BACKUP_SET_U8
#undef BACKUP_SET_STR
    if(err==ESP_OK)err=nvs_set_blob(h,"rd_controls",&controls,sizeof(controls));
    if(err==ESP_OK)err=nvs_set_u8(h,"shelf_badges",shelf.badges);
    if(err==ESP_OK)err=nvs_set_u8(h,NVS_KEY_BOOK_RULE_SAVED,guide.action);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) { backup_erase_secret(&wifi, sizeof(wifi)); return err; }

    if (has_history) {
        // 同一个只读流回到阅读记录段，不再按路径重开。
        // Rewind the same read-only stream to the history section instead of reopening by path.
        esp_err_t history_err = fseek(file, history_position, SEEK_SET) == 0
            ? book_history_backup_restore(file) : ESP_FAIL;
        if (history_err != ESP_OK) { backup_erase_secret(&wifi, sizeof(wifi)); return history_err; }
    }
    if (has_wifi) {
        esp_err_t wifi_err = read_pico_transfer_import_wifi_backup(&wifi.credentials);
        backup_erase_secret(&wifi, sizeof(wifi));
        if (wifi_err != ESP_OK) return wifi_err;
    }
    return ESP_OK;
}

#include "settings_restore_transaction.inc"

esp_err_t app_settings_backup_restore(void) {
    if (!backup_card_ready()) return ESP_ERR_INVALID_STATE;
    esp_err_t error = ESP_ERR_NOT_FOUND;
    for (unsigned i=0;i<sizeof(BACKUP_RESTORE_FILES)/sizeof(BACKUP_RESTORE_FILES[0]);++i) {
        const char *path=BACKUP_RESTORE_FILES[i];
        FILE *file=fopen(path,"rb");
        if(!file)continue;
        error=backup_apply_stream(file,false);
        if(error!=ESP_OK || fseek(file,0,SEEK_SET)) {fclose(file);error=ESP_ERR_INVALID_RESPONSE;continue;}
        if(backup_pair_matches(path)) {
            FILE *full=fopen(BACKUP_FULL,"rb");
            if(full) {
                bool valid=backup_apply_stream(full,false)==ESP_OK && fseek(full,0,SEEK_SET)==0;
                if(valid){fclose(file);file=full;}else fclose(full);
            }
        }
        error=backup_apply_stream(file,true);
        if(fclose(file)&&error==ESP_OK)error=ESP_FAIL;
        break;
    }
    if(error!=ESP_OK)ESP_LOGW(TAG,"configuration restore: %s",esp_err_to_name(error));
    return error;
}

// 内存导入：对端整段字节先进只读 memstream，再走与卡上恢复相同的校验。
// Memory import: wrap the peer's bytes in a read-only memstream and validate as a card restore.
esp_err_t app_settings_sync_import(const uint8_t *data, size_t length) {
    if (!data || !length) return ESP_ERR_INVALID_ARG;
    FILE *file = fmemopen((void *)data, length, "rb");
    if (!file) return ESP_ERR_NO_MEM;
    esp_err_t error = backup_apply_stream(file, true);
    if (fclose(file) != 0 && error == ESP_OK) error = ESP_FAIL;
    if (error != ESP_OK) ESP_LOGW(TAG, "configuration restore: %s", esp_err_to_name(error));
    return error;
}

#if KIIKO_BOARD_METALIO47
app_ai_action_t app_settings_ai_short(void){return s_ai_short;}
esp_err_t app_settings_set_ai_short(app_ai_action_t action){
    if((unsigned)action>=APP_AI_ACTION_COUNT)return ESP_ERR_INVALID_ARG;
    if(action==s_ai_short)return ESP_OK;
    nvs_handle_t h;esp_err_t err=nvs_open(NVS_NS,NVS_READWRITE,&h);
    if(err!=ESP_OK)return err;
    err=nvs_set_u8(h,"ai_short",(uint8_t)action);
    if(err==ESP_OK)err=nvs_commit(h);
    nvs_close(h);if(err==ESP_OK)s_ai_short=action;return err;
}
#endif

#if KIIKO_BOARD_METALIO47
bool app_settings_fast_charge(void) { return s_fast_charge; }
void app_settings_set_fast_charge(bool on) {
    if (on == s_fast_charge) return;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_FAST_CHARGE, on ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    // 写失败保留原值，UI 重绘仍显示实际生效的档位。/ Keep the old value on write failure so repaints show the active current.
    if (err == ESP_OK) s_fast_charge = on;
}
#endif

#if KIIKO_BOARD_METALIO47
void app_settings_set_bookmark_path(const char *path) {
    const char *ext=path?strrchr(path,'.'):NULL;
    if(!path || (path[0] && (strncmp(path,"/sdcard/",8)||!ext||strcasecmp(ext,".png"))) ||
        strnlen(path,sizeof(s_bookmark))>=sizeof(s_bookmark)) return;
    nvs_handle_t h;
    if(nvs_open(NVS_NS,NVS_READWRITE,&h)!=ESP_OK)return;
    esp_err_t err=nvs_set_str(h,NVS_KEY_BOOKMARK,path);
    if(err==ESP_OK)err=nvs_commit(h);
    nvs_close(h);
    if(err==ESP_OK)strlcpy(s_bookmark,path,sizeof(s_bookmark));
}
#endif
