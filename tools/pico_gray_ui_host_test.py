#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Check the real PICO input and shelf-style present routes without a panel."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
PICO = ROOT / "boards/pico/src/main"
SETTINGS = PICO / "apps/app_device_settings.c"
KEYBOARD = PICO / "ui/ui_keyboard.c"
present = function("settings_present", SETTINGS)
start = present.index("    if (redraw == APP_REDRAW_AREA && s_scroll_present_pending &&")
end = present.index("    if (s_page != SETTINGS_UPGRADE)", start)
routes = "\n".join((
    *(function(name, KEYBOARD) for name in ("ui_keyboard_idle_tick", "include_area",
                                             "ui_keyboard_update", "ui_keyboard_present")),
    function("scroll_gesture", SETTINGS),
    function("settings_scroll_settle", SETTINGS),
    "static bool present_scroll(app_ctx_t *ctx, app_redraw_t redraw) {\n" + present[start:end] +
    "    return false;\n}\n",
))
harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "ui_gesture.h"

typedef struct {int x,y,width,height;} EpdRect;
typedef struct {int unused;} EpdiyHighlevelState;
typedef struct {bool field, settle, layout; EpdRect area, opening, fast_field;} ui_keyboard_update_t;
typedef struct {int unused;} ui_text_edit_t;
typedef enum {UI_KEYBOARD_NONE, UI_KEYBOARD_CHANGED} ui_keyboard_result_t;
typedef struct {int unused;} EpdWaveform;
typedef enum {APP_REDRAW_NONE,APP_REDRAW_AREA,APP_REDRAW_PAGE,APP_REDRAW_FULL} app_redraw_t;
typedef enum {E0470_TURN_BTT} e0470_turn_dir_t;
enum EpdDrawError {EPD_DRAW_SUCCESS};
enum EpdDrawMode {MODE_DU,MODE_GL16};
enum {SETTINGS_MAIN,SETTINGS_BLUETOOTH,SETTINGS_BLE_SCAN,SETTINGS_SHELF_STYLE,
      SETTINGS_SYSTEM_FONT,SETTINGS_WALLPAPER,SETTINGS_AVATAR};
enum {UI_LOCK_WIDTH=684,UI_LOCK_HEIGHT=1216,UI_NAV_TOP=1096};
static bool s_scroll_drag_consumed,s_scroll_present_pending;
static int s_page=SETTINGS_SHELF_STYLE;
static EpdWaveform E0470_FOLLOW_WAVEFORM, E0470_FULL_WAVEFORM, scroll_wave;
static unsigned native,follow,settled,animated,painted;
static EpdRect last;
enum {DIRTY_FIELD=1,DIRTY_WORDS=2,DIRTY_LAYOUT=4,DIRTY_SETTLE=8};
enum {WORDS_SETTLE_CHANGES=6,WORDS_SETTLE_IDLE_MS=700};
static ui_text_edit_t editor, *s_edit=&editor;
static bool s_visible=true, s_delete_hold, s_opening;
static unsigned s_dirty, s_word_updates;
static EpdRect s_field_settle_area;
static int64_t s_words_idle_since=-1;

static EpdRect ui_rect_union(EpdRect a,EpdRect b){
    int x=a.x<b.x?a.x:b.x, y=a.y<b.y?a.y:b.y;
    int right=a.x+a.width>b.x+b.width?a.x+a.width:b.x+b.width;
    int bottom=a.y+a.height>b.y+b.height?a.y+a.height:b.y+b.height;
    return (EpdRect){x,y,right-x,bottom-y};
}
static EpdRect panel_area(int top){return (EpdRect){0,top,684,1216-top};}
static EpdRect words_area(int top){return (EpdRect){0,top,684,114};}
static void ui_clear_rect_fast(uint8_t *fb,EpdRect field){(void)fb;(void)field;}
static void ui_keyboard_draw_field(uint8_t *fb,const ui_text_edit_t *edit,EpdRect field,int px,bool masked,const char *ext){
    (void)fb;(void)edit;(void)field;(void)px;(void)masked;(void)ext;
}
static void ui_keyboard_draw(uint8_t *fb,int top){(void)fb;(void)top;}
static void paint_words(uint8_t *fb,int top){(void)fb;(void)top;}

