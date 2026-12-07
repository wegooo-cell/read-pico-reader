#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Check the packed fast margin preview and its drag/commit lifecycle."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
book = root / "boards/pico/src/main/apps/app_book.c"
source = book.read_text()
present = function("present", book)
assert "&E0470_FOLLOW_WAVEFORM" in present.split("s_margin_drag.editing", 1)[1].split("return true;", 1)[0]
assert "MODE_GC16" in present.split("s_margin_drag.settle_area.width", 1)[1].split("return true;", 1)[0]

harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { UI_LOCK_WIDTH=684, UI_LOCK_HEIGHT=1216, UI_GRAY_WHITE=255 };
enum { MALLOC_CAP_SPIRAM=1, MALLOC_CAP_8BIT=2, BOOK_PREP_RESERVE=1024*1024 };
enum { READER_EDGE_LEFT, READER_EDGE_RIGHT, READER_EDGE_TOP, READER_EDGE_BOTTOM };
enum { UI_GESTURE_PRESS, UI_GESTURE_MOVE, UI_GESTURE_TAP, UI_GESTURE_LONG_PRESS, UI_GESTURE_CANCEL, UI_GESTURE_SWIPE_R };
typedef enum { APP_REDRAW_NONE, APP_REDRAW_AREA, APP_REDRAW_PAGE } app_redraw_t;
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {int type,x,y,x0,y0;} ui_gesture_event_t;
typedef struct {int count;} touch_t;
typedef struct {uint8_t *back_fb;} display_t;
typedef struct {int64_t now_ms;bool released,consumed;touch_t *touch;uint8_t *fb;display_t *hl;} app_ctx_t;
static const int s_px=30;
static uint32_t s_reader_edges=0x10101010;
static int s_reader_panel;
enum {READER_PANEL_LAYOUT_SETTINGS};
static EpdRect s_area;
static uint8_t front[UI_LOCK_WIDTH*UI_LOCK_HEIGHT/2], back[sizeof(front)];
static unsigned captures, paints, commits, fallbacks;
static bool low_memory, status;
static unsigned reader_edge(uint32_t edges,int side){return (edges>>(side*8))&255;}
static unsigned reader_edge_limit(int side){(void)side;return 100;}
static bool reader_immersive(void){return true;}
static EpdRect ui_pico_reader_body(bool immersive,uint32_t edges){
    assert(immersive);
    const int x=reader_edge(edges,0), y=22+reader_edge(edges,2);
    return (EpdRect){x,y,684-x-(int)reader_edge(edges,1),1216-y-22-(int)reader_edge(edges,3)};
}
static EpdRect body_rect(void){return ui_pico_reader_body(true,s_reader_edges);}
static EpdRect ui_rotate_rect_to_fb(EpdRect area){return area;}
static EpdRect reader_layout_back_rect(void){return (EpdRect){514,1170,112,46};}
static int epd_width(void){return UI_LOCK_WIDTH;}
static size_t fb_bytes(void){return sizeof(front);}
static bool ui_status_visible(uint8_t *fb){assert(fb==front);return status;}
static void ui_status_mark_visible(uint8_t *fb){status=fb!=NULL;}
static bool ui_rect_hit(EpdRect r,int x,int y){return x>=r.x&&y>=r.y&&x<r.x+r.width&&y<r.y+r.height;}
static EpdRect ui_rect_union(EpdRect a,EpdRect b){
    if(!a.width)return b;
    if(!b.width)return a;
    const int x=a.x<b.x?a.x:b.x, y=a.y<b.y?a.y:b.y;
    const int right=a.x+a.width>b.x+b.width?a.x+a.width:b.x+b.width;
    const int bottom=a.y+a.height>b.y+b.height?a.y+a.height:b.y+b.height;
    return (EpdRect){x,y,right-x,bottom-y};
}
static size_t heap_caps_get_free_size(uint32_t caps){assert(caps==3);return low_memory?0:2*BOOK_PREP_RESERVE;}
static void *heap_caps_malloc(size_t size,uint32_t caps){assert(caps==3);return malloc(size);}
static void pixel(uint8_t *fb,int stride,int x,int y,int gray){
    const unsigned shift=(x&1)*4;
    uint8_t *b=fb+y*stride+x/2;
    *b=(*b&~(15u<<shift))|gray<<shift;
}
static int shade(const uint8_t *fb,int stride,int x,int y){return (fb[y*stride+x/2]>>((x&1)*4))&15;}
static bool app_book_render_lock_background(uint8_t *fb){
    ++captures;status=false;memset(fb,255,sizeof(front));
    for(int y=160;y<168;++y)for(int x=64;x<72;++x)pixel(fb,342,x,y,0);
    return true;
}
static void ui_fill_rect_fast(EpdRect r,int gray,uint8_t *fb){
    for(int y=r.y;y<r.y+r.height;++y)for(int x=r.x;x<r.x+r.width;++x)pixel(fb,342,x,y,gray>>4);
}
static void draw_reader_margins(uint8_t *fb){assert(fb==front);++paints;}
static void render(app_ctx_t *ctx,uint8_t *fb){assert(ctx->fb==fb);++fallbacks;}
static app_redraw_t reader_margin_edit_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev){
    (void)ctx;(void)ev;return APP_REDRAW_NONE;
}
static int app_settings_book_line_spacing(void){return 150;}
static int app_settings_book_paragraph_spacing(void){return 50;}
static app_redraw_t apply_reader_layout(app_ctx_t *ctx,int px,int line,int para,uint32_t edges){
    (void)ctx;assert(px==30&&line==150&&para==50);s_reader_edges=edges;++commits;return APP_REDRAW_PAGE;
}
"""
state = source.split("static int s_reader_preview_px, s_reader_preview_line, s_reader_preview_para;", 1)[1]
state = state.split("static int s_reader_preview_tracking;", 1)[0]
functions = "\n".join(function(name, book) for name in (
    "reader_margin_border", "reader_margin_handle", "reader_margin_with_value",
    "reader_margin_capture_bits", "reader_margin_preview_capture", "reader_margin_preview_blit",
    "reader_margin_preview_release", "reader_margin_back", "reader_margin_gesture",
))
checks = r"""
int main(void) {
    uint8_t packed[4*4], bits[2], scaled[8*8];
    memset(packed,255,sizeof(packed));memset(scaled,255,sizeof(scaled));
    pixel(packed,4,1,1,6);pixel(packed,4,3,1,10);pixel(packed,4,2,2,0);
    reader_margin_capture_bits(bits,packed,4,(EpdRect){1,1,3,2});
    assert(bits[0]==0x80&&bits[1]==0x40);
    reader_margin_preview_blit(scaled,8,(EpdRect){3,1,6,4},bits,(EpdRect){1,1,3,2});
    assert(shade(scaled,8,3,1)==0&&shade(scaled,8,4,2)==0&&shade(scaled,8,5,2)==15);
    assert(shade(scaled,8,5,3)==0&&shade(scaled,8,6,4)==0&&shade(scaled,8,2,1)==15);

    memset(back,255,sizeof(back));memset(front,255,sizeof(front));status=true;
    display_t disp={back};touch_t touch={1};
    app_ctx_t ctx={.now_ms=100,.touch=&touch,.fb=front,.hl=&disp};
    ui_gesture_event_t ev={UI_GESTURE_PRESS,53,608,53,608};
    s_margin_drag.drawn=s_reader_edges;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_NONE&&s_margin_drag.side==READER_EDGE_LEFT);
    ev.type=UI_GESTURE_MOVE;ev.x=77;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_AREA&&status&&captures==1&&paints==1&&!commits);
    assert(reader_edge(s_margin_drag.drawn,READER_EDGE_LEFT)==40&&shade(front,342,90,163)==0);
    ctx.now_ms=108;ev.x=89;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_NONE&&paints==1);
    ctx.now_ms=116;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_AREA&&captures==1&&paints==2&&!commits);
    ev.type=UI_GESTURE_SWIPE_R;ev.x=100;ctx.released=true;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&commits==1&&!s_margin_drag.preview_bits);
    assert(reader_edge(s_reader_edges,READER_EDGE_LEFT)==63&&s_margin_drag.settle_area.width>0);
    s_margin_drag.settle_area=(EpdRect){0};

    ctx.released=false;ctx.now_ms=250;ev=(ui_gesture_event_t){UI_GESTURE_PRESS,100,608,100,608};
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_NONE);
    ev.type=UI_GESTURE_MOVE;ev.x=125;low_memory=true;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_AREA&&fallbacks==1&&!s_margin_drag.preview_bits);
    ev.type=UI_GESTURE_CANCEL;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&commits==1&&s_margin_drag.drawn==s_reader_edges);
    puts("PASS: odd packed coordinates, scaled text, one snapshot per drag, final release, and low-memory cancel");
}
"""
with tempfile.TemporaryDirectory(prefix="pico-margin-follow-") as directory:
    unit = Path(directory) / "test.c"
    program = unit.with_suffix("")
    unit.write_text("\n".join((harness, state, functions, checks)))
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(unit), "-o", str(program)], check=True)
    subprocess.run([str(program)], check=True)
