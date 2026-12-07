#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "epdiy.h"

enum { UI_ROOT_RAW_HOME_ART = 5 };

typedef struct {
    unsigned id;
    EpdRect area;
    unsigned steps;
    void (*draw_step)(uint8_t *fb, unsigned id, unsigned step);
    uint64_t revision;
    bool white_background;
} ui_root_raw_art_t;

/// 绘制到目标画布，由调用方提供底色和实时内容。/ Draw to the target canvas over the caller's background, before live layers.
void ui_root_raw_draw(uint8_t *fb, const ui_root_raw_art_t *art);
/// 推进一个空闲绘制步骤。/ Return true when this art advances one idle prepaint step.
bool ui_root_raw_prime(const ui_root_raw_art_t *art);
void ui_root_raw_stop(void);
void ui_root_raw_release(void);
/// 为书架让出非首页成品。/ Reclaim other root art under shelf memory pressure.
void ui_root_raw_trim_for_shelf(size_t min_free);

bool app_home_prime_root(void);
bool app_settings_prime_root(void);
bool app_files_prime_root(void);

#ifdef KIIKO_LOCAL_LATENCY
bool ui_root_raw_probe_enabled(void);
void ui_root_raw_set_probe(bool enabled);
#endif
