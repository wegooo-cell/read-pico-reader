#pragma once

#if KIIKO_S31_SINGLE_READER
#include "metalio_touch_sound.h"
#include "settings.h"

static inline void ui_s31_touch_feedback(metalio_touch_sound_t sound) {
    metalio_touch_feedback(sound, app_settings_sound_feedback());
}

static inline void ui_s31_switch_feedback(bool enabled) {
    ui_s31_touch_feedback(enabled ? METALIO_TOUCH_ON : METALIO_TOUCH_OFF);
}
#endif
