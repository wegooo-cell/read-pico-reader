/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "ui_lock_pattern.h"
#include <stddef.h>

typedef struct {
    const uint8_t *gray;
    unsigned width, height;
    float left, top, inverse_scale;
    float margin, near_tone, far_tone;
    bool extend_vertically;
} lock_cover_layout_t;

static inline float lock_clamp(float value, float low, float high) {
    return value < low ? low : value > high ? high : value;
}

static inline float lock_source_sample(const lock_cover_layout_t *image, float x, float y) {
    x = lock_clamp(x, 0, image->width - 1);
    y = lock_clamp(y, 0, image->height - 1);
    const unsigned left = (unsigned)x, top = (unsigned)y;
    const unsigned right = left + 1 < image->width ? left + 1 : left;
    const unsigned bottom = top + 1 < image->height ? top + 1 : top;
    const float fx = x - left, fy = y - top;
    const uint8_t *row0 = image->gray + (size_t)top * image->width;
    const uint8_t *row1 = image->gray + (size_t)bottom * image->width;
    const float a = row0[left] + (row0[right] - row0[left]) * fx;
    const float b = row1[left] + (row1[right] - row1[left]) * fx;
    return a + (b - a) * fy;
}

static inline float lock_edge_tone(const lock_cover_layout_t *image, bool far_side) {
    const bool vertical = image->extend_vertically;
    const unsigned length = vertical ? image->width : image->height;
    const unsigned stride = vertical ? 1 : image->width;
    const size_t start = !far_side ? 0 : vertical ? (size_t)(image->height - 1) * image->width
                                                 : image->width - 1;
    unsigned sum = 0;
    for (unsigned i = 0; i < length; ++i) sum += image->gray[start + (size_t)i * stride];
    return (float)sum / length;
}

static inline lock_cover_layout_t lock_cover_layout(const uint8_t *gray, unsigned width, unsigned height,
                                                          bool preserve_cover) {
    const float scale_x = (float)PICO_DOT_LOCK_WIDTH / width;
    const float scale_y = (float)PICO_DOT_LOCK_HEIGHT / height;
    const bool wide = scale_x < scale_y;
    const float scale = (wide == preserve_cover) ? scale_x : scale_y;
    lock_cover_layout_t image = {
        .gray = gray,
        .width = width,
        .height = height,
        .left = (PICO_DOT_LOCK_WIDTH - width * scale) * .5f,
        .top = (PICO_DOT_LOCK_HEIGHT - height * scale) * .5f,
        .inverse_scale = 1.f / scale,
        .extend_vertically = wide,
    };
    if (preserve_cover) {
        image.margin = wide ? image.top : image.left;
        image.near_tone = lock_edge_tone(&image, false);
        image.far_tone = lock_edge_tone(&image, true);
    }
    return image;
}

static inline float lock_cover_tone(const lock_cover_layout_t *image, float x, float y, float sx, float sy) {
    const float tone = lock_source_sample(image, sx, sy);
    if (image->margin <= 0.f) return tone;
    const bool vertical = image->extend_vertically;
    const float coordinate = vertical ? y : x;
    const float canvas_extent = vertical ? PICO_DOT_LOCK_HEIGHT : PICO_DOT_LOCK_WIDTH;
    const bool near_side = coordinate < image->margin;
    const float distance = near_side ? image->margin - coordinate
                                     : coordinate - (canvas_extent - image->margin);
    if (distance <= 0.f) return tone;

    /* 沿书封边缘扩散灰度，再渐渐融入边缘底色。/ Diffuse tones along the cover edge, then fade toward its base shade. */
    const float radius = lock_clamp(distance * .45f, 0.f, 64.f) * image->inverse_scale;
    const float dx = vertical ? radius : 0.f;
    const float dy = vertical ? 0.f : radius;
    const float softened = (3.f * tone
        + 2.f * (lock_source_sample(image, sx - dx * .5f, sy - dy * .5f)
                + lock_source_sample(image, sx + dx * .5f, sy + dy * .5f))
        + lock_source_sample(image, sx - dx, sy - dy)
        + lock_source_sample(image, sx + dx, sy + dy)) / 9.f;
    const float t = lock_clamp(distance / image->margin * 1.18f, 0.f, 1.f);
    const float fade = .92f * t * t * (3.f - 2.f * t);
    const float border = near_side ? image->near_tone : image->far_tone;
    return softened + (border - softened) * fade;
}
