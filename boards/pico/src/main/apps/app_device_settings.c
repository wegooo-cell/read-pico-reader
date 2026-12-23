/*
 * 用户2026-11-11追加：补齐加载提示、贴顶小收藏、封面进度开关、调色板同页入口及进度/升降排序；保留已完成首页与阅读功能。
 * 阅读修订取代旧自动暂停约束：0–10秒±1秒，切换全屏/操作不关闭开关，安全菜单暂缓计时；离书/锁屏/书末保留安全停止。两板原按键页、状态栏避让、控件对齐及黑框提示一并修复。
 * User2026-11-11: complete the remaining shelf previews and retain existing Home/reader work. Auto turns use0–10s steps, keep enabled across fullscreen/manual input, defer in menus and stop at lifecycle/end boundaries. Restore native board-specific key pages, aligned controls, protected touch headers and black notice outlines.
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：分组设置页；网络短时对时后 PMU 持续走时，开机恢复系统时钟。
 * English: Grouped settings; temporary WiFi sync seeds the PMU, whose RTC restores time at boot.
 * 用户修订：设置列表滑动仅差分刷新内容，滑动过程中不周期插入黑白清屏。
 * User revision: settings lists scroll with content-only differentials and no periodic black/white wipe during swipes.
 * 用户授权新输入法：资料卡和签名共用九宫格/全键盘及离线词语候选，保存仍由设置页负责。
 * Authorized keyboard revision: profile and signature share T9/QWERTY and offline phrases; this page still owns saving.
 * 用户修订：资料卡与签名输入只画变化区域，不因输入次数触发整屏黑白清屏。
 * User revision: profile/signature input paints changed regions without whole-screen wipes based on typing counts.
 * 用户修订：快刷说明标注棋盘格亚克力，普通与水波纹继续保留灰阶；三种主页面刷新模式均固定底栏。
 * User revision: the fast-mode description identifies checkerboard acrylic; ordinary/water keep grays and all main-screen modes retain navigation.
 * 用户修订：联网升级先画反馈再启动任务；进度只追加黑色段，不擦除已完成段，不累计整页清屏。升级前释放不在显示的封面缓存。
 * User revision: present feedback before starting online work; append black progress without erasing completed segments or counting page cleanup. Release off-screen cover caches before updating.
 * 用户2026-11-26：联网升级分为kiikoread主源和MindReset备用源，结果和确认页显示所选来源。
 * User2026-11-26: present separate kiikoread and MindReset update actions and identify the selected source in results and confirmation.
 * 用户确认：字号并入系统字体并预览；选择字体后询问同步阅读字体，设置按连接/显示/个性化/升级分组。
 * Approved revision: size and preview live with the UI face; ask before syncing the reading face, and group connection/display/personalization/maintenance.
 * 用户修订：设置题头与列表周围留白保持纯白，普通主页切入/周期整理复用书架同轮分区输出；题头柔和，内容白像素只向白擦除，灰阶保留。普通列表滑动使用柔和差分；手动全刷、离散滚动和快刷/水波纹节奏保持。
 * User revision: keep setting chrome/list whitespace white. Ordinary root entry/periodic cleanup reuse simultaneous shelf regions with soft chrome, directional white content and preserved grays. Scroll ordinary lists with soft differences; retain manual full refresh, discrete gestures and fast/ripple pacing.
 * 用户2026-10-20修订：设置二级页常驻灰底栏，内容止于底栏上方，返回清理和不可中断任务守卫保持。
 * User revision2026-10-20: settings children retain gray navigation; content stops above it, reusing back cleanup and noninterruptible-job guards.
 * S31用户修订：设置主列表内容规整为黑白并使用DU20，固定底栏不变；子页的字体/壁纸预览仍保留灰阶。
 * S31 user revision: normalize root settings content to BW and use DU20, retaining fixed navigation and gray font/wallpaper previews in subpages.
 * 用户撤回跟手滚动：三种主页模式统一恢复一次手势推进一段列表并差分刷新的原逻辑，无惯性、浅墨或停稳补刷。
 * User rollback: all main modes return to one discrete list step per gesture with differential updates, without inertia, light motion ink or idle restoration.
 * 用户2026-11-07同步S31列表交互：滑动临时黑白缓存，连续按住跟手，停稳800ms后原Pico擦白恢复灰阶。
 * User revision2026-11-07: sync S31 cached BW list motion/held dragging and800ms idle white/gray recovery, using Pico FOLLOW8 and its own original gray profile.
 * 用户修订：Pico 设置列表松手直接用灰阶清残影并画最终位置，不等待空闲。
 * User revision: on lift, clean the Pico settings list and draw its final position in one gray update.
 * 设置列表定稿仅清理新变白的像素；主分类和固定底栏之间的留白不参与补刷。
 * Settings settle clears newly white pixels. The gap above the fixed root navigation is outside the update.
 * 用户2026-10-21修订：设置列表滚动保留文字抗锯齿和灰阶头像，撤掉书架额外四相补白，列表仍一次输出且不影响固定底栏。
 * User revision2026-10-21: keep AA text and gray avatars during list scrolls, omit the shelf's four added white phases, and retain one output with fixed navigation.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "setup_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "esp_heap_caps.h"
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>

#include "app.h"
#if KIIKO_S31_SINGLE_READER
#include "ui_boot_progress.h"
#endif
#include "app_content_open.h"
#include "app_registry.h"
#include "app_transfer_mode.h"
#include "settings.h"
#include "factory_reset.h"
#include "book_cover_jobs.h"
#include "lock_pin_flow.h"
#include "ui_pinpad.h"
#include "book_lock_collage.h"
#include "book_lock_bookmark.h"
#include "boot_state.h"
#include "ble_page_turner.h"
#include "read_pico_pmu.h"
#include "read_pico_pmu_protocol.h"
#include "read_pico_transfer.h"
#include "kiiko_device_sync.h"
#include "esp_log.h"

#include "ttf_font.h"
#include "app_font_context.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_root_style.h"
#include "../ui/ui_root_raw.h"
#include "ui_text_input.h"
#include "ui_keyboard.h"
#include "ui_s31_touch_feedback.h"
#if KIIKO_BOARD_METALIO47
#include "metalio_hw.h"
#include "sleep.h"
#else
#include "read_pico_buzzer.h"
#endif
#include "ui_nav.h"
#include "ui_menu.h"
#include "ui_wallpaper.h"
#include "ui_avatar.h"
#include "read_pico_search.h"
#include "book_store.h"
#include "book_ticket.h"
#include "ui_lock_pattern.h"
#include "storage_repair.h"
#include "book_cover.h"
#include "ota_update.h"
#include "ota_online.h"
#ifdef PICO_MAINTENANCE_BOOTSTRAP
#include "pico_maintenance_install.h"
#endif
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "ui/ui_night.h"
#include "display.h"
#include "display_main_waveform.h"
#include "e0470_epaper_waveform.h"
#include "pmu_selftest.h"
#if !KIIKO_BOARD_METALIO47
#include "soc/rtc_cntl_reg.h"
#endif

static void fit_value(char *value, int width);
static void settings_fit_text(char *value, int px, int width);
#define PICO_SETTINGS_TEXT(zh, en) (app_setup_english() ? (en) : (zh))
static void settings_menu_line(uint8_t *fb, int left, int cy, const char *label,
                               const char *value, bool arrow);
static void settings_card(uint8_t *fb, EpdRect rect, int radius) {
    ui_fill_round_rect_aa(fb, rect, radius, ui_main_module_gray());
}

static void settings_button(uint8_t *fb, EpdRect rect, const char *label, bool primary) {
    ui_fill_round_rect_aa(fb, rect, UI_BTN_RADIUS, primary ? UI_GRAY_BLACK : UI_MAIN_SURFACE_GRAY);
    ui_text_box(fb, ui_inset_rect(rect, 12), UI_PX_BTN, label, EPD_DRAW_ALIGN_CENTER, primary);
}
static char s_notice[96];
static EpdRect s_settings_control_dirty;
typedef enum { SETTINGS_MAIN, SETTINGS_TIME = 2,
               SETTINGS_TIME_EDIT, SETTINGS_SHELF_STYLE, SETTINGS_SYSTEM_FONT,
               SETTINGS_SYSTEM_SIZE, SETTINGS_MAIN_REFRESH, SETTINGS_LOCK_STYLE, SETTINGS_LOCK_STYLE_FULLSCREEN,
               SETTINGS_CONFIG, SETTINGS_UPGRADE, SETTINGS_BOOT, SETTINGS_FACTORY_RESET,
               SETTINGS_POWER_SLEEP, SETTINGS_AUTO_LOCK, SETTINGS_PROFILE, SETTINGS_AVATAR,
               SETTINGS_BLUETOOTH, SETTINGS_BLE_SCAN, SETTINGS_DEVICE_SYNC,
               SETTINGS_LOCK_PIN, SETTINGS_PIN_ENTRY, SETTINGS_TEXT_EDIT, SETTINGS_LANGUAGE,
               SETTINGS_DC_BALANCE, SETTINGS_STORAGE_REPAIR, SETTINGS_SYSTEM_REPAIR,
               SETTINGS_PIN_GRACE, SETTINGS_NAV_STYLE,
               SETTINGS_FRONTLIGHT, SETTINGS_KEYS } settings_page_t;
static settings_page_t s_page;
static bool s_shelf_style_requested,s_shelf_style_from_manage;
void app_device_settings_request_shelf_style(void){s_shelf_style_requested=true;}
static app_redraw_t shelf_style_finish(app_ctx_t*ctx){
    if(s_shelf_style_from_manage){
        s_shelf_style_from_manage=false;app_book_return_from_shelf_style();ctx->request_return=true;return APP_REDRAW_NONE;
    }
    s_page=SETTINGS_MAIN;return APP_REDRAW_PAGE;
}

#define SETTINGS_ROW_H 82
#define SETTINGS_GROUP_Y 244
#define SETTINGS_MAIN_Y 220
#define SETTINGS_REFRESH_SWITCH_Y 448
#define SETTINGS_TIME_ROWS_Y 362

static EpdRect settings_row_rect(int top, int index, int height) {
    return (EpdRect){36, top + index * height, 612, height};
}

static void settings_group_frame(uint8_t *fb, int top, int count, int height) {
    if (count <= 0) return;
    EpdRect frame = settings_row_rect(top, 0, count * height);
    settings_card(fb, frame, 22);
    for (int i = 1; i < count; ++i)
        ui_fill_rect_fast((EpdRect){60, top + i * height, 564, 1}, 0xcc, fb);
}

static int settings_group_hit(const ui_gesture_event_t *ev, int top, int count, int height) {
    const EpdRect group = settings_row_rect(top, 0, count * height);
    if (!ui_rect_hit(group, ev->x0, ev->y0) || !ui_rect_hit(group, ev->x, ev->y)) return -1;
    const int row = (ev->y0 - top) / height;
    return (ev->y - top) / height == row ? row : -1;
}

static float settings_sd_segment(float px, float py, float ax, float ay, float bx, float by) {
    const float pax = px - ax, pay = py - ay;
    const float bax = bx - ax, bay = by - ay;
    const float denom = bax * bax + bay * bay;
    float h = denom > 0.0f ? (pax * bax + pay * bay) / denom : 0.0f;
    if (h < 0.0f) h = 0.0f;
    else if (h > 1.0f) h = 1.0f;
    const float dx = pax - bax * h, dy = pay - bay * h;
    return sqrtf(dx * dx + dy * dy);
}

static void settings_draw_badge_glyph(uint8_t *fb, int cx, int cy, float radius, uint8_t circle_ink, bool check_icon) {
    if (!fb) return;
    const int pad = (int)ceilf(radius) + 1;
    const uint8_t fg = ui_contrast_gray(circle_ink);
    const uint8_t white = UI_GRAY_WHITE;
    const float s = radius / 13.0f;
    for (int dy = -pad; dy <= pad; ++dy) {
        for (int dx = -pad; dx <= pad; ++dx) {
            const float fx = (float)dx, fy = (float)dy;
            const float d_circle = sqrtf(fx * fx + fy * fy) - radius;
            float cov_circle = 0.5f - d_circle;
            if (cov_circle <= 0.0f) continue;
            if (cov_circle > 1.0f) cov_circle = 1.0f;
            float d_glyph;
            if (check_icon) {
                const float d1 = settings_sd_segment(fx, fy, -5.6f * s, 0.2f * s, -1.6f * s, 4.3f * s);
                const float d2 = settings_sd_segment(fx, fy, -1.6f * s, 4.3f * s, 6.0f * s, -4.1f * s);
                d_glyph = (d1 < d2 ? d1 : d2) - 1.35f * s;
            } else {
                const float d_stem = settings_sd_segment(fx, fy, 0.0f, -1.2f * s, 0.0f, 5.2f * s) - 1.3f * s;
                const float d_dot = sqrtf(fx * fx + (fy + 5.2f * s) * (fy + 5.2f * s)) - 1.55f * s;
                d_glyph = d_stem < d_dot ? d_stem : d_dot;
            }
            float cov_glyph = 0.5f - d_glyph;
            if (cov_glyph < 0.0f) cov_glyph = 0.0f;
            else if (cov_glyph > 1.0f) cov_glyph = 1.0f;
            const int px = cx + dx, py = cy + dy;
            if (px < 0 || px >= UI_LOCK_WIDTH || py < 0 || py >= UI_LOCK_HEIGHT) continue;
            const float bg = (float)(ui_read_pixel(fb, px, py) * 17u);
            const float shape = (float)fg * (1.0f - cov_glyph) + (float)white * cov_glyph;
            const float out = bg * (1.0f - cov_circle) + shape * cov_circle;
            const unsigned level = (unsigned)(out / 17.0f + 0.5f);
            epd_draw_pixel(px, py, (uint8_t)((level > 15u ? 15u : level) * 17u), fb);
        }
    }
}

static void settings_selected(uint8_t *fb, int x, int y) {
    settings_draw_badge_glyph(fb, x, y, 13.0f, UI_GRAY_BLACK, true);
}

static void settings_notice_card(uint8_t *fb, int top, const char *title, const char *detail) {
    const bool has_title = title && title[0];
    const EpdRect card = {36, top, 612, has_title ? 116 : 74};
    ui_fill_round_rect_aa(fb, card, 18, UI_SURFACE_SHADE(0xe0));
    ui_draw_round_rect(fb, card, 18, UI_SURFACE_SHADE(0xc0));
    ui_fill_round_rect_aa(fb, (EpdRect){card.x + 6, card.y + 16, 5, card.height - 32}, 2, 0x30);
    const bool is_error = has_title && (strstr(title, "失败") || strstr(title, "损坏") ||
                                        strstr(title, "无法") || strstr(title, "未找到") ||
                                        strstr(title, "错误") || strstr(title, "异常") ||
                                        strstr(title, "不兼容"));
    if (has_title) {
        settings_draw_badge_glyph(fb, card.x + 42, card.y + 38, 13.0f, 0x20, !is_error);
        char shown[96];
        snprintf(shown, sizeof(shown), "%s", title);
        settings_fit_text(shown, 23, card.width - 116);
        ui_text_composite_vc(fb, card.x + 70, card.y + 38, ui_text_effective_px(23),
                             shown, EPD_DRAW_ALIGN_LEFT, ui_contrast_gray(UI_GRAY_BLACK));
        if (detail && detail[0]) {
            char sub[96];
            snprintf(sub, sizeof(sub), "%s", detail);
            settings_fit_text(sub, 19, card.width - 116);
            ui_text_composite_vc(fb, card.x + 70, card.y + 80, ui_text_effective_px(19),
                                 sub, EPD_DRAW_ALIGN_LEFT, ui_contrast_gray(0x50));
        }
    } else if (detail && detail[0]) {
        const int cy = card.y + card.height / 2;
        settings_draw_badge_glyph(fb, card.x + 42, cy, 12.0f, 0x50, false);
        char sub[96];
        snprintf(sub, sizeof(sub), "%s", detail);
        settings_fit_text(sub, 19, card.width - 116);
        ui_text_composite_vc(fb, card.x + 70, cy, ui_text_effective_px(19),
                             sub, EPD_DRAW_ALIGN_LEFT, ui_contrast_gray(0x50));
    }
}

static void settings_choices(uint8_t *fb, const char *const labels[], int count, int selected) {
    settings_group_frame(fb, SETTINGS_GROUP_Y, count, SETTINGS_ROW_H);
    for (int i = 0; i < count; ++i) {
        const int cy = SETTINGS_GROUP_Y + i * SETTINGS_ROW_H + SETTINGS_ROW_H / 2;
        ui_text_vc(fb, 60, cy, 27, labels[i], EPD_DRAW_ALIGN_LEFT, false);
        if (i == selected) settings_selected(fb, 609, cy);
    }
}

static const char *const s_language_choices[] = {"简体中文", "English"};
static const char *const s_refresh_choices[] = {"普通", "水波纹"};
static const char *const s_auto_lock_choices[] = {"1 分钟", "5 分钟", "10 分钟", "关闭"};
static const uint8_t s_auto_lock_minutes[] = {1, 5, 10, 0};
static const char *const s_grace_choices[] = {"关闭", "5 分钟", "1 小时", "8 小时", "24 小时"};
static int settings_content_end(void) {
    return UI_NAV_REFRESH_END;
}
static int settings_viewport_end(void) {
    return UI_NAV_TOP;
}
static bool settings_page_keys(int *page, int *pages);
static app_redraw_t on_key(app_ctx_t *ctx, int key);
static bool lock_collage_fullscreen(void);

static void settings_navigation(uint8_t *fb) {
    if (lock_collage_fullscreen() || (s_page == SETTINGS_TEXT_EDIT && ui_keyboard_visible())) return;
    int page, pages;
    if (s_page == SETTINGS_MAIN) ui_nav_draw(fb, 3);
    else if (settings_page_keys(&page, &pages)) ui_nav_draw_page_keys(fb, page, pages);
    else ui_nav_draw_back_hint(fb);
}
static int settings_nav_hit(uint16_t x,uint16_t y) {
    return s_page == SETTINGS_MAIN ? ui_nav_hit(x, y) : -1;
}

static bool s_reset_confirm, s_reset_pending;
static char s_reset_notice[96];
static ui_pinpad_t s_pinpad;
static lock_pin_flow_t s_pinflow;
static bool s_pin_pending;
static unsigned s_pin_failures;
static int64_t s_pin_retry_at;
static void pin_setup_close(void) {
    ui_pinpad_end(&s_pinpad); lock_pin_flow_end(&s_pinflow); s_pin_pending = false;
}
static void pin_setup_open(app_ctx_t *ctx, bool disable) {
    pin_setup_close(); lock_pin_flow_begin(&s_pinflow, disable);
    ui_pinpad_begin(&s_pinpad, ctx->fb, lock_pin_flow_title(&s_pinflow));
    s_pinpad.navigation=true;
    s_page = SETTINGS_PIN_ENTRY;
}
static app_redraw_t pin_paint(app_ctx_t *ctx, EpdRect area) {
    ui_pinpad_paint(ctx->fb, &s_pinpad, area);
    guard_draw_result(ctx->hl, update_display_ui_control(ctx->hl, area));
    return APP_REDRAW_DONE;
}
static app_redraw_t pin_setup_tick(app_ctx_t *ctx) {
    if (s_pinpad.blocked && ctx->now_ms >= s_pin_retry_at) {
        ui_pinpad_reset(&s_pinpad, NULL, "请重新输入");
        return pin_paint(ctx, ui_pinpad_entry_area());
    }
    if (!s_pin_pending) return APP_REDRAW_NONE;
    s_pin_pending = false;
    lock_pin_step_t prior = s_pinflow.step;
    esp_err_t error = lock_pin_flow_input(&s_pinflow, s_pinpad.digits);
    if (error == ESP_OK && s_pinflow.step == PIN_FLOW_DONE) {
        pin_setup_close(); s_page = SETTINGS_LOCK_PIN;
        snprintf(s_notice, sizeof(s_notice), "%s", lock_pin_enabled() ? "锁屏密码已保存" : "锁屏密码已关闭");
        return APP_REDRAW_PAGE;
    }
    const char *notice = error == ESP_OK ? "" : error == ESP_ERR_INVALID_RESPONSE ? "两次输入不同，请重设" :
        error == ESP_ERR_INVALID_ARG ? "原密码不正确，请重试" : "保存失败，请重试";
    ui_pinpad_reset(&s_pinpad, lock_pin_flow_title(&s_pinflow), notice);
    if (error == ESP_ERR_INVALID_ARG && prior == PIN_FLOW_OLD && ++s_pin_failures >= 3) {
        s_pin_failures = 0; s_pin_retry_at = ctx->now_ms + 10000;
        snprintf(s_pinpad.notice, sizeof(s_pinpad.notice), "请等待 10 秒后重试"); s_pinpad.blocked = true;
    }
    return pin_paint(ctx, (EpdRect){122, 218, 440, 247});
}
static int s_style_scroll, s_main_scroll;
// 新样式使用新编号；旧3/4仍退回亚克力，列表保持5。
// New style gets a new ID; retired3/4 still fall back to acrylic and list remains5.
static const uint8_t s_shelf_style_ids[] = {1, 2, 6, 5};
#define SHELF_STYLE_CHOICES 4
static bool s_scroll_drag_consumed, s_scroll_present_pending;
typedef struct {
    bool tracking, active, following, disabled, frame_pending, settle_pending;
    settings_page_t page;
    int *offset, limit, origin_offset, origin_y, press_offset, press_x, press_y, shown_offset;
    int width, height, travel_x, travel_y;
    int quick_direction;
    enum EpdRotation rotation;
    int64_t frame_ms, press_ms, sample_ms;
    int64_t quick_release_ms;
    EpdRect area;
    uint8_t *bits;
} settings_drag_t;
static settings_drag_t s_list_drag;
#define SETTINGS_DRAG_SLOP_PX 12
#define SETTINGS_QUICK_MIN_PX 6
#define SETTINGS_QUICK_MAX_PX SETTINGS_QUICK_STEP_PX
#define SETTINGS_QUICK_MS 300
#define SETTINGS_SHORT_QUICK_MS 150
#define SETTINGS_QUICK_REPEAT_MS 650
#define SETTINGS_QUICK_STEP_PX ((settings_content_end()-(s_page==SETTINGS_MAIN?160:190))/2)
#define SETTINGS_HOLD_FRAME_MS 60
#define SETTINGS_HOLD_CACHE_MAX (512u * 1024u)
// 蓝牙翻页器子页：滚动位置、正在学习哪个动作（0 未学，1 上一页，2 下一页）、提示行。
// Bluetooth sub-page: scroll offset, which action is being learned (0 idle, 1 prev, 2 next),
// and a notice line.
static int s_ble_scroll, s_ble_saved_scroll, s_ble_learning;
static char s_ble_notice[64];
static char s_ble_feedback[64];
static int s_font_page;
static bool s_sync_pending;
static bool s_font_sync_confirm;
static char s_font_sync_path[TTF_FONT_PATH_MAX];
static bool s_config_confirm;
// 屏幕修复：点一下就开始。整屏盲刷要几秒，活儿交给 tick——不能在触摸回调里做。
// Panel repair: one tap starts it. The blind full-screen drive takes seconds, so the work goes to the
// tick rather than a touch callback.
static bool s_panel_repair_pending;
static bool s_dc_recover_pending;
// 待执行的 DC 平衡方向：false 正向，true 反向。/ Pending balance direction: false forward, true reverse.
static bool s_dc_balance_reverse;
static bool s_boot_pending;
static bool s_upgrade_confirm, s_upgrade_online, s_local_pending, s_upgrade_restart;
static pico_ota_info_t s_local_update;
static EXT_RAM_BSS_ATTR pico_update_status_t s_update;
static char s_upgrade_notice[96];
#ifdef PICO_MAINTENANCE_BOOTSTRAP
static bool s_rescue_confirm, s_rescue_write_pending;
enum { RESCUE_UPGRADE_ROWS = 3 };
#else
enum { RESCUE_UPGRADE_ROWS = 2 };
#endif
static uint32_t s_update_drawn_percent, s_update_drawn_at;
static pico_update_state_t s_update_drawn_state;
static bool s_update_drawn_busy, s_upgrade_offer_pending;
typedef enum { UPGRADE_JOB_NONE, UPGRADE_JOB_CHECK, UPGRADE_JOB_DOWNLOAD } upgrade_job_t;
static upgrade_job_t s_upgrade_job;
static int s_upgrade_bar_width;
static uint32_t upgrade_percent(void) {
    uint32_t percent = s_update.release.size ? (uint64_t)s_update.received * 100 / s_update.release.size : 0;
    return percent > 100 ? 100 : percent;
}
static void upgrade_remember(uint32_t now) {
    s_update_drawn_state = s_update.state;
    s_update_drawn_busy = s_update.busy;
    s_update_drawn_percent = upgrade_percent();
    s_update_drawn_at = now;
}
// 结果等任务收尾后一次显示；进度只在五秒且增长五个百分点后补画新增像素。
// Show results once after worker cleanup; append progress after five seconds and five percentage points.
static app_redraw_t upgrade_status_redraw(uint32_t now) {
    bool downloading = s_update.state == PICO_UPDATE_DOWNLOADING;
    if (s_update.busy && s_update.state != PICO_UPDATE_CHECKING && !downloading)
        return APP_REDRAW_NONE;
    bool offer = s_upgrade_offer_pending && !s_update.busy && s_update.state == PICO_UPDATE_AVAILABLE;
    if (offer) {
        s_upgrade_offer_pending = false;
        s_upgrade_confirm = s_upgrade_online = true;
    } else if (!s_update.busy) s_upgrade_offer_pending = false;
    if (offer || s_update.state != s_update_drawn_state || s_update.busy != s_update_drawn_busy) {
        upgrade_remember(now);
        return APP_REDRAW_PAGE;
    }
    uint32_t percent = upgrade_percent();
    if (downloading && percent >= s_update_drawn_percent + 5 && now - s_update_drawn_at >= 5000) {
        upgrade_remember(now);
        return APP_REDRAW_AREA;
    }
    return APP_REDRAW_NONE;
}
static EpdRect upgrade_progress_area(void) { return (EpdRect){52, 468, 580, 64}; }
static void draw_upgrade_percent(uint8_t *fb) {
    uint32_t percent = upgrade_percent();
    EpdRect number = {496, 472, 132, 42};
    ui_fill_rect_fast(number, UI_GRAY_WHITE, fb);
    char progress[32]; snprintf(progress, sizeof(progress), "%lu%%", (unsigned long)percent);
    ui_text_fixed(fb, 624, 477, 26, progress, EPD_DRAW_ALIGN_RIGHT, false);
    ui_image_bw_rect(fb, number);
}
static void draw_upgrade_progress(uint8_t *fb) {
    ui_fill_rect_fast(upgrade_progress_area(), UI_GRAY_WHITE, fb);
    draw_upgrade_percent(fb);
    ui_fill_rect_fast((EpdRect){60, 518, 564, 10}, UI_GRAY_BLACK, fb);
    ui_fill_rect_fast((EpdRect){61, 519, 562, 8}, UI_GRAY_WHITE, fb);
    s_upgrade_bar_width = (int)(562 * upgrade_percent() / 100);
    if (s_upgrade_bar_width)
        ui_fill_rect_fast((EpdRect){61, 519, s_upgrade_bar_width, 8}, UI_GRAY_BLACK, fb);
}
static void draw_upgrade_progress_delta(uint8_t *fb) {
    int width = (int)(562 * upgrade_percent() / 100);
    if (width <= s_upgrade_bar_width) return;
    draw_upgrade_percent(fb);
    ui_fill_rect_fast((EpdRect){61 + s_upgrade_bar_width, 519, width - s_upgrade_bar_width, 8}, UI_GRAY_BLACK, fb);
    s_upgrade_bar_width = width;
}
// 排队时只改 UI 快照；本次画面推送结束后的 tick 才启动 TLS/擦写。
// Scheduling changes only the UI snapshot; start TLS/flash on the tick after its presentation.
#if !KIIKO_S31_SINGLE_READER
static void upgrade_schedule(bool downloading, pico_update_source_t source, uint32_t now) {
    s_upgrade_job = downloading ? UPGRADE_JOB_DOWNLOAD : UPGRADE_JOB_CHECK;
    s_update.source = source;
    if (!downloading) memset(&s_update.release, 0, sizeof(s_update.release));
    s_update.state = downloading ? PICO_UPDATE_DOWNLOADING : PICO_UPDATE_CHECKING;
    s_update.busy = true;
    s_update.received = 0;
    snprintf(s_update.message, sizeof(s_update.message), "%s", downloading
        ? "正在下载，短暂断网会自动重连" : "正在连接并检查更新");
    s_upgrade_offer_pending = !downloading;
    upgrade_remember(now);
}
static app_redraw_t upgrade_start_pending(void) {
    bool downloading = s_upgrade_job == UPGRADE_JOB_DOWNLOAD;
    pico_update_source_t source = s_update.source;
    s_upgrade_job = UPGRADE_JOB_NONE;
    app_home_cover_mode_changed();
    app_book_cover_mode_changed();
    esp_err_t error = downloading ? pico_online_download() : pico_online_check_source(source);
    pico_online_get_status(&s_update);
    if (error == ESP_OK) return APP_REDRAW_NONE;
    s_upgrade_offer_pending = false;
    s_update.source = source;
    s_update.busy = false;
    if (s_update.state != PICO_UPDATE_FAILED) s_update.message[0] = 0;
    s_update.state = PICO_UPDATE_FAILED;
    if (!s_update.message[0]) snprintf(s_update.message, sizeof(s_update.message), "无法开始升级，请退出传书后重试");
    snprintf(s_upgrade_notice, sizeof(s_upgrade_notice), "%s", s_update.message);
    return APP_REDRAW_PAGE;
}
#endif
// 日志按 UTF-8 字符和实际字宽换行，限制六行，不影响下载时的局部刷新。
// Wrap notes on UTF-8 boundaries using measured widths; cap at six lines without changing download refreshes.
static bool upgrade_note_line(const char **cursor, char *line, size_t capacity) {
    if (!cursor || !*cursor || !line || capacity < 5) return false;
    const char *p = *cursor;
    while (*p && (strchr("\r\n\t ;", *p) || !strncmp(p, "；", 3)))
        p += !strncmp(p, "；", 3) ? 3 : 1;
    size_t used = 0;
    line[0] = 0;
    while (*p && !strchr("\r\n;", *p) && strncmp(p, "；", 3)) {
        unsigned char lead = (unsigned char)*p;
        size_t bytes = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (bytes > strlen(p) || used + bytes >= capacity) break;
        memcpy(line + used, p, bytes);
        line[used + bytes] = 0;
        if (used && ui_text_fixed_width_px(26, line) > 540) { line[used] = 0; break; }
        used += bytes;
        p += bytes;
    }
    *cursor = p;
    return used != 0;
}
static void draw_upgrade_notes(uint8_t *fb) {
    const char *cursor = s_update.release.notes;
    char line[sizeof(s_update.release.notes)];
    if (!*cursor) {
        ui_text_fixed(fb, 60, 530, 26, "本次更新暂无说明", EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    for (int row = 0; row < 6 && upgrade_note_line(&cursor, line, sizeof(line)); ++row) {
        if (row == 5 && *cursor) {
            size_t used = strlen(line);
            while (used && (used + 4 > sizeof(line) || ui_text_fixed_width_px(26, line) > 514)) {
                do { --used; } while (used && ((unsigned char)line[used] & 0xc0) == 0x80);
                line[used] = 0;
            }
            memcpy(line + used, "…", 4);
        }
        ui_text_fixed(fb, 60, 530 + row * 38, 26, line, EPD_DRAW_ALIGN_LEFT, false);
    }
}
static EpdRect upgrade_confirm_button(bool online, bool accept) {
    return (EpdRect){accept ? 364 : 60, online ? 842 : 613, 260, 64};
}
#if !KIIKO_S31_SINGLE_READER
static EpdRect upgrade_source_button(pico_update_source_t source) {
    return (EpdRect){source == PICO_UPDATE_SOURCE_GITHUB ? 60 : 352, 480, 272, 62};
}
static EpdRect upgrade_cancel_button(void) {
    return (EpdRect){60, 550, 564, 62};
}
static void draw_upgrade_source_button(uint8_t *fb, pico_update_source_t source) {
    const bool primary = source == PICO_UPDATE_SOURCE_GITHUB;
    settings_button(fb, upgrade_source_button(source),
                    primary ? "从kiikoread获取更新" : "从MindReset获取更新", primary);
}
static const char *upgrade_source_label(pico_update_source_t source) {
    switch (source) {
    case PICO_UPDATE_SOURCE_GITHUB: return "来源：kiikoread";
    case PICO_UPDATE_SOURCE_MINDRESET: return "来源：MindReset";
    default: return "";
    }
}
static app_redraw_t upgrade_online_tap(int x, int y, uint32_t now) {
    const EpdRect primary = upgrade_source_button(PICO_UPDATE_SOURCE_GITHUB);
    const EpdRect backup = upgrade_source_button(PICO_UPDATE_SOURCE_MINDRESET);
    if (s_update.busy) {
        if (!ui_rect_hit(upgrade_cancel_button(), x, y)) return APP_REDRAW_NONE;
        s_upgrade_job = UPGRADE_JOB_NONE;
        s_upgrade_offer_pending = false;
        s_upgrade_notice[0] = 0;
        pico_online_cancel_join();
        pico_online_get_status(&s_update);
        upgrade_remember(now);
        return APP_REDRAW_PAGE;
    }
    pico_update_source_t source;
    if (ui_rect_hit(primary, x, y)) source = PICO_UPDATE_SOURCE_GITHUB;
    else if (ui_rect_hit(backup, x, y)) source = PICO_UPDATE_SOURCE_MINDRESET;
    else return APP_REDRAW_NONE;

    s_upgrade_notice[0] = 0;
    if (s_update.state == PICO_UPDATE_AVAILABLE && s_update.source == source) {
        s_upgrade_confirm = s_upgrade_online = true;
    } else {
        upgrade_schedule(false, source, now);
    }
    return APP_REDRAW_PAGE;
}
#endif
static void upgrade_open(void) {
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    s_upgrade_notice[0] = 0;
#ifdef PICO_MAINTENANCE_BOOTSTRAP
    s_rescue_confirm = s_rescue_write_pending = false;
#endif
    s_page = SETTINGS_UPGRADE;
    return;
#endif
    (void)pico_ota_inspect(PICO_OTA_UPDATE_PATH, &s_local_update);
    pico_online_get_status(&s_update);
    s_upgrade_confirm = s_local_pending = s_upgrade_restart = false;
    s_upgrade_offer_pending = false;
    s_upgrade_job = UPGRADE_JOB_NONE;
    s_upgrade_bar_width = 0;
    upgrade_remember(esp_timer_get_time() / 1000);
    s_upgrade_notice[0] = 0;
    s_page = SETTINGS_UPGRADE;
}
static const char *const TAG = "device_settings";
// 主设置始终单行；大字号只改变字形，字体预览单独保留足够空间。
// Main rows never stack; larger glyphs share one centerline, with extra space only in font previews.
static bool settings_stacked(void) { return app_settings_system_font_size() >= 150; }
typedef enum {
    SETTINGS_APPEARANCE_PAGE, SETTINGS_CONNECTION_PAGE, SETTINGS_LOCK_POWER_PAGE,
    SETTINGS_MAINTENANCE_PAGE, SETTINGS_PAGE_COUNT
} settings_index_page_t;
static settings_index_page_t s_index_page;
void app_home_request_widgets(app_ctx_t *ctx);

typedef enum {
    SETTING_WIDGETS, SETTING_SHELF, SETTING_NAV_STYLE, SETTING_COVER_PROGRESS, SETTING_FONT, SETTING_SIGNATURE,
    SETTING_BATTERY, SETTING_REFRESH, SETTING_WIFI, SETTING_BLE, SETTING_SYNC, SETTING_TIME,
    SETTING_LANGUAGE, SETTING_SOUND, SETTING_LOCK_STYLE, SETTING_PIN, SETTING_AUTO_LOCK,
    SETTING_DOUBLE_UNLOCK, SETTING_POWER, SETTING_UPDATE, SETTING_CONFIG, SETTING_REPAIR,
    SETTING_BOOT, SETTING_RESET, SETTING_FRONTLIGHT, SETTING_KEYS
} settings_item_id_t;

typedef struct {
    const char *label;
    ui_icon_t icon;
    settings_item_id_t id;
    bool toggle;
    const char *english_label;
} settings_item_t;

static const settings_item_t s_appearance_items[] = {
    {"首页组件", UI_ICON_LAYOUT_GRID, SETTING_WIDGETS, false, NULL},
    {"书架样式", UI_ICON_LIBRARY_BIG, SETTING_SHELF, false, NULL},
    {"底栏样式", UI_ICON_SLIDERS_HORIZONTAL, SETTING_NAV_STYLE, false, "Bottom bar style"},
    {"书籍百分比显示", UI_ICON_CHART_COLUMN, SETTING_COVER_PROGRESS, true, "Cover progress badges"},
    {"系统字体", UI_ICON_TYPE, SETTING_FONT, false, NULL},
    {"状态栏签名", UI_ICON_TEXT_ALIGN_START, SETTING_SIGNATURE, false, NULL},
    {"电池百分比", UI_ICON_ZAP, SETTING_BATTERY, true, "Battery percentage"},
    {"屏幕刷新", UI_ICON_SLIDERS_HORIZONTAL, SETTING_REFRESH, false, "Screen refresh"},
};
static const settings_item_t s_connection_items[] = {
    {"WiFi", UI_ICON_WIFI, SETTING_WIFI, false, NULL},
    {"蓝牙翻页器", UI_ICON_BLUETOOTH, SETTING_BLE, false, NULL},
    {"设备同步", UI_ICON_REFRESH_CW, SETTING_SYNC, false, "Device sync"},
    {"日期与时间", UI_ICON_CLOCK, SETTING_TIME, false, NULL},
    {"语言", UI_ICON_TYPE, SETTING_LANGUAGE, false, NULL},
#if KIIKO_S31_SINGLE_READER
    {"按键", UI_ICON_SLIDERS_HORIZONTAL, SETTING_KEYS, false, "Keys"},
#else
    {"声音反馈", UI_ICON_RADIO_TOWER, SETTING_SOUND, true, NULL},
#endif
};
static const settings_item_t s_lock_power_items[] = {
    {"锁屏样式", UI_ICON_TICKET, SETTING_LOCK_STYLE, false, NULL},
    {"锁屏密码", UI_ICON_LOCK, SETTING_PIN, false, NULL},
    {"自动休眠锁屏", UI_ICON_EYE_CLOSED, SETTING_AUTO_LOCK, false, NULL},
    {"双击解锁", UI_ICON_LOCK, SETTING_DOUBLE_UNLOCK, true, NULL},
    {"关机睡眠", UI_ICON_POWER, SETTING_POWER, false, NULL},
#if KIIKO_S31_SINGLE_READER
    {"前光", UI_ICON_SUN, SETTING_FRONTLIGHT, false, "Frontlight"},
#endif
};
static const settings_item_t s_maintenance_items[] = {
    {"系统升级", UI_ICON_DOWNLOAD, SETTING_UPDATE, false, NULL},
    {"保存与恢复", UI_ICON_COPY, SETTING_CONFIG, false, NULL},
    {"系统修复", UI_ICON_ROTATE_CW, SETTING_REPAIR, false, NULL},
    {"BOOT 刷机", UI_ICON_CPU, SETTING_BOOT, false, NULL},
    {"恢复出厂设置", UI_ICON_REFRESH_CW, SETTING_RESET, false, NULL},
};

typedef struct {
    const char *title;
    const char *english_title;
    const settings_item_t *items;
    int count;
} settings_group_t;

#define SETTINGS_GROUP(title, english, items) {title, english, items, sizeof(items) / sizeof((items)[0])}
static const settings_group_t s_settings_groups[SETTINGS_PAGE_COUNT] = {
    [SETTINGS_APPEARANCE_PAGE] = SETTINGS_GROUP("个性化", "Appearance", s_appearance_items),
    [SETTINGS_CONNECTION_PAGE] = SETTINGS_GROUP("连接与通用", "Connection & general", s_connection_items),
    [SETTINGS_LOCK_POWER_PAGE] = SETTINGS_GROUP("锁屏与电源", "Lock & power", s_lock_power_items),
    [SETTINGS_MAINTENANCE_PAGE] = SETTINGS_GROUP("维护", "Maintenance", s_maintenance_items),
};
#undef SETTINGS_GROUP

static EpdRect settings_index_pager(void) {
    return ui_number_pager_area(UI_LOCK_WIDTH / 2, 1020);
}

static EpdRect settings_picker_pager(void) {
    return ui_number_pager_area(UI_LOCK_WIDTH / 2, 1033);
}

static app_redraw_t settings_change_page(int next) {
    if (next < 0 || next >= SETTINGS_PAGE_COUNT || next == (int)s_index_page) return APP_REDRAW_NONE;
    s_index_page = next;
    return APP_REDRAW_PAGE;
}

// 主页面滚动上限：把最后一组的最后一行刚好推到导航栏之上，多留 8px 余量。
// Main-page scroll limit: just enough to bring the last row of the last group above the nav bar,
// with 8 px to spare.
#define SETTINGS_SCROLL_MAX 0
static char s_editor[96], s_editor_notice[80];
static ui_text_edit_t s_editor_input;
static bool s_editor_signature;
static bool s_editor_collage;
static const char *system_font_label(const char *path) {
    if (!path || !path[0]) return "思源黑体";
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    static char stem[TTF_FONT_NAME_MAX];
    snprintf(stem, sizeof(stem), "%s", name);
    size_t len = strlen(stem);
    if (len >= 4 && (!strcasecmp(stem + len - 4, ".ttf") || !strcasecmp(stem + len - 4, ".otf"))) stem[len - 4] = 0;
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    if (len >= 5 && !strcasecmp(stem + len - 5, ".mfpk")) stem[len - 5] = 0;
#endif
    if (!strcasecmp(stem, "Hei")) return "思源黑体（TF 卡）";
    return ttf_font_localized_name(stem);
}
static int system_font_count(void) {
    return 1 + app_font_is_internal(app_settings_system_font_path()) + ttf_font_count();
}
static const char *system_font_choice(int index) {
    if (!index) return "";
    const char *installed = app_settings_system_font_path();
    --index;
    if (app_font_is_internal(installed)) {
        if (!index) return installed;
        --index;
    }
    const ttf_font_item_t *item = ttf_font_item(index);
    return item ? item->path : NULL;
}

typedef struct {
    EpdRect size, preview;
    int preview_title, font_title, first, row_height, slots;
} system_font_layout_t;
static system_font_layout_t system_font_layout(void) {
    system_font_layout_t l = settings_stacked()
        ? (system_font_layout_t){{36,197,612,183},{36,471,612,216},413,722,785,142,2}
        : (system_font_layout_t){{36,197,612,100},{36,379,612,154},322,560,615,99,4};
    l.slots=(settings_viewport_end()-42-l.first)/l.row_height;
    return l;
}
static EpdRect system_font_item_rect(int slot) {
    system_font_layout_t l = system_font_layout();
    return settings_row_rect(l.first, slot, l.row_height);
}
static EpdRect settings_size_rect(int index) {
    return (EpdRect){36 + (index % 2) * 316, SETTINGS_GROUP_Y + (index / 2) * SETTINGS_ROW_H,
                     296, SETTINGS_ROW_H};
}
static EpdRect system_font_sync_button(bool sync) { return (EpdRect){sync ? 351 : 72,683,261,74}; }
static void draw_system_font_sync(uint8_t *fb) {
    // 仅一个有界弹窗，不额外打开阅读字体。/ One bounded dialog; never load the reading face here.
    settings_card(fb,(EpdRect){48,389,588,401},28);
    ui_text_fixed_vc(fb,342,448,32,"同步到阅读字体？",EPD_DRAW_ALIGN_CENTER,false);
    char name[80]; snprintf(name,sizeof(name),"已选择「%s」",system_font_label(s_font_sync_path));
    while (ui_text_fixed_width_px(27,name) > 520 && strlen(name) > 6) {
        size_t n = strlen(name) - 1;
        while (n && ((unsigned char)name[n] & 0xc0) == 0x80) --n;
        name[n] = 0;
    }
    ui_text_fixed_vc(fb,342,516,27,name,EPD_DRAW_ALIGN_CENTER,false);
    ui_text_fixed_vc(fb,342,570,24,"是否让阅读正文也使用这个字体？",EPD_DRAW_ALIGN_CENTER,false);
    ui_text_fixed_vc(fb,342,614,23,s_notice[0]?s_notice:"不同步时，保留原来的阅读字体。",EPD_DRAW_ALIGN_CENTER,false);
    for (int i=0;i<2;++i) {
        EpdRect r=system_font_sync_button(i);
        ui_fill_round_rect_aa(fb,r,20,i ? UI_GRAY_BLACK : UI_MAIN_SURFACE_GRAY);
        ui_text_fixed_vc(fb,r.x+r.width/2,r.y+r.height/2,25,i ? "同步阅读字体" : "仅系统字体",EPD_DRAW_ALIGN_CENTER,i);
    }
}
static int s_year, s_month, s_day, s_hour, s_minute;
static bool settings_page_keys(int *page, int *pages) {
    switch (s_page) {
    case SETTINGS_SYSTEM_FONT: {
        const int slots = system_font_layout().slots;
        *page = s_font_sync_confirm ? 0 : s_font_page;
        *pages = s_font_sync_confirm ? 1 : (system_font_count() + slots - 1) / slots;
        return true;
    }
    case SETTINGS_UPGRADE:
    case SETTINGS_BOOT:
        *page = 0;
        *pages = 1;
        return true;
    default:
        return false;
    }
}
static bool s_lock_reader = true, s_lock_style_pending, s_resume_lock_style;

void app_device_settings_resume_lock_style(void) {
    s_resume_lock_style = true;
}

static uint8_t *s_lock_style_preview;
static bool s_lock_style_ready;
static const size_t s_lock_style_bytes = 684u * 1216u / 2u;
static bool lock_collage_fullscreen(void) {
    return s_page == SETTINGS_LOCK_STYLE_FULLSCREEN && s_lock_style_ready &&
           !s_lock_reader && app_settings_lock_style() == APP_LOCK_COLLAGE;
}
static EpdRect lock_style_tab(bool reader) { return (EpdRect){reader ? 36 : 350, 190, 298, 54}; }
static EpdRect lock_style_choice(int row) { return (EpdRect){36, 300 + row * 68, 264, 68}; }
static EpdRect lock_pattern_source_rect(int row) { return (EpdRect){36, 670 + 76 * row, 264, 62}; }
static EpdRect lock_style_fullscreen(void) { return (EpdRect){36, 871, 612, 66}; }
static void lock_style_release(void) {
    free(s_lock_style_preview);
    s_lock_style_preview = NULL;
    s_lock_style_ready = s_lock_style_pending = false;
}
static void lock_style_refresh(void) {
    s_lock_style_ready = false;
    s_lock_style_pending = true;
}
static void lock_style_draw(uint8_t *fb) {
    for (int i = 0; i < 2; ++i) {
        const bool reader = i == 0;
        const bool active = reader == s_lock_reader;
        EpdRect r = lock_style_tab(reader);
        ui_fill_round_rect_aa(fb, r, 22, active ? UI_GRAY_BLACK : ui_main_module_gray());
        if (active) {
            ui_text_box(fb, r, 25, reader ? "阅读书封" : "锁屏壁纸", EPD_DRAW_ALIGN_CENTER, true);
        } else {
            ui_text_composite_vc(fb, r.x + r.width / 2, r.y + r.height / 2, ui_text_effective_px(25),
                                 reader ? "阅读书封" : "锁屏壁纸", EPD_DRAW_ALIGN_CENTER, ui_contrast_gray(0x50));
        }
    }
    const uint8_t saved = s_lock_reader ? app_settings_reader_lock_style() : app_settings_lock_style();
    const uint8_t first = s_lock_reader ? APP_LOCK_PNG_COVER : APP_LOCK_WALLPAPER;
    const char *labels[] = {s_lock_reader ? "透明书封" : "壁纸图片", "阅读票根",
                            "书架拼贴", "复古波点", "水波环纹"};
    const uint8_t styles[] = {first, APP_LOCK_TICKET, APP_LOCK_COLLAGE, APP_LOCK_PRESS, APP_LOCK_RINGS};
    const int count = s_lock_reader ? 2 : 5;
    EpdRect group = lock_style_choice(0);
    group.height *= count;
    settings_card(fb, group, 22);
    for (int i = 0; i < count; ++i) {
        const bool selected = styles[i] == saved;
        const EpdRect r = lock_style_choice(i);
        const int cy = r.y + r.height / 2;
        if (i) ui_fill_rect_fast((EpdRect){52, r.y, 232, 1}, 0xcc, fb);
        int px = 23;
        while (px > 12 && ui_text_fixed_width_px(ui_text_effective_px(px), labels[i]) > 196) --px;
        ui_text_composite_vc(fb, 52, cy, ui_text_effective_px(px), labels[i], EPD_DRAW_ALIGN_LEFT,
                             ui_contrast_gray(selected ? UI_GRAY_BLACK : 0x50));
        if (selected) settings_selected(fb, 276, cy);
        else if (!i) ui_draw_icon(fb, 276, cy, 24, UI_ICON_CHEVRON_RIGHT, 0x60);
    }
    const bool pattern = !s_lock_reader && ui_lock_pattern_style(saved);
    const app_lock_art_source_t source = pattern ? app_settings_lock_art_source(saved) : APP_LOCK_ART_IMAGE;
    if (pattern) {
        const bool configured = source == APP_LOCK_ART_BOOK || app_settings_lock_art_wallpaper(saved)[0];
        const char *const sources[] = {"自选壁纸", "书籍封面"};
        for (int i = 0; i < 2; ++i) {
            const EpdRect r = lock_pattern_source_rect(i);
            const bool selected = configured && (int)source == i;
            ui_fill_round_rect_aa(fb, r, 18, ui_main_module_gray());
            ui_text_box(fb, (EpdRect){r.x + 16, r.y, r.width - 64, r.height}, 24,
                        sources[i], EPD_DRAW_ALIGN_LEFT, false);
            if (selected) settings_selected(fb, r.x + r.width - 25, r.y + r.height / 2);
            else ui_draw_icon(fb, r.x + r.width - 25, r.y + r.height / 2, 24, UI_ICON_CHEVRON_RIGHT, 0x60);
        }
    } else if (saved == APP_LOCK_TICKET) {
        const bool dark = app_settings_ticket_dark();
        const char *const tones[] = {"白底票根", "黑底票根"};
        for (int i = 0; i < 2; ++i) {
            const EpdRect r = lock_pattern_source_rect(i);
            const bool selected = dark == (i == 1);
            ui_fill_round_rect_aa(fb, r, 18, selected ? UI_GRAY_BLACK : ui_main_module_gray());
            ui_text_box(fb, (EpdRect){r.x + 16, r.y, r.width - 32, r.height}, 24,
                        tones[i], EPD_DRAW_ALIGN_CENTER, selected);
        }
    } else if (!s_lock_reader && saved == APP_LOCK_COLLAGE) {
        const EpdRect r = lock_pattern_source_rect(0);
        const char *custom = app_settings_collage_name();
        const char *shown = custom[0] ? custom : app_settings_device_name();
        ui_fill_round_rect_aa(fb, r, 18, ui_main_module_gray());
        ui_text_box(fb, (EpdRect){r.x + 16, r.y, 110, r.height}, 22, "拼贴名字", EPD_DRAW_ALIGN_LEFT, false);
        ui_text_box(fb, (EpdRect){r.x + 116, r.y, r.width - 150, r.height}, 20,
                    shown[0] ? shown : "默认", EPD_DRAW_ALIGN_RIGHT, false);
        ui_draw_icon(fb, r.x + r.width - 25, r.y + r.height / 2, 24, UI_ICON_CHEVRON_RIGHT, 0x60);
    }
    EpdRect image = {331, 313, 294, 522};
    ui_fill_round_rect_aa(fb, (EpdRect){308, 300, 340, 547}, 22, ui_main_module_gray());
    if (s_lock_style_ready) {
        book_lock_bookmark_preview_paint(fb, s_lock_style_preview, image);
    } else {
        ui_text_box(fb, image, 23, s_lock_style_pending ? "正在生成预览" :
                    pattern ? (source == APP_LOCK_ART_BOOK ? "暂无可用的最近书封" : "请选图源或检查 TF 卡") :
                    saved == APP_LOCK_PNG_COVER || saved == APP_LOCK_WALLPAPER ? "请先选择图片" : "暂无预览",
                    EPD_DRAW_ALIGN_CENTER, false);
    }
    EpdRect button = lock_style_fullscreen();
    ui_fill_round_rect_aa(fb, button, 22, s_lock_style_ready ? UI_GRAY_BLACK : ui_main_module_gray());
    ui_text_box(fb, button, 25, "全屏预览", EPD_DRAW_ALIGN_CENTER, s_lock_style_ready);
    if (s_notice[0])
        ui_text_box(fb, (EpdRect){36, 967, 612, 48}, 22, s_notice, EPD_DRAW_ALIGN_CENTER, false);
}
static app_redraw_t lock_style_tick(app_ctx_t *ctx) {
    if (s_page != SETTINGS_LOCK_STYLE || !s_lock_style_pending || (ctx->touch && ctx->touch->touched))
        return APP_REDRAW_NONE;
    s_lock_style_pending = false;
    if (!s_lock_style_preview) s_lock_style_preview = heap_caps_malloc(s_lock_style_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_lock_style_preview) return APP_REDRAW_PAGE;
    memset(s_lock_style_preview, 0xff, s_lock_style_bytes);
    const uint8_t style = s_lock_reader ? app_settings_reader_lock_style() : app_settings_lock_style();
    app_lock_font_t font = {0};
    app_font_begin_lock(&font);
    switch (style) {
    case APP_LOCK_PRESS:
    case APP_LOCK_RINGS:
        s_lock_style_ready = ui_lock_pattern_draw_selected(s_lock_style_preview, style);
        break;
    case APP_LOCK_PNG_COVER:
        book_ticket_draw_preview_background(s_lock_style_preview);
        s_lock_style_ready = book_lock_bookmark_draw(s_lock_style_preview, app_settings_bookmark_path());
        break;
    case APP_LOCK_WALLPAPER:
        s_lock_style_ready = app_settings_wallpaper_path()[0] &&
            ui_wallpaper_prepare_lock(s_lock_style_preview, app_settings_wallpaper_path());
        break;
    case APP_LOCK_COLLAGE:
        // 预览和锁屏复用经身份和校验和验证的 4-bit 整帧。/ Preview and lock share the identity-checked, checksummed 4-bit frame.
        s_lock_style_ready = book_lock_collage_draw(s_lock_style_preview);
        break;
    default:
        s_lock_style_ready = book_ticket_draw_preview(s_lock_style_preview, s_lock_reader);
        break;
    }
    app_font_end_lock(&font);
    if (!s_lock_style_ready) lock_style_release();
    return APP_REDRAW_PAGE;
}
static void profile_editor_open(bool signature) {
    s_editor_signature = signature;
    s_editor_collage = false;
    snprintf(s_editor, sizeof(s_editor), "%s", signature ? app_settings_status_signature() : app_settings_device_name());
    ui_text_edit_init(&s_editor_input, s_editor, sizeof(s_editor));
    s_editor_notice[0] = 0;
    ui_keyboard_begin(&s_editor_input, false);
    s_page = SETTINGS_TEXT_EDIT;
}
static void collage_name_editor_open(void) {
    s_editor_signature = false;
    s_editor_collage = true;
    snprintf(s_editor, sizeof(s_editor), "%s", app_settings_collage_name());
    ui_text_edit_init(&s_editor_input, s_editor, sizeof(s_editor));
    s_editor_notice[0] = 0;
    ui_keyboard_begin(&s_editor_input, false);
    s_page = SETTINGS_TEXT_EDIT;
}




static int days_in_month(int year, int month) {
    static const int days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (month == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))) return 29;
    return days[month - 1];
}

// 公历日期转 UTC 天数；界面统一按北京时间 UTC+8 编辑。
// Convert a Gregorian date to UTC days; the editor uses Beijing time (UTC+8).
static int64_t civil_days(int year, int month, int day) {
    year -= month <= 2;
    int era = year / 400;
    int yoe = year - era * 400;
    int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + doe - 719468;
}

static void time_open(void) {
    time_t now = time(NULL);
    if (now < 1704067200) {
        const pmu_snapshot_t *pmu = read_pico_pmu_get();
        if (pmu && pmu->time_synced && pmu->unix_sec >= 1704067200) now = pmu->unix_sec;
    }
    if (now < 1704067200) {
        char month[4] = "Jan"; int day = 1, year = 2024;
        if (sscanf(__DATE__, "%3s %d %d", month, &day, &year) != 3) {
            strcpy(month, "Jan"); day = 1; year = 2024;
        }
        static const char *const months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        int m = 1; while (m < 12 && strcmp(month, months[m - 1])) ++m;
        s_year = year; s_month = m; s_day = day; s_hour = s_minute = 0;
    } else {
        struct tm date;
        time_t local = now + 8 * 3600;
        gmtime_r(&local, &date);
        s_year = date.tm_year + 1900; s_month = date.tm_mon + 1; s_day = date.tm_mday;
        s_hour = date.tm_hour; s_minute = date.tm_min;
    }
    s_notice[0] = 0;
    s_page = SETTINGS_TIME_EDIT;
}

static void time_adjust(int field, int step) {
    if (field == 0) s_year = s_year + step > 2099 ? 2024 : s_year + step < 2024 ? 2099 : s_year + step;
    if (field == 1) s_month = s_month + step > 12 ? 1 : s_month + step < 1 ? 12 : s_month + step;
    if (field == 2) s_day = s_day + step > days_in_month(s_year, s_month) ? 1 :
                            s_day + step < 1 ? days_in_month(s_year, s_month) : s_day + step;
    if (field == 3) s_hour = (s_hour + step + 24) % 24;
    if (field == 4) s_minute = (s_minute + step + 60) % 60;
    if (s_day > days_in_month(s_year, s_month)) s_day = days_in_month(s_year, s_month);
}

static bool time_save(void) {
    int64_t epoch = civil_days(s_year, s_month, s_day) * 86400 +
                    s_hour * 3600 + s_minute * 60 - 8 * 3600;
    if (epoch < 1704067200 || epoch > 4102444799LL) return false;
    struct timeval tv = {.tv_sec = (time_t)epoch, .tv_usec = 0};
    if (settimeofday(&tv, NULL)) return false;
    uint8_t payload[4] = {(uint8_t)epoch, (uint8_t)(epoch >> 8),
                          (uint8_t)(epoch >> 16), (uint8_t)(epoch >> 24)};
    esp_err_t err = read_pico_pmu_cmd(PMU_CMD_TIME_SYNC, payload, sizeof(payload));
    if (err == ESP_OK) err = read_pico_pmu_cmd(PMU_CMD_TIME_GET, NULL, 0);
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    if (err != ESP_OK || !pmu || !pmu->time_synced) {
        snprintf(s_notice, sizeof(s_notice), "系统时间已设置，PMU 同步失败");
        return false;
    }
    snprintf(s_notice, sizeof(s_notice), "时间已保存，并同步到电源管理芯片");
    s_page = SETTINGS_TIME;
    return true;
}

static bool settings_plain_list(void) {
    return s_page==SETTINGS_MAIN||s_page==SETTINGS_BLUETOOTH||s_page==SETTINGS_BLE_SCAN;
}
static void settings_value(uint8_t *fb,int x,int cy,int px,const char *value) {
    char shown[128]; snprintf(shown,sizeof(shown),"%s",value);
    size_t n=strlen(shown);
    bool arrow=n>=3 && !strcmp(shown+n-3,"›");
    if (arrow) {
        shown[n-=3]=0;
        while (n && shown[n-1]==' ') shown[--n]=0;
        ui_draw_icon(fb,x-4,cy,26,UI_ICON_CHEVRON_RIGHT,0x60);
    }
    ui_text_composite_vc(fb,x-(arrow?28:0),cy,ui_text_effective_px(px),shown,EPD_DRAW_ALIGN_RIGHT,ui_contrast_gray(0x50));
}
static void section(uint8_t *fb, int y, const char *title) {
    ui_text_composite_vc(fb, 40, ui_text_ink_center_y(y, 22, title), ui_text_effective_px(22),
                         title, EPD_DRAW_ALIGN_LEFT, ui_contrast_gray(0x50));
}

/* ---- 蓝牙翻页器子页的版式 / Layout of the Bluetooth sub-page ---- */