#define RECORD(name) do { (void)hl; ++name; last=area; return EPD_DRAW_SUCCESS; } while(0)
static enum EpdDrawError update_display_ui_surface(void *hl,EpdRect area){RECORD(native);}
static enum EpdDrawError update_display_main_turn(void *hl,EpdRect area,e0470_turn_dir_t dir){
    assert(dir==E0470_TURN_BTT);RECORD(animated);
}
static enum EpdDrawError update_display_reader_area(void *hl,const EpdWaveform *wave,enum EpdDrawMode mode,EpdRect area,bool full){
    if (full) {
        assert(wave==&E0470_FULL_WAVEFORM&&mode==MODE_GL16);RECORD(settled);
    }
    assert(wave==&E0470_FOLLOW_WAVEFORM&&mode==MODE_DU&&!full);RECORD(follow);
}
static enum EpdDrawError update_display_area_diff_with(void *hl,const EpdWaveform *wave,enum EpdDrawMode mode,EpdRect area){
    assert(wave==&scroll_wave&&mode==MODE_GL16);RECORD(follow);
}
static void guard_draw_result(void *hl,enum EpdDrawError result){(void)hl;assert(result==EPD_DRAW_SUCCESS);}
static void display_main_transition_cancel(void){}
static void render(app_ctx_t *ctx,uint8_t *fb){(void)ctx;(void)fb;++painted;}
static const EpdWaveform *display_settings_scroll_waveform(void){return &scroll_wave;}
static int settings_viewport_end(void){return UI_NAV_TOP;}
static int settings_content_end(void){return 1088;}
typedef struct {int font_title;} system_font_layout_t;
static system_font_layout_t system_font_layout(void){return (system_font_layout_t){.font_title=190};}
"""
checks = r"""
static void keyboard(void) {
    const EpdRect input={36,243,612,82};
    const int top=656;
    s_dirty=DIRTY_FIELD;
    ui_keyboard_update_t update=ui_keyboard_update(NULL,top,input,28,false,NULL,true);
    ui_keyboard_present(NULL,&update);
    assert(native==1 && !follow && last.y==243 && !update.area.width);
    s_dirty=DIRTY_FIELD|DIRTY_WORDS;
    update=ui_keyboard_update(NULL,top,input,28,false,NULL,false);
    ui_keyboard_present(NULL,&update);
    assert(native==1 && follow==1 && last.y==243 && last.y+last.height==770);
    assert(ui_keyboard_idle_tick(false,100)==UI_KEYBOARD_NONE);
    assert(ui_keyboard_idle_tick(true,799)==UI_KEYBOARD_NONE);
    assert(ui_keyboard_idle_tick(false,800)==UI_KEYBOARD_NONE);
    s_delete_hold=true;
    assert(ui_keyboard_idle_tick(false,1600)==UI_KEYBOARD_NONE);
    s_delete_hold=false;
    assert(ui_keyboard_idle_tick(false,1601)==UI_KEYBOARD_NONE);
    assert(ui_keyboard_idle_tick(false,2300)==UI_KEYBOARD_NONE);
    assert(ui_keyboard_idle_tick(false,2301)==UI_KEYBOARD_CHANGED);
    update=ui_keyboard_update(NULL,top,input,28,false,NULL,false);
    ui_keyboard_present(NULL,&update);
    assert(settled==1 && follow==1 && last.y==input.y && last.height==input.height);

    for (int i=0;i<5;++i) {
        s_dirty=DIRTY_WORDS;
        update=ui_keyboard_update(NULL,top,input,28,false,NULL,false);
        ui_keyboard_present(NULL,&update);
        assert(!update.area.width && last.y==top && last.height==114);
    }
    assert(ui_keyboard_idle_tick(false,3000)==UI_KEYBOARD_NONE);
    assert(ui_keyboard_idle_tick(false,3700)==UI_KEYBOARD_CHANGED);
    update=ui_keyboard_update(NULL,top,input,28,false,NULL,false);
    ui_keyboard_present(NULL,&update);
    assert(settled==2 && follow==6 && last.y==top && last.height==114);
    s_dirty=DIRTY_LAYOUT;
    update=ui_keyboard_update(NULL,top,input,28,false,NULL,false);
    ui_keyboard_present(NULL,&update);
    assert(native==2 && !animated && last.y==top);
    s_opening=true;
    s_dirty=DIRTY_FIELD|DIRTY_LAYOUT;
    update=ui_keyboard_update(NULL,top,input,28,false,NULL,true);
    ui_keyboard_present(NULL,&update);
    assert(native==3 && animated==1 && follow==6);
}
static void shelf(void) {
    bool handled;
    cst836u_touch_t touch={.touched=true};
    app_ctx_t ctx={.touch=&touch};
    ui_gesture_event_t drag={.type=UI_GESTURE_PRESS,.x0=300,.y0=700,.x=300,.y=700};
    int offset=0;
    assert(scroll_gesture(&drag,&offset,250,&handled)==APP_REDRAW_NONE);
    drag.type=UI_GESTURE_MOVE;drag.y=480;
    assert(scroll_gesture(&drag,&offset,250,&handled)==APP_REDRAW_NONE && handled && offset==0);
    assert(!s_scroll_present_pending && !painted);
    touch.touched=false;drag.type=UI_GESTURE_SWIPE_U;
    assert(scroll_gesture(&drag,&offset,250,&handled)==APP_REDRAW_AREA && offset==220);
    assert(present_scroll(&ctx,APP_REDRAW_AREA));
    assert(painted==1 && native==4 && follow==6);
    assert(last.y==242 && last.height==1096-242 && last.width==684);
    assert(!present_scroll(&ctx,APP_REDRAW_AREA));
    drag.type=UI_GESTURE_SWIPE_D;drag.y=1000;
    assert(scroll_gesture(&drag,&offset,250,&handled)==APP_REDRAW_AREA && offset==0);
    assert(present_scroll(&ctx,APP_REDRAW_AREA));
    drag.type=UI_GESTURE_SWIPE_U;drag.y0=241;drag.y=50;
    assert(scroll_gesture(&drag,&offset,250,&handled)==APP_REDRAW_NONE && offset==0);
    assert(painted==2 && native==5 && follow==6);
}
int main(void) {
    keyboard();
    shelf();
    app_ctx_t ctx={0};
    s_page=SETTINGS_SYSTEM_FONT;s_scroll_present_pending=true;
    assert(present_scroll(&ctx,APP_REDRAW_AREA));
    assert(last.y==190&&last.y+last.height==UI_LOCK_HEIGHT);
    s_page=SETTINGS_WALLPAPER;s_scroll_present_pending=true;
    assert(present_scroll(&ctx,APP_REDRAW_AREA));
    assert(last.y==190&&last.y+last.height==UI_LOCK_HEIGHT);
    puts("PASS: typing gets one FOLLOW scan, pause settles only the field or word strip, and layout/picker gray paths stay local");
}
"""
with tempfile.TemporaryDirectory(prefix="pico-gray-ui-") as directory:
    source = Path(directory) / "routes.c"
    binary = source.with_suffix("")
    source.write_text(harness + routes + checks)
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-I", str(ROOT / "tools/ui_gesture_stubs"), "-I", str(ROOT / "main/ui"),
                    str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
