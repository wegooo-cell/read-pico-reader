/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * S31用户最新修订：系统内容黑白、根页底栏保留灰底；根页遵循水波纹模式，子页只侧滑返回沿LTR动画。
 * Latest S31 revision: BW system content retains gray root navigation; roots honor water mode and children animate LTR only on edge return.
 * 事件循环。只做和页面无关的事：读触摸并去抖、三个实体键与菜单把手的路由、切页
 * 时调 on_exit/on_enter、按回调返回值决定怎么刷屏、电源键锁屏、SD 卡上的字体延迟
 * 加载。页面自己的状态和刷新节奏都在 main/apps/ 各自的文件里。
 *
 * Event loop for page-agnostic work: touch debounce, the three keys and
 * the menu handle, on_exit/on_enter, present, lock, delayed SD font load.
 * Page state and refresh cadence stay in main/apps/; gesture recognition is shared.
 *
 * 冻结（用户2026-10-16修订）：四个主页面左右键循环切换，中键长按全刷；书架中键短按切换左右键的分页控制。
 * 主页面中键短按延后到抬手，长按不执行短按；离开主页面立即取消按住状态。
 * 阅读和子页面沿用自己的映射与手势，把手按下即触发。
 * Frozen (user revision 2026-10-16): main roots cycle via side keys; middle hold refreshes fully, and a shelf middle tap toggles paging control.
 * Defer the root middle tap until release, suppress it after a hold, and cancel held input on root exit.
 * Reader/subpages retain their mappings and gestures; the menu handle still fires on contact.
 * 用户修订：四个主页面底栏作为统一导航路由在按下时报点即响应，模态和阅读手势保持原归属。
 * User revision: root-tab routing commits on initial contact; modal controls and reader gestures retain their owners.
 * 用户修订：系统页面切换使用 GL16，不再每次 GC16 全刷；锁屏、手动强刷和周期清残影仍可全刷。
 * User revision: system page changes use GL16 instead of GC16; lock, manual refresh and periodic ghost cleanup may still use full refresh.
 * 用户修订：设置可选普通/快刷/水波纹，默认普通；普通保留原灰阶路线，快刷采用确认的黑白主页面和亚克力灰阶。用户反馈残影和黑带后，书架退出只同向擦白，主页水波纹改白底/24窄带且端点单向推动，中灰保留校准序列；五行横条局部移动、图标固定，没有异步补刷。
 * User revision: settings offer ordinary/fast/water, default ordinary. Ordinary retains the original gray path; fast uses approved monochrome main screens and gray acrylic. Following reported ghosts and dark bands, shelf exit whitens directionally; main water uses white backgrounds, 24 narrow bands and directional endpoints, retaining calibrated midgrays. Move the five-row marker locally, retain icons, and schedule no asynchronous completion.
 * 用户修订：普通模式也固定主页面底栏，仅局部移动横条；快刷亚克力采用规则一像素棋盘格，与已缓存封面一起输出。普通及水波纹保留灰阶，首次进入及解锁仍完整绘制底栏。
 * User revision: ordinary main screens also retain navigation and move only its marker locally; fast acrylic uses a regular one-pixel checkerboard in the same output as cached covers. Ordinary/water retain grays; initial entry and unlock still draw complete navigation.
 * 冻结：返回消费最近切页来源，恢复原页及菜单位置，不跳固定首页。
 * Frozen: Return consumes the latest page origin, restoring its page and menu position.
 * 用户采用顶部快捷层：仅顶部32px起手下滑72px才接管，覆盖时冻结页内输入/轮询，WiFi直接连接最近保存网络/再次断开，蓝牙开启并异步连接最近成功的翻页器，全刷和锁屏复用原路径。用户要求三个模式均真实灰阶并加深轮廓；关闭还原顶部底图并局部整理，不修改底栏。
 * User adopts the top quick layer: capture only a 72px downward swipe starting within the top 32px; suspend page input/ticks while covered. WiFi connects saved credentials or disconnects on the next tap; Bluetooth enables and queues a connection to the most recently successful turner. Reuse full refresh and lock. Per the user, all modes retain grays with clearer outlines. Closing restores the bounded top underlay and locally settles it, retaining navigation.
 * 用户修订：快捷层只在展开/收起重绘顶部；圆键按下立即局部DU反馈，状态变化不重排底页或生成玻璃。
 * User revision: only opening/closing repaints the top; key presses receive immediate local DU feedback without underlay re-layout or glass regeneration.
 * 用户2026-10-19修订：下拉菜单锁屏前先收起并还原底页；点全刷自动收起，仅对还原后的页面全刷。
 * User revision 2026-10-19: dismiss and restore the underlay before locking; full refresh dismisses the layer and refreshes only the restored page.
 * 用户点击反馈：底栏及圆形返回键按下局部放大，释放复位；只暂存一个小控件，切页、全刷及锁屏丢弃缓存，不回放旧画面。
 * User click feedback: locally enlarge navigation/round backs on press and restore on release. Retain one small control only; navigation, full refresh and lock discard it without replaying old frames.
 * 用户修订：确认主动锁屏后，拼贴样式先给局部圆锁反馈，再保存/等待阅读预渲染；自动休眠和直接关机/重启不加此反馈。
 * User revision: acknowledge accepted manual collage locks before saves/reader joins; omit the badge for automatic sleep and direct shutdown/restart.
 * 用户2026-10-21修订：二级页常驻灰底栏，内容区右滑直接使用阅读翻页识别结果，不限左边缘及额外角度；键盘保留自己的手势，返回仍复用清理及本板一次LTR水波纹。
 * User revision2026-10-21: children retain gray navigation; content right-swipes reuse reading recognition without left-edge or extra angle restrictions. Keyboards keep their gestures; back reuses cleanup and one board-local LTR ripple.
 */

#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "app_loop.h"
#include "storage_repair.h"
#include "auto_lock.h"
#include "crash_note.h"

#include <string.h>

#include "app_registry.h"
#include "app_content_open.h"
#include "book_progress.h"
#include "boot_state.h"
#include "ble_page_turner.h"
#include "ota_online.h"
#include "continuous_du.h"
#include "display.h"
#include "display_main_waveform.h"
#include "ui_nav.h"
#include "ui_nav_layout.h"
#include "e0470_epaper_waveform.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "read_pico_board.h"
#include "read_pico_crashlog.h"
#include "read_pico_pmu.h"
#include "read_pico_transfer.h"
#include "read_pico_sd.h"
#include "settings.h"
#include "sleep.h"
#include "time_service.h"
#include "ui_avatar.h"
#include "book/book_cover_jobs.h"
#include "book/book_lock_collage.h"
#include "ttf_font.h"
#include "app_font_context.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "setup_state.h"
#include "ui_nav.h"
#include "ui_gesture.h"
#include "../ui/ui_root_raw.h"
#include "ui_power_dialog.h"
#include "ui_boot_progress.h"
#include "ui_quick_menu.h"
#include "ui_click_feedback.h"
#include "ui_keyboard.h"
#include "read_pico_buzzer.h"
#include "usb_storage.h"
#include "local_latency_probe.h"
#include "app_network_idle.inc"

bool app_home_weather_busy(void);
void app_home_weather_poll(int64_t now, const app_desc_t *current, bool allow_start);
void app_home_prepare_shelf_return(void);

#define TAG "app_loop"

// 触摸芯片报点率远高于屏幕，主循环空转一轮只等这么久。
// Touch reports far faster than the panel; idle this long per loop.
#define LOOP_TICK_MS 2
// SD 卡插上或者刚挂好时，隔一会儿再试一次存在设置里的字体。
// Retry the saved SD font shortly after a card appears or mounts.
#define FONT_RETRY_INTERVAL_MS 750
#define MEDIA_POLL_INTERVAL_MS 500

static int64_t s_lock_ignore_until_ms;
extern const app_desc_t app_transfer;
extern const app_desc_t app_book;
extern const app_desc_t app_device_settings;
extern const app_desc_t app_files;
extern const app_desc_t app_cloud_sync;

static const app_desc_t* s_presented_main;
static const app_desc_t* s_presented_root;
static ui_quick_menu_t s_quick;
static unsigned s_quick_status;
static int s_quick_pressed=-1;
static void quick_reset(void) {
    ui_quick_menu_reset(&s_quick);
    ui_quick_menu_end();
    s_quick_pressed=-1;
}
static bool s_nav_contact_down,s_nav_polled;
// 锁屏占用整屏后旧主页面底栏不再是物理基准；解锁第一帧必须完整绘制。
// A lock screen replaces the old navigation baseline; the first unlocked frame must render complete navigation.
static void main_lock_boundary(void) {
    (void)ble_pt_take_standby();
    ui_click_feedback_reset();
    quick_reset();
    s_presented_main = NULL;
    s_presented_root = NULL;
    display_main_transition_cancel();
}

static unsigned quick_status(void) {
    read_pico_transfer_status_t status;
    read_pico_transfer_get_status(&status);
    bool wifi = status.wifi_enabled;
    return (wifi ? 1u : 0u) | (app_settings_ble_turner() ? 2u : 0u) |
           (app_settings_night_mode() ? 8u : 0u);
}
static int64_t s_quick_minute = -1;

// 同步输出完再接收下一条触摸，不安排旧层回放；错误时关闭层并可靠全刷当前页。
// Complete presentation before accepting another contact, with no stale replay; close and full-refresh the current page on error.
static void quick_present(app_ctx_t *ctx, const app_desc_t *current, bool full) {
    const int64_t started=esp_timer_get_time();
    ui_click_feedback_begin(ctx->fb);
    display_main_transition_cancel();
    unsigned status=quick_status();
    EpdRect layer = ui_quick_menu_rect();
    bool restored = true;
    if(full&&s_quick.open){
        // 复用合成帧，只还原按压键；不重排底页或重算玻璃。/ Reuse the composed frame, restoring pressed keys without re-rendering or reblurring.
        static const unsigned bits[]={1u,2u,0u,8u};
        for(int i=0;i<4;++i){
            bool active=(status&bits[i])!=0,was_active=(s_quick_status&bits[i])!=0;
            if(i==s_quick_pressed||active!=was_active){
                EpdRect dirty;(void)ui_quick_menu_draw_button(ctx->fb,i,active,false,&dirty);
            }
        }
        if((status^s_quick_status)&3u)ui_quick_menu_draw_status(ctx->fb);
    }else{
        if (s_quick.open) {
            const bool reading = current == &app_book && app_book_reader_body_visible();
            char chapter[128], page[48];
            if (reading) app_book_quick_status(chapter, sizeof(chapter), page, sizeof(page));
            ui_quick_menu_draw(ctx->fb, status & 1u, status & 2u,
                               reading ? chapter : NULL, reading ? page : NULL);
            layer = ui_quick_menu_rect();
        } else {
            restored=ui_quick_menu_restore(ctx->fb);ui_quick_menu_end();
            if(!restored&&current->render)current->render(ctx,ctx->fb);
        }
    }
    s_quick_status=status;s_quick_pressed=-1;
    s_quick_minute = ui_nav_clock_minute();
    const int64_t composed=esp_timer_get_time();
    (void)started;(void)composed;
    enum EpdDrawError error = full || !restored ? update_display_full(ctx->hl) :
        update_display_main_turn(ctx->hl, layer, s_quick.open ? E0470_TURN_TTB : E0470_TURN_BTT);
    guard_draw_result(ctx->hl,error);
    ESP_LOGI(TAG,"quick %s compose=%lldms display=%lldms",
        s_quick.open?"open":"close",(long long)((composed-started)/1000),
        (long long)((esp_timer_get_time()-composed)/1000));
    if(error!=EPD_DRAW_SUCCESS){quick_reset();app_present(ctx,current,APP_REDRAW_FULL);}
}

