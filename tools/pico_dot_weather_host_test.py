#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Check the production circular weather raster, its update paths, and the saved option."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
pico = root / "boards/pico/src/main"
widget = pico / "apps/dashboard_widgets.inc"
kit = pico / "ui/ui_kit.c"
settings = pico / "settings.c"
header = (root / "main/settings.h").read_text()
source = widget.read_text()
prefs = settings.read_text()
options = header[header.index("typedef enum {\n    APP_HOME_WIDGET_COVER,"):header.index("app_home_widget_mode_t app_settings_home_widget_mode(")]
weather = (pico / "apps/dashboard_dot_weather.inc").read_text()
epd = pico.parent / "components/epdiy/src/epdiy.c"
parser = argparse.ArgumentParser()
parser.add_argument("--preview", type=Path, help="Write a PGM raster of the weather and clock side by side")
args = parser.parse_args()

harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
enum { UI_LOCK_WIDTH=684, UI_LOCK_HEIGHT=1216, UI_GRAY_BLACK=0, ESP_OK=0 };
typedef struct {int x,y,width,height;} EpdRect;
static uint8_t frame[UI_LOCK_WIDTH * UI_LOCK_HEIGHT], expected[sizeof(frame)], saved_options;
static bool fail_save;
static struct { bool valid; unsigned revision; char condition[32]; int temperature; } s_weather;
static unsigned app_settings_home_weather_revision(void) { return 7; }
static uint8_t ui_main_module_gray(void) { return 0xe0; }
#define NVS_KEY_HOME_WIDGET_MODE "home_wg_v2"
static int home_preference_save(const char *key,uint8_t value) {
    assert(strcmp(key,NVS_KEY_HOME_WIDGET_MODE)==0);
    if (fail_save) return -1;
    saved_options=value;
    return ESP_OK;
}
static bool app_settings_clock_12h(void) { return false; }
static EpdRect ui_rect_union(EpdRect a,EpdRect b) {(void)a; return b;}
static void epd_draw_pixel(int x,int y,uint8_t ink,uint8_t *fb) {
    assert(x>=0 && y>=0 && x<UI_LOCK_WIDTH && y<UI_LOCK_HEIGHT);
    fb[y*UI_LOCK_WIDTH+x]=ink&0xf0;
}
static uint8_t ui_read_pixel(const uint8_t *fb,int x,int y) {return fb[y*UI_LOCK_WIDTH+x]>>4;}
static void ui_fill_rect_fast(EpdRect r,uint8_t ink,uint8_t *fb) {
    for (int y=r.y;y<r.y+r.height;++y) for (int x=r.x;x<r.x+r.width;++x) epd_draw_pixel(x,y,ink,fb);
}
static void epd_draw_vline(int x, int y, int height, uint8_t ink, uint8_t *fb) {
    for (int row = 0; row < height; ++row) epd_draw_pixel(x, y + row, ink, fb);
}
"""
layout = source[source.index("typedef enum { HOME_ELEMENT_EMPTY"):source.index("typedef enum { HOME_LAYOUT_SINGLE")]
layout += source[source.index("static const home_element_t s_widget_elements"):source.index("static const char *home_weather_place")]
layout += "enum { HOME_DOT_GRID=20 };\n"
layout += source[source.index("enum { HOME_DOT_DIGIT_COLUMNS"):source.index("static void dot_clock_digits")]
layout += "\n".join(function(name, widget) for name in (
    "home_widget_pair", "home_widget_has", "home_widget_card", "home_widget_dot_square",
    "home_dot_square_pitch", "home_widget_clock_card", "dot_clock_digits", "draw_home_dot_clock_points"))
settings_code = prefs[prefs.index("enum {\n    HOME_WIDGET_BACKGROUND"):prefs.index("static bool s_sound_feedback, s_battery_percent")]
settings_code += "\n".join(function(name, settings) for name in (
    "app_settings_home_widget_mode", "app_settings_home_widget_background", "app_settings_home_compact_clock",
    "app_settings_home_dot_weather", "app_settings_set_home_widgets"))
aa = "\n".join(function(name, kit) for name in ("ui_blend_pixel", "clamp_radius", "ui_fill_round_rect_aa"))
circles = "\n".join(function(name, epd) for name in ("epd_fill_circle_helper", "epd_fill_circle"))
checks = r"""

static void set_weather(const char *condition, int degrees) {
    s_weather.valid = condition != NULL;
    s_weather.revision = app_settings_home_weather_revision();
    s_weather.temperature = degrees;
    snprintf(s_weather.condition, sizeof(s_weather.condition), "%s", condition ? condition : "");
}

