#!/usr/bin/env python3
"""Exercise the actual PICO NVS journal and TF slots across two host processes."""
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
COMMON = (ROOT / "tools/book_storage_host_test.c").read_text().split("#ifdef ESP_PLATFORM", 1)[0]
UNIT = r'''
#include <sys/stat.h>
#include <unistd.h>

static const uint32_t ORIGINAL = 0x12345678;
static uint32_t mounted_card, mount_epoch = 1;
static time_t book_mtime = 12345;
static const char *a = "/sdcard/books/a.epub", *b = "/sdcard/books/b.txt";

bool read_pico_sd_cover_identity(uint32_t *media, uint32_t *mount) {
    *media = mounted_card;
    *mount = mount_epoch;
    return test_sd_mounted;
}
static int wrapped_stat(const char *path, struct stat *st) {
    if (strncmp(path, "/sdcard/books/", 14)) return stat(path, st);
    memset(st, 0, sizeof(*st));
    st->st_mode = S_IFREG;
    st->st_mtime = book_mtime;
    st->st_size = 10000;
    return 0;
}
esp_err_t nvs_get_stats(const char *part, nvs_stats_t *stats) {
    (void)part;
    stats->available_entries = 512;
    return ESP_OK;
}

#define stat(path, st) wrapped_stat(path, st)
#include PROGRESS_SOURCE
#undef stat

static book_progress_t position(unsigned pct) {
    return (book_progress_t){.file_size = 10000, .chapter = 2, .byte_off = pct * 100, .px = 40, .pct = pct};
}
static book_progress_t verify_tf(const char *path, unsigned pct) {
    book_progress_t progress = {0};
    assert(book_progress_load_checked(path, 10000, &progress) == ESP_OK);
    assert(progress.pct == pct && progress.byte_off == pct * 100 && progress.chapter == 2);
    return progress;
}
static void verify_last(const char *path) {
    char last_path[288];
    assert(book_progress_last_path(last_path, sizeof(last_path)) && !strcmp(last_path, path));
}
static bool staged(const char *path, uint32_t media, unsigned pct) {
    book_progress_t progress = {0};
    if (!book_progress_staged(path, media, book_mtime, 10000, &progress)) return false;
    assert(progress.pct == pct && progress.byte_off == pct * 100 && progress.chapter == 2);
    return true;
}
static void mount_card(uint32_t media) {
    test_sd_mounted = true;
    mounted_card = media;
    ++mount_epoch;
}
static void seed(void) {
    mount_card(ORIGINAL);
    book_progress_t p = position(27);
    assert(nvs_set_u32(1, "seq", 100) == ESP_OK);
    assert(book_progress_save(a, &p) == ESP_OK);
    const uint32_t prior = verify_tf(a, 27).last_open_s;
    assert(prior == 101);
    p = position(38);
    assert(book_progress_save(b, &p) == ESP_OK);
    assert(book_progress_set_last_path(b) == ESP_OK);
    // Simulate a card with records newer than this device's current NVS counter.
    assert(nvs_set_u32(1, "seq", 3) == ESP_OK);
    assert(book_progress_save(b, &p) == ESP_OK);
    assert(verify_tf(b, 38).last_open_s == 103);
    assert(nvs_set_u32(1, "seq", 3) == ESP_OK);
    p = position(72);
    p.last_open_s = prior;
    test_sd_mounted = false;
    assert(book_progress_save(a, &p) != ESP_OK);
    blob_failure = ESP_FAIL;
    assert(book_progress_stage(a, ORIGINAL, book_mtime, &p, true) == ESP_FAIL);
    assert(!staged(a, ORIGINAL, 72));
    blob_failure = 0;
    // Use a known high sequence as an ordering floor when the original card is unavailable.
    p.last_open_s = 103;
    assert(book_progress_stage(a, ORIGINAL, book_mtime, &p, true) == ESP_OK);
    assert(staged(a, ORIGINAL, 72) && !staged(a, ORIGINAL + 1, 72));
    book_progress_sync_staged();
    assert(staged(a, ORIGINAL, 72));
}

static void recover(void) {
    assert(staged(a, ORIGINAL, 72));
    book_progress_t p;
    assert(book_progress_staged(a, ORIGINAL, book_mtime, 10000, &p));
    assert(p.last_open_s == 104);
    mount_card(ORIGINAL + 1);
    book_progress_sync_staged();
    verify_tf(a, 27);
    verify_last(b);
    assert(staged(a, ORIGINAL, 72));
    mount_card(ORIGINAL);
    ++book_mtime;
    book_progress_sync_staged();
    verify_tf(a, 27);
    --book_mtime;
    assert(staged(a, ORIGINAL, 72));

    const char *blocked = BOOK_PROGRESS_SD_DIR "/r-last.1";
    assert(mkdir(blocked, 0777) == 0);
    book_progress_sync_staged();
    assert(verify_tf(a, 72).last_open_s == 104 && staged(a, ORIGINAL, 72));
    verify_last(b);
    assert(rmdir(blocked) == 0);
    erase_failure = ESP_FAIL;
    book_progress_sync_staged();
    verify_last(a);
    assert(staged(a, ORIGINAL, 72));
    erase_failure = 0;
    book_progress_sync_staged();
    verify_last(a);
    assert(verify_tf(a, 72).last_open_s == 104 && !staged(a, ORIGINAL, 72));

    p = position(79);
    assert(book_progress_stage(a, ORIGINAL, book_mtime, &p, true) == ESP_OK);
    p = position(92);
    assert(book_progress_save(a, &p) == ESP_OK);
    assert(book_progress_set_last_path(b) == ESP_OK);
    book_progress_sync_staged();
    verify_tf(a, 92);
    verify_last(b);
    assert(!staged(a, ORIGINAL, 79));

    p = position(95);
    assert(book_progress_stage(a, ORIGINAL, book_mtime, &p, true) == ESP_OK);
    p = position(44);
    assert(book_progress_save(b, &p) == ESP_OK);
    assert(book_progress_set_last_path(b) == ESP_OK);
    book_progress_sync_staged();
    verify_tf(a, 95);
    verify_last(b);
    assert(!staged(a, ORIGINAL, 95));

    assert(book_progress_stage(a, ORIGINAL, book_mtime, &p, true) == ESP_OK);
    assert(book_progress_stage(b, ORIGINAL, book_mtime, &p, true) == ESP_OK);
    assert(book_progress_stage(a, ORIGINAL + 1, book_mtime, &p, true) == ESP_OK);
    assert(book_progress_stage(b, ORIGINAL + 1, book_mtime, &p, true) == ESP_OK);
    assert(book_progress_stage("/sdcard/books/full.txt", ORIGINAL, book_mtime, &p, true)
           == ESP_ERR_NVS_NOT_ENOUGH_SPACE);
    p = position(51);
    assert(book_progress_stage(a, ORIGINAL, book_mtime, &p, true) == ESP_OK);
    assert(staged(a, ORIGINAL, 51) && staged(a, ORIGINAL + 1, 44));
    assert(book_progress_forget(a) == ESP_OK);
    assert(!staged(a, ORIGINAL, 51) && staged(a, ORIGINAL + 1, 44));
    puts("PASS: persistent queue survives process restart; original-card and file-revision gating, partial replay retry, newer records, per-card forget, and four-slot capacity verified.");
}

int main(int argc, char **argv) {
    assert(argc == 3);
    const bool first = !strcmp(argv[1], "seed");
    if (first) {
        seed();
        FILE *file = fopen(argv[2], "wb");
        assert(file && fwrite(records, sizeof(records), 1, file) == 1);
        assert(fwrite(&sequence, sizeof(sequence), 1, file) == 1 && fclose(file) == 0);
    } else {
        FILE *file = fopen(argv[2], "rb");
        assert(file && fread(records, sizeof(records), 1, file) == 1);
        assert(fread(&sequence, sizeof(sequence), 1, file) == 1 && fclose(file) == 0);
        has_sequence = true;
        recover();
    }
}
'''