// 行高比 setting_group 的 68 略大，因为这一页每行右侧常常要放一个按钮。
// Rows are a little taller than setting_group's 68 because these rows often carry a button.
#define BLE_ROW_H 84
// 按钮右缘与 row() 的值右缘对齐；值文字右端再让出按钮宽度，两者不重叠。
// The button's right edge aligns with row()'s value edge; the value text then stops short of the
// button, so the two never overlap.
#define BLE_BTN_W 118
#define BLE_BTN_RIGHT 624
#define BLE_VALUE_RIGHT (BLE_BTN_RIGHT - BLE_BTN_W - 17)

// 渲染和命中测试都调这个函数，两边看到的是同一份坐标——否则会出现「按钮画在这儿、
// 点在别处」，这一页之前就是这么坏的。
// Rendering and hit testing both call this, so they see identical coordinates. Without it a
// control ends up drawn in one place and tapped in another, which is exactly how this page was
// broken before.
typedef struct {
    int toggle_top;                  // 开关卡片顶；-1 表示被学习提示取代 / switch card top, -1 when the learn prompt replaces it
    int status_top;
    int notice_top;                  // -1 表示没有提示 / -1 when absent
    int bonds_title_top;
    int bond_top[BLE_PT_MAX_BONDS];  // 已配对行顶；-1 表示该位不存在 / bonded row tops, -1 when absent
    int bond_rows;
    int scan_entry_top;              // 「扫描设备 ›」入口行顶 / the "scan devices" entry row
    int learn_title_top;
    int reverse_top;
    int learn_top[2];
    int content_bottom;              // 内容底，用于滚动上限 / content bottom, for the scroll limit
} ble_layout_t;