// 先收起菜单并恢复底页，再执行全刷或锁屏；保留底图直到还原完成。
// Dismiss before refresh/lock; retain the underlay until restoration finishes.
static void quick_dismiss(app_ctx_t *ctx,const app_desc_t *current,bool full) {
    ui_quick_menu_reset(&s_quick);
    quick_present(ctx,current,full);
}

#ifdef KIIKO_LOCAL_LATENCY
static void local_probe_quick(app_ctx_t *ctx,const app_desc_t *current,bool open) {
    const int64_t start=esp_timer_get_time();
    if(current->render&&!current->holds_pmu&&!usb_storage_active()&&!pico_online_busy()&&s_quick.open!=open) {
        if(open){ui_quick_menu_reset(&s_quick);s_quick.open=true;quick_present(ctx,current,false);}
        else quick_dismiss(ctx,current,false);
    }
    ESP_LOGI("latency","QUICK open=%d us=%lld",s_quick.open,(long long)(esp_timer_get_time()-start));
}
#endif

// 圆键与底板之间包含灰阶像素，局部使用 GL16 保持黑白端点和抗锯齿边缘。
// Use local GL16 for the keys' black/white endpoints and their grayscale edges.
static void quick_buttons_present(app_ctx_t *ctx,const app_desc_t *current) {
    if(!s_quick.open)return;
    unsigned status=quick_status();
    int pressed=ui_quick_menu_pressed(&s_quick);
    EpdRect dirty[4 + UI_STATUS_REGION_COUNT];
    unsigned count = 0;
    for(int i=0;i<4;++i){
        bool active=(status&(1u<<i))!=0;
        bool was_active=(s_quick_status&(1u<<i))!=0;
        if(active==was_active&&(pressed==i)==(s_quick_pressed==i))continue;
        if (ui_quick_menu_draw_button(ctx->fb, i, active, pressed == i, &dirty[count])) ++count;
    }
    const int64_t minute = ui_nav_clock_minute();
    if (minute != s_quick_minute || ((status ^ s_quick_status) & 3u) ||
        ui_nav_status_power_changed(ctx->fb)) {
        ui_quick_menu_draw_status(ctx->fb);
        ui_nav_status_regions(dirty + count);
        count += UI_STATUS_REGION_COUNT;
    }
    if (count) {
        const enum EpdDrawError error = update_display_ui_rects(ctx->hl, dirty, count, false);
        guard_draw_result(ctx->hl, error);
        if (error != EPD_DRAW_SUCCESS) {
            quick_reset();app_present(ctx,current,APP_REDRAW_FULL);return;
        }
    }
    s_quick_minute = minute;
    s_quick_status=status;s_quick_pressed=pressed;
}

static void quick_toggle_wifi(void) {
    read_pico_transfer_status_t status;
    read_pico_transfer_get_status(&status);
    if (status.wifi_enabled) {
        // 上传期间拒绝断开，复用存储任务已有的原子准入保护。
        // Refuse disconnecting during upload using the storage owner's atomic admission guard.
        (void)read_pico_transfer_try_stop_if_idle();
    } else {
        char ssid[33] = {0}; bool configured = false;
        if (read_pico_transfer_get_saved_wifi(ssid, &configured) == ESP_OK && configured) {
            // 先释放蓝牙占用，再用既有异步连接/重试流程；不新开上传服务器或改写凭据。
            // Release Bluetooth resources first, then reuse connection/retry handling without starting uploads or rewriting credentials.
            ble_pt_sync(false);
            const read_pico_transfer_cfg_t cfg = {.mode = READ_PICO_TRANSFER_MODE_STA, .network_only = true};
            (void)read_pico_transfer_start(&cfg);
        }
    }
}
static bool main_page_ready(app_ctx_t* ctx, const app_desc_t* app);
static bool navigation_page_ready(app_ctx_t* ctx,const app_desc_t* app) {
    if(app->navigation_visible&&!app->navigation_visible(ctx))return false;
    return app->persistent_navigation || main_page_ready(ctx,app);
}
static bool navigation_input_ready(app_ctx_t* ctx,const app_desc_t* app) {
    return !ui_keyboard_visible() && navigation_page_ready(ctx,app) && (!app->navigation_enabled || app->navigation_enabled(ctx));
}

static void main_present_finished(app_ctx_t* ctx, const app_desc_t* app, app_redraw_t redraw) {
    if(redraw!=APP_REDRAW_NONE)s_presented_root=main_page_ready(ctx,app)?app:NULL;
    if (redraw == APP_REDRAW_DONE || !navigation_page_ready(ctx, app)) s_presented_main = NULL;
    else if (redraw != APP_REDRAW_NONE) s_presented_main = app;
    display_main_transition_disarm();
}

static int64_t refresh_idle_status(app_ctx_t *ctx, bool track_clock, int64_t shown_minute) {
    const int64_t minute = track_clock ? ui_nav_clock_minute() : shown_minute;
    const bool minute_changed = minute != shown_minute;
    if (!ui_nav_refresh_status(ctx->fb, minute_changed)) return shown_minute;

    EpdRect areas[UI_STATUS_REGION_COUNT];
    ui_nav_status_regions(areas);
    const enum EpdDrawError result = update_display_ui_rects(ctx->hl, areas, UI_STATUS_REGION_COUNT, false);
    guard_draw_result(ctx->hl, result);
    return result == EPD_DRAW_SUCCESS ? minute : shown_minute;
}

void app_lock_ignore_for(int64_t ms) {
    s_lock_ignore_until_ms = esp_timer_get_time() / 1000 + ms;
}

// 网络恢复可能阻塞；收齐期间的旧按键后，再开始原保护窗口和空闲计时。
// Network restoration may block. Drain queued keys before restarting the existing guard and idle clocks.
static void finish_lock_resume(app_ctx_t *ctx, int64_t *last_input_ms) {
    (void)ble_pt_take_standby();
    read_pico_transfer_resume_after_sleep();
    read_pico_pmu_drain_events();
    ctx->now_ms = esp_timer_get_time() / 1000;
    *last_input_ms = ctx->now_ms;
    s_lock_ignore_until_ms = ctx->now_ms + APP_LOCK_IGNORE_BOOT_MS;
}

// 引导出口只接受已经持久化的完成/跳过，子页返回仍由引导拥有。
// Setup owns child returns and accepts global exits only after persisted Finish/Skip.
static void setup_navigation_guard(app_ctx_t *ctx,const app_desc_t *current){
    if(!current->setup_flow)return;
    ctx->request_return=false;ctx->request_menu=false;
    if(ctx->request_app&&!ctx->request_app->setup_flow&&app_setup_pending())ctx->request_app=NULL;
}
static bool s_power_dismiss_ripple;

static void app_present_impl(app_ctx_t* ctx, const app_desc_t* app, app_redraw_t redraw) {
    // 设置子页自行提交普通灰阶，文件根页/目录沿用主页擦白。
    // Settings owns its ordinary child presentation; file roots and directories share white maintenance.
    const bool child_transition=redraw==APP_REDRAW_PAGE && s_presented_main==app &&
        (s_presented_root==app)!=main_page_ready(ctx,app);
    if (child_transition && !app->white_child_transition && app != &app_device_settings)
        redraw = APP_REDRAW_FULL;
#ifdef KIIKO_LOCAL_LATENCY
    const int64_t probe_start=esp_timer_get_time();
    extern int64_t local_display_elapsed_us;
    const int64_t probe_display=local_display_elapsed_us;
#define LATENCY_PRESENT_DONE() do { if(redraw==APP_REDRAW_PAGE||redraw==APP_REDRAW_FULL) \
    ESP_LOGI("latency","PRESENT page=%d redraw=%d total_us=%lld display_us=%lld paint_us=%lld", \
    app_index_of(app),redraw,(long long)(esp_timer_get_time()-probe_start), \
    (long long)(local_display_elapsed_us-probe_display), \
    (long long)(esp_timer_get_time()-probe_start-(local_display_elapsed_us-probe_display))); } while(0)
#else
#define LATENCY_PRESENT_DONE() do {} while(0)
#endif
    enum EpdDrawError result = EPD_DRAW_SUCCESS;
    if (s_power_dismiss_ripple) {
        s_power_dismiss_ripple = false;
        ui_click_feedback_reset();
        ui_click_feedback_begin(ctx->fb);
        ui_nav_frame_begin();
        display_main_transition_cancel();
        ui_text_set_system_scale(true);
        if (app->render) app->render(ctx, ctx->fb);
        result = update_display_main_turn(ctx->hl, ui_power_dialog_rect(), E0470_TURN_TTB);
        guard_draw_result(ctx->hl, result);
        main_present_finished(ctx, app, redraw);
        LATENCY_PRESENT_DONE();
        return;
    }
    const bool root_switch = display_main_root_switch_active();
    if (root_switch) ctx->request_back_ripple = false;
    if(ctx->request_back_ripple && (redraw==APP_REDRAW_PAGE || redraw==APP_REDRAW_FULL)) {
        // 返回目标只合成一次，跳过旧控件复位扫描；显式全刷优先，水波纹沿用Pico原有入口。
        // Compose the destination once without an old-control restore scan; explicit full refresh wins, otherwise reuse Pico water.
        ctx->request_back_ripple=false;
        ui_click_feedback_reset();ui_click_feedback_begin(ctx->fb);
        ui_nav_frame_begin();
        display_main_transition_cancel();ui_text_set_system_scale(true);
        if(app->render)app->render(ctx,ctx->fb);
        result=redraw==APP_REDRAW_FULL?update_display_full(ctx->hl):
            update_display_main_turn(ctx->hl,(EpdRect){0,0,epd_rotated_display_width(),
                epd_rotated_display_height()},E0470_TURN_LTR);
        guard_draw_result(ctx->hl,result);main_present_finished(ctx,app,redraw);
        LATENCY_PRESENT_DONE();return;
    }
    if (redraw == APP_REDRAW_PAGE && !root_switch && ui_click_feedback_active() &&
        !ui_click_feedback_nav_pending()) {
        // 切页固定底栏之前先复位真实按压像素，避免把放大的图标当作长期基准。
        // Restore physical pressed pixels before freezing navigation, so an enlarged icon never becomes its baseline.
        EpdRect area;
        if (ui_click_feedback_release(ctx->fb, &area)) {
            display_main_transition_cancel();
            result = update_display_ui_control(ctx->hl, area);
            guard_draw_result(ctx->hl, result);
            if (result != EPD_DRAW_SUCCESS) redraw = APP_REDRAW_FULL;
        }
    }
    if(redraw==APP_REDRAW_FULL || (redraw==APP_REDRAW_PAGE && !navigation_page_ready(ctx,app)))
        ui_click_feedback_reset();
    if (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL) {
        ui_click_feedback_begin(ctx->fb);
        ui_nav_frame_begin();
    }
    ui_text_set_system_scale(true);
    // 后台目录/封面完成及滚动仍属于当前主页面，不能借普通整页出口闪到底栏。
    // Background directory/cover completion and scrolling remain on this main page and must not flash navigation via ordinary page output.
    if (root_switch) {
        if (s_presented_root == &app_book && app == app_home_page())
            app_home_prepare_shelf_return();
        display_main_transition_arm(app, app_index_of(s_presented_root) == 1, true);
    } else if ((redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_AREA) &&
               s_presented_main == app && navigation_page_ready(ctx, app)) {
        display_main_transition_arm(app, false, child_transition && app->white_child_transition);
    }
    if (app->present != NULL && app->present(ctx, redraw)) {
        main_present_finished(ctx, app, redraw);
        LATENCY_PRESENT_DONE();
        return;
    }
    switch (redraw) {
        case APP_REDRAW_NONE:
        case APP_REDRAW_DONE:
            main_present_finished(ctx, app, redraw);
            return;
        case APP_REDRAW_AREA: {
            // 回调已经画好了 fb，这里只负责把它那一块推上屏。
            // The callback already painted fb; push that rectangle only.
            EpdRect area = app->area_hint != NULL
                ? app->area_hint(ctx)
                : ui_content_refresh_area();
            const bool contact = ctx->touch && ctx->touch->touched;
            result = app->binary_ui || contact
                ? update_display_area_with(ctx->hl, &E0470_WAVEFORM, APP_DYNAMIC_REFRESH_MODE, area)
                : update_display_ui_control(ctx->hl, area);
            break;
        }
        case APP_REDRAW_FULL:
            if (app->render != NULL) app->render(ctx, ctx->fb);
            result = APP_PAGE_FORCE_FULL
                ? update_display_full(ctx->hl)
                : update_display_mode(ctx->hl, APP_PAGE_REFRESH_MODE);
            break;
        case APP_REDRAW_PAGE:
        default:
            if (app->render != NULL) app->render(ctx, ctx->fb);
            result = update_display_fast_page(ctx->hl);
            break;
    }
    guard_draw_result(ctx->hl, result);
    main_present_finished(ctx, app, redraw);
    LATENCY_PRESENT_DONE();
