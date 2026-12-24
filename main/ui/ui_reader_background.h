/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "epdiy.h"
// Preparation performs bounded file IO; painting never reads files or allocates.
// 原尺寸4位背景单份最多415872B，正文不重缩放。
// Native-resolution 4-bit wallpaper (<=415872B); no second resident cache or per-page image rescale.
// 正文固定屏幕坐标，预览和实际使用相同灰度。
// Blended reading backgrounds use fixed screen coordinates; preview shows the same source tones.
bool ui_reader_background_prepare(const char *path);
void ui_reader_background_release(void);
void ui_reader_background_paint(uint8_t *fb, EpdRect area, bool blend);
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
// Returns layout coordinates only for the currently prepared image and its native canvas.
bool ui_reader_background_frame(const char *path, EpdRect *frame);
/// Fast in-memory check (no SD stat) that `path` is already decoded at the active display geometry.
bool ui_reader_background_matches_loaded(const char *path);
/// Both frames use the daytime panel palette. True only when changed pixels are on white artwork.
bool ui_reader_background_changes_on_white(const uint8_t *front, const uint8_t *back, EpdRect area);
/// When fit_top > 0 (Option B), map full background into [fit_top, screen_height); fit_top == 0 uses 1:1 coordinates.
void ui_reader_background_paint_fit(uint8_t *fb, EpdRect area, int fit_top);
/// Single-pass copy+blend from `src` to `dst` using the pre-rotated FB cache, leaving rows y < min_y unblended.
/// Returns false when the FB cache is unavailable so callers fall back to memcpy + ui_reader_background_paint_fit.
bool ui_reader_background_copy_blend_fit(uint8_t *dst, const uint8_t *src, size_t bytes, int fit_top, int min_y);
bool ui_reader_background_changes_on_white_fit(const uint8_t *front, const uint8_t *back, EpdRect area, int fit_top);
#endif