static ble_layout_t ble_layout(void) {
    ble_layout_t l;
    memset(&l, 0, sizeof(l));
    int y = 202 - s_ble_scroll;
    l.toggle_top = s_ble_learning || s_ble_feedback[0] ? -1 : y;
    y += (l.toggle_top < 0 ? 126 : BLE_ROW_H) + 38;
    l.status_top = y;
    y += BLE_ROW_H + 20;
    l.notice_top = s_ble_notice[0] ? y : -1;
    if (s_ble_notice[0]) y += 38;
    l.bonds_title_top = y;
    y += 38;
    l.bond_rows = (int)ble_pt_bond_count();
    for (int i = 0; i < BLE_PT_MAX_BONDS; ++i)
        l.bond_top[i] = i < l.bond_rows ? y + i * BLE_ROW_H : -1;
    y += (l.bond_rows ? l.bond_rows : 1) * BLE_ROW_H;
    l.scan_entry_top = y;
    y = l.scan_entry_top + BLE_ROW_H + 30;
    l.learn_title_top = y;
    l.reverse_top = y + 38;
    l.learn_top[0] = l.reverse_top + BLE_ROW_H;
    l.learn_top[1] = l.learn_top[0] + BLE_ROW_H;
    l.content_bottom = l.learn_top[1] + BLE_ROW_H;
    return l;
}

// 一行的左标签 + 让出按钮后的右值，外加分隔线。与 row() 同高，但右端不会压到按钮。
// A row's left label plus a right value that stops short of the button, with the usual divider.
// Same height as row(), but the value never runs under the button.
// 学到的键按整帧显示：帧里非零的字节照原样列出来。同一个键每次按下发的字节一样，所以这串
// 标识每次都一样；不同的键只要有一个字节不同，读出来就不同。
// A learned key shows its whole frame: the non-zero bytes, in order. The same key sends the same
// bytes every press, so this identifier never changes, and two keys that differ in any byte read
// differently.
static void format_bound_key(const ble_pt_frame_t *frame, char *out, size_t size) {
    if (!frame || !frame->len) {
        if (size) out[0] = 0;
        return;
    }
    size_t used = 0;
    unsigned shown = 0;
    for (size_t i = 0; i < frame->len && used + 4 < size; ++i) {
        if (!frame->bytes[i]) continue;
        if (shown == 3) {  // 值列只有 140px：最多列 3 个字节，多的用 + 表示 / the value column holds three
            snprintf(out + used, size - used, " +");
            return;
        }
        const int written = snprintf(out + used, size - used, shown ? " %02X" : "%02X", frame->bytes[i]);
        if (written <= 0) break;
        used += (size_t)written;
        ++shown;
    }
    if (!shown) snprintf(out, size, "00");  // 理论上到不了：全零帧不给绑 / unreachable: a zero frame is never bound
}

static void ble_row(uint8_t *fb, int y, const char *label, const char *value) {
    if (y + BLE_ROW_H < 190 || y >= settings_viewport_end()) return;
    char name[96]; snprintf(name, sizeof(name), "%s", label);
    fit_value(name, 290);
    ui_text_vc(fb, 60, y + 38, 26, name, EPD_DRAW_ALIGN_LEFT, false);
    if (value && value[0]) {
        char shown[96]; snprintf(shown, sizeof(shown), "%s", value); fit_value(shown, 140);
        settings_value(fb,BLE_VALUE_RIGHT,y+38,21,shown);
    }
}

// 行右侧的按钮。竖直居中于该行，右缘与值文字对齐。
// The button on a row's right: vertically centred in the row, right edge aligned with the value.
static EpdRect ble_button_rect(int row_top) {
    return (EpdRect){BLE_BTN_RIGHT - BLE_BTN_W, row_top + 10, BLE_BTN_W, 56};
}

// 三级页：进页即持续扫描，选中一台连上就退回二级页。列表长了也不影响二级页。
// Third-level page: scanning starts on entry and runs continuously; picking a device connects
// and returns to level two. A long list never affects the page above it.
typedef struct {
    int devices_top;
    int device_rows;
    int status_top;
    int content_bottom;
} ble_scan_layout_t;

// 扫描列表只列真的广播了名字的设备。没有广播名时组件把地址回落成名字，那一行对用户
// 认不出是什么设备，而且地址太长会把信号强度挤掉。
// The scan list shows only devices that actually advertised a name. Without one the component
// falls back to the address: nothing the user can recognise, and long enough to crowd the signal
// strength off the row.
static bool ble_scan_visible(const ble_pt_device_t *dev) {
    return dev != NULL && dev->has_name;
}

static int ble_scan_visible_count(void) {
    int visible = 0;
    const uint8_t count = ble_pt_device_count();
    for (uint8_t i = 0; i < count; ++i) {
        if (ble_scan_visible(ble_pt_device(i))) ++visible;
    }
    return visible;
}

// 取第 row 台有名字的设备；遍历顺序仍是组件的原始顺序。
// The row-th device that has a name; the walk keeps the component's order.
static const ble_pt_device_t *ble_scan_visible_at(int row) {
    if (row < 0) return NULL;
    const uint8_t count = ble_pt_device_count();
    int seen = 0;
    for (uint8_t i = 0; i < count; ++i) {
        const ble_pt_device_t *dev = ble_pt_device(i);
        if (!ble_scan_visible(dev)) continue;
        if (seen++ == row) return dev;
    }
    return NULL;
}

static ble_scan_layout_t ble_scan_layout(void) {
    ble_scan_layout_t l;
    memset(&l, 0, sizeof(l));
    l.status_top = 200;
    l.devices_top = 300;
    l.device_rows = ble_scan_visible_count();
    l.content_bottom = l.devices_top + (l.device_rows ? l.device_rows * BLE_ROW_H : 68) + 40;
    return l;
}
static void back_header(uint8_t *fb, const char *title) {
    ui_text_vc(fb, 342, 107, 34, title, EPD_DRAW_ALIGN_CENTER, false);

}

/* ---- 设备同步 / Device sync ---- */
// 角色 -1 表示还没选；绘制游标记录已经上屏的状态，避免每个 tick 都整页重刷。
// Role -1 means nothing chosen yet; the draw cursor records what is already on the panel so the
// page is not repainted on every tick.
static int s_devsync_role = -1;
static unsigned s_devsync_code;
static int s_devsync_percent = -1;
static kiiko_sync_state_t s_devsync_state = KIIKO_SYNC_IDLE;
static esp_err_t s_devsync_start_error = ESP_OK;
static int64_t s_devsync_done_ms;
static const kiiko_sync_io_t s_devsync_io = {app_settings_sync_export, app_settings_sync_import};

static void devsync_leave(void) {
    kiiko_sync_status_t st;
    kiiko_sync_get_status(&st);
    const bool restart = s_devsync_role == (int)KIIKO_SYNC_ROLE_RECEIVE && st.state == KIIKO_SYNC_DONE;
    kiiko_sync_stop();
    s_devsync_role = -1;
    s_devsync_done_ms = 0;
    // 接收方已经写入设置，离开也先重启，别让旧缓存继续跑。
    // The receiver already wrote the settings; restart even when leaving so stale caches stop running.
    if (restart) esp_restart();
}

static void devsync_open(void) {
    devsync_leave();
    s_devsync_state = KIIKO_SYNC_IDLE;
    s_devsync_code = 0;
    s_devsync_percent = -1;
    s_devsync_start_error = ESP_OK;
    s_page = SETTINGS_DEVICE_SYNC;
}

static void devsync_start(kiiko_sync_role_t role) {
    if (kiiko_sync_active()) kiiko_sync_stop();
    s_devsync_role = (int)role;
    s_devsync_code = 0;
    s_devsync_percent = 0;
    s_devsync_done_ms = 0;
    s_devsync_start_error = ESP_OK;
    s_devsync_state = KIIKO_SYNC_SCANNING;
    const esp_err_t error = kiiko_sync_start(role, &s_devsync_io);
    if (error != ESP_OK) {
        s_devsync_start_error = error;
        s_devsync_state = KIIKO_SYNC_FAILED;
    }
}

// 失败原因 = 失败阶段 + 具体错误码，避免只显示一个 ESP_ERR_* 名字。
// Failure reason = failed phase + concrete error, never a bare ESP_ERR_* name.
static void devsync_failure_text(const kiiko_sync_status_t *st, esp_err_t error, char *text, size_t size) {
    const char *where = st->failed_from == KIIKO_SYNC_SCANNING ? "未找到另一台设备"
                      : st->failed_from == KIIKO_SYNC_PAIRED ? "配对后连接中断"
                      : st->failed_from == KIIKO_SYNC_TRANSFERRING ? "传输中断"
                      : st->failed_from == KIIKO_SYNC_APPLYING ? "写入设置失败"
                      : "同步失败";
    const char *why = error == ESP_ERR_TIMEOUT ? "等待超时"
                    : error == ESP_ERR_INVALID_CRC ? "数据校验失败"
                    : error == ESP_ERR_INVALID_RESPONSE ? "配对码或被拒绝"
                    : error == ESP_ERR_NO_MEM ? "内存不足"
                    : error == ESP_ERR_INVALID_SIZE ? "设置数据为空或过大"
                    : error == ESP_ERR_INVALID_STATE ? "射频被占用或已取消"
                    : error == ESP_ERR_NOT_FOUND ? "没有可同步的数据"
                    : error == ESP_FAIL ? "协议错误"
                    : error == ESP_ERR_INVALID_ARG ? "设置数据无效"
                    : error == ESP_ERR_NOT_SUPPORTED ? "对端版本不支持"
                    : NULL;
    if (why) snprintf(text, size, "%s：%s", where, why);
    else if (error != ESP_OK) snprintf(text, size, "%s（错误码 0x%X）", where, (unsigned)error);
    else snprintf(text, size, "%s，请两端重试", where);
}

static void devsync_status_line(const kiiko_sync_status_t *st, esp_err_t error, char *text, size_t size) {
    switch (st->state) {
    case KIIKO_SYNC_SCANNING: snprintf(text, size, "正在搜索另一台设备…"); break;
    case KIIKO_SYNC_PAIRED: snprintf(text, size, "已找到另一台设备"); break;
    case KIIKO_SYNC_TRANSFERRING:
        snprintf(text, size, st->role == KIIKO_SYNC_ROLE_SEND ? "正在发送设置 %u%%" : "正在接收设置 %u%%",
                 st->percent);
        break;
    case KIIKO_SYNC_APPLYING: snprintf(text, size, "正在写入设置…"); break;
    case KIIKO_SYNC_DONE: snprintf(text, size, "同步完成"); break;
    case KIIKO_SYNC_FAILED: devsync_failure_text(st, error, text, size); break;
    default: snprintf(text, size, "准备中…"); break;
    }
}

