#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""中文：实际PICO推屏路由保持信息栏旧帧，页数双向变化与失败重试。
English: Exercise the real Pico presenter with independent body/metadata history and failure retries.
"""
from pathlib import Path
import ast
import subprocess
import tempfile
from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'boards/pico/src/main/apps/app_book.c'
tree = ast.parse((ROOT/'tools/ui_refresh_feedback_host_test.py').read_text())
base = next(ast.literal_eval(node.value) for node in tree.body
            if isinstance(node, ast.Assign) and any(isinstance(x, ast.Name) and x.id == 'shelf' for x in node.targets))
base = base.replace('typedef struct {void *hl;', 'typedef struct {bool touched;} Touch;\ntypedef struct {bool consumed,request_return,request_menu;Touch *touch;void *hl;')
base = base.replace('static EpdRect reader_area(void){return (EpdRect){36,176,612,856};}',
                    'static EpdRect reader_area(void);')
base = base.replace('static EpdRect progress_rect(void){return (EpdRect){36,1040,612,42};}',
                    'static EpdRect progress_rect(void);')
base = base.replace('(EpdRect){24,18,156,44};}', '(EpdRect){0,0,684,80};}')
base = base.replace('static void reader_status_paint(uint8_t *fb){(void)fb;}',
                    'static void reader_status_paint(uint8_t *fb);')
base = base.replace('return record(WATER,MODE_GL16,area);', 'drive(area,true);return record(WATER,MODE_GL16,area);')
base = base.replace('return !test_hide_images&&test_types[s_chapter][page]?1:0;', '(void)page;return 0;')
unit = '#include <stdbool.h>\ntypedef struct {int x,y,width,height;} ModelRect;\nstatic void model_drive(int,int,int,int,bool);\n'
base = base.replace('drive(area,true);', 'model_drive(area.x,area.y,area.width,area.height,true);')
base = base.replace('assert(test_tick_us==E0470_TURN_FAST_TICK_US);', '')
unit += base
unit += r'''
#define TT_STAMP(x) ((void)0)
static bool s_reader_dc_recover;
static enum EpdDrawError display_dc_recover_light(void *hl){(void)hl;return 0;}
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define UI_NAV_REFRESH_END 1088
enum { E0470_TURN_BTT=3, E0470_TURN_TTB=2 };
typedef int EpdWaveform;
typedef struct {uint8_t *front_fb,*back_fb;} EpdiyHighlevelState;
typedef struct { EpdRect area, opening; } ui_keyboard_update_t;
static ui_keyboard_update_t s_input_update;
static bool ui_keyboard_update_pending(const ui_keyboard_update_t *update) {
    return update->area.width || update->opening.width;
}
static void ui_keyboard_present(EpdiyHighlevelState *hl, ui_keyboard_update_t *update) {
    (void)hl;
    *update = (ui_keyboard_update_t){0};
}
enum {READER_PANEL_TOUCH_SETTINGS=80, READER_PANEL_TOUCH_MORE, BULK,
 READER_PANEL_FONT_PICKER, READER_PANEL_WEIGHT_SETTINGS, READER_PANEL_BACKGROUND,
 READER_PANEL_KEY_PICKER, READER_PANEL_REFRESH_SETTINGS, READER_PANEL_FONT_SETTINGS, READER_PANEL_MARGINS, SHELF_JUMP};
#ifndef READER_PANEL_TOOLS
#define READER_PANEL_TOOLS 100
#endif
enum {EPD_ROT_PORTRAIT=1,EPD_ROT_INVERTED_LANDSCAPE,EPD_ROT_INVERTED_PORTRAIT};
static bool s_rc_full_was_visible,s_shelf_key_paint_pending,s_txt_opening,s_chapter_display_pending;
static bool s_shelf_ring_presented,s_shelf_ring_drawn,s_library_setup_pending,s_rescan_prompt;
static bool s_font_slider_repaint_pending, s_toc_jump_drag;
static int64_t s_size_present_start_us;
static int s_px;
static struct { void *preview_bits; bool editing; EpdRect settle_area; } s_margin_drag;
static EpdRect body_rect(void) { return reader_area(); }
static bool ttf_font_is_builtin(void) { return true; }
static bool reader_settings_panel(int panel) { return panel==READER_PANEL_FONT_SETTINGS || panel==READER_PANEL_MARGINS; }
static bool display_main_root_switch_active(void) { return false; }
static bool s_shelf_ring_animated;
static const char s_path[]="/book.txt";
static size_t s_file_size=64;
static void app_home_note_book_opened(const char *path,size_t bytes,uint8_t progress) { (void)path; (void)bytes; (void)progress; }
static int reader_image_slots(size_t page){return book_layout_page_image_count(page);}
enum {READER_TOOL_SHEET_TOP=1072};
static const EpdWaveform *display_main_shelf_waveform(enum EpdDrawMode mode) { (void)mode; return &E0470_WAVEFORM; }
static const EpdWaveform *display_main_ui_waveform(void) { return &E0470_WAVEFORM; }
static const EpdWaveform *display_settings_scroll_waveform(void) { return &E0470_WAVEFORM; }
static enum EpdDrawError update_display_ui_surface(void *hl,EpdRect area) {
 return update_display_area_diff_with(hl, &E0470_WAVEFORM, MODE_GL16, area);
}
static enum EpdDrawError update_display_ui_control(void *hl,EpdRect area) {return update_display_ui_surface(hl,area);}

static bool shelf_waiting_for_index(void){return false;}
static void shelf_complete_loading(app_ctx_t *ctx){(void)ctx;s_shelf_ring_presented=false;}
static int s_presented_panel, s_reader_overlay_top, s_presented_overlay_top;
static bool s_presented_fullscreen, s_presented_clear, s_presented_category, s_presented_sort, s_category_menu, s_sort_menu;
static int modal_direction;
static bool immersive;
static bool app_settings_reader_immersive(void){return immersive;}
static unsigned status_draws, footer_draws;
static void ui_status_mark_visible(const EpdRect *area){assert(!area);}
static void reader_status_paint(uint8_t *fb){(void)fb;++status_draws;}
static enum EpdDrawError update_display_main_turn(void *hl,EpdRect area,int dir){
 (void)hl;modal_direction=dir;return record(81,MODE_GL16,area);
}
static int64_t now_ms=1000,s_reader_footer_due_ms;
static uint8_t front[684*1216/2],back[684*1216/2];
static int fail_region=-1,attempts;
static unsigned footer_gray=5,footer_label_length=3;
static bool rc_custom_modal(void){return false;}
static bool reader_indent_present(app_ctx_t *ctx,app_redraw_t redraw){(void)ctx;(void)redraw;return false;}
static void display_main_transition_cancel(void){}
static const EpdWaveform *display_main_gray_waveform(void){return &E0470_WAVEFORM;}
static const EpdWaveform *display_main_normal_waveform(void){return &E0470_WAVEFORM;}
static const EpdWaveform *display_reader_soft_turn_waveform(void){return &E0470_SOFT_TEXTTURN_WAVEFORM;}
static const EpdWaveform *display_reader_image_turn_waveform(void){return display_reader_soft_turn_waveform();}
static const EpdWaveform *display_reader_ordinary_turn_waveform(void){return display_reader_soft_turn_waveform();}
static void reader_prefetch_end(bool prep){(void)prep;}
static void pico_boot_book_end(bool ok){(void)ok;}
static void ui_image_bw_rect(uint8_t *fb,EpdRect rect){(void)fb;(void)rect;}
static int epd_width(void){return 684;}
static int epd_height(void){return 1216;}
static int epd_get_rotation(void){return 0;}
static EpdRect ui_rotate_rect_to_fb(EpdRect r){return r;}
static unsigned pixel(const uint8_t *p,int x,int y){return(p[y*684/2+x/2]>>(4*(x&1)))&15;}
static void put(uint8_t *p,int x,int y,unsigned v){unsigned shift=4*(x&1);p[y*684/2+x/2]=(p[y*684/2+x/2]&~(15u<<shift))|(v<<shift);}
static void same_area(EpdRect a,EpdRect b){assert(a.x==b.x&&a.y==b.y&&a.width==b.width&&a.height==b.height);}
static void model_drive(int left,int top,int width,int height,bool full){
 EpdRect body=reader_area();
 // 普通翻页、水波纹与周期清理限制在正文；快速保留整屏扫描。
 // Ordinary, ripple and periodic cleanup stay in the body. Fast keeps the full-panel scan.
 if(full && !(left == 0 && top == 0 && width == UI_LOCK_WIDTH && height == UI_LOCK_HEIGHT)) same_area((EpdRect){left,top,width,height},body);
 if(test_push_error)return;
 for(int y=top;y<top+height;++y)for(int x=left;x<left+width;++x)put(back,x,y,pixel(front,x,y));
}
static enum EpdDrawError update_display_reader_area(void *hl,const EpdWaveform *wave,enum EpdDrawMode mode,EpdRect a,bool full){
 assert(hl);trace_wave[trace_count]=*wave;
 int which=(full || a.height==reader_area().height)?0:a.y>=progress_rect().y?2:1;
 ++attempts;if(which==fail_region)return EPD_DRAW_ERROR;
 model_drive(a.x,a.y,a.width,a.height,full);
 return record(90+which,mode,a);
}
static void draw_reader_footer(uint8_t *fb,size_t page){
 ++footer_draws;
 EpdRect r=progress_rect();
 memset(fb+r.y*684/2,255,(size_t)r.height*684/2);
 for(int x=12;x<20;++x)put(fb,x,r.y+5,(page>>(x-12))&1?0:15);
 for(unsigned x=0;x<footer_label_length;++x)put(fb,32+(int)x,r.y+5,footer_gray);
}
'''
unit += r'''
static enum EpdDrawError update_display_text_turn(void *hl,EpdRect area,int dir) {
 (void)dir;
 return update_display_reader_area(hl,&E0470_SOFT_TEXTTURN_WAVEFORM,MODE_GL16,area,true);
}
static enum EpdDrawError update_display_pico_reader_gray(void *hl,EpdRect area,bool clean) {
 return update_display_reader_area(hl,&E0470_FULL_WAVEFORM,clean?MODE_GC16:MODE_GL16,area,clean);
}
'''
# Keep the production clock/retry deadlines while the presenter records all submitted regions.
unit = unit.replace('return 1000000;', 'return now_ms*1000;')
unit = unit.replace('static int64_t esp_timer_get_time(void)', 'static int64_t now_ms;\nstatic int64_t esp_timer_get_time(void)')
unit = unit.replace('static int64_t now_ms=1000,s_reader_footer_due_ms;', 'static int64_t s_reader_footer_due_ms;')
layout = ROOT / 'main/ui/ui_reader_layout.h'
unit += '\n#include "' + str(ROOT / 'main/reader_controls.h') + '"\n'
unit += layout.read_text().split('#include "../reader_controls.h"', 1)[1]
for name in ['reader_tools_visible', 'reader_immersive', 'reader_area', 'progress_rect',
             'app_book_status_bar_visible', 'draw_reader_metadata', 'reader_footer_dirty',
             'present_reader_footer', 'present_reader_metadata', 'reader_metadata_tick',
             'reader_overlay_depth', 'reader_overlay_opening', 'present_reader_overlay', 'present']:
    unit += function(name, SOURCE) + '\n'
unit += r'''
static void target(unsigned page,unsigned minute){
 put(front,100,reader_area().y+20,(page&1)?0:7);
 put(front,35,reader_area().y+20,0);
 if(reader_area().y){put(front,8,8,(minute&1)?0:15);put(front,9,8,(minute&1)?15:0);put(front,20,8,0);}
 draw_reader_footer(front,page);
}
static void reset(unsigned effect,int style){
 s_reader_fullscreen=style!=0;immersive=style==1;
 memset(front,255,sizeof(front));memset(back,255,sizeof(back));
 target(42,1);memcpy(back,front,sizeof(back));s_page=43;target(43,2);
 s_view=s_presented_view=READING;s_text="text";s_reader_panel=READER_PANEL_NONE;
 s_reader_text_frame=true;s_reader_turn_pending=true;s_water_turn_pending=effect==1;s_reader_cleanup=false;s_reader_footer_pending=false;
 s_mode=MODE_GL16;s_area=reader_area();test_effect=effect;test_push_error=0;fail_region=-1;
 s_presented_panel=READER_PANEL_NONE;s_presented_fullscreen=s_reader_fullscreen;
 s_presented_overlay_top=s_reader_overlay_top=UI_LOCK_HEIGHT;
 s_presented_clear=false;s_clear_confirm=false;
 trace_count=attempts=0;now_ms=1000;
}
int main(void){
 EpdiyHighlevelState hl={front,back};app_ctx_t ctx={.hl=&hl,.fb=front,.now_ms=1000};
 const unsigned effects[]={0,1};
 for(int style=0;style<2;++style){
  for(unsigned i=0;i<sizeof(effects)/sizeof(*effects);++i){
   reset(effects[i],style);assert(present(&ctx,APP_REDRAW_AREA));
   assert(!memcmp(front,back,sizeof(front))&&!s_reader_footer_pending);
   assert(trace_route[0]==(effects[i]==1?WATER:90));
   same_area(trace_area[0],reader_area());
   if(effects[i]!=1)assert(trace_wave[0]==E0470_SOFT_TEXTTURN_WAVEFORM);
   const unsigned metadata=1;
   assert(trace_count==metadata+(reader_area().y>0)+1);
   if(reader_area().y) same_area(trace_area[metadata],(EpdRect){0,0,UI_LOCK_WIDTH,reader_area().y});
   same_area(trace_area[trace_count-1],(EpdRect){12,progress_rect().y+5,1,1});
   for(unsigned j=metadata;j<trace_count;++j){
    bool footer=trace_area[j].y>=progress_rect().y;
    assert(trace_mode[j]==(footer?MODE_GL16:MODE_DU));
    assert(trace_wave[j]==(footer?*display_main_gray_waveform():E0470_FOLLOW_WAVEFORM));
   }
   // 正反翻页都提交变化的页数和进度。/ Forward and backward turns both commit changed page digits and progress.
   s_page=41;target(41,3);s_reader_turn_pending=true;s_water_turn_pending=effects[i]==1;
   trace_count=0;assert(present(&ctx,APP_REDRAW_AREA)&&!memcmp(front,back,sizeof(front)));
  }
  reset(0,style);s_reader_cleanup=true;trace_count=0;
  assert(present(&ctx,APP_REDRAW_AREA)&&trace_route[0]==90&&trace_wave[0]==E0470_FULL_WAVEFORM&&!memcmp(front,back,sizeof(front)));
  reset(0,style);trace_count=0;
  assert(present(&ctx,APP_REDRAW_FULL)&&trace_count==1&&trace_route[0]==90&&trace_mode[0]==MODE_GC16);
  reset(0,style);s_reader_image_refresh_pending=true;trace_count=0;
  assert(present(&ctx,APP_REDRAW_AREA)&&trace_route[0]==90&&!memcmp(front,back,sizeof(front)));
  // 正文失败不提交信息栏；上栏或下栏失败保持独立重试。
  // Body failure blocks metadata; header and footer failures retry independently.
  for(int region=0;region<3;++region){
   if(region==1&&!reader_area().y)continue;
   reset(0,style);fail_region=region;assert(present(&ctx,APP_REDRAW_AREA));
   if(!region){assert(pixel(back,12,progress_rect().y+5)!=pixel(front,12,progress_rect().y+5));continue;}
   assert(s_reader_footer_pending&&s_reader_footer_due_ms==1150);
   ctx.now_ms=1149;assert(reader_metadata_tick(&ctx)==APP_REDRAW_NONE);
   fail_region=-1;ctx.now_ms=now_ms=1150;
   assert(reader_metadata_tick(&ctx)==APP_REDRAW_DONE&&!s_reader_footer_pending&&!memcmp(front,back,sizeof(front)));
  }
  // 跨章长标题变短、灰字换深浅都用正常灰阶；不变页脚跳过扫描。
  // Chapter label shortening and gray glyph changes use calibrated grays; identical footers skip scans.
  reset(0,style);footer_label_length=12;footer_gray=3;
  draw_reader_footer(front,s_page);memcpy(back,front,sizeof(back));
  footer_label_length=3;footer_gray=11;trace_count=0;
  assert(present_reader_footer(&ctx)&&trace_count==1&&!memcmp(front,back,sizeof(front)));
  assert(trace_mode[0]==MODE_GL16&&trace_wave[0]==*display_main_gray_waveform());
  EpdRect dirty=trace_area[0],footer=progress_rect();
  assert(dirty.y>=footer.y&&dirty.y+dirty.height<=footer.y+footer.height);
  assert(dirty.x==32&&dirty.width==12);
  assert(!present_reader_footer(&ctx)&&trace_count==1);
  footer_label_length=12;footer_gray=3;
  assert(present_reader_footer(&ctx)&&trace_count==2&&!memcmp(front,back,sizeof(front)));
  footer_label_length=3;footer_gray=5;
 }
 for(int style=0;style<2;++style){
  reset(0,style);
  s_reader_turn_pending=false;
  const unsigned status_refreshes=style==1?0:1;
  const EpdRect bottom={0,READER_TOOL_SHEET_TOP,UI_LOCK_WIDTH,UI_LOCK_HEIGHT-READER_TOOL_SHEET_TOP};
  assert(!reader_tools_visible()&&app_book_status_bar_visible()==(style!=1));
  status_draws=footer_draws=0;
  draw_reader_metadata(front,s_page);
  assert(status_draws==status_refreshes&&footer_draws==1);
  s_reader_panel=READER_PANEL_TOOLS;
  s_reader_overlay_top=bottom.y;
  assert(reader_tools_visible()&&!app_book_status_bar_visible());
  status_draws=footer_draws=0;
  draw_reader_metadata(front,s_page);
  assert(!status_draws&&!footer_draws&&!present_reader_footer(&ctx));
  if(status_refreshes){
   fail_region=1;
   assert(present(&ctx,APP_REDRAW_PAGE)&&!trace_count&&s_presented_panel==READER_PANEL_NONE);
   fail_region=-1;
  }
  assert(present(&ctx,APP_REDRAW_PAGE)&&trace_count==status_refreshes+1);
  assert(trace_route[status_refreshes]==81&&modal_direction==E0470_TURN_BTT);
  same_area(trace_area[status_refreshes],bottom);
  if(status_refreshes) same_area(trace_area[0],reader_status_area());
  s_reader_panel=READER_PANEL_NONE;
  s_reader_overlay_top=UI_LOCK_HEIGHT;
  trace_count=0;
  assert(present(&ctx,APP_REDRAW_PAGE)&&trace_count==status_refreshes+1);
  assert(trace_route[status_refreshes]==81&&modal_direction==E0470_TURN_TTB);
  same_area(trace_area[status_refreshes],bottom);
  if(status_refreshes) same_area(trace_area[0],reader_status_area());
  s_reader_panel=READER_PANEL_TOUCH_SETTINGS;
  trace_count=0;
  assert(present(&ctx,APP_REDRAW_PAGE)&&trace_count==1&&trace_route[0]==81&&modal_direction==E0470_TURN_BTT);
  s_reader_panel=READER_PANEL_NONE;
  trace_count=0;
  assert(present(&ctx,APP_REDRAW_PAGE)&&trace_count==1&&trace_route[0]==81&&modal_direction==E0470_TURN_TTB);
 }
 puts("PASS: Pico body crops retained; footer GL16, header FOLLOW DU, gray chapter-label shortening, unchanged-footer skip, both layouts, metadata retries and independent tool ripple without metadata verified");
}
'''
with tempfile.TemporaryDirectory(prefix='kiiko-pico-meta-') as directory:
    temp = Path(directory)
    (temp/'test.c').write_text(unit)
    executable = temp/'test'
    subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable',
                    '-fsanitize=address,undefined',str(temp/'test.c'),'-o',str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
