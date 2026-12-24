/* SPDX-License-Identifier: Apache-2.0
 * 中文：顶部快捷菜单的独立手势和纯绘图；动作由主循环执行。
 * English: Independent gesture recognition and pure drawing for the top quick layer; the loop owns actions.
 * 用户修订：展开复用现有底页并生成液态玻璃；只保留顶部4bpp底图及四圆键，收起还原，点按局部反馈。
 * User revision: open over the existing page; retain only a packed top underlay and four keys, restore on close, and acknowledge presses locally.
 * 冻结：仅边缘起手；不做连续动画或整帧缓存；关闭、切页、睡眠和错误时释放控件缓存。
 * Frozen: edge-origin capture only, no continuous animation or full-frame cache; release key snapshots on close, navigation, sleep and errors.
 */
#pragma once
#include "app.h"
#if KIIKO_S31_SINGLE_READER
#include "assets/ui_icons.h"
#endif

#define UI_QUICK_EDGE_PX 32
#define UI_QUICK_SWIPE_PX 72
#define UI_QUICK_KEY_COUNT 4
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
#define UI_QUICK_HEIGHT 384
#define UI_QUICK_CENTER_X(i) (((i) * 2 + 1) * 684 / 8)
#define UI_QUICK_CENTER_Y(i) 136
#define UI_QUICK_RADIUS 43
#define UI_QUICK_HIT_RADIUS 49
#define UI_QUICK_SLIDER_X0 94
#define UI_QUICK_SLIDER_X1 537
#define UI_QUICK_SLIDER_Y(warmth) ((warmth) ? 312 : 233)
#define UI_QUICK_SLIDER_HIT_HALF_HEIGHT 31
// Stored frontlight positions retain the existing 240-step hardware range.
#define UI_QUICK_SLIDER_RANGE 240
#include "ui_quick_brightness.h"
#else
#define UI_QUICK_HEIGHT 200
#define UI_QUICK_READER_HEIGHT 268
#define UI_QUICK_CIRCLE_Y 130
#define UI_QUICK_KEY_Y UI_QUICK_CIRCLE_Y
#if KIIKO_S31_SINGLE_READER
#define UI_QUICK_KEY_RADIUS 41
#define UI_QUICK_KEY_CENTER_X(i) (((i) * 2 + 1) * UI_LOCK_WIDTH / (2 * UI_QUICK_KEY_COUNT))
#define UI_QUICK_PANEL_RADIUS 42
#define UI_QUICK_HIT_RADIUS 46
#else
#define UI_QUICK_KEY_RADIUS 38
#define UI_QUICK_KEY_CENTER_X(i) (((i) * 2 + 1) * UI_LOCK_WIDTH / (2 * UI_QUICK_KEY_COUNT))
#define UI_QUICK_PANEL_RADIUS 42
#define UI_QUICK_HIT_RADIUS UI_QUICK_KEY_RADIUS
#endif
#if KIIKO_S31_SINGLE_READER
#define UI_QUICK_LIGHT_HEIGHT 152
#define UI_QUICK_LIGHT_ICON_X 51
#define UI_QUICK_SLIDER_X0 112
#define UI_QUICK_SLIDER_X1 550
#define UI_QUICK_SLIDER_HIT_HALF_HEIGHT 28
#define UI_QUICK_SLIDER_RANGE 240
#include "ui_quick_brightness.h"
#endif
#endif

typedef enum {
    UI_QUICK_NONE, UI_QUICK_OPEN, UI_QUICK_CLOSE,
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_FRONTLIGHT,
    UI_QUICK_BRIGHTNESS, UI_QUICK_WARMTH, UI_QUICK_LIGHT_COMMIT,
#else
#if KIIKO_S31_SINGLE_READER
    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_FRONTLIGHT,
    UI_QUICK_BRIGHTNESS, UI_QUICK_WARMTH, UI_QUICK_LIGHT_COMMIT,
#elif KIIKO_PICO_RESCUE_LAYOUT
    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_NIGHT,
#else
    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_LOCK,
#endif
#endif
} ui_quick_action_t;

