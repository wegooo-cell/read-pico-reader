/* SPDX-License-Identifier: Apache-2.0 */
static unsigned quick_status(void) {
    read_pico_transfer_status_t status;
    read_pico_transfer_get_status(&status);
    bool wifi = status.wifi_enabled;
    unsigned flags = (wifi ? 1u : 0u) | (app_settings_ble_turner() ? 2u : 0u);
#if KIIKO_S31_SINGLE_READER
    if (metalio_frontlight_enabled()) flags |= 1u << UI_QUICK_LIGHT_BUTTON;
#elif KIIKO_PICO_RESCUE_LAYOUT
    if (app_settings_night_mode()) flags |= 8u;
#endif
    return flags;
}
static int64_t s_quick_minute = -1;
#if KIIKO_S31_SINGLE_READER
static unsigned s_light_drawn[2];
static bool s_light_dirty_settle[2];
#endif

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
        for(int i=0;i<UI_QUICK_KEY_COUNT;++i){
            bool active=(status&(1u<<i))!=0,was_active=(s_quick_status&(1u<<i))!=0;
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
#if KIIKO_S31_SINGLE_READER
            s_light_drawn[0] = metalio_frontlight_position(false);
            s_light_drawn[1] = metalio_frontlight_position(true);
            s_light_dirty_settle[0] = false;
            s_light_dirty_settle[1] = false;
#endif
            layer = ui_quick_menu_rect();
        } else {
#if KIIKO_S31_SINGLE_READER
            s_light_dirty_settle[0] = false;
            s_light_dirty_settle[1] = false;
#endif
            restored=ui_quick_menu_restore(ctx->fb);ui_quick_menu_end();
            if(!restored&&current->render)current->render(ctx,ctx->fb);
        }
    }
    s_quick_status=status;s_quick_pressed=-1;
    s_quick_minute = ui_nav_clock_minute();
    const int64_t composed=esp_timer_get_time();
    (void)started;(void)composed;
    enum EpdDrawError error = full || !restored ? update_display_full(ctx->hl) :
        update_display_quick_turn(ctx->hl, layer, s_quick.open ? E0470_TURN_TTB : E0470_TURN_BTT);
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

static EpdRect quick_frontlight_slider_rect(bool warmth) {
    const int y = ui_quick_light_y(warmth);
    return (EpdRect){UI_QUICK_SLIDER_X0 - 18, y - 24, UI_LOCK_WIDTH - 22 - (UI_QUICK_SLIDER_X0 - 18), 48};
}

// 圆键与底板之间包含灰阶像素，局部使用 GL16 保持黑白端点和抗锯齿边缘。
// Use local GL16 for the keys' black/white endpoints and their grayscale edges.
static void quick_buttons_present(app_ctx_t *ctx,const app_desc_t *current) {
    if(!s_quick.open)return;
    unsigned status=quick_status();
    int pressed=ui_quick_menu_pressed(&s_quick);
#if KIIKO_S31_SINGLE_READER
    EpdRect dirty[UI_QUICK_KEY_COUNT + 2 + UI_STATUS_REGION_COUNT];
#else
    EpdRect dirty[4 + UI_STATUS_REGION_COUNT];
#endif
    unsigned count = 0;
    bool only_press_change = true;
    for(int i=0;i<UI_QUICK_KEY_COUNT;++i){
        bool active=(status&(1u<<i))!=0;
        bool was_active=(s_quick_status&(1u<<i))!=0;
        if(active==was_active&&(pressed==i)==(s_quick_pressed==i))continue;
        if (active != was_active) only_press_change = false;
        if (ui_quick_menu_draw_button(ctx->fb, i, active, pressed == i, &dirty[count])) ++count;
    }
#if KIIKO_S31_SINGLE_READER
    unsigned slider_count = 0;
    for (int i = 0; i < 2; ++i) {
        const unsigned value = metalio_frontlight_position(i != 0);
        if (s_light_drawn[i] == value) continue;
        const EpdRect change = ui_quick_slider_change_rect(i != 0, s_light_drawn[i], value);
        (void)ui_quick_menu_draw_frontlight(ctx->fb, i != 0, value);
        dirty[count++] = change.width > 0 && change.height > 0 ? change : quick_frontlight_slider_rect(i != 0);
        s_light_drawn[i] = value;
        s_light_dirty_settle[i] = false;
        ++slider_count;
    }
#endif
    const int64_t minute = ui_nav_clock_minute();
    if (minute != s_quick_minute || ((status ^ s_quick_status) & 3u) ||
        ui_nav_status_power_changed(ctx->fb)) {
        only_press_change = false;
        ui_quick_menu_draw_status(ctx->fb);
        ui_nav_status_regions(dirty + count);
        count += UI_STATUS_REGION_COUNT;
    }
    if (count) {
#if KIIKO_S31_SINGLE_READER
        enum EpdDrawError error = EPD_DRAW_SUCCESS;
        if (slider_count == count || (slider_count == 0 && only_press_change && pressed >= 0)) {
            for (unsigned i = 0; i < count && error == EPD_DRAW_SUCCESS; ++i) {
                error = update_display_capsule_drag(ctx->hl, dirty[i]);
            }
        } else {
#ifdef ESP_PLATFORM
            error = update_display_ui_rects(ctx->hl, dirty, count, false);
#else
            error = update_display_ui_rects(ctx->hl, dirty, count, false);
#endif
        }
#else
        const enum EpdDrawError error = update_display_ui_rects(ctx->hl, dirty, count, false);
#endif
        guard_draw_result(ctx->hl, error);
        if (error != EPD_DRAW_SUCCESS) {
            quick_reset();app_present(ctx,current,APP_REDRAW_FULL);return;
        }
    }
    s_quick_minute = minute;
    s_quick_status=status;s_quick_pressed=pressed;
}

static void quick_light_commit_settle(app_ctx_t *ctx) {
#if KIIKO_S31_SINGLE_READER
    if (!ctx || !ctx->fb || !ctx->hl || !s_quick.open) return;
    EpdRect dirty[2];
    unsigned count = 0;
    for (int i = 0; i < 2; ++i) {
        if (!s_light_dirty_settle[i]) continue;
        const unsigned value = metalio_frontlight_position(i != 0);
        const EpdRect change = ui_quick_slider_change_rect(i != 0, s_light_drawn[i], value);
        (void)ui_quick_menu_draw_frontlight(ctx->fb, i != 0, value);
        if (change.width > 0 && change.height > 0) dirty[count++] = change;
        s_light_drawn[i] = value;
        s_light_dirty_settle[i] = false;
    }
    if (count) {
        enum EpdDrawError err = EPD_DRAW_SUCCESS;
        for (unsigned i = 0; i < count && err == EPD_DRAW_SUCCESS; ++i) {
            err = update_display_capsule_drag(ctx->hl, dirty[i]);
        }
        guard_draw_result(ctx->hl, err);
    }
#else
    (void)ctx;
#endif
}
