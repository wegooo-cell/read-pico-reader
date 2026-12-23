/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>

#include "epd_highlevel.h"

// Show the static track after the panel has been cleared, then animate before painting the first page.
void ui_boot_progress_show(EpdiyHighlevelState *hl, bool animate, const char *label);
void ui_boot_progress_finish(EpdiyHighlevelState *hl);
void ui_boot_progress_cancel(void);

enum { UI_LOADING_RING_RADIUS = 32, UI_LOADING_RING_STEPS = 72 };
EpdRect ui_loading_ring_rect(int cx, int cy, int radius);
void ui_loading_ring_draw(uint8_t *fb, int cx, int cy, int radius, uint8_t background, unsigned progress);
// Present the centered track on white before a restart or the start of a loading sweep.
enum EpdDrawError ui_loading_centered_show(EpdiyHighlevelState *hl, const char *label);
// Draw a segmented sweep from reported conversion progress, then finish and erase before repainting.
void ui_loading_centered_start(EpdiyHighlevelState *hl, const char *label);
void ui_loading_centered_report(unsigned percent);
void ui_loading_centered_finish(EpdiyHighlevelState *hl, bool completed);
void ui_loading_centered_start_labeled(EpdiyHighlevelState *hl, const char *label);
void ui_loading_centered_finish_labeled(EpdiyHighlevelState *hl);
// Let the next page replace the loading screen once any active pulses have settled.
void ui_loading_centered_stop(EpdiyHighlevelState *hl);
enum EpdDrawError ui_loading_ring_present(EpdiyHighlevelState *hl, int cx, int cy, int radius,
                                          bool (*finish_now)(void *), void *context);
