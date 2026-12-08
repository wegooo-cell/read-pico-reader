#!/usr/bin/env python3
"""Exercise PICO's real zoom raster, input routing and deferred presentation."""
from pathlib import Path
import re
import subprocess
import tempfile

from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
pico = root / "boards/pico/src/main"
book = pico / "apps/app_book.c"
loop = (pico / "app/app_loop.c").read_text()
pinch_dispatch = loop[loop.index("        if (!touch.touched) pinch_drain = false;"):
                      loop.index("        // 双指只占输入")]
names = ("reader_sqrt", "reader_image_cache_ready", "reader_single_image_page", "reader_zoom_image",
         "reader_zoom_mode", "reader_image_zoomed", "reader_image_base_size", "reader_inline_image_at",
         "reader_image_clamp_center", "reader_bw_tone", "reader_sample_bilinear", "reader_phys_to_logical",
         "reader_zoom_raster", "draw_zoomed_image", "zoom_record_presented", "reader_zoom_reset",
         "present_zoom", "zoom_jump", "inline_zoom_toggle", "zoom_frame", "zoom_settle",
         "wants_pinch", "on_pinch", "image_zoom_gesture")
functions = {name: function(name, book) for name in names}
assert not any(re.search(r"\b\w*(?:alloc|free)\(", body) for body in functions.values())
rotation_geometry = function("ui_rotate_rect_to_fb", pico / "ui/ui_kit.c")

unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {uint8_t *gray;int width,height;} reader_image_t;
typedef struct {bool active;uint16_t ax,ay,bx,by;} app_pinch_t;
typedef struct {int type;uint16_t x0,y0,x,y;} ui_gesture_event_t;
typedef struct {uint8_t *fb;void *hl;int64_t now_ms;const void *request_app;} app_ctx_t;
typedef enum {APP_REDRAW_NONE,APP_REDRAW_AREA,APP_REDRAW_FULL} app_redraw_t;
enum EpdDrawError {EPD_DRAW_SUCCESS,EPD_DRAW_FAILED_ALLOC};
enum {READING=1,READER_PANEL_NONE,READER_PANEL_FONT_RECOVERY,EPD_ROT_LANDSCAPE=0,
      EPD_ROT_PORTRAIT=1,EPD_ROT_INVERTED_LANDSCAPE=2,EPD_ROT_INVERTED_PORTRAIT=3,
      UI_LOCK_WIDTH=684,UI_LOCK_HEIGHT=1216,UI_GRAY_WHITE=255,MODE_DU,MODE_GC16,
      UI_GESTURE_PRESS,UI_GESTURE_MOVE,UI_GESTURE_SWIPE};
