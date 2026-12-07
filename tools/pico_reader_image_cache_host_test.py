#!/usr/bin/env python3
"""Check the Pico reader bitmap cache and the small-image refresh admission rules."""

from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
BOARD = ROOT / "boards/pico/src/main"
APP = BOARD / "apps/app_book.c"

UNIT = r'''
#include "pico_reader_image_cache.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum {W = 240, H = 300, N = W * H};
static uint8_t bitmap[N], alternate[N];
static void path_for(char *path, size_t cap, uint64_t key, const char *suffix) {
    snprintf(path, cap, PICO_READER_IMAGE_DIR "/i-%02x.%s", (unsigned)(key % 64), suffix);
}
static void save(uint64_t key, const uint8_t *pixels) {
    unsigned calls = 1;
    while (pico_reader_image_save_step(key, pixels, W, H)) assert(++calls < 10);
    assert(calls > 1);
}
static void check(uint64_t key, const uint8_t *want) {
    int width = 0, height = 0;
    uint8_t *read = pico_reader_image_read(key, W, H, N, &width, &height);
    if (want) {
        assert(read && width == W && height == H);
        assert(!memcmp(read, want, N));
    } else {
        assert(!read && !width && !height);
    }
    free(read);
}
static void check_cache(void) {
    const uint64_t key = pico_reader_image_key("/sdcard/books/book.epub", 100, 30, 2, "../art.png", W, H);
    assert(key);
    assert(key != pico_reader_image_key("/sdcard/books/book.epub", 100, 31, 2, "../art.png", W, H));
    assert(key != pico_reader_image_key("/sdcard/books/book.epub", 100, 30, 2, "../art.png", W - 1, H));
    assert(key != pico_reader_image_key("/sdcard/books/book.epub", 100, 30, 3, "../art.png", W, H));
    assert(!pico_reader_image_key("/flash/book.epub", 100, 30, 2, "../art.png", W, H));
    for (size_t i = 0; i < N; ++i) {
        bitmap[i] = (uint8_t)(i ^ (i >> 9));
        alternate[i] = (uint8_t)~bitmap[i];
    }
    check(key, NULL);
    assert(pico_reader_image_save_step(key, bitmap, W, H));
    check(key, NULL);
    pico_reader_image_save_cancel();
    char path[512];
    path_for(path, sizeof(path), key, "tmp");
    assert(access(path, F_OK) != 0);

    save(key, bitmap);
    check(key, bitmap);
    int width, height;
    assert(!pico_reader_image_read(key, W, H, N - 1, &width, &height));
    assert(!pico_reader_image_read(key, W - 1, H, N, &width, &height));
    assert(pico_reader_image_save_step(key + 64, alternate, W, H));
    check(key, bitmap);
    pico_reader_image_save_cancel();
    check(key, bitmap);
    save(key + 64, alternate);
    check(key, NULL);
    check(key + 64, alternate);

    path_for(path, sizeof(path), key, "bin");
    FILE *file = fopen(path, "r+b");
    assert(file && fseek(file, -1, SEEK_END) == 0 &&
           fputc((int)(uint8_t)~alternate[N - 1], file) != EOF && fclose(file) == 0);
    check(key + 64, NULL);
    save(key, bitmap);
    assert(truncate(path, N) == 0);
    check(key, NULL);
    save(key, bitmap);
    file = fopen(path, "ab");
    assert(file && fputc(0, file) != EOF && fclose(file) == 0);
    check(key, NULL);
    save(key, bitmap);
    file = fopen(path, "r+b");
    uint16_t dimensions[2] = {H, W};
    assert(file && fseek(file, 16, SEEK_SET) == 0 &&
           fwrite(dimensions, sizeof(dimensions), 1, file) == 1 && fclose(file) == 0);
    assert(!pico_reader_image_read(key, H, H, N, &width, &height));
    puts("PASS: cache identity, pixel-exact hit, idle chunks, cancel, bucket replacement, bounds and corruption");
}

typedef struct {int x, y, width, height;} EpdRect;
typedef struct {uint8_t *gray; int width, height;} reader_image_t;
static bool s_reader_text_frame, s_zoom_active, background, whole;
static size_t s_page;
static int s_page_image_count, s_page_images_ready;
static reader_image_t loaded[3], *s_page_images = loaded;
static const char *app_settings_book_background_path(void) {return background ? "wall" : "";}
static int book_layout_page_image(size_t page) {(void)page; return whole ? 0 : -1;}
'''

ROUTE = r'''
static void check_fast_route(void) {
    EpdRect area = {0, 80, 684, 1100};
    s_reader_text_frame = true;
    s_page_image_count = s_page_images_ready = 1;
    loaded[0] = (reader_image_t){.gray = bitmap, .width = 180, .height = 160};
    assert(reader_small_inline_turn(area));
    s_reader_text_frame = false;
    assert(!reader_small_inline_turn(area));
    s_reader_text_frame = true; whole = true;
    assert(!reader_small_inline_turn(area));
    whole = false; background = true;
    assert(!reader_small_inline_turn(area));
    background = false; s_zoom_active = true;
    assert(!reader_small_inline_turn(area));
    s_zoom_active = false; s_page_images_ready = 0;
    assert(!reader_small_inline_turn(area));
    s_page_images_ready = 1; loaded[0].height = 650;
    assert(!reader_small_inline_turn(area));
    puts("PASS: short regional waveform limited to ready small art after plain text");
}

int main(void) {
    check_cache();
    check_fast_route();
}
'''

with tempfile.TemporaryDirectory(prefix="pico-inline-cache-") as directory:
    temp = Path(directory)
    source = temp / "test.c"
    source.write_text(UNIT + function("reader_small_inline_turn", APP) + ROUTE)
    binary = temp / "test"
    subprocess.run([
        "cc", "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", f'-DPICO_READER_IMAGE_DIR="{temp / "cache"}"',
        "-I", str(BOARD / "book"), str(source), str(BOARD / "book/pico_reader_image_cache.c"),
        "-lz", "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
