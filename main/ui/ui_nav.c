/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：绘制与命中四栏导航；细线图标分别表示首页、书架、文件和设置，图形来自 Lucide。
 * English: Draw and hit-test the four-tab navigation with thin-line home, books, files and settings icons from Lucide.
 * 用户增加点击反馈：共享返回键和底栏图标登记局部命中，主循环只在按下和复位推该控件。
 * User adds click feedback: register local hits for shared backs and navigation icons; the loop presents only that control on press and restoration.
 * 用户修订：所有模式把内容扫描截止到分隔线之间的8行固定为白色留白；滚动不能把列表画进这条扫描保护带。
 * User revision: every mode keeps the eight rows between content scans and the divider blank white; scrolling must not paint list content into this guard.
 * 用户修订：状态栏签名按系统字体和内建界面字体的共同安全宽度截断，阅读页复用字宽和字形缓存。
 * User revision: fit status signatures to widths safe for the system and built-in UI faces; reading reuses cached metrics and glyphs.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ui_nav.h"
#include "ui_menu.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "app_registry.h"
#include "read_pico_pmu.h"
#include "read_pico_pmu_protocol.h"
#include "read_pico_transfer.h"
#include "ui_kit.h"
#include "settings.h"
#include "ui_click_feedback.h"
#if KIIKO_PICO_RESCUE_LAYOUT
#include "esp_timer.h"
#include "setup_state.h"
static int64_t s_staged_notice_until;
static bool s_staged_notice_drawn;

void ui_nav_show_staged_progress(int64_t now_ms) {
    s_staged_notice_until = now_ms + 4000;
}

static bool staged_notice_visible(void) {
    return s_staged_notice_until > esp_timer_get_time() / 1000;
}
#endif
#if KIIKO_BOARD_METALIO47
#include "metalio_hw.h"
#else
#endif
#include "ttf_font.h"
#include "ui_font.h"

// 底栏图标盒、返回键箭头、充电闪电的边长。
// Box sizes for the bar icons, the back chevron and the charging bolt.
#define UI_NAV_TAB_ICON_PX 44
#define UI_NAV_BACK_ICON_PX 48
#define UI_NAV_BOLT_ICON_PX 26
#define UI_NAV_NETWORK_ICON_PX 28
#define UI_STATUS_TIME_PX 28
#define UI_STATUS_PERCENT_PX 28
#define UI_STATUS_SIGNATURE_PX 26
#if !KIIKO_BOARD_METALIO47
enum { UI_STATUS_BATTERY_X = UI_LOCK_WIDTH - 78, UI_STATUS_BATTERY_WIDTH = 44,
       UI_STATUS_BATTERY_HEIGHT = 22, UI_STATUS_BATTERY_INSET = 4 };
#endif

// Pico's 4 MiB application slots leave little room for repeated status paint code.
#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
static bool s_status_reading;
static struct {
    bool ready;
    char signature[96], face[TTF_FONT_PATH_MAX], chosen[TTF_FONT_PATH_MAX];
    uint16_t widths[96], digits[10], colon, percent, dash;
} s_status_metrics;
_Static_assert(UI_STATUS_TIME_PX == UI_STATUS_PERCENT_PX, "status numbers share one native metrics cache");
_Static_assert(sizeof(s_status_metrics) <= 1024, "status width metadata fits in 1 KiB");

static int status_safe_width(int px, const char *text, const char *sample) {
    int active = ui_text_fixed_context_width_px(px, text, sample);
    int builtin = ui_font_has_text(text) ? ui_font_text_width_px(px, text) : 0;
    return active > builtin ? active : builtin;
}

