/* SPDX-License-Identifier: Apache-2.0
 * S31 0.5.0 uses the flat Beta 6 panel with independent RC118 light controls.
 * Redraw the controls on their flat base and retain the previous top rows for dismissal.
 * 冻结：不访问硬件、设置或刷新，不留整帧缓存；输入零分配，关闭释放。
 * Frozen: no hardware, settings, presentation or full-frame cache; input allocates nothing and close frees controls.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ui_quick_menu.h"
#include "ui_kit.h"
#include "ui_nav.h"
#include "ui_glass.h"
#include "esp_heap_caps.h"
#if KIIKO_BOARD_METALIO47
#include <stdio.h>
enum { KEY_SIDE=2*UI_QUICK_RADIUS+1, TOP_BYTES=UI_LOCK_WIDTH*UI_QUICK_HEIGHT/2 };
static uint8_t *s_underlay, *s_frame;
static const uint8_t panel_base = 0xd0;
static uint8_t panel_gray(void) { return ui_contrast_gray(panel_base); }
static int s_rotation;
static const ui_icon_t icons[]={UI_ICON_WIFI,UI_ICON_BLUETOOTH,UI_ICON_REFRESH_CW,UI_ICON_SUN};
static EpdRect key_rect(unsigned i) { return (EpdRect){UI_QUICK_CENTER_X(i)-UI_QUICK_RADIUS,UI_QUICK_CENTER_Y(i)-UI_QUICK_RADIUS,KEY_SIDE,KEY_SIDE}; }
EpdRect ui_quick_button_rect(unsigned i) { return key_rect(i); }
void ui_quick_menu_end(void) {
    heap_caps_free(s_underlay);
    s_underlay = s_frame = NULL;
}
static void save_tile(const uint8_t *fb,EpdRect r,uint8_t *dst) {
    for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){size_t at=(size_t)y*r.width+x;uint8_t v=ui_read_pixel(fb,r.x+x,r.y+y);if(at&1)dst[at/2]|=v<<4;else dst[at/2]=v;}
#else

static int center_x(int button) { return (button * 2 + 1) * UI_LOCK_WIDTH / 8; }
static EpdRect glass_rect(void) { return (EpdRect){18,88,648,168}; }
enum { KEY_SIDE=2*UI_QUICK_RADIUS, KEY_BYTES=KEY_SIDE*KEY_SIDE/2, TOP_BYTES=UI_LOCK_WIDTH*UI_QUICK_HEIGHT/2 };
static uint8_t *s_underlay, *s_key_pixels, *s_key_frame;
static int s_key_rotation;
static const ui_icon_t s_icons[]={UI_ICON_WIFI,UI_ICON_BLUETOOTH,UI_ICON_REFRESH_CW,UI_ICON_LOCK};
static EpdRect key_rect(int button) {
    return (EpdRect){center_x(button)-UI_QUICK_RADIUS,UI_QUICK_CIRCLE_Y-UI_QUICK_RADIUS,KEY_SIDE,KEY_SIDE};
#endif
}
#if KIIKO_BOARD_METALIO47
static void restore_tile(uint8_t *fb,EpdRect r,const uint8_t *saved) {
    for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){size_t at=(size_t)y*r.width+x;epd_draw_pixel(r.x+x,r.y+y,(uint8_t)(((saved[at/2]>>((at&1)*4))&15)<<4),fb);}
#else
void ui_quick_menu_end(void) {
    heap_caps_free(s_underlay);heap_caps_free(s_key_pixels);s_underlay=s_key_pixels=s_key_frame=NULL;
#endif
}
#if KIIKO_BOARD_METALIO47
bool ui_quick_menu_restore(uint8_t *fb) {
    if(!s_underlay||s_frame!=fb||s_rotation!=epd_get_rotation())return false;
    restore_tile(fb,(EpdRect){0,0,UI_LOCK_WIDTH,UI_QUICK_HEIGHT},s_underlay);return true;
#else
static void draw_solid_key(uint8_t *fb,int button) {
    int cx=center_x(button);
    epd_fill_circle(cx,UI_QUICK_CIRCLE_Y,UI_QUICK_RADIUS-1,UI_GRAY_WHITE,fb);
    epd_draw_circle(cx,UI_QUICK_CIRCLE_Y,UI_QUICK_RADIUS-1,0x60,fb);
    epd_draw_circle(cx,UI_QUICK_CIRCLE_Y,UI_QUICK_RADIUS-2,0x60,fb);
#endif
}
#if !KIIKO_BOARD_METALIO47
static void draw_badge(uint8_t *fb,int button,bool active) {
    if(button>1||!active)return;
    int cx=center_x(button);
    epd_fill_circle(cx+30,UI_QUICK_CIRCLE_Y-30,5,UI_GRAY_WHITE,fb);
    epd_draw_circle(cx+30,UI_QUICK_CIRCLE_Y-30,5,0x50,fb);
}
#endif
#if KIIKO_BOARD_METALIO47
bool ui_quick_menu_draw_button(uint8_t *fb, unsigned index, bool enabled, bool pressed, EpdRect *dirty) {
    if (!fb || !dirty || fb != s_frame || s_rotation != epd_get_rotation() || index >= 4) return false;
    const EpdRect area = key_rect(index);
    const uint8_t fill = enabled ? (pressed ? 0x30 : UI_GRAY_BLACK) : (pressed ? 0xc0 : UI_GRAY_WHITE);
    const uint8_t ink = enabled ? UI_GRAY_WHITE : 0x33;
    ui_fill_rect_fast(area, panel_gray(), fb);
    ui_fill_round_rect(fb, area, UI_QUICK_RADIUS, fill);
    ui_draw_icon(fb, UI_QUICK_CENTER_X(index), UI_QUICK_CENTER_Y(index), 43, icons[index], ink);
    *dirty = area;
    return true;
}
#else
bool ui_quick_menu_draw_button(uint8_t *fb,int button,bool active,bool pressed,EpdRect *dirty) {
    if(!fb||!dirty||button<0||button>=4||epd_rotated_display_width()<UI_LOCK_WIDTH||epd_rotated_display_height()<UI_QUICK_HEIGHT)return false;
    EpdRect r=key_rect(button);
    if(s_key_pixels&&s_key_frame==fb&&s_key_rotation==epd_get_rotation()) {
        const uint8_t *pixels=s_key_pixels+button*KEY_BYTES;
        for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){
            size_t at=(size_t)y*r.width+x;
            epd_draw_pixel(r.x+x,r.y+y,(uint8_t)(((pixels[at/2]>>((at&1)*4))&15)<<4),fb);
        }
    } else {
        // 内存不足时圆内实心回退，不重算玻璃，也不在圆外刷白方框。
        // Low memory uses a solid circular fallback, never reblurring or whitening a square around it.
        draw_solid_key(fb,button);
        ui_draw_icon(fb,center_x(button),UI_QUICK_CIRCLE_Y,44,s_icons[button],UI_GRAY_BLACK);
    }
    draw_badge(fb,button,active);
    if(pressed){
        epd_draw_circle(center_x(button),UI_QUICK_CIRCLE_Y,UI_QUICK_RADIUS-7,UI_GRAY_BLACK,fb);
        epd_draw_circle(center_x(button),UI_QUICK_CIRCLE_Y,UI_QUICK_RADIUS-8,UI_GRAY_BLACK,fb);
    }
    *dirty=r;return true;
}
#endif
#if KIIKO_BOARD_METALIO47
void ui_quick_menu_draw_status(uint8_t *fb) {
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, 76}, panel_gray(), fb);
    ui_nav_status(fb);
}

static EpdRect slider_value_rect(bool warmth) {
    return (EpdRect){UI_QUICK_SLIDER_X0 - 20, UI_QUICK_SLIDER_Y(warmth) - 23,
                     UI_LOCK_WIDTH - UI_QUICK_SLIDER_X0 + 20, 46};
}

EpdRect ui_quick_slider_change_rect(bool warmth, unsigned before, unsigned after) {
    return before == after ? (EpdRect){0} : slider_value_rect(warmth);
}

void ui_quick_menu_draw_slider(uint8_t *fb, bool warmth, unsigned position) {
    if (position > UI_QUICK_SLIDER_RANGE) position = UI_QUICK_SLIDER_RANGE;
    const int y = UI_QUICK_SLIDER_Y(warmth);
    const int width = UI_QUICK_SLIDER_X1 - UI_QUICK_SLIDER_X0;
    const int fill = (position * width + UI_QUICK_SLIDER_RANGE / 2) / UI_QUICK_SLIDER_RANGE;
    const int thumb = UI_QUICK_SLIDER_X0 + fill;
    ui_fill_rect_fast(slider_value_rect(warmth), panel_gray(), fb);
    ui_fill_round_rect(fb, (EpdRect){UI_QUICK_SLIDER_X0, y - 6, width, 12}, 6, 0x80);
    if (fill >= 12)
        ui_fill_round_rect(fb, (EpdRect){UI_QUICK_SLIDER_X0, y - 6, fill, 12}, 6, 0x30);
    ui_fill_round_rect(fb, (EpdRect){thumb - 17, y - 17, 35, 35}, 17, UI_GRAY_BLACK);
    ui_fill_round_rect(fb, (EpdRect){thumb - 14, y - 14, 29, 29}, 14, UI_GRAY_WHITE);
    const unsigned level = warmth ? position : ui_quick_brightness_value(position);
    char label[6];
    snprintf(label, sizeof(label), "%u%%", (level * 100 + UI_QUICK_SLIDER_RANGE / 2) / UI_QUICK_SLIDER_RANGE);
    ui_text_vc(fb, UI_LOCK_WIDTH - 29, y, 31, label, EPD_DRAW_ALIGN_RIGHT, false);
}
#else
void ui_quick_menu_draw_status(uint8_t *fb) {
    ui_fill_rect_fast((EpdRect){0,0,UI_LOCK_WIDTH,76},UI_GRAY_WHITE,fb);
    ui_nav_status(fb);
}

// 只缓存顶部，展开直接取现有画面，收起精确还原；圆键也从清晰底图折射。
// Cache only the top: open from the existing frame, restore it exactly on close, and refract keys from sharp art.
static uint8_t *save_underlay(const uint8_t *fb) {
    uint8_t *saved=heap_caps_malloc(TOP_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!saved)return NULL;
    for(int y=0;y<UI_QUICK_HEIGHT;++y)for(int x=0;x<UI_LOCK_WIDTH;++x){
        size_t at=(size_t)y*UI_LOCK_WIDTH+x;
        uint8_t v=ui_read_pixel(fb,x,y);
        if(at&1)saved[at/2]|=(uint8_t)(v<<4);else saved[at/2]=v;
    }
    return saved;
}
bool ui_quick_menu_restore(uint8_t *fb) {
    if(!s_underlay||s_key_frame!=fb||s_key_rotation!=epd_get_rotation())return false;
    for(int y=0;y<UI_QUICK_HEIGHT;++y)for(int x=0;x<UI_LOCK_WIDTH;++x){
        size_t at=(size_t)y*UI_LOCK_WIDTH+x;
        epd_draw_pixel(x,y,(uint8_t)(((s_underlay[at/2]>>((at&1)*4))&15)<<4),fb);
    }
    return true;
}
#endif
#if KIIKO_BOARD_METALIO47
void ui_quick_menu_draw(uint8_t *fb, bool wifi, bool bluetooth, bool frontlight, unsigned brightness, unsigned warmth) {
#else
static void restore_circle(uint8_t *fb,const uint8_t *saved,int cx) {
    const int cy=UI_QUICK_CIRCLE_Y,r=UI_QUICK_RADIUS;
    for(int y=cy-r;y<cy+r;++y)for(int x=cx-r;x<cx+r;++x){
        // 与玻璃圆角的半像素距离一致，圆外仍保留面板，不留下方形补丁。
        // Match the glass circle's half-pixel boundary, retaining the outer panel without square patches.
        int dx=2*(x-cx)+1,dy=2*(y-cy)+1;
        if(dx*dx+dy*dy>4*r*r)continue;
        size_t at=(size_t)y*UI_LOCK_WIDTH+x;
        epd_draw_pixel(x,y,(uint8_t)(((saved[at/2]>>((at&1)*4))&15)<<4),fb);
    }
}
void ui_quick_menu_draw(uint8_t *fb,bool wifi,bool bluetooth,bool soften_text) {
#endif
    ui_quick_menu_end();
#if KIIKO_BOARD_METALIO47
    if(!fb||epd_rotated_display_width()!=UI_LOCK_WIDTH||epd_rotated_display_height()<UI_QUICK_HEIGHT)return;
    s_underlay=heap_caps_malloc(TOP_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);s_frame=fb;s_rotation=epd_get_rotation();
    if(s_underlay)save_tile(fb,(EpdRect){0,0,UI_LOCK_WIDTH,UI_QUICK_HEIGHT},s_underlay);
    const int radius = 42;
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_QUICK_HEIGHT - radius}, panel_gray(), fb);
    ui_fill_round_rect(fb, (EpdRect){0, UI_QUICK_HEIGHT - 2 * radius, UI_LOCK_WIDTH, 2 * radius},
                          radius, panel_base);
    const bool active[] = {wifi, bluetooth, false, frontlight};
    for (unsigned i = 0; i < 4; ++i) {
        EpdRect dirty;
        (void)ui_quick_menu_draw_button(fb, i, active[i], false, &dirty);
    }
    ui_draw_icon(fb, 44, UI_QUICK_SLIDER_Y(false), 40, UI_ICON_SUN, UI_GRAY_BLACK);
    ui_draw_icon(fb, 44, UI_QUICK_SLIDER_Y(true), 40, UI_ICON_THERMOMETER, UI_GRAY_BLACK);
    ui_quick_menu_draw_slider(fb, false, ui_quick_brightness_position(brightness));
    ui_quick_menu_draw_slider(fb, true, warmth);
#else
    if(!fb||epd_rotated_display_width()<UI_LOCK_WIDTH||epd_rotated_display_height()<UI_QUICK_HEIGHT)return;
    EpdRect panel=glass_rect();
    uint8_t *underlay=s_underlay=save_underlay(fb);
    s_key_frame=fb;s_key_rotation=epd_get_rotation();
    if(!underlay||!ui_glass_panel_frost(fb,panel,56,25,160,soften_text)){
        ui_fill_round_rect(fb,panel,56,0xe0);
        ui_draw_control_frame(fb,panel,56,0x60);
    }
    for(int i=0;i<4;++i){
        int cx=center_x(i);
        if(underlay)restore_circle(fb,underlay,cx);
        EpdRect key=key_rect(i);
        if(!underlay||!ui_glass_panel_frost(fb,key,UI_QUICK_RADIUS,25,160,soften_text)){
            draw_solid_key(fb,i);
        }
        ui_draw_icon(fb,cx,UI_QUICK_CIRCLE_Y,44,s_icons[i],UI_GRAY_BLACK);
    }
    // 玻璃工作区已释放，再保存四圆键，峰值不叠加；不包含可变化的状态点和按压环。
    // Release glass workspaces before saving four keys, excluding mutable badges and press rings from the baseline.
    s_key_pixels=heap_caps_malloc(4*KEY_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(s_key_pixels){
        s_key_frame=fb;s_key_rotation=epd_get_rotation();
        for(int i=0;i<4;++i){
            EpdRect r=key_rect(i);uint8_t *pixels=s_key_pixels+i*KEY_BYTES;
            for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){
                size_t at=(size_t)y*r.width+x;uint8_t v=ui_read_pixel(fb,r.x+x,r.y+y);
                if(at&1)pixels[at/2]|=(uint8_t)(v<<4);else pixels[at/2]=v;
            }
        }
    }
    draw_badge(fb,0,wifi);draw_badge(fb,1,bluetooth);
    ui_fill_round_rect(fb,(EpdRect){UI_LOCK_WIDTH/2-26,240,52,6},3,0x70);
    // 状态栏保持清晰；其余底图直接透出，不给整个页面加模糊或白色蒙层。
    // Keep status crisp and the rest of the page exposed, without a full-page blur or white veil.
#endif
    ui_quick_menu_draw_status(fb);
}
