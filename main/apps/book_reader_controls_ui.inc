// 中文：阅读设置和手势示意共用命中矩形；绘图不执行存储或翻页。
// English: Reading sheets and gesture diagrams share hit rectangles; painting never stores or turns pages.
static int rc_root_top(void) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return 576;
#else
    return 704;
#endif
}
static EpdRect rc_done_rect(void) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return (EpdRect){36,1141,612,58};
#else
    return ui_nav_reader_back_rect();
#endif
}
static EpdRect rc_tab_rect(int i){return(EpdRect){40+i*202,rc_root_top()+100,200,46};}
static EpdRect rc_grid_rect(int i) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return (EpdRect){36+(i%2)*314,746+(i/2)*152,298,138};
#else
    return (EpdRect){36+(i%2)*314,rc_root_top()+162+(i/2)*132,298,120};
#endif
}
static EpdRect rc_gesture_card(int i) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return (EpdRect){36,746+i*132,612,110};
#else
    return rc_grid_rect(i);
#endif
}
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
static EpdRect rc_heading_link_rect(void) { return (EpdRect){36,1048,612,78}; }
enum { RC_HEADING_TOP = 576 };
static EpdRect rc_heading_align_rect(int i) { return (EpdRect){36+i*208,680,196,54}; }
static EpdRect rc_heading_size_rect(unsigned plus) { return (EpdRect){plus ? 576 : 360,747,62,48}; }
static EpdRect rc_heading_style_rect(int i) { return (EpdRect){36+(i%2)*314,809+(i/2)*160,298,150}; }
static bool rc_heading_back_hit(int x, int y) {
    return y < RC_HEADING_TOP || ui_rect_hit((EpdRect){32,RC_HEADING_TOP+25,64,64},x,y) ||
           ui_rect_hit(rc_done_rect(),x,y);
}
static const char *const rc_heading_styles[APP_BOOK_HEADING_COUNT] = {"粗竖线","扉页横线","阶梯题头","章号侧栏"};
static const char *const rc_heading_aligns[APP_BOOK_HEADING_ALIGN_COUNT] = {"居中","左对齐","右对齐"};
#endif
#include "kiiko_board_config.h"
enum { RC_DISPLAY_COUNT = 4 };
#ifndef RC_EFFECT_COUNT
#define RC_EFFECT_COUNT (KIIKO_BOARD_READER_TURN_EFFECT_MAX + 1)
#endif
static unsigned rc_effect_id(unsigned index) { return index; }
static const char *rc_effect_name(unsigned index) {
    const char *const names[] = {"普通", "水波纹", "速读黑白"};
    return names[index < RC_EFFECT_COUNT ? index : 0];
}
static unsigned rc_effect_next(unsigned effect) {
    for (unsigned i = 0; i < RC_EFFECT_COUNT; ++i)
        if (rc_effect_id(i) == effect) return rc_effect_id((i + 1) % RC_EFFECT_COUNT);
    return 0;
}
static EpdRect rc_effect_rect(int i) {
    const int w = (612 - 12 * (RC_EFFECT_COUNT - 1)) / RC_EFFECT_COUNT;
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return (EpdRect){36 + i * (w + 12), 786, w, 68};
#else
    return (EpdRect){36 + i * (w + 12), rc_root_top()+194, w, 52};
#endif
}
static EpdRect rc_refresh_rect(void) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return (EpdRect){36,882,612,84};
#else
    return (EpdRect){36,rc_root_top()+255,612,60};
#endif
}
static EpdRect rc_auto_card(int column) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return (EpdRect){36+column*314,994,298,126};
#else
    return (EpdRect){36+column*314,rc_root_top()+324,298,96};