static void draw_device_sync(uint8_t *fb) {
    back_header(fb, PICO_SETTINGS_TEXT("设备同步", "Device sync"));
    kiiko_sync_status_t st;
    kiiko_sync_get_status(&st);
    const esp_err_t error = st.error ? st.error : s_devsync_start_error;
    if (s_devsync_role < 0) {
        settings_group_frame(fb, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        const int cy = SETTINGS_GROUP_Y + SETTINGS_ROW_H / 2;
        settings_menu_line(fb, 60, cy, PICO_SETTINGS_TEXT("发送配置", "Send settings"), NULL, true);
        settings_menu_line(fb, 60, cy + SETTINGS_ROW_H, PICO_SETTINGS_TEXT("接收配置", "Receive settings"), NULL, true);
        ui_text(fb, 48, 458, 20, PICO_SETTINGS_TEXT("接收方会覆盖自己的设置，完成后自动重启。", "The receiver replaces its settings and restarts."), EPD_DRAW_ALIGN_LEFT, false);
        settings_navigation(fb);
        return;
    }
    const bool receive = s_devsync_role == (int)KIIKO_SYNC_ROLE_RECEIVE;
    section(fb, 236, receive ? "接收端" : "发射端");
    settings_card(fb, (EpdRect){36, 286, 612, 232}, 22);
    char line[96];
    devsync_status_line(&st, error, line, sizeof(line));
    ui_text(fb, 60, 316, 26, line, EPD_DRAW_ALIGN_LEFT, false);
    if (st.state == KIIKO_SYNC_PAIRED) {
        char code[32];
        snprintf(code, sizeof(code), "配对码 %04u", st.code);
        // 最后一个参数是反色而不是加粗；配对码用正色大字，并按系统字号缩到卡片内。
        // The last argument inverts the ink, it is not bold; draw the code solid and shrink it
        // to the card under the system text scale.
        int code_px = 44;
        while (code_px > 24 && ui_text_fixed_width_px(ui_text_effective_px(code_px), code) > 548) --code_px;
        ui_text_vc(fb, 342, 396, code_px, code, EPD_DRAW_ALIGN_CENTER, false);
        ui_text(fb, 60, 452, 20, receive ? "与另一台设备核对后点下面的按钮" : "等待接收端确认…",
                EPD_DRAW_ALIGN_LEFT, false);
    } else if (st.state == KIIKO_SYNC_TRANSFERRING || st.state == KIIKO_SYNC_APPLYING) {
        char progress[64];
        snprintf(progress, sizeof(progress), "%u%% · %u / %u KB", st.percent,
                 (unsigned)(st.done / 1024u), (unsigned)(st.total / 1024u));
        ui_text(fb, 60, 372, 22, progress, EPD_DRAW_ALIGN_LEFT, false);
        ui_fill_round_rect_aa(fb, (EpdRect){60, 418, 564, 18}, 9, UI_SURFACE_SHADE(0xd8));
        const int width = (int)((564u * st.percent) / 100u);
        if (width > 0) ui_fill_round_rect_aa(fb, (EpdRect){60, 418, width, 18}, 9, UI_GRAY_BLACK);
        ui_text(fb, 60, 460, 19, receive ? "请勿退出此页或关机" : "请保持两台设备靠近",
                EPD_DRAW_ALIGN_LEFT, false);
    } else if (st.state == KIIKO_SYNC_DONE) {
        ui_text(fb, 60, 372, 22, receive ? "设置已写入，正在重启…" : "另一台设备已应用这些设置",
                EPD_DRAW_ALIGN_LEFT, false);
    } else if (st.state == KIIKO_SYNC_FAILED) {
        ui_text(fb, 60, 372, 20, "可以返回后重新选择角色再试一次", EPD_DRAW_ALIGN_LEFT, false);
    } else {
        ui_text(fb, 60, 372, 20, "另一台设备也请在此页选择相反的角色", EPD_DRAW_ALIGN_LEFT, false);
    }
    if (receive && st.state == KIIKO_SYNC_PAIRED)
        settings_button(fb, (EpdRect){36, 556, 612, 92}, "确认接收并覆盖本机设置", true);
    if (st.state == KIIKO_SYNC_SCANNING || st.state == KIIKO_SYNC_PAIRED ||
        st.state == KIIKO_SYNC_TRANSFERRING)
        settings_button(fb, (EpdRect){36, 700, 612, 83}, "取消同步", false);
    else if (st.state == KIIKO_SYNC_FAILED || (st.state == KIIKO_SYNC_DONE && !receive))
        settings_button(fb, (EpdRect){36, 700, 612, 83}, "返回设置", false);
    settings_navigation(fb);
}

// 轮询同步状态；只有阶段、配对码或十个百分点的进度变化才重画整页。
// Poll the sync state; repaint only on phase, pairing-code or ten-percent progress changes.
static app_redraw_t devsync_tick(app_ctx_t *ctx) {
    kiiko_sync_status_t st;
    kiiko_sync_get_status(&st);
    const bool receive = s_devsync_role == (int)KIIKO_SYNC_ROLE_RECEIVE;
    if (st.state != s_devsync_state || st.code != s_devsync_code ||
        (st.state == KIIKO_SYNC_TRANSFERRING && (int)st.percent >= s_devsync_percent + 10)) {
        s_devsync_state = st.state;
        s_devsync_code = st.code;
        s_devsync_percent = (int)st.percent;
        return APP_REDRAW_PAGE;
    }
    if (st.state == KIIKO_SYNC_DONE && receive) {
        if (!s_devsync_done_ms) s_devsync_done_ms = ctx->now_ms;
        else if (ctx->now_ms - s_devsync_done_ms > 1500) esp_restart();
    }
    return APP_REDRAW_NONE;
}

static void settings_fit_text(char *value, int px, int width) {
    while (value[0] && ui_text_fixed_width_px(ui_text_effective_px(px),value)>width) {
        size_t n=strlen(value)-1;while(n&&((unsigned char)value[n]&0xc0)==0x80)--n;value[n]=0;
    }
}
static void fit_value(char *value, int width) { settings_fit_text(value,20,width); }

static EpdRect settings_switch_rect(int center_y) {
    return (EpdRect){556, center_y - 19, 68, 38};
}

static EpdRect settings_switch_dirty(int top, int height) {
    const EpdRect r = settings_switch_rect(top + height / 2);
    // 仅刷新开关本身（四周留 2px 覆盖 AA 描边），不再重刷整行文字与分隔线。
    return (EpdRect){r.x - 2, r.y - 2, r.width + 4, r.height + 4};
}

static EpdRect settings_check_pair_dirty(int old_row, int new_row) {
    int first = new_row, last = new_row;
    if (old_row >= 0 && old_row < first) first = old_row;
    if (old_row >= 0 && old_row > last) last = old_row;
    const int y0 = SETTINGS_GROUP_Y + first * SETTINGS_ROW_H + SETTINGS_ROW_H / 2 - 16;
    const int y1 = SETTINGS_GROUP_Y + last * SETTINGS_ROW_H + SETTINGS_ROW_H / 2 + 16;
    // 仅刷新右侧对勾窄列（x=592..626，避开卡片外框与左侧文案），由 fast26 差分保持底白/分隔线静止。
    return (EpdRect){592, y0, 34, y1 - y0};
}

static void settings_switch(uint8_t *fb, int center_y, bool active) {
    const EpdRect track = settings_switch_rect(center_y);
    if (active) {
        ui_fill_round_rect_aa(fb, track, 19, UI_GRAY_BLACK);
        ui_fill_round_rect_aa(fb, (EpdRect){track.x + 34, track.y + 4, 30, 30}, 15, UI_GRAY_WHITE);
    } else {
        ui_fill_round_rect_aa(fb, track, 19, UI_GRAY_WHITE);
        ui_draw_round_rect(fb, track, 19, 0x80);
        const EpdRect knob = {track.x + 4, track.y + 4, 30, 30};
        ui_fill_round_rect_aa(fb, knob, 15, UI_GRAY_WHITE);
        ui_draw_round_rect(fb, knob, 15, 0x90);
    }
}

static void settings_menu_value(uint8_t *fb, int left, int cy, const char *label, const char *value) {
    if (!value || !*value) return;
    char shown[96];
    snprintf(shown, sizeof(shown), "%s", value);
    const int max_width = 574 - left - ui_text_fixed_width_px(ui_text_effective_px(25), label);
    fit_value(shown, max_width < 245 ? max_width : 245);
    ui_text_composite_vc(fb, 592, cy, ui_text_effective_px(20), shown, EPD_DRAW_ALIGN_RIGHT, ui_contrast_gray(0x50));
}

static void settings_menu_line(uint8_t *fb, int left, int cy, const char *label,
                               const char *value, bool arrow) {
    ui_text_vc(fb, left, cy, 25, label, EPD_DRAW_ALIGN_LEFT, false);
    settings_menu_value(fb, left, cy, label, value);
    if (arrow) ui_draw_icon(fb, 620, cy, 26, UI_ICON_CHEVRON_RIGHT, 0x60);
}

static void settings_toggle_line(uint8_t *fb, int left, int cy, const char *label, bool active) {
    ui_text_vc(fb, left, cy, 25, label, EPD_DRAW_ALIGN_LEFT, false);
    settings_switch(fb, cy, active);
}

static char s_main_wifi[33];
static bool s_main_wifi_saved;

static const char *nav_style_label(app_nav_style_t style) {
    switch (style) {
    case APP_NAV_SQUARE: return PICO_SETTINGS_TEXT("方正", "Square");
    case APP_NAV_MINIMAL: return PICO_SETTINGS_TEXT("极简", "Minimal");
    default: return PICO_SETTINGS_TEXT("圆润", "Rounded");
    }
}

static const char *main_setting_value(settings_item_id_t id, char *buffer) {
    switch (id) {
    case SETTING_FONT:
        snprintf(buffer, 96, "%s · %u%%", system_font_label(app_settings_system_font_path()),
                 app_settings_system_font_size());
        return buffer;
    case SETTING_SHELF:
        switch (app_settings_shelf_style()) {
        case 1: return "深色书轨";
        case 5: return "列表书架";
        case 6: return "液态玻璃书架";
        default: return "亚克力书架";
        }
    case SETTING_NAV_STYLE:
        return nav_style_label(app_settings_nav_style());
    case SETTING_SIGNATURE:
        return app_settings_status_signature()[0] ? app_settings_status_signature() : "未设置";
    case SETTING_REFRESH:
        return s_refresh_choices[app_settings_main_refresh_mode() == APP_MAIN_REFRESH_WATER];
    case SETTING_WIFI: return s_main_wifi_saved ? s_main_wifi : "未配置";
    case SETTING_BLE: return app_settings_ble_turner() ? "已开启" : "已关闭";
    case SETTING_LANGUAGE: return s_language_choices[app_setup_english()];
    case SETTING_LOCK_STYLE:
        switch (app_settings_lock_style()) {
        case APP_LOCK_PNG_COVER: return "透明书封";
        case APP_LOCK_COLLAGE: return "书架拼贴";
        case APP_LOCK_WALLPAPER: return "壁纸";
        case APP_LOCK_PRESS: return "复古波点";
        case APP_LOCK_RINGS: return "水波环纹";
        default: return "阅读票根";
        }
    case SETTING_PIN: return lock_pin_enabled() ? "已开启" : "已关闭";
    case SETTING_AUTO_LOCK:
        for (int i = 0; i < 3; ++i)
            if (s_auto_lock_minutes[i] == app_settings_auto_lock_minutes()) return s_auto_lock_choices[i];
        return s_auto_lock_choices[3];
#if KIIKO_BOARD_METALIO47
    case SETTING_POWER:
        switch (app_settings_lock_sleep_mode()) {
        case APP_LOCK_SLEEP_TIMED: return PICO_SETTINGS_TEXT("浅睡转深睡", "Light -> Deep");
        case APP_LOCK_SLEEP_DEEP_NOW: return PICO_SETTINGS_TEXT("锁屏即深睡", "Deep sleep");
        case APP_LOCK_SLEEP_KEEP_LIGHT: return PICO_SETTINGS_TEXT("保持浅睡", "Keep light");
        default: return PICO_SETTINGS_TEXT("彻底断电", "Power off");
        }
#else
    case SETTING_POWER: return app_settings_staged_shutdown() ? PICO_SETTINGS_TEXT("30 分钟", "30 minutes")
        : PICO_SETTINGS_TEXT("立即关机", "Shut down now");
#endif
    case SETTING_UPDATE: return PICO_SETTINGS_TEXT("维护模式", "Maintenance");
    default: return NULL;
    }
}

static bool main_setting_switch(settings_item_id_t id) {
    switch (id) {
    case SETTING_COVER_PROGRESS: return app_settings_shelf_progress_badges();
    case SETTING_BATTERY: return app_settings_battery_percent();
    case SETTING_SOUND:
        return app_settings_sound_feedback();
    case SETTING_DOUBLE_UNLOCK: return app_settings_wake_presses() == 2;
    default: return false;
    }
}

static const char *settings_item_label(const settings_item_t *item) {
    return item->english_label ? PICO_SETTINGS_TEXT(item->label, item->english_label) : item->label;
}

static void settings_group_art(uint8_t *fb, unsigned id, unsigned step) {
    const settings_group_t *group = &s_settings_groups[id - 1];
    if (!step) {
        const char *title = PICO_SETTINGS_TEXT(group->title, group->english_title);
        ui_text_composite_vc(fb, 42, ui_text_ink_center_y(171, 21, title), ui_text_effective_px(21),
                             title, EPD_DRAW_ALIGN_LEFT, ui_contrast_gray(0x50));
        settings_group_frame(fb, SETTINGS_MAIN_Y, group->count, SETTINGS_ROW_H);
        return;
    }
    const settings_item_t *item = &group->items[step - 1];
    const int cy = SETTINGS_MAIN_Y + (step - 1) * SETTINGS_ROW_H + SETTINGS_ROW_H / 2;
    ui_draw_icon(fb, 67, cy, 32, item->icon, UI_GRAY_BLACK);
    ui_text_vc(fb, 100, cy, 25, settings_item_label(item), EPD_DRAW_ALIGN_LEFT, false);
}

static ui_root_raw_art_t settings_art(void) {
    return (ui_root_raw_art_t){
        .id = s_index_page + 1, .area = {0, 160, UI_LOCK_WIDTH, 838},
        .steps = s_settings_groups[s_index_page].count + 1, .draw_step = settings_group_art,
    };
}

bool app_settings_prime_root(void) {
    const ui_root_raw_art_t art = settings_art();
    return ui_root_raw_prime(&art);
}

static void settings_main_group(uint8_t *fb) {
    const ui_root_raw_art_t art = settings_art();
    ui_root_raw_draw(fb, &art);
    const settings_group_t *group = &s_settings_groups[s_index_page];
    for (int i = 0; i < group->count; ++i) {
        const settings_item_t *item = &group->items[i];
        const int cy = SETTINGS_MAIN_Y + i * SETTINGS_ROW_H + SETTINGS_ROW_H / 2;
        if (item->toggle) {
            settings_switch(fb, cy, main_setting_switch(item->id));
        } else {
            char buffer[96];
            settings_menu_value(fb, 100, cy, settings_item_label(item), main_setting_value(item->id, buffer));
            ui_draw_icon(fb, 620, cy, 26, UI_ICON_CHEVRON_RIGHT, 0x60);
        }
    }
}

static void draw_style_thumbnail(uint8_t *fb, int style, int top) {
    if (top < 242 || top + 170 >= settings_viewport_end()) return;
    if (style == 5) {
        ui_fill_round_rect_aa(fb, (EpdRect){68,top,548,170}, 12, UI_GRAY_WHITE);
        for (int i=0;i<3;++i) {
            int y=top+9+i*52;
            ui_fill_rect_fast((EpdRect){86,y,31,43},i==1?0x80:0x40,fb);
            ui_fill_rect_fast((EpdRect){137,y+6,218,3},0,fb);
            ui_fill_rect_fast((EpdRect){137,y+19,84,2},0x70,fb);
            ui_fill_rect_fast((EpdRect){137,y+34,435,4},0xd0,fb);
            ui_fill_rect_fast((EpdRect){137,y+34,120+i*75,4},0x40,fb);
        }
        return;
    }
    const int left = 99;
    for (int i = 0; i < 3; ++i) {
        int x = left + 20 + i * 155;
        EpdRect cover = {x, top, 116, 145};
        ui_fill_round_rect_aa(fb, cover, 6, i == 1 ? 0x60 : i == 2 ? 0xa0 : 0x40);
        ui_hairline(fb, top + 47, x + 28, 60, i == 1 ? 0xc0 : 0xe0);
        ui_hairline(fb, top + 54, x + 39, 38, i == 1 ? 0xc0 : 0xe0);
        ui_hairline(fb, top + 111, x + 44, 28, i == 1 ? 0xc0 : 0xe0);
    }
    if (style == 1) {
        ui_fill_rect_fast((EpdRect){left, top + 143, 486, 16}, 0x30, fb);
        ui_hairline(fb, top + 143, left, 486, 0x80);
    } else if (style == 2) {
        ui_draw_acrylic_guard(fb, (EpdRect){left, top + 94, 486, 70});
    } else if (style == 6) {
        ui_draw_liquid_shelf_rail(fb, (EpdRect){left, top + 123, 486, 34});
    }
}

#include "apps/storage_repair_ui.inc"

static void render_content(app_ctx_t *ctx, uint8_t *fb) {
    if (s_page == SETTINGS_STORAGE_REPAIR) { storage_repair_draw(fb); return; }
    if (s_page == SETTINGS_SYSTEM_REPAIR) { system_repair_draw(fb); return; }
    (void)ctx;
    if (s_page == SETTINGS_PIN_ENTRY) { ui_pinpad_paint(fb, &s_pinpad, ui_pinpad_full()); return; }
    ui_clear_page(fb);
    if(s_page==SETTINGS_MAIN)ui_root_background(fb);
    if (s_page == SETTINGS_FACTORY_RESET) {
        ui_nav_status(fb);
        back_header(fb,"恢复出厂设置");
        ui_text_box(fb,(EpdRect){54,260,576,170},26,
            "重置系统偏好、资料卡、WiFi、蓝牙配对和锁屏密码。",EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){54,450,576,170},23,
            "保留书籍、字体、图片、阅读记录和硬件校准。",EPD_DRAW_ALIGN_LEFT,false);
        if(s_reset_confirm)ui_text_box(fb,(EpdRect){54,645,576,80},23,"确认后将恢复默认设置并重启。",EPD_DRAW_ALIGN_LEFT,false);
        if(s_reset_notice[0])ui_text_box(fb,(EpdRect){54,735,576,90},21,s_reset_notice,EPD_DRAW_ALIGN_LEFT,false);
        settings_button(fb,(EpdRect){54,850,576,78},s_reset_pending?"正在恢复…":s_reset_confirm?"确认恢复并重启":"恢复出厂设置",true);
        settings_button(fb,(EpdRect){54,950,576,78},"取消",false);
        return;
    }

    // 保留 ui_clear_page 的白底，灰阶只由头像、卡片与字形生成。
    // Keep ui_clear_page's white background; avatars, cards and glyphs alone generate grays.
    if (s_page != SETTINGS_MAIN) ui_nav_status(fb);
#if KIIKO_S31_SINGLE_READER
    if (s_page == SETTINGS_KEYS) {
        back_header(fb, PICO_SETTINGS_TEXT("按键", "Keys"));
        settings_group_frame(fb, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        const int cy = SETTINGS_GROUP_Y + SETTINGS_ROW_H / 2;
        settings_toggle_line(fb, 60, cy, PICO_SETTINGS_TEXT("触控音", "Touch sounds"), app_settings_sound_feedback());
        settings_toggle_line(fb, 60, cy + SETTINGS_ROW_H, PICO_SETTINGS_TEXT("振动", "Vibration"), metalio_haptic_enabled());
        if (s_notice[0]) ui_text_vc(fb, 60, 454, 24, s_notice, EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    if (s_page == SETTINGS_FRONTLIGHT) {
        back_header(fb, PICO_SETTINGS_TEXT("前光", "Frontlight"));
        settings_group_frame(fb, SETTINGS_GROUP_Y, 1, SETTINGS_ROW_H);
        settings_toggle_line(fb, 60, SETTINGS_GROUP_Y + SETTINGS_ROW_H / 2,
                             PICO_SETTINGS_TEXT("启用前光", "Frontlight enabled"), metalio_frontlight_enabled());
        for (int i = 0; i < 2; ++i) {
            const int y = 366 + i * 160;
            char value[8];
            snprintf(value, sizeof(value), "%u%%", i ? metalio_warmth() : metalio_brightness());
            ui_text_vc(fb, 60, y + 24, 27, i ? PICO_SETTINGS_TEXT("暖光比例", "Warmth") :
                       PICO_SETTINGS_TEXT("亮度", "Brightness"), EPD_DRAW_ALIGN_LEFT, false);
            ui_text_fixed_vc(fb, 624, y + 24, 27, value, EPD_DRAW_ALIGN_RIGHT, false);
            settings_button(fb, (EpdRect){36, y + 54, 296, 66}, PICO_SETTINGS_TEXT("减少 10%", "−10%"), false);
            settings_button(fb, (EpdRect){352, y + 54, 296, 66}, PICO_SETTINGS_TEXT("增加 10%", "+10%"), false);
        }
        return;
    }
#endif
    if (s_page == SETTINGS_LOCK_PIN) {
        back_header(fb, "锁屏密码");
        const bool available = lock_pin_available();
        const bool enabled = lock_pin_enabled();
        settings_group_frame(fb, SETTINGS_GROUP_Y, !available ? 1 : enabled ? 4 : 2, SETTINGS_ROW_H);
        const int cy = SETTINGS_GROUP_Y + SETTINGS_ROW_H / 2;
        settings_menu_line(fb, 60, cy, "四位数字密码",
                           !available ? "暂不可用" : enabled ? "已开启" : "已关闭", false);
        if (available && enabled) {
            settings_menu_line(fb, 60, cy + SETTINGS_ROW_H, "修改密码", PICO_SETTINGS_TEXT("验证原密码", "Verify current PIN"), true);
            settings_menu_line(fb, 60, cy + 2 * SETTINGS_ROW_H, "关闭密码", PICO_SETTINGS_TEXT("验证原密码", "Verify current PIN"), true);
            const unsigned grace = app_settings_pin_grace_code();
            settings_menu_line(fb, 60, cy + 3 * SETTINGS_ROW_H, "解锁宽限期",
                               s_grace_choices[grace < 5 ? grace : 0], true);
        } else if (available) {
            settings_menu_line(fb, 60, cy + SETTINGS_ROW_H, "开启密码", NULL, true);
        }
        if (s_notice[0]) ui_text_vc(fb, 342, 635, 23, s_notice, EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    if (s_page == SETTINGS_PIN_GRACE) {
        back_header(fb, "解锁宽限期");
        settings_choices(fb, s_grace_choices, 5, app_settings_pin_grace_code());
        return;
    }
    if (s_page == SETTINGS_TEXT_EDIT) {
        back_header(fb, s_editor_collage ? "拼贴名字" : s_editor_signature ? "状态栏签名" : "设备名称");
        ui_text(fb, 642, 95, 24, "完成", EPD_DRAW_ALIGN_RIGHT, false);
        ui_text(fb, 36, 201, 21, s_editor_collage ? "显示在拼贴锁屏左上角「名字的书架」，留空跟随设备名"
                : s_editor_signature ? "状态栏中间显示，留空则隐藏" : "显示在设置页的资料卡", EPD_DRAW_ALIGN_LEFT, false);
        ui_keyboard_draw_field(fb, &s_editor_input, (EpdRect){36, 243, 612, 82}, 28, false, NULL);
        if (s_editor_notice[0]) ui_text_fixed_vc(fb, 36, 510, 22, s_editor_notice, EPD_DRAW_ALIGN_LEFT, false);
        ui_keyboard_draw(fb, UI_SYSTEM_KEYBOARD_TOP);
        return;
    }
    if (s_page == SETTINGS_SHELF_STYLE) {
        static const char *const styles[] = {"深色书轨", "亚克力书架", "液态玻璃书架", "列表书架"};
        static const char *const descriptions[] = {"每页 9 本", "每页 9 本", "薄玻璃挡条 · 每页 9 本", "作者与进度 · 每页 4 本"};
        for (int i = 0; i < SHELF_STYLE_CHOICES; ++i) {
            int y = 263 + i * 253 - s_style_scroll;
            if (y + 230 < 242 || y >= settings_viewport_end()) continue;
            EpdRect card = {36, y, 612, 230};
            int style = s_shelf_style_ids[i];
            bool active = app_settings_shelf_style() == style;
            ui_fill_round_rect_aa(fb, card, 24, active ? UI_MAIN_SURFACE_GRAY : ui_main_module_gray());
            draw_style_thumbnail(fb, style, y + 11);
            if (y + 188 >= 242 && y + 222 < settings_viewport_end()) ui_text_box(fb, (EpdRect){68,y+180,230,42}, 23, styles[i], EPD_DRAW_ALIGN_LEFT, false);
            if (y + 192 >= 242 && y + 220 < settings_viewport_end()) ui_text_box(fb, (EpdRect){310,y+184,272,36}, 17, descriptions[i], EPD_DRAW_ALIGN_LEFT, false);
            if (active && y + 194 >= 242 && y + 220 < settings_viewport_end())
                epd_fill_circle(609, y + 207, 6, UI_GRAY_BLACK, fb);
        }
        ui_fill_rect_fast((EpdRect){0,0,UI_LOCK_WIDTH,242},UI_GRAY_WHITE,fb);
        ui_fill_rect_fast((EpdRect){0,settings_viewport_end(),UI_LOCK_WIDTH,UI_LOCK_HEIGHT-settings_viewport_end()},UI_GRAY_WHITE,fb);
        ui_nav_status(fb);
        ui_text_vc(fb,342,107,34,"书架样式",EPD_DRAW_ALIGN_CENTER,false);
        if (s_notice[0]) ui_text_vc(fb, 342, 211, 21, s_notice, EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    if (s_page == SETTINGS_LANGUAGE) {
        back_header(fb, "语言");
        settings_choices(fb, s_language_choices, 2, app_setup_english());
        if (s_notice[0]) ui_text_box(fb, (EpdRect){36, 500, 612, 80}, 23,
                                     s_notice, EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    if (s_page == SETTINGS_TIME_EDIT) {

        ui_text(fb, 36, 151, 47, "日期与时间", EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 36, 216, 23, "北京时间 · UTC+8", EPD_DRAW_ALIGN_LEFT, false);
        static const char *const labels[] = {"年", "月", "日期", "时", "分"};
        int values[] = {s_year, s_month, s_day, s_hour, s_minute};
        for (int i = 0; i < 5; ++i) {
            int x = 36 + i * 122;
            ui_text(fb, x + 52, 300, 24, labels[i], EPD_DRAW_ALIGN_CENTER, false);
            ui_fill_round_rect_aa(fb, (EpdRect){x, 354, 106, 62}, 12, UI_MAIN_SURFACE_GRAY);
            ui_text_vc(fb, x + 53, 385, 30, "+", EPD_DRAW_ALIGN_CENTER, false);
            char value[8]; snprintf(value, sizeof(value), i == 0 ? "%04d" : "%02d", values[i]);
            ui_text(fb, x + 53, 456, i == 0 ? 34 : 39, value, EPD_DRAW_ALIGN_CENTER, false);
            ui_fill_round_rect_aa(fb, (EpdRect){x, 535, 106, 62}, 12, UI_MAIN_SURFACE_GRAY);
            ui_text_vc(fb, x + 53, 566, 30, "−", EPD_DRAW_ALIGN_CENTER, false);
        }
        settings_button(fb, (EpdRect){36, 767, 612, 78}, "保存时间", false);
        if (s_notice[0]) ui_text(fb, 36, 996, 22, s_notice, EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    if (s_page == SETTINGS_SYSTEM_FONT) {
        back_header(fb, "系统字体");
        system_font_layout_t l = system_font_layout();
        settings_card(fb, l.size, 22);
        char size[16];
        snprintf(size, sizeof(size), "%u%%", app_settings_system_font_size());
        settings_menu_line(fb, 60, l.size.y + l.size.height / 2, "系统字号", size, true);
        section(fb,l.preview_title,"效果预览");
        ui_fill_round_rect_aa(fb, l.preview, 22, ui_main_module_gray());
        ui_text_vc(fb,60,l.preview.y+(settings_stacked()?68:51),29,"阅读，让时间慢下来",EPD_DRAW_ALIGN_LEFT,false);
        ui_text_vc(fb,60,l.preview.y+(settings_stacked()?151:107),25,"Aa 123",EPD_DRAW_ALIGN_LEFT,false);
        section(fb,l.font_title,"选择字体");
        const char *selected = app_settings_system_font_path();
        int count = system_font_count(), first = s_font_page * l.slots;
        const int visible = count - first < l.slots ? count - first : l.slots;
        settings_group_frame(fb, l.first, visible, l.row_height);
        for (int slot=0;slot<l.slots && first+slot<count;++slot) {
            const char *path = system_font_choice(first + slot);
            if (!path) continue;
            const bool active = !strcmp(selected, path);
            EpdRect box=system_font_item_rect(slot);
            char label[TTF_FONT_NAME_MAX];
            snprintf(label,sizeof(label),"%s%s",path[0]?system_font_label(path):"思源黑体（内建）",
                     app_font_is_internal(path) ? PICO_SETTINGS_TEXT("（机身）", " (Internal)") : "");
            settings_fit_text(label,26,box.width-100);
            const int cy = box.y + box.height / 2;
            ui_text_vc(fb, 60, cy, 26, label, EPD_DRAW_ALIGN_LEFT, false);
            if (active) settings_selected(fb, 609, cy);
        }
        const int pages = (count + l.slots - 1) / l.slots;
        if (pages > 1) ui_number_pager_draw(fb, settings_picker_pager(), s_font_page, pages, -1);
        if (s_notice[0]) ui_text_fixed_vc(fb, 342, 1104, 20, s_notice, EPD_DRAW_ALIGN_CENTER, false);
        if (s_font_sync_confirm) draw_system_font_sync(fb);
        return;
    }
    if (s_page == SETTINGS_SYSTEM_SIZE) {
        back_header(fb, "系统字号");
        for (int col = 0; col < 2; ++col) {
            EpdRect group = settings_size_rect(col);
            group.height *= col == 0 ? 6 : 5;
            settings_card(fb, group, 22);
        }
        for (int i = 0; i < 11; ++i) {
            const int value = 100 + i * 10;
            const EpdRect box = settings_size_rect(i);
            const int cy = box.y + box.height / 2;
            if (i >= 2)
                ui_fill_rect_fast((EpdRect){box.x + 24, box.y, box.width - 48, 1}, 0xcc, fb);
            char label[16];
            snprintf(label, sizeof(label), "%d%%", value);
            ui_text_vc(fb, box.x + 24, cy, 26, label, EPD_DRAW_ALIGN_LEFT, false);
            if (app_settings_system_font_size() == value) settings_selected(fb, box.x + box.width - 32, cy);
        }
        if (s_notice[0]) ui_text_vc(fb, 342, 818, 23, s_notice, EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    if (s_page == SETTINGS_NAV_STYLE) {
        back_header(fb, PICO_SETTINGS_TEXT("底栏样式", "Bottom bar style"));
        const char *choices[APP_NAV_STYLE_COUNT];
        for (int style = 0; style < APP_NAV_STYLE_COUNT; ++style) choices[style] = nav_style_label(style);
        settings_choices(fb, choices, APP_NAV_STYLE_COUNT, app_settings_nav_style());
        if (s_notice[0]) ui_text_vc(fb, 342, 540, 23, s_notice, EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    if (s_page == SETTINGS_MAIN_REFRESH) {
        back_header(fb, PICO_SETTINGS_TEXT("屏幕刷新", "Screen refresh"));
        settings_choices(fb, s_refresh_choices, 2,
                         app_settings_main_refresh_mode() == APP_MAIN_REFRESH_WATER);
        settings_group_frame(fb, SETTINGS_REFRESH_SWITCH_Y, 1, SETTINGS_ROW_H);
        settings_toggle_line(fb, 60, SETTINGS_REFRESH_SWITCH_Y + SETTINGS_ROW_H / 2, "首页强刷", app_settings_home_full_refresh());
        return;
    }
    if (s_page == SETTINGS_LOCK_STYLE_FULLSCREEN && s_lock_style_ready) {
        memcpy(fb, s_lock_style_preview, s_lock_style_bytes);
        if (app_settings_night_mode())
            ui_night_invert_rows(fb, epd_width() / 2, 0, 0, epd_width(), epd_height());
        return;
    }
    if (s_page == SETTINGS_LOCK_STYLE || s_page == SETTINGS_LOCK_STYLE_FULLSCREEN) {
        back_header(fb, "锁屏样式");
        lock_style_draw(fb);
        return;
    }
    if (s_page == SETTINGS_TIME) {
        back_header(fb, "日期与时间");
        time_t now = time(NULL);
        char shown[64] = "未设置";
        if (now >= 1704067200) {
            struct tm tm; time_t local = now + 8 * 3600;
            if (gmtime_r(&local, &tm)) {
                if (app_settings_clock_12h()) {
                    const int hour = tm.tm_hour % 12 ? tm.tm_hour % 12 : 12;
                    snprintf(shown, sizeof(shown), "%04d-%02d-%02d  %s %d:%02d",
                        tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                        tm.tm_hour < 12 ? "上午" : "下午", hour, tm.tm_min);
                } else snprintf(shown, sizeof(shown), "%04d-%02d-%02d  %02d:%02d",
                    tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
            }
        }
        section(fb, 246, "当前时间 · 北京时间");
        ui_text_vc(fb, 44, 312, 30, shown, EPD_DRAW_ALIGN_LEFT, false);
        settings_group_frame(fb, SETTINGS_TIME_ROWS_Y, 3, SETTINGS_ROW_H);
        const int cy = SETTINGS_TIME_ROWS_Y + SETTINGS_ROW_H / 2;
        settings_toggle_line(fb, 60, cy, PICO_SETTINGS_TEXT("24 小时制", "24-hour time"), !app_settings_clock_12h());
        settings_menu_line(fb, 60, cy + SETTINGS_ROW_H, "通过 WiFi 对时", NULL, false);
        settings_menu_line(fb, 60, cy + 2 * SETTINGS_ROW_H, "手动设置", NULL, true);
        if (s_notice[0]) ui_text(fb, 54, 662, 22, s_notice, EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    if (s_page == SETTINGS_AUTO_LOCK) {
        back_header(fb, "自动休眠锁屏");
        int selected = -1;
        for (int i = 0; i < 4; ++i)
            if (app_settings_auto_lock_minutes() == s_auto_lock_minutes[i]) selected = i;
        settings_choices(fb, s_auto_lock_choices, 4, selected);
        return;
    }
    if (s_page == SETTINGS_POWER_SLEEP) {
        back_header(fb, "关机睡眠");
#if KIIKO_BOARD_METALIO47
        static const app_lock_sleep_mode_t modes[] = {
            APP_LOCK_SLEEP_TIMED,
            APP_LOCK_SLEEP_DEEP_NOW,
            APP_LOCK_SLEEP_OFF,
            APP_LOCK_SLEEP_KEEP_LIGHT,
        };
        const char *const choices[] = {
            PICO_SETTINGS_TEXT("浅睡 10 分钟后深睡", "Deep sleep after 10 min"),
            PICO_SETTINGS_TEXT("锁屏直接进深睡", "Deep sleep right away"),
            PICO_SETTINGS_TEXT("彻底断电（长按开机）", "Power off (long press)"),
            PICO_SETTINGS_TEXT("保持浅睡", "Keep light sleep"),
        };
        int selected = 0;
        const app_lock_sleep_mode_t current = app_settings_lock_sleep_mode();
        for (int i = 0; i < 4; ++i)
            if (modes[i] == current) selected = i;
        settings_choices(fb, choices, 4, selected);
        ui_text_box(fb, (EpdRect){44, SETTINGS_GROUP_Y + 4 * SETTINGS_ROW_H + 28, 596, 120}, 21,
                    PICO_SETTINGS_TEXT("深睡模式关闭主控与内存并保留 RTC，单按电源键即可唤醒；彻底断电续航最长，需长按开机。",
                                       "Deep sleep powers off MCU/RAM with RTC kept and single-press wake; power-off needs a long press."),
                    EPD_DRAW_ALIGN_LEFT, false);
#else
        const char *const choices[] = {
            PICO_SETTINGS_TEXT("30 分钟后关机", "Shut down after 30 min"),
            PICO_SETTINGS_TEXT("立即关机", "Shut down now")
        };
        settings_choices(fb, choices, 2, !app_settings_staged_shutdown());
#endif
        return;
    }
    if (s_page == SETTINGS_BOOT) {
        back_header(fb, "电脑刷机");
        ui_fill_round_rect_aa(fb, (EpdRect){590, 79, 58, 58}, 29, ui_main_module_gray());
        ui_draw_icon(fb, 619, 108, 29, UI_ICON_CPU, UI_GRAY_BLACK);
        ui_fill_round_rect_aa(fb, (EpdRect){36, 254, 612, 298}, 22, ui_main_module_gray());
        ui_text(fb, 60, 288, 29, "进入 BOOT 模式", EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60, 350, 22, "用于官网完整刷机或故障恢复", EPD_DRAW_ALIGN_LEFT, false);
        settings_button(fb, (EpdRect){60, 438, 564, 78}, s_boot_pending ? "正在进入" : "进入 BOOT 模式", false);
        ui_text(fb, 48, 620, 22, "请用 USB 连接电脑，再打开官网刷机页", EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    if (s_page == SETTINGS_DC_BALANCE) {
        back_header(fb, "DC 平衡");
        settings_card(fb, (EpdRect){36, 202, 612, 236}, 22);
        ui_text(fb, 60, 228, 29, "平衡面板电荷", EPD_DRAW_ALIGN_LEFT, false);
#if KIIKO_S31_SINGLE_READER
        ui_text(fb, 60, 282, 21, "正向小幅压黑补偿", EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60, 318, 21, "反向小幅擦白补偿", EPD_DRAW_ALIGN_LEFT, false);
        settings_button(fb, (EpdRect){60, 470, 564, 78}, "正向平衡", true);
        settings_button(fb, (EpdRect){60, 566, 564, 78}, "反向平衡", false);
#else
        ui_text(fb, 60, 282, 21, "正向：压黑后擦白，净负偏置", EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60, 318, 21, "反向：反向推白，一次约为正向的 1/3", EPD_DRAW_ALIGN_LEFT, false);
        settings_button(fb, (EpdRect){60, 470, 564, 78}, "正向平衡（约 6 秒）", true);
        settings_button(fb, (EpdRect){60, 566, 564, 78}, "反向平衡（约 2 秒）", false);
#endif
        if (s_notice[0]) ui_text(fb, 48, 660, 21, s_notice, EPD_DRAW_ALIGN_LEFT, false);
        // 16 级灰阶条：平衡后看渐变是否均匀、有没有残留条纹。
        // A 16-step gray strip: after a balance run the ramp shows whether the panel settled evenly.
        ui_text(fb, 48, 700, 21, "16 级灰阶：平衡后看渐变与残影", EPD_DRAW_ALIGN_LEFT, false);
        for (int i = 0; i < 16; ++i)
            ui_fill_rect_fast((EpdRect){48 + i * 36, 736, 36, 80}, (uint8_t)(i * 17), fb);
#if KIIKO_S31_SINGLE_READER
        const char *ramp_direction = display_night_active() ? "左白 → 右黑" : "左黑 → 右白";
#else
        const char *ramp_direction = "左黑 → 右白";
#endif
        ui_text(fb, 48, 828, 20, ramp_direction, EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    if (s_page == SETTINGS_UPGRADE) {

#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
        back_header(fb, PICO_SETTINGS_TEXT("系统升级", "System update"));
        settings_group_frame(fb, SETTINGS_GROUP_Y, RESCUE_UPGRADE_ROWS, SETTINGS_ROW_H);
        const int cy = SETTINGS_GROUP_Y + SETTINGS_ROW_H / 2;
        settings_menu_line(fb, 60, cy, PICO_SETTINGS_TEXT("当前版本", "Current version"),
                           esp_app_get_description()->version, false);
        settings_menu_line(fb, 60, cy + SETTINGS_ROW_H, PICO_SETTINGS_TEXT("进入维护模式", "Enter maintenance"),
                           NULL, true);
#ifdef PICO_MAINTENANCE_BOOTSTRAP
        settings_menu_line(fb, 60, cy + 2 * SETTINGS_ROW_H, s_rescue_confirm
                           ? PICO_SETTINGS_TEXT("确认更新维护程序", "Confirm maintenance update")
                           : PICO_SETTINGS_TEXT("更新维护程序", "Update maintenance"), NULL, true);
#endif
        if (s_upgrade_notice[0]) ui_text_vc(fb, 342, 535, 23, s_upgrade_notice, EPD_DRAW_ALIGN_CENTER, false);
        return;
#else
        back_header(fb, "系统升级");
        settings_card(fb, (EpdRect){36, 202, 612, 120}, 22);
        ui_text(fb, 60, 224, 22, "当前版本", EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60, 264, 29, esp_app_get_description()->version, EPD_DRAW_ALIGN_LEFT, false);
        if (s_upgrade_confirm) {
            settings_card(fb, (EpdRect){36, 356, 612, s_upgrade_online ? 574 : 344}, 22);
            ui_text_fixed(fb, 60, 383, 31, s_upgrade_online ? "发现新版本" : "确认 TF 卡升级", EPD_DRAW_ALIGN_LEFT, false);
            ui_text_fixed(fb, 60, 447, 28, s_upgrade_online ? s_update.release.version : s_local_update.candidate_version,
                    EPD_DRAW_ALIGN_LEFT, false);
            if (s_upgrade_online) {
                ui_text_fixed(fb, 624, 391, 22, upgrade_source_label(s_update.source), EPD_DRAW_ALIGN_RIGHT, false);
                ui_text_fixed(fb, 60, 494, 26, "本次更新", EPD_DRAW_ALIGN_LEFT, false);
                draw_upgrade_notes(fb);
            }
            ui_text_fixed(fb, 60, s_upgrade_online ? 770 : 513, 24, "升级期间请保持供电", EPD_DRAW_ALIGN_LEFT, false);
            ui_text_fixed(fb, 60, s_upgrade_online ? 806 : 560, 23, "设置、阅读记录与 TF 卡文件保留", EPD_DRAW_ALIGN_LEFT, false);
            settings_button(fb, upgrade_confirm_button(s_upgrade_online, false), s_upgrade_online ? "稍后" : "取消", false);
            settings_button(fb, upgrade_confirm_button(s_upgrade_online, true), s_upgrade_online ? "开始更新" : "确认升级", true);
        } else {
            settings_card(fb, (EpdRect){36, 356, 612, 278}, 22);
            ui_text(fb, 60, 383, 29, "联网 OTA", EPD_DRAW_ALIGN_LEFT, false);
            ui_text_fixed(fb, 624, 387, 22, upgrade_source_label(s_update.source), EPD_DRAW_ALIGN_RIGHT, false);
            char detail[96];
            snprintf(detail, sizeof(detail), "%s", s_update.message[0] ? s_update.message : "连接 WiFi，检查官网发布的新版本");
            fit_value(detail, 540);
            ui_text(fb, 60, 436, 21, detail, EPD_DRAW_ALIGN_LEFT, false);
            if (s_update.state == PICO_UPDATE_DOWNLOADING) draw_upgrade_progress(fb);
            if (s_update.busy) {
                settings_button(fb, upgrade_cancel_button(), "取消联网更新", false);
            } else {
                draw_upgrade_source_button(fb, PICO_UPDATE_SOURCE_GITHUB);
                draw_upgrade_source_button(fb, PICO_UPDATE_SOURCE_MINDRESET);
            }
            settings_card(fb, (EpdRect){36, 662, 612, 262}, 22);
            ui_text(fb, 60, 689, 29, "TF 卡升级", EPD_DRAW_ALIGN_LEFT, false);
            ui_text(fb, 60, 739, 23, "升级包放在 TF 卡根目录", EPD_DRAW_ALIGN_LEFT, false);
            ui_text(fb, 60, 786, 21, s_local_update.ready ? s_local_update.candidate_version : "把官网升级包放入 TF 卡根目录", EPD_DRAW_ALIGN_LEFT, false);
            settings_button(fb, (EpdRect){60, 840, 564, 62}, s_local_pending ? "正在安装，请勿断电" :
                s_local_update.ready ? "安装 TF 卡升级包" : "重新检查 TF 卡", s_local_update.ready);
        }
        if (s_upgrade_notice[0]) ui_text(fb, 48, 957, 21, s_upgrade_notice, EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 48, 1010, 20, "首次安装或修复，请通过官网完整刷机", EPD_DRAW_ALIGN_LEFT, false);
        return;
#endif
    }
    if (s_page == SETTINGS_DEVICE_SYNC) { draw_device_sync(fb); return; }
    if (s_page == SETTINGS_CONFIG) {
        back_header(fb, "保存与恢复配置");
        settings_group_frame(fb, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        const int cy = SETTINGS_GROUP_Y + SETTINGS_ROW_H / 2;
        settings_menu_line(fb, 60, cy, "保存当前配置到 TF 卡", NULL, false);
        settings_menu_line(fb, 60, cy + SETTINGS_ROW_H,
                           s_config_confirm ? PICO_SETTINGS_TEXT("确认恢复配置", "Confirm restore") : "从 TF 卡恢复配置", NULL, false);
        settings_notice_card(fb, 464, s_notice, "备份含 WiFi 密码，请妥善保管 TF 卡。");
        return;
    }
    if (s_page == SETTINGS_BLE_SCAN) {

        ui_text_vc(fb, 342, 107, 34, "扫描设备", EPD_DRAW_ALIGN_CENTER, false);
        const ble_scan_layout_t l = ble_scan_layout();
        const int scroll = s_ble_scroll;
        // 持续扫描中：告诉用户正在找，以及找到几台。
        // Continuous scan: say that it is running and how many turned up.
        char head[64];
        if (ble_pt_scanning()) snprintf(head, sizeof(head), "正在搜索…已找到 %u 台", (unsigned)ble_scan_visible_count());
        else snprintf(head, sizeof(head), "扫描已停止");
        ui_text(fb, 44, l.status_top - scroll, 23, head, EPD_DRAW_ALIGN_LEFT, false);
        settings_group_frame(fb, l.devices_top - scroll, l.device_rows, BLE_ROW_H);
        for (int i = 0; i < l.device_rows; ++i) {
            const ble_pt_device_t *dev = ble_scan_visible_at(i);
            if (!dev) continue;
            char label[48];
            snprintf(label, sizeof(label), "%s", dev->name);
            fit_value(label, 360);
            char value[44];
            snprintf(value, sizeof(value), "%d dBm%s%s", dev->rssi, dev->hid ? " · HID" : "",
                     dev->bonded ? " · 已配对" : "");
            int top = l.devices_top - scroll + i * BLE_ROW_H;
            if (top + BLE_ROW_H >= 190 && top < settings_viewport_end()) {
                ui_text(fb, 60, top + 12, 25, label, EPD_DRAW_ALIGN_LEFT, false);
                ui_text(fb, 60, top + 45, 19, value, EPD_DRAW_ALIGN_LEFT, false);
                ui_draw_icon(fb,(624)-8,top + 38,26,UI_ICON_CHEVRON_RIGHT,UI_GRAY_BLACK);
            }
        }
        if (!l.device_rows)
            ui_text(fb, 44, l.devices_top - scroll + 18, 23, "附近还没有发现设备",
                    EPD_DRAW_ALIGN_LEFT, false);
        ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, 190}, UI_GRAY_WHITE, fb);
        ui_nav_status(fb);
        back_header(fb, "扫描设备");
        return;
    }
    if (s_page == SETTINGS_BLUETOOTH) {

        ui_text_vc(fb, 342, 107, 34, "蓝牙翻页器", EPD_DRAW_ALIGN_CENTER, false);
        const ble_layout_t l = ble_layout();

        // 学习按键时把提示顶到最上面，用户不用滚回去看。
        // While learning, the prompt is pinned to the top so the user need not scroll back.
        if (s_ble_learning || s_ble_feedback[0]) {
            settings_card(fb, (EpdRect){36, 202 - s_ble_scroll, 612, 126}, 22);
            ui_text_vc(fb, 342, 265 - s_ble_scroll, 24,
                       !s_ble_learning ? s_ble_feedback :
                       s_ble_learning == 1 ? "请按翻页器上「上一页」要用的键"
                                           : "请按翻页器上「下一页」要用的键",
                       EPD_DRAW_ALIGN_CENTER, false);
            if (!s_ble_learning)
                ui_text_vc(fb, 342, 305 - s_ble_scroll, 19, "轻点此处返回蓝牙开关", EPD_DRAW_ALIGN_CENTER, false);
        } else {
            settings_group_frame(fb, l.toggle_top, 1, BLE_ROW_H);
            settings_toggle_line(fb, 60, l.toggle_top + BLE_ROW_H / 2, "启用蓝牙", app_settings_ble_turner());
        }

        section(fb, l.status_top - 38, "状态");
        char ble_status[80];
        if (!app_settings_ble_turner()) snprintf(ble_status, sizeof(ble_status), "已关闭");
        else if (!ble_pt_running()) {
            read_pico_transfer_status_t network;
            read_pico_transfer_get_status(&network);
            snprintf(ble_status, sizeof(ble_status), network.state != READ_PICO_TRANSFER_STOPPED ? "WiFi 使用中，蓝牙暂停" : "启动中…");
        }
        else if (ble_pt_connected()) snprintf(ble_status, sizeof(ble_status), "已连接 %s", ble_pt_connected_name());
        else if (ble_pt_connecting()) snprintf(ble_status, sizeof(ble_status), "连接中…");
        else snprintf(ble_status, sizeof(ble_status), "未连接");
        settings_group_frame(fb, l.status_top, 1, BLE_ROW_H);
        settings_menu_line(fb, 60, l.status_top + BLE_ROW_H / 2, "当前", ble_status, false);
        if (l.notice_top >= 0) ui_text(fb, 44, l.notice_top, 21, s_ble_notice, EPD_DRAW_ALIGN_LEFT, false);

        // 已配对：点行连接，右侧按钮删除。/ Bonded peers: the row connects, the button forgets.
        section(fb, l.bonds_title_top, "已配对");
        settings_group_frame(fb, l.bonds_title_top + 38, (l.bond_rows ? l.bond_rows : 1) + 1, BLE_ROW_H);
        if (!l.bond_rows)
            ble_row(fb, l.bonds_title_top + 38, "暂无已配对设备", "");
        for (int i = 0; i < l.bond_rows && i < BLE_PT_MAX_BONDS; ++i) {
            const ble_pt_bond_t *bond = ble_pt_bond((uint8_t)i);
            if (!bond) continue;
            char label[40];
            snprintf(label, sizeof(label), "%s", bond->name[0] ? bond->name : bond->addr);
            fit_value(label, 300);
            const bool live = ble_pt_connected() && !strcmp(ble_pt_connected_name(), bond->name);
            ble_row(fb, l.bond_top[i], label, live ? "已连接" : "连接  ›");
            settings_button(fb, ble_button_rect(l.bond_top[i]), "删除", false);
        }

        settings_menu_line(fb, 60, l.scan_entry_top + BLE_ROW_H / 2, "添加翻页器", NULL, true);

        section(fb, l.learn_title_top, "按键映射");
        settings_group_frame(fb, l.reverse_top, 3, BLE_ROW_H);
        settings_toggle_line(fb, 60, l.reverse_top + BLE_ROW_H / 2, PICO_SETTINGS_TEXT("交换翻页方向", "Reverse page-turn direction"), app_settings_ble_reverse());
        static const char *const learn_names[] = {"上一页", "下一页"};
        static const ble_pt_action_t learn_actions[] = {BLE_PT_ACTION_PREV, BLE_PT_ACTION_NEXT};
        for (int i = 0; i < 2; ++i) {
            // 学到的键直接显示出来；没学过就走内置映射。
            // Show the learned key itself; with none, the built-in map applies.
            char bound_label[40];
            ble_pt_frame_t bound;
            if (ble_pt_binding(learn_actions[i], &bound)) format_bound_key(&bound, bound_label, sizeof(bound_label));
            else snprintf(bound_label, sizeof(bound_label), "内置按键");
            ble_row(fb, l.learn_top[i], learn_names[i], bound_label);
            settings_button(fb, ble_button_rect(l.learn_top[i]), "学习", false);
        }
        ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, 190}, UI_GRAY_WHITE, fb);
        ui_nav_status(fb);
        back_header(fb, "蓝牙翻页器");
        return;
    }
    settings_main_group(fb);
    // 主列表也要有一行提示位：确认、修复结果都写在这里，不然点了没有任何回音。
    // The main list needs a notice line too: confirmation and the repair result land here, or a tap
    // would have no answer at all.
    ui_fill_rect_fast((EpdRect){0,0,UI_LOCK_WIDTH,160},UI_GRAY_WHITE,fb);
    ui_nav_status(fb);
    ui_text(fb, 36, 91, 52, "设置", EPD_DRAW_ALIGN_LEFT, false);
    if (s_notice[0]) {
        // 提示移到「设置」标题右侧同一行、中心对齐标题墨迹跨度中点（基线与上下沿实测，任何字体同轨）：
        // 自导入的大字面字体不再与标题或下方列表互相压住——原 y=138 的固定间距按内置字体预留。
        // The notice shares the title's row, centred on the title's measured ink span: tall
        // imported faces no longer collide with the title or the list below — the fixed y=138 gap
        // was reserved for the built-in face.
        const int notice_x = 36 + 2 * ui_text_effective_px(52) + 24;
        ui_text_fixed_vc(fb, notice_x, ui_text_ink_center_y(91, 52, "设置"),
                         20, s_notice, EPD_DRAW_ALIGN_LEFT, false);
    }
    ui_number_pager_draw(fb, settings_index_pager(), s_index_page, SETTINGS_PAGE_COUNT, -1);
}

static void render(app_ctx_t *ctx,uint8_t *fb) {
    render_content(ctx,fb);
    settings_navigation(fb);
}

static void settings_drag_reset(void) {
    free(s_list_drag.bits);
    memset(&s_list_drag,0,sizeof(s_list_drag));
}

// UI坐标与4bpp物理内存分开，旋转后仍只读写列表，不触碰题头/导航。
// Keep logical UI coordinates separate from physical4bpp memory, including rotated list-only copies.
static size_t settings_drag_pixel(int x,int y,int *shift) {
    const int width=s_list_drag.width,height=s_list_drag.height;
    int px=x,py=y;
    switch(s_list_drag.rotation) {
        case EPD_ROT_PORTRAIT:px=width-1-y;py=x;break;
        case EPD_ROT_INVERTED_LANDSCAPE:px=width-1-x;py=height-1-y;break;
        case EPD_ROT_INVERTED_PORTRAIT:px=y;py=height-1-x;break;
        default:break;
    }
    *shift=(px&1)*4;
    return (size_t)py*(width/2)+px/2;
}

static bool settings_drag_cache(app_ctx_t *ctx) {
    settings_drag_t *drag=&s_list_drag;
    const int width=epd_width(),height=epd_height();
    const enum EpdRotation rotation=epd_get_rotation();
    if(drag->bits) {
        if(drag->width==width&&drag->height==height&&drag->rotation==rotation)return true;
        free(drag->bits);drag->bits=NULL;
    }
    const bool portrait=rotation==EPD_ROT_PORTRAIT||rotation==EPD_ROT_INVERTED_PORTRAIT;
    const int logical_width=portrait?height:width,logical_height=portrait?width:height;
    if(!ctx->hl||!ctx->fb||!ctx->hl->back_fb||ctx->fb==ctx->hl->back_fb||
       width<=0||height<=0||(width&1)||logical_width!=UI_LOCK_WIDTH||
       logical_height!=UI_LOCK_HEIGHT||drag->limit<0||drag->limit>4096)return false;
    const size_t rows=(size_t)drag->area.height+(size_t)drag->limit;
    // 按逻辑列打包，竖向滚动对应Pico物理内存中连续的4bpp字节。
    // Pack logical columns: vertical scrolling then writes contiguous Pico physical4bpp bytes.
    const size_t stride=(rows+7u)/8u;
    const size_t bytes=UI_LOCK_WIDTH*stride;
    if(bytes>SETTINGS_HOLD_CACHE_MAX||
       heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)<bytes+128u*1024u)return false;
    uint8_t *bits=heap_caps_calloc(1,bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!bits)return false;
    drag->width=width;drag->height=height;drag->rotation=rotation;
    const int saved=*drag->offset;
    // 一次捕获整个有界列表；此后每帧只搬运1bpp，不测字、不生成字形、不缩放头像。
    // Capture the bounded list once; later frames only move1bpp without shaping glyphs or resizing avatars.
    static const uint8_t threshold[16]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
    for(int row=0;row<(int)rows;) {
        const int offset=row<drag->limit?row:drag->limit;
        const int skip=row-offset;
        int count=drag->area.height-skip;
        if(count>(int)rows-row)count=(int)rows-row;
        *drag->offset=offset;
        render(ctx,ctx->fb);
        for(int x=0;x<UI_LOCK_WIDTH;++x)for(int y=0;y<count;++y) {
            int shift;
            size_t pixel=settings_drag_pixel(x,drag->area.y+skip+y,&shift);
            unsigned gray=(ctx->fb[pixel]>>shift)&15u;
            if(gray==0||(gray<15&&gray<=threshold[((row+y)&3)*4+(x&3)]))
                bits[(size_t)x*stride+(row+y)/8]|=(uint8_t)(0x80u>>((row+y)&7));
        }
        row+=count;
    }
    *drag->offset=saved;
    // 捕获借用front，恢复真实已显示back；顶部/底栏逐字节保持原样。
    // Restore the actually displayed back after borrowing front, preserving chrome byte-for-byte.
    display_copy_visible_canvas(ctx->hl);
    drag->bits=bits;
    return true;
}

// 页面空闲时准备缓存，不推屏；已有触摸、未提交目标或头像仍在加载时不抢第一帧。
// Warm the cache without output only while idle, yielding to touch, uncommitted targets and pending avatars.
static void settings_drag_warm(app_ctx_t *ctx,int *offset,int limit) {
    settings_drag_t *drag=&s_list_drag;
    if(drag->bits||drag->active||drag->tracking||drag->disabled||
       !settings_plain_list()||limit<=0||ctx->consumed||ctx->request_app||s_scroll_present_pending||
       (ctx->touch&&ctx->touch->touched))return;
    const int width=epd_width(),height=epd_height();
    if(!ctx->hl||!ctx->fb||!ctx->hl->back_fb||width<=0||height<=0||
       (size_t)width*height!=(size_t)UI_LOCK_WIDTH*UI_LOCK_HEIGHT||
       (!display_night_active() && memcmp(ctx->fb,ctx->hl->back_fb,(size_t)width*height/2)))return;
    const int top=s_page==SETTINGS_MAIN?160:190;
    drag->page=s_page;drag->offset=offset;drag->limit=limit;
    drag->area=(EpdRect){0,top,UI_LOCK_WIDTH,settings_content_end()-top};
    if(!settings_drag_cache(ctx))drag->disabled=true;
}

// 八个黑白位展开为四个4bpp字节；设备与主机测试均为小端。
// Expand eight BW bits to four4bpp bytes on the device/host's little-endian layout.
static uint32_t settings_drag_expand(uint8_t bits) {
    static const uint16_t four[16]={
        0xffff,0x0fff,0xf0ff,0x00ff,0xff0f,0x0f0f,0xf00f,0x000f,
        0xfff0,0x0ff0,0xf0f0,0x00f0,0xff00,0x0f00,0xf000,0x0000};
    return four[bits>>4]|((uint32_t)four[bits&15]<<16);
}

static void settings_drag_blit(app_ctx_t *ctx) {
    const settings_drag_t *drag=&s_list_drag;
    const size_t stride=((size_t)drag->area.height+drag->limit+7u)/8u;
    const bool portrait=drag->rotation==EPD_ROT_PORTRAIT;
    const bool inverted=drag->rotation==EPD_ROT_INVERTED_PORTRAIT;
    if((portrait||inverted)&&!(drag->area.y&1)&&!(drag->area.height&1)) {
        // 每轮输出按物理行连续写入；避免60万次旋转/半字节读改写及跨行PSRAM访问。
        // Write contiguous physical rows, avoiding600k rotations/nibble read-modifies and strided PSRAM writes.
        static const uint8_t pair[4]={0xff,0x0f,0xf0,0};
        // 已提交的黑白帧可直接平移，只展开新露出的边缘；奇数像素/首帧走原完整路径。
        // Shift committed BW pixels and expand only exposed edges; odd shifts/first frames retain the full path.
        int first=0,end=drag->area.height;
        const int delta=*drag->offset-drag->shown_offset;
        const bool reuse=!display_night_active()&&drag->active&&drag->shown_offset>=0&&ctx->hl&&ctx->hl->back_fb&&
            ctx->fb!=ctx->hl->back_fb&&delta&&!(delta%2)&&abs(delta)<drag->area.height;
        const int copy_y=delta>0?0:-delta,copy_count=drag->area.height-abs(delta);
        if(reuse) {
            first=delta>0?copy_count:0;
            end=delta>0?drag->area.height:-delta;
        }
        for(int x=0;x<UI_LOCK_WIDTH;++x) {
            const uint8_t *column=drag->bits+(size_t)x*stride;
            const int row=inverted?drag->height-1-x:x;
            uint8_t *target=ctx->fb+(size_t)row*(drag->width/2);
            if(reuse) {
                const int column_byte=inverted?(drag->area.y+copy_y)/2:
                    (drag->width-drag->area.y-copy_y-copy_count)/2;
                const int source_byte=column_byte+(inverted?delta/2:-delta/2);
                const uint8_t *shown=ctx->hl->back_fb+(size_t)row*(drag->width/2);
                memcpy(target+column_byte,shown+source_byte,(size_t)copy_count/2);
            }
            int y=first;
            for(;y+8<=end;y+=8) {
                const size_t bit=(size_t)*drag->offset+y,index=bit/8;
                const unsigned shift=bit&7;
                uint8_t bits=column[index];
                if(shift)bits=(uint8_t)((bits<<shift)|(column[index+1]>>(8-shift)));
                if(portrait) {
                    bits=(uint8_t)(((bits&0x55u)<<1)|((bits>>1)&0x55u));
                    bits=(uint8_t)(((bits&0x33u)<<2)|((bits>>2)&0x33u));
                    bits=(uint8_t)((bits<<4)|(bits>>4));
                }
                const uint32_t pixels=settings_drag_expand(bits);
                const int column_byte=inverted?(drag->area.y+y)/2:
                    (drag->width-drag->area.y-y-8)/2;
                memcpy(target+column_byte,&pixels,sizeof(pixels));
            }
            for(;y<end;y+=2) {
                const size_t bit=(size_t)*drag->offset+y,index=bit/8;
                const unsigned shift=bit&7;
                uint8_t bits=column[index];
                if(shift)bits=(uint8_t)((bits<<shift)|
                    (index+1<stride?column[index+1]>>(8-shift):0));
                uint8_t pixels=pair[bits>>6];
                if(portrait)pixels=(uint8_t)((pixels<<4)|(pixels>>4));
                target[inverted?(drag->area.y+y)/2:(drag->width-drag->area.y-y)/2-1]=pixels;
            }
        }
        return;
    }
    for(int y=0;y<drag->area.height;++y)for(int x=0;x<UI_LOCK_WIDTH;++x) {
        const size_t bit=(size_t)*drag->offset+y;
        const unsigned gray=(drag->bits[(size_t)x*stride+bit/8]&(0x80u>>(bit&7)))?0u:15u;
        int shift;
        size_t pixel=settings_drag_pixel(x,drag->area.y+y,&shift);
        ctx->fb[pixel]=(uint8_t)((ctx->fb[pixel]&~(15u<<shift))|(gray<<shift));
    }
}

static bool settings_drag_repeated(const settings_drag_t *drag,int dy) {
    return dy && drag->quick_direction == (dy < 0 ? 1 : -1) &&
        drag->press_ms >= drag->quick_release_ms &&
        drag->press_ms-drag->quick_release_ms <= SETTINGS_QUICK_REPEAT_MS;
}

static app_redraw_t settings_drag_sample(app_ctx_t *ctx,int x,int y,bool lifting) {
    settings_drag_t *drag=&s_list_drag;
    if(!drag->tracking)return APP_REDRAW_NONE;
    if(ctx->now_ms<drag->sample_ms)return APP_REDRAW_NONE;
    drag->sample_ms=ctx->now_ms;
    int dy=y-drag->press_y;
    int ax=abs(x-drag->press_x),ay=abs(dy);
    if(ax>drag->travel_x)drag->travel_x=ax;
    if(ay>drag->travel_y)drag->travel_y=ay;
    // 快滑判定期间只记录坐标，松手前不推中间帧。
    // Record motion without painting while the contact can still be a quick flick.
    if(drag->disabled||ctx->now_ms-drag->press_ms<=SETTINGS_QUICK_MS)return APP_REDRAW_NONE;
    int next=drag->origin_offset+drag->origin_y-y;
    if(next<0)next=0;
    if(next>drag->limit)next=drag->limit;
    if(!drag->following) {
        if(abs(dy)<SETTINGS_DRAG_SLOP_PX||abs(dy)<=abs(x-drag->press_x)||
           next==*drag->offset)return APP_REDRAW_NONE;
        if(!lifting&&!drag->active) {
            if(!settings_drag_cache(ctx)){drag->disabled=true;return APP_REDRAW_NONE;}
            drag->active=true;drag->shown_offset=-1;
        }
        drag->following=true;
    }
    *drag->offset=next;
    if(lifting)return APP_REDRAW_NONE;
    if(next==drag->shown_offset||
       (drag->shown_offset>=0&&ctx->now_ms-drag->frame_ms<SETTINGS_HOLD_FRAME_MS))return APP_REDRAW_NONE;
    drag->frame_pending=true;
    return APP_REDRAW_AREA;
}

static app_redraw_t settings_drag_finish(app_ctx_t *ctx) {
    settings_drag_t *drag=&s_list_drag;
    if(drag->tracking&&(drag->active||*drag->offset!=drag->press_offset))
        drag->settle_pending=true;
    drag->tracking=false;
    drag->following=false;
    drag->frame_pending=false;
    return drag->settle_pending&&!(ctx->touch&&ctx->touch->touched)&&!ctx->consumed
        ?APP_REDRAW_AREA:APP_REDRAW_NONE;
}

static bool settings_drag_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev,
    int *offset,int limit,app_redraw_t *redraw) {
    *redraw=APP_REDRAW_NONE;
    if(ev->type==UI_GESTURE_PRESS) {
        const int top=s_page==SETTINGS_MAIN?160:190;
        if(settings_plain_list()&&limit>0&&ev->y0>=top&&ev->y0<settings_content_end()) {
            if(s_list_drag.page!=s_page||s_list_drag.offset!=offset||s_list_drag.limit!=limit)
                settings_drag_reset();
            if(!s_list_drag.bits)s_list_drag.disabled=false;
            s_list_drag.tracking=true;s_list_drag.following=false;
            s_list_drag.page=s_page;s_list_drag.offset=offset;s_list_drag.limit=limit;
            s_list_drag.press_offset=s_list_drag.origin_offset=*offset;s_list_drag.origin_y=ev->y0;
            s_list_drag.press_x=ev->x0;s_list_drag.press_y=ev->y0;
            s_list_drag.press_ms=ctx->now_ms;s_list_drag.travel_x=s_list_drag.travel_y=0;
            s_list_drag.sample_ms=ctx->now_ms;
            s_list_drag.area=(EpdRect){0,top,UI_LOCK_WIDTH,settings_content_end()-top};
        } else if(s_list_drag.settle_pending) {
            s_list_drag.quick_direction=0;
        } else {
            settings_drag_reset();
        }
        return false;
    }
    if(!s_list_drag.tracking)return false;
    if(s_list_drag.page!=s_page){settings_drag_reset();return false;}
    if(ev->type!=UI_GESTURE_MOVE&&ev->type!=UI_GESTURE_LONG_PRESS) {
        const bool lift=s_list_drag.tracking&&ctx->released&&ctx->touch&&
            !ctx->touch->touched&&!ctx->touch->count&&!ctx->consumed&&
            ctx->now_ms>=s_list_drag.sample_ms;
        if(lift)
            (void)settings_drag_sample(ctx,ev->x,ev->y,true);
        bool owned=s_list_drag.following;
        const int dy=(int)ev->y-s_list_drag.press_y,dx=abs((int)ev->x-s_list_drag.press_x);
        const int distance=abs(dy);
        const int horizontal=dx>s_list_drag.travel_x?dx:s_list_drag.travel_x;
        const int64_t elapsed=ctx->now_ms-s_list_drag.press_ms;
        const bool repeated=settings_drag_repeated(&s_list_drag,dy);
        // 未达到跟手门槛的快滑也能翻半屏，但要求更短的接触和明确的纵向位移。
        // Flicks below the drag threshold still step half a viewport on lift if brief and clearly vertical.
        const bool short_flick=elapsed<=SETTINGS_SHORT_QUICK_MS&&distance>2*horizontal;
        s_list_drag.quick_direction=0;
        if(lift&&elapsed<=SETTINGS_QUICK_MS&&distance>=SETTINGS_QUICK_MIN_PX&&distance>horizontal&&
           (distance>=SETTINGS_DRAG_SLOP_PX||short_flick)&&
           (repeated||(distance<=SETTINGS_QUICK_MAX_PX&&s_list_drag.travel_y<=SETTINGS_QUICK_MAX_PX))) {
            int next=s_list_drag.press_offset+(dy<0?SETTINGS_QUICK_STEP_PX:-SETTINGS_QUICK_STEP_PX);
            if(next<0)next=0;
            if(next>s_list_drag.limit)next=s_list_drag.limit;
            *offset=next;
            s_list_drag.quick_direction=dy<0?1:-1;
            s_list_drag.quick_release_ms=ctx->now_ms;
            s_scroll_drag_consumed=false;
            owned=true;
        }
        *redraw=settings_drag_finish(ctx);
        return owned||*redraw!=APP_REDRAW_NONE;
    }
    if(ev->type==UI_GESTURE_MOVE) {
        *redraw=settings_drag_sample(ctx,ev->x,ev->y,false);
        // 快滑期间也接管 MOVE，避免离散滚动兜底提前移动列表。
        // Own MOVE during flick detection so the discrete fallback cannot move the list early.
        return s_list_drag.following||ctx->now_ms-s_list_drag.press_ms<=SETTINGS_QUICK_MS;
    }
    return s_list_drag.following;
}

// 原识别器在静止长按后不再发MOVE；读本轮有效单指快照仍允许长按再拖。
// The recognizer stops MOVE after a stationary long press; valid raw snapshots still allow hold-then-drag.
static app_redraw_t settings_drag_tick(app_ctx_t *ctx) {
    if(s_list_drag.page!=s_page||ctx->request_app){settings_drag_reset();return APP_REDRAW_NONE;}
    if(!s_list_drag.tracking) {
        if(s_list_drag.settle_pending&&!(ctx->touch&&ctx->touch->touched)&&!ctx->consumed)
            return APP_REDRAW_AREA;
        return APP_REDRAW_NONE;
    }
    if(ctx->consumed)return APP_REDRAW_NONE;
    if(!ctx->touch||!ctx->touch->touched||ctx->touch->count!=1)return settings_drag_finish(ctx);
    return settings_drag_sample(ctx,ctx->touch->x,ctx->touch->y,false);
}

static void settings_scroll_settle(app_ctx_t *ctx, int top) {
    const int bottom = s_page == SETTINGS_MAIN ? settings_content_end() : UI_NAV_TOP;
    const EpdRect area = {0, top, UI_LOCK_WIDTH, bottom - top};
    guard_draw_result(ctx->hl, update_display_ui_surface(ctx->hl, area));
}

static bool settings_drag_present(app_ctx_t *ctx) {
    settings_drag_t *drag=&s_list_drag;
    const bool settle=drag->settle_pending&&!drag->tracking&&
        !(ctx->touch&&ctx->touch->touched);
    if(!drag->frame_pending&&!settle)return false;
    if(ctx->request_app||drag->page!=s_page){settings_drag_reset();return true;}
    display_main_transition_cancel();s_scroll_present_pending=false;
    if(settle) {
        render(ctx,ctx->fb);
        // 松手直接绘制最终灰阶，省掉最后一帧黑白；保留缓存供下次跟手。
        // Draw final grays on lift instead of a final BW frame; keep the cache for the next drag.
        settings_scroll_settle(ctx, drag->area.y);
        drag->active=false;
        drag->settle_pending=false;
        drag->shown_offset=-1;
        s_scroll_drag_consumed=false;
    } else {
        settings_drag_blit(ctx);
        const EpdWaveform* motion =
#if KIIKO_S31_SINGLE_READER
            display_settings_scroll_waveform();
#else
            display_settings_motion_waveform();
#endif
        // 仅变化像素加强擦除，未变白底和静止字均保持，避免按住拖动时整片白闪。
        // Strengthen changed-pixel erasure while holding unchanged backgrounds/glyphs, avoiding whole-background flashes during held dragging.
        guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,
            motion?motion:&E0470_FOLLOW_WAVEFORM,MODE_DU,drag->area));
        drag->frame_pending=false;drag->shown_offset=*drag->offset;drag->frame_ms=ctx->now_ms;
    }
    return true;
}

// 离散回退若在松手才移动，也走同一灰阶定稿出口。
// The discrete fallback also settles in gray when it first moves on lift.
static void settings_drag_quick(app_ctx_t *ctx) {
    settings_drag_t *drag=&s_list_drag;
    if(settings_plain_list()&&drag->offset&&ctx->released&&!drag->tracking)
        drag->settle_pending=true;
}

static void on_enter(app_ctx_t *ctx) {
    settings_drag_reset();
    (void)ctx;
    pin_setup_close();
    s_notice[0] = 0;
    s_ble_feedback[0] = 0;
    s_page = SETTINGS_MAIN;
    s_shelf_style_from_manage=s_shelf_style_requested;s_shelf_style_requested=false;
    if(s_shelf_style_from_manage)s_page=SETTINGS_SHELF_STYLE;
    if (s_resume_lock_style) {
        s_resume_lock_style = false;
        s_page = SETTINGS_LOCK_STYLE;
        lock_style_refresh();
    }
    s_style_scroll = s_main_scroll = s_font_page = 0;
    s_scroll_drag_consumed = s_scroll_present_pending = false;
    s_sync_pending = false;
    s_font_sync_confirm = false; s_font_sync_path[0] = 0;
    s_config_confirm = false;
    s_devsync_role = -1; s_devsync_code = 0; s_devsync_percent = -1;
    s_devsync_state = KIIKO_SYNC_IDLE; s_devsync_done_ms = 0; s_devsync_start_error = ESP_OK;
    s_panel_repair_pending = false;
    s_dc_recover_pending = false;
    s_dc_balance_reverse = false;
    s_boot_pending = s_local_pending = s_upgrade_restart = false;
    s_upgrade_offer_pending = s_upgrade_confirm = false;
    (void)read_pico_transfer_get_saved_wifi(s_main_wifi,&s_main_wifi_saved);

}

// 主循环主动消费按键；识别不需要再触摸屏幕。/ Consume key edges on ticks without requiring another touch.
static bool ble_receive_feedback(void) {
    ble_pt_event_t unused;
    while (ble_pt_pop_key(&unused)) {}
    bool changed = false;
    ble_pt_raw_t raw;
    while (ble_pt_pop_raw(&raw)) {
        if (!raw.pressed || !ble_pt_connected()) continue;
        if (s_ble_learning) {
            const ble_pt_action_t action = s_ble_learning == 1 ? BLE_PT_ACTION_PREV : BLE_PT_ACTION_NEXT;
            const esp_err_t error = ble_pt_bind(action, &raw.frame);
            snprintf(s_ble_feedback, sizeof(s_ble_feedback), "%s",
                     error == ESP_OK ? (action == BLE_PT_ACTION_PREV ? "识别成功 · 已绑定上一页" : "识别成功 · 已绑定下一页")
                                     : "识别成功 · 绑定保存失败，请重试");
            s_ble_learning = 0;
            s_ble_scroll = 0;
            changed = true;
            // 同一帧的其余字节不得覆盖这次学习结果。/ Drain remaining bytes without overwriting this learned result.
            while (ble_pt_pop_raw(&raw)) {}
            break;
        }
        if (!s_ble_feedback[0]) {
            snprintf(s_ble_feedback, sizeof(s_ble_feedback), "识别成功 · 已收到翻页器按键");
            s_ble_scroll = 0;
            changed = true;
        }
    }
    return changed;
}

static app_redraw_t profile_editor_paint(app_ctx_t *ctx, bool field);
static void settings_restart(app_ctx_t *ctx) {
#if KIIKO_S31_SINGLE_READER
    (void)ui_loading_centered_show(ctx->hl, PICO_SETTINGS_TEXT("正在重启", "Restarting"));
#else
    (void)ctx;
#endif
    esp_restart();
}

static app_redraw_t reset_tick(app_ctx_t *ctx) {
    s_reset_pending=false;
    read_pico_transfer_status_t state;read_pico_transfer_get_status(&state);
    esp_err_t error=ESP_ERR_INVALID_STATE;
    if(!pico_online_busy() && state.state!=READ_PICO_TRANSFER_UPLOADING &&
       book_cover_jobs_quiesce(2000) && ui_avatar_quiesce(2000)) {
        ble_pt_cancel_recent();
        error=ble_pt_stop(2000);
        if(error==ESP_OK) {
            read_pico_transfer_stop();
            error=app_factory_reset();
        }
    }
    if(error==ESP_OK) {settings_restart(ctx);return APP_REDRAW_NONE;}
    s_reset_confirm=false;
    snprintf(s_reset_notice,sizeof(s_reset_notice),"恢复未完成，请稍后重试：%s",esp_err_to_name(error));
    return APP_REDRAW_PAGE;
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (s_page == SETTINGS_STORAGE_REPAIR)
        return storage_repair_tick(ctx);
    if(s_list_drag.tracking||s_list_drag.settle_pending) {
        app_redraw_t redraw=settings_drag_tick(ctx);
        if(redraw!=APP_REDRAW_NONE||s_list_drag.settle_pending)return redraw;
    }
    // 离开同步页就收射频；同步页自己做状态轮询，不落到下面的列表逻辑。
    // Drop the radio when the sync page is left, and let that page own its own polling.
    if (s_page != SETTINGS_DEVICE_SYNC && kiiko_sync_active()) devsync_leave();
    if (s_page == SETTINGS_DEVICE_SYNC) return devsync_tick(ctx);
    // 屏幕修复：先画最终结果，再在 tick 中整屏恢复；成功后不重复推页。
    // Paint the final notice before the tick's full restoration; do not push the page twice on success.
    if (s_panel_repair_pending) {
        s_panel_repair_pending = false;
        if (s_page != SETTINGS_SYSTEM_REPAIR) return APP_REDRAW_NONE;
        s_scroll_present_pending = false;
        snprintf(s_notice, sizeof(s_notice), "屏幕修复完成；若条纹仍在可再做一次");
        render(ctx, ctx->fb);
        if (display_panel_repair(ctx->hl) != EPD_DRAW_SUCCESS) {
            snprintf(s_notice, sizeof(s_notice), "屏幕输出未完成，请稍后重试");
            return APP_REDRAW_FULL;
        }
        return APP_REDRAW_DONE;
    }
    if (s_dc_recover_pending) {
        s_dc_recover_pending = false;
        if (s_page != SETTINGS_DC_BALANCE) return APP_REDRAW_NONE;
        s_scroll_present_pending = false;
        snprintf(s_notice, sizeof(s_notice), "DC 平衡完成");
        render(ctx, ctx->fb);
        enum EpdDrawError dc_result = s_dc_balance_reverse ? display_dc_recover_reverse(ctx->hl) : display_dc_recover(ctx->hl);
#if !KIIKO_S31_SINGLE_READER
        // 平衡后再整屏全刷一次：灰阶条按完整波形重新落屏，才看得出正反向的差别。
        // One full-screen refresh after the balance re-lands the gray strip with the complete waveform,
        // so forward and reverse results are comparable.
        if (dc_result == EPD_DRAW_SUCCESS) dc_result = update_display_full(ctx->hl);
#endif
        if (dc_result != EPD_DRAW_SUCCESS) {
            snprintf(s_notice, sizeof(s_notice), "屏幕输出未完成，请稍后重试");
            return APP_REDRAW_FULL;
        }
        return APP_REDRAW_DONE;
    }

    const app_redraw_t lock_preview = lock_style_tick(ctx);
    if (lock_preview != APP_REDRAW_NONE) return lock_preview;
    if(s_reset_pending && s_page==SETTINGS_FACTORY_RESET)return reset_tick(ctx);
    if (s_page == SETTINGS_PIN_ENTRY) return pin_setup_tick(ctx);
    if (s_page == SETTINGS_TEXT_EDIT) {
        if (ctx->consumed) return APP_REDRAW_NONE;
        bool held = !ctx->released && ctx->touch && ctx->touch->touched && ctx->touch->count == 1;
        if (ui_keyboard_hold_tick(held, ctx->touch ? ctx->touch->x : 0,
            ctx->touch ? ctx->touch->y : 0, ctx->now_ms) == UI_KEYBOARD_CHANGED) return profile_editor_paint(ctx, false);
        return ui_keyboard_idle_tick(ctx->touch && ctx->touch->touched, ctx->now_ms) == UI_KEYBOARD_CHANGED
            ? profile_editor_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_BLUETOOTH && ble_receive_feedback()) return APP_REDRAW_PAGE;
    // 蓝牙启动失败的原因转成提示。放在这里而不是 render()：render 必须是纯绘制，
    // 而 take_* 会清空状态。
    // Fold a Bluetooth start failure into the notice here rather than in render(), which must
    // stay pure, and because take_* clears the state.
    // 蓝牙页要跟着栈的状态重绘：开关拨开后栈是异步起来的，配对表、扫描结果和连接状态
    // 都在页面画完以后才变。不重绘的话用户看到的永远是进页那一刻的快照，只能退出去再进来。
    // The Bluetooth pages redraw with the stack: enabling it starts it asynchronously, and the
    // bond list, scan results and link state all change after the page was painted. Without a
    // poll the user only ever sees the snapshot from when they entered, and has to leave and
    // come back.
    if (s_page == SETTINGS_BLUETOOTH || s_page == SETTINGS_BLE_SCAN) {
        static uint32_t ble_seen;
        const uint32_t sig = (app_settings_ble_turner() ? 1u : 0u) | (ble_pt_running() ? 2u : 0u) |
                             (ble_pt_connected() ? 4u : 0u) | (ble_pt_connecting() ? 8u : 0u) |
                             (ble_pt_scanning() ? 16u : 0u) |
                             ((uint32_t)ble_pt_bond_count() << 8) |
                             ((uint32_t)ble_scan_visible_count() << 16);
        if (sig != ble_seen) {
            ble_seen = sig;
            return APP_REDRAW_PAGE;
        }
    }
    if (s_page == SETTINGS_BLUETOOTH && !s_ble_notice[0]) {
        char why[64];
        if (ble_pt_take_start_failure(why, sizeof(why))) {
            snprintf(s_ble_notice, sizeof(s_ble_notice), "%s", why);
            return APP_REDRAW_PAGE;
        }
    }

    (void)ctx;
    if (s_boot_pending) {
        s_boot_pending = false;
#if KIIKO_BOARD_METALIO47
        const esp_err_t error = app_enter_download();
        if (error != ESP_OK)
            snprintf(s_notice, sizeof(s_notice), "%s", esp_err_to_name(error));
        return APP_REDRAW_PAGE;
#else
        pmu_selftest_prepare_powerdown();
        uint8_t req[2] = {0, 0};
        esp_err_t error = read_pico_pmu_cmd(PMU_CMD_HOST_REQUEST_RESET, req, sizeof(req));
        if (error != ESP_OK) ESP_LOGW(TAG, "BOOT PMU notice: %s", esp_err_to_name(error));
        REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
        esp_restart(); return APP_REDRAW_NONE;
#endif
    }
    if (s_upgrade_restart) { s_upgrade_restart = false; settings_restart(ctx); return APP_REDRAW_NONE; }
    if (s_page == SETTINGS_UPGRADE) {
#ifdef PICO_MAINTENANCE_BOOTSTRAP
        if (s_rescue_write_pending) {
            s_rescue_write_pending = false;
            const esp_err_t result = pico_maintenance_install();
            if (result != ESP_OK) ESP_LOGW("maintenance", "install failed: %s", esp_err_to_name(result));
            snprintf(s_upgrade_notice, sizeof(s_upgrade_notice), "%s", result == ESP_OK
                     ? PICO_SETTINGS_TEXT("维护程序已更新", "Maintenance updated")
                     : PICO_SETTINGS_TEXT("维护程序更新失败", "Maintenance update failed"));
            return APP_REDRAW_PAGE;
        }
#endif
#if !KIIKO_S31_SINGLE_READER
        if (s_upgrade_job != UPGRADE_JOB_NONE) return upgrade_start_pending();
#endif
        if (s_local_pending) {
            s_local_pending = false;
            esp_err_t error = pico_ota_install(PICO_OTA_UPDATE_PATH, s_upgrade_notice, sizeof(s_upgrade_notice));
            s_upgrade_restart = error == ESP_OK;
            return APP_REDRAW_PAGE;
        }
        pico_online_get_status(&s_update);
        if (s_update.state == PICO_UPDATE_READY && !s_update.busy) {
            if (pico_online_commit() == ESP_OK) { settings_restart(ctx); return APP_REDRAW_NONE; }
            pico_online_get_status(&s_update);
        }
        uint32_t now = esp_timer_get_time() / 1000;
        app_redraw_t redraw = upgrade_status_redraw(now);
        if (redraw == APP_REDRAW_AREA) draw_upgrade_progress_delta(ctx->fb);
        return redraw;
    }
    if (!s_sync_pending) {
        if(settings_plain_list()) {
            int *offset=s_page==SETTINGS_MAIN?&s_main_scroll:&s_ble_scroll;
            int limit=s_page==SETTINGS_MAIN?SETTINGS_SCROLL_MAX:
                (s_page==SETTINGS_BLUETOOTH?ble_layout().content_bottom+s_ble_scroll:
                    ble_scan_layout().content_bottom)-settings_content_end()+12;
            settings_drag_warm(ctx,offset,limit);
        }
        return APP_REDRAW_NONE;
    }
    s_sync_pending = false;
    uint32_t utc = 0;
    read_pico_transfer_status_t network = {0};
    read_pico_transfer_get_status(&network);
    esp_err_t err = read_pico_transfer_sync_time(&utc);
    bool network_time_received = err == ESP_OK;
    if (network_time_received) {
        // 临时 WiFi 收尾可能耗时；写入 PMU 时取当前 S3 时间，避免回写旧秒数。
        // Temporary WiFi teardown takes time; seed the PMU from the current S3 clock.
        utc = (uint32_t)time(NULL);
        uint8_t payload[4] = {(uint8_t)utc, (uint8_t)(utc >> 8), (uint8_t)(utc >> 16), (uint8_t)(utc >> 24)};
        err = read_pico_pmu_cmd(PMU_CMD_TIME_SYNC, payload, sizeof(payload));
        if (err == ESP_OK) err = read_pico_pmu_cmd(PMU_CMD_TIME_GET, NULL, 0);
        if (err == ESP_OK) {
            const pmu_snapshot_t *pmu = read_pico_pmu_get();
            if (!pmu || !pmu->time_synced || pmu->unix_sec < utc || pmu->unix_sec - utc > 10)
                err = ESP_ERR_INVALID_RESPONSE;
        }
    }
    ESP_LOGI(TAG, "time sync network=%d ready=%d utc=%lu result=%s",
             network.mode, network.network_ready, (unsigned long)utc, esp_err_to_name(err));
    const char *notice = err == ESP_OK ? "WiFi 对时完成，内部时钟已接管" :
        network_time_received ? "已获取网络时间，内部时钟写入失败" :
        err == ESP_ERR_NOT_FOUND ? "请先在 WiFi 设置中配置网络" :
        err == ESP_ERR_INVALID_STATE ? "WiFi 尚未连接，请稍后再试" :
        err == ESP_ERR_TIMEOUT ? "网络对时超时，请检查网络后重试" :
        "网络对时失败，请检查网络后重试";
    snprintf(s_notice, sizeof(s_notice), "%s", notice);
    return APP_REDRAW_PAGE;
}

static ui_keyboard_update_t s_input_update;
static app_redraw_t profile_editor_paint(app_ctx_t *ctx, bool field) {
    ui_keyboard_update_t update = ui_keyboard_update(ctx->fb, UI_SYSTEM_KEYBOARD_TOP, (EpdRect){36, 243, 612, 82}, 28, false, NULL, field);
    s_input_update = update;
    return ui_keyboard_update_pending(&update) ? APP_REDRAW_AREA : APP_REDRAW_NONE;
}
static app_redraw_t profile_editor_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type == UI_GESTURE_PRESS)
        return ui_keyboard_press(ev->x0, ev->y0, UI_SYSTEM_KEYBOARD_TOP, ctx->now_ms) ? profile_editor_paint(ctx, false) : APP_REDRAW_NONE;
    bool feedback = ev->type != UI_GESTURE_LONG_PRESS && ui_keyboard_release();
    if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R) {
        bool page = ui_keyboard_page(ev->type == UI_GESTURE_SWIPE_L ? 1 : -1);
        return (page || feedback) ? profile_editor_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if (ev->type != UI_GESTURE_TAP) return feedback ? profile_editor_paint(ctx, false) : APP_REDRAW_NONE;
    int x = ev->x0, y = ev->y0;
    if (y < 160) {
        if (x > 510) goto save_text;
    }
    if (ui_keyboard_field_tap(&s_editor_input, (EpdRect){36, 243, 612, 82}, 28,
                          false, NULL, x, y)) return profile_editor_paint(ctx, true);
    ui_keyboard_result_t result = ui_keyboard_tap(x, y, UI_SYSTEM_KEYBOARD_TOP, esp_timer_get_time() / 1000);
    if (result == UI_KEYBOARD_DONE) goto save_text;
    return result == UI_KEYBOARD_CHANGED ? profile_editor_paint(ctx, false) : APP_REDRAW_NONE;
save_text:
    if (ui_keyboard_pending()) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "请先选择候选字");
        return APP_REDRAW_PAGE;
    }
    if (s_editor_collage) app_settings_set_collage_name(s_editor);
    else if (s_editor_signature) app_settings_set_status_signature(s_editor);
    else if (s_editor[0]) app_settings_set_device_name(s_editor);
    else { snprintf(s_editor_notice, sizeof(s_editor_notice), "设备名称不能为空"); return APP_REDRAW_PAGE; }
    const char *saved = s_editor_collage ? app_settings_collage_name()
        : s_editor_signature ? app_settings_status_signature() : app_settings_device_name();
    if (strcmp(saved, s_editor)) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "保存失败，请检查设置存储空间");
        return APP_REDRAW_PAGE;
    }
    ui_keyboard_end();
    if (s_editor_collage) {
        s_editor_collage = false;
        s_page = SETTINGS_LOCK_STYLE;
        lock_style_refresh();
        return APP_REDRAW_PAGE;
    }
    s_page = s_editor_signature ? SETTINGS_MAIN : SETTINGS_PROFILE;
    return APP_REDRAW_PAGE;
}

// 越过阈值按段推进，一次手势只更新一次，松手不再播放惯性。
// Advance one discrete step after crossing the threshold, with one update per gesture and no release inertia.
static app_redraw_t scroll_gesture(const ui_gesture_event_t *ev, int *offset, int limit, bool *handled) {
    *handled = ev->type != UI_GESTURE_TAP || s_scroll_drag_consumed;
    if (ev->type == UI_GESTURE_PRESS) {
        s_scroll_drag_consumed = false;
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_TAP || ev->type == UI_GESTURE_CANCEL) {
        s_scroll_drag_consumed = false;
        return APP_REDRAW_NONE;
    }
    if (ev->type != UI_GESTURE_MOVE && ev->type != UI_GESTURE_SWIPE_U && ev->type != UI_GESTURE_SWIPE_D)
        return APP_REDRAW_NONE;
    const int top = s_page == SETTINGS_MAIN ? 160 : s_page == SETTINGS_SHELF_STYLE ? 242 : 190;
    if (ev->y0 < top || ev->y0 >= settings_viewport_end()) return APP_REDRAW_NONE;
    // The illustrated previews retain their grays and are composed once on release.
    if (s_page == SETTINGS_SHELF_STYLE && ev->type == UI_GESTURE_MOVE) return APP_REDRAW_NONE;
    if (s_scroll_drag_consumed) {
        if (ev->type != UI_GESTURE_MOVE) s_scroll_drag_consumed = false;
        return APP_REDRAW_NONE;
    }
    int dy = (int)ev->y - ev->y0, dx = (int)ev->x - ev->x0;
    int distance = abs(dy);
    if (ev->type == UI_GESTURE_MOVE && (distance < 108 || distance <= abs(dx))) return APP_REDRAW_NONE;
    int step = distance < 204 ? 204 : distance > 450 ? 450 : distance;
    bool up = ev->type == UI_GESTURE_SWIPE_U || (ev->type == UI_GESTURE_MOVE && dy < 0);
    int next = *offset + (up ? step : -step);
    if (limit < 0) limit = 0;
    if (next < 0) next = 0;
    if (next > limit) next = limit;
    if (ev->type == UI_GESTURE_MOVE) s_scroll_drag_consumed = true;
    if (next == *offset) return APP_REDRAW_NONE;
    *offset = next;
    s_scroll_present_pending = true;
    return APP_REDRAW_AREA;
}

static app_redraw_t reset_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev) {
    if(ev->type!=UI_GESTURE_TAP || s_reset_pending)return APP_REDRAW_NONE;
    int tab=settings_nav_hit(ev->x0,ev->y0);
    if(tab>=0){s_reset_confirm=false;ui_nav_request(ctx,tab);return APP_REDRAW_NONE;}
    if(ui_rect_hit((EpdRect){54,950,576,78},ev->x0,ev->y0)) {
        s_reset_confirm=false;s_page=SETTINGS_MAIN;return APP_REDRAW_PAGE;
    }
    if(ui_rect_hit((EpdRect){54,850,576,78},ev->x0,ev->y0)) {
        s_reset_notice[0]=0;
        if(s_reset_confirm)s_reset_pending=true;
        else s_reset_confirm=true;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t settings_open_item(app_ctx_t *ctx, settings_item_id_t id) {
    s_notice[0] = 0;
    switch (id) {
    case SETTING_WIDGETS:
        app_home_request_widgets(ctx);
        return APP_REDRAW_NONE;
    case SETTING_SHELF:
        s_page = SETTINGS_SHELF_STYLE;
        s_style_scroll = 0;
        break;
    case SETTING_COVER_PROGRESS:
        if (!app_settings_set_shelf_progress_badges(!app_settings_shelf_progress_badges()))
            snprintf(s_notice, sizeof(s_notice), "保存失败，请重试");
        break;
    case SETTING_FONT:
        ttf_font_scan();
        s_font_page = 0;
        s_page = SETTINGS_SYSTEM_FONT;
        break;
    case SETTING_SIGNATURE: profile_editor_open(true); break;
    case SETTING_NAV_STYLE: s_page = SETTINGS_NAV_STYLE; break;
    case SETTING_BATTERY:
        if (!app_settings_set_battery_percent(!app_settings_battery_percent()))
            snprintf(s_notice, sizeof(s_notice), "保存失败，请重试");
        break;
    case SETTING_REFRESH: s_page = SETTINGS_MAIN_REFRESH; break;
    case SETTING_WIFI: {
        extern const app_desc_t app_transfer;
        app_transfer_request_wifi_setup();
        ctx->request_app = &app_transfer;
        return APP_REDRAW_NONE;
    }
    case SETTING_BLE: {
        s_page = SETTINGS_BLUETOOTH;
        s_ble_scroll = s_ble_learning = 0;
        s_ble_notice[0] = s_ble_feedback[0] = 0;
        ble_pt_raw_t unused;
        while (ble_pt_pop_raw(&unused)) {}
        break;
    }
    case SETTING_SYNC: devsync_open(); break;
    case SETTING_TIME: s_page = SETTINGS_TIME; break;
    case SETTING_LANGUAGE: s_page = SETTINGS_LANGUAGE; break;
    case SETTING_FRONTLIGHT: s_page = SETTINGS_FRONTLIGHT; break;
    case SETTING_KEYS: s_page = SETTINGS_KEYS; break;
    case SETTING_SOUND: {
        const bool enabled = !app_settings_sound_feedback();
        if (!app_settings_set_sound_feedback(enabled))
            snprintf(s_notice, sizeof(s_notice), "保存失败，请重试");
#if !KIIKO_BOARD_METALIO47
        else if (!enabled)
            read_pico_buzzer_feedback_stop();
#endif
        break;
    }
    case SETTING_LOCK_STYLE:
        s_page = SETTINGS_LOCK_STYLE;
        s_lock_reader = true;
        lock_style_refresh();
        break;
    case SETTING_PIN: s_page = SETTINGS_LOCK_PIN; break;
    case SETTING_AUTO_LOCK: s_page = SETTINGS_AUTO_LOCK; break;
    case SETTING_DOUBLE_UNLOCK: app_settings_set_wake_presses(app_settings_wake_presses() == 2 ? 1 : 2); break;
    case SETTING_POWER: s_page = SETTINGS_POWER_SLEEP; break;
    case SETTING_UPDATE: upgrade_open(); break;
    case SETTING_CONFIG:
        s_page = SETTINGS_CONFIG;
        s_config_confirm = false;
        break;
    case SETTING_REPAIR: s_page = SETTINGS_SYSTEM_REPAIR; break;
    case SETTING_BOOT:
        s_boot_pending = false;
        s_page = SETTINGS_BOOT;
        break;
    case SETTING_RESET:
        s_page = SETTINGS_FACTORY_RESET;
        s_reset_confirm = s_reset_pending = false;
        s_reset_notice[0] = 0;
        break;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t settings_picker_page_set(int *page, int next, int pages) {
    if (next < 0 || next >= pages || next == *page) return APP_REDRAW_NONE;
    *page = next;
    s_scroll_present_pending = true;
    return APP_REDRAW_AREA;
}

static app_redraw_t settings_picker_page_gesture(const ui_gesture_event_t *ev, int *page, int pages) {
    if (pages <= 1) return APP_REDRAW_NONE;
    int next = *page;
    if (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_L) ++next;
    else if (ev->type == UI_GESTURE_SWIPE_D || ev->type == UI_GESTURE_SWIPE_R) --next;
    else if (ev->type == UI_GESTURE_TAP) {
        const EpdRect pager = settings_picker_pager();
        const int start = ui_number_pager_hit(pager, ev->x0, ev->y0, *page, pages);
        if (start >= 0 && start == ui_number_pager_hit(pager, ev->x, ev->y, *page, pages)) next = start;
    }
    return settings_picker_page_set(page, next, pages);
}

static app_redraw_t settings_open_lock_image(app_ctx_t *ctx, uint8_t style) {
    extern const app_desc_t app_files;
    app_files_request_image_picker(style);
    ctx->request_app = &app_files;
    return APP_REDRAW_NONE;
}

static app_redraw_t settings_handle_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (app_storage_repair_busy()) return APP_REDRAW_NONE;
    if (lock_collage_fullscreen()) {
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        s_page = SETTINGS_LOCK_STYLE;
        return APP_REDRAW_PAGE;
    }
    int page, pages;
    if (ev->type == UI_GESTURE_TAP && settings_page_keys(&page, &pages)) {
        const int key = ui_nav_page_key_hit(ev->x0, ev->y0);
        if (key >= 0 && key == ui_nav_page_key_hit(ev->x, ev->y)) return on_key(ctx, key);
    }
    if (s_page == SETTINGS_STORAGE_REPAIR && ev->type == UI_GESTURE_TAP && ev->y0 < UI_NAV_REFRESH_END)
        return storage_repair_gesture(ctx, ev);
    if (s_page == SETTINGS_SYSTEM_REPAIR) return system_repair_gesture(ctx, ev);
    if (s_page==SETTINGS_SYSTEM_FONT && s_font_sync_confirm) {
        if (ev->type!=UI_GESTURE_TAP) return APP_REDRAW_NONE;
        for (int i=0;i<2;++i) {
            if (!ui_rect_hit(system_font_sync_button(i),ev->x0,ev->y0)) continue;
            if (i) {
                app_settings_set_font_path(s_font_sync_path);
                if (strcmp(app_settings_font_path(),s_font_sync_path)) {
                    snprintf(s_notice,sizeof(s_notice),"保存失败，请重试");return APP_REDRAW_PAGE;
                }
            }
            s_notice[0]=0;s_font_sync_confirm=false;return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_PIN_ENTRY) {
        EpdRect dirty; ui_pin_result_t result = ui_pinpad_handle(&s_pinpad, ev, &dirty);
        if (result == UI_PIN_CANCEL) { pin_setup_close(); s_page = SETTINGS_LOCK_PIN; return APP_REDRAW_PAGE; }
        if (result == UI_PIN_COMPLETE) s_pin_pending = true;
        if (result == UI_PIN_NONE) return APP_REDRAW_NONE;
        ui_pinpad_paint_input(ctx->fb, &s_pinpad);
        guard_draw_result(ctx->hl, update_display_area_diff_with(ctx->hl, &E0470_FOLLOW_WAVEFORM, MODE_DU, dirty));
        return APP_REDRAW_DONE;
    }
    if (s_page == SETTINGS_LOCK_PIN) {
        if (ev->type != UI_GESTURE_TAP || !lock_pin_available()) return APP_REDRAW_NONE;
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, lock_pin_enabled() ? 4 : 2, SETTINGS_ROW_H);
        if (choice < 1) return APP_REDRAW_NONE;
        if (choice == 3) {
            s_page = SETTINGS_PIN_GRACE;
        } else {
            if (ctx->now_ms < s_pin_retry_at) {
                snprintf(s_notice, sizeof(s_notice), "请等待后重试");
                return APP_REDRAW_PAGE;
            }
            pin_setup_open(ctx, choice == 2);
        }
        return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_PIN_GRACE) {
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, 5, SETTINGS_ROW_H);
        if (choice < 0) return APP_REDRAW_NONE;
        const int prev = (int)app_settings_pin_grace_code();
        if (choice == prev) return APP_REDRAW_NONE;
        app_settings_set_pin_grace_code(choice);
#if KIIKO_S31_SINGLE_READER
        s_settings_control_dirty = settings_check_pair_dirty(prev < 5 ? prev : -1, choice);
        return APP_REDRAW_AREA;
#else
        return APP_REDRAW_PAGE;
#endif
    }

    if (s_page == SETTINGS_DC_BALANCE) {
        if (ev->type != UI_GESTURE_TAP || s_dc_recover_pending) return APP_REDRAW_NONE;
        if (ui_rect_hit((EpdRect){60, 470, 564, 78}, ev->x0, ev->y0) ||
            ui_rect_hit((EpdRect){60, 566, 564, 78}, ev->x0, ev->y0)) {
            s_dc_balance_reverse = ev->y0 >= 566;
            s_dc_recover_pending = true;
            snprintf(s_notice, sizeof(s_notice), "DC 平衡中…");
            return APP_REDRAW_PAGE;
        }
        int tab = settings_nav_hit(ev->x0, ev->y0);
        if (tab >= 0) ui_nav_request(ctx, tab);
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_BOOT) {
        if (ev->type != UI_GESTURE_TAP || s_boot_pending) return APP_REDRAW_NONE;
        if (ui_rect_hit((EpdRect){60, 438, 564, 78}, ev->x0, ev->y0)) { s_boot_pending = true; return APP_REDRAW_PAGE; }
        int tab = settings_nav_hit(ev->x0, ev->y0);
        if (tab >= 0) ui_nav_request(ctx, tab);
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_UPGRADE) {

#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        const int item = settings_group_hit(ev, SETTINGS_GROUP_Y, RESCUE_UPGRADE_ROWS, SETTINGS_ROW_H);
#ifdef PICO_MAINTENANCE_BOOTSTRAP
        if (s_rescue_write_pending) return APP_REDRAW_NONE;
        if (item == 2) {
            s_rescue_write_pending = s_rescue_confirm;
            s_rescue_confirm = !s_rescue_confirm;
            snprintf(s_upgrade_notice, sizeof(s_upgrade_notice), "%s", s_rescue_write_pending
                     ? PICO_SETTINGS_TEXT("正在更新，请保持设备供电", "Installing. Keep the device powered.")
                     : PICO_SETTINGS_TEXT("再次点击确认更新", "Tap again to confirm"));
            return APP_REDRAW_PAGE;
        }
#endif
        if (item != 1) return APP_REDRAW_NONE;
        const esp_partition_t *rescue = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                               ESP_PARTITION_SUBTYPE_APP_FACTORY, "rescue");
        if (!rescue || rescue->address != 0x20000 || rescue->size != 0x180000 ||
            esp_ota_set_boot_partition(rescue) != ESP_OK) {
            snprintf(s_upgrade_notice, sizeof(s_upgrade_notice), "%s",
                     PICO_SETTINGS_TEXT("维护程序校验失败", "Maintenance image failed verification"));
        } else {
            esp_restart();
        }
        return APP_REDRAW_PAGE;
#else
        if (ev->type != UI_GESTURE_TAP || s_local_pending || s_upgrade_restart) return APP_REDRAW_NONE;
        int y = ev->y0;
        int tab = settings_nav_hit(ev->x0, y);
        if (tab >= 0) { s_upgrade_job = UPGRADE_JOB_NONE; pico_online_cancel_join(); ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
        if (s_upgrade_confirm) {
            bool accept = ui_rect_hit(upgrade_confirm_button(s_upgrade_online, true), ev->x0, y);
            if (accept || ui_rect_hit(upgrade_confirm_button(s_upgrade_online, false), ev->x0, y)) {
                s_upgrade_confirm = false;
                s_upgrade_offer_pending = false;
                if (accept) {
                    if (s_upgrade_online) {
                        upgrade_schedule(true, s_update.source, esp_timer_get_time() / 1000);
                    } else s_local_pending = true;
                }
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        }
        app_redraw_t online_redraw = upgrade_online_tap(ev->x0, y, esp_timer_get_time() / 1000);
        if (online_redraw != APP_REDRAW_NONE) return online_redraw;
        if (ev->x0 < 60 || ev->x0 >= 624) return APP_REDRAW_NONE;
        if (y >= 840 && y < 902 && !s_update.busy) {
            (void)pico_ota_inspect(PICO_OTA_UPDATE_PATH, &s_local_update);
            if (s_local_update.ready) { s_upgrade_confirm = true; s_upgrade_online = false; }
            else snprintf(s_upgrade_notice, sizeof(s_upgrade_notice), "%s", s_local_update.message);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
#endif
    }
    if(s_page==SETTINGS_FACTORY_RESET)return reset_gesture(ctx,ev);
    if (s_page == SETTINGS_TEXT_EDIT) return profile_editor_gesture(ctx, ev);
    if (s_page == SETTINGS_MAIN && ev->y0 < UI_NAV_REFRESH_END) {
        if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R)
            return settings_change_page(s_index_page + (ev->type == UI_GESTURE_SWIPE_L ? 1 : -1));
        if (ev->type == UI_GESTURE_TAP) {
            const EpdRect pager = settings_index_pager();
            const int page = ui_number_pager_hit(pager, ev->x0, ev->y0, s_index_page, SETTINGS_PAGE_COUNT);
            if (page >= 0 && ui_number_pager_hit(pager, ev->x, ev->y, s_index_page, SETTINGS_PAGE_COUNT) == page)
                return settings_change_page(page);
        }
    }
    if (s_page == SETTINGS_BLUETOOTH || s_page == SETTINGS_BLE_SCAN || s_page == SETTINGS_SHELF_STYLE) {
        int limit;
        int *offset;
        if (s_page == SETTINGS_SHELF_STYLE) {
            limit=263+SHELF_STYLE_CHOICES*253-23-settings_viewport_end()+12;
            offset=&s_style_scroll;
        } else {
            int bottom = s_page == SETTINGS_BLUETOOTH ? ble_layout().content_bottom + s_ble_scroll : ble_scan_layout().content_bottom;
            limit = bottom - settings_content_end() + 12;
            offset = &s_ble_scroll;
        }
        bool handled;
        app_redraw_t motion;
        if(settings_drag_gesture(ctx,ev,offset,limit,&motion))return motion;
        app_redraw_t redraw = scroll_gesture(ev, offset, limit, &handled);
        if(redraw==APP_REDRAW_AREA&&s_list_drag.tracking) {
            s_list_drag.origin_offset=*offset;s_list_drag.origin_y=ev->y;
        }
        if (handled) return redraw;
    }

    if (s_page == SETTINGS_SYSTEM_FONT) {
        const int slots = system_font_layout().slots;
        const int pages = (system_font_count() + slots - 1) / slots;
        const app_redraw_t redraw = settings_picker_page_gesture(ev, &s_font_page, pages);
        if (redraw != APP_REDRAW_NONE) return redraw;
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
#if KIIKO_S31_SINGLE_READER
    if (s_page == SETTINGS_KEYS) {
        const int row = settings_group_hit(ev, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        if (row < 0) return APP_REDRAW_NONE;
        const bool clear_notice = s_notice[0] != 0;
        s_notice[0] = 0;
        const bool enabled = row == 0 ? !app_settings_sound_feedback() : !metalio_haptic_enabled();
        const bool saved = row == 0 ? app_settings_set_sound_feedback(enabled) : metalio_haptic_set_enabled(enabled);
        if (!saved) {
            snprintf(s_notice, sizeof(s_notice), "%s", PICO_SETTINGS_TEXT("保存失败，请重试", "Could not save. Try again."));
            return APP_REDRAW_PAGE;
        }
        if (row == 0) {
            if (!enabled) metalio_touch_sound_clear();
            metalio_touch_feedback(enabled ? METALIO_TOUCH_ON : METALIO_TOUCH_OFF, true);
        } else {
            ui_s31_switch_feedback(enabled);
        }
        if (clear_notice) return APP_REDRAW_PAGE;
        s_settings_control_dirty = settings_switch_dirty(SETTINGS_GROUP_Y + row * SETTINGS_ROW_H, SETTINGS_ROW_H);
        return APP_REDRAW_AREA;
    }
    if (s_page == SETTINGS_FRONTLIGHT) {
        if (settings_group_hit(ev, SETTINGS_GROUP_Y, 1, SETTINGS_ROW_H) >= 0) {
            metalio_frontlight_toggle();
            ui_s31_switch_feedback(metalio_frontlight_enabled());
            s_settings_control_dirty = settings_switch_dirty(SETTINGS_GROUP_Y, SETTINGS_ROW_H);
            return APP_REDRAW_AREA;
        }
        for (int i = 0; i < 2; ++i) {
            const int top = 420 + i * 160;
            const EpdRect lower = {36, top, 296, 66}, higher = {352, top, 296, 66};
            const int change = ui_rect_hit(higher, ev->x0, ev->y0) ? 10 :
                               ui_rect_hit(lower, ev->x0, ev->y0) ? -10 : 0;
            if (!change) continue;
            int brightness = metalio_brightness(), warmth = metalio_warmth();
            int *value = i ? &warmth : &brightness;
            *value += change;
            if (*value < 0) *value = 0;
            if (*value > 100) *value = 100;
            metalio_frontlight_save(brightness, warmth);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
#endif
    if (s_page == SETTINGS_LANGUAGE) {
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        if (choice < 0) return APP_REDRAW_NONE;
        if (app_setup_set_english(choice == 1) != ESP_OK) {
            snprintf(s_notice, sizeof(s_notice), "语言保存失败，请重试");
            return APP_REDRAW_PAGE;
        }
        s_notice[0] = 0;
        return APP_REDRAW_FULL;
    }
    if (s_page == SETTINGS_TIME_EDIT) {
        if (ev->y0 >= 354 && ev->y0 < 597) {
            int field = (ev->x0 - 36) / 122;
            if (ev->x0 >= 36 && field >= 0 && field < 5 && (ev->x0 - 36) % 122 < 106) {
                if (ev->y0 < 416) time_adjust(field, 1);
                else if (ev->y0 >= 535) time_adjust(field, -1);
                else return APP_REDRAW_NONE;
                return APP_REDRAW_PAGE;
            }
        }
        if (ev->y0 >= 767 && ev->y0 < 845) { (void)time_save(); return APP_REDRAW_PAGE; }
        return APP_REDRAW_NONE;
    }
    int tab = settings_nav_hit(ev->x0, ev->y0);
    if (tab >= 0) { ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
    int y = ev->y0;
    if (s_page == SETTINGS_SHELF_STYLE) {
        for (int i = 0; i < SHELF_STYLE_CHOICES; ++i) {
            if (y >= 242 && y >= 263 + i * 253 - s_style_scroll && y < 493 + i * 253 - s_style_scroll && y < settings_viewport_end() && ev->x0 >= 36 && ev->x0 < 648) {
                app_settings_set_shelf_style(s_shelf_style_ids[i]);
                if(app_settings_shelf_style()!=s_shelf_style_ids[i]){snprintf(s_notice,sizeof(s_notice),"保存失败，请重试");return APP_REDRAW_PAGE;}
                return shelf_style_finish(ctx);
            }
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_AUTO_LOCK) {
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, 4, SETTINGS_ROW_H);
        if (choice < 0) return APP_REDRAW_NONE;
        int prev = -1;
        for (int i = 0; i < 4; ++i)
            if (app_settings_auto_lock_minutes() == s_auto_lock_minutes[i]) prev = i;
        if (choice == prev) return APP_REDRAW_NONE;
        app_settings_set_auto_lock_minutes(s_auto_lock_minutes[choice]);
#if KIIKO_S31_SINGLE_READER
        s_settings_control_dirty = settings_check_pair_dirty(prev, choice);
        return APP_REDRAW_AREA;
#else
        return APP_REDRAW_PAGE;
#endif
    }

    if (s_page == SETTINGS_SYSTEM_FONT) {
        system_font_layout_t l=system_font_layout();
        if (ui_rect_hit(l.size, ev->x0, y)) {
            s_notice[0] = 0;
            s_page = SETTINGS_SYSTEM_SIZE;
            return APP_REDRAW_PAGE;
        }
        for (int slot=0;slot<l.slots;++slot) {
            if (!ui_rect_hit(system_font_item_rect(slot),ev->x0,y)) continue;
            int index=s_font_page*l.slots+slot;
            const char *selection = system_font_choice(index);
            if (!selection) return APP_REDRAW_NONE;
            const esp_err_t status = app_font_select_system(selection, ctx->hl);
            if (status != ESP_OK) {
                snprintf(s_notice, sizeof(s_notice), "%s", app_font_import_error(status));
                return APP_REDRAW_FULL;
            }
            snprintf(s_font_sync_path, sizeof(s_font_sync_path), "%s", app_settings_system_font_path());
            s_font_page = 0;
            s_notice[0] = 0;
            s_font_sync_confirm = strcmp(app_settings_font_path(), s_font_sync_path) != 0;
            return APP_REDRAW_FULL;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_NAV_STYLE) {
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, APP_NAV_STYLE_COUNT, SETTINGS_ROW_H);
        const int prev = (int)app_settings_nav_style();
        if (choice < 0 || choice == prev) return APP_REDRAW_NONE;
        const bool had_notice = s_notice[0] != 0;
        if (!app_settings_set_nav_style(choice)) {
            snprintf(s_notice, sizeof(s_notice), "保存失败，请重试");
            return APP_REDRAW_PAGE;
        }
        s_notice[0] = 0;
#if KIIKO_S31_SINGLE_READER
        if (!had_notice) {
            s_settings_control_dirty = settings_check_pair_dirty(prev, choice);
            return APP_REDRAW_AREA;
        }
#else
        (void)had_notice;
#endif
        return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_MAIN_REFRESH) {
        const int mode = settings_group_hit(ev, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        if (mode >= 0) {
            const int prev = app_settings_main_refresh_mode() == APP_MAIN_REFRESH_WATER ? 1 : 0;
            if (mode == prev) return APP_REDRAW_NONE;
            app_settings_set_main_refresh_mode(mode ? APP_MAIN_REFRESH_WATER : APP_MAIN_REFRESH_NORMAL);
#if KIIKO_S31_SINGLE_READER
            s_settings_control_dirty = settings_check_pair_dirty(prev, mode);
            return APP_REDRAW_AREA;
#else
            return APP_REDRAW_PAGE;
#endif
        }
        const int toggle = settings_group_hit(ev, SETTINGS_REFRESH_SWITCH_Y, 1, SETTINGS_ROW_H);
        if (toggle < 0) return APP_REDRAW_NONE;
        app_settings_set_home_full_refresh(!app_settings_home_full_refresh());
#if KIIKO_S31_SINGLE_READER
        ui_s31_switch_feedback(app_settings_home_full_refresh());
#endif
        s_settings_control_dirty = settings_switch_dirty(SETTINGS_REFRESH_SWITCH_Y, SETTINGS_ROW_H);
        return APP_REDRAW_AREA;
    }
    if (s_page == SETTINGS_SYSTEM_SIZE) {
        for (int index = 0; index < 11; ++index) {
            if (!ui_rect_hit(settings_size_rect(index), ev->x0, y)) continue;
            const unsigned size = 100 + index * 10;
            app_settings_set_system_font_size(size);
            if (app_settings_system_font_size() != size) {
                snprintf(s_notice, sizeof(s_notice), "保存失败，请重试");
                return APP_REDRAW_PAGE;
            }
            s_font_page = 0;
            s_notice[0] = 0;
            ui_text_set_system_scale(true);
            s_page = SETTINGS_SYSTEM_FONT;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_LOCK_STYLE) {
        if (ui_rect_hit(lock_style_tab(!s_lock_reader), ev->x0, y)) {
            s_lock_reader = !s_lock_reader;
            s_notice[0] = 0;
            lock_style_refresh();
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit(lock_style_fullscreen(), ev->x0, y) && s_lock_style_ready) {
            s_page = SETTINGS_LOCK_STYLE_FULLSCREEN;
            return APP_REDRAW_PAGE;
        }
        const uint8_t selected = s_lock_reader ? app_settings_reader_lock_style() : app_settings_lock_style();
        if (!s_lock_reader && ui_lock_pattern_style(selected)) {
            if (ui_rect_hit(lock_pattern_source_rect(0), ev->x0, y))
                return settings_open_lock_image(ctx, selected);
            if (ui_rect_hit(lock_pattern_source_rect(1), ev->x0, y)) {
                s_notice[0] = 0;
                if (app_settings_set_lock_art_source(selected, APP_LOCK_ART_BOOK, NULL))
                    lock_style_refresh();
                else
                    snprintf(s_notice, sizeof(s_notice), "图源保存失败");
                return APP_REDRAW_PAGE;
            }
        } else if (selected == APP_LOCK_TICKET) {
            for (int i = 0; i < 2; ++i) {
                if (!ui_rect_hit(lock_pattern_source_rect(i), ev->x0, y)) continue;
                s_notice[0] = 0;
                if (app_settings_set_ticket_dark(i == 1)) lock_style_refresh();
                else snprintf(s_notice, sizeof(s_notice), "保存失败，请重试");
                return APP_REDRAW_PAGE;
            }
        } else if (!s_lock_reader && selected == APP_LOCK_COLLAGE &&
                   ui_rect_hit(lock_pattern_source_rect(0), ev->x0, y)) {
            collage_name_editor_open();
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit(lock_style_choice(0), ev->x0, y))
            return settings_open_lock_image(ctx, s_lock_reader ? APP_LOCK_PNG_COVER : APP_LOCK_WALLPAPER);
        uint8_t style;
        if (ui_rect_hit(lock_style_choice(1), ev->x0, y)) style = APP_LOCK_TICKET;
        else if (!s_lock_reader && ui_rect_hit(lock_style_choice(2), ev->x0, y)) style = APP_LOCK_COLLAGE;
        else if (!s_lock_reader && ui_rect_hit(lock_style_choice(3), ev->x0, y)) style = APP_LOCK_PRESS;
        else if (!s_lock_reader && ui_rect_hit(lock_style_choice(4), ev->x0, y)) style = APP_LOCK_RINGS;
        else return APP_REDRAW_NONE;
        if (s_lock_reader) app_settings_set_reader_lock_style(style);
        else app_settings_set_lock_style(style);
        s_notice[0] = 0;
        if ((s_lock_reader ? app_settings_reader_lock_style() : app_settings_lock_style()) != style)
            snprintf(s_notice, sizeof(s_notice), "保存失败，请重试");
        lock_style_refresh();
        return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_TIME) {
        switch (settings_group_hit(ev, SETTINGS_TIME_ROWS_Y, 3, SETTINGS_ROW_H)) {
        case 0:
            app_settings_set_clock_12h(!app_settings_clock_12h());
#if KIIKO_S31_SINGLE_READER
            ui_s31_switch_feedback(!app_settings_clock_12h());
            {
                const int sw_bottom = SETTINGS_TIME_ROWS_Y + SETTINGS_ROW_H / 2 + 21;
                s_settings_control_dirty = (EpdRect){36, 286, 612, sw_bottom - 286};
                return APP_REDRAW_AREA;
            }
#endif
            break;
        case 1:
            s_sync_pending = true;
            snprintf(s_notice, sizeof(s_notice), "正在获取网络时间…");
            break;
        case 2: time_open(); break;
        default: return APP_REDRAW_NONE;
        }
        return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_DEVICE_SYNC) {
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        kiiko_sync_status_t st;
        kiiko_sync_get_status(&st);
        if (s_devsync_role < 0) {
            const int role = settings_group_hit(ev, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
            if (role < 0) return APP_REDRAW_NONE;
            devsync_start(role ? KIIKO_SYNC_ROLE_RECEIVE : KIIKO_SYNC_ROLE_SEND);
            return APP_REDRAW_PAGE;
        }
        if (st.state == KIIKO_SYNC_PAIRED && s_devsync_role == (int)KIIKO_SYNC_ROLE_RECEIVE &&
            ui_rect_hit((EpdRect){36, 556, 612, 92}, ev->x0, y)) {
            kiiko_sync_confirm();
            return APP_REDRAW_PAGE;
        }
        if (y >= 700 && y < 783) {
            devsync_leave();
            if (st.state == KIIKO_SYNC_DONE || st.state == KIIKO_SYNC_FAILED) s_page = SETTINGS_MAIN;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_POWER_SLEEP) {
#if KIIKO_BOARD_METALIO47
        static const app_lock_sleep_mode_t modes[] = {
            APP_LOCK_SLEEP_TIMED,
            APP_LOCK_SLEEP_DEEP_NOW,
            APP_LOCK_SLEEP_OFF,
            APP_LOCK_SLEEP_KEEP_LIGHT,
        };
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, 4, SETTINGS_ROW_H);
        if (choice < 0 || choice >= 4) return APP_REDRAW_NONE;
        const app_lock_sleep_mode_t current = app_settings_lock_sleep_mode();
        int prev = 0;
        for (int i = 0; i < 4; ++i)
            if (modes[i] == current) prev = i;
        if (choice == prev) return APP_REDRAW_NONE;
        (void)app_settings_set_lock_sleep_mode(modes[choice]);
#if KIIKO_S31_SINGLE_READER
        s_settings_control_dirty = settings_check_pair_dirty(prev, choice);
        return APP_REDRAW_AREA;
#else
        return APP_REDRAW_PAGE;
#endif
#else
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        if (choice < 0) return APP_REDRAW_NONE;
        app_settings_set_staged_shutdown(choice == 0);
        return APP_REDRAW_PAGE;
#endif
    }
    if (s_page == SETTINGS_CONFIG) {
        const int choice = settings_group_hit(ev, SETTINGS_GROUP_Y, 2, SETTINGS_ROW_H);
        if (choice == 0) {
            s_config_confirm = false;
            esp_err_t err = app_settings_backup_save();
            snprintf(s_notice, sizeof(s_notice), "%s",
                     err == ESP_OK ? "已保存到 TF 卡根目录" :
                     err == ESP_ERR_INVALID_STATE ? "未识别到 TF 卡，请插卡后重试" :
                     "保存失败，请检查 TF 卡剩余空间");
            return APP_REDRAW_PAGE;
        }
        if (choice == 1) {
            if (!s_config_confirm) {
                s_config_confirm = true;
                snprintf(s_notice, sizeof(s_notice), "恢复将覆盖当前设置，请再点按一次确认");
                return APP_REDRAW_PAGE;
            }
            s_config_confirm = false;
            esp_err_t err = app_settings_backup_restore();
            if (err == ESP_OK) {
                ttf_font_scan();
                app_font_activate_system();
                ui_text_set_system_scale(true);
                // 阅读记录恢复后令首页和书架重新取进度、时长与排序。
                // Rebuild home and shelf caches after restoring reading records.
                book_store_notify_changed();
            }
            char saved_ssid[33] = {0};
            bool wifi_saved = false;
            if (err == ESP_OK)
                (void)read_pico_transfer_get_saved_wifi(saved_ssid, &wifi_saved);
            snprintf(s_notice, sizeof(s_notice), "%s",
                     err == ESP_OK ? (wifi_saved ? "配置与阅读记录已恢复；WiFi 请重新连接" :
                                                   "配置与阅读记录已恢复") :
                     err == ESP_ERR_INVALID_STATE ? "未识别到 TF 卡，请插卡后重试" :
                     err == ESP_ERR_NOT_FOUND ? "未找到配置备份文件" :
                     err == ESP_ERR_INVALID_RESPONSE ? "配置文件损坏或版本不兼容" :
                     "恢复未完成，请重试");
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_BLUETOOTH) {
        const ble_layout_t l = ble_layout();
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        // 版式给的是屏幕坐标（已减去滚动量），所以这里直接用 y 比，不再加 scroll。
        // The layout yields screen coordinates (scroll already subtracted), so compare y directly.
        const int ty = y;

        // 学习时轻点取消；识别结果轻点后返回开关。/ Tap to cancel learning or dismiss the received-key result.
        if (s_ble_learning) {
            s_ble_learning = 0;
            snprintf(s_ble_notice, sizeof(s_ble_notice), "已取消学习");
            return APP_REDRAW_PAGE;
        }
        if (s_ble_feedback[0] && ty >= 202 - s_ble_scroll && ty < 328 - s_ble_scroll) {
            s_ble_feedback[0] = 0;
            return APP_REDRAW_PAGE;
        }
        if (ty < 160 || ty >= settings_viewport_end()) return APP_REDRAW_NONE;

        if (l.toggle_top >= 0 && settings_group_hit(ev, l.toggle_top, 1, BLE_ROW_H) == 0) {
            app_settings_set_ble_turner(!app_settings_ble_turner());
#if KIIKO_S31_SINGLE_READER
            ui_s31_switch_feedback(app_settings_ble_turner());
#endif
            // 明确关掉时把失败计数和原因一起清掉：否则自锁之后用户没有重试的途径。
            // Switching it off explicitly clears the failure count and reason; without this a
            // self-locked stack leaves the user no way to try again.
            if (!app_settings_ble_turner()) ble_pt_reset_failure();
            else ble_pt_reconnect_recent();
            snprintf(s_ble_notice, sizeof(s_ble_notice), "%s",
                     app_settings_ble_turner() ? "已开启，尝试连接上次设备" : "已关闭，蓝牙内存已释放");
            return APP_REDRAW_PAGE;
        }
        if (settings_group_hit(ev, l.scan_entry_top, 1, BLE_ROW_H) == 0) {
            if (!app_settings_ble_turner() || !ble_pt_running()) {
                snprintf(s_ble_notice, sizeof(s_ble_notice), "请先开启蓝牙翻页器"); return APP_REDRAW_PAGE;
            }
            // 进扫描页就开持续扫描，离页时停掉。/ Scan continuously while the page is open.
            ble_pt_scan_start(BLE_PT_SCAN_FOREVER);
            s_ble_saved_scroll = s_ble_scroll;
            s_ble_scroll = 0;
            s_ble_notice[0] = 0;
            s_page = SETTINGS_BLE_SCAN;
            return APP_REDRAW_PAGE;
        }
        if (settings_group_hit(ev, l.reverse_top, 1, BLE_ROW_H) == 0) {
            app_settings_set_ble_reverse(!app_settings_ble_reverse());
#if KIIKO_S31_SINGLE_READER
            ui_s31_switch_feedback(app_settings_ble_reverse());
#endif
            s_settings_control_dirty = settings_switch_dirty(l.reverse_top, BLE_ROW_H);
            return APP_REDRAW_AREA;
        }
        for (int i = 0; i < 2; ++i) {
            const EpdRect btn = ble_button_rect(l.learn_top[i]);
            // 命中判定必须同时比 x：按钮的纵向范围几乎覆盖整行，只比 y 会让整行都算按钮。
            // The hit test needs the horizontal test too: the button's vertical span covers almost
            // the whole row, so comparing y alone makes the entire row count as the button.
            if (ev->x0 >= btn.x && ev->x0 < btn.x + btn.width && ty >= btn.y && ty < btn.y + btn.height) {
                if (!ble_pt_connected()) {
                    snprintf(s_ble_notice, sizeof(s_ble_notice), "请先连接翻页器再学习按键");
                    return APP_REDRAW_PAGE;
                }
                ble_pt_raw_t stale;
                while (ble_pt_pop_raw(&stale)) {}
                // 把此刻那一帧当基准：点「学习」时用户还没按键，外设发的就是静止帧。有些遥控器
                // 的静止帧带着非零常量，不这样标一下，那串常量会被当成一次按下学进去。
                // Pin the frame present now as the baseline: the user has not pressed yet, so what the
                // remote sends is its resting frame. Some remotes keep non-zero constants there, and
                // without this the constants get learned as if they were a press.
                ble_pt_learn_begin();
                s_ble_feedback[0] = s_ble_notice[0] = 0;
                s_ble_learning = i + 1;
                s_ble_scroll = 0;
                return APP_REDRAW_PAGE;
            }
        }
        // 已配对行：右侧按钮忘记，行本身连接。/ Bonded rows: the button forgets, the row connects.
        for (int i = 0; i < l.bond_rows && i < BLE_PT_MAX_BONDS; ++i) {
            const ble_pt_bond_t *bond = ble_pt_bond((uint8_t)i);
            if (!bond) continue;
            const EpdRect btn = ble_button_rect(l.bond_top[i]);
            if (ev->x0 >= btn.x && ev->x0 < btn.x + btn.width && ty >= btn.y && ty < btn.y + btn.height) {
                if (ble_pt_connected()) ble_pt_disconnect();
                ble_pt_forget(bond->addr);
                snprintf(s_ble_notice, sizeof(s_ble_notice), "已删除该配对");
                return APP_REDRAW_PAGE;
            }
            if (ty >= l.bond_top[i] && ty < l.bond_top[i] + BLE_ROW_H) {
                if (ble_pt_connected() || ble_pt_connecting()) ble_pt_disconnect();
                snprintf(s_ble_notice, sizeof(s_ble_notice),
                         ble_pt_connect(bond->addr) == ESP_OK ? "正在连接…" : "连接失败，请重试");
                return APP_REDRAW_PAGE;
            }
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_BLE_SCAN) {
        const ble_scan_layout_t l = ble_scan_layout();
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        if (y < 160 || y >= settings_viewport_end()) return APP_REDRAW_NONE;
        const int ty = y + s_ble_scroll;
        // 选一台就连，连上后退回二级页。扫描在离页时停。
        // Picking one connects, then returns to level two; scanning stops on the way out.
        for (int i = 0; i < l.device_rows; ++i) {
            const ble_pt_device_t *dev = ble_scan_visible_at(i);
            if (!dev) continue;
            const int top = l.devices_top + i * BLE_ROW_H;
            if (ty < top || ty >= top + BLE_ROW_H) continue;
            ble_pt_scan_stop();
            if (ble_pt_connected() || ble_pt_connecting()) ble_pt_disconnect();
            snprintf(s_ble_notice, sizeof(s_ble_notice),
                     ble_pt_connect(dev->addr) == ESP_OK ? "正在连接…" : "连接失败，请重试");
            s_page = SETTINGS_BLUETOOTH;
            s_ble_scroll = s_ble_saved_scroll;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page != SETTINGS_MAIN) return APP_REDRAW_NONE;
    const settings_group_t *group = &s_settings_groups[s_index_page];
    const int index = settings_group_hit(ev, SETTINGS_MAIN_Y, group->count, SETTINGS_ROW_H);
    if (index < 0) return APP_REDRAW_NONE;
    const settings_item_t *item = &group->items[index];
    const bool had_notice = s_notice[0] != 0;
#if KIIKO_S31_SINGLE_READER
    const bool was_enabled = item->toggle && main_setting_switch(item->id);
#endif
    const app_redraw_t redraw = settings_open_item(ctx, item->id);
#if KIIKO_S31_SINGLE_READER
    if (item->toggle && was_enabled != main_setting_switch(item->id))
        ui_s31_switch_feedback(!was_enabled);
#endif
    if (item->toggle && redraw == APP_REDRAW_PAGE && s_page == SETTINGS_MAIN &&
        !had_notice && !s_notice[0]) {
        s_settings_control_dirty = settings_switch_dirty(SETTINGS_MAIN_Y + index * SETTINGS_ROW_H, SETTINGS_ROW_H);
        return APP_REDRAW_AREA;
    }
    return redraw;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    const bool tap = ev->type == UI_GESTURE_TAP && s_page != SETTINGS_TEXT_EDIT &&
        s_page != SETTINGS_PIN_ENTRY && !ctx->request_app && !ctx->request_return;
    const app_redraw_t redraw = settings_handle_gesture(ctx, ev);
#if !KIIKO_BOARD_METALIO47
    if (tap && (redraw != APP_REDRAW_NONE || ctx->request_app || ctx->request_return) &&
        app_settings_sound_feedback())
        read_pico_buzzer_feedback_play(READ_PICO_BUZZER_BUTTON);
#else
    (void)tap;
#endif
    return redraw;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (app_storage_repair_busy() || s_reset_pending || s_boot_pending || s_pin_pending) return APP_REDRAW_NONE;
    int page, pages;
    if (settings_page_keys(&page, &pages)) {
        if (key != UI_KEY_2) {
            const int next = ui_nav_page_key_step(key, page, pages);
            if (next == page) return APP_REDRAW_NONE;
            return s_page == SETTINGS_SYSTEM_FONT ? settings_picker_page_set(&s_font_page, next, pages) : APP_REDRAW_NONE;
        }
        // Reuse the secondary page's back action, including dismissing any open confirmation.
        key = UI_KEY_3;
    }
    if (key != 1 && (s_config_confirm || s_reset_confirm)) {
        s_config_confirm = s_reset_confirm = false;
        s_notice[0] = 0;
        return APP_REDRAW_PAGE;
    }
    s_config_confirm = false;
    if (s_page == SETTINGS_STORAGE_REPAIR) { app_storage_repair_cancel(); s_storage_rebuild_question=false; }
    settings_drag_reset();
    s_reset_confirm=s_reset_pending=false;
    if(s_font_sync_confirm) {
        s_font_sync_confirm=false;s_notice[0]=0;
        if(key!=1)return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_PIN_ENTRY) { pin_setup_close(); s_page = SETTINGS_LOCK_PIN; return APP_REDRAW_PAGE; }
    if (s_page == SETTINGS_UPGRADE) {
        if (s_local_pending || s_upgrade_restart) return APP_REDRAW_NONE;
        s_upgrade_job = UPGRADE_JOB_NONE;
        s_upgrade_offer_pending = false;
        if (s_upgrade_confirm && key != 1) {
            s_upgrade_confirm = false;
            return APP_REDRAW_PAGE;
        }
        pico_online_cancel_join();
        s_upgrade_confirm = false;
    }
    if (s_page == SETTINGS_BLE_SCAN) {
        ble_pt_scan_stop();
        if (key != 1) { s_page = SETTINGS_BLUETOOTH; s_ble_scroll = s_ble_saved_scroll; return APP_REDRAW_PAGE; }
    }
    if (s_page == SETTINGS_DEVICE_SYNC) devsync_leave();
    if (key == 1) { ui_nav_request(ctx, 0); return APP_REDRAW_NONE; }
    if (s_page == SETTINGS_DC_BALANCE || s_page == SETTINGS_STORAGE_REPAIR) {
        s_dc_recover_pending=false; s_notice[0]=0; s_page=SETTINGS_SYSTEM_REPAIR; return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_SYSTEM_REPAIR) { s_panel_repair_pending=s_dc_recover_pending=false; s_notice[0]=0; }
    if(s_page==SETTINGS_SHELF_STYLE&&s_shelf_style_from_manage)return shelf_style_finish(ctx);
    if (s_page == SETTINGS_LOCK_STYLE_FULLSCREEN) { s_page = SETTINGS_LOCK_STYLE; return APP_REDRAW_PAGE; }
    if (s_page == SETTINGS_AVATAR) { s_page = SETTINGS_PROFILE; return APP_REDRAW_PAGE; }
    if (s_page == SETTINGS_TEXT_EDIT) {
        ui_keyboard_end();
        if (s_editor_collage) { s_editor_collage = false; s_page = SETTINGS_LOCK_STYLE; lock_style_refresh(); }
        else s_page = s_editor_signature ? SETTINGS_MAIN : SETTINGS_PROFILE;
        return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_PROFILE) { s_page = SETTINGS_MAIN; (void)read_pico_transfer_get_saved_wifi(s_main_wifi,&s_main_wifi_saved); return APP_REDRAW_PAGE; }
    if (s_page == SETTINGS_TIME_EDIT) { s_page = SETTINGS_TIME; return APP_REDRAW_PAGE; }
    if (s_page == SETTINGS_SYSTEM_SIZE || s_page == SETTINGS_PIN_GRACE) {
        s_notice[0] = 0;
        s_page = s_page == SETTINGS_SYSTEM_SIZE ? SETTINGS_SYSTEM_FONT : SETTINGS_LOCK_PIN;
        return APP_REDRAW_PAGE;
    }
    if (s_page != SETTINGS_MAIN) { s_page = SETTINGS_MAIN; (void)read_pico_transfer_get_saved_wifi(s_main_wifi,&s_main_wifi_saved); return APP_REDRAW_PAGE; }
    ui_nav_request(ctx, 0);
    return APP_REDRAW_NONE;
}
static void settings_exit(app_ctx_t *ctx) {
    app_storage_repair_cancel(); s_storage_rebuild_question=false;
    s_panel_repair_pending=s_dc_recover_pending=false;
    s_shelf_style_from_manage=false;s_shelf_style_requested=false;
    settings_drag_reset();
    s_reset_confirm=s_reset_pending=false;
    lock_style_release();
    s_font_sync_confirm=false;s_font_sync_path[0]=0;
    pin_setup_close();
    devsync_leave();
    s_upgrade_job = UPGRADE_JOB_NONE;
    (void)ctx; ui_keyboard_end(); pico_online_cancel_join(); ble_pt_scan_stop(); s_ble_learning = 0;
}
static void on_before_lock(app_ctx_t *ctx) {
    app_storage_repair_cancel(); s_storage_rebuild_question=false;
    s_panel_repair_pending=s_dc_recover_pending=false;
    settings_drag_reset();
    s_reset_confirm=s_reset_pending=false;
    s_config_confirm = false;
    s_font_sync_confirm=false;s_font_sync_path[0]=0;
    if (s_page == SETTINGS_PIN_ENTRY) { pin_setup_close(); s_page = SETTINGS_LOCK_PIN; }
    devsync_leave();
    s_upgrade_job = UPGRADE_JOB_NONE;
    (void)ctx; pico_online_cancel_join(); ble_pt_scan_stop(); s_ble_learning = 0;
    (void)ble_pt_stop(2000);
}
static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }
static void settings_media_lost(app_ctx_t *ctx) {
    settings_drag_reset();
    lock_style_release();
    if (s_page == SETTINGS_LOCK_STYLE_FULLSCREEN) s_page = SETTINGS_LOCK_STYLE;
    if (s_page == SETTINGS_LOCK_STYLE) lock_style_refresh();
    (void)ctx;
}
static void settings_media_ready(app_ctx_t *ctx) { settings_drag_reset(); (void)ctx; }
static bool main_page_visible(app_ctx_t *ctx) { (void)ctx; return s_page == SETTINGS_MAIN; }
static bool settings_navigation_enabled(app_ctx_t *ctx) {
    (void)ctx;
    return !app_storage_repair_busy() && !s_reset_pending && !s_local_pending && !s_upgrade_restart && !s_pin_pending && !s_boot_pending;
}
static void settings_present_frame(app_ctx_t *ctx, bool group_only) {
    if (group_only) {
        const EpdRect pager = settings_index_pager();
#if KIIKO_S31_SINGLE_READER
        const int top = 152;
        const EpdRect body = {0, top, UI_LOCK_WIDTH, pager.y - top};
        const enum EpdDrawError result = update_display_settings_surface(ctx->hl, body);
        guard_draw_result(ctx->hl, result);
        // 数字走书架同款差分；三个按钮底色始终是同一组像素。
        // Use the shelf's differential scan for the numbers, holding the three button backgrounds.
        if (result == EPD_DRAW_SUCCESS)
            guard_draw_result(ctx->hl, update_display_ui_surface(ctx->hl, pager));
#else
        const EpdRect body_and_pager = {0, 0, UI_LOCK_WIDTH, pager.y + pager.height};
        guard_draw_result(ctx->hl, update_display_ui_surface(ctx->hl, body_and_pager));
#endif
    } else {
        // View changes can replace the pager and the navigation style. Their changed pixels
        // settle in the same pass as the content, without reconditioning the footer background.
        const EpdRect frame = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
#if KIIKO_S31_SINGLE_READER
        guard_draw_result(ctx->hl, update_display_settings_surface(ctx->hl, frame));
#else
        guard_draw_result(ctx->hl, update_display_ui_surface(ctx->hl, frame));
#endif
    }
}

static bool settings_present(app_ctx_t *ctx, app_redraw_t redraw) {
    static bool keyboard_seen, confirm_seen;
    static int page_seen = -1, group_seen = -1;
    if (s_settings_control_dirty.width) {
        const EpdRect dirty = s_settings_control_dirty;
        s_settings_control_dirty = (EpdRect){0};
        if (redraw == APP_REDRAW_AREA && !ctx->request_app) {
            display_main_transition_cancel();
            render(ctx, ctx->fb);
#if KIIKO_S31_SINGLE_READER
            const enum EpdDrawError error = update_display_ui_surface(ctx->hl, dirty);
            guard_draw_result(ctx->hl, error);
            if (error == EPD_DRAW_SUCCESS)
                guard_draw_result(ctx->hl, update_display_ui_surface(ctx->hl, ui_nav_status_area()));
#else
            EpdRect regions[1 + UI_STATUS_REGION_COUNT] = {dirty};
            ui_nav_status_regions(regions + 1);
            guard_draw_result(ctx->hl, update_display_ui_rects(ctx->hl, regions, 1 + UI_STATUS_REGION_COUNT, false));
#endif
            return true;
        }
    }
    if ((redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL) && !ctx->request_app) {
        const bool keyboard = s_page == SETTINGS_TEXT_EDIT;
        const bool confirm = (s_page == SETTINGS_UPGRADE && s_upgrade_confirm) ||
            (s_page == SETTINGS_CONFIG && s_config_confirm) ||
            (s_page == SETTINGS_FACTORY_RESET && s_reset_confirm);
        const bool confirm_changed = confirm != confirm_seen;
        const bool animate_keyboard = keyboard != keyboard_seen;
        const bool page_changed = page_seen >= 0 && page_seen != (int)s_page;
        const bool group_changed = s_page == SETTINGS_MAIN && group_seen != (int)s_index_page;
        if (group_changed) group_seen = s_index_page;
        page_seen = s_page;
        keyboard_seen = keyboard;
        confirm_seen = confirm;
        if (redraw == APP_REDRAW_PAGE && display_main_root_switch_active()) {
#if KIIKO_S31_SINGLE_READER
            const int bottom = SETTINGS_MAIN_Y + s_settings_groups[s_index_page].count * SETTINGS_ROW_H;
            const EpdRect modules = {0, SETTINGS_MAIN_Y, UI_LOCK_WIDTH, bottom - SETTINGS_MAIN_Y};
            display_main_transition_gray_bands(&modules, 1);
#endif
            settings_drag_reset();
            return false;
        }
        if (redraw == APP_REDRAW_PAGE && (page_changed || (s_page == SETTINGS_MAIN && !animate_keyboard))) {
            settings_drag_reset();
            display_main_transition_cancel();
            render(ctx, ctx->fb);
            settings_present_frame(ctx, !page_changed && group_changed);
            return true;
        }
        if (redraw == APP_REDRAW_PAGE && confirm_changed && !s_reset_pending && !s_local_pending && confirm) {
            EpdRect panel;
            switch (s_page) {
            case SETTINGS_FACTORY_RESET: panel = (EpdRect){36, 631, 612, 307}; break;
            case SETTINGS_CONFIG: panel = (EpdRect){36, SETTINGS_GROUP_Y + SETTINGS_ROW_H, 612, 218}; break;
            default: panel = (EpdRect){36, 326, 612, 664}; break;
            }
            display_main_transition_cancel();
            render(ctx, ctx->fb);
            EpdRect areas[1 + UI_STATUS_REGION_COUNT] = {panel};
            ui_nav_status_regions(areas + 1);
            guard_draw_result(ctx->hl, update_display_ui_rects(ctx->hl, areas, 1 + UI_STATUS_REGION_COUNT, false));
            return true;
        }
        if (animate_keyboard && redraw == APP_REDRAW_PAGE) {
            display_main_transition_cancel();
            render(ctx, ctx->fb);
            const EpdRect area = {0, UI_SYSTEM_KEYBOARD_TOP, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_SYSTEM_KEYBOARD_TOP};
            guard_draw_result(ctx->hl, update_display_main_turn(ctx->hl, area,
                keyboard ? E0470_TURN_BTT : E0470_TURN_TTB));
            return true;
        }
    }
    if(redraw==APP_REDRAW_FULL||redraw==APP_REDRAW_PAGE)settings_drag_reset();

    if(redraw==APP_REDRAW_AREA) {
        if(s_scroll_present_pending)settings_drag_quick(ctx);
        if(settings_drag_present(ctx))return true;
    }
    if (s_page == SETTINGS_PIN_ENTRY && (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL)) {
        display_main_transition_cancel(); render(ctx, ctx->fb);
        guard_draw_result(ctx->hl, update_display_ui_surface(
            ctx->hl, (EpdRect){0,0,UI_LOCK_WIDTH,UI_NAV_REFRESH_END}));
        return true;
    }
    if (redraw == APP_REDRAW_AREA && s_page == SETTINGS_TEXT_EDIT &&
        ui_keyboard_update_pending(&s_input_update)) {
        ui_keyboard_present(ctx->hl, &s_input_update);
        return true;
    }
    if (redraw == APP_REDRAW_AREA && s_scroll_present_pending &&
        (s_page == SETTINGS_MAIN || s_page == SETTINGS_BLUETOOTH || s_page == SETTINGS_BLE_SCAN ||
         s_page == SETTINGS_SHELF_STYLE || s_page == SETTINGS_SYSTEM_FONT ||
         s_page == SETTINGS_AVATAR)) {
        s_scroll_present_pending = false;
        render(ctx, ctx->fb);
        const int top = s_page == SETTINGS_SYSTEM_FONT ? system_font_layout().font_title :
            s_page == SETTINGS_MAIN ? 160 : s_page == SETTINGS_SHELF_STYLE ? 242 : 190;
        display_main_transition_cancel();
        if (s_page == SETTINGS_SYSTEM_FONT) {
            const EpdRect frame = {0, top, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - top};
            guard_draw_result(ctx->hl, update_display_ui_surface(ctx->hl, frame));
        } else if (s_page != SETTINGS_SHELF_STYLE && ctx->touch && ctx->touch->touched) {
            // 内存不足时仍只跟手刷新变化像素。
            // Keep the low-memory drag fallback differential.
            const EpdRect area = {0, top, UI_LOCK_WIDTH, settings_content_end() - top};
            const EpdWaveform *wave = display_settings_scroll_waveform();
            guard_draw_result(ctx->hl, update_display_area_diff_with(ctx->hl, wave, MODE_GL16, area));
        } else {
            settings_scroll_settle(ctx, top);
        }
        return true;
    }
    if (s_page != SETTINGS_UPGRADE) return false;
    if (redraw == APP_REDRAW_PAGE) {
        display_main_transition_cancel();
        render(ctx, ctx->fb);
        guard_draw_result(ctx->hl, update_display_ui_surface(
            ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}));
        return true;
    }
    if (redraw == APP_REDRAW_AREA) {
        guard_draw_result(ctx->hl, update_display_area_diff_with(ctx->hl, &E0470_FOLLOW_WAVEFORM,
                          MODE_DU, upgrade_progress_area()));
        return true;
    }
    return false;
}

const app_desc_t app_device_settings = {
    .binary_ui = false,
    .title = "设置 Settings", .detail = "显示、连接与设备", .enter_full = false,
    .owns_keys = true, .menu_handle_enabled = no_menu_handle,
    .main_page_visible = main_page_visible,
#if KIIKO_S31_SINGLE_READER
    .white_child_transition = true,
#endif
    .persistent_navigation=true,.navigation_visible=main_page_visible,.navigation_enabled=settings_navigation_enabled,
    .on_enter = on_enter, .on_exit = settings_exit, .on_before_lock = on_before_lock, .render = render, .on_tick = on_tick, .on_gesture = on_gesture, .on_key = on_key,
    .present = settings_present, .on_media_lost=settings_media_lost, .on_media_ready=settings_media_ready,
};
