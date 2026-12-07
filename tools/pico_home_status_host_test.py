#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Check the PICO minute refresh and the circular continue button's grayscale raster."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
pico = root / "boards/pico/src/main"
nav = root / "main/ui/ui_nav.c"
loop = pico / "app/app_loop.c"
kit = pico / "ui/ui_kit.c"
button = function("draw_continue_base", pico / "apps/app_dashboard.c")
button_background = next(line.strip() for line in button.splitlines() if "{57, card.y" in line)
tick = loop.read_text().split("// Keep the base header current after overlays close.", 1)[1]
tick = tick.split("uint32_t ble_input", 1)[0]
assert "page_exposed" in tick and "!touch.touched" in tick
assert "!ui_keyboard_visible()" in tick and "!app_book_reading_active()" in tick

harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { UI_LOCK_WIDTH = 684, UI_LOCK_HEIGHT = 1216, UI_GRAY_WHITE = 0xff,
       UI_NAV_BACKGROUND_GRAY = 0xe0, APP_MAIN_REFRESH_FAST = 1 };
enum EpdDrawError { EPD_DRAW_SUCCESS, EPD_DRAW_FAILED };
enum EpdDrawMode { MODE_GL16, MODE_DU };
typedef struct { int x, y, width, height; } EpdRect;
typedef struct { uint8_t *fb; void *hl; } app_ctx_t;
typedef int EpdWaveform;
static const EpdWaveform gray_wave, E0470_FOLLOW_WAVEFORM;
static uint8_t frame[UI_LOCK_WIDTH * UI_LOCK_HEIGHT];
static bool visible, fail, fast;
static int64_t minute = -1;
static int s_power_signature, power;
static unsigned paints, exact_scans, power_scans, recoveries;
static uint8_t ui_read_pixel(const uint8_t *fb, int x, int y) { return fb[y * UI_LOCK_WIDTH + x] >> 4; }
static void epd_draw_pixel(int x, int y, uint8_t ink, uint8_t *fb) {
    assert(x >= 0 && x < UI_LOCK_WIDTH && y >= 0 && y < UI_LOCK_HEIGHT);
    fb[y * UI_LOCK_WIDTH + x] = ink & 0xf0;
}
static void ui_fill_rect_fast(EpdRect area, uint8_t ink, uint8_t *fb) {
    for (int y = area.y; y < area.y + area.height; ++y)
        for (int x = area.x; x < area.x + area.width; ++x) epd_draw_pixel(x, y, ink, fb);
}
#define epd_fill_rect ui_fill_rect_fast
static uint8_t ui_contrast_gray(uint8_t ink) { return ink; }
static bool ui_status_visible(const uint8_t *fb) { return fb == frame && visible; }
static unsigned status_radios(void) { return 0; }
static int power_signature(unsigned radios) { return power + radios; }
static void ui_nav_status(uint8_t *fb) {
    ++paints;
    s_power_signature = power;
    epd_draw_pixel(36, 40, (uint8_t)(minute & 15) << 4, fb);
}
static int64_t ui_nav_clock_minute(void) { return minute; }
static int app_settings_main_refresh_mode(void) { return fast; }
static const EpdWaveform *display_main_gray_waveform(void) { return &gray_wave; }
static void check_header(EpdRect area) {
    assert(area.x == 0 && area.y == 12 && area.width == UI_LOCK_WIDTH && area.height == 56);
    assert(ui_read_pixel(frame, 36, 40) == (minute & 15));
    assert(ui_read_pixel(frame, 0, 12) == 14);
    assert(ui_read_pixel(frame, 36, 68) == 10);
}
static enum EpdDrawError update_display_reader_area(void *hl, const EpdWaveform *wave,
                                                     enum EpdDrawMode mode, EpdRect area, bool full) {
    (void)hl;
    assert(wave == &gray_wave && mode == MODE_GL16 && !full);
    check_header(area);
    ++exact_scans;
    return fail ? EPD_DRAW_FAILED : EPD_DRAW_SUCCESS;
}
static enum EpdDrawError update_display_area_diff_with(void *hl, const EpdWaveform *wave,
                                                       enum EpdDrawMode mode, EpdRect area) {
    (void)hl;
    assert(wave == &E0470_FOLLOW_WAVEFORM && mode == MODE_DU);
    check_header(area);
    ++power_scans;
    return EPD_DRAW_SUCCESS;
}
static void guard_draw_result(void *hl, enum EpdDrawError result) {
    (void)hl;
    if (result != EPD_DRAW_SUCCESS) ++recoveries;
}
"""
functions = (
    *(function(name, nav) for name in (
        "ui_nav_status_area", "status_repaint", "ui_nav_refresh_power", "ui_nav_refresh_status")),
    function("refresh_idle_status", loop),
    *(function(name, kit) for name in ("ui_blend_pixel", "clamp_radius", "ui_fill_round_rect_aa")),
)
checks = r"""
static void check_clock(void) {
    app_ctx_t ctx = { .fb = frame };
    memset(frame, 0xa0, sizeof(frame));
    frame[0] = 0xe0;
    assert(refresh_idle_status(&ctx, true, -1) == -1 && !paints);
    minute = 200;
    assert(refresh_idle_status(&ctx, true, -1) == -1 && !paints);
    visible = true;
    assert(refresh_idle_status(&ctx, true, -1) == 200 && paints == 1 && exact_scans == 1);
    assert(refresh_idle_status(&ctx, true, 200) == 200 && paints == 1);
    minute = 201;
    assert(refresh_idle_status(&ctx, false, 200) == 200 && paints == 1);
    fast = true;
    power = 1;
    fail = true;
    assert(refresh_idle_status(&ctx, true, 200) == 200 && paints == 2 && recoveries == 1);
    fail = false;
    assert(refresh_idle_status(&ctx, true, 200) == 201 && paints == 3 && exact_scans == 3);
    power = 2;
    assert(refresh_idle_status(&ctx, true, 201) == 201 && paints == 4 && power_scans == 1);
    minute = 175;
    assert(refresh_idle_status(&ctx, true, 201) == 175 && paints == 5 && exact_scans == 4);
}

