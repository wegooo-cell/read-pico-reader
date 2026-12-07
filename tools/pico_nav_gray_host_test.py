#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Check PICO contact feedback, ordinary gray shelf pagination and clock dots."""
from pathlib import Path
import subprocess
import tempfile
from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
nav = (root / "main/ui/ui_nav.c").read_text().split("#else\nui_icon_t ui_nav_tab_icon(", 1)[1]
nav = "ui_icon_t ui_nav_tab_icon(" + nav.split("\n#endif", 1)[0]
feedback = (root / "main/ui/ui_click_feedback.c").read_text().split("typedef struct { EpdRect area;", 1)[1]
feedback = "typedef struct { EpdRect area;" + feedback
pico = root / "boards/pico/src/main"
loop = (pico / "app/app_loop.c").read_text()
initial_contact = loop.split("const int tab = ui_nav_hit(touch.x, touch.y);", 1)[1].split("if (err == ESP_OK && pressed", 1)[0]
assert initial_contact.index("play_touch_navigation_feedback(&ctx, tab)") < initial_contact.index("ui_nav_request(&ctx,tab)")
assert "ui_click_feedback_nav_tick" not in loop.split("void app_loop_run(", 1)[1]
play = "static void play_touch_navigation_feedback(" + loop.split("static void play_touch_navigation_feedback(", 1)[1].split("\nbool app_poll_main_navigation", 1)[0]
assert "ui_click_feedback_nav_finish" not in loop.split("static void app_present_impl", 1)[1].split("const bool root_switch", 1)[0]
reader_return = loop.split("static void present_reader_home(", 1)[1].split("\n}", 1)[0]
assert reader_return.count("update_display_area_full_with") == 1 and "update_display_image_gray" not in reader_return
book = (pico / "apps/app_book.c").read_text()
shelf_submit = book.split("else if (shelf_page_turn) {", 1)[1].split("\n    }", 1)[0]
assert "display_main_transition_cancel();" in shelf_submit
assert "update_display_ui_surface(ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT})" in shelf_submit
shelf_input = book.split("static app_redraw_t shelf_turn_page(app_ctx_t *ctx, int direction) {", 1)[1].split("\n}", 1)[0]
assert "return APP_REDRAW_PAGE;" in shelf_input and "APP_REDRAW_AREA" not in shelf_input
assert "shelf_key_paint" not in book
assert '保存阅读线格式' not in book
assert "display_main_normal_waveform(), MODE_GL16, frame, false" in book.split("if (settings_repaint) {", 1)[1].split("\n            }", 1)[0]
dashboard = (pico / "apps/app_dashboard.c").read_text()
open_recent = dashboard.split("if (app_book_request_open_from_home(s_books[i - 1].path))", 1)[1].split("return APP_REDRAW_NONE;", 1)[0]
assert open_recent.index("present_recent_lift") < open_recent.index("ui_nav_request")
files = (pico / "apps/app_files.c").read_text()
overview = files.split("static void refresh_entry_listing(void) {", 1)[1].split("\n}", 1)[0]
assert "if (s_folder >= 0) scan_folder(s_folder);" in overview and "scan_folder(3)" not in overview
widget = pico / "apps/dashboard_widgets.inc"
widget_source = widget.read_text()
clock = "enum { HOME_DOT_GRID = 20 };\n" + widget_source[
    widget_source.index("enum { HOME_DOT_DIGIT_COLUMNS"):widget_source.index("static void dot_clock_digits")]
clock += "\n".join(
    function(name, widget) for name in ("home_dot_square_pitch", "dot_clock_digits", "draw_home_dot_clock_points"))
harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KIIKO_BOARD_METALIO47 0
#include "ui_nav_layout.h"
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define UI_NAV_TAB_ICON_PX 44
#define UI_GRAY_WHITE 0xff
#define UI_GRAY_BLACK 0
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2

typedef struct {int x,y,width,height;} EpdRect;
typedef enum {UI_ICON_HOUSE,UI_ICON_NAV_SHELF_BOOK,UI_ICON_TABLER_FOLDER_UP,
              UI_ICON_HEROICONS_ADJUSTMENTS_HORIZONTAL} ui_icon_t;