static void status_prepare_metrics(void) {
    if (s_status_reading) return;
    const char *signature = app_settings_status_signature();
    const char *face = ttf_font_path(), *chosen = app_settings_system_font_path();
    if (s_status_metrics.ready && !strcmp(signature, s_status_metrics.signature) &&
        !strcmp(face, s_status_metrics.face) && !strcmp(chosen, s_status_metrics.chosen)) return;
    memset(&s_status_metrics, 0, sizeof(s_status_metrics));
    snprintf(s_status_metrics.signature, sizeof(s_status_metrics.signature), "%s", signature);
    snprintf(s_status_metrics.face, sizeof(s_status_metrics.face), "%s", face);
    snprintf(s_status_metrics.chosen, sizeof(s_status_metrics.chosen), "%s", chosen);
    char prefix[96] = {0};
    const size_t length = strlen(s_status_metrics.signature);
    for (size_t n = 1; n <= length; ++n) {
        prefix[n - 1] = signature[n - 1];
        if (n < length && ((unsigned char)signature[n] & 0xc0) == 0x80) continue;
        s_status_metrics.widths[n] = status_safe_width(UI_STATUS_SIGNATURE_PX, prefix, signature);
    }
    for (int digit = 0; digit < 10; ++digit) {
        char text[] = {(char)('0' + digit), 0};
        s_status_metrics.digits[digit] = status_safe_width(UI_STATUS_TIME_PX, text, "0123456789:%-");
    }
    s_status_metrics.colon = status_safe_width(UI_STATUS_TIME_PX, ":", "0123456789:%-");
    s_status_metrics.percent = status_safe_width(UI_STATUS_PERCENT_PX, "%", "0123456789:%-");
    s_status_metrics.dash = status_safe_width(UI_STATUS_PERCENT_PX, "-", "0123456789:%-");
    ttf_status_capture(chosen[0] && !strcmp(face, chosen) && !ttf_font_is_builtin()
                        ? s_status_metrics.signature : NULL,
                       UI_STATUS_TIME_PX, UI_STATUS_SIGNATURE_PX);
    s_status_metrics.ready = true;
}

void ui_nav_status_font_context(bool reading, bool face_changed) {
    s_status_reading = reading;
    if (!reading && face_changed) s_status_metrics.ready = false;
    status_prepare_metrics();
}

static int status_number_width(const char *text) {
    if (!s_status_metrics.ready) return ui_text_fixed_width_px(UI_STATUS_TIME_PX, text);
    int width = 0;
    for (; *text; ++text) width += *text >= '0' && *text <= '9' ? s_status_metrics.digits[*text - '0']
        : *text == ':' ? s_status_metrics.colon : *text == '%' ? s_status_metrics.percent : s_status_metrics.dash;
    return width;
}

static void status_fit_signature(char *text, int width) {
    bool cached = s_status_metrics.ready && !strcmp(text, s_status_metrics.signature);
    size_t n = strlen(text);
    while (n && (cached ? s_status_metrics.widths[n]
                       : ui_text_fixed_context_width_px(UI_STATUS_SIGNATURE_PX, text, app_settings_status_signature())) > width) {
        --n;
        while (n && ((unsigned char)text[n] & 0xc0) == 0x80) --n;
        text[n] = 0;
    }
}

static void status_text(uint8_t *fb, int x, int y, int px, const char *text,
                        enum EpdFontFlags align) {
    if (!s_status_reading || !ttf_status_draw(fb, x, y, px, text, align))
        ui_text_fixed_vc(fb, x, y, px, text, align, false);
}

#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

#if KIIKO_BOARD_METALIO47
static const char *const labels[] = {"首页", "书架", "文件管理", "设置"};
#else
static bool s_back_hint_visible;
static EpdRect s_old_back;
void ui_nav_frame_begin(void) {
    s_back_hint_visible = false;
    s_old_back = (EpdRect){0};
}
bool ui_nav_back_hint_contains(int x, int y) {
    return s_back_hint_visible &&
           ui_rect_hit((EpdRect){UI_NAV_BACK_LEFT, UI_NAV_BACK_TOP, UI_NAV_BACK_WIDTH,
                               UI_LOCK_HEIGHT - UI_NAV_BACK_TOP}, x, y);
}
bool ui_nav_old_back_contains(int x, int y) {
    return s_back_hint_visible && ui_rect_hit(s_old_back, x, y);
}
bool ui_nav_back_target(uint16_t *x, uint16_t *y) {
    if (!s_old_back.width) return false;
    *x = s_old_back.x + s_old_back.width / 2;
    *y = s_old_back.y + s_old_back.height / 2;
    return true;
}
void ui_nav_draw_return_icon(uint8_t *fb, int center_x, int center_y) {
    ui_draw_icon_aa(fb, center_x, center_y, 38, UI_ICON_CORNER_DOWN_LEFT, UI_GRAY_BLACK);
}
static EpdRect page_key_rect(int key) {
    const int center = UI_LOCK_WIDTH * (2 * key + 1) / 6;
    return (EpdRect){center - 56, 1170, 112, 68};
}