#undef LATENCY_PRESENT_DONE
}

// 将系统页策略限制在实际推屏作用域；下拉玻璃、锁屏及阅读不继承它。
// Scope system policy to presentation so quick-menu glass, lock and reader do not inherit it.
void app_present(app_ctx_t* ctx,const app_desc_t* app,app_redraw_t redraw) {
    display_main_switch_t transition = DISPLAY_MAIN_SWITCH_NONE;
    if (redraw == APP_REDRAW_PAGE && s_presented_root && s_presented_root != app && main_page_ready(ctx, app)) {
        transition = s_presented_root == &app_files && app == &app_device_settings
            ? DISPLAY_MAIN_SWITCH_FILES_TO_SETTINGS : DISPLAY_MAIN_SWITCH_ROOT;
    }
    if (transition != DISPLAY_MAIN_SWITCH_NONE && s_presented_main == s_presented_root &&
        !s_quick.open && !s_power_dismiss_ripple &&
        (s_presented_root == &app_device_settings || app == &app_device_settings)) {
        // 中间帧只刷新设置图标。旧页和目标页各由原有流程绘制。
        // The midpoint refresh touches only the Settings icon. Existing page rendering settles the destination.
        const EpdRect area = ui_nav_draw_settings_midpoint(ctx->fb);
        const enum EpdDrawError error = update_display_nav_feedback(ctx->hl, area);
        guard_draw_result(ctx->hl, error);
        if (error != EPD_DRAW_SUCCESS) display_request_full_refresh();
    }
    const display_main_switch_t previous = display_main_root_switch_set(transition);
    app_present_impl(ctx,app,redraw);
    display_main_root_switch_set(previous);
}

// 反馈只推控件附近，失败后重新绘制当前页面；不占用底栏切页许可。
// Push feedback only near its control, repainting the current page on failure without consuming navigation permission.
static void click_present(app_ctx_t *ctx, const app_desc_t *current, EpdRect area) {
    enum EpdDrawError error = ui_click_feedback_active() ? update_display_click_feedback(ctx->hl, area)
                                                         : update_display_ui_control(ctx->hl, area);
    guard_draw_result(ctx->hl, error);
    if (error != EPD_DRAW_SUCCESS) app_present(ctx, current, APP_REDRAW_FULL);
}

// 中断边界先清页面装饰再清识别器。/ Clear decoration before resetting recognition.
static void cancel_gesture_with_redraw(app_ctx_t* ctx, const app_desc_t* app, ui_gesture_t* gesture, bool present) {
    if (gesture->active && app->on_gesture) {
        ui_gesture_event_t event = { .type = UI_GESTURE_CANCEL,
            .x0 = gesture->x0, .y0 = gesture->y0, .x = gesture->x, .y = gesture->y };
        const app_desc_t* requested = ctx->request_app;
        bool menu_requested = ctx->request_menu;
        bool return_requested = ctx->request_return;
        app_redraw_t redraw = app->on_gesture(ctx, &event);
        ctx->request_app = requested;
        ctx->request_menu = menu_requested;
        ctx->request_return = return_requested;
        ui_gesture_reset(gesture);
        if (present) app_present(ctx, app, redraw);
    }
    ui_gesture_reset(gesture);
}

static void cancel_gesture(app_ctx_t* ctx, const app_desc_t* app, ui_gesture_t* gesture) {
    cancel_gesture_with_redraw(ctx, app, gesture, true);
}

static void present_page(app_ctx_t* ctx, const app_desc_t* app,
                         ui_gesture_t* gesture, app_redraw_t redraw) {
    if (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL)
        cancel_gesture(ctx, app, gesture);
    app_present(ctx, app, redraw);
}

// 内容任意横向起点沿用翻页识别；状态栏、底栏和明确接管滑动的控件保留原语义。
// Reuse reading recognition from any horizontal content origin, retaining status/navigation and control-owned gestures.
static bool edge_back_contact(app_ctx_t *ctx,const app_desc_t *app,const ui_gesture_event_t *event) {
    return app->on_key && app->edge_back_enabled && app->edge_back_enabled(ctx) &&
        event->x0 < UI_LOCK_WIDTH && event->y0 >= 76 &&
        event->y0 < (navigation_page_ready(ctx,app)?UI_NAV_TOUCH_TOP:UI_LOCK_HEIGHT) &&
        (!app->back_swipe_area || app->back_swipe_area(ctx,event));
}
static app_redraw_t dispatch_page_gesture(app_ctx_t *ctx, const app_desc_t *app,
                                        const app_desc_t *parent, const ui_gesture_event_t *event) {
    if (!ui_keyboard_visible() && ui_nav_back_hint_contains(event->x0, event->y0)) {
        const bool inside = ui_nav_back_hint_contains(event->x, event->y);
        ui_gesture_event_t back = *event;
        if (ui_nav_back_target(&back.x0, &back.y0)) {
            back.x = back.x0;
            back.y = back.y0;
            if (!inside) back.type = UI_GESTURE_CANCEL;
            return app->on_gesture(ctx, &back);
        }
        return inside && event->type == UI_GESTURE_TAP && app->on_key
            ? app->on_key(ctx, UI_KEY_3) : APP_REDRAW_NONE;
    }
    if (!ui_keyboard_visible() && ui_nav_old_back_contains(event->x0, event->y0)) return APP_REDRAW_NONE;
    const bool transfer_child = (app == &app_transfer || app == &app_cloud_sync) &&
        (parent == &app_files || parent == &app_device_settings);
    if (event->type == UI_GESTURE_SWIPE_R && !transfer_child && edge_back_contact(ctx,app,event)) {
        ui_click_feedback_reset();
        ctx->request_back_ripple = true;
        app_redraw_t redraw=app->on_key(ctx,UI_KEY_1);
        if(redraw!=APP_REDRAW_PAGE && redraw!=APP_REDRAW_FULL && !ctx->request_return && !ctx->request_app)
            ctx->request_back_ripple=false;
        return redraw;
    }
    return app->on_gesture(ctx,event);
}

typedef struct {
    unsigned updates;
    int64_t last_ms;
    EpdRect area;
} menu_feedback_t;

// 菜单反馈只推叶内单行。/ Menu feedback pushes one local row only.
static void menu_feedback(app_ctx_t* ctx, const app_desc_t* current,
                          int leaf, int hit, bool pressed, menu_feedback_t* feedback) {
    EpdRect area;
    int row = hit - leaf * UI_MENU_ITEMS_PER_PAGE;
    if (!ui_menu_row_rect(leaf, row, &area)) return;
    ui_draw_menu_row_pressed(ctx->fb, current, leaf, row, pressed);
    if (feedback->updates == 0) feedback->area = area;
    else {
        int bottom = feedback->area.y + feedback->area.height;
        int next_bottom = area.y + area.height;
        if (area.y < feedback->area.y) feedback->area.y = area.y;
        feedback->area.height = (bottom > next_bottom ? bottom : next_bottom) - feedback->area.y;
    }
    feedback->updates++;
    feedback->last_ms = ctx->now_ms;
    guard_draw_result(ctx->hl, update_display_ui_rects(ctx->hl, &area, 1, true));
    if (feedback->updates >= UI_SETTLE_DU_MAX) {
        guard_draw_result(ctx->hl, update_display_ui_control(ctx->hl, feedback->area));
        feedback->updates = 0;
    }
}

// 切页：先让上一页收尾，再给新页一次 on_enter，最后整页画出来。
// Leave the old page, enter the new one, then present a full page.
static bool main_page_ready(app_ctx_t* ctx, const app_desc_t* app) {
    int index = app_index_of(app);
    return index >= 0 && index < 4 &&
           app->main_page_visible && app->main_page_visible(ctx);
}

// 主页面左右键循环切页；中键短按交给页面，长按统一全刷。阅读及子页继续使用原映射。
// Main roots cycle with side keys, delegate a middle tap, and share middle-hold full refresh. Reader/subpage mappings stay page-owned.
static app_redraw_t main_key_action(app_ctx_t *ctx,const app_desc_t *current,int key,bool held) {
    if(held)return key==UI_KEY_2?APP_REDRAW_FULL:APP_REDRAW_NONE;
    app_redraw_t redraw=APP_REDRAW_NONE;
    if(current->on_main_key && current->on_main_key(ctx,key,&redraw))return redraw;
    int tab=app_index_of(current);
    if(tab>=0 && tab<4 && (key==UI_KEY_1||key==UI_KEY_3))
        ui_nav_request(ctx,(tab+(key==UI_KEY_1?3:1))%4);
    return APP_REDRAW_NONE;
}

static bool page_needs_clean_switch(const app_desc_t *app) {
    const int index = app_index_of(app);
    return index == 2 || index == 3 || app == &app_transfer;
}

static void present_reader_home(app_ctx_t *ctx, const app_desc_t *home) {
    ctx->request_back_ripple = false;
    display_main_transition_cancel();
    ui_click_feedback_reset();
    ui_click_feedback_begin(ctx->fb);
    ui_nav_frame_begin();
    ui_text_set_system_scale(true);
    app_home_prepare_shelf_return();
    home->render(ctx, ctx->fb);
    // 用真实阅读帧直接完成一次 GC16，省去独立擦白。
    // Settle the home frame once with GC16 directly from the actual reader pixels.
    const EpdRect frame = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
    guard_draw_result(ctx->hl, update_display_area_full_with(ctx->hl, &E0470_FULL_WAVEFORM, MODE_GC16, frame));
    main_present_finished(ctx, home, APP_REDRAW_FULL);
}

