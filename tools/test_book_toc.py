"""Exercise the firmware's real directory layout and title normalization on the host."""
from pathlib import Path
import re
import subprocess
import tempfile

from home_cover_cache_host_test import function


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "main/apps/book_toc.c"
PICO_UI_KIT = ROOT / "boards/pico/src/main/ui/ui_kit.c"

STUBS = {
    "epdiy.h": """#pragma once
#include <stdint.h>
typedef struct {int x,y,width,height;} EpdRect;
enum EpdFontFlags {EPD_DRAW_ALIGN_LEFT=0, EPD_DRAW_ALIGN_CENTER=1, EPD_DRAW_ALIGN_RIGHT=2};
void epd_fill_rect(EpdRect rect, uint8_t color, uint8_t *fb);
void epd_fill_circle(int x,int y,int radius,uint8_t color,uint8_t *fb);
void epd_draw_circle(int x,int y,int radius,uint8_t color,uint8_t *fb);
""",
    "esp_err.h": """#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_NO_MEM 0x101
""",
    "book_source.h": """#pragma once
#include <stddef.h>
#include "esp_err.h"
#include "book_volume.h"
typedef enum { BOOK_KIND_TXT, BOOK_KIND_EPUB } book_kind_t;
book_kind_t book_kind(void);
esp_err_t book_navigation_title(size_t position, char *out, size_t cap);
size_t book_navigation_chapter(size_t position);
size_t book_navigation_volume_count(void);
bool book_navigation_volume(size_t index,book_volume_t *out);
size_t book_navigation_volume_for(size_t position);
esp_err_t book_navigation_volume_title(size_t index,char *out,size_t cap);

""",
    "ui_kit.h": """#pragma once
#include <stdbool.h>
#include "epdiy.h"
#include "ui_surface_palette.h"
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define UI_GRAY_WHITE 255
#define UI_GRAY_BLACK 0
#define UI_GRAY_LIGHT 0x90
#define UI_NUMBER_PAGER_SLOTS 3
typedef int ui_icon_t;
enum {UI_ICON_CHEVRON_DOWN, UI_ICON_CHEVRON_RIGHT, UI_ICON_CHEVRON_UP, UI_ICON_CHEVRON_LEFT,
      UI_ICON_ARROW_UP, UI_ICON_ARROW_DOWN, UI_ICON_SEARCH};
void ui_text_fixed_vc(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,bool inverse);
void ui_text_fixed_context_vc(uint8_t *fb,int x,int y,int px,const char *text,const char *sample,enum EpdFontFlags align,bool inverse);
void ui_clear_page(uint8_t *fb);
void ui_fill_round_rect(uint8_t *fb, EpdRect r, int radius, uint8_t gray);
void ui_fill_rect_fast(EpdRect rect, uint8_t gray, uint8_t *fb);
void ui_draw_round_rect(uint8_t *fb, EpdRect r, int radius, uint8_t gray);
void ui_text_fixed(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,bool inverse);
int ui_text_fixed_width_px(int px,const char *text);
int ui_text_title_width_px(int px,const char *text,const char *sample);
int ui_text_effective_px(int px);
EpdRect ui_inset_rect(EpdRect rect,int d);
void ui_text_box(uint8_t *fb,EpdRect box,int px,const char *text,enum EpdFontFlags align,bool inverse);
int ui_text_title_fit(char *text,int px,int width,const char *sample);
void ui_text_title_background_vc(uint8_t *fb,int x,int y,int px,const char *text,const char *sample,enum EpdFontFlags align,uint8_t background);
bool ui_rect_hit(EpdRect r,int x,int y);
void ui_hairline(uint8_t *fb,int y,int x,int width,uint8_t gray);
void ui_draw_icon(uint8_t *fb,int x,int y,int size,int icon,uint8_t gray);
uint8_t ui_main_module_gray(void);
uint8_t ui_contrast_gray(uint8_t gray);
EpdRect ui_number_pager_area(int center,int top);
int ui_number_pager_hit(EpdRect area,int x,int y,int page,int pages);
EpdRect ui_number_pager_rect(EpdRect area,int slot);
void ui_number_pager_draw_with_fill(uint8_t *fb,EpdRect area,int page,int pages,uint8_t inactive);
""",
    "ui_nav.h": """#pragma once
#include <stdint.h>
#include "ui_nav_layout.h"
#ifndef UI_NAV_BACK_TOP
#define UI_NAV_BACK_TOP 1163
#define UI_NAV_KEY_CENTER_Y 1191
#endif
void ui_nav_status(uint8_t *fb);
void ui_nav_back(uint8_t *fb,int x,int y);
void ui_nav_draw_return_icon(uint8_t *fb,int x,int y);
int ui_nav_key_center_x(int key);
int ui_nav_page_key_hit(uint16_t x,uint16_t y);
int ui_nav_page_key_step(int key,int page,int pages);
void ui_nav_draw_page_keys(uint8_t *fb,int page,int pages);
""",
    "ui_menu.h": """#pragma once
#define UI_KEY_1 0
#define UI_KEY_2 1
#define UI_KEY_3 2
""",
    "ttf_font.h": """#pragma once
#include <stdbool.h>
#include "epdiy.h"
bool ttf_font_ready(void);
bool ttf_get_antialias(void);
void ttf_set_antialias(bool enabled);
int ttf_text_width_px(int px,const char *text);
void ttf_measure_line_px(int px,const char *text,int *above,int *below);
void ttf_draw_text_px(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,uint8_t fg,uint8_t bg);
""",
}

HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "book_toc.c"
static int cards, serial_labels;
static bool grouped;
static book_kind_t kind;
book_kind_t book_kind(void){return kind;}
static int labels;
static int large_titles,skip_labels,jump_summary,jump_header,jump_left_btn,jump_right_btn,borders,pager_labels,jump_labels,search_labels;
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
static int search_highlights;
#endif
static int chapter_tiles,numeric_tiles,selected_numeric_tiles;
static int page_fills,bottom_tiles,return_icons,current_labels;
static uint8_t page_background;
static size_t nav_shift,seen_sources[8];
static int seen_count;
static int title_fits,title_draws,selected_titles,ordinary_titles;
void epd_fill_rect(EpdRect rect,uint8_t color,uint8_t *fb){(void)rect;(void)color;(void)fb;}
void ui_fill_rect_fast(EpdRect rect,uint8_t color,uint8_t *fb){
    if(rect.x==0 && rect.y==0 && rect.width==684 && rect.height==1216){
        assert(color==(KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER ? 0xe0 : UI_MAIN_MODULE_GRAY));
        ++page_fills;page_background=color;
    }
    epd_fill_rect(rect,color,fb);
}
uint8_t ui_read_pixel(const uint8_t *fb,int x,int y){
    assert(fb && x==8 && y==UI_NAV_BACK_TOP);return page_background>>4;
}
void epd_fill_circle(int x,int y,int radius,uint8_t color,uint8_t *fb){(void)x;(void)y;(void)radius;(void)color;(void)fb;}
void epd_draw_circle(int x,int y,int radius,uint8_t color,uint8_t *fb){(void)x;(void)y;(void)radius;(void)color;(void)fb;}
void ui_clear_page(uint8_t *fb){(void)fb;}
void ui_fill_round_rect(uint8_t *fb,EpdRect r,int radius,uint8_t gray){
    (void)fb;cards++;
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    if(r.y>=TOC_ROW_TOP&&r.y<1022&&r.height==TOC_ROW_HEIGHT){
        assert(gray==UI_GRAY_WHITE);
        ++chapter_tiles;
    }
    if(r.y==1022){
        assert(radius==r.width/2 && r.width==r.height);
        assert(gray==UI_GRAY_WHITE||gray==UI_GRAY_BLACK||gray==UI_MAIN_MODULE_GRAY);
        ++numeric_tiles;
        selected_numeric_tiles+=gray==UI_GRAY_BLACK;
    }
#if KIIKO_S31_SINGLE_READER
    if(r.y==UI_NAV_KEY_CENTER_Y-25){
        assert(gray==UI_GRAY_WHITE && radius==25 && r.height==50);
        assert(r.width==50 ? r.x+r.width/2==UI_NAV_S31_CIRCLE_X :
            r.width==110 && (r.x+r.width/2==UI_NAV_S31_LEFT_X || r.x+r.width/2==UI_NAV_S31_RIGHT_X));
        ++bottom_tiles;
    }
#else
    if(r.y==1170){
        assert(gray==UI_GRAY_WHITE && radius==16 && r.width==112 && r.height==68);
        ++bottom_tiles;
    }
#endif
#else
    (void)r;(void)radius;(void)gray;
#endif
}
void ui_draw_round_rect(uint8_t *fb,EpdRect r,int radius,uint8_t gray){
    (void)fb;(void)r;(void)radius;
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    assert(gray<=0x60);borders++;
#else
    assert(gray<=0x60||gray==UI_SURFACE_SHADE(0xc0)||gray==0xc0);
    if(gray<=0x60) borders++;
#endif
}
void ui_fill_round_rect_aa(uint8_t *fb,EpdRect r,int radius,uint8_t gray){
    ui_fill_round_rect(fb,r,radius,gray);
}
void ui_text_fixed(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,bool inverse){
    (void)fb;(void)x;(void)y;(void)px;(void)align;(void)inverse;
    assert(!strchr(text,'\n') && !strchr(text,'\r') && !strchr(text,'\t'));
    if(!strcmp(text,"当前")) ++current_labels;
    if(px==30) large_titles++;
    if(px==21 && !strcmp(text,"01")) ++serial_labels;
    if(strstr(text,"10页")){assert(px>=24);skip_labels++;}
    if(strstr(text,"上页")||strstr(text,"下页")){assert(px>=26);pager_labels++;}
    if(strstr(text,"按百分比跳转")||strstr(text,"百分比跳转")){assert(px>=26);jump_labels++;}
    if(strstr(text,"全书搜索")){search_labels++;}
    if(strstr(text,"第 101 / 168 节 · 第 15 / 24 页")) jump_header++;
    if(strstr(text,"101 普通章节")) jump_summary++;
    if(strstr(text,"第 4 / 4 节 · 第 2 卷")) jump_header++;
    if(strstr(text,"04 普通章节")) jump_summary++;
    if(!strcmp(text,"返回")) jump_left_btn++;
    if(!strcmp(text,"确定")) jump_right_btn++;
    labels++;
}
int ui_text_fixed_width_px(int px,const char *text){int width=0;for(;*text;text++)if(((unsigned char)*text&0xc0)!=0x80)width+=((unsigned char)*text<128?px/2:px);return width;}
int ui_text_effective_px(int px){return px;}
#if !KIIKO_BOARD_METALIO47
static bool antialias;
static char last_ttf_title[160];
static int last_ttf_title_px;
bool ttf_font_ready(void){return true;}
bool ttf_get_antialias(void){return antialias;}
void ttf_set_antialias(bool enabled){antialias=enabled;}
int ttf_text_width_px(int px,const char *text){return ui_text_fixed_width_px(px,text);}
void ttf_measure_line_px(int px,const char *text,int *above,int *below){(void)text;*above=px-3;*below=3;}
void ttf_draw_text_px(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,uint8_t fg,uint8_t bg){
    assert(antialias && ((fg==0 && (bg==15 || bg==14)) || (fg==15 && bg==2)));
    if(fg==15 && bg==2) ++search_highlights;
    ++title_draws;
    ordinary_titles += px==30;
    last_ttf_title_px=px;
    snprintf(last_ttf_title,sizeof(last_ttf_title),"%s",text);
    ui_text_fixed(fb,x,y,px,text,align,false);
}
#endif
int ui_text_title_width_px(int px,const char *text,const char *sample){
    (void)sample;
    return ui_text_fixed_width_px(px,text);
}
int ui_text_title_fit(char *text,int px,int width,const char *sample){
    assert(!strcmp(text,sample));++title_fits;
    while(*text&&ui_text_fixed_width_px(px,text)>width){size_t n=strlen(text)-1;while(n&&((unsigned char)text[n]&0xc0)==0x80)--n;text[n]=0;}
    return px;
}
void ui_text_title_background_vc(uint8_t *fb,int x,int y,int px,const char *text,const char *sample,enum EpdFontFlags align,uint8_t background){
#if !KIIKO_S31_SINGLE_READER
    assert(title_fits==title_draws+1&&strstr(sample,text)==sample);
#else
    (void)sample;
#endif
    ++title_draws;
    if(px==30){
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
        assert(background==0xc0||background==255);
        selected_titles+=background==0xc0;
        ordinary_titles+=background==255;
#else
        assert(background==UI_GRAY_WHITE);
        ++ordinary_titles;
#endif
    } else if(px==23 && y==184) assert(background==page_background);
    ui_text_fixed(fb,x,y,px,text,align,false);
}
void ui_text_fixed_vc(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,bool inverse){
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    if(inverse) ++search_highlights;
#endif
    ui_text_fixed(fb,x,y,px,text,align,inverse);
}
void ui_text_fixed_context_vc(uint8_t *fb,int x,int y,int px,const char *text,const char *sample,enum EpdFontFlags align,bool inverse){
#if !KIIKO_S31_SINGLE_READER
    assert(title_fits==title_draws+1&&strstr(sample,text)==sample&&inverse);
#else
    (void)sample;assert(inverse);
#endif
    ++title_draws;
    if(px==30)++selected_titles;
    ui_text_fixed(fb,x,y,px,text,align,inverse);
}
EpdRect ui_inset_rect(EpdRect r,int d){return (EpdRect){r.x+d,r.y+d,r.width-2*d,r.height-2*d};}
void ui_text_box(uint8_t *fb,EpdRect box,int px,const char *text,enum EpdFontFlags align,bool inverse){assert(box.width>0&&box.height>0);ui_text_fixed(fb,box.x,box.y,px,text,align,inverse);}
bool ui_rect_hit(EpdRect r,int x,int y){return x>=r.x&&x<r.x+r.width&&y>=r.y&&y<r.y+r.height;}
void ui_hairline(uint8_t *fb,int y,int x,int width,uint8_t gray){(void)fb;(void)y;(void)x;(void)width;(void)gray;}
void ui_nav_status(uint8_t *fb){(void)fb;}
void ui_nav_back(uint8_t *fb,int x,int y){(void)fb;(void)x;(void)y;}
void ui_nav_draw_return_icon(uint8_t *fb,int x,int y){
    (void)fb;assert(x==ui_nav_key_center_x(UI_KEY_2)&&y==UI_NAV_KEY_CENTER_Y);++return_icons;
}
void ui_draw_icon(uint8_t *fb,int x,int y,int size,int icon,uint8_t gray){
    (void)fb;(void)x;(void)y;
    assert(size==28);
    assert(icon==UI_ICON_CHEVRON_UP||icon==UI_ICON_CHEVRON_DOWN||icon==UI_ICON_CHEVRON_RIGHT||icon==UI_ICON_SEARCH);
    assert(gray==UI_GRAY_BLACK || (y==1191 && gray==UI_GRAY_LIGHT));
}
void ui_draw_icon_aa(uint8_t *fb,int x,int y,int size,int icon,uint8_t gray){
    assert(fb && (x==ui_nav_key_center_x(UI_KEY_1) || x==ui_nav_key_center_x(UI_KEY_3)) &&
           y==UI_NAV_KEY_CENTER_Y && size==38);
    assert(icon==UI_ICON_ARROW_UP || icon==UI_ICON_ARROW_DOWN);
    assert(gray==UI_GRAY_BLACK || gray==UI_GRAY_LIGHT);
}
uint8_t ui_main_module_gray(void){return UI_MAIN_MODULE_GRAY;}
uint8_t ui_contrast_gray(uint8_t gray){return gray;}
size_t book_navigation_volume_count(void){return grouped?2:0;}
bool book_navigation_volume(size_t i,book_volume_t *v){
    if(!grouped || i>=2)return false;
    *v=(book_volume_t){.begin=2*i,.end=2*i+2,.title=2*i,.number=(unsigned)i+1,.include_title=true};
    return true;
}
size_t book_navigation_volume_for(size_t p){return grouped && p<4?p/2:SIZE_MAX;}
esp_err_t book_navigation_volume_title(size_t i,char *b,size_t n){(void)i;(void)b;(void)n;return -1;}
esp_err_t book_navigation_title(size_t position,char *out,size_t cap){
    size_t index=book_navigation_chapter(position);
    if(seen_count<8)seen_sources[seen_count++]=index;
    const char *name=index==0?(kind==BOOK_KIND_EPUB?"一":"第一章\n重叠\t标题"):"普通章节";
    snprintf(out,cap,"%s",name);
    return ESP_OK;
}
size_t book_navigation_chapter(size_t position){return position+nav_shift;}
int main(void){
    assert(book_toc_pages(0)==1 && book_toc_pages(7)==1 && book_toc_pages(8)==2);
    int page=0;assert(!book_toc_picker_toggle(&page)&&!book_toc_picker_close(&page));
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    assert(book_toc_hit(58,110,0,8)==BOOK_TOC_BACK);
#else
    assert(book_toc_hit(58,110,0,8)==-1);
    const int prev = ui_nav_key_center_x(UI_KEY_1);
    const int back = ui_nav_key_center_x(UI_KEY_2);
    const int next = ui_nav_key_center_x(UI_KEY_3);
#if KIIKO_S31_SINGLE_READER
    assert(back == 52 && prev == 442 && next == 606);
#endif
    assert(book_toc_hit(back,1191,0,8)==BOOK_TOC_BACK);
    assert(book_toc_hit(prev,1191,0,8)==-1);
    assert(book_toc_hit(prev,1191,1,8)==BOOK_TOC_PREV);
    assert(book_toc_hit(next,1191,0,8)==BOOK_TOC_NEXT);
    assert(book_toc_hit(next,1191,1,8)==-1);
    assert(book_toc_hit(back,1220,0,8)==-1);
    assert(ui_nav_page_key_hit(prev,1191)==UI_KEY_1);
    assert(ui_nav_page_key_hit(back,1191)==UI_KEY_2);
    assert(ui_nav_page_key_hit(next,1191)==UI_KEY_3);
    assert(ui_nav_page_key_step(UI_KEY_1,0,3)==0 && ui_nav_page_key_step(UI_KEY_1,1,3)==0);
    assert(ui_nav_page_key_step(UI_KEY_2,1,3)==1);
    assert(ui_nav_page_key_step(UI_KEY_3,1,3)==2 && ui_nav_page_key_step(UI_KEY_3,2,3)==2);
#endif
    assert(book_toc_hit(100,270,0,8)==0);
    assert(book_toc_hit(100,270,1,8)==7);
    assert(book_toc_hit(100,TOC_ROW_TOP+TOC_ROW_STEP,1,8)==-1);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    assert(book_toc_hit(600,1060,0,8)==BOOK_TOC_SKIP_NEXT);
    assert(book_toc_hit(98,1060,0,80)==BOOK_TOC_SKIP_PREV);
    assert(book_toc_hit(190,1060,0,80)==BOOK_TOC_PREV);
    assert(book_toc_hit(480,1060,0,80)==BOOK_TOC_NEXT);
#else
    assert(book_toc_hit(600,1060,0,8)==-1);
    EpdRect pager=ui_number_pager_area(342,1022);
    EpdRect left=ui_number_pager_rect(pager,0), right=ui_number_pager_rect(pager,2);
    const int previous_x=left.x+left.width/2, next_x=right.x+right.width/2;
    assert(book_toc_hit(previous_x,1047,1,80)==BOOK_TOC_PREV);
    assert(book_toc_hit(342,1047,1,80)==-1);
    assert(book_toc_hit(next_x,1047,1,80)==BOOK_TOC_NEXT);
    assert(book_toc_hit(next_x,1047,0,80)==BOOK_TOC_NEXT);
    assert(book_toc_hit(next_x,1047,1,8)==-1);
#endif
    assert(book_toc_hit(320,1130,0,80)==BOOK_TOC_JUMP);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    assert(book_toc_hit(340,1130,0,80)==-1);
    assert(book_toc_hit(500,1130,0,80)==BOOK_TOC_SEARCH);
#endif
    assert(book_toc_jump_hit(120,880)==BOOK_TOC_JUMP_CANCEL);
    assert(book_toc_jump_hit(480,880)==BOOK_TOC_JUMP_CONFIRM);
    assert(book_toc_jump_hit(342,640)==BOOK_TOC_JUMP_TRACK);
    assert(book_toc_jump_percent(92)==0 && book_toc_jump_percent(592)==100);
    assert(book_toc_page_from_percent(0,24)==0);
    assert(book_toc_page_from_percent(4,24)==0);
    assert(book_toc_page_from_percent(60,24)==14);
    assert(book_toc_page_from_percent(100,24)==23);
    char title[160]; one_line(title,sizeof(title),"  第一章\n 重叠\t标题  ");
    assert(strcmp(title,"第一章 重叠 标题")==0);
    char long_title[160]; memset(long_title,'A',sizeof(long_title)-1);long_title[159]=0;
    fit_line(long_title,30,100);assert(strstr(long_title,"…")!=NULL);
    uint8_t fb=0;
    book_toc_render(&fb,"书名\n下一行",8,1,0,"");
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    assert(cards==13 && skip_labels==2 && borders==26 && pager_labels==2);
    assert(!chapter_tiles&&!numeric_tiles&&!selected_numeric_tiles&&!bottom_tiles&&!return_icons);
    assert(selected_titles==1&&ordinary_titles==6);
#else
    assert(cards==15 && !skip_labels && !borders && !pager_labels);
    assert(chapter_tiles==7&&numeric_tiles==3&&selected_numeric_tiles==1);
    assert(bottom_tiles==3 && return_icons==1);
    assert(selected_titles==0&&ordinary_titles==7);
    assert(search_labels==1);
#endif
    assert(page_fills==1 && current_labels==1);
    assert(labels>=17 && large_titles==7 && jump_labels==1);
    assert(title_draws==8);
    book_toc_render_jump(&fb,168,60);
    assert(jump_header==1 && jump_summary==1 && jump_left_btn==1 && jump_right_btn==1);
    assert(book_toc_target_from_percent(0,168)==0);
    assert(book_toc_target_from_percent(60,168)==100);
    assert(book_toc_target_from_percent(100,168)==167);
    assert(book_toc_percent_for_page(0,168)==0);
    assert(book_toc_percent_for_page(14,168)==59);
    int jumped_page=-1;
    assert(book_toc_jump_to_percent(168,60,&jumped_page)&&jumped_page==14);
#if KIIKO_S31_SINGLE_READER
    assert(bottom_tiles==6 && return_icons==2 && !borders);
#endif
    nav_shift=1;seen_count=0;book_toc_render(&fb,"目录",4,1,0,"");
    assert(seen_count==4&&seen_sources[0]==1&&seen_sources[3]==4);
    kind=BOOK_KIND_EPUB;nav_shift=0;serial_labels=0;
    book_toc_render(&fb,"目录",2,0,0,"");
    assert(serial_labels==0);
    grouped=true;
    page=book_toc_open(2);
    EpdRect row=book_toc_row_rect(2);
    assert(book_toc_hit(row.x,row.y,page,4)==2);
    int group_hit=book_toc_hit(50,book_toc_row_rect(0).y,page,4);
    assert(book_toc_toggle(group_hit,&page));
    row=book_toc_row_rect(1);
    assert(book_toc_hit(row.x,row.y,page,4)==0);
    int vol_page=-1;
    assert(book_toc_target_from_percent(0,4)==0 && book_toc_target_from_percent(100,4)==3);
    assert(book_toc_jump_to_percent(4,100,&vol_page)&&s_open_volume==1&&vol_page==0);
    jump_header=jump_summary=0;
    book_toc_render_jump(&fb,4,100);
    assert(jump_header==1 && jump_summary==1);
    assert(book_toc_jump_to_percent(4,0,&vol_page)&&s_open_volume==0&&vol_page==0);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    assert(book_toc_hit(100,1130,0,4)==BOOK_TOC_SELECT_VOLUME);
    assert(book_toc_hit(300,1130,0,4)==BOOK_TOC_JUMP);
    assert(book_toc_hit(550,1130,0,4)==BOOK_TOC_SEARCH);
    book_search_hit_t sample_hits[2]={{
        .chapter=3,.chapter_occ=1,.offset=120,.source_offset=UINT32_MAX,.percent=37,
        .match_start=15,.match_len=9,.title="第四章 文联大院风波",
        .snippet="柳月去了庄之蝶家，谈起城中旧事。"
    },{
        .chapter=5,.chapter_occ=0,.offset=0,.source_offset=UINT32_MAX,.percent=51,
        .title="第六章 庄之蝶来访",.snippet="【章题】第六章 庄之蝶来访"
    }};
    sample_hits[0].match_start=(uint8_t)(strstr(sample_hits[0].snippet,"庄之蝶")-sample_hits[0].snippet);
    sample_hits[0].match_len=(uint8_t)strlen("庄之蝶");
    sample_hits[1].match_start=(uint8_t)(strstr(sample_hits[1].snippet,"庄之蝶")-sample_hits[1].snippet);
    sample_hits[1].match_len=(uint8_t)strlen("庄之蝶");
    book_search_t srch={.hits=sample_hits,.count=2,.capacity=2,.scanned_chapters=10,.total_chapters=10,
                        .query="庄之蝶",.query_len=9,.running=false};
    search_highlights=0;
    book_toc_render_search(&fb,&srch,0);
    assert(search_highlights==2);
    assert(book_toc_search_hit(100,260,0,&srch)==0);
    assert(book_toc_search_hit(100,420,0,&srch)==1);
    assert(book_toc_search_hit(100,600,0,&srch)==-1);
    assert(book_toc_search_hit(100,1130,0,&srch)==BOOK_TOC_SEARCH_BACK);
    assert(book_toc_search_hit(500,1130,0,&srch)==BOOK_TOC_SEARCH_REINPUT);
    assert(book_toc_search_hit(600,110,0,&srch)==BOOK_TOC_SEARCH_REINPUT);
    srch.running=true;
    book_toc_render_search(&fb,&srch,0);
    assert(book_toc_search_hit(340,650,0,&srch)==BOOK_TOC_SEARCH_STOP);
    srch.running=false;srch.count=0;
    book_toc_render_search(&fb,&srch,0);
    assert(book_toc_search_hit(150,640,0,&srch)==BOOK_TOC_SEARCH_BACK);
    assert(book_toc_search_hit(450,640,0,&srch)==BOOK_TOC_SEARCH_REINPUT);
#endif
#if !KIIKO_BOARD_METALIO47
    const EpdRect title_area={90,270,100,76};
    toc_title(&fb,title_area,TOC_VOLUME_TITLE_PX,"序章",UI_GRAY_WHITE);
    assert(!strcmp(last_ttf_title,"序章") && last_ttf_title_px==30);
    toc_title(&fb,title_area,30,"这里是稍微长一点的章节名",UI_GRAY_WHITE);
    assert(!strcmp(last_ttf_title,"这里…") && last_ttf_title_px==30 && !antialias);
#endif
    printf("book_toc (%s): pages, taps, overflow, title rendering and row backgrounds passed\n",
           KIIKO_BOARD_METALIO47 ? "S31" : "PICO");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    for name, content in STUBS.items():
        if name == "ui_kit.h":
            header = (ROOT / "main/ui/ui_kit.h").read_text()
            content += "\n".join(re.findall(r"^#define UI_MAIN_(?:SURFACE|MODULE|CONTROL)_GRAY .*", header, re.M)) + "\n"
        (directory / name).write_text(content)
    harness = directory / "test.c"
    pager = [re.search(r"^enum \{ NUMBER_PAGER_DIAMETER .*", PICO_UI_KIT.read_text(), re.M)[0]]
    pager.extend(function(name, PICO_UI_KIT) for name in (
        "ui_number_pager_area", "ui_number_pager_rect",
        "ui_number_pager_hit", "ui_number_pager_draw_with_fill",
    ))
    nav = ROOT / "main/ui/ui_nav.c"
    nav_footer = ["static bool s_back_hint_visible;"] + [function(name, nav) for name in (
        "ui_nav_key_center_x", "page_key_rect", "ui_nav_page_key_hit", "ui_nav_page_key_step", "bottom_hint_background",
        "bottom_hint_key_gray", "paint_bottom_hint_background", "draw_page_keys", "ui_nav_draw_page_keys")]
    harness.write_text(HARNESS + "\n" + "\n".join(pager + nav_footer))
    output = directory / "test"
    for metalio47, single_reader in ((0, 0), (1, 0), (1, 1)):
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", f"-DKIIKO_BOARD_METALIO47={metalio47}",
                        f"-DKIIKO_S31_SINGLE_READER={single_reader}",
                        "-I", str(directory), "-I", str(SOURCE.parent),
                        "-I", str(ROOT / "main/book"), "-I", str(ROOT / "main/ui"),
                        str(harness), "-o", str(output)], check=True)
        subprocess.run([str(output)], check=True)
