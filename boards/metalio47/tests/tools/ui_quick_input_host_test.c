/* SPDX-License-Identifier: Apache-2.0
 * 中文：真实边缘手势的阈值、取消和释放归属检查。/ English: Real edge-gesture thresholds, cancellation and release ownership.
 */
#include "ui_quick_menu.h"
#include <assert.h>
#include <stdio.h>
int ui_key_hit_test(uint16_t x,uint16_t y){(void)x;return y>1216?0:-1;}
static ui_quick_menu_t menu;
static int64_t time_ms;
static ui_quick_action_t feed(int x,int y,int count,bool pressed,bool released,bool allowed,bool owned){
 cst836u_touch_t touch={.x=x,.y=y,.count=count,.touched=count!=0};
 app_ctx_t ctx={.touch=&touch,.now_ms=time_ms,.pressed=pressed,.released=released};
 ui_quick_action_t action;
 assert(ui_quick_menu_feed(&menu,&ctx,allowed,&action)==owned);return action;
}
static void open(void){ui_quick_menu_reset(&menu);time_ms=0;
 assert(feed(300,32,1,true,false,true,true)==UI_QUICK_NONE);
 time_ms=1500;assert(feed(300,104,1,false,false,true,true)==UI_QUICK_OPEN&&menu.open);
 assert(feed(300,104,1,false,false,true,true)==UI_QUICK_NONE);
 assert(feed(300,104,0,false,true,true,true)==UI_QUICK_NONE);
}
static int slider_x(int position) {
 const int width=UI_QUICK_SLIDER_X1-UI_QUICK_SLIDER_X0;
 return UI_QUICK_SLIDER_X0+(position*width+UI_QUICK_SLIDER_RANGE/2)/UI_QUICK_SLIDER_RANGE;
}
int main(void){
 ui_quick_menu_reset(&menu);assert(feed(300,33,1,true,false,true,false)==UI_QUICK_NONE);
 open();assert(feed(300,500,1,true,false,true,true)==UI_QUICK_NONE);
 assert(feed(300,500,0,false,true,true,true)==UI_QUICK_CLOSE&&!menu.open);
 assert(feed(300,500,0,false,false,true,false)==UI_QUICK_NONE);
 ui_quick_menu_reset(&menu);time_ms=0;feed(300,20,1,true,false,true,true);time_ms=1501;
 assert(feed(300,92,1,false,false,true,true)==UI_QUICK_NONE&&!menu.open);feed(300,92,0,false,true,true,true);
 ui_quick_menu_reset(&menu);time_ms=0;feed(300,20,1,true,false,true,true);
 assert(feed(350,92,1,false,false,true,true)==UI_QUICK_NONE&&!menu.open);feed(350,92,0,false,true,true,true);
 open();feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),1,true,false,true,true);assert(feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),2,false,false,true,true)==UI_QUICK_NONE);
 assert(feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),0,false,true,true,true)==UI_QUICK_NONE&&menu.open);
 feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),1,true,false,true,true);ui_quick_menu_cancel_input(&menu);
 assert(feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),0,false,true,true,true)==UI_QUICK_NONE&&menu.open);
 feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),1,true,false,true,true);assert(feed(165,UI_QUICK_CENTER_Y(0),1,false,false,true,true)==UI_QUICK_NONE);
 assert(feed(165,UI_QUICK_CENTER_Y(0),0,false,true,true,true)==UI_QUICK_NONE);
 feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),1,true,false,true,true);assert(feed(UI_QUICK_CENTER_X(0),UI_QUICK_CENTER_Y(0),0,false,true,true,true)==UI_QUICK_WIFI);
 feed(22,210,1,true,false,true,true);assert(feed(22,138,1,false,false,true,true)==UI_QUICK_CLOSE);
 assert(feed(22,138,0,false,true,true,true)==UI_QUICK_NONE);
 open();assert(feed(0,1250,1,true,false,true,true)==UI_QUICK_CLOSE);
 feed(0,1250,0,false,true,true,true);
 open();assert(feed(0,0,0,false,false,false,true)==UI_QUICK_CLOSE&&!menu.open);
 open();feed(UI_QUICK_CENTER_X(3),UI_QUICK_CENTER_Y(3),1,true,false,true,true);assert(feed(UI_QUICK_CENTER_X(3),UI_QUICK_CENTER_Y(3),0,false,true,true,true)==UI_QUICK_FRONTLIGHT);
 assert(feed(slider_x(0),UI_QUICK_SLIDER_Y(false),1,true,false,true,true)==UI_QUICK_BRIGHTNESS&&menu.slider_value==0);
 assert(feed(slider_x(120),UI_QUICK_SLIDER_Y(false),1,false,false,true,true)==UI_QUICK_BRIGHTNESS&&menu.slider_value==20);
 assert(menu.slider_position==120);
 assert(feed(slider_x(119),UI_QUICK_SLIDER_Y(false),1,false,false,true,true)==UI_QUICK_BRIGHTNESS&&menu.slider_position==119&&menu.slider_value==20);
 assert(feed(slider_x(120),UI_QUICK_SLIDER_Y(false),1,false,false,true,true)==UI_QUICK_BRIGHTNESS&&menu.slider_position==120);
 assert(feed(slider_x(120),0,1,false,false,true,true)==UI_QUICK_NONE&&menu.open);
 assert(feed(683,0,1,false,false,true,true)==UI_QUICK_BRIGHTNESS&&menu.slider_value==100&&menu.open);
 assert(feed(0,0,0,false,true,true,true)==UI_QUICK_LIGHT_COMMIT&&menu.open&&!menu.tracking);
 assert(feed(slider_x(120),UI_QUICK_SLIDER_Y(true),1,true,false,true,true)==UI_QUICK_WARMTH&&menu.slider_value==50);
 assert(feed(slider_x(120),UI_QUICK_SLIDER_Y(true),2,false,false,true,true)==UI_QUICK_NONE);
 assert(feed(slider_x(120),UI_QUICK_SLIDER_Y(true),0,false,true,true,true)==UI_QUICK_NONE&&menu.open);
 assert(feed(slider_x(240),UI_QUICK_SLIDER_Y(true),1,true,false,true,true)==UI_QUICK_WARMTH&&menu.slider_value==100);
 ui_quick_menu_cancel_input(&menu);assert(feed(slider_x(240),UI_QUICK_SLIDER_Y(true),0,false,true,true,true)==UI_QUICK_NONE&&menu.open);
 for(int i=0;i<4;i++) {
  static const ui_quick_action_t actions[]={UI_QUICK_WIFI,UI_QUICK_BLUETOOTH,UI_QUICK_FULL,UI_QUICK_FRONTLIGHT};
  feed(UI_QUICK_CENTER_X(i),UI_QUICK_CENTER_Y(i),1,true,false,true,true);
  assert(feed(UI_QUICK_CENTER_X(i),UI_QUICK_CENTER_Y(i),0,false,true,true,true)==actions[i]);
 }
 assert(feed(44,UI_QUICK_SLIDER_Y(false),1,true,false,true,true)==UI_QUICK_NONE);
 assert(feed(44,UI_QUICK_SLIDER_Y(false),0,false,true,true,true)==UI_QUICK_NONE);
 puts("PASS: frontlight tap, slider clamp/drag ownership/save-release/multitouch/error cancellation;");
 puts("PASS: 32/33px edge, 72px/1500ms limits, diagonal rejection, upward/outside/back dismissal, multitouch/error/drag cancellation and consumed release");
}
