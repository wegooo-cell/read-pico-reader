/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "book_cover.h"

static inline bool ui_cover_mono_light(const uint8_t *row, unsigned x) {
    return (row[x / 8] & (1u << (x & 7))) != 0;
}

// Analyze the visible crop on a fixed grid. Ambiguous or predominantly dark art keeps its original tone.
static inline bool ui_cover_is_light(const uint8_t *pixels, size_t stride, bool mono, book_crop_t crop) {
    if (!pixels || !crop.width || !crop.height) return false;
    enum { SAMPLES = 16, COUNT = SAMPLES * SAMPLES };
    unsigned total = 0, light = 0;
    for (unsigned y = 0; y < SAMPLES; ++y) {
        const size_t sy = crop.y + (uint64_t)(2 * y + 1) * crop.height / (2 * SAMPLES);
        const uint8_t *row = pixels + sy * stride;
        for (unsigned x = 0; x < SAMPLES; ++x) {
            const unsigned sx = crop.x + (uint64_t)(2 * x + 1) * crop.width / (2 * SAMPLES);
            unsigned tone = row[mono ? sx / 8 : sx];
            if (mono) {
                // Sample neighboring parity so 1-pixel dither cannot alias into pure white or black.
                const unsigned x2 = crop.width < 2 ? sx : sx + 1 < crop.x + crop.width ? sx + 1 : sx - 1;
                const size_t y2 = crop.height < 2 ? sy : sy + 1 < crop.y + crop.height ? sy + 1 : sy - 1;
                const uint8_t *next = pixels + y2 * stride;
                const unsigned white = ui_cover_mono_light(row, sx) + ui_cover_mono_light(row, x2) +
                                       ui_cover_mono_light(next, sx) + ui_cover_mono_light(next, x2);
                tone = (white * 255u + 2) / 4;
            }
            total += tone;
            light += tone >= 144;
        }
    }
    return total >= 144u * COUNT && light > COUNT / 2;
}

// Flip exactly the selected physical pixels, preserving a neighboring nibble on an odd edge.
static inline void ui_night_invert_rows(uint8_t *pixels, size_t stride, int x, int y, int width, int height) {
    for (int row = y; row < y + height; ++row) {
        uint8_t *out = pixels + (size_t)row * stride;
        int left = x, right = x + width;
        if (left & 1) out[left++ / 2] ^= 0xf0;
        if (right & 1) out[--right / 2] ^= 0x0f;
        for (int col = left / 2; col < right / 2; ++col) out[col] ^= 0xff;
    }
}
