#!/usr/bin/env python3
"""中文：验证两条真实Pico OTA点选路径。/ Exercise both actual Pico OTA tap paths."""
from pathlib import Path
import subprocess
import tempfile
from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
SETTINGS = ROOT / 'boards/pico/src/main/apps/app_device_settings.c'
unit = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ota_online.h"

typedef struct { int x, y, width, height; } EpdRect;
typedef enum { APP_REDRAW_NONE, APP_REDRAW_PAGE } app_redraw_t;
typedef enum { UPGRADE_JOB_NONE, UPGRADE_JOB_CHECK, UPGRADE_JOB_DOWNLOAD } upgrade_job_t;
enum EpdFontFlags { EPD_DRAW_ALIGN_CENTER };
enum { UI_BTN_RADIUS = 14, UI_PX_BTN = 34 };
static upgrade_job_t s_upgrade_job;
static pico_update_status_t s_update, backend;
static bool s_upgrade_offer_pending, s_upgrade_confirm, s_upgrade_online;
static char s_upgrade_notice[96];
static pico_update_source_t selected;
static int checks, downloads, cancels, covers;
static bool presented;
static EpdRect drawn_button, drawn_label;
static const char *drawn_text;
static bool drawn_primary;
static void upgrade_remember(uint32_t now) { (void)now; }
static bool ui_rect_hit(EpdRect r, int x, int y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}
static EpdRect ui_inset_rect(EpdRect r, int inset) {
    return (EpdRect){r.x + inset, r.y + inset, r.width - 2 * inset, r.height - 2 * inset};
}
static void ui_draw_choice_round_rect(uint8_t *fb, EpdRect r, int radius, bool primary) {
    (void)fb;
    assert(radius == UI_BTN_RADIUS);
    drawn_button = r;
    drawn_primary = primary;
}
static void ui_text_box(uint8_t *fb, EpdRect r, int px, const char *label,
                        enum EpdFontFlags align, bool inverted) {
    (void)fb;
    assert(px == UI_PX_BTN && align == EPD_DRAW_ALIGN_CENTER && !inverted);
    drawn_label = r;
    drawn_text = label;
}
static void app_home_cover_mode_changed(void) { ++covers; }
static void app_book_cover_mode_changed(void) { ++covers; }
void pico_online_cancel_join(void) {
    ++cancels;
    backend.busy = false;
    backend.state = PICO_UPDATE_CANCELLED;
}
void pico_online_get_status(pico_update_status_t *out) { *out = backend; }
esp_err_t pico_online_check_source(pico_update_source_t source) {
    assert(presented && covers >= 2);
    ++checks;
    selected = source;
    backend = (pico_update_status_t){.state=PICO_UPDATE_CHECKING,.source=source,.busy=true};
    return ESP_OK;
}
esp_err_t pico_online_download(void) {
    assert(presented && backend.source == selected && backend.state == PICO_UPDATE_AVAILABLE);
    ++downloads;
    backend.busy = true;
    backend.state = PICO_UPDATE_DOWNLOADING;
    return ESP_OK;
}
'''
for name in ('upgrade_schedule', 'upgrade_start_pending', 'upgrade_source_button', 'upgrade_cancel_button',
             'draw_upgrade_source_button', 'upgrade_source_label', 'upgrade_online_tap'):
    unit += function(name, SETTINGS) + '\n'
unit += r'''
int main(void) {
    assert(!strcmp(upgrade_source_label(PICO_UPDATE_SOURCE_GITHUB), "来源：kiikoread"));
    assert(!strcmp(upgrade_source_label(PICO_UPDATE_SOURCE_MINDRESET), "来源：MindReset"));
    assert(!upgrade_source_label(PICO_UPDATE_SOURCE_NONE)[0]);
    draw_upgrade_source_button(NULL, PICO_UPDATE_SOURCE_GITHUB);
    assert(drawn_primary && !strcmp(drawn_text, "从kiikoread获取更新"));
    assert(drawn_button.x == 60 && drawn_button.y == 480 && drawn_label.x == 72);
    assert(drawn_button.width == 272 && drawn_label.width == 248 && drawn_label.height == 38);
    draw_upgrade_source_button(NULL, PICO_UPDATE_SOURCE_MINDRESET);
    assert(!drawn_primary && !strcmp(drawn_text, "从MindReset获取更新"));
    assert(drawn_button.x == 352 && drawn_button.y == 480 && drawn_label.x == 364);
    assert(drawn_button.width == 272 && drawn_label.width == 248 && drawn_label.height == 38);
    assert(upgrade_online_tap(60, 542, 1) == APP_REDRAW_NONE);
    assert(upgrade_online_tap(624, 480, 2) == APP_REDRAW_NONE);
    assert(upgrade_online_tap(342, 510, 2) == APP_REDRAW_NONE);
    assert(upgrade_online_tap(196, 510, 3) == APP_REDRAW_PAGE);
    assert(!checks && s_update.source == PICO_UPDATE_SOURCE_GITHUB && s_upgrade_job == UPGRADE_JOB_CHECK);
    presented = true;
    assert(upgrade_start_pending() == APP_REDRAW_NONE && checks == 1);
    assert(selected == PICO_UPDATE_SOURCE_GITHUB);
    assert(upgrade_online_tap(196, 510, 4) == APP_REDRAW_NONE && !cancels);
    assert(upgrade_online_tap(488, 510, 4) == APP_REDRAW_NONE && !cancels);
    assert(upgrade_online_tap(342, 580, 5) == APP_REDRAW_PAGE && cancels == 1 && !s_update.busy);
    s_update.state = PICO_UPDATE_AVAILABLE;
    strcpy(s_update.release.url, "https://wegooo-cell.github.io/read-pico-reader/update.bin");
    assert(upgrade_online_tap(196, 510, 6) == APP_REDRAW_PAGE && s_upgrade_confirm && s_upgrade_online);
    assert(checks == 1);
    s_upgrade_confirm = false;
    presented = false;
    assert(upgrade_online_tap(488, 510, 7) == APP_REDRAW_PAGE);
    assert(!s_upgrade_confirm && !s_update.release.url[0] && checks == 1);
    assert(s_update.source == PICO_UPDATE_SOURCE_MINDRESET && s_upgrade_offer_pending);
    presented = true;
    assert(upgrade_start_pending() == APP_REDRAW_NONE && checks == 2);
    assert(selected == PICO_UPDATE_SOURCE_MINDRESET);
    backend.busy = false;
    backend.state = PICO_UPDATE_AVAILABLE;
    pico_online_get_status(&s_update);
    upgrade_schedule(true, s_update.source, 8);
    assert(!downloads && upgrade_start_pending() == APP_REDRAW_NONE);
    assert(downloads == 1 && s_update.source == PICO_UPDATE_SOURCE_MINDRESET);
    puts("PASS: side-by-side paint/tap bounds, padded labels, independent cancellation and same-source download");
}
'''

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / 'test.c'
    binary = source.with_suffix('')
    source.write_text(unit)
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-I'+str(ROOT/'main'), '-I'+str(ROOT/'tools/ota_stubs'), str(source), '-o', str(binary)],
                   check=True)
    subprocess.run([str(binary)], check=True)
