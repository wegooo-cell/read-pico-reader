/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_lock_cover_layout.h"

enum {
    SCREEN_PERIOD = 10,
    PHASE_PERIOD = SCREEN_PERIOD * 2,
    QUARTER_PHASE = PHASE_PERIOD / 4,
    MAX_SPOT = 2 * QUARTER_PHASE * QUARTER_PHASE,
    SUBSAMPLES = 4,
    SAMPLES_PER_PERIOD = SCREEN_PERIOD * SCREEN_PERIOD * SUBSAMPLES,
    BLACK_POINT = 45,
    WHITE_POINT = 200,
};

static int spot_axis(int phase) {
    const int wrapped = phase % PHASE_PERIOD;
    const int distance = wrapped <= PHASE_PERIOD / 2 ? wrapped : PHASE_PERIOD - wrapped;
    const int quarter_sq = QUARTER_PHASE * QUARTER_PHASE;
    if (distance <= QUARTER_PHASE) return quarter_sq - distance * distance;
    const int opposite = PHASE_PERIOD / 2 - distance;
    return opposite * opposite - quarter_sq;
}

static void screen_thresholds(uint8_t screen[SCREEN_PERIOD][SCREEN_PERIOD][SUBSAMPLES]) {
    uint16_t ranks[2 * MAX_SPOT + 1] = {0};
    for (int y = 0; y < SCREEN_PERIOD; ++y) {
        for (int x = 0; x < SCREEN_PERIOD; ++x) {
            /* 45° 加网，黑点在暗处相接，留下圆形纸白。/ A 45° screen joins ink dots around round white holes in shadows. */
            for (int point = 0; point < SUBSAMPLES; ++point) {
                const int sx = point % 2;
                const int sy = point / 2;
                const int u = 2 * (x + y) + 1 + sx + sy;
                const int v = 2 * (x - y + SCREEN_PERIOD) + sx - sy;
                const int spot = MAX_SPOT + spot_axis(u) + spot_axis(v);
                screen[y][x][point] = spot;
                ++ranks[spot];
            }
        }
    }
    /* 以网点面积匹配墨量。/ Rank samples by spot strength to map tone to ink area. */
    unsigned covered = 0;
    for (int spot = 2 * MAX_SPOT; spot >= 0; --spot) {
        const unsigned count = ranks[spot];
        ranks[spot] = (covered * 255 + count * 127) / SAMPLES_PER_PERIOD;
        covered += count;
    }
    for (int y = 0; y < SCREEN_PERIOD; ++y) {
        for (int x = 0; x < SCREEN_PERIOD; ++x) {
            for (int point = 0; point < SUBSAMPLES; ++point)
                screen[y][x][point] = ranks[screen[y][x][point]];
        }
    }
}

bool ui_lock_press_art(const uint8_t *gray, unsigned width, unsigned height, bool preserve_cover,
                     ui_dot_lock_pixel_fn pixel, void *canvas) {
    if (!gray || !width || !height || !pixel || width > 8192 || height > 8192) return false;
    const lock_cover_layout_t image = lock_cover_layout(gray, width, height, preserve_cover);
    uint8_t screen[SCREEN_PERIOD][SCREEN_PERIOD][SUBSAMPLES];
    screen_thresholds(screen);
    static const uint8_t paper[SUBSAMPLES + 1] = {255, 187, 136, 68, 0};
    /* 每 2×2 像素采一次原图，逐像素应用网点。/ Sample the image per 2×2 block and apply the screen per pixel. */
    _Static_assert(PICO_DOT_LOCK_WIDTH % 2 == 0 && PICO_DOT_LOCK_HEIGHT % 2 == 0 &&
                   SCREEN_PERIOD % 2 == 0, "Even output and screen dimensions");
    for (int y = 0; y < PICO_DOT_LOCK_HEIGHT; y += 2) {
        const float source_y = (y + 1 - image.top) * image.inverse_scale - .5f;
        const int screen_y = y % SCREEN_PERIOD;
        for (int x = 0; x < PICO_DOT_LOCK_WIDTH; x += 2) {
            const float source_x = (x + 1 - image.left) * image.inverse_scale - .5f;
            const float value = lock_cover_tone(&image, x + 1, y + 1, source_x, source_y);
            if (value >= WHITE_POINT) continue;
            const int ink = value <= BLACK_POINT ? 255 :
                (int)((WHITE_POINT - value) * (255.f / (WHITE_POINT - BLACK_POINT)) + .5f);
            const int screen_x = x % SCREEN_PERIOD;
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const uint8_t *threshold = screen[screen_y + dy][screen_x + dx];
                    const int hits = (ink > threshold[0]) + (ink > threshold[1])
                                   + (ink > threshold[2]) + (ink > threshold[3]);
                    if (hits) pixel(canvas, x + dx, y + dy, paper[hits]);
                }
            }
        }
    }
    return true;
}
