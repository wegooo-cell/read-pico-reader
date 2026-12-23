#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    METALIO_TOUCH_ICON, METALIO_TOUCH_KEY, METALIO_TOUCH_CANDIDATE,
    METALIO_TOUCH_DELETE, METALIO_TOUCH_ON, METALIO_TOUCH_OFF,
    METALIO_TOUCH_CONFIRM, METALIO_TOUCH_SOUND_COUNT
} metalio_touch_sound_t;

/// 启动异步喇叭工作任务。/ Start the asynchronous speaker worker.
void metalio_touch_sound_init(void);
/// 静音预备喇叭。/ Prepare the muted speaker.
void metalio_touch_sound_prepare(void);
/// 清掉尚未播放的声音。/ Drop pending sounds.
void metalio_touch_sound_clear(void);
/// 供电停放前停止喇叭，恢复后异步预备。/ Stop before rail parking, prepare asynchronously after wake.
void metalio_touch_sound_suspend(void);
void metalio_touch_sound_resume(void);
/// 一次已接受的操作，两个反馈渠道独立。/ One accepted action, respecting each feedback channel separately.
void metalio_touch_feedback(metalio_touch_sound_t sound, bool audio);
/// 防止页面已给出反馈时路由再发一次。/ Avoid generic feedback when a page already emitted a specific sound.
uint32_t metalio_touch_feedback_sequence(void);
#ifdef KIIKO_LOCAL_LATENCY
void metalio_touch_sound_probe(void);
#endif