static void switch_to(
    app_ctx_t* ctx, const app_desc_t** current, const app_desc_t* next
) {
    if (!next || (next==*current && (!next->persistent_navigation || main_page_ready(ctx,next)))) return;
    const bool reader_to_home = *current==&app_book && next==app_home_page() && app_book_reading_active();
#if defined(KIIKO_LOCAL_LATENCY) || KIIKO_BOARD_METALIO47
    const int64_t probe_start=esp_timer_get_time();
    const int probe_from=app_index_of(*current);
#endif
    const bool clean_switch = page_needs_clean_switch(*current) || page_needs_clean_switch(next);
    bool main_source = navigation_page_ready(ctx, *current);
    bool shelf_source = main_source && app_index_of(*current) == 1;
    app_book_shelf_prefetch_cancel();
    app_files_counts_pause();
    if (next == &app_transfer) ui_root_raw_release();
    else ui_root_raw_stop();
    display_main_transition_cancel();
    if ((*current)->on_exit != NULL) (*current)->on_exit(ctx);
#if defined(KIIKO_LOCAL_LATENCY) || KIIKO_BOARD_METALIO47
    const int64_t probe_exit=esp_timer_get_time();
#endif
    *current = next;
    app_font_activate_system();
#if defined(KIIKO_LOCAL_LATENCY) || KIIKO_BOARD_METALIO47
    const int64_t probe_font=esp_timer_get_time();
#endif
    if (next->on_enter != NULL) next->on_enter(ctx);
#if defined(KIIKO_LOCAL_LATENCY) || KIIKO_BOARD_METALIO47
    const int64_t probe_enter=esp_timer_get_time();
#endif
    if (main_source && navigation_page_ready(ctx, next)) {
        display_main_transition_arm(next, shelf_source, true);
        if (clean_switch) display_main_transition_clean_next();
    }
    if (reader_to_home) present_reader_home(ctx, next);
    else app_present(ctx, next, next->enter_full ? APP_REDRAW_FULL : APP_REDRAW_PAGE);
    display_main_transition_disarm();
#ifdef KIIKO_LOCAL_LATENCY
    if(local_probe_contact_start_us){
        ESP_LOGI("latency","CONTACT to=%d total_us=%lld",app_index_of(next),(long long)(esp_timer_get_time()-local_probe_contact_start_us));
        local_probe_contact_start_us=0;
    }
#endif
#if defined(KIIKO_LOCAL_LATENCY) || KIIKO_BOARD_METALIO47
    ESP_LOGI("latency","SWITCH from=%d to=%d mode=%d exit_us=%lld font_us=%lld enter_us=%lld present_us=%lld total_us=%lld",probe_from,app_index_of(next),app_settings_main_refresh_mode(),
        (long long)(probe_exit-probe_start),(long long)(probe_font-probe_exit),(long long)(probe_enter-probe_font),
        (long long)(esp_timer_get_time()-probe_enter),(long long)(esp_timer_get_time()-probe_start));
#endif
    ESP_LOGI(TAG, "page -> %s", next->title);
}

// 菜单页不是 app，单独画。/ The menu is not an app; present it here.
static void present_menu(app_ctx_t* ctx, const app_desc_t* current, int leaf, menu_feedback_t* feedback) {
    s_presented_main = NULL;
    s_presented_root = NULL;
    feedback->updates = 0;
    if (display_take_white_exit()) {
        guard_draw_result(ctx->hl, update_display_white(ctx->hl));
    }
    ui_draw_menu_page(ctx->fb, current, leaf);
    guard_draw_result(ctx->hl, update_display_fast_page(ctx->hl));
}

// 空槽常带着抬起事件或残留坐标，不能进页面看到的快照；抬手后保留最后一次位置。
// Empty slots often carry lift events or stale coords; keep last position on lift.
static void debounce_touch(
    cst836u_touch_t* latest, const cst836u_touch_t* raw, bool released
) {
    if (raw->touched) {
        *latest = *raw;
        for (int i = 0; i < CST836U_MAX_POINTS; i++) {
            if (!latest->points[i].active) {
                memset(&latest->points[i], 0, sizeof(latest->points[i]));
            }
        }
    } else if (released) {
        latest->touched = false;
        latest->count = 0;
        for (int i = 0; i < CST836U_MAX_POINTS; i++) {
            latest->points[i].active = false;
        }
    }
    memcpy(latest->raw, raw->raw, sizeof(raw->raw));
}

static bool try_load_saved_sd_font(bool allow_probe) {
    if (read_pico_sd_space_busy()) return false;
    read_pico_sd_info_t info;
    esp_err_t err = read_pico_sd_get_info(&info);
    if (err == ESP_ERR_NOT_FINISHED) return false;
    if (!info.mounted) {
        if (allow_probe && err == ESP_ERR_INVALID_STATE) read_pico_sd_start_probe();
        return false;
    }
    return app_font_retry_active();
}

static int64_t s_media_recovery_after_ms;
static unsigned s_media_recovery_attempts;
// 页面已释放句柄后才排队恢复；缺卡等待稳定插入，持续故障按1/3/10/30秒退避。
// Queue recovery only after page handles close; wait for insertion and back off persistent faults by 1/3/10/30 seconds.
static void recover_media(app_ctx_t *ctx, const read_pico_sd_info_t *info) {
    if (s_media_recovery_attempts && !info->present) {
        s_media_recovery_after_ms = ctx->now_ms; return;
    }
    if (!read_pico_sd_needs_recovery() || ctx->now_ms < s_media_recovery_after_ms || pico_online_busy()) return;
    read_pico_transfer_status_t transfer = {0};
    read_pico_transfer_get_status(&transfer);
    if (transfer.state == READ_PICO_TRANSFER_UPLOADING) return;
    bool covers_ready = book_cover_jobs_quiesce(0);
    bool avatar_ready = ui_avatar_quiesce(0);
    if (!covers_ready || !avatar_ready) return;
    esp_err_t err = read_pico_sd_start_recovery();
    if (err == ESP_ERR_NOT_FINISHED) return;
    static const unsigned delays[] = {1000,3000,10000,30000};
    unsigned index = s_media_recovery_attempts < 3 ? s_media_recovery_attempts : 3;
    s_media_recovery_after_ms = ctx->now_ms + delays[index];
    if (s_media_recovery_attempts < 4) ++s_media_recovery_attempts;
}
// 先停文件使用者和字体；Pico在后续轮询中等任务释放，再异步重挂。
// Stop page/font consumers first; Pico waits for worker release on later polls before asynchronous remount.
static bool poll_media(app_ctx_t* ctx, const app_desc_t* current,
                       bool* mounted, bool* invalidated) {
    static int64_t progress_sync_at;
    if (usb_storage_active()) {
        s_media_recovery_attempts = 0; s_media_recovery_after_ms = 0;
        progress_sync_at = 0;
        *mounted = false; *invalidated = false; return false;
    }
    read_pico_sd_poll_health();
    read_pico_sd_info_t info = {0};
    esp_err_t err = read_pico_sd_get_info(&info);
    if (err == ESP_ERR_INVALID_STATE && info.present && !*invalidated) {
        esp_err_t probe = read_pico_sd_start_probe();
        if (probe == ESP_ERR_NOT_FINISHED) return false;
    }
    if (err == ESP_ERR_NOT_FINISHED) return false;
    if ((err != ESP_OK || !info.mounted) && app_sleep_media_settling()) return false;
    bool ready = err == ESP_OK && info.mounted;
    const bool space_busy = read_pico_sd_space_busy();
#ifdef ESP_PLATFORM
    static bool restore_checked;static int64_t restore_retry_at;
    if(!ready){restore_checked=false;restore_retry_at=0;}
    if(ready&&!space_busy&&!restore_checked&&ctx->now_ms>=restore_retry_at){
        restore_retry_at=ctx->now_ms+10000;
        esp_err_t recovery=app_settings_restore_recover();
        restore_checked=recovery==ESP_OK||recovery==ESP_ERR_NOT_FOUND;
        if(recovery==ESP_OK){app_settings_init();book_store_notify_changed();}
    }
#endif
    bool lost = *mounted && !ready;
    bool gained = !*mounted && ready;
    *mounted = ready;
    if (ready) *invalidated = false;
    if (ready) { s_media_recovery_attempts = 0; s_media_recovery_after_ms = 0; }
    if (gained || lost) {
        app_files_counts_pause();
        ui_root_raw_release();
        app_book_shelf_prefetch_reset();
        ui_avatar_invalidate(); (void)book_cover_jobs_quiesce(0); book_lock_collage_invalidate();
    }
    if (gained && current->on_media_ready) current->on_media_ready(ctx);
    if (!ready) progress_sync_at = 0;
    else if (!progress_sync_at) progress_sync_at = ctx->now_ms + 1200;
    else if (!space_busy && ctx->now_ms >= progress_sync_at && (!ctx->touch || !ctx->touch->touched) &&
             current != &app_transfer && current != &app_cloud_sync && !pico_online_busy()) {
        progress_sync_at = ctx->now_ms + 5000;
        book_progress_sync_staged();
    }
    if (!lost) {
        if (!ready) recover_media(ctx,&info);
        return false;
    }
    *invalidated = true;
    if (current->on_media_lost) current->on_media_lost(ctx);
    app_font_activate_system();
    return true;
}

// 电源动作先保存当前页面，再定稿一张不带时钟的静态画面；避免关机后留下会误读的冻结时间。
// Save the current page first, then settle a clock-free static frame so shutdown never leaves a misleading frozen time.
// 锁屏前先由页面保存进度，再持久化一次恢复上下文；不在翻页或点击时写入。
// Flush page progress before persisting one lock checkpoint; never write it on page turns or taps.
static bool prepare_lock(app_ctx_t *ctx, const app_desc_t *current, bool feedback) {
    app_book_shelf_prefetch_cancel();
    app_files_counts_pause();
    if (feedback) app_lock_feedback(ctx->hl);
    if (current->on_before_lock) current->on_before_lock(ctx);
    int tab = app_index_of(current);
    pico_resume_t resume = {.tab = tab >= 0 && tab < PICO_BOOT_TAB_COUNT ? (uint8_t)tab : 0};
    bool fullscreen = false;
    if (tab == 1 && app_book_resume_context(resume.path, sizeof(resume.path), &fullscreen)) {
        resume.reader = 1;
        resume.fullscreen = fullscreen;
    }
    const bool position_ready = current != &app_book || app_book_checkpoint_ready();
    const bool checkpoint_ready = pico_boot_save_resume(&resume) == ESP_OK;
    app_lock_set_resume_ready(position_ready && checkpoint_ready);
    return position_ready && checkpoint_ready;
}
static void run_power_action(app_ctx_t *ctx, const app_desc_t *current, bool restart) {
    if (!prepare_lock(ctx, current, false)) {
        ESP_LOGW(TAG, "power-off deferred: current position or resume checkpoint not saved");
        app_present(ctx, current, APP_REDRAW_PAGE);
        return;
    }
    if (restart) {
        (void)ui_loading_centered_show(ctx->hl, app_setup_english() ? "Restarting" : "正在重启");
    } else {
        ui_power_final_draw(ctx->fb, false);
        guard_draw_result(ctx->hl, update_display_full(ctx->hl));
    }
    app_lock_wait_key_idle(800);
    epd_poweroff();
    // 电源动作前清掉恢复记录：重启/关机应从主页冷启动，而不是恢复成锁屏或上次页面。
    // Clear the resume record before the handoff so restart or power-off boots cold to Home
    // instead of resuming the lock screen or the previous page.
    pico_boot_clear_resume();
    if (restart) app_restart_host();
    esp_err_t error = app_enter_host_sleep(APP_SLEEP_DEEP);
    if (error != ESP_OK) ESP_LOGW(TAG, "soft sleep failed: %s", esp_err_to_name(error));
    // 关机交接失败时回到可操作原页；不关闭书籍后再重新自动开书。/ A failed shutdown returns to the operable current page without closing/reopening the book.
    pico_boot_clear_resume();
    app_present(ctx, current, APP_REDRAW_PAGE);
}