#endif
}
static EpdRect rc_interval_rect(unsigned plus) {
    EpdRect card = rc_auto_card(1);
    return (EpdRect){card.x+(plus?220:16),card.y+card.height-56,62,48};
}
static EpdRect rc_display_rect(int i){
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    return (EpdRect){36+(i%2)*314,880+(i/2)*130,298,110};
#else
    return (EpdRect){36+(i%2)*314,740+(i/2)*130,298,110};
#endif
}
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
static EpdRect rc_background_rect(void) { return (EpdRect){36, rc_display_rect(0).y + 260, 298, 110}; }
static EpdRect rc_footnotes_rect(void) { return (EpdRect){350, rc_display_rect(0).y + 260, 298, 110}; }
#endif
static EpdRect rc_touch_rect(int target){
    switch(target){
    case RC_TAP_CENTER:return(EpdRect){210,934,264,52};
    case RC_HOLD:return(EpdRect){224,758,236,56};
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    case RC_BOTTOM_LEFT:return(EpdRect){36,1112,204,52};
    case RC_BOTTOM_CENTER:return(EpdRect){248,1112,188,52};
    case RC_BOTTOM_RIGHT:return(EpdRect){448,1112,200,52};
#else
    case RC_BOTTOM_LEFT:return(EpdRect){38,1078,198,68};
    case RC_BOTTOM_CENTER:return(EpdRect){248,1078,188,68};
    case RC_BOTTOM_RIGHT:return(EpdRect){448,1078,198,68};
#endif
    case RC_SLOT_COUNT:return(EpdRect){72,856,164,52};
    case RC_SLOT_COUNT+1:return(EpdRect){448,856,164,52};
    default:return(EpdRect){0};
    }
}
static const char *rc_action_name(unsigned action){
    static const char*const names[]={"关闭","上一页","下一页","呼出工具栏","切换全屏","目录","添加/取消书签","自动翻页开关","切换翻页效果","全刷一次","阅读线开关","书签列表","阅读进度","文字设置","排版设置","阅读显示","翻页设置","阅读统计","前光开关","亮度调节","色温调节","工具栏开关"};
    return names[action<RC_ACTION_COUNT?action:RC_NONE];
}
static const char *rc_side_name(unsigned side){
    static const char*const names[]={"关闭","亮度","色温","字号","行间距"};return names[side<RC_SIDE_COUNT?side:0];
}
static void rc_text(uint8_t*fb,EpdRect r,int px,const char*text,bool center,bool inverse){ui_text_box(fb,r,px,text,center?EPD_DRAW_ALIGN_CENTER:EPD_DRAW_ALIGN_LEFT,inverse);}
static void rc_step_button(uint8_t *fb, EpdRect r, bool plus, bool enabled) {
    ui_fill_round_rect(fb,r,12,enabled ? UI_SURFACE_SHADE(0xe8) : 0xf6);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    ui_draw_control_frame(fb,r,12,enabled ? 0x60 : 0xc0);
#endif
    rc_text(fb,r,30,plus ? "+" : "−",true,false);
}
static void rc_card(uint8_t *fb, EpdRect r) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    ui_fill_round_rect(fb,r,20,UI_GRAY_WHITE);
    ui_draw_control_frame(fb,r,20,0x68);
#else
    ui_fill_round_rect(fb,r,20,UI_MAIN_MODULE_GRAY);
#endif
}
static void rc_done(uint8_t *fb, const char *label) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    EpdRect r=rc_done_rect();ui_fill_round_rect(fb,r,20,UI_GRAY_BLACK);rc_text(fb,(EpdRect){50,1146,584,48},26,label,true,true);
#else
    (void)label;
    ui_nav_draw_reader_back_hint(fb);
