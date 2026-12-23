/* SPDX-License-Identifier: Apache-2.0
 * Tap-to-focus e-paper QWERTY. Layout, hit testing and partial feedback use the same keys.
 */
#ifdef ESP_PLATFORM
#if !KIIKO_BOARD_METALIO47
#include "read_pico_buzzer.h"
#endif
#include "settings.h"
#include "ui_locale_format.h"
#endif
#include "ui_keyboard.h"
#include "ui_s31_touch_feedback.h"
#include "ui_ime.h"
#include "ui_kit.h"
#include "display.h"
#include "display_main_waveform.h"
#include "e0470_epaper_waveform.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PANEL_RADIUS = 24, WORDS_HEIGHT = 114,
    CANDIDATE_TOP = 52, CANDIDATE_HEIGHT = 55, CANDIDATE_LIMIT = 5,
    KEY_ROW_TOP = 122, KEY_ROW_STEP = 103, KEY_HEIGHT = 89, BOTTOM_TOP = 445, BOTTOM_HEIGHT = 88,
    WORDS_SETTLE_CHANGES = 6, WORDS_SETTLE_IDLE_MS = 700, DELETE_REPEAT_MS = 120,
};
enum { DIRTY_FIELD = 1, DIRTY_WORDS = 2, DIRTY_LAYOUT = 4, DIRTY_SETTLE = 8 };
typedef enum {
    KEY_NONE, KEY_LETTER, KEY_SYMBOL, KEY_SHIFT, KEY_DELETE, KEY_NUMBERS,
    KEY_LANGUAGE, KEY_MORE_SYMBOLS, KEY_SPACE, KEY_DONE,
    KEY_CANDIDATE, KEY_PREVIOUS, KEY_NEXT,
} key_action_t;
typedef struct {
    EpdRect box;
    key_action_t action;
    const char *label;
    int px;
    int index;
    char letter;
    bool white;
} keyboard_key_t;

static ui_text_edit_t *s_edit;
static ui_ime_result_t *s_candidates;
static char s_raw[UI_IME_RAW_MAX + 1], s_notice[80];
static size_t s_page, s_window;
static unsigned s_panel, s_dirty, s_candidate_revision, s_word_updates;
static bool s_ascii, s_chinese, s_upper, s_visible, s_opening, s_delete_hold;
static bool s_delete_repeated;
static EpdRect s_delete_area;
static EpdRect s_field_settle_area;
static int s_delete_top;
static int64_t s_delete_next_ms, s_delete_last_ms, s_words_idle_since = -1;