bool app_touch_input_pending(app_ctx_t *ctx) {
    if (ctx->request_app || ctx->request_return || ctx->request_menu ||
        (ctx->touch && ctx->touch->touched)) return true;
    cst836u_touch_t touch = {0};
    return ctx->tp && cst836u_read(ctx->tp, &touch) == ESP_OK && touch.touched;
}

static void play_touch_navigation_feedback(app_ctx_t *ctx, int tab) {
    if (app_settings_sound_feedback())
        read_pico_buzzer_feedback_play(READ_PICO_BUZZER_NAVIGATION);
    EpdRect icon;
    const int64_t start = esp_timer_get_time();
    ui_click_feedback_nav_request(tab);
    if (!ui_click_feedback_nav_tick(ctx->fb, start / 1000, &icon)) {
        (void)ui_click_feedback_nav_finish(ctx->fb, &icon);
        return;
    }
    enum EpdDrawError result = update_display_nav_feedback(ctx->hl, icon);
    const int64_t expanded = esp_timer_get_time();
    // 还原单独出一帧，点当前图标和长按时也完成同一段反馈。
    // Present a separate settle frame even on the current tab or a held contact.
    const bool restore = ui_click_feedback_nav_finish(ctx->fb, &icon);
    if (result == EPD_DRAW_SUCCESS && restore)
        result = update_display_nav_feedback(ctx->hl, icon);
    ESP_LOGI(TAG, "nav contact: tab=%d ms=%lld err=%d expand=%lldms", tab,
             (long long)((esp_timer_get_time() - start) / 1000), result,
             (long long)((expanded - start) / 1000));
    if (result != EPD_DRAW_SUCCESS) {
        guard_draw_result(ctx->hl, result);
        if (!(result & EPD_DRAW_EMPTY_LINE_QUEUE)) display_request_full_refresh();
    }
}

bool app_poll_main_navigation(app_ctx_t *ctx) {
    if(!ctx||!ctx->tp||ui_keyboard_visible())return false;
    if(ctx->request_app)return true;
    cst836u_touch_t touch={0};
    if(cst836u_read(ctx->tp,&touch)!=ESP_OK||!touch.touched||touch.count!=1) {
        s_nav_contact_down=s_nav_polled=false;return false;
    }
    int index=ui_nav_hit(touch.x,touch.y);
    if(index<0)return false;
    if(!s_nav_contact_down) {
        s_nav_contact_down=s_nav_polled=true;
        if (s_presented_main) play_touch_navigation_feedback(ctx, index);
        else if (app_settings_sound_feedback()) read_pico_buzzer_feedback_play(READ_PICO_BUZZER_NAVIGATION);
        if(index!=1)ui_nav_request(ctx,index);
        ctx->user_activity=true;
    }
    return ctx->request_app!=NULL;
}