static void check_circle(void) {
    uint8_t *fb = frame;
    const EpdRect card = {36, 554, 612, 83};
    memset(fb, 0xe0, sizeof(frame));
    DRAW_BUTTON
    const int left = 57, top = card.y + 15, diameter = 52;
    unsigned shades[16] = {0};
    for (int x = 0; x < diameter; ++x) for (int y = 0; y < diameter; ++y) {
        const int shade = ui_read_pixel(fb, left+x, top+y);
        assert(shade >= 3 && shade <= 14);
        assert(shade == ui_read_pixel(fb, left+diameter-1-x, top+y));
        assert(shade == ui_read_pixel(fb, left+x, top+diameter-1-y));
        ++shades[shade];
    }
    assert(ui_read_pixel(fb, left+26, top+26) == 3 && ui_read_pixel(fb, left, top) == 14);
    assert(ui_read_pixel(fb, left-1, top+26) == 14 && ui_read_pixel(fb, left+52, top+26) == 14);
    unsigned edge_grays = 0;
    for (int shade = 4; shade < 14; ++shade) edge_grays += shades[shade] != 0;
    assert(edge_grays >= 5);
}

int main(void) {
    check_clock();
    check_circle();
    puts("PASS: status time refreshes only the header, coalesces with power changes and retries after scan failure");
    puts("PASS: continue button blends multiple gray levels into the module with symmetric edges");
}
"""
with tempfile.TemporaryDirectory(prefix="pico-status-home-") as directory:
    source = Path(directory) / "test.c"
    binary = source.with_suffix("")
    source.write_text(harness + "\n".join(functions) + checks.replace("DRAW_BUTTON", button_background))
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(source), "-lm", "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