#endif
}
static void rc_link(uint8_t*fb,EpdRect r,const char*title,const char*value){
    rc_card(fb,r);
    if(r.height<100){
        const int label_height = 50;
        const int y = r.y + (r.height - label_height) / 2;
        rc_text(fb,(EpdRect){r.x+21,y,r.width-240,label_height},26,title,false,false);
        rc_text(fb,(EpdRect){r.x+r.width-200,y,145,label_height},24,value,true,false);
        ui_draw_icon(fb,r.x+r.width-25,r.y+r.height/2,25,UI_ICON_CHEVRON_RIGHT,0x38);return;
    }
    rc_text(fb,(EpdRect){r.x+21,r.y+12,r.width-42,44},r.height>120?30:26,title,false,false);
    rc_text(fb,(EpdRect){r.x+21,r.y+r.height-56,r.width-76,40},21,value,false,false);
    ui_draw_icon(fb,r.x+r.width-25,r.y+r.height-36,25,UI_ICON_CHEVRON_RIGHT,0x38);
}
static void rc_toggle_card(uint8_t*fb,EpdRect r,const char*title,bool on){
    rc_card(fb,r);
    const int row = r.y + r.height - 54;
    const int title_height = r.height < 100 ? 32 : 38;
    rc_text(fb,(EpdRect){r.x+21,r.y+8,r.width-42,title_height},23,title,false,false);
    rc_text(fb,(EpdRect){r.x+21,row,r.width-122,44},26,on?"开启":"关闭",false,false);
    draw_reading_switch(fb,(EpdRect){r.x+r.width-89,row+8,69,39},on);
}
static void rc_draw_settings(uint8_t*fb){
    ui_text_set_system_scale(true);int top=rc_root_top();draw_sheet(fb,top,"阅读设置");
    static const char*const tabs[]={"排版","翻页","手势"};
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    const uint8_t module = 0xe8, effect = UI_GRAY_WHITE;
#else
    const uint8_t module = UI_MAIN_MODULE_GRAY, effect = UI_MAIN_MODULE_GRAY;
#endif
    ui_fill_round_rect(fb,(EpdRect){36,top+96,612,54},18,module);
    for(int i=0;i<3;++i){EpdRect r=rc_tab_rect(i);if(i==(int)s_rc_tab)ui_fill_round_rect(fb,r,15,UI_GRAY_BLACK);rc_text(fb,r,26,tabs[i],true,i==(int)s_rc_tab);}
    if(s_rc_tab==0){
        const char*const titles[]={"文字设置","排版设置","阅读显示","阅读线"};
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
        const char*const values[]={"字号 · 字体 · 字重","边距 · 行距 · 缩进","全屏 · 图片 · 竖排","样式 · 范围 · 位置"};
#else
        const char*const values[]={"字号 · 字体 · 字重","边距 · 行距 · 缩进","图片 · 竖排","样式 · 范围"};
#endif
        for(int i=0;i<4;++i)rc_link(fb,rc_grid_rect(i),titles[i],values[i]);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
        rc_link(fb,rc_heading_link_rect(),"章节题头",rc_heading_styles[app_settings_book_heading_style()]);
#endif
    }else if(s_rc_tab==1){
        rc_text(fb,(EpdRect){42,rc_effect_rect(0).y-40,590,30},21,"翻页效果",false,false);
        for(int i=0;i<RC_EFFECT_COUNT;++i){EpdRect r=rc_effect_rect(i);bool on=app_settings_reader_turn_effect()==rc_effect_id(i);
            ui_fill_round_rect(fb,r,17,on?UI_GRAY_BLACK:effect);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
            ui_draw_control_frame(fb,r,17,on?UI_GRAY_BLACK:0x98);
#endif
            rc_text(fb,r,24,rc_effect_name(i),true,on);}
        char value[24];unsigned full=app_settings_reader_full_pages();if(full)snprintf(value,sizeof(value),"每 %u 页",full);else snprintf(value,sizeof(value),"不强制");
        rc_link(fb,rc_refresh_rect(),"全刷间隔",value);
        rc_toggle_card(fb,rc_auto_card(0),"自动翻页",s_rc_auto.running);
        const unsigned seconds = reader_controls_seconds(app_settings_reader_controls());
        EpdRect card = rc_auto_card(1), step = rc_interval_rect(0);
        snprintf(value,sizeof(value),"%u 秒",seconds);
        rc_card(fb,card);
        const int title_height = card.height < 100 ? 32 : 38;
        rc_text(fb,(EpdRect){card.x+21,card.y+8,card.width-42,title_height},23,"翻页间隔",false,false);
        rc_text(fb,(EpdRect){card.x+82,step.y,134,step.height},26,value,true,false);
        for (unsigned i=0; i<2; ++i) {
            EpdRect r = rc_interval_rect(i);
            bool enabled = i ? seconds < READER_AUTO_MAX_SECONDS : seconds > READER_AUTO_MIN_SECONDS;
            rc_step_button(fb,r,i,enabled);
        }
    }else{
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
        rc_link(fb,rc_gesture_card(0),"触摸操作","全屏示意 · 点按 · 长按 · 滑动");
#else
        rc_link(fb,rc_gesture_card(0),"触摸操作","点按 · 长按 · 滑动");
#endif
        rc_link(fb,rc_gesture_card(1),"点击翻页区域",app_settings_reader_vertical_turn()?"上下翻页":"左右翻页");
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
        rc_link(fb,rc_gesture_card(2),"按键控制","左键 · 圆圈键 · 右键");
#else
        rc_link(fb,rc_gesture_card(2),"按键控制","左键 · 中键 · 右键");
        rc_toggle_card(fb,rc_gesture_card(3),"电源键翻页",app_settings_reader_power_turn());
#endif
    }
    rc_done(fb,"完成");ui_text_set_system_scale(false);
}
static void rc_draw_display(uint8_t*fb){
    ui_text_set_system_scale(true);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    draw_sheet(fb,740,"阅读显示");draw_sheet_back(fb,740);
    rc_toggle_card(fb,rc_display_rect(0),"默认全屏",app_settings_reader_default_fullscreen());
    rc_toggle_card(fb,rc_display_rect(1),"关闭上下状态栏",app_settings_reader_immersive());
    rc_toggle_card(fb,rc_display_rect(2),"显示书内图片",!app_settings_reader_hide_images());
    rc_toggle_card(fb,rc_display_rect(3),"竖排（右至左）",app_settings_book_vertical());
#else
    draw_sheet(fb,610,"阅读显示");draw_sheet_back(fb,610);
    rc_toggle_card(fb,rc_display_rect(0),"显示书内图片",!app_settings_reader_hide_images());
    rc_toggle_card(fb,rc_display_rect(1),"竖排（右至左）",app_settings_book_vertical());
    rc_toggle_card(fb,rc_display_rect(2),"显示状态栏",app_settings_reader_show_status());
    rc_link(fb,rc_display_rect(3),"状态栏内容",app_settings_reader_status_chapter()?"章节名":"状态栏签名");
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    rc_link(fb, rc_background_rect(), "阅读背景",
        app_settings_book_background_path()[0] ? reader_background_name(app_settings_book_background_path()) : "无背景");
    rc_toggle_card(fb, rc_footnotes_rect(), "脚注显示", app_settings_reader_show_footnotes());
#endif
#endif
    rc_done(fb,"返回排版");ui_text_set_system_scale(false);
}
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
static void rc_draw_heading_settings(uint8_t *fb) {
    ui_text_set_system_scale(true);
    draw_sheet(fb,RC_HEADING_TOP,"章节题头");draw_sheet_back(fb,RC_HEADING_TOP);
    app_book_heading_style_t style = app_settings_book_heading_style();
    app_book_heading_align_t align = app_settings_book_heading_align();
    for (int i = 0; i < APP_BOOK_HEADING_ALIGN_COUNT; ++i) {
        EpdRect r = rc_heading_align_rect(i);
        bool selected = (int)align == i;
        ui_fill_round_rect(fb,r,15,selected ? UI_GRAY_BLACK : 0xe8);
        rc_text(fb,r,25,rc_heading_aligns[i],true,selected);
    }
    unsigned size = app_settings_book_heading_size();
    char value[8];
    snprintf(value,sizeof(value),"%u%%",size);
    rc_text(fb,(EpdRect){54,747,290,48},24,"题头字号",false,false);
    rc_text(fb,(EpdRect){422,747,154,48},26,value,true,false);
    rc_step_button(fb,rc_heading_size_rect(0),false,size > APP_BOOK_HEADING_SIZE_MIN);
    rc_step_button(fb,rc_heading_size_rect(1),true,size < APP_BOOK_HEADING_SIZE_MAX);
    for (int i = 0; i < APP_BOOK_HEADING_COUNT; ++i) {
        EpdRect r = rc_heading_style_rect(i);
        bool selected = (int)style == i;
        rc_card(fb,r);
        if (selected) ui_draw_round_rect(fb,r,20,UI_GRAY_BLACK);
        rc_text(fb,(EpdRect){r.x+18,r.y+4,r.width-60,37},24,rc_heading_styles[i],false,false);
        if (selected) ui_fill_round_rect(fb,(EpdRect){r.x+r.width-34,r.y+15,14,14},7,UI_GRAY_BLACK);
        ui_text_set_system_scale(false);
        draw_horizontal_heading_text(fb,(EpdRect){r.x+18,r.y+41,r.width-36,104},"公主的朋友","第53章",i,align);
        ui_text_set_system_scale(true);
    }
    rc_done(fb,"返回排版");ui_text_set_system_scale(false);
}
#endif
static void rc_badge(uint8_t*fb,EpdRect r,const char*label,bool fixed,bool white){
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    if(white)rc_card(fb,r);else ui_fill_round_rect(fb,r,12,UI_GRAY_BLACK);
    rc_text(fb,(EpdRect){r.x+10,r.y+4,r.width-44,r.height-8},25,label,true,!white);
    ui_draw_icon(fb,r.x+r.width-22,r.y+r.height/2,23,fixed?UI_ICON_LOCK:UI_ICON_CHEVRON_RIGHT,white?0x38:UI_GRAY_WHITE);
#else
    const int radius = r.height >= 48 ? 16 : 12;
    if(fixed){
        ui_fill_round_rect_aa(fb,r,radius,UI_MAIN_MODULE_GRAY);
        int px=20;const int avail=r.width-54;
        while(px>14&&ui_text_fixed_width_px(ui_text_effective_px(px),label)>avail)--px;
        ui_text_composite_vc(fb,r.x+(r.width-38)/2,r.y+r.height/2,ui_text_effective_px(px),label,EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x50));
        ui_draw_icon(fb,r.x+r.width-22,r.y+r.height/2,19,UI_ICON_LOCK,0x60);
    }else if(white){
        ui_fill_round_rect_aa(fb,r,radius,UI_GRAY_WHITE);
        ui_draw_round_rect(fb,r,radius,0x30);
        int px=22;const int avail=r.width-48;
        while(px>14&&ui_text_fixed_width_px(ui_text_effective_px(px),label)>avail)--px;
        ui_text_composite_vc(fb,r.x+(r.width-32)/2,r.y+r.height/2,ui_text_effective_px(px),label,EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(UI_GRAY_BLACK));
        ui_draw_icon(fb,r.x+r.width-22,r.y+r.height/2,21,UI_ICON_CHEVRON_RIGHT,0x50);
    }else{
        ui_fill_round_rect_aa(fb,r,r.height/2,UI_GRAY_BLACK);
        int px=22;const int avail=r.width-52;
        while(px>14&&ui_text_fixed_width_px(ui_text_effective_px(px),label)>avail)--px;
        rc_text(fb,(EpdRect){r.x+14,r.y+4,r.width-48,r.height-8},px,label,true,true);
        ui_draw_icon(fb,r.x+r.width-24,r.y+r.height/2,21,UI_ICON_CHEVRON_RIGHT,UI_GRAY_WHITE);
    }