void app_loop_run(const app_loop_config_t* config) {
    // 记忆为开启时，开机也排队重连；栈启动仍由原有无线调度控制。/ Queue startup reconnect for a persisted enabled setting; retain existing radio lifecycle control.
    if(app_settings_ble_turner())ble_pt_reconnect_recent();
    s_media_recovery_attempts = 0; s_media_recovery_after_ms = 0;
    s_presented_main = NULL;
    s_presented_root = NULL;
    s_nav_contact_down=s_nav_polled=false;
    const app_desc_t* current = config->first_app != NULL
        ? config->first_app
        : app_home_page();

    cst836u_info_t touch_info = { 0 };
    cst836u_get_info(config->tp, &touch_info);
    cst836u_touch_t latest = { 0 };

    app_ctx_t ctx = {
        .hl = config->hl,
        .fb = config->fb,
        .acc = config->acc,
        .tp = config->tp,
        .sensor_ready = config->sensor_ready,
        .continuous_ready = continuous_du_init(),
        .touch = &latest,
        .touch_info = &touch_info,
    };

    bool was_touched = false;
    quick_reset();
    const bool menu_open = false;
    ui_gesture_t gesture = {0};
    bool pinching = false, pinch_input_owned = false, pinch_drain = false;
    ui_power_dialog_t power_dialog = {0};
    bool power_dialog_open = false;
    int menu_pressed = UI_MENU_HIT_NONE;
    menu_feedback_t feedback = {0};
    int menu_leaf = 0;
    const app_desc_t* return_app = NULL;
    int return_leaf = 0;
    int held_key = -1;
    bool held_main_key=false;
    int64_t held_since_ms = 0;
    int64_t last_lock_poll_ms = 0;
    int64_t last_font_retry_ms = 0;
    int64_t last_media_poll_ms = 0;
    int64_t last_network_poll_ms = 0;
    int64_t status_minute = -1;
    int64_t last_input_ms = esp_timer_get_time() / 1000;
    uint32_t last_ble_input = ble_pt_input_serial();
    unsigned idle_minutes = app_settings_auto_lock_minutes();
    unsigned cover_policy = (unsigned)app_settings_main_refresh_mode() | ((unsigned)app_settings_system_contrast() << 8);
    read_pico_sd_info_t initial_media = {0};
    (void)read_pico_sd_get_info(&initial_media);
    bool media_mounted = initial_media.mounted || (ttf_font_ready() && !ttf_font_is_builtin());
    bool media_invalidated = false;
    app_lock_ignore_for(APP_LOCK_IGNORE_BOOT_MS);

    // The SD probe starts during board setup and is usually ready by the first product frame.
    // Retry here so the very first bookshelf paint already has a full CJK system face.
    try_load_saved_sd_font(false);
    rp_boot_mark("sdfont");
    if (current->on_enter != NULL) current->on_enter(&ctx);
    rp_boot_mark("enter");
    poll_media(&ctx, current, &media_mounted, &media_invalidated);
    ui_boot_progress_finish(ctx.hl);
    // 首帧用整屏 GC16 清除开机或恢复画面。/ The first frame clears the startup or retained screen with GC16.
    (void)app_settings_night_tick(ui_nav_clock_minute());
    app_present(&ctx, current, APP_REDRAW_FULL);
    rp_boot_mark("frame");
    pico_boot_ready();
    ESP_LOGI(TAG, "UI ready on %s", current->title);
    // 上次崩溃的现场（异常类型与触发地址）：有的话打一遍，串口和屏幕各有一份。
    // The previous panic scene, when there was one: logged here, and shown on the home screen.
    crash_note_log();
#ifdef KIIKO_LOCAL_LATENCY
    local_latency_init();
#endif

    int64_t next_night_poll = 0;
    while (true) {
        unsigned requested_cover_policy = (unsigned)app_settings_main_refresh_mode() | ((unsigned)app_settings_system_contrast() << 8);
        if (requested_cover_policy != cover_policy) {
            app_home_cover_mode_changed(); app_book_cover_mode_changed();
            cover_policy = requested_cover_policy;
        }
        cst836u_touch_t touch = { 0 };
        esp_err_t err = cst836u_read(config->tp, &touch);
        // 一轮补采两次：主循环被渲染/存储拖长时，短促点击不会落在两次采样之间。
        // Two extra reads per loop: a short tap cannot fall between samples when rendering or
        // storage work stretches the iteration.
        for (int extra = 0; extra < 2 && !touch.touched; ++extra) {
            cst836u_touch_t again = { 0 };
            if (cst836u_read(config->tp, &again) == ESP_OK && again.touched) {
                touch = again;
                err = ESP_OK;
            }
        }
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "CST836U read failed: %s", esp_err_to_name(err));
            memset(&touch, 0, sizeof(touch));
        }

        if(err!=ESP_OK||!touch.touched)s_nav_contact_down=s_nav_polled=false;
        const bool pressed = touch.touched && !was_touched;
        const bool released = !touch.touched && was_touched;
        debounce_touch(&latest, &touch, released);
        ctx.now_ms = esp_timer_get_time() / 1000;
        if (err == ESP_OK && (touch.touched || released)) last_input_ms = ctx.now_ms;
        if (!pressed && ctx.now_ms - last_network_poll_ms >= 500) {
            last_network_poll_ms = ctx.now_ms;
            read_pico_transfer_service_poll();
            app_home_weather_poll(ctx.now_ms, current, !touch.touched &&
                !s_quick.open && !power_dialog_open &&
                !current->holds_pmu && !usb_storage_active() && !pico_online_busy() &&
                !app_storage_repair_busy() && !ble_pt_connected());
            if (app_home_weather_busy()) read_pico_transfer_idle_poll(true);
            else poll_wifi_idle();
            app_time_service_poll(!touch.touched &&
                (ctx.now_ms-last_input_ms>=10000||(current->setup_flow&&app_time_service_online_sync_pending())) &&
                !current->holds_pmu && !usb_storage_active() && !pico_online_busy() && !ble_pt_connected());
        }
        ctx.pressed = pressed;
        ctx.released = released;
        ctx.consumed = false;
        // A load may have captured navigation after the prior switch. Consume it at the normal boundary.

        ctx.request_menu = false;
        ctx.request_return = false;
        ctx.request_back_ripple = false;
        const bool power_input_owned = power_dialog_open;
        bool quick_input_owned = false;

        // 存储维护独占文件与闪存；暂停重挂、字体重试、导航和休眠，保留本页进度显示。
        // Maintenance owns file/flash lifecycle: pause remounts, font retry, navigation and sleep, retaining its progress page.
        if (app_storage_repair_busy()) {
            held_key = -1; held_main_key = false;
            ui_click_feedback_reset(); cancel_gesture(&ctx, current, &gesture);
            read_pico_pmu_drain_events();
            last_input_ms = last_font_retry_ms = last_media_poll_ms = ctx.now_ms;
            if (current->on_tick) app_present(&ctx, current, current->on_tick(&ctx));
            was_touched = touch.touched;
            vTaskDelay(pdMS_TO_TICKS(LOOP_TICK_MS));
            continue;
        }

        if (ctx.now_ms >= next_night_poll && !touch.touched && !released && !s_quick.open &&
            !power_dialog_open && !menu_open && !ui_keyboard_visible() && !current->holds_pmu &&
            !usb_storage_active() && !pico_online_busy() && !ctx.request_app &&
            (current != &app_book || !app_book_reading_active() || app_book_reader_body_visible())) {
            next_night_poll = ctx.now_ms + 1000;
            if (app_settings_night_tick(ui_nav_clock_minute())) {
                display_request_full_refresh();
                app_present(&ctx, current, APP_REDRAW_FULL);
            }
        }

        if (!pressed && !released && !ctx.request_app && ctx.now_ms - last_media_poll_ms >= MEDIA_POLL_INTERVAL_MS) {
            last_media_poll_ms = ctx.now_ms;
            if (poll_media(&ctx, current, &media_mounted, &media_invalidated)) {
                power_dialog_open = false;
                ui_power_dialog_end();
                ui_power_dialog_reset(&power_dialog, touch.touched);
                quick_reset();
                held_key = -1;
                cancel_gesture(&ctx, current, &gesture);
                menu_pressed = UI_MENU_HIT_NONE;
                ctx.consumed = true;
                ctx.pressed = ctx.released = false;
                was_touched = touch.touched;
                if (menu_open) present_menu(&ctx, current, menu_leaf, &feedback);
                else app_present(&ctx, current, APP_REDRAW_FULL);
                // 本轮旧输入不再触发动作，下一轮恢复正常事件处理。
                // Discard this tick's stale input, then resume normal dispatch next tick.
                vTaskDelay(pdMS_TO_TICKS(LOOP_TICK_MS));
                continue;
            }
        }

        if (!touch.touched) pinch_drain = false;
        pinch_input_owned = pinch_drain;
        bool pinch_ready = err == ESP_OK && !power_input_owned && !s_quick.open && !menu_open &&
            !ctx.request_app && current->wants_pinch && current->on_pinch && current->wants_pinch(&ctx);
        const bool two_contacts = touch.count >= 2 &&
            touch.points[0].active && touch.points[1].active && touch.points[0].id != touch.points[1].id;
        if (pinching && (!pinch_ready || !touch.touched)) {
            pinching = false;
            if (!power_input_owned && !s_quick.open && !menu_open && !ctx.request_app &&
                current->wants_pinch && current->on_pinch && current->wants_pinch(&ctx)) {
                app_pinch_t end = {.active = false};
                app_redraw_t redraw = current->on_pinch(&ctx, &end);
                if (redraw != APP_REDRAW_NONE) app_present(&ctx, current, redraw);
            }
            ui_gesture_reset(&gesture);
            pinch_input_owned = true;
            pinch_drain = touch.touched;
        } else if (pinch_ready && two_contacts) {
            if (!pinching) {
                held_key = -1; cancel_gesture(&ctx, current, &gesture); pinching = true;
            }
            app_pinch_t pinch = {.active = true,
                .ax = touch.points[0].x, .ay = touch.points[0].y,
                .bx = touch.points[1].x, .by = touch.points[1].y};
            app_redraw_t redraw = current->on_pinch(&ctx, &pinch);
            if (redraw != APP_REDRAW_NONE) app_present(&ctx, current, redraw);
            pinch_input_owned = true;
        } else if (pinching) {
            // 第一根手指抬起时保留缩放状态，直到最后一根抬起才定稿。
            // Keep the pinch active until the last contact leaves before settling the panel.
            pinch_input_owned = true;
        }
        // 双指只占输入，不跳过电源、媒体、后台任务与页面请求。
        // Pinch owns input only: power, media, background work and navigation still run.
        if (pinch_input_owned) { ctx.consumed = true; ctx.pressed = ctx.released = false; quick_input_owned = true; }

        if (!pinch_input_owned && !power_input_owned && !menu_open) {

            if (err != ESP_OK) {
                ui_quick_menu_cancel_input(&s_quick);
                quick_input_owned=s_quick.open;
            }
            else {
                ui_quick_action_t action;
                quick_input_owned = ui_quick_menu_feed(&s_quick, &ctx,
                    current->render && !current->holds_pmu && !usb_storage_active() && !pico_online_busy(), &action);
                if (quick_input_owned) {
                    held_key = -1;
                    cancel_gesture(&ctx, current, &gesture);
                    ctx.consumed = true;
                }
                if (action >= UI_QUICK_WIFI && action <= UI_QUICK_NIGHT && app_settings_sound_feedback())
                    read_pico_buzzer_feedback_play(READ_PICO_BUZZER_BUTTON);
                if (action == UI_QUICK_OPEN) app_book_pause_auto();
                if (action == UI_QUICK_OPEN || action == UI_QUICK_CLOSE) quick_present(&ctx, current, false);
                else if (action == UI_QUICK_WIFI) {
                    quick_toggle_wifi();
                } else if (action == UI_QUICK_BLUETOOTH) {
                    bool enable=!app_settings_ble_turner();
                    app_settings_set_ble_turner(enable);
                    if(enable)ble_pt_reconnect_recent();
                    else {ble_pt_cancel_recent();ble_pt_sync(false);}
                } else if (action == UI_QUICK_FULL) quick_dismiss(&ctx, current, true);
                else if (action == UI_QUICK_NIGHT && app_settings_set_night_preference(
                             app_settings_night_mode() ? APP_NIGHT_OFF : APP_NIGHT_ON)) {
                    // Re-render the page and its artwork in the new palette in one presentation.
                    quick_reset();
                    display_request_full_refresh();
                    app_present(&ctx, current, APP_REDRAW_FULL);
                }
            }
            quick_buttons_present(&ctx,current);
        }

        if (power_input_owned && err == ESP_OK) {
            ctx.consumed = false;
            EpdRect dirty;
            ui_power_action_t action = ui_power_dialog_feed(&power_dialog, &ctx, &dirty);
            if (action == UI_POWER_ACTION_NONE && dirty.height > 0) {
                ui_power_dialog_draw_controls(ctx.fb, &power_dialog, dirty);
                enum EpdDrawError result = touch.touched
                    ? update_display_area_diff_with(ctx.hl, &E0470_FOLLOW_WAVEFORM, MODE_DU, dirty)
                    : update_display_ui_control(ctx.hl, dirty);
                guard_draw_result(ctx.hl, result);
                if (result != EPD_DRAW_SUCCESS) {
                    power_dialog_open = false;
                    ui_power_dialog_end();
                    ui_power_dialog_reset(&power_dialog, touch.touched);
                    app_present(&ctx, current, APP_REDRAW_FULL);
                }
            } else {
                if (action == UI_POWER_ACTION_CANCEL) {
                    power_dialog_open = false;
                    ui_power_dialog_end();
                    ui_power_dialog_reset(&power_dialog, false);
                    if (menu_open) present_menu(&ctx, current, menu_leaf, &feedback);
                    else {
                        s_power_dismiss_ripple = current->render != NULL;
                        app_present(&ctx, current, APP_REDRAW_PAGE);
                    }
                } else if (action == UI_POWER_ACTION_SHUTDOWN) {
                    if (!app_settings_staged_shutdown()) {
                        power_dialog_open = false;
                        ui_power_dialog_end();
                        ui_power_dialog_reset(&power_dialog, false);
                        run_power_action(&ctx, current, false);
                    } else {
                        power_dialog_open = false;
                        ui_power_dialog_end();
                        ui_power_dialog_reset(&power_dialog, false);
                        prepare_lock(&ctx, current, true);
                        extern const app_desc_t app_book;
                        main_lock_boundary();
                        enter_lock_and_sleep(ctx.hl, &s_lock_ignore_until_ms, ctx.acc, ctx.tp,
                                             current == &app_book && app_book_reader_body_visible());
                        display_request_full_refresh();
                        ctx.now_ms = esp_timer_get_time() / 1000;
                        last_input_ms = ctx.now_ms;
                        poll_media(&ctx, current, &media_mounted, &media_invalidated);
                        last_media_poll_ms = ctx.now_ms;
                        ctx.pressed = false;
                        ctx.released = false;
                        app_present(&ctx, current, APP_REDRAW_PAGE);
                        finish_lock_resume(&ctx, &last_input_ms);
                    }
                } else if (action == UI_POWER_ACTION_RESTART) {
                    power_dialog_open = false;
                    ui_power_dialog_end();
                    ui_power_dialog_reset(&power_dialog, false);
                    run_power_action(&ctx, current, true);
                }
            }
            ctx.consumed = true;
        }

        if (err != ESP_OK) {
            held_key = -1;
            cancel_gesture(&ctx, current, &gesture);
            EpdRect dirty;
            ui_power_dialog_cancel_input(&power_dialog, &dirty);
            if (power_dialog_open && dirty.height > 0) {
                ui_power_dialog_draw_controls(ctx.fb, &power_dialog, dirty);
                guard_draw_result(ctx.hl, update_display_ui_control(ctx.hl, dirty));
            }
            ctx.consumed = true;
            if (menu_pressed >= 0) menu_feedback(&ctx, current, menu_leaf, menu_pressed, false, &feedback);
            menu_pressed = UI_MENU_HIT_NONE;
        }
        EpdRect click_area;
        if (ui_click_feedback_active() &&
            (err != ESP_OK || touch.count > 1 ||
            quick_input_owned || power_input_owned || menu_open || released || touch.count != 1 ||
            ui_click_feedback_cancel_at(touch.x, touch.y))) {
            if (ui_click_feedback_release(ctx.fb, &click_area)) click_present(&ctx, current, click_area);
        }
        // 主页面底栏在首次单指报点就确认；抬手、轻滑和停留不再重复切页。
        // Commit root navigation on the first single contact; lift, small motion and holds never repeat it.
        // 键盘接管屏幕内的按键区，屏幕外的三个触屏键仍交给页面。
        // The keyboard owns on-screen contacts; the three touch keys below the panel stay page-owned.
        const bool keyboard_owns_contact = ui_keyboard_visible() &&
            touch.y >= UI_SYSTEM_KEYBOARD_TOP && touch.y < UI_LOCK_HEIGHT;
        bool nav_press_owned=s_nav_polled&&touch.touched&&touch.count==1&&navigation_input_ready(&ctx,current)&&ui_nav_hit(touch.x,touch.y)>=0;
        if(nav_press_owned)ctx.consumed=true;
        if (err == ESP_OK && pressed && !nav_press_owned && touch.count == 1 && !power_input_owned &&
            !quick_input_owned && !menu_open && !usb_storage_active() &&
            navigation_input_ready(&ctx, current)) {
            const int tab = ui_nav_hit(touch.x, touch.y);
            if (tab >= 0) {
                held_key = -1;
                cancel_gesture(&ctx, current, &gesture);
                play_touch_navigation_feedback(&ctx, tab);
                ctx.consumed = true;
                ctx.user_activity = true;
                nav_press_owned = true;
                s_nav_contact_down=true;
                if(tab!=app_index_of(current)||!main_page_ready(&ctx,current)||ctx.request_app)ui_nav_request(&ctx,tab);
            }
        }
        if (err == ESP_OK && pressed && touch.count == 1 && !keyboard_owns_contact &&
            !nav_press_owned && !power_input_owned && !quick_input_owned && !menu_open && !usb_storage_active() &&
            ui_click_feedback_press(ctx.fb, touch.x, touch.y, &click_area))
            click_present(&ctx, current, click_area);
        if (!power_input_owned && !quick_input_owned && !nav_press_owned && pressed && err == ESP_OK) {
            held_key = -1;
            const int key = keyboard_owns_contact ? -1 : ui_key_hit_test(touch.x, touch.y);
            if (key >= 0 && touch.count == 1 && app_settings_sound_feedback())
                read_pico_buzzer_feedback_play(READ_PICO_BUZZER_BUTTON);
            ctx.consumed = true;
            if (key >= 0) {
                cancel_gesture(&ctx, current, &gesture);
                if (menu_pressed >= 0) menu_feedback(&ctx, current, menu_leaf, menu_pressed, false, &feedback);
                menu_pressed = UI_MENU_HIT_NONE;
            }
            if (key >= 0 && current->owns_keys && !menu_open) {
                bool main_keys=main_page_ready(&ctx,current);
                app_redraw_t redraw=main_keys
                    ? (key==UI_KEY_2?APP_REDRAW_NONE:main_key_action(&ctx,current,key,false))
                    : current->on_key && !(key==UI_KEY_2 && current->defer_middle_short)
                        ? current->on_key(&ctx,key):APP_REDRAW_NONE;
                present_page(&ctx,current,&gesture,redraw);
                if(touch.count==1 && ((main_keys && key==UI_KEY_2)||(!main_keys && current->on_key_long))) {
                    held_key=key;held_since_ms=ctx.now_ms;held_main_key=main_keys;
                }
            } else if (key == UI_KEY_2) {
                if (menu_open) {
                    feedback.updates = 0;
                    ui_draw_menu_page(ctx.fb, current, menu_leaf);
                    guard_draw_result(ctx.hl, update_display_full(ctx.hl));
                } else if (current->present != NULL && current->present(&ctx, APP_REDRAW_FULL)) {
                } else if (current->render != NULL) {
                    current->render(&ctx, ctx.fb);
                    guard_draw_result(ctx.hl, update_display_full(ctx.hl));
                }
            } else if (key >= 0) {
                app_redraw_t redraw = current->on_key ? current->on_key(&ctx, key) : APP_REDRAW_NONE;
                if (redraw == APP_REDRAW_NONE)
                    ESP_LOGI(TAG, "KEY%d pressed, no action bound", key + 1);
                present_page(&ctx, current, &gesture, redraw);
            } else if (menu_open) {
                int hit = ui_menu_hit_test(touch.x, touch.y, menu_leaf);
                if (hit == UI_MENU_HIT_PREV || hit == UI_MENU_HIT_NEXT) {
                    menu_leaf += hit == UI_MENU_HIT_NEXT ? 1 : -1;
                    present_menu(&ctx, current, menu_leaf, &feedback);
                } else if (hit >= 0 && touch.count == 1) {
                    menu_pressed = hit;
                    menu_feedback(&ctx, current, menu_leaf, hit, true, &feedback);
                }
            } else if (current->on_gesture) {
                ctx.consumed = false;
            } else {
                // 旧页按下先收到 consumed=true，仅 NONE 为同轮 tick 放行。
                // Legacy press sees consumed=true; only NONE clears it for this tick.
                app_redraw_t redraw = current->on_touch
                    ? current->on_touch(&ctx, &latest) : APP_REDRAW_NONE;
                app_present(&ctx, current, redraw);
                if (redraw == APP_REDRAW_NONE) ctx.consumed = false;
            }
        }
        if (err == ESP_OK) was_touched = touch.touched;
        if (!power_input_owned && !quick_input_owned && menu_open && menu_pressed >= 0) {
            int hit = ui_menu_hit_test(latest.x, latest.y, menu_leaf);
            if (touch.count > 1 || hit != menu_pressed || released) {
                int chosen = menu_pressed;
                menu_feedback(&ctx, current, menu_leaf, chosen, false, &feedback);
                menu_pressed = UI_MENU_HIT_NONE;
                if (released && err == ESP_OK && hit == chosen) {
                    ctx.request_app = app_at(chosen);
                    if (ctx.request_app == current) app_present(&ctx, current, APP_REDRAW_PAGE);
                }
            }
        }
        if (!pinch_input_owned && !power_input_owned && !quick_input_owned && !menu_open && current->on_gesture && err == ESP_OK) {
            ui_gesture_event_t event;
            const bool margin_drag = current == &app_book && app_book_margin_drag_active();
            const bool ready = margin_drag ? ui_gesture_feed_drag(&gesture, &ctx, &event) :
                ui_gesture_feed(&gesture, &ctx, &event);
            if (ready) {
                app_redraw_t redraw =
                    dispatch_page_gesture(&ctx, current, return_app, &event);
                present_page(&ctx, current, &gesture, redraw);
                if (redraw != APP_REDRAW_NONE) ctx.consumed = true;
            }
        }

        ctx.now_ms = esp_timer_get_time() / 1000;
        rails_idle_check(ctx.now_ms);

        // 电源键短按默认锁屏；阅读正文可选择将它用于下一页。
        // A short power press normally locks; the reader body may use it for the next page.
        if (read_pico_pmu_ready() && !current->holds_pmu && !usb_storage_active()
            && ctx.now_ms - last_lock_poll_ms >= APP_LOCK_POLL_MS) {
            last_lock_poll_ms = ctx.now_ms;
            read_pico_pmu_key_action_t key_action = read_pico_pmu_take_key_action();
            if (key_action != READ_PICO_PMU_KEY_NONE) {
                last_input_ms = ctx.now_ms;
                bool quick_was_open = s_quick.open;
                if (quick_was_open && key_action != READ_PICO_PMU_KEY_LONG) quick_dismiss(&ctx,current,false);
                if (ctx.now_ms < s_lock_ignore_until_ms) {
                    ESP_LOGI(TAG, "ignore boot power-key action %d", (int)key_action);
                } else if (key_action == READ_PICO_PMU_KEY_LONG && !power_dialog_open) {
                    held_key = -1;
                    cancel_gesture_with_redraw(&ctx, current, &gesture, false);
                    menu_pressed = UI_MENU_HIT_NONE;
                    extern const app_desc_t app_book;
                    bool reader_power_lock = !menu_open && current == &app_book &&
                        app_book_reader_body_visible() && app_settings_reader_power_turn();
                    if (reader_power_lock) {
                        prepare_lock(&ctx, current, true);
                        main_lock_boundary();
                        enter_lock_and_sleep(ctx.hl, &s_lock_ignore_until_ms, ctx.acc, ctx.tp, true);
                        display_request_full_refresh();
                        ctx.now_ms = esp_timer_get_time() / 1000;
                        last_input_ms = ctx.now_ms;
                        poll_media(&ctx, current, &media_mounted, &media_invalidated);
                        last_media_poll_ms = ctx.now_ms;
                        ctx.consumed = true;
                        ctx.pressed = false;
                        ctx.released = false;
                        app_present(&ctx, current, APP_REDRAW_PAGE);
                        finish_lock_resume(&ctx, &last_input_ms);
                    } else {
                        power_dialog_open = true;
                        ui_power_dialog_reset(&power_dialog, touch.touched);
                        ctx.request_app = NULL;
                        ctx.request_return = ctx.request_menu = false;
                        main_lock_boundary();
                        ui_text_set_system_scale(true);
                        ui_power_dialog_draw(ctx.fb, &power_dialog);
                        enum EpdDrawError result = update_display_ui_surface(ctx.hl, ui_power_dialog_rect());
                        guard_draw_result(ctx.hl, result);
                        if (result != EPD_DRAW_SUCCESS && !(result & EPD_DRAW_EMPTY_LINE_QUEUE)) {
                            power_dialog_open = false;
                            ui_power_dialog_end();
                            ui_power_dialog_reset(&power_dialog, touch.touched);
                            app_present(&ctx, current, APP_REDRAW_FULL);
                        }
                    }
                } else if (!power_dialog_open) {
                    held_key = -1;
                    cancel_gesture(&ctx, current, &gesture);
                    if (menu_pressed >= 0) menu_feedback(&ctx, current, menu_leaf, menu_pressed, false, &feedback);
                    menu_pressed = UI_MENU_HIT_NONE;
                    app_redraw_t power_redraw = !quick_was_open && !menu_open && current->on_power_short
                        ? current->on_power_short(&ctx) : APP_REDRAW_NONE;
                    if (power_redraw != APP_REDRAW_NONE) {
                        present_page(&ctx, current, &gesture, power_redraw);
                        ctx.consumed = true;
                    } else {
                        prepare_lock(&ctx, current, true);
                        extern const app_desc_t app_book;
                        main_lock_boundary();
                        enter_lock_and_sleep(ctx.hl, &s_lock_ignore_until_ms, ctx.acc, ctx.tp,
                                             !menu_open && current == &app_book && app_book_reader_body_visible());
                        display_request_full_refresh();
                        ctx.now_ms = esp_timer_get_time() / 1000;
                        last_input_ms = ctx.now_ms;
                        poll_media(&ctx, current, &media_mounted, &media_invalidated);
                        last_media_poll_ms = ctx.now_ms;
                        ctx.consumed = true;
                        ctx.pressed = false;
                        ctx.released = false;
                        // 醒来还在同一页，重画一次免得留着锁屏图。
                        // Still the same page; redraw so the lock image does not stay.
                        if (menu_open) present_menu(&ctx, current, menu_leaf, &feedback);
                        else app_present(&ctx, current, APP_REDRAW_PAGE);
                        finish_lock_resume(&ctx, &last_input_ms);
                    }
                }
            }
        }

        // 设置里存的字体在 SD 卡上，开机时卡可能还没挂好，这里定期重试。
        // The saved font lives on the card; retry until the mount is ready.
        // The saved font lives on the card; retry until the mount is ready.
        if (!power_dialog_open && !s_quick.open && !usb_storage_active() && current != &app_transfer &&
            ctx.now_ms - last_font_retry_ms >= FONT_RETRY_INTERVAL_MS) {
            last_font_retry_ms = ctx.now_ms;
            if (try_load_saved_sd_font(!media_invalidated)) {
                held_key = -1;
                cancel_gesture(&ctx, current, &gesture);
                ctx.consumed = true;
                menu_pressed = UI_MENU_HIT_NONE;
                if (menu_open) {
                    present_menu(&ctx, current, menu_leaf, &feedback);
                } else {
                    app_present(&ctx, current, APP_REDRAW_FULL);
                }
                ESP_LOGI(TAG, "TTF font ready");
            }
        }

        if(held_key>=0 && held_main_key && !main_page_ready(&ctx,current)) {
            held_key=-1;held_main_key=false;
        }
        if (!power_dialog_open && released && held_key == UI_KEY_2 && ui_key_hit_test(latest.x, latest.y) == UI_KEY_2 &&
            (current->defer_middle_short || main_page_ready(&ctx,current)) && !menu_open &&
            !ctx.request_app && !ctx.request_menu && !ctx.request_return) {
            int key = held_key;
            held_key = -1;
            ctx.consumed = true;
            bool held=ctx.now_ms-held_since_ms>=UI_LONG_PRESS_MS;
            app_redraw_t redraw=main_page_ready(&ctx,current)?main_key_action(&ctx,current,key,held):
                held?current->on_key_long(&ctx,key):current->on_key(&ctx,key);
            present_page(&ctx, current, &gesture, redraw);
        }
        if (!power_dialog_open && held_key >= 0) {
            if (menu_open || ctx.request_app || ctx.request_menu || ctx.request_return || !touch.touched ||
                touch.count != 1 || ui_key_hit_test(touch.x, touch.y) != held_key ||
                ctx.now_ms < held_since_ms) {
                held_key = -1;
            } else if (!pressed && ctx.now_ms - held_since_ms >= UI_LONG_PRESS_MS) {
                int key = held_key;
                held_key = -1;
                ctx.consumed = true;
                present_page(&ctx,current,&gesture,main_page_ready(&ctx,current)?
                    main_key_action(&ctx,current,key,true):current->on_key_long(&ctx,key));
            }
        }
        // 蓝牙翻页器：BLE 栈只在这里跟随设置启停。必须走 ble_pt_sync()——自己写
        // 「设置与状态不一致就 start()」会让启动失败的那次判断每轮都成立，变成每秒
        // 几十次重复初始化并把内存耗光。sync() 内部有内存闸门、失败退避和崩溃自锁。
        // Bluetooth page-turner: the BLE stack follows the setting only here, and only through
        // ble_pt_sync(). Rolling our own "state differs from setting, so start()" makes a failed
        // start true on every tick, re-initialising dozens of times a second until memory runs
        // out; sync() carries the memory gate, the failure back-off and the crash-loop lock.
        // WiFi 在 C6、BLE 在 S3；传输仍与 BLE 竞争 S3 内部内存，网络占用先拆 BLE，结束后恢复。
        // WiFi runs on C6 and BLE on S3; both consume S3 internal memory, so network leases pause BLE and release it afterwards.
        read_pico_transfer_status_t transfer;
        read_pico_transfer_get_status(&transfer);
        const bool wifi_busy = transfer.wifi_enabled ||
            pico_online_busy();
        ble_pt_sync(app_settings_ble_turner() && !wifi_busy);
        ble_pt_poll();
        bool remote_standby=ble_pt_take_standby();
        if (s_quick.open || quick_input_owned) {
            // 覆盖层期间丢弃页内蓝牙输入，关闭后不重放翻页或学习事件。
            // Discard page BLE input while covered, without replaying turns or learning edges after closing.
            ble_pt_event_t key_event; ble_pt_raw_t raw_event;
            while (ble_pt_pop_key(&key_event)) {}
            while (ble_pt_pop_raw(&raw_event)) {}
        }
        if (s_quick.open && quick_status() != s_quick_status) quick_buttons_present(&ctx,current);
        const bool page_exposed = !power_dialog_open && !s_quick.open && !quick_input_owned &&
            !menu_open && !ctx.request_app && !ctx.request_menu && !ctx.request_return;
        if (current == &app_book) app_book_ticket_sample(ctx.now_ms, page_exposed);
        if (page_exposed && !ui_click_feedback_active() && current->on_tick != NULL) {
            app_redraw_t redraw = current->on_tick(&ctx);
            if (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL) held_key = -1;
            present_page(&ctx, current, &gesture, redraw);
        }
        if (ctx.user_activity) { last_input_ms = ctx.now_ms; ctx.user_activity = false; }
        // Keep the base header current after overlays close. The reader owns its own clock.
        if (page_exposed &&
            !current->holds_pmu && !usb_storage_active() && !touch.touched &&
            !ui_click_feedback_active() && !ctx.request_app && !ctx.request_menu && !ctx.request_return &&
            (current != &app_book || (!app_book_reading_active() && app_book_status_bar_visible()))) {
            const bool track_clock = !ui_keyboard_visible() &&
                (current != &app_book || !app_book_reading_active());
            status_minute = refresh_idle_status(&ctx, track_clock, status_minute);
        }
        uint32_t ble_input = ble_pt_input_serial();
        if (ble_input != last_ble_input) { last_ble_input = ble_input; last_input_ms = ctx.now_ms; }
        unsigned requested_idle = app_settings_auto_lock_minutes();
        bool idle_blocked = usb_storage_active() || wifi_busy || current == &app_transfer ||
            current->holds_pmu || power_dialog_open || touch.touched ||
            ctx.request_app || ctx.request_menu || ctx.request_return;
        if (idle_blocked || requested_idle != idle_minutes) last_input_ms = ctx.now_ms;
        idle_minutes = requested_idle;