static const char *const letters[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
static const char *const symbols[] = {"，","。","？","！","：","；","“","”","（","）","、","…","—","·","-","_","/","@","#","&","+","=","%","\\","*","$","<",">","[","]"};
static const char *const ascii_symbols[] = {"!","@","#","$","%","^","&","*","(",")","-","_","+","=","/","\\",":",";","\"","'",".",",","?","<",">","[","]","{","}","|","\x60","~"};

static EpdRect rect(int x, int y, int w, int h, int top) { return (EpdRect){x, y + top, w, h}; }
static EpdRect panel_area(int top) { return rect(0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - top, top); }
static EpdRect words_area(int top) { return rect(0, 0, UI_LOCK_WIDTH, WORDS_HEIGHT, top); }

static bool load_candidates(size_t start) {
    char before[129];
    size_t n = s_edit->cursor;
    if (n >= sizeof(before)) n = sizeof(before) - 1;
    memcpy(before, s_edit->text, n);
    before[n] = 0;
    return ui_ime_candidates_page(s_raw, false, "", before, start, s_candidates);
}

static void refresh_candidates(void) {
    s_page = s_window = 0;
    if (!s_candidates || !s_chinese) return;
    ++s_candidate_revision;
    if (!load_candidates(0)) snprintf(s_notice, sizeof(s_notice), "内存不足，请缩短拼音后重试");
}

static bool s_allow_raw_done;

void ui_keyboard_end(void) {
    free(s_candidates);
    s_candidates = NULL;
    s_edit = NULL;
    ui_ime_release();
    s_visible = s_opening = s_delete_hold = s_allow_raw_done = false;
    s_dirty = s_word_updates = 0;
    s_field_settle_area = (EpdRect){0};
    s_words_idle_since = -1;
    memset(s_raw, 0, sizeof(s_raw));
    memset(s_notice, 0, sizeof(s_notice));
}

void ui_keyboard_begin(ui_text_edit_t *edit, bool ascii_only) {
    ui_keyboard_end();
    s_edit = edit;
    s_ascii = ascii_only;
    s_chinese = !ascii_only;
#ifdef ESP_PLATFORM
    if (ui_locale_english()) s_chinese = false;
#endif
    s_upper = false;
    s_panel = 0;
    s_page = s_window = 0;
}

bool ui_keyboard_field_tap(ui_text_edit_t *edit, EpdRect field, int px, bool masked,
                           const char *suffix, int x, int y) {
    if (s_edit != edit || !ui_text_input_tap(edit, field, px, masked, suffix, x, y)) return false;
    if (!s_visible) {
        s_visible = s_opening = true;
        if (!s_ascii) s_candidates = heap_caps_malloc(sizeof(*s_candidates), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_ascii && !s_candidates) {
            s_chinese = false;
            snprintf(s_notice, sizeof(s_notice), "内存不足，暂用英文键盘");
        }
        s_dirty |= DIRTY_LAYOUT;
    }
    if (!s_raw[0]) refresh_candidates();
    s_dirty |= DIRTY_FIELD | DIRTY_WORDS;
    return true;
}

void ui_keyboard_draw_field(uint8_t *fb, const ui_text_edit_t *edit, EpdRect field,
                            int px, bool masked, const char *suffix) {
    ui_text_input_draw_focused(fb, edit, field, px, masked, suffix, s_visible && s_edit == edit);
}

bool ui_keyboard_visible(void) { return s_visible; }

bool ui_keyboard_pending(void) { return s_raw[0] != 0; }
void ui_keyboard_allow_raw_done(bool allow) { s_allow_raw_done = allow; }
bool ui_keyboard_commit_raw(void) {
    if (!s_edit || !s_raw[0]) return false;
    if (!ui_text_edit_insert(s_edit, s_raw)) return false;
    s_raw[0] = s_notice[0] = 0;
    s_page = 0;
    s_dirty |= DIRTY_FIELD | DIRTY_WORDS;
    refresh_candidates();
    return true;
}

void ui_keyboard_clear(void) {
    if (!s_edit) return;
    s_edit->text[0] = s_raw[0] = s_notice[0] = 0;
    ui_text_edit_place(s_edit, 0);
    refresh_candidates();
    s_dirty |= DIRTY_FIELD | DIRTY_WORDS;
}

static bool insert(const char *text) {
    if (ui_text_edit_insert(s_edit, text)) {
        s_notice[0] = 0;
        return true;
    }
    snprintf(s_notice, sizeof(s_notice), "文字已达到长度上限");
    return false;
}

static bool commit(size_t index) {
    if (!s_chinese || !s_candidates || index >= s_candidates->count) return false;
    const ui_ime_candidate_t *item = &s_candidates->items[index];
    const size_t length = strlen(s_raw);
    if (item->consume > length || !insert(item->text)) return false;
    memmove(s_raw, s_raw + item->consume, length - item->consume + 1);
    refresh_candidates();
    return true;
}


static size_t visible(size_t start, EpdRect boxes[CANDIDATE_LIMIT], int top) {
    if (!s_candidates || !s_chinese) return 0;
    int left = 70;
    const int limit = UI_LOCK_WIDTH - 70;
    size_t count = 0;
    while (start + count < s_candidates->count && count < CANDIDATE_LIMIT) {
        int width = ui_text_fixed_width_px(28, s_candidates->items[start + count].text) + 26;
        if (width < 88) width = 88;
        if (width > limit - 70) width = limit - 70;
        if (left + width > limit) break;
        boxes[count++] = rect(left, CANDIDATE_TOP, width - 6, CANDIDATE_HEIGHT, top);
        left += width;
    }
    return count;
}

bool ui_keyboard_page(int direction) {
    if (!s_visible || !s_chinese || !s_candidates || !direction) return false;
    EpdRect boxes[CANDIDATE_LIMIT];
    size_t count = visible(s_page, boxes, 0);
    if (direction > 0 && count) {
        if (s_page + count < s_candidates->count) s_page += count;
        else if (s_candidates->has_more) {
            size_t next = s_window + s_candidates->count;
            if (!load_candidates(next)) return false;
            s_window = next;
            s_page = 0;
        } else return false;
    } else if (direction < 0 && (s_page || s_window)) {
        if (!s_page) {
            const size_t previous = s_window >= UI_IME_CANDIDATES ? s_window - UI_IME_CANDIDATES : 0;
            if (!load_candidates(previous)) return false;
            s_window = previous;
            s_page = s_candidates->count;
        }
        size_t begin = 0, previous = 0;
        while (begin < s_page) {
            previous = begin;
            const size_t n = visible(begin, boxes, 0);
            if (!n) break;
            begin += n;
        }
        s_page = previous;
    } else return false;
    s_dirty |= DIRTY_WORDS;
    return true;
}

static keyboard_key_t make_key(EpdRect box, key_action_t action, const char *label, int px) {
    return (keyboard_key_t){.box=box, .action=action, .label=label, .px=px, .white=true};
}

static keyboard_key_t row_key(int top, int row, int col) {
    const int left = row == 0 ? 10 : row == 1 ? (s_panel ? 10 : 44) : 112;
    keyboard_key_t key = make_key(rect(left + 67 * col, KEY_ROW_TOP + KEY_ROW_STEP * row, 59, KEY_HEIGHT, top),
                         s_panel ? KEY_SYMBOL : KEY_LETTER, NULL, 34);
    if (!s_panel) {
        key.letter = letters[row][col];
    } else if (s_panel == 1 && row == 0) {
        key.letter = "1234567890"[col];
    } else if (s_panel == 1) {
        key.label = ascii_symbols[(row - 1) * 10 + col];
    } else {
        const bool chinese_symbols = s_chinese && !s_ascii;
        const size_t count = chinese_symbols ? sizeof(symbols) / sizeof(symbols[0])
                                             : sizeof(ascii_symbols) / sizeof(ascii_symbols[0]);
        const size_t index = (row * 10 + col + (s_panel == 3 ? 11 : 0)) % count;
        key.label = (chinese_symbols ? symbols : ascii_symbols)[index];
    }
    return key;
}

static int row_count(int row) {
    return row == 0 ? 10 : row == 1 ? (s_panel ? 10 : 9) : 7;
}

static keyboard_key_t utility_key(int top, int index) {
    switch (index) {
    case 0:
        return make_key(rect(10, KEY_ROW_TOP + 2 * KEY_ROW_STEP, 79, KEY_HEIGHT, top),
            s_panel ? KEY_MORE_SYMBOLS : KEY_SHIFT, s_panel == 1 ? "#+=" : s_panel ? "更多" : NULL, 24);
    case 1:
        return make_key(rect(596, KEY_ROW_TOP + 2 * KEY_ROW_STEP, 78, KEY_HEIGHT, top), KEY_DELETE, NULL, 0);
    case 2:
        return make_key(rect(s_ascii ? 10 : 109, BOTTOM_TOP, 83, BOTTOM_HEIGHT, top),
                        KEY_NUMBERS, s_panel ? "ABC" : "123", 27);
    case 3:
        return make_key(rect(s_ascii ? 102 : 10, BOTTOM_TOP, 90, BOTTOM_HEIGHT, top),
                        s_ascii ? KEY_MORE_SYMBOLS : KEY_LANGUAGE,
                        s_ascii ? (s_panel >= 2 ? "更多" : "符号") : NULL, 24);
    case 4:
        return make_key(rect(201, BOTTOM_TOP, 298, BOTTOM_HEIGHT, top), KEY_SPACE, "空格", 27);
    default:
        return make_key(rect(508, BOTTOM_TOP, 166, BOTTOM_HEIGHT, top), KEY_DONE, "确定", 32);
    }
}

static size_t word_keys(int top, keyboard_key_t keys[CANDIDATE_LIMIT + 2]) {
    EpdRect boxes[CANDIDATE_LIMIT];
    const size_t count = visible(s_page, boxes, top);
    for (size_t i = 0; i < count; ++i) {
        keys[i] = make_key(boxes[i], KEY_CANDIDATE, s_candidates->items[s_page + i].text, 28);
        keys[i].index = (int)(s_page + i);
        keys[i].white = i == 0;
    }
    size_t n = count;
    if (s_page || s_window)
        keys[n++] = make_key(rect(12, CANDIDATE_TOP, 48, CANDIDATE_HEIGHT, top), KEY_PREVIOUS, NULL, 0);
    if (count && (s_page + count < s_candidates->count || s_candidates->has_more))
        keys[n++] = make_key(rect(624, CANDIDATE_TOP, 48, CANDIDATE_HEIGHT, top), KEY_NEXT, NULL, 0);
    return n;
}

static keyboard_key_t key_at(int x, int y, int top) {
    if (!s_visible || !ui_rect_hit(panel_area(top), x, y)) return (keyboard_key_t){0};
    if (y < top + WORDS_HEIGHT) {
        keyboard_key_t keys[CANDIDATE_LIMIT + 2];
        const size_t n = word_keys(top, keys);
        for (size_t i = 0; i < n; ++i)
            if (ui_rect_hit(keys[i].box, x, y)) return keys[i];
        return (keyboard_key_t){0};
    }
    for (int i = 0; i < 6; ++i) {
        keyboard_key_t key = utility_key(top, i);
        if (ui_rect_hit(key.box, x, y)) return key;
    }
    const int row = (y - top - KEY_ROW_TOP) / KEY_ROW_STEP;
    if (row >= 0 && row < 3) {
        for (int col = 0; col < row_count(row); ++col) {
            keyboard_key_t key = row_key(top, row, col);
            if (ui_rect_hit(key.box, x, y)) return key;
        }
    }
    return (keyboard_key_t){0};
}

static uint8_t key_background(keyboard_key_t key) {
    if (!key.white) return UI_MAIN_MODULE_GRAY;
    return key.action == KEY_SHIFT && s_upper ? UI_MAIN_SURFACE_GRAY : UI_GRAY_WHITE;
}

static void key_paint(uint8_t *fb, keyboard_key_t key) {
    const EpdRect r = key.box;
    if (key.white) ui_fill_round_rect(fb, r, r.height < 65 ? 12 : 17, key_background(key));
    const int cx = r.x + r.width / 2;
    const int cy = r.y + r.height / 2;
    if (key.action == KEY_SHIFT || key.action == KEY_DELETE) {
        ui_draw_icon(fb, cx, cy, 43, key.action == KEY_SHIFT ? UI_ICON_ARROW_BIG_UP : UI_ICON_DELETE,
                     UI_GRAY_BLACK);
    } else if (key.action == KEY_NEXT || key.action == KEY_PREVIOUS) {
        ui_draw_icon(fb, cx, cy, 25, key.action == KEY_NEXT ? UI_ICON_CHEVRON_RIGHT : UI_ICON_CHEVRON_LEFT, UI_GRAY_BLACK);
    } else if (key.action == KEY_LANGUAGE) {
        ui_text_fixed_ink_vc(fb, cx - 24, cy, key.px, "中", EPD_DRAW_ALIGN_CENTER,
                             s_chinese ? UI_GRAY_BLACK : UI_GRAY_LIGHT);
        ui_text_fixed_ink_vc(fb, cx, cy, key.px, "/", EPD_DRAW_ALIGN_CENTER, UI_GRAY_LIGHT);
        ui_text_fixed_ink_vc(fb, cx + 24, cy, key.px, "英", EPD_DRAW_ALIGN_CENTER,
                             s_chinese ? UI_GRAY_LIGHT : UI_GRAY_BLACK);
    } else if (key.action == KEY_CANDIDATE) {
        char shown[UI_IME_TEXT_MAX];
        snprintf(shown, sizeof(shown), "%s", key.label);
        size_t n = strlen(shown);
        while (n && ui_text_fixed_width_px(key.px, shown) > r.width - 12) {
            do { --n; } while (n && ((unsigned char)shown[n] & 0xc0) == 0x80);
            shown[n] = 0;
        }
        ui_text_fixed_vc(fb, cx, cy, key.px, shown, EPD_DRAW_ALIGN_CENTER, false);
    } else {
        char letter[2] = {key.letter, 0};
        if (key.action == KEY_LETTER && s_upper) letter[0] -= 'a' - 'A';
        ui_text_fixed_vc(fb, cx, cy, key.px, key.label ? key.label : letter, EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void paint_words(uint8_t *fb, int top) {
    ui_fill_round_rect(fb, rect(0, 0, UI_LOCK_WIDTH, 2 * PANEL_RADIUS, top), PANEL_RADIUS, UI_MAIN_MODULE_GRAY);
    ui_fill_rect_fast(rect(0, PANEL_RADIUS, UI_LOCK_WIDTH, WORDS_HEIGHT - PANEL_RADIUS, top),
                      ui_contrast_gray(UI_MAIN_MODULE_GRAY), fb);
    if (s_notice[0]) ui_text_fixed_vc(fb, 29, top + 25, 22, s_notice, EPD_DRAW_ALIGN_LEFT, false);
    else if (s_raw[0]) ui_text_input_composition(fb, s_raw, rect(28, 6, 622, 38, top), 27);
    keyboard_key_t keys[CANDIDATE_LIMIT + 2];
    const size_t n = word_keys(top, keys);
    for (size_t i = 0; i < n; ++i) key_paint(fb, keys[i]);
}

void ui_keyboard_draw(uint8_t *fb, int top) {
    if (!s_visible) return;
    ui_fill_rect_fast(rect(0, WORDS_HEIGHT, UI_LOCK_WIDTH, panel_area(top).height - WORDS_HEIGHT, top),
                      ui_contrast_gray(UI_MAIN_MODULE_GRAY), fb);
    paint_words(fb, top);
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < row_count(row); ++col) key_paint(fb, row_key(top, row, col));
    for (int i = 0; i < 6; ++i) key_paint(fb, utility_key(top, i));
}

bool ui_keyboard_release(void) {
    s_delete_hold = false;
    return false;
}
bool ui_keyboard_press(int x, int y, int top, int64_t now_ms) {
    s_words_idle_since = -1;
    ui_keyboard_release();
    const keyboard_key_t key = key_at(x, y, top);
    if (key.action == KEY_DELETE && now_ms >= 0) {
        s_delete_area = key.box;
        s_delete_top = top;
        s_delete_hold = true;
        s_delete_repeated = false;
        s_delete_last_ms = now_ms;
        s_delete_next_ms = now_ms + UI_LONG_PRESS_MS;
    }
    return false;
}

#if KIIKO_BOARD_METALIO47
void ui_keyboard_hold_start(int x, int y, int top, int64_t now_ms) {
    (void)ui_keyboard_press(x, y, top, now_ms);
}

void ui_keyboard_hold_cancel(void) {
    (void)ui_keyboard_release();
}
#endif

static void input_letter(const keyboard_key_t *key) {
    if (!s_chinese) {
        char text[2] = {s_upper ? key->letter - 'a' + 'A' : key->letter, 0};
        if (insert(text)) s_dirty |= DIRTY_FIELD;
        return;
    }
    const size_t n = strlen(s_raw);
    if (n == UI_IME_RAW_MAX) {
        snprintf(s_notice, sizeof(s_notice), "拼音过长，请先选词");
        return;
    }
    s_notice[0] = 0;
    s_raw[n] = key->letter;
    s_raw[n + 1] = 0;
    refresh_candidates();
}

static ui_keyboard_result_t keyboard_tap(int x, int y, int top, bool feedback) {
    const keyboard_key_t key = key_at(x, y, top);
#if KIIKO_S31_SINGLE_READER
    if (feedback && key.action != KEY_NONE) {
        metalio_touch_sound_t sound = METALIO_TOUCH_KEY;
        if (key.action == KEY_DELETE) sound = METALIO_TOUCH_DELETE;
        else if (key.action == KEY_DONE && (!s_raw[0] || s_allow_raw_done)) sound = METALIO_TOUCH_CONFIRM;
        else if (key.action == KEY_CANDIDATE || (key.action == KEY_SPACE && s_raw[0]))
            sound = METALIO_TOUCH_CANDIDATE;
        ui_s31_touch_feedback(sound);
    }
#elif defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
    if (feedback && key.action != KEY_NONE && app_settings_sound_feedback())
        read_pico_buzzer_feedback_play(READ_PICO_BUZZER_KEYBOARD);
#else
    (void)feedback;
#endif
    const unsigned revision = s_candidate_revision;
    const bool had_notice = s_notice[0] != 0;
    switch (key.action) {
    case KEY_NONE: break;
    case KEY_LETTER: input_letter(&key); break;
    case KEY_SYMBOL: {
        char text[2] = {key.letter, 0};
        if (insert(key.label ? key.label : text)) {
            s_dirty |= DIRTY_FIELD;
            refresh_candidates();
        }
        break;
    }
    case KEY_SHIFT:
        s_upper = !s_upper;
        s_dirty |= DIRTY_LAYOUT;
        break;
    case KEY_DELETE: {
        const size_t n = strlen(s_raw);
        if (n) s_raw[n - 1] = 0;
        else if (s_edit->cursor) {
            ui_text_edit_backspace(s_edit);
            s_dirty |= DIRTY_FIELD;
        }
        s_notice[0] = 0;
        refresh_candidates();
        break;
    }
    case KEY_NUMBERS:
    case KEY_MORE_SYMBOLS:
    case KEY_LANGUAGE:
        if (s_raw[0]) {
            snprintf(s_notice, sizeof(s_notice), "请先选择词语");
            break;
        }
        if (key.action == KEY_LANGUAGE) {
            if (!s_candidates) break;
            s_chinese = !s_chinese;
            s_upper = false;
            s_panel = 0;
        } else if (key.action == KEY_NUMBERS) s_panel = s_panel ? 0 : 1;
        else s_panel = s_panel == 2 ? 3 : 2;
        s_notice[0] = 0;
        refresh_candidates();
        s_dirty |= DIRTY_LAYOUT;
        break;
    case KEY_SPACE:
        if (s_raw[0]) {
            if (commit(s_page)) s_dirty |= DIRTY_FIELD;
            else snprintf(s_notice, sizeof(s_notice), "未识别拼音，请继续输入或重输");
        } else if (insert(" ")) {
            s_dirty |= DIRTY_FIELD;
            refresh_candidates();
        }
        break;
    case KEY_DONE:
        if (s_raw[0] && s_allow_raw_done && ui_keyboard_commit_raw()) return UI_KEYBOARD_DONE;
        if (!s_raw[0]) return UI_KEYBOARD_DONE;
        snprintf(s_notice, sizeof(s_notice), "请先选择词语，再保存");
        break;
    case KEY_CANDIDATE:
        if (commit((size_t)key.index)) s_dirty |= DIRTY_FIELD;
        break;
    case KEY_PREVIOUS: ui_keyboard_page(-1); break;
    case KEY_NEXT: ui_keyboard_page(1); break;
    }
    if (revision != s_candidate_revision || had_notice || s_notice[0]) s_dirty |= DIRTY_WORDS;
    return s_dirty ? UI_KEYBOARD_CHANGED : UI_KEYBOARD_NONE;
}

ui_keyboard_result_t ui_keyboard_tap(int x, int y, int top, int64_t now_ms) {
    (void)now_ms;
    return keyboard_tap(x, y, top, true);
}

ui_keyboard_result_t ui_keyboard_hold_tick(bool held, int x, int y, int64_t now_ms) {
    if (!s_delete_hold) return UI_KEYBOARD_NONE;
    if (!held || now_ms < s_delete_last_ms || !ui_rect_hit(s_delete_area, x, y) ||
        (!s_raw[0] && !s_edit->cursor)) {
        s_delete_hold = false;
        return UI_KEYBOARD_NONE;
    }
    s_delete_last_ms = now_ms;
    if (now_ms < s_delete_next_ms) return UI_KEYBOARD_NONE;
    s_delete_next_ms = now_ms + DELETE_REPEAT_MS;
#if KIIKO_S31_SINGLE_READER
    const bool feedback = true;
#else
    const bool feedback = !s_delete_repeated;
#endif
    s_delete_repeated = true;
    return keyboard_tap(x, y, s_delete_top, feedback);
}

ui_keyboard_result_t ui_keyboard_idle_tick(bool touching, int64_t now_ms) {
    if (!s_visible || s_dirty || touching || s_delete_hold ||
        now_ms < 0 || (!s_field_settle_area.width && s_word_updates < WORDS_SETTLE_CHANGES)) {
        s_words_idle_since = -1;
        return UI_KEYBOARD_NONE;
    }
    if (s_words_idle_since < 0 || now_ms < s_words_idle_since) {
        s_words_idle_since = now_ms;
        return UI_KEYBOARD_NONE;
    }
    if (now_ms - s_words_idle_since < WORDS_SETTLE_IDLE_MS) return UI_KEYBOARD_NONE;
    s_dirty |= DIRTY_SETTLE;
    return UI_KEYBOARD_CHANGED;
}

static void include_area(ui_keyboard_update_t *update, EpdRect area) {
    update->area = update->area.width ? ui_rect_union(update->area, area) : area;
    if (update->region_count < sizeof(update->regions) / sizeof(update->regions[0])) {
        update->regions[update->region_count++] = area;
    } else {
        update->regions[0] = update->area;
        update->region_count = 1;
    }
}

ui_keyboard_update_t ui_keyboard_update(uint8_t *fb, int top, EpdRect field, int px,
                                        bool masked, const char *suffix, bool force_field) {
    ui_keyboard_update_t update = {0};
    if (!s_edit) return update;
    if (s_dirty == DIRTY_SETTLE && !force_field) {
        // 前缓冲仍是完整灰阶。每次只整理一个区域，避免扫到输入框与候选栏之间的内容。
        // The front buffer still holds the gray target. Settle one exact region at a time, leaving the gap untouched.
        update.settle = true;
        if (s_field_settle_area.width) {
            update.area = s_field_settle_area;
            s_field_settle_area = (EpdRect){0};
        } else {
            update.area = words_area(top);
            s_word_updates = 0;
        }
        s_words_idle_since = -1;
        s_dirty = 0;
        return update;
    }
    if (force_field || (s_dirty & DIRTY_FIELD)) {
        ui_clear_rect_fast(fb, field);
        ui_keyboard_draw_field(fb, s_edit, field, px, masked, suffix);
        include_area(&update, field);
        update.field = true;
        if (!force_field && !(s_dirty & DIRTY_LAYOUT)) update.fast_field = field;
    }
    if (s_visible && (s_dirty & DIRTY_LAYOUT)) {
        ui_keyboard_draw(fb, top);
        if (s_opening) update.opening = panel_area(top);
        else {
            update.layout = true;
            include_area(&update, panel_area(top));
        }
        s_word_updates = 0;
    } else if (s_visible && (s_dirty & DIRTY_WORDS)) {
        paint_words(fb, top);
        include_area(&update, words_area(top));
        if (s_word_updates < WORDS_SETTLE_CHANGES) ++s_word_updates;
        s_words_idle_since = -1;
    }
    s_opening = false;
    s_dirty = 0;
    return update;
}

void ui_keyboard_present(EpdiyHighlevelState *hl, ui_keyboard_update_t *pending) {
    const ui_keyboard_update_t update = *pending;
    *pending = (ui_keyboard_update_t){0};
    enum EpdDrawError result = EPD_DRAW_SUCCESS;
    if (update.area.width) {
        if (update.settle)
            result = update_display_reader_area(hl, &E0470_FULL_WAVEFORM, MODE_GL16, update.area, true);
        else {
            const bool fast = !update.layout && (!update.field || update.fast_field.width);
            const EpdRect *regions = update.region_count ? update.regions : &update.area;
            result = update_display_ui_rects(hl, regions, update.region_count ? update.region_count : 1, fast);
            if (result == EPD_DRAW_SUCCESS && fast && update.fast_field.width) {
                s_field_settle_area = s_field_settle_area.width
                    ? ui_rect_union(s_field_settle_area, update.fast_field) : update.fast_field;
                s_words_idle_since = -1;
            }
        }
    }
    if (result == EPD_DRAW_SUCCESS && update.opening.width)
        result = update_display_main_turn(hl, update.opening, E0470_TURN_BTT);
    guard_draw_result(hl, result);
}
