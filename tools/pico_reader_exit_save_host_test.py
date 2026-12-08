#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Exercise PICO's middle-button return with controlled TF and display failures."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function


SOURCE = Path(__file__).resolve().parents[1] / "boards/pico/src/main/apps/app_book.c"
STUBS = r'''
#include <assert.h>
#include <stdbool.h>
static bool read_pico_sd_space_busy(void) { return false; }
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {APP_REDRAW_NONE, APP_REDRAW_PAGE, APP_REDRAW_FULL} app_redraw_t;
typedef struct {int64_t now_ms;} app_ctx_t;
typedef enum {APP_READER_KEY_PREV, APP_READER_KEY_NEXT, APP_READER_KEY_HOME,
              APP_READER_KEY_FULLSCREEN, APP_READER_KEY_REFRESH, APP_READER_KEY_TOOLS}
    app_reader_key_action_t;
enum {READING, SHELF, TOC};
enum {READER_PANEL_NONE, READER_PANEL_TOOLS, READER_PANEL_FONT_RECOVERY,
      READER_PANEL_FONT_PICKER, READER_PANEL_BACKGROUND, READER_PANEL_BACKGROUND_PREVIEW};
enum {UI_KEY_2 = 2, ESP_OK = 0};
typedef struct {
    uint32_t file_size;
    uint16_t chapter;
    uint32_t byte_off;
    uint8_t px, pct;
    uint32_t last_open_s;
} book_progress_t;
typedef struct pending_progress {
    char path[288];
    book_progress_t value;
    bool dirty, progress_saved, internally_saved, media_bound;
    uint32_t media;
    int64_t modified;
    void *watch;
    struct pending_progress *next;
} pending_progress_t;
static pending_progress_t *s_pending, *s_pending_latest;
static int s_view = READING, s_reader_panel;
static bool s_reader_return_home = true, s_reader_return_after_present;
static bool s_save_failed, s_chapter_display_pending, s_save_due, s_rc_double_pending;
static uint8_t s_save_due_turns;
static unsigned s_unsaved;
static int64_t s_reader_notice_until, s_size_save_after_ms, s_stats_activity_ms;
static struct {bool pending;} s_reader_tap;
static int s_px = 36;
static uint32_t s_file_size = 1000;
static size_t s_page, s_chapter;
static char s_path[288], s_latest_path[288], s_reader_notice[128], last_book[288];
static const char *s_text = "book";
static book_progress_t card_progress, staged_progress;
static bool fail_position, fail_recent, fail_stage = true;
static uint32_t card_media = 10;
static unsigned position_writes, recent_writes, staged_writes, samples, excerpts, nav_requests, shelf_restores, notices;

static void copy_text(char *out, size_t size, const char *value) {snprintf(out, size, "%s", value);}
static void book_progress_watch_destroy(void *watch) {assert(!watch);}
static bool book_progress_watch_invalidated(void *watch) {assert(!watch); return false;}
static bool read_pico_sd_cover_identity(uint32_t *media, uint32_t *mount) {
    *media = card_media;
    *mount = 5;
    return true;
}
static int book_progress_stage(const char *path, uint32_t media, int64_t modified,
                              const book_progress_t *position, bool latest) {
    assert(path[0] && media == 10 && modified == 1000 && latest);
    if (fail_stage) return 1;
    ++staged_writes;
    staged_progress = *position;
    return ESP_OK;
}
static bool book_progress_staged(const char *path, uint32_t media, int64_t modified,
                                uint32_t size, book_progress_t *out) {
    assert(path[0] && media == 10 && modified == 1000 && size == 1000);
    *out = staged_progress;
    return staged_writes > 0;
}
static void ui_nav_show_staged_progress(int64_t now) {assert(now == 100); ++notices;}
static int book_progress_save(const char *path, const book_progress_t *position) {
    assert(path[0]);
    ++position_writes;
    if (fail_position) return 1;
    card_progress = *position;
    return ESP_OK;
}
static int book_progress_set_last_path(const char *path) {
    ++recent_writes;
    if (fail_recent) return 1;
    copy_text(last_book, sizeof(last_book), path);
    return ESP_OK;
}
static size_t reader_saved_offset(size_t page) {return page * 10;}
static size_t book_layout_page_count(void) {return 100;}
static unsigned percent(size_t page) {return (unsigned)page;}
static void reader_current_chapter(char *out, size_t size) {copy_text(out, size, "chapter");}
static void book_ticket_note_position(const char *path, const book_progress_t *p,
                                      const char *chapter, bool saved) {
    assert(!strcmp(path, s_path) && !strcmp(chapter, "chapter"));
    if (saved) assert(p->byte_off == card_progress.byte_off && p->chapter == card_progress.chapter);
}
static void invalidate_prep(void) {}
static void app_book_ticket_sample(int64_t now, bool exposed) {assert(now > 0 && !exposed); ++samples;}
static bool position_saved(void) {
    return card_progress.byte_off == s_page * 10 || staged_progress.byte_off == s_page * 10;
}
static void save_ticket_excerpt(void) {assert(position_saved()); ++excerpts;}
static void ui_nav_request(app_ctx_t *ctx, int page) {
    assert(ctx && page == 0 && !strcmp(last_book, s_path));
    assert(position_saved() && (card_progress.chapter == s_chapter || staged_progress.chapter == s_chapter));
    ++nav_requests;
}
static void free_book(void) {assert(card_progress.byte_off == s_page * 10); s_text = NULL;}
static void return_to_cached_shelf(app_ctx_t *ctx) {assert(ctx && s_view == SHELF); ++shelf_restores;}
static void rc_pause_auto(void) {}
static void rc_cancel_side(void) {}
static void reader_indent_hold_cancel(void) {}
static app_reader_key_action_t app_settings_reader_hold_action(void) {return APP_READER_KEY_HOME;}
static app_redraw_t turn_page(app_ctx_t *ctx, int delta) {(void)ctx; (void)delta; return APP_REDRAW_NONE;}
static app_redraw_t toggle_reader_fullscreen(app_ctx_t *ctx) {(void)ctx; return APP_REDRAW_NONE;}
static app_redraw_t reader_manual_refresh(app_ctx_t *ctx) {(void)ctx; return APP_REDRAW_NONE;}
static bool reader_tools_visible(void) {return false;}
static app_redraw_t rc_open(app_ctx_t *ctx, int panel) {(void)ctx; (void)panel; return APP_REDRAW_NONE;}
static app_redraw_t on_key(app_ctx_t *ctx, int key) {(void)ctx; (void)key; return APP_REDRAW_NONE;}
'''