int ui_nav_page_key_hit(uint16_t x, uint16_t y) {
    if (y >= UI_LOCK_HEIGHT) return -1;
    for (int key = UI_KEY_1; key <= UI_KEY_3; ++key)
        if (ui_rect_hit(page_key_rect(key), x, y)) return key;
    return -1;
}

int ui_nav_page_key_step(int key, int page, int pages) {
    if (key == UI_KEY_1 && page > 0) return page - 1;
    if (key == UI_KEY_3 && page + 1 < pages) return page + 1;
    return page;
}

static uint8_t bottom_hint_background(const uint8_t *fb) {
    // Sample the gutter outside both the content cards and the bottom keys.
    return ui_read_pixel(fb, 8, UI_NAV_BACK_TOP) * 17;
}

static uint8_t bottom_hint_key_gray(uint8_t background) {
    return background == UI_GRAY_WHITE ? UI_MAIN_MODULE_GRAY : UI_GRAY_WHITE;
}

static uint8_t paint_bottom_hint_background(uint8_t *fb) {
    const uint8_t background = bottom_hint_background(fb);
    ui_fill_rect_fast((EpdRect){0, UI_NAV_BACK_TOP, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_NAV_BACK_TOP},
                      background, fb);
    return bottom_hint_key_gray(background);
}

static void draw_page_keys(uint8_t *fb, int page, int pages, uint8_t key_gray, bool horizontal) {
    s_back_hint_visible = false;
    for (int key = UI_KEY_1; key <= UI_KEY_3; ++key) {
        const EpdRect area = page_key_rect(key);
        const int center = area.x + area.width / 2;
        ui_fill_round_rect_aa(fb, area, 16, key_gray);
        if (key == UI_KEY_2) {
            ui_nav_draw_return_icon(fb, center, 1191);
        } else {
            const bool enabled = ui_nav_page_key_step(key, page, pages) != page;
            const ui_icon_t icon = horizontal
                ? (key == UI_KEY_1 ? UI_ICON_CHEVRON_LEFT : UI_ICON_CHEVRON_RIGHT)
                : (key == UI_KEY_1 ? UI_ICON_ARROW_UP : UI_ICON_ARROW_DOWN);
            ui_draw_icon_aa(fb, center, 1191, 38, icon, enabled ? UI_GRAY_BLACK : UI_GRAY_LIGHT);
        }
    }
}

void ui_nav_draw_page_keys(uint8_t *fb, int page, int pages) {
    draw_page_keys(fb, page, pages, paint_bottom_hint_background(fb), false);
}

void ui_nav_draw_image_keys(uint8_t *fb, int page, int pages) {
    draw_page_keys(fb, page, pages, UI_GRAY_WHITE, true);
}

static void draw_back_key(uint8_t *fb, uint8_t key) {
    s_back_hint_visible = true;
    ui_fill_round_rect_aa(fb, (EpdRect){514, 1170, 112, 68}, 16, key);
    ui_nav_draw_return_icon(fb, 570, 1191);
}
void ui_nav_draw_back_hint(uint8_t *fb) {
    draw_back_key(fb, paint_bottom_hint_background(fb));
}
EpdRect ui_nav_reader_back_rect(void) {
    return (EpdRect){UI_NAV_BACK_LEFT, UI_NAV_BACK_TOP, UI_NAV_BACK_WIDTH, UI_LOCK_HEIGHT - UI_NAV_BACK_TOP};
}
void ui_nav_draw_reader_back_hint(uint8_t *fb) {
    s_old_back = ui_nav_reader_back_rect();
    ui_nav_draw_back_hint(fb);
}
void ui_nav_draw_reader_back_key(uint8_t *fb) {
    s_old_back = ui_nav_reader_back_rect();
    draw_back_key(fb, bottom_hint_key_gray(bottom_hint_background(fb)));
}
#endif
static int s_power_signature=-1000;
static unsigned status_radios(void) {
    read_pico_transfer_status_t network;
    read_pico_transfer_get_status(&network);
    return (network.wifi_enabled ? 1u : 0u) | (app_settings_ble_turner() ? 2u : 0u);
}
#if !KIIKO_BOARD_METALIO47
static int status_battery_fill_width(int percent) {
    const int max = UI_STATUS_BATTERY_WIDTH - 2 * UI_STATUS_BATTERY_INSET;
    return percent < 0 ? -1 : (max * (percent <= 100 ? percent : 100) + 99) / 100;
}
#endif