#endif
}
static void rc_arrow(uint8_t*fb,int x1,int y1,int x2,int y2,uint8_t gray){
    for(int i=-1;i<=1;++i)epd_draw_line(x1+i,y1,x2+i,y2,gray,fb);
    int dx=x2-x1,dy=y2-y1;
    if(abs(dx)>abs(dy)){int sign=dx>0?-1:1;epd_draw_line(x2,y2,x2+sign*12,y2-9,gray,fb);epd_draw_line(x2,y2,x2+sign*12,y2+9,gray,fb);}
    else{int sign=dy>0?-1:1;epd_draw_line(x2,y2,x2-9,y2+sign*12,gray,fb);epd_draw_line(x2,y2,x2+9,y2+sign*12,gray,fb);}
}
static const uint8_t rc_quick_actions[]={
    RC_BOOKMARK,RC_AUTOTURN,RC_EFFECT,RC_REFRESH,
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    RC_FULLSCREEN,
#endif
    RC_TOOLS,RC_TOOLS_TOGGLE,RC_GUIDE,RC_PREVIOUS,RC_NEXT,RC_NONE,
#if KIIKO_BOARD_METALIO47
    RC_LIGHT,
#endif
};
static unsigned rc_pool_count(unsigned group){return group==0?sizeof(rc_quick_actions):(KIIKO_BOARD_METALIO47?10:8);}
static unsigned rc_pool_action(unsigned group,unsigned index){
    static const uint8_t pages[]={RC_CONTENTS,RC_BOOKMARKS,RC_PROGRESS,RC_TEXT,RC_LAYOUT,RC_DISPLAY,RC_TURN_SETTINGS,RC_STATS,RC_BRIGHTNESS,RC_WARMTH};
    return group==0?(index<sizeof(rc_quick_actions)?rc_quick_actions[index]:RC_NONE):pages[index<10?index:0];
}
static unsigned rc_side_pool(unsigned index){
    static const uint8_t ids_s31[]={RC_SIDE_BRIGHTNESS,RC_SIDE_WARMTH,RC_SIDE_OFF,RC_SIDE_FONT,RC_SIDE_LINE};
    static const uint8_t ids_pico[]={RC_SIDE_OFF,RC_SIDE_FONT,RC_SIDE_LINE};
    return KIIKO_BOARD_METALIO47?ids_s31[index<5?index:2]:ids_pico[index<3?index:0];
}
static EpdRect rc_menu_rect(void){
    unsigned count=s_rc_menu_slot>=RC_SLOT_COUNT?(KIIKO_BOARD_METALIO47?5:3):rc_pool_count(s_rc_menu_group);
    int h=(s_rc_menu_slot>=RC_SLOT_COUNT?12:64)+(int)count*48;
    int x=s_rc_anchor.x;if(x+340>672)x=332;if(x<12)x=12;
    int y=s_rc_anchor.y+s_rc_anchor.height+8;if(y+h>1204)y=s_rc_anchor.y-8-h;if(y<12)y=12;
    return(EpdRect){x,y,340,h};
}
static void rc_draw_menu(uint8_t*fb){
    if(s_rc_menu_slot<0)return;
    const reader_controls_config_t*c=app_settings_reader_controls();EpdRect r=rc_menu_rect();
    ui_fill_round_rect(fb,(EpdRect){r.x+5,r.y+5,r.width,r.height},15,UI_SURFACE_SHADE(0xd0));rc_card(fb,r);
    bool side=s_rc_menu_slot>=RC_SLOT_COUNT;unsigned count=side?(KIIKO_BOARD_METALIO47?5:3):rc_pool_count(s_rc_menu_group);int offset=side?6:54;
    if(!side){const char*const tabs[]={"快捷动作","打开页面"};for(int i=0;i<2;++i){EpdRect t={r.x+6+i*164,r.y+6,163,42};ui_fill_round_rect(fb,t,10,i==(int)s_rc_menu_group?UI_GRAY_BLACK:UI_SURFACE_SHADE(0xe8));rc_text(fb,t,21,tabs[i],true,i==(int)s_rc_menu_group);}}
    for(unsigned i=0;i<count;++i){int y=r.y+offset+(int)i*48;unsigned a=side?rc_side_pool(i):rc_pool_action(s_rc_menu_group,i);
        bool selected=side?c->sides[s_rc_menu_slot-RC_SLOT_COUNT]==a:c->actions[s_rc_menu_slot]==a;
        if(selected)ui_fill_round_rect(fb,(EpdRect){r.x+6,y,r.width-12,46},9,UI_SURFACE_SHADE(0xe4));
        rc_text(fb,(EpdRect){r.x+18,y+2,r.width-62,42},25,side?rc_side_name(a):rc_action_name(a),false,false);
        if(selected)epd_fill_circle(r.x+r.width-25,y+23,6,UI_GRAY_BLACK,fb);
        if(i+1<count)ui_hairline(fb,y+47,r.x+12,r.width-24,0xd0);
    }
}
static void rc_draw_touch(uint8_t*fb){
    const reader_controls_config_t*c=app_settings_reader_controls();ui_text_set_system_scale(true);ui_clear_page(fb);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    rc_card(fb,(EpdRect){12,12,660,1192});
    ui_draw_icon(fb,44,46,32,UI_ICON_SLIDERS_HORIZONTAL,0x38);
    ui_draw_icon(fb,640,46,32,UI_ICON_X,0x38);
    ui_fill_round_rect(fb,(EpdRect){284,13,116,40},11,UI_GRAY_BLACK);ui_draw_icon(fb,342,32,27,UI_ICON_CHEVRON_DOWN,UI_GRAY_WHITE);
    rc_badge(fb,(EpdRect){210,83,264,56},"下拉 · 控制中心",true,false);
    rc_text(fb,(EpdRect){250,188,184,32},20,"上下滑动",true,false);rc_badge(fb,(EpdRect){224,230,236,56},"上下滑动翻页",true,false);
    rc_arrow(fb,342,516,342,304,UI_GRAY_BLACK);epd_fill_circle(342,556,9,UI_GRAY_BLACK,fb);rc_arrow(fb,342,596,342,716,UI_GRAY_BLACK);
    rc_badge(fb,(EpdRect){64,520,190,72},"右滑 · 上一页",true,false);rc_badge(fb,(EpdRect){430,520,190,72},"左滑 · 下一页",true,false);
    rc_arrow(fb,276,556,320,556,UI_GRAY_BLACK);rc_arrow(fb,408,556,364,556,UI_GRAY_BLACK);
    char label[96];snprintf(label,sizeof(label),"长按 · %s",rc_action_name(c->actions[RC_HOLD]));rc_badge(fb,rc_touch_rect(RC_HOLD),label,false,false);
    for(unsigned side=0;side<2;++side){int x=side?636:48;uint8_t gray=c->sides[side]?UI_GRAY_BLACK:0xa0;
        rc_arrow(fb,x,840,x,370,gray);rc_arrow(fb,x,930,x,1012,gray);
        rc_badge(fb,rc_touch_rect(RC_SLOT_COUNT+side),rc_side_name(c->sides[side]),false,!c->sides[side]);
        rc_text(fb,(EpdRect){side?442:62,1026,180,28},19,side?"右侧纵滑":"左侧纵滑",true,false);
    }
    const unsigned center_action = c->actions[RC_TAP_CENTER];
    const char *center_label = center_action==RC_FULLSCREEN
        ? "全屏" : rc_action_name(center_action);
    snprintf(label,sizeof(label),"单击 · %s",center_label);rc_badge(fb,rc_touch_rect(RC_TAP_CENTER),label,false,false);
    rc_text(fb,(EpdRect){132,1070,420,30},21,"底部三个区域：向上滑动",true,false);
    for(int i=0;i<3;++i){unsigned a=c->actions[RC_BOTTOM_LEFT+i];const char*name=a==RC_BOOKMARK?"书签":a==RC_TOOLS?"工具栏":a==RC_AUTOTURN?"自动翻页":rc_action_name(a);
        rc_badge(fb,rc_touch_rect(RC_BOTTOM_LEFT+i),name,false,false);int x=138+i*204;
        ui_fill_round_rect(fb,(EpdRect){x-37,1174,74,30},9,UI_GRAY_BLACK);ui_draw_icon(fb,x,1189,25,UI_ICON_CHEVRON_UP,UI_GRAY_WHITE);}
#else
    ui_fill_round_rect_aa(fb,(EpdRect){306,24,72,6},3,UI_SURFACE_SHADE(0xc0));
    ui_draw_icon(fb,48,60,28,UI_ICON_SLIDERS_HORIZONTAL,0x50);
    ui_text_composite_vc(fb,342,60,ui_text_effective_px(28),"阅读触摸操作",EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(UI_GRAY_BLACK));
    ui_fill_round_rect_aa(fb,(EpdRect){198,96,118,32},16,UI_MAIN_MODULE_GRAY);
    ui_draw_icon(fb,222,112,18,UI_ICON_LOCK,0x60);
    ui_text_composite_vc(fb,272,112,ui_text_effective_px(17),"固定",EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x50));
    ui_fill_round_rect_aa(fb,(EpdRect){332,96,154,32},16,UI_GRAY_WHITE);
    ui_draw_round_rect(fb,(EpdRect){332,96,154,32},16,0x30);
    ui_text_composite_vc(fb,409,112,ui_text_effective_px(17),"可点击修改",EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x20));
    rc_badge(fb,(EpdRect){206,150,272,50},"下拉 · 控制中心",true,false);
    ui_text_composite_vc(fb,342,222,ui_text_effective_px(18),"上下滑动",EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x60));
    rc_badge(fb,(EpdRect){214,244,256,50},"上下滑动翻页",true,false);
    const EpdRect board={104,316,476,506};
    ui_fill_round_rect_aa(fb,board,24,UI_GRAY_WHITE);
    ui_draw_round_rect(fb,board,24,UI_SURFACE_SHADE(0xd0));
    rc_arrow(fb,342,534,342,338,0xb0);
    ui_fill_round_rect_aa(fb,(EpdRect){334,548,16,16},8,0x60);
    rc_arrow(fb,342,578,342,740,0xb0);
    rc_badge(fb,(EpdRect){114,528,210,56},"右滑 · 上一页",true,false);
    rc_badge(fb,(EpdRect){360,528,210,56},"左滑 · 下一页",true,false);
    char label[96];
    snprintf(label,sizeof(label),"长按 · %s",rc_action_name(c->actions[RC_HOLD]));
    rc_badge(fb,rc_touch_rect(RC_HOLD),label,false,true);
    for(unsigned side=0;side<2;++side){
        const int x=side?640:44;
        const bool enabled=c->sides[side]!=0;
        const uint8_t gray=enabled?0x30:0xb0;
        rc_arrow(fb,x,650,x,340,gray);
        rc_arrow(fb,x,680,x,988,gray);
        ui_text_composite_vc(fb,side?530:154,840,ui_text_effective_px(18),side?"右侧纵滑":"左侧纵滑",EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x50));
        const EpdRect sr=rc_touch_rect(RC_SLOT_COUNT+side);
        if(enabled){
            rc_badge(fb,sr,rc_side_name(c->sides[side]),false,true);
        }else{
            ui_fill_round_rect_aa(fb,sr,16,UI_GRAY_WHITE);
            ui_draw_round_rect(fb,sr,16,0x80);
            ui_text_composite_vc(fb,sr.x+(sr.width-32)/2,sr.y+sr.height/2,ui_text_effective_px(21),rc_side_name(0),EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x50));
            ui_draw_icon(fb,sr.x+sr.width-22,sr.y+sr.height/2,20,UI_ICON_CHEVRON_RIGHT,0x60);
        }
    }
    const unsigned center_action = c->actions[RC_TAP_CENTER];
    snprintf(label,sizeof(label),"单击 · %s",rc_action_name(center_action));
    rc_badge(fb,rc_touch_rect(RC_TAP_CENTER),label,false,false);
    ui_text_composite_vc(fb,342,1042,ui_text_effective_px(19),"底部三区 · 向上滑动",EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x50));
    const EpdRect tray={26,1068,632,88};
    ui_fill_round_rect_aa(fb,tray,20,UI_MAIN_MODULE_GRAY);
    ui_draw_round_rect(fb,tray,20,UI_SURFACE_SHADE(0xd0));
    static const char *const zones[3]={"左区","中区","右区"};
    for(int i=0;i<3;++i){
        const EpdRect zr=rc_touch_rect(RC_BOTTOM_LEFT+i);
        unsigned a=c->actions[RC_BOTTOM_LEFT+i];
        const char*name=a==RC_BOOKMARK?"书签":a==RC_TOOLS?"工具栏":a==RC_AUTOTURN?"自动翻页":rc_action_name(a);
        ui_fill_round_rect_aa(fb,zr,14,UI_GRAY_WHITE);
        ui_draw_round_rect(fb,zr,14,0x30);
        ui_text_composite_vc(fb,zr.x+(zr.width-26)/2,zr.y+21,ui_text_effective_px(16),zones[i],EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(0x50));
        ui_text_composite_vc(fb,zr.x+(zr.width-26)/2,zr.y+47,ui_text_effective_px(21),name,EPD_DRAW_ALIGN_CENTER,ui_contrast_gray(UI_GRAY_BLACK));
        ui_draw_icon(fb,zr.x+zr.width-18,zr.y+zr.height/2,20,UI_ICON_CHEVRON_RIGHT,0x50);
    }
    ui_nav_draw_reader_back_hint(fb);