CHECKS = r'''
static pending_progress_t *queue(const char *path) {
    pending_progress_t *entry = calloc(1, sizeof(*entry));
    assert(entry);
    copy_text(entry->path, sizeof(entry->path), path);
    entry->next = s_pending;
    s_pending = entry;
    return entry;
}

int main(void) {
    app_ctx_t ctx = {.now_ms = 100};
    const char *old_book = "/books/older.txt", *new_book = "/books/current.txt";
    pending_progress_t *old = queue(old_book);
    pending_progress_t *current = queue(new_book);
    copy_text(s_path, sizeof(s_path), new_book);
    current->media_bound = true;
    current->media = 10;
    current->modified = 1000;
    copy_text(last_book, sizeof(last_book), old_book);
    pending_mark_latest(s_path);

    s_page = 24;
    fail_position = true;
    assert(on_key_long(&ctx, UI_KEY_2) == APP_REDRAW_PAGE);
    assert(s_view == READING && s_text && !nav_requests && !excerpts);
    assert(position_writes == 1 && !recent_writes && !card_progress.byte_off);
    assert(current->dirty && !current->progress_saved && s_reader_notice_until == 3100);
    assert(strstr(s_reader_notice, "TF"));

    fail_position = false;
    fail_recent = true;
    assert(on_key_long(&ctx, UI_KEY_2) == APP_REDRAW_PAGE);
    assert(card_progress.byte_off == 240 && !strcmp(last_book, old_book));
    assert(current->dirty && current->progress_saved && !nav_requests);
    copy_text(s_latest_path, sizeof(s_latest_path), old_book);
    fail_recent = false;
    assert(on_key_long(&ctx, UI_KEY_2) == APP_REDRAW_NONE);
    assert(position_writes == 2 && recent_writes == 2 && !strcmp(last_book, new_book));
    assert(nav_requests == 1 && excerpts == 1 && samples == 3);
    assert(save_progress() && position_writes == 2 && recent_writes == 2);

    old->dirty = true;
    assert(pending_flush(old) && recent_writes == 2 && !strcmp(last_book, new_book));
    s_page = 0;
    s_chapter = 1;
    s_chapter_display_pending = true;
    assert(on_key_long(&ctx, UI_KEY_2) == APP_REDRAW_FULL && s_reader_return_after_present);
    assert(finish_deferred_return(&ctx) == APP_REDRAW_NONE);
    assert(nav_requests == 1 && !s_reader_return_after_present && position_writes == 3);
    assert(on_key_long(&ctx, UI_KEY_2) == APP_REDRAW_FULL && s_reader_return_after_present);
    s_chapter_display_pending = false;
    assert(finish_deferred_return(&ctx) == APP_REDRAW_NONE);
    assert(nav_requests == 2 && card_progress.chapter == 1 && !s_reader_return_after_present);

    s_page = 5;
    s_reader_return_home = false;
    assert(on_key_long(&ctx, UI_KEY_2) == APP_REDRAW_FULL);
    assert(nav_requests == 2 && shelf_restores == 1 && s_view == SHELF && !s_text);
    assert(card_progress.byte_off == 50 && excerpts == 3);
    s_text = "book";
    s_view = READING;
    s_reader_return_home = true;
    s_page = 32;
    card_media = 20;
    fail_stage = false;
    unsigned prior_card_writes = position_writes;
    assert(on_key_long(&ctx, UI_KEY_2) == APP_REDRAW_NONE);
    assert(nav_requests == 3 && excerpts == 4 && staged_writes == 1 && current->internally_saved && notices == 1);
    assert(staged_progress.byte_off == 320 && staged_progress.chapter == 1);
    assert(position_writes == prior_card_writes && card_progress.byte_off == 50);
    assert(save_progress() && staged_writes == 1 && position_writes == prior_card_writes);
    pending_discard(new_book);
    pending_discard(old_book);
    assert(!s_pending && !s_pending_latest);
    puts("PASS: PICO middle hold returns after a verified TF write or persistent fallback; both stores failing retains the reader, with chapter and destination preserved.");
}
'''

parts = (
    "pending_find", "pending_discard", "pending_mark_latest", "pending_card_matches", "pending_flush",
    "pending_stage", "reader_progress",
    "save_progress", "reader_return", "reader_key_action", "on_key_long",
)
code = STUBS + "\n".join(function(name, SOURCE) for name in parts)
tick = function("on_tick", SOURCE)
deferred = tick[tick.index("{") + 1:tick.index("    if (s_view == READING && (s_image_zoom")]
code += "\nstatic app_redraw_t finish_deferred_return(app_ctx_t *ctx) {" + deferred
code += "    return APP_REDRAW_NONE;\n}\n" + CHECKS

with tempfile.TemporaryDirectory(prefix="kiiko-reader-exit-") as temp:
    source = Path(temp) / "exit.c"
    executable = source.with_suffix("")
    source.write_text(code)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unknown-attributes",
                    "-fsanitize=address,undefined", str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