#if KIIKO_PICO_RESCUE_LAYOUT
        if (!idle_blocked && !s_quick.open && !menu_open && !ui_click_feedback_active() &&
            ctx.now_ms - last_input_ms >= 350)
            ttf_font_flush_glyph_cache();
#endif
        // Recognized standby uses the existing lock/resume path, with normal lock safety gates.
        extern const app_desc_t app_book;
        bool remote_lock=remote_standby && !menu_open && !s_quick.open && !quick_input_owned &&
            current==&app_book && app_book_reader_body_visible();
        if (!idle_blocked && ctx.now_ms >= s_lock_ignore_until_ms &&
            (remote_lock || auto_lock_due(ctx.now_ms, last_input_ms, idle_minutes))) {
            held_key = -1;
            cancel_gesture(&ctx, current, &gesture);
            if (menu_pressed >= 0) menu_feedback(&ctx, current, menu_leaf, menu_pressed, false, &feedback);
            menu_pressed = UI_MENU_HIT_NONE;
            prepare_lock(&ctx, current, remote_lock);
            extern const app_desc_t app_book;
            main_lock_boundary();
            enter_lock_and_sleep(ctx.hl, &s_lock_ignore_until_ms, ctx.acc, ctx.tp,
                                 !menu_open && current == &app_book && app_book_reader_body_visible());
            display_request_full_refresh();
            ctx.now_ms = esp_timer_get_time() / 1000;
            last_input_ms = ctx.now_ms;
            poll_media(&ctx, current, &media_mounted, &media_invalidated);
            last_media_poll_ms = ctx.now_ms;
            ctx.pressed = ctx.released = false;
            if (menu_open) present_menu(&ctx, current, menu_leaf, &feedback);
            else app_present(&ctx, current, APP_REDRAW_PAGE);
            finish_lock_resume(&ctx, &last_input_ms);
        }
        if (menu_open && feedback.updates > 0
            && ctx.now_ms - feedback.last_ms >= UI_SETTLE_IDLE_MS) {
            guard_draw_result(ctx.hl, update_display_area_with(
                ctx.hl, &E0470_WAVEFORM, MODE_GL16, feedback.area));
            feedback.updates = 0;
        }
        if (!menu_open) feedback.updates = 0;