#endif
    rc_draw_menu(fb);ui_text_set_system_scale(false);
}
static const int rc_more_slots[]={RC_BOTTOM_LEFT,RC_BOTTOM_CENTER,RC_BOTTOM_RIGHT,RC_HOLD,RC_TAP_CENTER,RC_DOUBLE_CENTER,-1,-1,-1,RC_TAP_PREVIOUS,RC_TAP_NEXT};
static EpdRect rc_more_rect(unsigned i){return(EpdRect){36+(int)(i%2)*314,84+(int)(i/2)*174,298,154};}
static void rc_draw_touch_more(uint8_t*fb){
    const reader_controls_config_t*c=app_settings_reader_controls();ui_text_set_system_scale(true);ui_clear_page(fb);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    ui_draw_icon(fb,640,44,32,UI_ICON_X,0x38);
#endif
    const char*const names[]={"底部左侧上滑","底部中间上滑","底部右侧上滑","正文长按","中间单击","中间双击","上下滑动","向左滑动","向右滑动","左侧单击","右侧单击"};
    for(unsigned i=0;i<11;++i){EpdRect r=rc_more_rect(i);rc_card(fb,r);int slot=rc_more_slots[i];
        rc_text(fb,(EpdRect){r.x+20,r.y+12,254,42},21,names[i],false,false);
        const char*action=slot>=0?rc_action_name(c->actions[slot]):i==6?"上下翻页":i==7?"下一页":"上一页";
        rc_text(fb,(EpdRect){r.x+20,r.y+88,224,42},25,action,false,false);ui_draw_icon(fb,r.x+272,r.y+109,24,slot<0?UI_ICON_LOCK:UI_ICON_CHEVRON_RIGHT,0x38);}
    rc_done(fb,"返回触摸操作");rc_draw_menu(fb);ui_text_set_system_scale(false);
}
static EpdRect rc_light_slider_rect(void){return(EpdRect){36,950,612,76};}
static void rc_draw_light(uint8_t*fb){
#if KIIKO_BOARD_METALIO47
    ui_text_set_system_scale(true);draw_sheet(fb,790,s_rc_light_warm?"色温调节":"亮度调节");draw_sheet_back(fb,790);
    unsigned level=metalio_frontlight_position(s_rc_light_warm);char value[16];snprintf(value,sizeof(value),"%u%%",level*100/METALIO_FRONTLIGHT_RANGE);
    draw_pill_slider(fb,rc_light_slider_rect(),s_rc_light_warm?"冷":"暗",s_rc_light_warm?"暖":"亮",value,level,METALIO_FRONTLIGHT_RANGE+1,21,21);
    rc_text(fb,(EpdRect){42,1048,590,44},22,"拖动调节，松手保存",true,false);rc_done(fb,"返回阅读");ui_text_set_system_scale(false);
#else
    (void)fb;
#endif
}
static bool rc_draw_current(uint8_t*fb){
    switch(s_reader_panel){
    case READER_PANEL_REFRESH_SETTINGS:rc_draw_settings(fb);return true;
    case READER_PANEL_READING_DISPLAY:rc_draw_display(fb);return true;
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    case READER_PANEL_HEADING_SETTINGS:rc_draw_heading_settings(fb);return true;
#endif
    case READER_PANEL_TOUCH_SETTINGS:rc_draw_touch(fb);return true;
    case READER_PANEL_TOUCH_MORE:rc_draw_touch_more(fb);return true;
    case READER_PANEL_READING_LIGHT:rc_draw_light(fb);return true;
    default:return false;
    }
}
