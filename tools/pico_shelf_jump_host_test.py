#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Check the PICO from-search page jump against the active shelf scope and page size."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
book = root / "boards/pico/src/main/apps/app_book.c"
harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

typedef struct { int x, y, width, height; } EpdRect;
typedef struct { uint8_t *fb; int leaf; int64_t now_ms; } app_ctx_t;
typedef struct { const char *path, *name, *author; bool is_flash, search_match; } shelf_entry_t;
typedef enum { SHELF, BULK, SEARCH, SHELF_JUMP, TOC } book_view_t;
typedef enum { APP_REDRAW_NONE, APP_REDRAW_AREA, APP_REDRAW_PAGE } app_redraw_t;
typedef enum { UI_GESTURE_TAP, UI_GESTURE_SWIPE_L } ui_gesture_type_t;
typedef struct { ui_gesture_type_t type; int x0, y0, x, y; } ui_gesture_event_t;
enum { BOOK_GRID_ROWS = 9, SHELF_JUMP_TOP = 425 };
static const EpdRect s_shelf_jump_back = {36,79,58,58};
static const EpdRect s_shelf_jump_value = {54,563,576,78};
static const EpdRect s_shelf_jump_hint = {54,649,576,34};
static EpdRect s_area;
static int s_count, s_filter, s_visible_count, remembered = -1, s_shelf_jump_pages;
static int stored_style = 6, s_pressed_control;
static int64_t s_shelf_input_ms;
static unsigned s_sort_calls, s_clear_calls, s_search_input;
static bool s_sort_menu, s_clear_confirm, s_scan_pending, s_category_menu, s_shelf_page_pending;
static bool s_shelf_jump_error, s_bulk_grid, keyboard;
static char s_query[65], s_search_draft[65], s_batch_message[128], s_shelf_jump_digits[12];
static book_view_t s_view, s_search_parent = SHELF;
static shelf_entry_t s_shelf[40];