static int power_signature(unsigned radios) {
    const pmu_snapshot_t *pmu=read_pico_pmu_get();
    const int percent = pmu_battery_percent(pmu);
#if KIIKO_BOARD_METALIO47
    return (percent + 1) * 8 + (pmu_battery_charging(pmu) ? 4 : 0) + (int)radios;
#else
    const bool show_percent = app_settings_battery_percent();
    const int value = show_percent ? percent : status_battery_fill_width(percent);
    return (value + 1) * 16 + (show_percent ? 8 : 0) + (pmu_battery_charging(pmu) ? 4 : 0) + (int)radios;
#endif
}

EpdRect ui_nav_status_area(void) { return (EpdRect){0,12,UI_LOCK_WIDTH,56}; }

static void status_repaint(uint8_t *fb) {
    // 局刷沿用当前状态栏的浅灰或白底。/ Keep the current gray or white status-bar background.
#if KIIKO_PICO_RESCUE_LAYOUT
    const uint8_t background = ui_read_pixel(fb, 8, 16) * 17;
#else
    uint8_t background=ui_read_pixel(fb,0,0)==(UI_NAV_BACKGROUND_GRAY>>4)?UI_NAV_BACKGROUND_GRAY:UI_GRAY_WHITE;
#endif
    epd_fill_rect(ui_nav_status_area(),background,fb);
    ui_nav_status(fb);
}

bool ui_nav_refresh_power(uint8_t *fb) {
    if (!ui_status_visible(fb) || s_power_signature==power_signature(status_radios())) return false;
    status_repaint(fb);
    return true;
}

#if !KIIKO_BOARD_METALIO47
bool ui_nav_status_power_changed(const uint8_t *fb) {
    return ui_status_visible(fb) && s_power_signature != power_signature(status_radios());
}

void ui_nav_status_regions(EpdRect areas[UI_STATUS_REGION_COUNT]) {
    const EpdRect bar = ui_nav_status_area();
    // The driver masks unchanged pixels inside each section, including glyphs that cross a split.
    const int signature = 192, indicators = 492;
    areas[0] = (EpdRect){0, bar.y, signature, bar.height};
    areas[1] = (EpdRect){signature, bar.y, indicators - signature, bar.height};
    areas[2] = (EpdRect){indicators, bar.y, bar.width - indicators, bar.height};
}

bool ui_nav_refresh_status(uint8_t *fb, bool minute_changed) {
#if KIIKO_PICO_RESCUE_LAYOUT
    if (s_staged_notice_drawn != staged_notice_visible()) minute_changed = true;
#endif
    if (!minute_changed) return ui_nav_refresh_power(fb);
    if (!ui_status_visible(fb)) return false;
    status_repaint(fb);
    return true;
}
#endif

void ui_nav_back(uint8_t *fb, int x, int y) {
#if KIIKO_BOARD_METALIO47
    ui_click_feedback_register(fb,(EpdRect){x-10,y+3,64,64},UI_CLICK_BACK_SMALL,UI_ICON_ANIMATE_CIRCLE_CHEVRON_LEFT);
    // 24px原画以48px输出，圆外径约44px，中心与触控区域保持原位。
    // Render the original 24px artwork at 48px for an approximately 44px circle without changing center or hits.
    ui_draw_icon(fb,x+22,y+35,UI_NAV_BACK_ICON_PX,UI_ICON_ANIMATE_CIRCLE_CHEVRON_LEFT,0x30);
#else
    s_old_back = (EpdRect){x - 10, y + 3, 64, 64};
    ui_nav_draw_back_hint(fb);
#endif
}

void ui_nav_wifi_icon(uint8_t *fb, int cx, int cy, int size, uint8_t gray) {
    if (!fb || size < 16 || size > 40) return;
    ui_draw_icon(fb, cx, cy, size, UI_ICON_WIFI, gray);
}