#ifdef KIIKO_LOCAL_LATENCY
        static int64_t probe_heartbeat;
        if(ctx.now_ms-probe_heartbeat>5000){probe_heartbeat=ctx.now_ms;ESP_LOGI("latency","STATE touch=%d menu=%d dialog=%d usb=%d",touch.touched,menu_open,power_dialog_open,usb_storage_active());}
        if(!menu_open&&!power_dialog_open&&!usb_storage_active()&&!touch.touched) {
            app_redraw_t probe=local_latency_poll(&ctx,current);
            if(probe!=APP_REDRAW_NONE)app_present(&ctx,current,probe);
        }
#endif
        if (current != &app_files && current != &app_book && current != &app_transfer &&
            current != &app_cloud_sync && page_exposed && main_page_ready(&ctx, current) &&
            !usb_storage_active() && !pico_online_busy() && transfer.state != READ_PICO_TRANSFER_UPLOADING &&
            !ui_click_feedback_active() && !ui_keyboard_visible())
            app_files_counts_poll(&ctx);
        if (!idle_blocked && !menu_open && !s_quick.open && !quick_input_owned &&
            !read_pico_sd_space_busy() &&
            !ui_click_feedback_active() && !ctx.consumed &&
            !ctx.request_app && !ctx.request_return && !ctx.request_menu &&
            current != &app_book && main_page_ready(&ctx, current) &&
            ctx.now_ms - last_input_ms >= 300 && ctx.now_ms >= s_lock_ignore_until_ms) {
            app_book_shelf_prefetch_first(&ctx);
        } else {
            app_book_shelf_prefetch_cancel();
        }
        static int64_t root_raw_poll_after_ms;
        if (current == app_home_page() && s_presented_root == current && page_exposed &&
            ctx.now_ms >= root_raw_poll_after_ms && !idle_blocked && !ctx.consumed && !ui_click_feedback_active() &&
            !ui_keyboard_visible() && !ctx.request_app && !ctx.request_menu && !ctx.request_return &&
            ctx.now_ms - last_input_ms >= 700 && ctx.now_ms >= s_lock_ignore_until_ms &&
            !app_touch_input_pending(&ctx)) {
            // Render one slice on a private canvas and yield before polling input again.
            if (!app_home_prime_root() && !app_settings_prime_root() && !app_files_prime_root())
                root_raw_poll_after_ms = ctx.now_ms + 1000;
        }
        // 返回来源优先；普通请求仍按切页优先处理。
        // Return requests win; ordinary requests still prioritize page switches.
        // USB MSC 持有 TF 卡时禁止任何页面切换；必须先安全停止并重新挂载。
        // Never navigate while USB MSC owns the card; stop and remount it first.
        if (usb_storage_active()) {
            ctx.request_return = false;
            ctx.request_app = NULL;
            ctx.request_menu = false;
        }
        // 只有完成/跳过已成功持久化，才允许引导请求主页；防止按键/菜单捷径绕过。
        // Only a successfully persisted Finish/Skip may leave setup for the Home page.
        setup_navigation_guard(&ctx,current);
        if (!power_dialog_open && (ctx.request_return || ctx.request_app || ctx.request_menu)) {
            if (ui_click_feedback_release(ctx.fb, &click_area))
                click_present(&ctx, current, click_area);
            quick_reset();
            held_key = -1;
            const app_desc_t* next = ctx.request_app;
            const bool go_back = ctx.request_return;
            cancel_gesture(&ctx, current, &gesture);
            menu_pressed = UI_MENU_HIT_NONE;
            ctx.request_app = NULL;
            ctx.request_menu = false;
            ctx.request_return = false;
            ctx.consumed = true;
            if (go_back) {
                const app_desc_t *home = app_home_page();
                if (current == home) {
                    return_app = NULL;
                    continue;
                }
                if (!return_app) {
                    switch_to(&ctx, &current, home);
                    continue;
                }
                const bool main_source = navigation_page_ready(&ctx, current);
                const bool shelf_source = main_source && app_index_of(current) == 1;
                const bool clean_source = page_needs_clean_switch(current);
                const bool reader_to_home = current == &app_book && return_app == home && app_book_reading_active();
                display_main_transition_cancel();
                if (current->on_exit) current->on_exit(&ctx);
                current = return_app;
                return_app = NULL;
                app_font_activate_system();
                if (current->on_enter) current->on_enter(&ctx);
                ctx.leaf = return_leaf;
                if (main_source && navigation_page_ready(&ctx, current)) {
                    display_main_transition_arm(current, shelf_source, true);
                    if (clean_source || page_needs_clean_switch(current)) display_main_transition_clean_next();
                }
                if (reader_to_home) present_reader_home(&ctx, current);
                else app_present(&ctx, current, APP_REDRAW_PAGE);
                display_main_transition_disarm();
            } else if (next) {
                if (next != current) {
                    return_app = current;
                    return_leaf = ctx.leaf;
                }
                switch_to(&ctx, &current, next);
            }
        }
        // 连续列表相位期间缩短等待；每次仍读触摸，并给其他任务让出一个调度周期。
        // Reduce waits during continuous list phases; poll touch each time and yield one scheduling tick.
        vTaskDelay(pdMS_TO_TICKS(LOOP_TICK_MS));
    }
}
