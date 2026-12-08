#!/usr/bin/env python3
"""Exercise Pico's actual counters, idle scanner and NVS snapshot with host directories."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
FILES = ROOT / "boards/pico/src/main/apps/app_files.c"
source = FILES.read_text()
unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include <unistd.h>
#include "file_search.h"
#define KIIKO_PICO_RESCUE_LAYOUT 1
#define ESP_LOGW(tag, ...) ((void)tag)
typedef int esp_err_t;
typedef int nvs_handle_t;
enum {ESP_OK, ESP_FAIL, NVS_READONLY, NVS_READWRITE};
typedef struct {bool consumed, request_app, request_return, request_menu; int64_t now_ms;} app_ctx_t;
static bool attached = true, busy, touching, fail_commit;
static unsigned reads, commits, input_polls;
static uint32_t card = 10, epoch = 1;
static const char *roots[3];
static unsigned char committed[28], staged[28];
static bool nvs_present;
static bool read_pico_sd_cover_identity(uint32_t *media, uint32_t *mount) {
    *media = card; *mount = epoch; return attached;
}
static bool read_pico_sd_space_busy(void) { return busy; }
static bool app_touch_input_pending(app_ctx_t *ctx) { (void)ctx; ++input_polls; return touching; }
static const char *folder_root(int folder) { return roots[folder]; }
static int64_t esp_timer_get_time(void) { return 0; }
static nvs_handle_t nvs_open(const char *space, int mode, nvs_handle_t *out) {
    assert(!strcmp(space, "rp_filecounts"));
    if (mode == NVS_READONLY) { ++reads; if (!nvs_present) return ESP_FAIL; }
    *out = mode;
    return ESP_OK;
}
static int nvs_get_blob(nvs_handle_t handle, const char *key, void *out, size_t *size) {
    assert(handle == NVS_READONLY && !strcmp(key, "summary") && *size == sizeof(committed));
    memcpy(out, committed, *size);
    return ESP_OK;
}
static int nvs_set_blob(nvs_handle_t handle, const char *key, const void *data, size_t size) {
    assert(handle == NVS_READWRITE && !strcmp(key, "summary") && size == sizeof(staged));
    memcpy(staged, data, size);
    return ESP_OK;
}
static int nvs_commit(nvs_handle_t handle) {
    assert(handle == NVS_READWRITE);
    if (fail_commit) return ESP_FAIL;
    memcpy(committed, staged, sizeof(committed));
    ++commits; nvs_present = true;
    return ESP_OK;
}
static void nvs_close(nvs_handle_t handle) { (void)handle; }
'''
unit += source[source.index("enum { FILE_COUNT_ALL"):source.index("static bool s_scan_pending;")]
for name in ("is_font_extension", "supported"):
    unit += function(name, FILES) + "\n"
unit += source[source.index("static uint32_t file_counts_roots"):source.index("// 列表行的文件夹")]
unit += r'''
static void boot(void) {
    app_files_counts_pause();
    s_saved_counts = (file_counts_record_t){0};
    s_count_seen = s_count_attached = s_count_known = s_counts_store_pending = false;
    s_counts_pending = s_counts_repaint = 0;
}
static void finish(app_ctx_t *ctx) {
    for (unsigned steps = 0; s_counts_pending; ++steps) {
        assert(steps < 10000);
        app_files_counts_poll(ctx);
    }
    assert(s_count_known && !s_book_count_search && !s_root_count_dir);
}
int main(int argc, char **argv) {
    assert(argc == 5);
    for (int i = 0; i < 3; ++i) roots[i] = argv[i+1];
    app_ctx_t ctx = {.now_ms = 100};
    char path[1024], label[40];
    assert(file_counts_prepare() && !s_count_known);
    busy = true;
    app_files_counts_poll(&ctx);
    assert(commits == 0 && input_polls == 0);
    busy = false;
    touching = true;
    app_files_counts_poll(&ctx);
    assert(commits == 0 && input_polls == 1);
    touching = false;
    finish(&ctx);
    assert(s_counts[0] == 71 && s_counts[1] == 1 && s_counts[2] == 1 && commits == 1);
    file_count_label(2, label, sizeof(label));
    assert(!strcmp(label, "1 款"));

    boot();
    assert(file_counts_prepare() && s_count_known && s_counts[0] == 71);
    const unsigned input_before = input_polls, reads_before = reads;
    for (int i = 0; i < 20; ++i) {
        app_files_counts_pause();
        app_files_counts_poll(&ctx);
    }
    assert(input_before == input_polls && reads_before == reads && commits == 1);

    snprintf(path, sizeof(path), "%s/new.epub", roots[0]);
    fclose(fopen(path, "w"));
    app_files_counts_changed();
    app_files_counts_changed();
    assert(commits == 2 && s_count_known && s_counts[0] == 71 && s_saved_counts.dirty);
    boot();
    assert(file_counts_prepare() && s_count_known && s_saved_counts.dirty && s_counts_pending);
    fail_commit = true;
    finish(&ctx);
    assert(commits == 2 && s_counts[0] == 72 && s_counts_store_pending);
    fail_commit = false;
    ctx.now_ms = s_count_after_ms;
    app_files_counts_poll(&ctx);
    assert(commits == 3 && !s_counts_store_pending && !s_saved_counts.dirty);

    ++epoch;
    assert(file_counts_prepare() && s_count_known && s_saved_counts.dirty && s_counts_pending);
    finish(&ctx);
    assert(commits == 5 && s_counts[0] == 72);
    attached = false;
    assert(!file_counts_prepare() && !s_count_known);
    file_count_label(0, label, sizeof(label));
    assert(!strcmp(label, "—"));
    ++card; ++epoch; attached = true;
    assert(file_counts_prepare() && !s_count_known && s_counts_pending);
    --card; ++epoch;
    assert(file_counts_prepare() && s_count_known && s_counts[0] == 72);
    roots[0] = argv[4];
    assert(file_counts_prepare() && !s_count_known);
    app_files_counts_poll(&ctx);
    app_files_counts_poll(&ctx);
    app_files_counts_poll(&ctx);
    assert(s_counts_pending && !s_count_known && commits == 5);
    assert(s_count_after_ms > ctx.now_ms);
    puts("PASS: cached reboot and navigation, dirty restart and write retry, hot remount, card and root isolation, and scan failure.");
}
'''
with tempfile.TemporaryDirectory(prefix="pico-file-counts-") as tmp:
    work = Path(tmp)
    books, pictures, fonts = (work / name for name in ("books", "pictures", "fonts"))
    for folder in (books, pictures, fonts, books / "nested"):
        folder.mkdir()
    for number in range(70):
        (books / "nested" / f"{number}.epub").touch()
    for path in (books / "a.txt", books / ".hidden.txt", pictures / "wall.png", fonts / "system.mfpk"):
        path.touch()
    (pictures / "folder.png").mkdir()
    (fonts / "folder.ttf").mkdir()
    not_a_folder = work / "file"
    not_a_folder.touch()
    fixture = work / "test.c"
    fixture.write_text(unit)
    executable = work / "test"
    subprocess.run([
        "cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I" + str(ROOT / "main/apps"), "-I" + str(ROOT / "components/read_pico_search/include"),
        str(fixture), str(ROOT / "main/apps/file_search.c"),
        str(ROOT / "components/read_pico_search/read_pico_search.c"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable), str(books), str(pictures), str(fonts), str(not_a_folder)], check=True)