#if KIIKO_BOARD_METALIO47
static void icon(uint8_t *fb, int tab, int cx, int y) {
    // 四个底栏图标固定用 Lucide 细线原图，线宽与状态栏一致；y 是图标盒顶边。
    // The four bar icons stay on upstream Lucide line art at the status-bar stroke weight; y is the box top.
    static const ui_icon_t tabs[4] = {
        UI_ICON_HOUSE, UI_ICON_LIBRARY_BIG,
        UI_ICON_FOLDER_OPEN, UI_ICON_SLIDERS_HORIZONTAL,
    };
    if (tab < 0 || tab >= 4) return;
    ui_click_feedback_register(fb, (EpdRect){cx - 30, y - 12, 60, 60}, UI_CLICK_NAV, tabs[tab]);
    ui_draw_icon(fb, cx, y + 18, UI_NAV_TAB_ICON_PX, tabs[tab], UI_GRAY_BLACK);
}

void ui_nav_draw(uint8_t *fb, int active) {
    ui_fill_rect_fast((EpdRect){0, UI_NAV_TOP, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_NAV_TOP}, UI_NAV_BACKGROUND_GRAY, fb);
    ui_hairline(fb, UI_NAV_TOP, 0, UI_LOCK_WIDTH, UI_GRAY_LIGHT);
    ui_fill_rect_fast((EpdRect){0, UI_NAV_REFRESH_END, UI_LOCK_WIDTH, UI_NAV_TOP - UI_NAV_REFRESH_END}, 0xf0, fb);
    if (app_settings_main_refresh_mode() != APP_MAIN_REFRESH_NORMAL) {
        // 快刷内容边界预留空白；横条在白底上单独短刷，图标和文字保持固定。
        // Reserve a blank fast-refresh boundary; short-update the marker on white while retaining icons and text.
        ui_fill_rect_fast((EpdRect){0, UI_NAV_MARKER_TOP, UI_LOCK_WIDTH, UI_NAV_MARKER_BOTTOM - UI_NAV_MARKER_TOP}, UI_GRAY_WHITE, fb);
    }
    for (int i = 0; i < 4; ++i) {
        int center = (i * 2 + 1) * UI_LOCK_WIDTH / 8;
        if (i == active) ui_fill_rect_fast((EpdRect){center - 28, UI_NAV_TOP + 1, 56, 5}, UI_GRAY_BLACK, fb);
        icon(fb, i, center, UI_NAV_TOP + 27);
        ui_text(fb, center, UI_NAV_TOP + 74, 17, labels[i], EPD_DRAW_ALIGN_CENTER, false);
    }
}

#else
static int nav_tab_center_x(int tab) { return (tab * 2 + 1) * UI_LOCK_WIDTH / 8; }
static int nav_tab_center_y(void) { return (UI_NAV_SELECTION_TOP + UI_NAV_SELECTION_BOTTOM) / 2; }

ui_icon_t ui_nav_tab_icon(int tab, bool selected) {
    static const ui_icon_t outline[] = {
        UI_ICON_HOUSE, UI_ICON_NAV_SHELF_BOOK, UI_ICON_NAV_FILES_OUTLINE, UI_ICON_HEROICONS_ADJUSTMENTS_HORIZONTAL,
    };
    static const ui_icon_t current[] = {
        UI_ICON_NAV_HOME_SELECTED, UI_ICON_NAV_SHELF_SELECTED, UI_ICON_NAV_FILES_SELECTED, UI_ICON_NAV_SETTINGS_SELECTED,
    };
    return selected ? current[tab] : outline[tab];
}

EpdRect ui_nav_draw_settings_midpoint(uint8_t *fb) {
    const int x = nav_tab_center_x(3), y = nav_tab_center_y();
    const int side = UI_NAV_TAB_ICON_PX + 4;
    const uint8_t background = ui_read_pixel(fb, UI_LOCK_WIDTH / 2, y) << 4;
    const EpdRect area = {x - side / 2, y - side / 2, side, side};
    ui_fill_rect_fast(area, background, fb);
    ui_draw_icon(fb, x, y, UI_NAV_TAB_ICON_PX, UI_ICON_NAV_SETTINGS_MIDPOINT, UI_GRAY_BLACK);
    return area;
}

