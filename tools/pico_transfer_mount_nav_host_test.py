#!/usr/bin/env python3
"""Check Pico navigation and transfer admission against an in-flight TF mount."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function


ROOT = Path(__file__).resolve().parents[1]
PICO = ROOT / "boards/pico/src/main"
TRANSFER = PICO / "apps/app_transfer.c"
FILES = PICO / "apps/app_files.c"
USB = PICO / "apps/usb_storage.c"
unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {TRANSFER_METHODS, TRANSFER_HOME, TRANSFER_PASSWORD};
enum {FILE_VIEW_LIST, FILE_VIEW_MOVE};
enum {ESP_OK, ESP_ERR_NOT_FINISHED, ESP_ERR_INVALID_STATE, ESP_FAIL};
enum {READ_PICO_TRANSFER_UPLOADING = 5};
typedef int esp_err_t;
typedef struct {bool touched;} touch_t;
typedef struct {
    bool consumed, request_app, request_return;
    const touch_t *touch;
} app_ctx_t;
typedef struct {
    bool present, mounted, needs_format, space_valid;
    uint64_t filesystem_bytes, free_bytes, capacity_bytes;
    int space_error;
} read_pico_sd_info_t;
static int s_view, s_folder = -1, card_status = ESP_ERR_NOT_FINISHED;
static bool s_setup_chrome, s_cover_wifi_only, s_wifi_settings_only, s_direct_entry;
static bool s_usb_start_pending, s_start_pending, s_file_selecting, s_batch_running, s_delete_confirm;
static bool capacity_busy, usb, keyboard, recovery, cover_ready, avatar_ready, s_cleanup_pending;
static bool s_image_picker, s_space_requested, s_space_waiting;
static read_pico_sd_info_t s_sd;
static int64_t s_space_poll_ms;
static int64_t esp_timer_get_time(void) {return 2500000;}
static char s_dir[] = "/sdcard";
static struct {int state;} s_status;
static read_pico_sd_info_t status = {.present = true};
static unsigned stats_read, cover_checks, avatar_checks;
static bool read_pico_sd_space_busy(void) {return capacity_busy;}
static bool usb_storage_active(void) {return usb;}
static bool ui_keyboard_visible(void) {return keyboard;}
static bool read_pico_sd_needs_recovery(void) {return recovery;}
static esp_err_t read_pico_sd_get_info(read_pico_sd_info_t *out) {++stats_read; *out = status; return card_status;}
static void book_lock_collage_invalidate(void) {}
static bool book_cover_jobs_quiesce(unsigned ms) {assert(ms == 0); ++cover_checks; return cover_ready;}
static bool ui_avatar_quiesce(unsigned ms) {assert(ms == 0); ++avatar_checks; return avatar_ready;}
#define s_active usb
'''
unit += "\n".join(function(name, TRANSFER) for name in
                  ("transfer_navigation_visible", "transfer_edge_back", "transfer_navigation_enabled",
                   "transfer_can_start_this_tick"))
unit += "\n".join(function(name, FILES) for name in
                  ("main_page_visible", "files_navigation_visible", "files_navigation_enabled",
                   "file_storage_root", "storage_space_valid", "file_capacity_on_entry"))
usb = function("usb_storage_start", USB)
unit += usb[:usb.index("    // 字体文件在 SD 上")] + "    return ESP_OK;\n}\n"
unit += r'''
int main(void) {
    app_ctx_t ctx = {0};
    assert(files_navigation_visible(&ctx) && files_navigation_enabled(&ctx));
    s_view = TRANSFER_METHODS;
    assert(transfer_navigation_visible(&ctx) && transfer_navigation_enabled(&ctx));
    s_view = TRANSFER_HOME;
    s_direct_entry = s_usb_start_pending = true;
    assert(transfer_navigation_visible(&ctx) && transfer_navigation_enabled(&ctx));
    assert(!transfer_can_start_this_tick(&ctx));
    assert(usb_storage_start() == ESP_ERR_NOT_FINISHED && !cover_checks && !avatar_checks);

    card_status = ESP_FAIL;
    recovery = true;
    assert(!transfer_can_start_this_tick(&ctx) && transfer_navigation_visible(&ctx));
    status.needs_format = true;
    assert(transfer_can_start_this_tick(&ctx));
    status = (read_pico_sd_info_t){.present = true, .mounted = true};
    card_status = ESP_OK;
    ctx.request_app = true;
    const unsigned before = stats_read;
    assert(!transfer_can_start_this_tick(&ctx) && stats_read == before);
    ctx.request_app = false;
    const touch_t touch = {true};
    ctx.touch = &touch;
    assert(!transfer_can_start_this_tick(&ctx) && stats_read == before);
    ctx.touch = NULL;
    assert(transfer_can_start_this_tick(&ctx));
    capacity_busy = true;
    assert(!transfer_can_start_this_tick(&ctx) && transfer_navigation_visible(&ctx));
    capacity_busy = false;
    assert(usb_storage_start() == ESP_ERR_NOT_FINISHED && cover_checks == 1 && avatar_checks == 1);
    cover_ready = avatar_ready = true;
    assert(usb_storage_start() == ESP_OK);

    usb = true;
    assert(!transfer_navigation_visible(&ctx) && !transfer_navigation_enabled(&ctx));
    usb = s_usb_start_pending = false;
    s_start_pending = true;
    assert(transfer_navigation_visible(&ctx) && transfer_navigation_enabled(&ctx));
    s_status.state = READ_PICO_TRANSFER_UPLOADING;
    assert(!transfer_navigation_enabled(&ctx));
    s_status.state = 0;
    s_setup_chrome = true;
    assert(!transfer_navigation_visible(&ctx));

    s_view = FILE_VIEW_LIST;
    s_folder = -1;
    s_sd = (read_pico_sd_info_t){.present = true, .mounted = true, .space_error = ESP_ERR_NOT_FINISHED};
    file_capacity_on_entry();
    assert(!s_space_requested && !s_space_waiting);
    s_folder = 3;
    file_capacity_on_entry();
    assert(s_space_requested && !s_space_waiting && s_space_poll_ms == 2800);
    s_space_requested = false;
    capacity_busy = true;
    file_capacity_on_entry();
    assert(!s_space_requested && s_space_waiting);
    capacity_busy = false;
    s_sd.space_valid = true;
    s_sd.free_bytes = 72;
    s_sd.filesystem_bytes = s_sd.capacity_bytes = 120;
    file_capacity_on_entry();
    assert(!s_space_requested && !s_space_waiting);
    s_sd.space_valid = false;
    s_sd.space_error = ESP_FAIL;
    file_capacity_on_entry();
    assert(!s_space_requested && !s_space_waiting);
    puts("PASS: Capacity is queued after opening TF root only; busy, known, and failed measurements do not start duplicate jobs.");
    puts("PASS: Pico can switch tabs during TF preparation; pending navigation wins over starting transfer, and active USB/upload still own the card.");
}
'''

with tempfile.TemporaryDirectory(prefix="pico-mount-nav-") as folder:
    source = Path(folder) / "test.c"
    executable = source.with_suffix("")
    source.write_text(unit)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
