#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Check frozen reader pixels, movable edges and suggested versus manual margins."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
book = root / "boards/pico/src/main/apps/app_book.c"
source = book.read_text()
present = function("present", book)
assert "&E0470_FOLLOW_WAVEFORM" in present.split("s_margin_drag.editing", 1)[1].split("return true;", 1)[0]
assert "entering ? update_display_pico_reader_gray(ctx->hl, frame, true)" in present
assert "update_display_pico_reader_gray(ctx->hl, frame, false)" not in present.split("if (s_margin_du_visible", 1)[1].split("return true;", 1)[0]
assert "update_display_pico_reader_gray(ctx->hl, frame, true)" in present.split("if (s_margin_du_visible", 1)[1].split("return true;", 1)[0]
assert "s_presented_panel = s_reader_panel" in present.split("if (s_margin_du_visible", 1)[1].split("return true;", 1)[0]

harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { UI_LOCK_WIDTH=684, UI_LOCK_HEIGHT=1216, UI_GRAY_WHITE=255, UI_GRAY_BLACK=0 };
enum { MALLOC_CAP_SPIRAM=1, MALLOC_CAP_8BIT=2, BOOK_PREP_RESERVE=1024*1024 };
enum { READER_EDGE_LEFT, READER_EDGE_RIGHT, READER_EDGE_TOP, READER_EDGE_BOTTOM };
enum { UI_GESTURE_PRESS, UI_GESTURE_MOVE, UI_GESTURE_TAP, UI_GESTURE_LONG_PRESS, UI_GESTURE_CANCEL, UI_GESTURE_SWIPE_R };
typedef enum { APP_REDRAW_NONE, APP_REDRAW_AREA, APP_REDRAW_PAGE } app_redraw_t;
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {int type,x,y,x0,y0;} ui_gesture_event_t;
typedef struct {int count;} touch_t;
typedef struct {int64_t now_ms;bool released,consumed;touch_t *touch;uint8_t *fb;} app_ctx_t;
static const int s_px=30;
static uint32_t s_reader_edges=0x10101010;
static int s_reader_panel;
enum {READER_PANEL_NONE, READER_PANEL_BACKGROUND_PREVIEW, READER_PANEL_MARGINS};
static EpdRect s_background_preview_frame;
static char s_background_preview_notice[96];
static uint32_t s_background_preview_edges;
static bool s_background_show_frame;
static EpdRect s_area;
static uint8_t front[UI_LOCK_WIDTH*UI_LOCK_HEIGHT/2];
static unsigned captures, paints, commits, renders, backgrounds, generation;
static size_t s_page;
static bool low_memory;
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
static int epd_height(void){return UI_LOCK_HEIGHT;}
static unsigned book_layout_generation(void){return generation;}
static void invalidate_prep(void){}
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
static void ui_clear_page(uint8_t *fb){memset(fb,255,sizeof(front));}
static void draw_reader_page_content(uint8_t *fb,bool bg){
    assert(!bg);++captures;ui_clear_page(fb);
    for(int y=160;y<168;++y)for(int x=64;x<72;++x)pixel(fb,342,x,y,0);
}
static void ui_reader_background_paint(uint8_t *fb,EpdRect area,bool blend){
    assert(area.width==684&&area.height==1216&&blend);
    pixel(fb,342,8,7,7);++backgrounds;
}
static void ui_fill_rect_fast(EpdRect r,int gray,uint8_t *fb){
    for(int y=r.y;y<r.y+r.height;++y)for(int x=r.x;x<r.x+r.width;++x)pixel(fb,342,x,y,gray>>4);
}
static EpdRect reader_margin_handle(EpdRect body,int side);
static void draw_reader_margin_handle(uint8_t *fb,EpdRect body,int side){
    assert(fb==front);
    ++paints;
    ui_fill_rect_fast(reader_margin_handle(body,side),UI_GRAY_BLACK,fb);
}
static void ui_image_bw_rect(uint8_t *fb,EpdRect r){
    for(int y=r.y;y<r.y+r.height;++y)for(int x=r.x;x<r.x+r.width;++x)
        pixel(fb,342,x,y,shade(fb,342,x,y)<8?0:15);
}
static void ui_nav_draw_reader_back_key(uint8_t *fb){assert(fb==front);}
static void copy_text(char *dest,size_t n,const char *src){snprintf(dest,n,"%s",src);}
static const EpdRect reader_margin_input={60,460,564,78}, reader_margin_input_hint={60,548,564,50};
static const EpdRect reader_margin_confirm={54,991,576,58};
static EpdRect reader_numeric_key_rect(int key){return (EpdRect){100+100*(key%3),620+70*(key/3),80,60};}
static void render(app_ctx_t *ctx,uint8_t *fb){assert(ctx->fb==fb);++renders;}
static int app_settings_book_line_spacing(void){return 150;}
static int app_settings_book_paragraph_spacing(void){return 50;}
static app_redraw_t apply_reader_layout(app_ctx_t *ctx,int px,int line,int para,uint32_t edges){
    (void)ctx;assert(px==30&&line==150&&para==50);s_reader_edges=edges;++commits;++generation;return APP_REDRAW_PAGE;
}
"""
samples = source.split("static int s_reader_preview_px, s_reader_preview_line, s_reader_preview_para;", 1)[1]
state = samples.split("static int s_reader_preview_tracking;", 1)[0]
names = (
    "reader_edges_set", "reader_background_detect", "reader_margin_edges", "reader_margin_body",
    "reader_margin_border", "reader_margin_handle", "reader_margin_capture_bits",
    "reader_margin_preview_capture", "reader_margin_preview_blit", "reader_margin_preview_release",
    "reader_margin_capture_drag_base", "reader_margin_restore_drag_area",
    "draw_reader_preview_page", "reader_margin_open", "reader_margin_back", "reader_margin_commit",
    "reader_margin_edit_gesture", "reader_margin_gesture",
)
functions = "\n".join(function(name, book) for name in names)
checks = r"""
static void exercise_side(app_ctx_t *ctx,int side,int delta) {
    const EpdRect body=reader_margin_body(s_reader_edges);
    const EpdRect handle=reader_margin_handle(body,side);
    const int x=handle.x+handle.width/2,y=handle.y+handle.height/2;
    ui_gesture_event_t ev={UI_GESTURE_PRESS,x,y,x,y};
    ctx->released=false;
    assert(reader_margin_gesture(ctx,&ev)==APP_REDRAW_NONE&&s_margin_drag.side==side);
    ev.type=UI_GESTURE_MOVE;
    if(side<READER_EDGE_TOP)ev.x+=delta;else ev.y+=delta;
    const unsigned before=commits,panels=paints,draws=captures;
    assert(reader_margin_gesture(ctx,&ev)==APP_REDRAW_AREA);
    assert(captures==draws&&commits==before&&paints==panels+1);
    assert(side<READER_EDGE_TOP?s_area.width<=76+abs(delta):s_area.height<=54+abs(delta));
    assert(shade(front,342,65,163)==0&&shade(front,342,8,7)==0);
    ctx->now_ms+=8;
    int *axis=side<READER_EDGE_TOP?&ev.x:&ev.y;
    const int target=*axis+(delta<0?-6:6);
    *axis=target;
    assert(reader_margin_gesture(ctx,&ev)==APP_REDRAW_NONE&&paints==panels+1);
    ctx->now_ms+=8;
    assert(reader_margin_gesture(ctx,&ev)==APP_REDRAW_AREA&&paints==panels+2&&commits==before);
    ctx->released=true; ev.type=UI_GESTURE_SWIPE_R;
    const int previous=reader_edge(s_reader_edges,side);
    assert(reader_margin_gesture(ctx,&ev)==APP_REDRAW_PAGE&&commits==before+1);
    assert((int)reader_edge(s_reader_edges,side)==previous+abs(delta)+6);
}
int main(void) {
    uint8_t packed[4*4], bits[2], scaled[8*8];
    memset(packed,255,sizeof(packed));memset(scaled,255,sizeof(scaled));
    pixel(packed,4,1,1,6);pixel(packed,4,3,1,10);pixel(packed,4,2,2,0);
    reader_margin_capture_bits(bits,packed,4,(EpdRect){1,1,3,2});
    assert(bits[0]==0x80&&bits[1]==0x40);
    reader_margin_preview_blit(scaled,8,(EpdRect){3,1,6,4},bits,(EpdRect){1,1,3,2});
    assert(shade(scaled,8,3,1)==0&&shade(scaled,8,4,2)==0&&shade(scaled,8,5,2)==15);
    assert(shade(scaled,8,5,3)==0&&shade(scaled,8,6,4)==0&&shade(scaled,8,2,1)==15);
    touch_t touch={1};
    app_ctx_t ctx={.now_ms=100,.touch=&touch,.fb=front};
    for(int side=0;side<4;++side){
        s_reader_edges=0x10101010;
        assert(reader_margin_open(false)==APP_REDRAW_PAGE);
        draw_reader_page_content(front,false);
        ui_reader_background_paint(front,(EpdRect){0,0,684,1216},true);
        reader_margin_capture_drag_base(front);
        assert(s_margin_drag.drag_base&&shade(front,342,65,163)==0);
        exercise_side(&ctx,side,(side&1)?-24:24);
    }
    // Restore odd physical boundaries without touching the adjacent live framebuffer pixels.
    pixel(front,342,63,163,0);pixel(front,342,64,163,15);pixel(front,342,65,163,15);
    reader_margin_restore_drag_area(front,(EpdRect){64,163,1,1});
    assert(shade(front,342,63,163)==0&&shade(front,342,64,163)==0&&shade(front,342,65,163)==15);
    reader_margin_restore_drag_area(front,(EpdRect){65,163,1,1});
    assert(shade(front,342,65,163)==0&&shade(front,342,66,163)==0);

    low_memory=true;
    assert(reader_margin_open(false)==APP_REDRAW_PAGE);
    reader_margin_capture_drag_base(front);
    assert(!s_margin_drag.drag_base);
    const EpdRect handle=reader_margin_handle(reader_margin_body(s_reader_edges),READER_EDGE_LEFT);
    const int x=handle.x+38;
    ctx.released=false;ctx.now_ms=400;
    ui_gesture_event_t ev={UI_GESTURE_PRESS,x,608,x,608};
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_NONE);
    ev.type=UI_GESTURE_MOVE;ev.x+=20;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_NONE&&!renders&&commits==4);
    ev.type=UI_GESTURE_SWIPE_R;ctx.released=true;
    assert(reader_margin_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&commits==5);
    low_memory=false;

    s_background_preview_frame=(EpdRect){64,106,540,970};
    s_background_preview_edges=0;
    assert(reader_background_detect()==APP_REDRAW_PAGE&&s_background_show_frame);
    assert(reader_edge(s_background_preview_edges,0)==64&&reader_edge(s_background_preview_edges,1)==80);
    assert(reader_edge(s_background_preview_edges,2)==84&&reader_edge(s_background_preview_edges,3)==100);
    assert(reader_margin_open(true)==APP_REDRAW_PAGE);
    draw_reader_preview_page(front,reader_margin_body(reader_margin_edges()),true);
    reader_margin_capture_drag_base(front);
    assert(s_margin_drag.drag_base&&s_margin_drag.preview_bits);
    const uint32_t originals=s_reader_edges;
    s_margin_drag.side=READER_EDGE_TOP;
    s_margin_drag.editing=true;
    strcpy(s_margin_drag.digits,"0");
    ev=(ui_gesture_event_t){UI_GESTURE_TAP,60,1000,60,1000};
    assert(reader_margin_edit_gesture(&ctx,&ev)==APP_REDRAW_PAGE);
    assert(reader_edge(s_background_preview_edges,READER_EDGE_TOP)==0&&s_reader_edges==originals);
    assert(reader_margin_body(reader_margin_edges()).y==22);
    assert(reader_margin_back()==APP_REDRAW_PAGE&&s_reader_panel==READER_PANEL_BACKGROUND_PREVIEW&&s_background_show_frame);
    assert(commits==5&&!s_margin_drag.drag_base);
    s_background_preview_frame=(EpdRect){0};
    assert(reader_background_detect()==APP_REDRAW_PAGE&&!s_background_show_frame);
    assert(reader_edge(s_background_preview_edges,READER_EDGE_TOP)==0);
    reader_margin_preview_release();
    puts("PASS: move only the guide strips on all four sides; frozen text/background, one commit on release, safe fallback without a bitmap, and manual numeric overrides of detected margins");
}
"""
with tempfile.TemporaryDirectory(prefix="pico-margin-follow-") as directory:
    unit = Path(directory) / "test.c"
    program = unit.with_suffix("")
    unit.write_text("\n".join((harness, state, functions, checks)))
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(unit), "-o", str(program)], check=True)
    subprocess.run([str(program)], check=True)