void ui_nav_draw(uint8_t *fb, int active) {
    (void)active;
    s_back_hint_visible = false;
    ui_fill_rect_fast((EpdRect){0, UI_NAV_REFRESH_END, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_NAV_REFRESH_END},
                      UI_GRAY_WHITE, fb);
    switch (app_settings_nav_style()) {
    case APP_NAV_MINIMAL:
        break;
    case APP_NAV_SQUARE: {
        const int top = UI_NAV_TOP + 8;
        ui_fill_rect_fast((EpdRect){0, top, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - top},
                          ui_contrast_gray(ui_main_module_gray()), fb);
        break;
    }
    default:
        ui_fill_round_rect(fb, (EpdRect){24, UI_NAV_TOP + 8, UI_LOCK_WIDTH - 48, 88},
                           44, ui_main_module_gray());
        break;
    }
    const int y = nav_tab_center_y();
    for (int tab = 0; tab < 4; ++tab) {
        const int x = nav_tab_center_x(tab);
        const ui_icon_t icon = ui_nav_tab_icon(tab, tab == active);
        ui_draw_icon(fb, x, y, UI_NAV_TAB_ICON_PX, icon, UI_GRAY_BLACK);
        ui_click_feedback_register(fb, (EpdRect){x - 30, y - 30, 60, 60}, UI_CLICK_NAV, icon);
    }
}
#endif

static time_t status_time(void) {
    time_t now = time(NULL);
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    if (now < 1704067200 && pmu && pmu->time_synced && pmu->unix_sec >= 1704067200)
        now = pmu->unix_sec;
    return now;
}
int64_t ui_nav_clock_minute(void) {
    time_t now = status_time();
    return now >= 1704067200 ? (int64_t)now / 60 : -1;
}
static void clock_text(char *clock, size_t capacity) {
    time_t now = status_time();
    snprintf(clock,capacity,"--:--");
    if (now > 1704067200) {
        time_t china = now + 8 * 3600;
        struct tm date;
        if (gmtime_r(&china, &date)) {
            if (app_settings_clock_12h()) {
                const int hour = date.tm_hour % 12 ? date.tm_hour % 12 : 12;
                snprintf(clock, capacity, "%d:%02d", hour, date.tm_min);
            } else snprintf(clock, capacity, "%02d:%02d", date.tm_hour, date.tm_min);
        }
    }
}
void ui_nav_clock_draw(uint8_t *fb) {
    char clock[12]; clock_text(clock,sizeof(clock));
    ui_text_fixed_vc(fb,36,40,UI_STATUS_TIME_PX,clock,EPD_DRAW_ALIGN_LEFT,false);
}
#if !KIIKO_BOARD_METALIO47
static void draw_status_battery(uint8_t *fb, int cy, int percent, bool charging) {
    const int width = status_battery_fill_width(percent);
    const EpdRect outline = {UI_STATUS_BATTERY_X, cy - UI_STATUS_BATTERY_HEIGHT / 2,
                             UI_STATUS_BATTERY_WIDTH, UI_STATUS_BATTERY_HEIGHT};
    ui_draw_round_rect(fb, outline, outline.height / 2, width < 0 ? 0x80 : 0x30);
    if (width > 0) {
        const int height = outline.height - 2 * UI_STATUS_BATTERY_INSET;
        const EpdRect fill = {outline.x + UI_STATUS_BATTERY_INSET, cy - height / 2, width, height};
        ui_fill_round_rect(fb, fill, height / 2, UI_GRAY_BLACK);
    }
    if (charging) {
        const int x = outline.x + outline.width / 2;
        ui_draw_icon(fb, x, cy, 20, UI_ICON_ZAP, UI_GRAY_WHITE);
        ui_draw_icon(fb, x, cy, 14, UI_ICON_ZAP, UI_GRAY_BLACK);
    }
}
#endif

