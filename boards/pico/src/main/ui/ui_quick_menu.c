/* SPDX-License-Identifier: Apache-2.0
 * Flat quick controls with a bounded underlay for exact restoration.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include <stdio.h>
#include <string.h>
#include "ui_quick_menu.h"
#include "settings.h"
#include "ui_kit.h"
#include "ui_nav.h"
#include "esp_heap_caps.h"
#if KIIKO_S31_SINGLE_READER
#include "metalio_hw.h"
#endif

static uint8_t *s_underlay, *s_key_frame;
static int s_key_rotation, s_panel_height;
static bool s_underlay_status_visible, s_underlay_by_row;
enum { QUICK_ICON_INK = 0x44, QUICK_PRESSED_INK = 0x22 };
static const ui_icon_t s_icons[]={UI_ICON_WIFI,UI_ICON_BLUETOOTH,UI_ICON_REFRESH_CW};
static EpdRect key_rect(int button) {
    const int r = UI_QUICK_KEY_RADIUS, side = 2 * r + 1;
    return (EpdRect){UI_QUICK_KEY_CENTER_X(button) - r, UI_QUICK_KEY_Y - r, side, side};
}
EpdRect ui_quick_menu_rect(void) {
    return (EpdRect){0, 0, UI_LOCK_WIDTH, s_panel_height ? s_panel_height : UI_QUICK_HEIGHT};
}
void ui_quick_menu_end(void) {
    heap_caps_free(s_underlay);s_underlay=s_key_frame=NULL;
    s_panel_height = 0;
    s_underlay_status_visible = false;
    s_underlay_by_row = false;
}
static uint8_t panel_gray(void) { return ui_contrast_gray(UI_MAIN_CONTROL_GRAY); }

#if KIIKO_S31_SINGLE_READER
void ui_quick_draw_control(uint8_t *fb, EpdRect box, ui_icon_t icon, bool active, bool pressed) {
    const uint8_t fill = active ? UI_GRAY_BLACK : UI_GRAY_WHITE;
    const uint8_t ink = active ? UI_GRAY_WHITE : pressed ? QUICK_PRESSED_INK : QUICK_ICON_INK;
    ui_fill_round_rect_aa(fb, box, box.height / 2, fill);
    ui_draw_icon_aa(fb, box.x + box.width / 2, box.y + box.height / 2, 41, icon, ink);
}
#endif

static void draw_key(uint8_t *fb, int button, bool active, bool pressed) {
#if KIIKO_S31_SINGLE_READER
    if (button == UI_QUICK_LIGHT_BUTTON) {
        ui_quick_draw_control(fb, key_rect(button), UI_ICON_SUN, active, pressed);
        return;
    }
#endif
    const int x = UI_QUICK_KEY_CENTER_X(button);
    const uint8_t fill = active ? UI_GRAY_BLACK : UI_GRAY_WHITE;
    const uint8_t ink = active ? UI_GRAY_WHITE : pressed ? QUICK_PRESSED_INK : QUICK_ICON_INK;
    ui_fill_round_rect_aa(fb, key_rect(button), UI_QUICK_KEY_RADIUS, fill);
    ui_draw_icon_aa(fb, x, UI_QUICK_KEY_Y, 41, s_icons[button], ink);
}
bool ui_quick_menu_draw_button(uint8_t *fb,int button,bool active,bool pressed,EpdRect *dirty) {
    if (!fb || !dirty || button < 0 || button >= UI_QUICK_KEY_COUNT || fb != s_key_frame) return false;
    *dirty = key_rect(button);
    // Restore the flat base for stable antialiasing. The display diff drives only the changed circle pixels.
    ui_fill_rect_fast(*dirty, panel_gray(), fb);
    draw_key(fb, button, active, pressed);
    return true;
}
void ui_quick_menu_draw_status(uint8_t *fb) {
    ui_fill_rect_fast(ui_nav_status_area(), panel_gray(), fb);
    ui_nav_status(fb);
}

#if KIIKO_S31_SINGLE_READER
enum {
    QUICK_SLIDER_HEIGHT = 28,
    QUICK_SLIDER_RADIUS = QUICK_SLIDER_HEIGHT / 2,
    QUICK_SLIDER_HALF_DIRTY = 16,
    QUICK_SLIDER_DOT_DIAMETER = 16,
    QUICK_SLIDER_DOT_RADIUS = QUICK_SLIDER_DOT_DIAMETER / 2,
    QUICK_SLIDER_TRACK_GRAY = 0xe0,
    QUICK_SLIDER_FILL_GRAY = 0x22,
};

static int quick_slider_tip_x(unsigned value, bool warmth) {
    const int width = UI_QUICK_SLIDER_X1 - UI_QUICK_SLIDER_X0;
    const unsigned position = warmth ? value : ui_quick_brightness_position(value);
    const int travel = width - QUICK_SLIDER_HEIGHT;
    const int offset = (int)((position * (unsigned)travel + UI_QUICK_SLIDER_RANGE / 2) / UI_QUICK_SLIDER_RANGE);
    return UI_QUICK_SLIDER_X0 + QUICK_SLIDER_RADIUS + offset;
}

static unsigned quick_slider_percent(unsigned value) {
    return (value * 100u + UI_QUICK_SLIDER_RANGE / 2) / UI_QUICK_SLIDER_RANGE;
}

EpdRect ui_quick_slider_change_rect(bool warmth, unsigned before, unsigned after) {
    if (before == after) return (EpdRect){0};
    const int y = ui_quick_light_y(warmth);
    const int tip0 = quick_slider_tip_x(before, warmth);
    const int tip1 = quick_slider_tip_x(after, warmth);
    int x0 = (tip0 < tip1 ? tip0 : tip1) - QUICK_SLIDER_RADIUS - 2;
    int x1 = (tip0 > tip1 ? tip0 : tip1) + QUICK_SLIDER_RADIUS + 2;
    if (x0 < UI_QUICK_SLIDER_X0 - 2) x0 = UI_QUICK_SLIDER_X0 - 2;
    if (x1 > UI_QUICK_SLIDER_X1 + 2) x1 = UI_QUICK_SLIDER_X1 + 2;
    if (quick_slider_percent(before) != quick_slider_percent(after)) {
        const int pct_end = UI_LOCK_WIDTH - 24;
        if (pct_end > x1) x1 = pct_end;
    }
    return (EpdRect){x0, y - QUICK_SLIDER_HALF_DIRTY, x1 - x0, QUICK_SLIDER_HALF_DIRTY * 2};
}

static void draw_frontlight_row(uint8_t *fb, bool warmth, unsigned value, bool draw_icon) {
    const int y = ui_quick_light_y(warmth);
    const int width = UI_QUICK_SLIDER_X1 - UI_QUICK_SLIDER_X0;
    const uint8_t background = panel_gray();
    if (draw_icon) {
        ui_fill_rect_fast((EpdRect){22, y - 22, UI_QUICK_SLIDER_X0 - 22, 44}, background, fb);
        ui_draw_icon_aa(fb, UI_QUICK_LIGHT_ICON_X, y, 38,
                        warmth ? UI_ICON_THERMOMETER : UI_ICON_SUN, UI_GRAY_BLACK);
    }
    const int clear_x = UI_QUICK_SLIDER_X0 - 2;
    const int clear_w = (UI_LOCK_WIDTH - 22) - clear_x;
    ui_fill_rect_fast((EpdRect){clear_x, y - QUICK_SLIDER_HALF_DIRTY, clear_w, QUICK_SLIDER_HALF_DIRTY * 2},
                      background, fb);
    ui_fill_round_rect_aa(fb, (EpdRect){UI_QUICK_SLIDER_X0, y - QUICK_SLIDER_RADIUS, width, QUICK_SLIDER_HEIGHT},
                          QUICK_SLIDER_RADIUS, QUICK_SLIDER_TRACK_GRAY);
    const int dot_cx = quick_slider_tip_x(value, warmth);
    const int pill_w = dot_cx + QUICK_SLIDER_RADIUS - UI_QUICK_SLIDER_X0;
    ui_fill_round_rect_aa(fb, (EpdRect){UI_QUICK_SLIDER_X0, y - QUICK_SLIDER_RADIUS, pill_w, QUICK_SLIDER_HEIGHT},
                          QUICK_SLIDER_RADIUS, QUICK_SLIDER_FILL_GRAY);
    ui_fill_round_rect_aa(fb,
                          (EpdRect){dot_cx - QUICK_SLIDER_DOT_RADIUS, y - QUICK_SLIDER_DOT_RADIUS,
                                    QUICK_SLIDER_DOT_DIAMETER, QUICK_SLIDER_DOT_DIAMETER},
                          QUICK_SLIDER_DOT_RADIUS, UI_GRAY_WHITE);
    char percentage[8];
    snprintf(percentage, sizeof(percentage), "%u%%", quick_slider_percent(value));
    ui_text_fixed_vc(fb, UI_LOCK_WIDTH - 38, y, 27, percentage, EPD_DRAW_ALIGN_RIGHT, false);
}

EpdRect ui_quick_menu_draw_frontlight(uint8_t *fb, bool warmth, unsigned value) {
    const int y = ui_quick_light_y(warmth);
    draw_frontlight_row(fb, warmth, value, false);
    return (EpdRect){UI_QUICK_SLIDER_X0 - 2, y - QUICK_SLIDER_HALF_DIRTY,
                     (UI_LOCK_WIDTH - 22) - (UI_QUICK_SLIDER_X0 - 2), QUICK_SLIDER_HALF_DIRTY * 2};
}
#endif

// 按物理行复制覆盖区域，保留每个原始灰阶像素。
// Copy the covered rectangle by physical rows, retaining every original gray pixel.
static bool copy_underlay_rows(uint8_t *fb, uint8_t *saved, int height, bool restore) {
    const EpdRect physical = ui_rotate_rect_to_fb((EpdRect){0, 0, UI_LOCK_WIDTH, height});
    const int width = epd_width();
    if ((width | physical.x | physical.width) & 1) return false;
    const size_t stride = (size_t)width / 2;
    const size_t row_bytes = (size_t)physical.width / 2;
    uint8_t *panel = fb + (size_t)physical.y * stride + physical.x / 2;
    const uint8_t *source = restore ? saved : panel;
    uint8_t *dest = restore ? panel : saved;
    const size_t source_stride = restore ? row_bytes : stride;
    const size_t dest_stride = restore ? stride : row_bytes;
    for (int row = 0; row < physical.height; ++row)
        memcpy(dest + row * dest_stride, source + row * source_stride, row_bytes);
    return true;
}

static uint8_t *save_underlay(uint8_t *fb, int height) {
    const size_t bytes = (size_t)UI_LOCK_WIDTH * height / 2;
    uint8_t *saved=heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!saved)return NULL;
    s_underlay_by_row = copy_underlay_rows(fb, saved, height, false);
    if (s_underlay_by_row) return saved;
    for(int y=0;y<height;++y)for(int x=0;x<UI_LOCK_WIDTH;++x){
        size_t at=(size_t)y*UI_LOCK_WIDTH+x;
        uint8_t v=ui_read_pixel(fb,x,y);
        if(at&1)saved[at/2]|=(uint8_t)(v<<4);else saved[at/2]=v;
    }
    return saved;
}
bool ui_quick_menu_restore(uint8_t *fb) {
    if(!s_underlay||s_key_frame!=fb||s_key_rotation!=epd_get_rotation())return false;
    if (s_underlay_by_row) {
        if (!copy_underlay_rows(fb, s_underlay, s_panel_height, true)) return false;
    } else for(int y=0;y<s_panel_height;++y)for(int x=0;x<UI_LOCK_WIDTH;++x){
        size_t at=(size_t)y*UI_LOCK_WIDTH+x;
        epd_draw_pixel(x,y,(uint8_t)(((s_underlay[at/2]>>((at&1)*4))&15)<<4),fb);
    }
    ui_status_mark_visible(s_underlay_status_visible ? fb : NULL);
    return true;
}
static void draw_chapter(uint8_t *fb, const char *title, const char *page_label) {
    const int center_y = 221, title_x = 36, page_right = UI_LOCK_WIDTH - 36;
    const int page_px = 25, title_px = 27;
    ui_fill_rect_fast((EpdRect){title_x, 184, page_right - title_x, 2}, 0xc0, fb);
    const int page_width = ui_text_fixed_width_px(page_px, page_label);
    const int title_width = page_right - page_width - title_x - 30;
    char shown[132];
    snprintf(shown, sizeof(shown), "%s", title);
    int px = ui_text_title_fit(shown, title_px, title_width, title);
    if (strcmp(shown, title)) {
        const int dots = ui_text_title_width_px(px, "...", title);
        px = ui_text_title_fit(shown, title_px, title_width - dots, title);
        const size_t length = strlen(shown);
        snprintf(shown + length, sizeof(shown) - length, "...");
    }
    ui_text_title_vc(fb, title_x, center_y, px, shown, title, EPD_DRAW_ALIGN_LEFT);
    ui_text_fixed_vc(fb, page_right, center_y, page_px, page_label, EPD_DRAW_ALIGN_RIGHT, false);
}

void ui_quick_menu_draw(uint8_t *fb, bool wifi, bool bluetooth,
                        const char *chapter_title, const char *page_label) {
    ui_quick_menu_end();
    const bool reader = chapter_title && page_label;
    int height = reader ? UI_QUICK_READER_HEIGHT : UI_QUICK_HEIGHT;
#if KIIKO_S31_SINGLE_READER
    height += UI_QUICK_LIGHT_HEIGHT;
#endif
    if (!fb || epd_rotated_display_width() < UI_LOCK_WIDTH || epd_rotated_display_height() < height) return;
    s_panel_height = height;
    s_underlay_status_visible = ui_status_visible(fb);
    s_underlay = save_underlay(fb, height);
    s_key_frame = fb;
    s_key_rotation = epd_get_rotation();
    const int radius = UI_QUICK_PANEL_RADIUS;
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, height - radius}, panel_gray(), fb);
    ui_fill_round_rect_aa(fb, (EpdRect){0, height - 2 * radius, UI_LOCK_WIDTH, 2 * radius},
                          radius, panel_gray());
    ui_quick_menu_draw_status(fb);
    for (int i = 0; i < (KIIKO_S31_SINGLE_READER ? 3 : 4); ++i)
        draw_key(fb, i, i == 0 ? wifi : i == 1 ? bluetooth : false, false);
    if (reader) draw_chapter(fb, chapter_title, page_label);
#if KIIKO_S31_SINGLE_READER
    draw_key(fb, UI_QUICK_LIGHT_BUTTON, metalio_frontlight_enabled(), false);
    draw_frontlight_row(fb, false, metalio_frontlight_position(false), true);
    draw_frontlight_row(fb, true, metalio_frontlight_position(true), true);
#endif
}