typedef struct {
    bool open, tracking, swallow, moved;
    uint16_t x0, y0;
    int hit;
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    int slider_value;
#endif
#if KIIKO_BOARD_METALIO47
    int slider_position;
#endif
    int64_t started_ms;
} ui_quick_menu_t;

/// 清除层和手势；切页、睡眠、媒体失效时使用。/ Clear layer and contact state at navigation, sleep and media-loss boundaries.
void ui_quick_menu_reset(ui_quick_menu_t *menu);
/// 返回true表示整条触摸序列被接管；多指/读错不执行按钮，收起之后仍吞到抬手。
/// True owns the whole contact stream; multitouch/read errors never activate controls, and dismissal still swallows until release.
bool ui_quick_menu_feed(ui_quick_menu_t *menu, const app_ctx_t *ctx, bool allowed,
                       ui_quick_action_t *action);
/// 取消接触但保留已打开的层。/ Cancel a contact while retaining an already open layer.
void ui_quick_menu_cancel_input(ui_quick_menu_t *menu);
/// Draw a top overlay and retain its underlay for exact restoration.
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
void ui_quick_menu_draw(uint8_t *fb, bool wifi, bool bluetooth, bool frontlight, unsigned brightness, unsigned warmth);
/// 独立圆钮的绘图与内部刷新范围；不重新合成下层。/ Draw one control without recomposing the underlay.
bool ui_quick_menu_draw_button(uint8_t *fb, unsigned index, bool enabled, bool pressed, EpdRect *dirty);
#else
void ui_quick_menu_draw(uint8_t *fb, bool wifi, bool bluetooth,
                        const char *chapter_title, const char *page_label);
/// 当前按住的圆键，取消/滑出/释放时为-1。/ The held key, or -1 after cancellation, movement or release.
#endif
int ui_quick_menu_pressed(const ui_quick_menu_t *menu);
/// 精确还原顶部底图；缓存不可用时返回false，调用方重绘当前页。/ Restore the exact top underlay; false asks the caller to repaint the current page.
bool ui_quick_menu_restore(uint8_t *fb);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
void ui_quick_menu_end(void);
#else
/// 恢复原玻璃小块并画状态/圆内按压，不分配、不模糊、不排字。/ Restore a glass tile and paint its state/interior press without allocating, blurring or shaping text.
bool ui_quick_menu_draw_button(uint8_t *fb, int button, bool active, bool pressed, EpdRect *dirty);
/// 只重画清晰状态栏，供网络状态变化时局刷。/ Repaint only the sharp status strip for network changes.
#endif
void ui_quick_menu_draw_status(uint8_t *fb);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
EpdRect ui_quick_button_rect(unsigned index);
/// 滑块以0..240像素定位，不按整数百分比分档。/ Slider positions use 0..240 pixels.
void ui_quick_menu_draw_slider(uint8_t *fb, bool warmth, unsigned value);
EpdRect ui_quick_slider_change_rect(bool warmth, unsigned before, unsigned after);
#else
/// 释放菜单存续期的控件缓存。/ Release the control cache retained while the menu is open.
void ui_quick_menu_end(void);
#endif
EpdRect ui_quick_menu_rect(void);
#if KIIKO_S31_SINGLE_READER
enum { UI_QUICK_LIGHT_BUTTON = UI_QUICK_KEY_COUNT - 1 };
/// 下拉与AI菜单共用圆形控件。/ Round controls shared by the quick layer and AI menu.
void ui_quick_draw_control(uint8_t *fb, EpdRect rect, ui_icon_t icon, bool active, bool pressed);
static inline int ui_quick_light_y(bool warmth) {
    return ui_quick_menu_rect().height - (warmth ? 54 : 120);
}
EpdRect ui_quick_menu_draw_frontlight(uint8_t *fb, bool warmth, unsigned value);
EpdRect ui_quick_slider_change_rect(bool warmth, unsigned before, unsigned after);
#endif
#if KIIKO_BOARD_METALIO47
enum { UI_QUICK_BRIGHTNESS_HIT = UI_QUICK_KEY_COUNT, UI_QUICK_WARMTH_HIT };
#endif
