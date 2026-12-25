#pragma once

#if KIIKO_S31_SINGLE_READER
#include "metalio_hw.h"

static inline uint32_t ui_s31_touch_feedback_sequence(void) {
    return metalio_haptic_sequence();
}

static inline void ui_s31_touch_feedback(void) {
    (void)metalio_haptic_click();
}

static inline void ui_s31_switch_feedback(bool enabled) {
    (void)enabled;
    (void)metalio_haptic_click();
}
#endif