with tempfile.TemporaryDirectory(prefix="kiiko-progress-pending-") as directory:
    root = Path(directory)
    source = root / "test.c"
    executable = root / "test"
    card = root / "card"
    card.mkdir()
    common = COMMON.replace('assert(!strcmp(ns,"rp_books"))',
                            'assert(!strcmp(ns,"rp_books") || !strcmp(ns,"rp_pending"))')
    source.write_text(common + UNIT)
    (root / "read_pico_sd.h").write_text(
        "#include <stdbool.h>\n#include <stdint.h>\n"
        "bool read_pico_sd_cover_identity(uint32_t *, uint32_t *);\n")
    subprocess.run([
        "cc", "-std=gnu11", "-DESP_PLATFORM", "-DKIIKO_PICO_RESCUE_LAYOUT=1",
        "-DESP_ERR_NOT_FOUND=8", "-DESP_ERR_INVALID_CRC=9", "-DESP_ERR_NO_MEM=10",
        "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-Wno-unused-variable",
        "-fsanitize=address,undefined", "-I" + str(ROOT / "tools/book_storage_stubs"),
        "-I" + str(ROOT / "main/book"), "-I" + str(root),
        f'-DPROGRESS_SOURCE="{ROOT / "main/book/book_progress.c"}"',
        f'-DBOOK_PROGRESS_SD_ROOT="{card}"', str(source), "-o", str(executable),
    ], check=True)
    nvs = root / "nvs.bin"
    subprocess.run([str(executable), "seed", str(nvs)], check=True)
    subprocess.run([str(executable), "recover", str(nvs)], check=True)
