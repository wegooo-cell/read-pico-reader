/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stddef.h>
#include "settings.h"

enum { PICO_DOT_LOCK_WIDTH = 684, PICO_DOT_LOCK_HEIGHT = 1216, UI_LOCK_PATTERN_PATH_MAX = 288 };
typedef void (*ui_dot_lock_pixel_fn)(void *canvas, int x, int y, uint8_t gray);

bool ui_lock_press_art(const uint8_t *gray, unsigned width, unsigned height, bool preserve_cover,
                       ui_dot_lock_pixel_fn pixel, void *canvas);
bool ui_lock_rings_art(const uint8_t *gray, unsigned width, unsigned height, bool preserve_cover,
                       ui_dot_lock_pixel_fn pixel, void *canvas);
bool ui_lock_pattern_art(uint8_t style, const uint8_t *gray, unsigned width, unsigned height,
                         bool preserve_cover, ui_dot_lock_pixel_fn pixel, void *canvas);
static inline bool ui_lock_pattern_style(uint8_t style) { return style == APP_LOCK_PRESS || style == APP_LOCK_RINGS; }
uint8_t ui_lock_pattern_effective_style(bool reader);
bool ui_lock_pattern_source_path(uint8_t style, app_lock_art_source_t *source, char *path, size_t capacity);
bool ui_lock_pattern_draw(uint8_t *frame, uint8_t style, app_lock_art_source_t source, const char *path);
bool ui_lock_pattern_draw_selected(uint8_t *frame, uint8_t style);
