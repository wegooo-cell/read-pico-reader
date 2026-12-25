/* SPDX-License-Identifier: Apache-2.0
 * 中文：顶部边缘识别器只产出快捷动作，不访问页面、硬件或刷新。
 * English: The top-edge recognizer emits quick actions without accessing pages, hardware or presentation.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ui_quick_menu.h"
#include <stdlib.h>
#include <string.h>
#include "ui_kit.h"
#include "ui_menu.h"

#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
#else
static int center_x(int button) { return UI_QUICK_KEY_CENTER_X(button); }

#endif
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
EpdRect ui_quick_menu_rect(void) { return (EpdRect){0, 0, UI_LOCK_WIDTH, UI_QUICK_HEIGHT}; }
#endif

void ui_quick_menu_reset(ui_quick_menu_t *menu) { memset(menu, 0, sizeof(*menu)); }

void ui_quick_menu_cancel_input(ui_quick_menu_t *menu) {
    menu->tracking = false;
    menu->swallow = true;
}

#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
#else
int ui_quick_menu_pressed(const ui_quick_menu_t *menu) {
#if KIIKO_S31_SINGLE_READER
    if (menu->hit == UI_QUICK_BRIGHTNESS_HIT || menu->hit == UI_QUICK_WARMTH_HIT) return -1;
#endif
    return menu->open && menu->tracking && !menu->moved ? menu->hit : -1;
}

#endif
static void dismiss(ui_quick_menu_t *menu, ui_quick_action_t *action) {
    menu->open = menu->tracking = false;
    menu->swallow = true;
    *action = UI_QUICK_CLOSE;
}

static int hit_test(int x, int y) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    for (int i = 0; i < 2; ++i) {
        if (x >= UI_QUICK_SLIDER_X0 - 22 && x <= UI_QUICK_SLIDER_X1 + 22 &&
            abs(y - UI_QUICK_SLIDER_Y(i != 0)) <= UI_QUICK_SLIDER_HIT_HALF_HEIGHT) return UI_QUICK_BRIGHTNESS_HIT + i;
    }
#elif KIIKO_S31_SINGLE_READER
    for (int i = 0; i < 2; ++i) {
        if (x >= UI_QUICK_SLIDER_X0 - 22 && x <= UI_QUICK_SLIDER_X1 + 22 &&
            abs(y - ui_quick_light_y(i != 0)) <= UI_QUICK_SLIDER_HIT_HALF_HEIGHT)
            return UI_QUICK_BRIGHTNESS_HIT + i;
    }
#endif
    for (int i = 0; i < UI_QUICK_KEY_COUNT; ++i) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
        const int dx = x - UI_QUICK_CENTER_X(i), dy = y - UI_QUICK_CENTER_Y(i);
#else
        const int dx = x - center_x(i), dy = y - UI_QUICK_CIRCLE_Y;
#endif
        if (dx * dx + dy * dy <= UI_QUICK_HIT_RADIUS * UI_QUICK_HIT_RADIUS) return i;
    }
    return -1;
}

#if KIIKO_BOARD_METALIO47
static bool slider_hit(int hit) { return hit == UI_QUICK_BRIGHTNESS_HIT || hit == UI_QUICK_WARMTH_HIT; }

static int slider_position(int x) {
    if (x <= UI_QUICK_SLIDER_X0) return 0;
    if (x >= UI_QUICK_SLIDER_X1) return UI_QUICK_SLIDER_RANGE;
    const int width = UI_QUICK_SLIDER_X1 - UI_QUICK_SLIDER_X0;
    return ((x - UI_QUICK_SLIDER_X0) * UI_QUICK_SLIDER_RANGE + width / 2) / width;
}
#endif

bool ui_quick_menu_feed(ui_quick_menu_t *menu, const app_ctx_t *ctx, bool allowed,
                       ui_quick_action_t *action) {
    *action = UI_QUICK_NONE;
    if (!allowed) {
        bool owned = menu->tracking || menu->swallow || menu->open;
        if (menu->open) dismiss(menu, action);
        else ui_quick_menu_reset(menu);
        return owned;
    }
    if (!ctx->touch || (ctx->touch->touched && ctx->touch->count != 1)) {
        bool owned = menu->open || menu->tracking || menu->swallow;
        if (owned) ui_quick_menu_cancel_input(menu);
        return owned;
    }
    if (menu->swallow) {
        if (!ctx->touch->touched) menu->swallow = false;
        return true;
    }
    int x = ctx->touch->x, y = ctx->touch->y;
    if (ctx->pressed && ctx->touch->touched) {
        if (!menu->open && y > UI_QUICK_EDGE_PX) return false;
        if (menu->open && ui_key_hit_test(x, y) >= 0) {
            dismiss(menu, action);
            return true;
        }
        menu->tracking = true;
        menu->moved = false;
        menu->x0 = x; menu->y0 = y;
        menu->started_ms = ctx->now_ms;
        menu->hit = hit_test(x, y);
#if KIIKO_BOARD_METALIO47
        if(menu->open && slider_hit(menu->hit)) {
            menu->slider_position=slider_position(x);
#if !KIIKO_S31_SINGLE_READER
            menu->slider_value=((menu->hit==4?ui_quick_brightness_value(menu->slider_position):(unsigned)menu->slider_position)*100+UI_QUICK_SLIDER_RANGE/2)/UI_QUICK_SLIDER_RANGE;
#endif
            *action=menu->hit==UI_QUICK_BRIGHTNESS_HIT?UI_QUICK_BRIGHTNESS:UI_QUICK_WARMTH;
            return true;
        }
#else
#endif
    }
    if (!menu->tracking) return menu->open;
#if KIIKO_BOARD_METALIO47
    // 滑块一旦捕获，整段拖动归它所有，越界或上滑不能切页。
    // Captured sliders own the complete drag, including movement outside the track.
    if(menu->open && slider_hit(menu->hit)) {
        if(ctx->released) {
            menu->tracking=false;
            *action=UI_QUICK_LIGHT_COMMIT;
        } else if(ctx->touch->touched) {
            int position=slider_position(x);
            if(position!=menu->slider_position) {
                menu->slider_position=position;
#if !KIIKO_S31_SINGLE_READER
                menu->slider_value=((menu->hit==4?ui_quick_brightness_value(position):(unsigned)position)*100+UI_QUICK_SLIDER_RANGE/2)/UI_QUICK_SLIDER_RANGE;
#endif
                *action=menu->hit==UI_QUICK_BRIGHTNESS_HIT?UI_QUICK_BRIGHTNESS:UI_QUICK_WARMTH;
            }
        }
        return true;
    }
#else
#endif
    int dx = x - (int)menu->x0, dy = y - (int)menu->y0;
    if (ctx->now_ms < menu->started_ms) {
        ui_quick_menu_cancel_input(menu);
        return true;
    }
    if (abs(dx) > UI_TOUCH_SLOP_PX || abs(dy) > UI_TOUCH_SLOP_PX) menu->moved = true;
    if (!menu->open && dy >= UI_QUICK_SWIPE_PX && dy >= abs(dx) * 2 &&
        ctx->now_ms - menu->started_ms <= 1500) {
        menu->open = true;
        menu->tracking = false;
        menu->swallow = true;
        *action = UI_QUICK_OPEN;
    } else if (menu->open && dy <= -UI_QUICK_SWIPE_PX && -dy >= abs(dx) * 2) {
        dismiss(menu, action);
    } else if (ctx->released) {
        menu->tracking = false;
        if (menu->open && !menu->moved) {
            if (menu->hit >= 0 && hit_test(x, y) == menu->hit) {
                static const ui_quick_action_t actions[] = {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
                    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_FRONTLIGHT,
#else
#if KIIKO_S31_SINGLE_READER
                    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_FRONTLIGHT,
#elif KIIKO_PICO_RESCUE_LAYOUT
                    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_NIGHT,
#else
                    UI_QUICK_WIFI, UI_QUICK_BLUETOOTH, UI_QUICK_FULL, UI_QUICK_LOCK,
#endif
#endif
                };
                *action = actions[menu->hit];
            } else if (menu->y0 >= ui_quick_menu_rect().height && y >= ui_quick_menu_rect().height) {
                dismiss(menu, action);
                menu->swallow = false;
            }
        }
    }
    return true;
}
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER

// Only a stationary held circle can show press feedback; sliders own their entire drag.
int ui_quick_menu_pressed(const ui_quick_menu_t *menu) {
    return menu&&menu->open&&menu->tracking&&!menu->swallow&&!menu->moved&&menu->hit>=0&&menu->hit<4 ? menu->hit : -1;
}
#else
#endif
