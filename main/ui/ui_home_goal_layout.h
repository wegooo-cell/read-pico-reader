/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "epdiy.h"
#include "ui_nav_layout.h"

// 调节区、预设和保存分行，绘制与触摸共用边界。
// Keep adjustment, presets and Save on separate rows with shared paint and touch bounds.
enum {
    UI_HOME_GOAL_STEPPER_TOP = 812,
    UI_HOME_GOAL_STEPPER_HEIGHT = 96,
    UI_HOME_GOAL_ADJUST_RADIUS = 43,
    UI_HOME_GOAL_PRESET_TOP = 920,
    UI_HOME_GOAL_PRESET_HEIGHT = 56,
    UI_HOME_GOAL_SAVE_TOP = 1008,
    UI_HOME_GOAL_SAVE_HEIGHT = 72,
};

static const uint8_t ui_home_goal_presets[] = {15, 30, 60};

static inline EpdRect ui_home_goal_stepper(void) {
    return (EpdRect){36, UI_HOME_GOAL_STEPPER_TOP, 612, UI_HOME_GOAL_STEPPER_HEIGHT};
}

static inline EpdRect ui_home_goal_adjust(bool increase) {
    const int radius = UI_HOME_GOAL_ADJUST_RADIUS;
    return (EpdRect){(increase ? 585 : 99) - radius,
                     UI_HOME_GOAL_STEPPER_TOP + UI_HOME_GOAL_STEPPER_HEIGHT / 2 - radius,
                     2 * radius, 2 * radius};
}

static inline EpdRect ui_home_goal_preset(unsigned index) {
    return (EpdRect){36 + (int)index * 214, UI_HOME_GOAL_PRESET_TOP, 184, UI_HOME_GOAL_PRESET_HEIGHT};
}

static inline EpdRect ui_home_goal_save(void) {
    return (EpdRect){36, UI_HOME_GOAL_SAVE_TOP, 612, UI_HOME_GOAL_SAVE_HEIGHT};
}

_Static_assert(UI_HOME_GOAL_STEPPER_HEIGHT >= 2 * UI_HOME_GOAL_ADJUST_RADIUS,
               "Goal adjustment controls must fit inside their row");
_Static_assert(UI_HOME_GOAL_STEPPER_TOP + UI_HOME_GOAL_STEPPER_HEIGHT + 12 <= UI_HOME_GOAL_PRESET_TOP,
               "Leave a visible gap before goal presets");
_Static_assert(UI_HOME_GOAL_PRESET_TOP + UI_HOME_GOAL_PRESET_HEIGHT + 32 <= UI_HOME_GOAL_SAVE_TOP,
               "Leave room for the save error message");
_Static_assert(UI_HOME_GOAL_SAVE_TOP + UI_HOME_GOAL_SAVE_HEIGHT <= UI_NAV_TOUCH_TOP,
               "Keep Save above the navigation touch area");