static int s_view=READING,s_reader_panel=READER_PANEL_NONE,s_page_image_count=1,rotation;
static int panel_width=96,panel_height=64,slots=1;
static bool s_toolbar,hidden;
static const char *s_text="image";
static size_t s_page=2,s_page_images_for=2;
static uint32_t s_page_images_generation=3,generation=3;
static reader_image_t *s_page_images;
#define READER_IMAGE_ZOOM_MIN 1000
#define READER_IMAGE_ZOOM_MAX 4000
static int s_image_zoom=READER_IMAGE_ZOOM_MIN,s_zoom_slot,s_image_zoom_cx,s_image_zoom_cy;
static int s_image_zoom_start_scale,s_image_zoom_anchor_dx,s_image_zoom_anchor_dy;
static uint16_t s_image_pan_x,s_image_pan_y;
static uint32_t s_image_zoom_start_distance;
static size_t s_image_zoom_page=SIZE_MAX;
static int64_t s_image_zoom_draw_ms;
static bool s_zoom_active,s_image_zoom_bw,s_image_pan_active;
static struct {bool pending;} s_reader_tap;
static struct {int scale,cx,cy;} s_image_zoom_presented;
static enum {ZOOM_PRESENT_NONE,ZOOM_PRESENT_MOTION,ZOOM_PRESENT_GRAY} s_zoom_present;
static EpdRect s_zoom_motion_area;
static const uint8_t s_bayer4[16]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
static bool app_settings_reader_hide_images(void){return hidden;}
static uint32_t book_layout_generation(void){return generation;}
static int book_layout_page_image(size_t page){(void)page;return slots==1?0:-1;}
static int reader_image_slots(size_t page){(void)page;return slots;}
static int epd_width(void){return panel_width;}
static int epd_height(void){return panel_height;}
static int epd_get_rotation(void){return rotation;}
static int epd_rotated_display_width(void){return rotation&1 ? panel_height : panel_width;}
static int epd_rotated_display_height(void){return rotation&1 ? panel_width : panel_height;}
static EpdRect book_layout_image_rect(void){
    return (EpdRect){0,0,epd_rotated_display_width(),epd_rotated_display_height()};
}
static int reader_image_top(void){return 0;}
static EpdRect reader_area(void){return book_layout_image_rect();}
static bool reader_image_slot(size_t p,int slot,int *i,int *y,int *w,int *h){
    (void)p;(void)i;
    if(slot>=slots)return false;
    *y=0;*w=panel_width;*h=panel_height;return true;
}
static bool ui_rect_hit(EpdRect r,int x,int y){
    return x>=r.x&&y>=r.y&&x<r.x+r.width&&y<r.y+r.height;
}
static uint8_t inline_ink_gray(uint8_t tone){return tone;}
static uint8_t ui_image_dither_gray(uint8_t tone,int x,int y){
    return (uint8_t)((tone + ((x + 3*y) & 3)) > 255 ? 255 : tone + ((x + 3*y) & 3));
}
static int pixel(const uint8_t *fb,int x,int y){
    return(fb[y*(panel_width/2)+x/2]>>((x&1)*4))&15;
}
static void set_pixel(uint8_t *fb,int x,int y,int tone){
    assert(x>=0&&x<panel_width&&y>=0&&y<panel_height);
    const int shift=(x&1)*4;
    uint8_t *cell=fb+y*(panel_width/2)+x/2;
    *cell=(uint8_t)((*cell&~(15<<shift))|(tone<<shift));
}
static EpdRect ui_rotate_rect_to_fb(EpdRect rect);
static void ui_fill_rect_fast(EpdRect rect,uint8_t tone,uint8_t *fb){
    const EpdRect phys=ui_rotate_rect_to_fb(rect);
    for(int py=phys.y;py<phys.y+phys.height;++py)
        for(int px=phys.x;px<phys.x+phys.width;++px)set_pixel(fb,px,py,tone>>4);
}
static int E0470_FOLLOW_WAVEFORM,E0470_FULL_WAVEFORM,fast_scans,gray_scans,frames,failures;
static bool fail_scan,in_touch_callback;
static void lock_draw(void){}
static void unlock_draw(void){}
static void continuous_du_reset(void){}
static void render(app_ctx_t *ctx,uint8_t *fb){assert(!in_touch_callback&&fb==ctx->fb);++frames;}
static void guard_draw_result(void *hl,enum EpdDrawError error){(void)hl;failures+=error!=EPD_DRAW_SUCCESS;}
static enum EpdDrawError update_display_area_diff_with(void *hl,const void *wave,int mode,EpdRect area){
    (void)hl;assert(!in_touch_callback&&wave==&E0470_FOLLOW_WAVEFORM&&mode==MODE_DU&&area.height>0);
    ++fast_scans;return fail_scan?EPD_DRAW_FAILED_ALLOC:EPD_DRAW_SUCCESS;
}
static enum EpdDrawError update_display_area_full_with(void *hl,const void *wave,int mode,EpdRect area){
    (void)hl;assert(!in_touch_callback&&wave==&E0470_FULL_WAVEFORM&&mode==MODE_GC16&&area.height==UI_LOCK_HEIGHT);
    ++gray_scans;return EPD_DRAW_SUCCESS;
}
''' + rotation_geometry + "\n" + "\n".join(functions.values()) + r'''
typedef struct {uint16_t x,y;uint8_t id;bool active;} point_t;
typedef struct {bool touched;int count;point_t points[2];} contact_report_t;
typedef struct {
    bool (*wants_pinch)(app_ctx_t *);
    app_redraw_t (*on_pinch)(app_ctx_t *,const app_pinch_t *);
} app_desc_t;
typedef int ui_gesture_t;
static bool pinching,pinch_drain,pinch_input_owned,power_input_owned,menu_open;
static struct {bool open;} s_quick;
static const int ESP_OK=0;
static int pinch_starts,pinch_releases;
static app_redraw_t pinch_call(app_ctx_t *ctx,const app_pinch_t *event){
    if(!event->active)++pinch_releases;
    in_touch_callback=true;
    app_redraw_t result=on_pinch(ctx,event);
    in_touch_callback=false;
    return result;
}
static void app_present(app_ctx_t *ctx,const app_desc_t *app,app_redraw_t redraw){
    (void)app;assert(present_zoom(ctx,redraw));
}
static void cancel_gesture(app_ctx_t *ctx,const app_desc_t *app,ui_gesture_t *gesture){
    (void)ctx;(void)app;(void)gesture;++pinch_starts;
}
static void ui_gesture_reset(ui_gesture_t *gesture){*gesture=0;}
static void dispatch(app_ctx_t ctx,contact_report_t touch){
    const app_desc_t desc={wants_pinch,pinch_call}, *current=&desc;
    int err=0,held_key=0;
    ui_gesture_t gesture=0;
''' + pinch_dispatch + r'''
    (void)held_key;
}
static void check_raster(reader_image_t *image,uint8_t *fb){
    for(rotation=0;rotation<4;++rotation){
        EpdRect band={3,5,epd_rotated_display_width()-8,epd_rotated_display_height()-9};
        for(int bw=0;bw<2;++bw){
            memset(fb,0x55,(size_t)panel_width*panel_height/2);
            const int left=band.x+2,top=band.y-4,w=band.width+5,h=band.height+2;
            EpdRect clip={left,band.y,band.width-2,band.height-2};
            reader_zoom_raster(fb,image,clip,left,top,w,h,bw);
            const int step_x=(image->width<<16)/w, step_y=(image->height<<16)/h;
            for(int py=0;py<panel_height;++py)for(int px=0;px<panel_width;++px){
                const int lx=rotation==0?px:rotation==1?py:rotation==2?panel_width-1-px:panel_height-1-py;
                const int ly=rotation==0?py:rotation==1?panel_width-1-px:rotation==2?panel_height-1-py:px;
                int expected=5;
                if(ui_rect_hit(clip,lx,ly)){
                    const int sx=(lx-left)*step_x,sy=(ly-top)*step_y;
                    expected=(bw ? reader_bw_tone(image->gray[(sy>>16)*image->width+(sx>>16)],px,py)
                                 : ui_image_dither_gray(reader_sample_bilinear(image,sx,sy),lx,ly))>>4;
                }
                assert(pixel(fb,px,py)==expected);
            }
        }
    }
    rotation=0;
}
int main(void){
    static uint8_t gray[80*60],storage[96*64/2+2];
    uint8_t *fb=storage+1;
    storage[0]=0x19;storage[sizeof(storage)-1]=0x91;
    for(int i=0;i<80*60;++i)gray[i]=(uint8_t)(i*13+i/80);
    reader_image_t image={gray,80,60};s_page_images=&image;
    check_raster(&image,fb);
    assert(storage[0]==0x19&&storage[sizeof(storage)-1]==0x91);
    memset(fb,0x55,96*64/2);
    assert(draw_zoomed_image(fb,(EpdRect){-4,-2,89,61},1000,48,32,true));
    assert(pixel(fb,0,0)==15&&pixel(fb,95,63)==5);
    assert(!draw_zoomed_image(fb,(EpdRect){-5,-2,1,1},1000,48,32,true));
    app_ctx_t ctx={.fb=fb,.now_ms=1000};
    s_page_images_for=1;assert(!reader_zoom_mode());s_page_images_for=2;

    slots=2;
    in_touch_callback=true;
    app_redraw_t result=inline_zoom_toggle(48,32);
    in_touch_callback=false;
    assert(result==APP_REDRAW_FULL&&gray_scans==0&&s_zoom_active&&s_image_zoom==2000);
    assert(present_zoom(&ctx,result)&&gray_scans==1&&frames==1);
    contact_report_t two={.touched=true,.count=2,.points={{18,32,0,true},{78,32,1,true}}};
    dispatch(ctx,two);assert(pinching&&pinch_starts==1&&s_image_zoom_start_distance==60);
    for(int n=1;n<=14;++n){
        ctx.now_ms+=33;two.points[0].x=18+n;two.points[1].x=78-n;
        dispatch(ctx,two);
    }
    assert(fast_scans>5&&gray_scans==1);
    ctx.now_ms+=33;two.points[0].x=40;two.points[1].x=56;dispatch(ctx,two);
    assert(s_image_zoom==1000&&s_image_zoom_start_distance==60&&gray_scans==1);
    contact_report_t one=two;
    one.points[1].active=false;dispatch(ctx,one);
    assert(pinching&&pinch_input_owned&&pinch_releases==0&&gray_scans==1);
    ctx.now_ms+=33;two.points[0].x=5;two.points[1].x=88;dispatch(ctx,two);
    assert(s_image_zoom>2000&&pinch_starts==1&&gray_scans==1);
    dispatch(ctx,(contact_report_t){0});
    assert(!pinching&&pinch_releases==1&&gray_scans==2&&!s_image_zoom_bw);
    dispatch(ctx,(contact_report_t){0});
    assert(gray_scans==2&&pinch_releases==1);

    const int initial_fast=fast_scans;
    ctx.now_ms+=40;
    s_image_zoom_cx+=1;assert(zoom_frame(&ctx)==APP_REDRAW_NONE);
    s_image_zoom_cx+=1;assert(zoom_frame(&ctx)==APP_REDRAW_NONE);
    s_image_zoom_cx+=1;result=zoom_frame(&ctx);
    assert(result==APP_REDRAW_AREA&&fast_scans==initial_fast);
    fail_scan=true;assert(present_zoom(&ctx,result)&&failures==1);
    fail_scan=false;
    for(int i=0;i<160;++i){
        ctx.now_ms+=33;s_image_zoom_cx=48+((i&1)?16:-16);
        result=zoom_frame(&ctx);assert(result==APP_REDRAW_AREA&&present_zoom(&ctx,result));
    }
    assert(fast_scans>=initial_fast+160&&gray_scans==2);
    assert(storage[0]==0x19&&storage[sizeof(storage)-1]==0x91);
    assert(present_zoom(&ctx,zoom_settle())&&gray_scans==3);

    result=inline_zoom_toggle(48,32);
    assert(result==APP_REDRAW_FULL&&!s_zoom_active&&present_zoom(&ctx,result));
    slots=1;assert(present_zoom(&ctx,zoom_jump(2000,48,32)));
    bool handled;
    ui_gesture_event_t gesture={.type=UI_GESTURE_PRESS,.x0=48,.y0=32,.x=48,.y=32};
    assert(image_zoom_gesture(&ctx,&gesture,&handled)==APP_REDRAW_NONE&&!handled);
    ctx.now_ms+=34;gesture.type=UI_GESTURE_MOVE;gesture.x=58;
    result=image_zoom_gesture(&ctx,&gesture,&handled);
    assert(handled&&result==APP_REDRAW_AREA&&present_zoom(&ctx,result));
    gesture.type=UI_GESTURE_SWIPE;result=image_zoom_gesture(&ctx,&gesture,&handled);
    assert(handled&&result==APP_REDRAW_FULL&&present_zoom(&ctx,result));
    assert(!s_image_pan_active&&!s_image_zoom_bw);

    static uint8_t panel[1216*684/2+2],large_image[684*1216];
    panel_width=1216;panel_height=684;rotation=EPD_ROT_INVERTED_PORTRAIT;
    image=(reader_image_t){large_image,684,1216};
    memset(large_image,0,sizeof(large_image));
    panel[0]=0x42;panel[sizeof(panel)-1]=0x36;
    for(int scale=1000;scale<=4000;scale+=500){
        assert(draw_zoomed_image(panel+1,book_layout_image_rect(),scale,342,608,true));
        assert(pixel(panel+1,0,0)==0&&pixel(panel+1,1215,683)==0);
        assert(panel[0]==0x42&&panel[sizeof(panel)-1]==0x36);
    }
    puts("PASS: PICO zoom writes only clipped framebuffer bytes in four rotations, preserves neighboring nibbles, handles failed output, accumulates slow moves and allocates no gesture buffer.");
    puts("PASS: double-tap, two-finger drag through 1x, transient single contact, release, single-finger pan and full-panel zoom through 4x.");
}
'''

with tempfile.TemporaryDirectory(prefix="pico-image-zoom-") as folder:
    c_file = Path(folder) / "zoom.c"
    exe = c_file.with_suffix("")
    c_file.write_text(unit)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unknown-attributes", "-fsanitize=address,undefined", str(c_file), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