static void check_matrix(void) {
    unsigned total = 0;
    for (int row = 0; row < HOME_DOT_GRID; ++row) {
        for (int col = 0; col < HOME_DOT_GRID; ++col) {
            const bool in_grid = round_weather_cell(row, col);
            assert(in_grid == round_weather_cell(col, row));
            assert(in_grid == round_weather_cell(HOME_DOT_GRID - 1 - row, col));
            total += in_grid;
        }
    }
    assert(total == 316 && !round_weather_cell(0, 0));
    for (unsigned icon = 0; icon < sizeof(round_weather_icons) / sizeof(round_weather_icons[0]); ++icon) {
        for (int row = 0; row < ROUND_WEATHER_ICON_SIZE; ++row) {
            assert(strlen(round_weather_icons[icon][row]) == ROUND_WEATHER_ICON_SIZE);
            for (int col = 0; col < ROUND_WEATHER_ICON_SIZE; ++col) {
                if (round_weather_icons[icon][row][col] == '#')
                    assert(round_weather_cell(row,
                                              col + (HOME_DOT_GRID - ROUND_WEATHER_ICON_SIZE) / 2));
            }
        }
    }
    for (int row = 0; row < ROUND_WEATHER_ICON_SIZE; ++row) {
        for (int col = 0; col < ROUND_WEATHER_ICON_SIZE; ++col) {
            const char sun = round_weather_icons[DOT_SUN][row][col];
            assert(sun == round_weather_icons[DOT_SUN][col][row]);
            assert(sun == round_weather_icons[DOT_SUN][row][ROUND_WEATHER_ICON_SIZE - 1 - col]);
            if (row >= 2 && row < 8 && col >= 2 && col < 8) {
                const int dx = 2 * col - ROUND_WEATHER_ICON_SIZE + 1;
                const int dy = 2 * row - ROUND_WEATHER_ICON_SIZE + 1;
                assert((sun == '#') == (dx * dx + dy * dy <= 28));
            }
        }
    }
    assert(round_weather_icons[DOT_SUN][0][4] == '#' &&
           round_weather_icons[DOT_SUN][4][0] == '#');
    for (int degrees = -999; degrees <= 999; ++degrees) {
        uint32_t label[ROUND_WEATHER_TEMP_H] = {0};
        round_weather_temperature(label, true, degrees);
        for (int row = 0; row < ROUND_WEATHER_TEMP_H; ++row) {
            assert(label[row] < (1u << HOME_DOT_GRID));
            for (int col = 0; col < HOME_DOT_GRID; ++col) {
                if ((label[row] >> (HOME_DOT_GRID - 1 - col)) & 1u)
                    assert(round_weather_cell(row + ROUND_WEATHER_TEMP_Y, col));
            }
        }
    }
}

static void check_update_paths(EpdRect card, bool background) {
    const EpdRect square = home_widget_dot_square(card);
    const int pitch = home_dot_square_pitch(square);
    const int first_x = square.x + (square.width - (HOME_DOT_GRID - 1) * pitch) / 2;
    const int first_y = square.y + (square.height - (HOME_DOT_GRID - 1) * pitch) / 2;
    memset(frame, 0xf0, sizeof(frame));
    epd_draw_pixel(card.x - 1, card.y, 0x60, frame);
    set_weather("小雨", 24);
    draw_home_dot_weather(frame, card, background);
    assert(ui_read_pixel(frame, square.x, square.y) == 15);
    assert(ui_read_pixel(frame, first_x - pitch / 2, square.y + square.height / 2) ==
           (background ? 14 : 15));
    for (int row = 0; row < HOME_DOT_GRID; ++row) {
        for (int col = 0; col < HOME_DOT_GRID; ++col) {
            const unsigned gray = ui_read_pixel(frame, first_x + col * pitch, first_y + row * pitch);
            if (round_weather_cell(row, col)) assert(gray == 12 || gray == 0);
            else assert(gray >= 14);
        }
    }
    memcpy(expected, frame, sizeof(frame));

    ui_fill_rect_fast(square, 0xf0, frame);
    if (background) draw_home_dot_weather_base(frame, square);
    draw_home_dot_weather(frame, card, false);
    assert(!memcmp(frame, expected, sizeof(frame)));

    set_weather("暴雪", -5);
    ui_fill_rect_fast(square, 0xf0, frame);
    draw_home_dot_weather(frame, square, background);
    memcpy(expected, frame, sizeof(frame));
    ui_fill_rect_fast(square, 0xf0, frame);
    draw_home_dot_weather(frame, card, background);
    assert(!memcmp(frame, expected, sizeof(frame)));

    set_weather("晴", 22);
    s_weather.revision--;
    ui_fill_rect_fast(square, 0xf0, frame);
    draw_home_dot_weather(frame, square, background);
    memcpy(expected, frame, sizeof(frame));
    set_weather(NULL, 0);
    ui_fill_rect_fast(square, 0xf0, frame);
    draw_home_dot_weather(frame, card, background);
    assert(!memcmp(frame, expected, sizeof(frame)));
    assert(ui_read_pixel(frame, card.x - 1, card.y) == 6);
}

