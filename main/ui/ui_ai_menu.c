/* SPDX-License-Identifier: Apache-2.0
 * 中文：按下拉面板样式合成 AI 选择层，保存有界底图，输入期间零分配。
 * English: Match the quick panel, retain a bounded underlay and allocate nothing during input.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ui_ai_menu.h"
#include "ui_kit.h"
#include "ui_quick_menu.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#include <string.h>
// 图标和下方标签共用下拉菜单的五列中心。/ Icons and labels share the quick panel's five column centers.
EpdRect ui_ai_menu_option(const ui_ai_menu_t *m,int option){
    const int center = m->rect.x + (2 * option + 1) * m->rect.width / (2 * APP_AI_ACTION_COUNT);
    return (EpdRect){center - 55, m->rect.y + 52, 110, 126};
}
static int hit(const ui_ai_menu_t*m,int x,int y){
    for(int i=0;i<APP_AI_ACTION_COUNT;++i)if(ui_rect_hit(ui_ai_menu_option(m,i),x,y))return i;
    return -1;
}
void ui_ai_menu_end(ui_ai_menu_t *m){heap_caps_free(m->underlay);memset(m,0,sizeof(*m));}
bool ui_ai_menu_restore(ui_ai_menu_t *m,uint8_t *fb){
    if(!m->underlay||m->frame!=fb||m->rotation!=epd_get_rotation())return false;
    EpdRect r=m->rect;
    for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){
        size_t i=(size_t)y*r.width+x;
        epd_draw_pixel(r.x+x,r.y+y,(uint8_t)(((m->underlay[i/2]>>((i&1)*4))&15)<<4),fb);
    }
    return true;
}
bool ui_ai_menu_begin(ui_ai_menu_t *m,uint8_t *fb,app_ai_action_t selected,bool reader){
    (void)reader;
    if(m->open||!fb||epd_rotated_display_width()<684||epd_rotated_display_height()<294)return false;
    const int w=epd_rotated_display_width();
    EpdRect r={(w-684)/2,76,684,218};
    uint8_t *saved=heap_caps_calloc(1,(size_t)r.width*r.height/2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!saved)return false;
    for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){
        size_t i=(size_t)y*r.width+x;saved[i/2]|=ui_read_pixel(fb,r.x+x,r.y+y)<<((i&1)*4);
    }
    *m=(ui_ai_menu_t){.underlay=saved,.frame=fb,.rect=r,.rotation=epd_get_rotation(),.selected=selected,.pressed=-1,.open=true,.draining=true};
    const int radius = UI_QUICK_PANEL_RADIUS;
    const uint8_t shade = ui_contrast_gray(UI_MAIN_CONTROL_GRAY);
    ui_fill_rect_fast((EpdRect){r.x, r.y, r.width, r.height - radius}, shade, fb);
    ui_fill_round_rect_aa(fb, (EpdRect){r.x, r.y + r.height - 2 * radius, r.width, 2 * radius}, radius, shade);
    ui_text_fixed_vc(fb,r.x+r.width/2,r.y+26,28,"AI 短按功能",EPD_DRAW_ALIGN_CENTER,false);
    static const char*labels[]={"全刷","书签","前光","首页","不设功能"};
    static const ui_icon_t icons[]={UI_ICON_REFRESH_CW,UI_ICON_BOOKMARK,UI_ICON_SUN,UI_ICON_HOUSE,UI_ICON_X};
    for(int i=0;i<APP_AI_ACTION_COUNT;++i){
        const EpdRect option = ui_ai_menu_option(m, i);
        const int cx = option.x + option.width / 2, cy = r.y + 98;
        const int key = UI_QUICK_KEY_RADIUS, side = 2 * key + 1;
        ui_quick_draw_control(fb, (EpdRect){cx - key, cy - key, side, side}, icons[i], i == (int)selected, false);
        ui_text_fixed_vc(fb,cx,r.y+159,23,labels[i],EPD_DRAW_ALIGN_CENTER,false);
    }
    ui_text_fixed_vc(fb,r.x+r.width/2,r.y+194,18,"书签仅在阅读中生效",EPD_DRAW_ALIGN_CENTER,false);
    return true;
}
int ui_ai_menu_feed(ui_ai_menu_t *m,const app_ctx_t *ctx,bool valid){
    if(!m->open)return UI_AI_NO_ACTION;
    const cst836u_touch_t*t=ctx->touch;
    if(!valid||!t||t->count>1){m->armed=false;m->draining=true;return UI_AI_NO_ACTION;}
    if(m->draining){if(!t->touched)m->draining=false;return UI_AI_NO_ACTION;}
    if(ctx->pressed){m->pressed=hit(m,t->x,t->y);m->x0=t->x;m->y0=t->y;m->armed=true;}
    if(m->armed&&t->touched&&(hit(m,t->x,t->y)!=m->pressed||abs((int)t->x-m->x0)>20||abs((int)t->y-m->y0)>20))m->armed=false;
    if(ctx->released&&m->armed){m->armed=false;return m->pressed<0?UI_AI_CLOSE:m->pressed;}
    return UI_AI_NO_ACTION;
}
EpdRect ui_ai_menu_save_error(ui_ai_menu_t*m,uint8_t*fb){
    EpdRect r={m->rect.x+120,m->rect.y+178,m->rect.width-240,30};
    ui_fill_round_rect(fb,r,16,UI_GRAY_WHITE);
    ui_text_fixed_vc(fb,r.x+r.width/2,r.y+r.height/2,20,"保存失败，请重试",EPD_DRAW_ALIGN_CENTER,false);return r;
}