void ui_nav_status(uint8_t *fb) {
    status_prepare_metrics();
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    char clock[12]; clock_text(clock,sizeof(clock));
    const int status_center_y = 40;
    // 固定状态栏字号，让系统字体缩放时文字仍与图标共用中心线。
    // Keep status type fixed so text and glyphs share one centerline at every system font scale.
    status_text(fb, 36, status_center_y, UI_STATUS_TIME_PX, clock, EPD_DRAW_ALIGN_LEFT);
    const unsigned radios = status_radios();
    const bool wifi_visible = radios & 1u;
    const bool bluetooth_visible = radios & 2u;
    char percent[8] = "--%";
    int gauge_percent = pmu_battery_percent(pmu);
    if (gauge_percent >= 0) snprintf(percent, sizeof(percent), "%u%%", (unsigned)gauge_percent);
    // 按实际百分比宽度排列网络图标，留 10 像素间隔；墨色与电池相同。
    // Place the network marks 10 px before the measured percentage, using the battery ink.
#if KIIKO_BOARD_METALIO47
    const int percent_left = 595 - status_number_width(percent);
#else
    const bool show_percent = app_settings_battery_percent();
    const int percent_left = show_percent ? 595 - status_number_width(percent) : UI_STATUS_BATTERY_X;
#endif
    const int network_right = percent_left - 10;
    const int wifi_center = network_right - UI_NAV_NETWORK_ICON_PX / 2;
    const int bluetooth_center = wifi_center - (wifi_visible ? UI_NAV_NETWORK_ICON_PX + 8 : 0);
    int signature_width = 280;
    const int clock_right = 36 + status_number_width(clock);
    int available = 2 * (UI_LOCK_WIDTH / 2 - clock_right - 12);
    if (available < signature_width) signature_width = available > 0 ? available : 0;
    int group_left = percent_left;
    if (wifi_visible || bluetooth_visible) {
        group_left = (bluetooth_visible ? bluetooth_center : wifi_center) - UI_NAV_NETWORK_ICON_PX / 2;
    }
    available = 2 * (group_left - 12 - UI_LOCK_WIDTH / 2);
    if (available < signature_width) signature_width = available > 0 ? available : 0;
    char signature[96];
    const char *status = app_settings_status_signature();
#if KIIKO_PICO_RESCUE_LAYOUT
    s_staged_notice_drawn = staged_notice_visible();
    if (s_staged_notice_drawn) status = app_setup_english() ? "Progress queued" : "进度暂存，待同步";
#endif
    snprintf(signature, sizeof(signature), "%s", status);
    status_fit_signature(signature, signature_width);
    if (signature[0]) status_text(fb, UI_LOCK_WIDTH / 2, status_center_y, UI_STATUS_SIGNATURE_PX,
                                  signature, EPD_DRAW_ALIGN_CENTER);
    if (wifi_visible) ui_nav_wifi_icon(fb, wifi_center, status_center_y, UI_NAV_NETWORK_ICON_PX, UI_GRAY_BLACK);
    if (bluetooth_visible)
        ui_draw_icon(fb, bluetooth_center, status_center_y, UI_NAV_NETWORK_ICON_PX,
                     UI_ICON_BLUETOOTH, UI_GRAY_BLACK);
#if KIIKO_BOARD_METALIO47
    EpdRect battery = {606, status_center_y - 11, 40, 22};
    ui_draw_round_rect(fb, battery, 6, UI_GRAY_BLACK);
    ui_fill_round_rect(fb, (EpdRect){648, status_center_y - 4, 5, 8}, 2, UI_GRAY_BLACK);
    bool charging = pmu_battery_charging(pmu);
    if (gauge_percent >= 0) {
        int width = (31 * gauge_percent + 50) / 100;
        if (width > 0) ui_fill_round_rect(fb, (EpdRect){610, status_center_y - 7, width, 14}, 4, UI_GRAY_BLACK);
    }
    if (charging) {
        // 固定黑底与白色闪电描边，0%时也有完整对比，不依赖电量填充宽度。
        // A fixed black well and white bolt outline retain contrast even at0%, independent of the charge fill.
        ui_fill_round_rect(fb,(EpdRect){614,status_center_y-10,26,20},3,UI_GRAY_BLACK);
        ui_draw_icon(fb, 627, status_center_y, 22, UI_ICON_ZAP, UI_GRAY_WHITE);

    }
    status_text(fb, 595, status_center_y, UI_STATUS_PERCENT_PX, percent, EPD_DRAW_ALIGN_RIGHT);
#else
    draw_status_battery(fb, status_center_y, gauge_percent, pmu_battery_charging(pmu));
    if (show_percent) status_text(fb, 595, status_center_y, UI_STATUS_PERCENT_PX, percent, EPD_DRAW_ALIGN_RIGHT);
#endif
    ui_status_mark_visible(fb);
    s_power_signature=power_signature(radios);
}

int ui_nav_hit(uint16_t x, uint16_t y) {
    if (x >= UI_LOCK_WIDTH || y < UI_NAV_TOUCH_TOP || y >= UI_LOCK_HEIGHT) return -1;
    int tab = x * 4 / UI_LOCK_WIDTH;
    return tab < 4 ? tab : -1;
}

void ui_nav_request(app_ctx_t *ctx, int index) {
    if (index >= 0 && index < 4) ctx->request_app = app_at(index);
}