typedef enum {APP_NAV_ROUNDED,APP_NAV_SQUARE,APP_NAV_MINIMAL,APP_NAV_STYLE_COUNT} app_nav_style_t;
typedef enum {UI_CLICK_BACK,UI_CLICK_BACK_SMALL,UI_CLICK_NAV} ui_click_kind_t;
enum {EPD_ROT_LANDSCAPE,EPD_ROT_PORTRAIT,EPD_ROT_INVERTED_LANDSCAPE,EPD_ROT_INVERTED_PORTRAIT};
#define UI_TOUCH_SLOP_PX 16
static uint8_t frame[UI_LOCK_WIDTH*UI_LOCK_HEIGHT], idle[sizeof(frame)], previous[sizeof(frame)];
static app_nav_style_t selected_style;
static bool s_back_hint_visible;
static int icon_calls;
static app_nav_style_t app_settings_nav_style(void){return selected_style;}
static uint8_t ui_main_module_gray(void){return 0xe0;}
static uint8_t ui_contrast_gray(uint8_t gray){return gray;}
static bool app_settings_main_fast_refresh(void){return false;}
static int epd_width(void){return UI_LOCK_WIDTH;}
static int epd_height(void){return UI_LOCK_HEIGHT;}
static int epd_rotated_display_width(void){return UI_LOCK_WIDTH;}
static int epd_rotated_display_height(void){return UI_LOCK_HEIGHT;}
static int epd_get_rotation(void){return EPD_ROT_LANDSCAPE;}
static void *heap_caps_malloc(size_t bytes,int caps){assert(caps==3);return malloc(bytes);}
static void heap_caps_free(void *ptr){free(ptr);}
static uint8_t epd_get_pixel(int x,int y,int w,int h,const uint8_t *fb){
    assert(w==UI_LOCK_WIDTH&&h==UI_LOCK_HEIGHT&&x>=0&&y>=0&&x<w&&y<h);
    return fb[y*w+x];
}
static uint8_t ui_read_pixel(const uint8_t *fb,int x,int y){
    return epd_get_pixel(x,y,UI_LOCK_WIDTH,UI_LOCK_HEIGHT,fb)>>4;
}
static void epd_draw_pixel(int x,int y,uint8_t gray,uint8_t *fb){
    assert(x>=0&&y>=0&&x<UI_LOCK_WIDTH&&y<UI_LOCK_HEIGHT);
    fb[y*UI_LOCK_WIDTH+x]=gray&0xf0;
}
static void ui_fill_rect_fast(EpdRect r,uint8_t gray,uint8_t *fb){
    for(int y=r.y;y<r.y+r.height;++y)
        for(int x=r.x;x<r.x+r.width;++x) epd_draw_pixel(x,y,gray,fb);
}
static void epd_fill_rect(EpdRect r,uint8_t gray,uint8_t *fb){ui_fill_rect_fast(r,gray,fb);}
static void ui_fill_round_rect(uint8_t *fb,EpdRect r,int radius,uint8_t gray){
    for(int y=0;y<r.height;++y) for(int x=0;x<r.width;++x){
        const int dx=x<radius?radius-x:x>=r.width-radius?x-(r.width-radius-1):0;
        const int dy=y<radius?radius-y:y>=r.height-radius?y-(r.height-radius-1):0;
        if(dx*dx+dy*dy<=radius*radius) epd_draw_pixel(r.x+x,r.y+y,gray,fb);
    }
}
static void ui_draw_icon(uint8_t *fb,int x,int y,int size,ui_icon_t icon,uint8_t gray){
    assert(gray==UI_GRAY_BLACK && icon<=UI_ICON_HEROICONS_ADJUSTMENTS_HORIZONTAL);
    ++icon_calls;
    // Solid strokes leave their corners available for the captured footer background.
    ui_fill_rect_fast((EpdRect){x-size/4,y-size/4,size/2,size/2},gray,fb);
}
static void ui_image_bw_rect(uint8_t *fb,EpdRect area){(void)fb;(void)area;assert(false);}
static bool clock_twelve;
static bool app_settings_clock_12h(void){return clock_twelve;}
static void epd_fill_circle(int x,int y,int radius,uint8_t gray,uint8_t *fb){
    for(int dy=-radius;dy<=radius;++dy)for(int dx=-radius;dx<=radius;++dx)
        if(dx*dx+dy*dy<=radius*radius) epd_draw_pixel(x+dx,y+dy,gray,fb);
}
"""
clock = '#define ui_rect_union nav_union\n' + clock
contact_harness = r"""
typedef struct {uint8_t *fb; int *hl;} app_ctx_t;
enum EpdDrawError { EPD_DRAW_SUCCESS=0, EPD_DRAW_EMPTY_LINE_QUEUE=1, EPD_DRAW_FAILED_ALLOC=2 };
enum { READ_PICO_BUZZER_NAVIGATION };
static unsigned scanned, failed_scan, sound_count, recovery_count;
static int active_tab;
static bool app_settings_sound_feedback(void){return true;}
static void read_pico_buzzer_feedback_play(int type){assert(type==READ_PICO_BUZZER_NAVIGATION);++sound_count;}
static int64_t esp_timer_get_time(void){return (int64_t)scanned*65000;}
static void test_log(const char *fmt,...){(void)fmt;}
#define ESP_LOGI(tag, ...) test_log(__VA_ARGS__)
static void guard_draw_result(int *hl, enum EpdDrawError result){(void)hl;assert(result==EPD_DRAW_FAILED_ALLOC);}
static void display_request_full_refresh(void){++recovery_count;}
static enum EpdDrawError update_display_nav_feedback(int *hl,EpdRect area){
    (void)hl;
    assert(area.x>=active_tab*UI_LOCK_WIDTH/4 && area.x+area.width<=(active_tab+1)*UI_LOCK_WIDTH/4);
    ++scanned;
    assert((scanned==1)==ui_click_feedback_nav_pending());
    assert((scanned==2)==!memcmp(frame,idle,sizeof(frame)));
    return scanned==failed_scan ? EPD_DRAW_FAILED_ALLOC : EPD_DRAW_SUCCESS;
}
"""
checks = r"""
static void only_dirty_changed(EpdRect area) {
    bool changed=false;
    for(int y=0;y<UI_LOCK_HEIGHT;++y) for(int x=0;x<UI_LOCK_WIDTH;++x) {
        if (frame[y*UI_LOCK_WIDTH+x]==previous[y*UI_LOCK_WIDTH+x]) continue;
        assert(x>=area.x && x<area.x+area.width && y>=area.y && y<area.y+area.height);
        assert(frame[y*UI_LOCK_WIDTH+x] < previous[y*UI_LOCK_WIDTH+x]);
        changed=true;
    }
    assert(changed);
}
int main(void){
    const int bar_y=UI_NAV_TOP+52;
    for(selected_style=APP_NAV_ROUNDED;selected_style<APP_NAV_STYLE_COUNT;++selected_style) {
        memset(frame,0x30,sizeof(frame));
        icon_calls=0;
        ui_click_feedback_reset();
        ui_click_feedback_begin(frame);
        ui_nav_draw(frame,1);
        assert(icon_calls==4);
        const uint8_t background=selected_style==APP_NAV_MINIMAL?0xf0:0xe0;
        const uint8_t edge=selected_style==APP_NAV_SQUARE?0xe0:0xf0;
        assert(frame[bar_y*UI_LOCK_WIDTH]==edge && frame[bar_y*UI_LOCK_WIDTH+342]==background);
        for (int x = 0; x < UI_LOCK_WIDTH; ++x) {
            assert(frame[(UI_NAV_TOP + 7)*UI_LOCK_WIDTH + x] == 0xf0);
            assert(frame[(UI_LOCK_HEIGHT - 1)*UI_LOCK_WIDTH + x] == edge);
        }
        for(int i=0;i<4;++i) assert(frame[bar_y*UI_LOCK_WIDTH+(i*2+1)*UI_LOCK_WIDTH/8]==0);
        memcpy(idle,frame,sizeof(frame));
        ui_nav_draw(frame,3);
        assert(!memcmp(frame,idle,sizeof(frame)));

        EpdRect dirty;
        ui_click_feedback_nav_request(1);
        memcpy(previous,frame,sizeof(frame));
        assert(ui_click_feedback_nav_tick(frame,100,&dirty) && ui_click_feedback_nav_pending());
        assert(dirty.x>=UI_LOCK_WIDTH/4 && dirty.x+dirty.width<=UI_LOCK_WIDTH/2);
        only_dirty_changed(dirty);
        assert(ui_click_feedback_nav_finish(frame,&dirty) && !ui_click_feedback_nav_pending());
        assert(!memcmp(frame,idle,sizeof(frame)));

        ui_click_feedback_nav_request(0);
        assert(ui_click_feedback_nav_tick(frame,220,&dirty));
        ui_click_feedback_nav_request(3);
        assert(ui_click_feedback_nav_tick(frame,230,&dirty));
        assert(ui_click_feedback_nav_finish(frame,&dirty));
        assert(!memcmp(frame,idle,sizeof(frame)));
        app_ctx_t ctx={.fb=frame};
        for(active_tab=0;active_tab<4;++active_tab) {
            scanned=0;const unsigned sounds=sound_count;
            play_touch_navigation_feedback(&ctx,active_tab);
            assert(scanned==2&&sound_count==sounds+1&&!ui_click_feedback_nav_pending());
            assert(!memcmp(frame,idle,sizeof(frame)));
        }
        active_tab=2;
        for(failed_scan=1;failed_scan<=2;++failed_scan) {
            scanned=0;const unsigned recoveries=recovery_count;
            play_touch_navigation_feedback(&ctx,active_tab);
            assert(scanned==failed_scan&&recovery_count==recoveries+1&&!ui_click_feedback_nav_pending());
            assert(!memcmp(frame,idle,sizeof(frame)));
        }
        failed_scan=0;
    }
    ui_click_feedback_reset();
    puts("PASS: every bottom tab makes two bounded scans per contact, including the selected tab and failed draws");

    for(int pair=0;pair<=1;++pair) {
        const EpdRect card=pair?(EpdRect){350,134,298,364}:(EpdRect){132,100,420,432};
        memset(frame,0xe0,sizeof(frame));
        memset(idle,0xe0,sizeof(idle));
        draw_home_dot_clock_points(frame,card,150,150,true);
        memcpy(previous,frame,sizeof(frame));
        EpdRect dirty=draw_home_dot_clock_points(frame,card,151,150,false);
        assert(dirty.width>0&&dirty.x>=card.x+card.width/2&&dirty.y>=card.y+card.height/2);
        for(int y=0;y<UI_LOCK_HEIGHT;++y)for(int x=0;x<UI_LOCK_WIDTH;++x) {
            const unsigned i=y*UI_LOCK_WIDTH+x;
            if(frame[i]==previous[i])continue;
            assert(x>=dirty.x&&x<dirty.x+dirty.width&&y>=dirty.y&&y<dirty.y+dirty.height);
            assert((frame[i]==0&&previous[i]==0xb0)||(frame[i]==0xb0&&previous[i]==0));
        }
        draw_home_dot_clock_points(idle,card,151,151,true);
        assert(!memcmp(frame,idle,sizeof(frame)));
        assert(!draw_home_dot_clock_points(frame,card,151,151,false).width);
        const int64_t values[][2]={{959,960},{-1,151},{239,240}};
        for(unsigned i=0;i<sizeof(values)/sizeof(values[0]);++i) {
            memset(frame,0xe0,sizeof(frame));memset(idle,0xe0,sizeof(idle));
            draw_home_dot_clock_points(frame,card,values[i][0],values[i][0],true);
            assert(draw_home_dot_clock_points(frame,card,values[i][1],values[i][0],false).width);
            draw_home_dot_clock_points(idle,card,values[i][1],values[i][1],true);
            assert(!memcmp(frame,idle,sizeof(frame)));
        }
    }
    unsigned hour[4];
    dot_clock_digits(540,hour);assert(hour[0]==1&&hour[1]==7);
    clock_twelve=true;dot_clock_digits(540,hour);assert(hour[0]==0&&hour[1]==5);
    puts("PASS: single and paired clocks change only altered dots, including midnight and first time sync");
}
"""
with tempfile.TemporaryDirectory(prefix="pico-nav-") as directory:
    app = Path(directory) / "test.c"
    app.write_text(harness + nav + feedback + clock + contact_harness + play + checks)
    binary = app.with_suffix("")
    subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror","-fsanitize=address,undefined",
                    "-I",str(root/"main/ui"),str(app),"-o",str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