static void draw_pair(app_home_widget_mode_t mode, int sky_slot) {
    const EpdRect sky_card = home_widget_card(mode, sky_slot);
    const EpdRect sky = home_widget_dot_square(sky_card);
    const EpdRect clock = home_widget_clock_card(mode, 1 - sky_slot, true);
    assert(sky.height == sky.width && clock.height == sky.height && clock.y == sky.y);
    memset(frame, 0xf0, sizeof(frame));
    ui_fill_round_rect_aa(frame, clock, 32, 0xe0);
    draw_home_dot_clock_points(frame, clock, 938, 938, true);
    set_weather("小雨", 24);
    draw_home_dot_weather(frame, sky_card, true);
    assert(ui_read_pixel(frame, sky.x, sky.y) == 15);
    assert(ui_read_pixel(frame, sky.x + sky.width / 2, sky.y) == 14);
}
static void check_preferences(void) {
    s_home_widget_options=APP_HOME_WIDGET_PAIR|HOME_WIDGET_BACKGROUND|HOME_WIDGET_DOT_CLOCK;
    assert(!app_settings_home_dot_weather());
    fail_save=true;
    assert(!app_settings_set_home_widgets(APP_HOME_WIDGET_PAIR,true,HOME_CLOCK_DOT,true));
    assert(!app_settings_home_dot_weather());
    fail_save=false;
    assert(app_settings_set_home_widgets(APP_HOME_WIDGET_PAIR,true,HOME_CLOCK_DOT,true));
    s_home_widget_options=saved_options;
    assert(app_settings_home_widget_mode()==APP_HOME_WIDGET_PAIR && app_settings_home_widget_background());
    assert(app_settings_home_compact_clock()==HOME_CLOCK_DOT && app_settings_home_dot_weather());
    assert(app_settings_set_home_widgets(APP_HOME_WIDGET_WEATHER,false,HOME_CLOCK_DOT,false));
    assert(app_settings_home_widget_mode()==APP_HOME_WIDGET_WEATHER && !app_settings_home_dot_weather());
}
int main(int argc, char **argv) {
    const char *conditions[]={"晴","多云","阴","暴雪","小雨","中雨","大雨","雨夹雪","雷阵雨",
                              "大雾","霾","冻雨","浮尘","强沙尘暴","天气"};
    for (unsigned i=0;i<sizeof(conditions)/sizeof(conditions[0]);++i)
        assert((unsigned)home_dot_weather_icon(conditions[i])==i);
    check_preferences();
    check_matrix();
    for (int background = 0; background <= 1; ++background) {
        check_update_paths(home_widget_card(APP_HOME_WIDGET_PAIR_WEATHER_FIRST, 0), background);
        check_update_paths(home_widget_card(APP_HOME_WIDGET_PAIR, 1), background);
        check_update_paths(home_widget_card(APP_HOME_WIDGET_WEATHER, 0), background);
    }
    draw_pair(APP_HOME_WIDGET_PAIR_WEATHER_FIRST, 0);
    draw_pair(APP_HOME_WIDGET_PAIR, 1);
    if (argc>1) {
        FILE *image=fopen(argv[1],"wb");
        assert(image);
        const int top=147,height=338;
        fprintf(image,"P5\n%d %d\n255\n",UI_LOCK_WIDTH,height);
        for (int y=top;y<top+height;++y)
            for (int x=0;x<UI_LOCK_WIDTH;++x) fputc(ui_read_pixel(frame,x,y)*17,image);
        assert(fclose(image)==0);
    }
    puts("PASS: 15 compact weather icons, round sun on both axes, signed temperatures without clipping, both slot orders, direct/cache/partial raster parity, saved style");
}
"""
with tempfile.TemporaryDirectory(prefix="pico-dot-weather-") as directory:
    unit = Path(directory) / "test.c"
    binary = unit.with_suffix("")
    unit.write_text("\n".join((harness, circles, options, layout, settings_code, aa, weather, checks)))
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(unit), "-lm", "-o", str(binary)], check=True)
    subprocess.run([str(binary), *([str(args.preview)] if args.preview else [])], check=True)