static int app_settings_shelf_style(void) { return stored_style; }
static int ui_book_manage_rows(bool grid) { return grid ? 9 : 5; }
static bool shelf_category_matches(const char *path) { return path[0] == 'A'; }
static bool read_pico_search_match(const char *text, const char *query) { return strstr(text, query) != NULL; }
static int book_navigation_count(void) { return 0; }
static int book_toc_pages(int count) { (void)count; return 1; }
static void shelf_category_remember(app_ctx_t *ctx) { remembered = ctx->leaf; }
static void ui_keyboard_begin(unsigned *input, bool ascii) { assert(input == &s_search_input && !ascii); keyboard = true; }
static void ui_keyboard_end(void) { keyboard = false; }
static void ui_text_edit_init(unsigned *input, char *text, size_t size) {
    assert(input == &s_search_input && text == s_search_draft && size == sizeof(s_search_draft));
}
static void clear_selection(void) { ++s_clear_calls; }
static bool ui_rect_hit(EpdRect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}
static EpdRect ui_rect_union(EpdRect a, EpdRect b) {
    assert(a.x == b.x && a.width == b.width && a.y < b.y);
    a.height = b.y + b.height - a.y;
    return a;
}
static void draw_shelf_jump_value(uint8_t *frame) { (void)frame; }
static void refresh_search_matches(void);
static void sort_shelf(app_ctx_t *ctx);
"""
real = "\n".join(function(name, book) for name in (
    "shelf_style_for_query", "shelf_rows_for_query", "shelf_rows", "leaves",
    "shelf_search_match_query", "shelf_scope_matches", "shelf_matches", "shelf_jump_page_count",
    "shelf_jump_parse", "search_finish", "shelf_search_jump_begin", "shelf_search_jump_back",
    "shelf_waiting_for_index", "shelf_turn_page", "page_number_key_rect", "shelf_search_jump_key_at",
    "shelf_search_jump_commit", "shelf_search_jump_gesture"))
checks = r"""
static void refresh_search_matches(void) {
    for (int i = 0; i < s_count; ++i)
        s_shelf[i].search_match = shelf_search_match_query(s_shelf[i].name, s_shelf[i].author, s_query);
}
static void sort_shelf(app_ctx_t *ctx) {
    ++s_sort_calls;
    s_visible_count = 0;
    for (int i = 0; i < s_count; ++i)
        if (shelf_matches(&s_shelf[i])) ++s_visible_count;
    ctx->leaf = 0;
}
static app_redraw_t tap(app_ctx_t *ctx, int key) {
    EpdRect r = page_number_key_rect(SHELF_JUMP_TOP, key);
    const ui_gesture_event_t event = {UI_GESTURE_TAP, r.x + 8, r.y + 8, r.x + 8, r.y + 8};
    return shelf_search_jump_gesture(ctx, &event);
}
int main(void) {
    assert(!shelf_jump_parse("", 8) && !shelf_jump_parse("0", 8));
    assert(!shelf_jump_parse("9", 8) && !shelf_jump_parse("-2", 8));
    assert(!shelf_jump_parse("99999999999", INT_MAX));
    assert(shelf_jump_parse("0008", 8) == 8);
    assert(shelf_jump_parse("2147483647", INT_MAX) == INT_MAX);
    assert(!shelf_jump_parse("2147483648", INT_MAX));

    s_count = 28;
    for (int i = 0; i < s_count; ++i) {
        s_shelf[i] = (shelf_entry_t){
            .path = i < 25 ? "A/selected" : "B/other",
            .name = i < 7 || i >= 25 ? "apple" : "pear",
            .author = i == 7 || i == 8 ? "apple" : "",
            .is_flash = i == 8,
        };
    }
    app_ctx_t ctx = {.leaf = 1, .now_ms = 15};
    s_view = SEARCH;
    s_visible_count = 25;
    strcpy(s_search_draft, "apple");
    assert(shelf_jump_page_count("") == 3);
    assert(shelf_jump_page_count("apple") == 2);
    s_filter = 1;
    assert(shelf_jump_page_count("apple") == 1);
    s_filter = 0;
    assert(shelf_jump_page_count("unmatched") == 0);
    assert(shelf_search_jump_begin() == APP_REDRAW_PAGE && s_view == SHELF_JUMP);
    assert(s_shelf_jump_pages == 2 && !s_query[0] && !s_sort_calls && !s_shelf_jump_digits[0]);
    EpdRect shift = page_number_key_rect(SHELF_JUMP_TOP, 1);
    ui_gesture_event_t slip = {UI_GESTURE_TAP, shift.x + 8, shift.y + 8, shift.x - 8, shift.y + 8};
    assert(shelf_search_jump_gesture(&ctx, &slip) == APP_REDRAW_NONE && !s_shelf_jump_digits[0]);
    assert(tap(&ctx, 8) == APP_REDRAW_AREA && !strcmp(s_shelf_jump_digits, "9"));
    assert(tap(&ctx, 13) == APP_REDRAW_AREA && s_shelf_jump_error && !s_query[0]);
    assert(tap(&ctx, 11) == APP_REDRAW_AREA && !s_shelf_jump_digits[0] && !s_shelf_jump_error);
    assert(tap(&ctx, 1) == APP_REDRAW_AREA && s_area.height > s_shelf_jump_value.height);
    assert(tap(&ctx, 13) == APP_REDRAW_PAGE && s_view == SHELF && ctx.leaf == 1 && s_shelf_page_pending);
    assert(remembered == 1 && s_sort_calls == 1 && s_clear_calls == 1 && !keyboard);
    assert(s_visible_count == 9 && !strcmp(s_query, "apple") && !s_search_draft[0]);

    // Cancellation retains the typed query, active results and page.
    s_view = SEARCH;
    strcpy(s_search_draft, "pear");
    assert(shelf_search_jump_begin() == APP_REDRAW_PAGE);
    assert(tap(&ctx, 12) == APP_REDRAW_PAGE && s_view == SEARCH && keyboard);
    assert(!strcmp(s_query, "apple") && !strcmp(s_search_draft, "pear") && ctx.leaf == 1 && s_sort_calls == 1);
    strcpy(s_search_draft, s_query);
    assert(shelf_search_jump_begin() == APP_REDRAW_PAGE);
    assert(tap(&ctx, 0) == APP_REDRAW_AREA);
    assert(tap(&ctx, 13) == APP_REDRAW_PAGE && ctx.leaf == 0 && remembered == 0 && s_sort_calls == 1);

    // Clearing the query calculates and applies pages using the saved grid style.
    s_view = SEARCH;
    s_search_draft[0] = 0;
    assert(shelf_search_jump_begin() == APP_REDRAW_PAGE && s_shelf_jump_pages == 3);
    assert(tap(&ctx, 2) == APP_REDRAW_AREA);
    assert(tap(&ctx, 13) == APP_REDRAW_PAGE && ctx.leaf == 2 && remembered == 2 && s_sort_calls == 2);
    assert(!s_query[0] && s_visible_count == 25);
    puts("PASS: shelf and filtered jump counts, grid/list limits, author and scope, bounded input, touch cancellation, and page commit");
}
"""
with tempfile.TemporaryDirectory(prefix="pico-shelf-jump-") as directory:
    unit = Path(directory) / "test.c"
    exe = unit.with_suffix("")
    unit.write_text(harness + real + checks)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(unit), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
