#!/usr/bin/env python3
"""Exercise Pico's production icon mapping, feedback registration and root transitions."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
NAV = ROOT / "main/ui/ui_nav.c"
LOOP = ROOT / "boards/pico/src/main/app/app_loop.c"

unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { UI_LOCK_WIDTH = 684, UI_LOCK_HEIGHT = 1192, UI_NAV_TOP = 1096,
       UI_NAV_REFRESH_END = 1088, UI_NAV_SELECTION_TOP = 1116,
       UI_NAV_SELECTION_BOTTOM = 1180, UI_NAV_TAB_ICON_PX = 44, UI_GRAY_BLACK = 0, UI_GRAY_WHITE = 0xf0 };
enum { UI_CLICK_NAV };
enum { APP_NAV_MINIMAL, APP_NAV_SQUARE, APP_NAV_ROUND };
typedef enum { APP_REDRAW_NONE, APP_REDRAW_PAGE, APP_REDRAW_FULL } app_redraw_t;
typedef enum {
    UI_ICON_HOUSE, UI_ICON_NAV_SHELF_BOOK, UI_ICON_NAV_FILES_OUTLINE, UI_ICON_HEROICONS_ADJUSTMENTS_HORIZONTAL,
    UI_ICON_NAV_HOME_SELECTED, UI_ICON_NAV_SHELF_SELECTED, UI_ICON_NAV_FILES_SELECTED,
    UI_ICON_NAV_SETTINGS_SELECTED, UI_ICON_NAV_SETTINGS_MIDPOINT
} ui_icon_t;
typedef struct {int x, y, width, height;} EpdRect;
typedef struct {uint8_t *fb; void *hl;} app_ctx_t;
typedef struct {bool root; int tab;} app_desc_t;
typedef enum {
    DISPLAY_MAIN_SWITCH_NONE, DISPLAY_MAIN_SWITCH_ROOT, DISPLAY_MAIN_SWITCH_FILES_TO_SETTINGS,
} display_main_switch_t;
enum EpdDrawError {EPD_DRAW_SUCCESS, EPD_DRAW_FAULT};

static bool s_back_hint_visible, s_power_dismiss_ripple, force_full, fail_scan;
static struct { bool open; } s_quick;
static const app_desc_t home = {true, 0}, shelf = {true, 1};
static const app_desc_t app_files = {true, 2}, app_device_settings = {true, 3};
static const app_desc_t child = {false, 3};
static const app_desc_t *s_presented_root, *s_presented_main;
static display_main_switch_t scope, painted_scope;
static int style, draw_count, registration_count, fill_count, midpoint_pushes, page_presents;
static EpdRect last_fill;
static uint8_t last_gray, sample = 13;
static ui_icon_t drawn[5], registered[4];

static int app_settings_nav_style(void) { return style; }
static uint8_t ui_main_module_gray(void) { return 0xd0; }
static uint8_t ui_contrast_gray(uint8_t gray) { return gray; }
static uint8_t ui_read_pixel(uint8_t *fb, int x, int y) {
    assert(fb && x == UI_LOCK_WIDTH / 2 && y == 1148);
    return sample;
}
static void ui_fill_rect_fast(EpdRect r, uint8_t gray, uint8_t *fb) {
    assert(fb); ++fill_count; last_fill = r; last_gray = gray;
}
static void ui_fill_round_rect(uint8_t *fb, EpdRect r, int radius, uint8_t gray) {
    assert(radius == 44); ui_fill_rect_fast(r, gray, fb);
}
static void ui_draw_icon(uint8_t *fb, int x, int y, int length, ui_icon_t icon, uint8_t gray) {
    assert(fb && y == 1148 && gray == UI_GRAY_BLACK && length == 44);
    assert(x == (icon == UI_ICON_NAV_SETTINGS_MIDPOINT ? 7 : draw_count * 2 + 1) * UI_LOCK_WIDTH / 8);
    drawn[draw_count++] = icon;
}
static void ui_click_feedback_register(uint8_t *fb, EpdRect r, int kind, ui_icon_t icon) {
    assert(fb && kind == UI_CLICK_NAV && r.width == 60 && r.height == 60 && r.y == 1118);
    assert(r.x + 30 == (registration_count * 2 + 1) * UI_LOCK_WIDTH / 8);
    registered[registration_count++] = icon;
}
static bool main_page_ready(app_ctx_t *ctx, const app_desc_t *app) { (void)ctx; return app->root; }
static enum EpdDrawError update_display_nav_feedback(void *hl, EpdRect r) {
    assert(hl && r.width == 48 && r.height == 48 && r.x == 574 && r.y == 1124);
    assert(drawn[draw_count - 1] == UI_ICON_NAV_SETTINGS_MIDPOINT);
    assert(page_presents == 0);
    ++midpoint_pushes;
    return fail_scan ? EPD_DRAW_FAULT : EPD_DRAW_SUCCESS;
}
static void guard_draw_result(void *hl, enum EpdDrawError error) { assert(hl && error == (fail_scan ? EPD_DRAW_FAULT : EPD_DRAW_SUCCESS)); }
static void display_request_full_refresh(void) { force_full = true; }
static display_main_switch_t display_main_root_switch_set(display_main_switch_t transition) {
    display_main_switch_t previous = scope;
    scope = transition;
    return previous;
}
static void ui_nav_draw(uint8_t *fb, int active);
static void app_present_impl(app_ctx_t *ctx, const app_desc_t *app, app_redraw_t redraw) {
    assert(ctx && app && redraw != APP_REDRAW_NONE);
    ++page_presents;
    painted_scope = scope;
    draw_count = registration_count = 0;
    ui_nav_draw(ctx->fb, app->tab);
}
'''

for name in ("nav_tab_center_x", "nav_tab_center_y", "ui_nav_tab_icon", "ui_nav_draw_settings_midpoint"):
    unit += function(name, NAV) + "\n"
# The source contains a Metalio implementation with the same name.
pico = NAV.read_text().split("\nstatic int nav_tab_center_x", 1)[1]
pico_draw = pico.index("void ui_nav_draw(uint8_t *fb, int active)")
unit += pico[pico_draw:pico.index("\n#endif", pico_draw)] + "\n"
unit += function("app_present", LOOP) + "\n"
unit += r'''
static void check_drawn(int active) {
    assert(draw_count == 4 && registration_count == 4);
    for (int i = 0; i < 4; ++i) {
        assert(drawn[i] == (ui_icon_t)(i + (i == active ? 4 : 0)));
        assert(registered[i] == drawn[i]);
    }
}
static void switch_page(app_ctx_t *ctx, const app_desc_t *from, const app_desc_t *to,
                        app_redraw_t redraw, bool motion, display_main_switch_t expected) {
    s_presented_main = s_presented_root = from;
    draw_count = registration_count = fill_count = midpoint_pushes = page_presents = 0;
    app_present(ctx, to, redraw);
    assert(midpoint_pushes == motion && page_presents == 1 && painted_scope == expected);
    assert(scope == DISPLAY_MAIN_SWITCH_NONE);
    check_drawn(to->tab);
}
int main(void) {
    uint8_t pixel = 0;
    app_ctx_t ctx = {.fb = &pixel, .hl = &pixel};

    for (style = APP_NAV_MINIMAL; style <= APP_NAV_ROUND; ++style) {
        for (int active = 0; active < 4; ++active) {
            draw_count = registration_count = fill_count = 0;
            s_back_hint_visible = true;
            ui_nav_draw(&pixel, active);
            check_drawn(active);
            assert(!s_back_hint_visible && fill_count == (style == APP_NAV_MINIMAL ? 1 : 2));
        }
        draw_count = fill_count = 0;
        EpdRect rect = ui_nav_draw_settings_midpoint(&pixel);
        assert(drawn[0] == UI_ICON_NAV_SETTINGS_MIDPOINT && draw_count == 1 && fill_count == 1);
        assert(rect.x == last_fill.x && rect.y == last_fill.y && rect.width == 48 && rect.height == 48);
        assert(last_gray == sample << 4);
    }
    style = APP_NAV_ROUND;
    switch_page(&ctx, &app_files, &app_device_settings, APP_REDRAW_PAGE, true, DISPLAY_MAIN_SWITCH_FILES_TO_SETTINGS);
    switch_page(&ctx, &app_device_settings, &shelf, APP_REDRAW_PAGE, true, DISPLAY_MAIN_SWITCH_ROOT);
    switch_page(&ctx, &home, &shelf, APP_REDRAW_PAGE, false, DISPLAY_MAIN_SWITCH_ROOT);
    switch_page(&ctx, &app_device_settings, &app_device_settings, APP_REDRAW_PAGE, false, DISPLAY_MAIN_SWITCH_NONE);
    switch_page(&ctx, NULL, &app_device_settings, APP_REDRAW_PAGE, false, DISPLAY_MAIN_SWITCH_NONE);
    switch_page(&ctx, &app_device_settings, &child, APP_REDRAW_PAGE, false, DISPLAY_MAIN_SWITCH_NONE);
    switch_page(&ctx, &home, &app_device_settings, APP_REDRAW_FULL, false, DISPLAY_MAIN_SWITCH_NONE);
    s_quick.open = true;
    switch_page(&ctx, &home, &app_device_settings, APP_REDRAW_PAGE, false, DISPLAY_MAIN_SWITCH_ROOT);
    s_quick.open = false;
    fail_scan = true;
    switch_page(&ctx, &app_device_settings, &home, APP_REDRAW_PAGE, true, DISPLAY_MAIN_SWITCH_ROOT);
    assert(force_full);

    puts("PASS: four Pico selections and press glyphs; Settings-only local midpoint, both directions, overlay skip and scan-failure recovery.");
}
'''

with tempfile.TemporaryDirectory(prefix="pico-nav-selection-") as tmp:
    fixture = Path(tmp) / "test.c"
    fixture.write_text(unit)
    exe = fixture.with_suffix("")
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(fixture), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
