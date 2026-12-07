/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_lock_cover_layout.h"

#include <math.h>

bool ui_lock_rings_art(const uint8_t *gray, unsigned width, unsigned height, bool preserve_cover,
                     ui_dot_lock_pixel_fn pixel, void *canvas) {
    if (!gray || !width || !height || !pixel || width > 8192 || height > 8192) return false;

    const lock_cover_layout_t image = lock_cover_layout(gray, width, height, preserve_cover);

    const float center_x = PICO_DOT_LOCK_WIDTH * .39f;
    const float center_y = PICO_DOT_LOCK_HEIGHT * .55f;
    const float pitch = 9.5f;
    const float black_point = 51.f;
    const float white_point = 235.f;
    const float detail_radius = 5.f * image.inverse_scale;
    for (int y = 0; y < PICO_DOT_LOCK_HEIGHT; ++y) {
        const float dy = y + .5f - center_y;
        const float source_y = (y + .5f - image.top) * image.inverse_scale - .5f;
        for (int x = 0; x < PICO_DOT_LOCK_WIDTH; ++x) {
            const float source_x = (x + .5f - image.left) * image.inverse_scale - .5f;
            const float tone = lock_cover_tone(&image, x + .5f, y + .5f, source_x, source_y);

            if (tone <= black_point) {
                pixel(canvas, x, y, 0);
                continue;
            }
            /* 保留高光间的细线，网线宽度随局部亮度变化。/ Highlights retain thin ink arcs whose width follows the source tone. */
            const float brightness = lock_clamp((tone - black_point) / (white_point - black_point), 0.f, 1.f);
            const float white_width = pitch * .89f * brightness * (1.13f - .13f * brightness);
            const float dx = x + .5f - center_x;
            const float radius = sqrtf(dx * dx + dy * dy);
            const float ring = radius - pitch * floorf(radius / pitch + .5f);
            float coverage = lock_clamp(white_width / 2.f - fabsf(ring) + .5f, 0.f, 1.f);
            if (coverage < 1.f && tone > 154.f && source_x >= 0 && source_y >= 0 &&
                source_x <= width - 1 && source_y <= height - 1) {
                /* 提亮反差较大的细节，让书名字形跨过细环仍能辨认。/ Lift bright edges so narrow title strokes survive the rings. */
                const float local = (lock_source_sample(&image, source_x - detail_radius, source_y)
                                   + lock_source_sample(&image, source_x + detail_radius, source_y)
                                   + lock_source_sample(&image, source_x, source_y - detail_radius)
                                   + lock_source_sample(&image, source_x, source_y + detail_radius)) * .25f;
                const float edge = lock_clamp((tone - local - 12.f) / 52.f, 0.f, 1.f);
                coverage += (1.f - coverage) * edge * lock_clamp((tone - 154.f) / 80.f, 0.f, 1.f);
            }
            const float highlight = lock_clamp((tone - 217.f) / 38.f, 0.f, 1.f);
            coverage += (1.f - coverage) * highlight * .55f;
            const unsigned shade = (unsigned)(coverage * 15.f + .5f);
            if (shade != 15) pixel(canvas, x, y, shade * 17);
        }
    }
    return true;
}
