/* SPDX-License-Identifier: Apache-2.0 */

typedef enum { HOME_WIDGET_CLOSED, HOME_WIDGET_LAYOUT, HOME_WIDGET_CITIES } home_widget_menu_t;
typedef enum { HOME_ELEMENT_EMPTY, HOME_ELEMENT_COVER, HOME_ELEMENT_CLOCK, HOME_ELEMENT_WEATHER } home_element_t;
typedef enum { HOME_LAYOUT_SINGLE, HOME_LAYOUT_PAIR, HOME_LAYOUT_COUNT } home_layout_t;
typedef enum { HOME_WEATHER_STANDARD, HOME_WEATHER_DOT, HOME_WEATHER_WIDE, HOME_WEATHER_STYLE_COUNT } home_weather_style_t;
typedef enum { HOME_WEATHER_OFFLINE, HOME_WEATHER_WAITING, HOME_WEATHER_FAILED, HOME_WEATHER_READY } home_weather_state_t;
typedef struct {
    uint32_t revision;
    uint8_t code;
    int temperature;
    char condition[32];
    int aqi;
    char air_quality[16];
    char observed_at[20];
    bool valid;
    bool aqi_valid;
} home_weather_result_t;
typedef struct {
    uint32_t version;
    int64_t fetched_at;
    app_weather_location_t location;
    home_weather_result_t weather;
} home_weather_cache_t;

enum {
    HOME_WEATHER_CACHE_VERSION = 1,
    HOME_WEATHER_REFRESH_MS = 4 * 60 * 60 * 1000,
    HOME_WEATHER_EXPIRY_MS = 12 * 60 * 60 * 1000,
    HOME_WEATHER_RETRY_MS = 30 * 1000,
};
static const char s_weather_cache_key[] = "home_w_cache";
static home_widget_menu_t s_widget_menu;
static home_widget_menu_t s_city_return_menu;
static app_home_widget_mode_t s_widget_draft;
static bool s_widget_draft_background;
static home_clock_style_t s_widget_draft_clock;
static bool s_widget_draft_dot_weather;
static const char *s_widget_notice;
static home_weather_state_t s_weather_state;
static home_weather_result_t s_weather, s_weather_job_result;
static bool s_weather_job_pending, s_weather_job_done, s_weather_dirty;
static bool s_weather_connecting;
static uint32_t s_weather_schedule_revision;
static app_weather_location_t s_weather_location, s_weather_job_location;
static int64_t s_weather_due_ms, s_weather_expires_ms, s_weather_next_attempt;
static int64_t s_widget_clock_minute;
static portMUX_TYPE s_weather_lock = portMUX_INITIALIZER_UNLOCKED;
static const EpdRect s_widget_background = {36, 871, 612, 60};
static const EpdRect s_widget_city_button = {36, 943, 612, 60};
static const EpdRect s_widget_apply = {36, 1031, 612, 66};
static const EpdRect s_widget_preview = {308, 300, 340, 547};
static const home_element_t s_widget_elements[APP_HOME_WIDGET_MODE_COUNT][2] = {
    [APP_HOME_WIDGET_COVER] = {HOME_ELEMENT_COVER, HOME_ELEMENT_EMPTY},
    [APP_HOME_WIDGET_CLOCK] = {HOME_ELEMENT_CLOCK, HOME_ELEMENT_EMPTY},
    [APP_HOME_WIDGET_WEATHER] = {HOME_ELEMENT_WEATHER, HOME_ELEMENT_EMPTY},
    [APP_HOME_WIDGET_PAIR] = {HOME_ELEMENT_CLOCK, HOME_ELEMENT_WEATHER},
    [APP_HOME_WIDGET_PAIR_WEATHER_FIRST] = {HOME_ELEMENT_WEATHER, HOME_ELEMENT_CLOCK},
    [APP_HOME_WIDGET_COVER_CLOCK] = {HOME_ELEMENT_COVER, HOME_ELEMENT_CLOCK},
    [APP_HOME_WIDGET_CLOCK_COVER] = {HOME_ELEMENT_CLOCK, HOME_ELEMENT_COVER},
    [APP_HOME_WIDGET_COVER_WEATHER] = {HOME_ELEMENT_COVER, HOME_ELEMENT_WEATHER},
    [APP_HOME_WIDGET_WEATHER_COVER] = {HOME_ELEMENT_WEATHER, HOME_ELEMENT_COVER},
    [APP_HOME_WIDGET_WEATHER_WIDE] = {HOME_ELEMENT_WEATHER, HOME_ELEMENT_EMPTY},
    [APP_HOME_WIDGET_CLOCK_WIDE] = {HOME_ELEMENT_CLOCK, HOME_ELEMENT_EMPTY},
};

static const char *home_weather_place(void) {
    const app_weather_location_t *location = app_settings_home_weather_location();
    return location->county[0] ? location->county : location->city;
}

static const char *home_weather_status(void) {
    if (!app_settings_home_weather_location()->province[0]) return "城市待识别";
    if (s_weather_state == HOME_WEATHER_WAITING) return "正在更新";
    return s_weather_state == HOME_WEATHER_OFFLINE ? "Wi-Fi 未连接" : "天气暂不可用";
}

static bool home_widget_pair(app_home_widget_mode_t mode) {
    return s_widget_elements[mode][1] != HOME_ELEMENT_EMPTY;
}
static home_layout_t home_widget_layout_for(app_home_widget_mode_t mode) {
    return home_widget_pair(mode) ? HOME_LAYOUT_PAIR : HOME_LAYOUT_SINGLE;
}
static bool home_widget_has(app_home_widget_mode_t mode, home_element_t element) {
    return s_widget_elements[mode][0] == element || s_widget_elements[mode][1] == element;
}
static app_home_widget_mode_t home_widget_mode(home_element_t left, home_element_t right) {
    for (unsigned mode = 0; mode < APP_HOME_WIDGET_WEATHER_WIDE; ++mode)
        if (s_widget_elements[mode][0] == left && s_widget_elements[mode][1] == right) return mode;
    return APP_HOME_WIDGET_COVER;
}
static app_home_widget_mode_t home_widget_select_layout(app_home_widget_mode_t mode, home_layout_t layout) {
    if (home_widget_layout_for(mode) == layout) return mode;
    const bool pair = layout == HOME_LAYOUT_PAIR;
    const home_element_t left = s_widget_elements[mode][0];
    const home_element_t right = pair ? (left == HOME_ELEMENT_COVER ? HOME_ELEMENT_CLOCK : HOME_ELEMENT_COVER)
                                      : HOME_ELEMENT_EMPTY;
    return home_widget_mode(left, right);
}
static app_home_widget_mode_t home_widget_choose(app_home_widget_mode_t mode, unsigned slot, home_element_t choice) {
    home_element_t items[] = {s_widget_elements[mode][0], s_widget_elements[mode][1]};
    if (items[slot] == choice) return mode;
    if (items[1 - slot] == choice) items[1 - slot] = items[slot];
    items[slot] = choice;
    return home_widget_mode(items[0], items[1]);
}
static home_clock_style_t home_widget_clock_style(app_home_widget_mode_t mode, home_clock_style_t compact_clock) {
    if (mode == APP_HOME_WIDGET_CLOCK_WIDE) return HOME_CLOCK_WIDE;
    return compact_clock;
}
static app_home_widget_mode_t home_widget_choose_clock_style(app_home_widget_mode_t mode,
                                                            home_clock_style_t style, home_clock_style_t *compact_clock) {
    if (style == HOME_CLOCK_WIDE) return home_widget_pair(mode) ? mode : APP_HOME_WIDGET_CLOCK_WIDE;
    *compact_clock = style;
    return mode == APP_HOME_WIDGET_CLOCK_WIDE ? APP_HOME_WIDGET_CLOCK : mode;
}
static EpdRect home_widget_card(app_home_widget_mode_t mode, int slot) {
    if (mode == APP_HOME_WIDGET_CLOCK_WIDE) return (EpdRect){24, 134, 636, 364};
    if (mode == APP_HOME_WIDGET_WEATHER_WIDE) return (EpdRect){36, 134, 612, 364};
    if (home_widget_pair(mode)) {
        return (EpdRect){slot ? 350 : 36, 134, 298, 364};
    }
    if (mode == APP_HOME_WIDGET_COVER) return (EpdRect){149, 80, 386, 458};
    return (EpdRect){132, 100, 420, 432};
}

static EpdRect home_widget_region(app_home_widget_mode_t mode) {
    const EpdRect card = home_widget_card(mode, 0);
    return (EpdRect){0, card.y, UI_LOCK_WIDTH, card.height};
}

enum { HOME_DOT_GRID = 20 };

static EpdRect home_widget_dot_square(EpdRect card) {
    const int side = card.width < card.height ? card.width : card.height;
    return (EpdRect){card.x + (card.width - side) / 2, card.y + (card.height - side) / 2, side, side};
}

static int home_dot_square_pitch(EpdRect card) {
    return (card.width - 24) / HOME_DOT_GRID;
}

static EpdRect home_widget_clock_card(app_home_widget_mode_t mode, int slot, bool dot_weather) {
    const EpdRect card = home_widget_card(mode, slot);
    return dot_weather && home_widget_has(mode, HOME_ELEMENT_WEATHER) ? home_widget_dot_square(card) : card;
}

static bool home_widget_time_changed(app_home_widget_mode_t mode, int64_t minute) {
    return minute != s_widget_clock_minute && home_widget_has(mode, HOME_ELEMENT_CLOCK);
}

enum { HOME_DOT_DIGIT_COLUMNS = 7, HOME_DOT_DIGIT_ROWS = 9, HOME_DOT_DIGIT_GAP = 2 };
static const uint8_t home_dot_digits[][HOME_DOT_DIGIT_ROWS] = {
    {0x1c,0x36,0x63,0x63,0x63,0x63,0x63,0x36,0x1c},
    {0x0c,0x1c,0x3c,0x0c,0x0c,0x0c,0x0c,0x0c,0x3f},
    {0x3e,0x63,0x03,0x03,0x06,0x0c,0x18,0x30,0x7f},
    {0x3e,0x63,0x03,0x03,0x1e,0x03,0x03,0x63,0x3e},
    {0x06,0x0e,0x1e,0x36,0x66,0x7f,0x06,0x06,0x06},
    {0x7f,0x60,0x60,0x7e,0x63,0x03,0x03,0x63,0x3e},
    {0x1e,0x30,0x60,0x60,0x7e,0x63,0x63,0x63,0x3e},
    {0x7f,0x03,0x06,0x06,0x0c,0x0c,0x18,0x18,0x18},
    {0x3e,0x63,0x63,0x63,0x3e,0x63,0x63,0x63,0x3e},
    {0x3e,0x63,0x63,0x63,0x3f,0x03,0x03,0x06,0x3c},
    {0,0,0,0,0x3e,0,0,0,0},
};

static void dot_clock_digits(int64_t minute, unsigned digits[4]) {
    if (minute < 0) {
        for (int slot = 0; slot < 4; ++slot) digits[slot] = 10;
        return;
    }
    const unsigned day = (unsigned)(minute % 1440 + 480) % 1440;
    const unsigned hour24 = day / 60, min = day % 60;
    const unsigned hour = app_settings_clock_12h() ? (hour24 + 11) % 12 + 1 : hour24;
    digits[0] = hour / 10; digits[1] = hour % 10;
    digits[2] = min / 10; digits[3] = min % 10;
}

static EpdRect draw_home_dot_clock_points(uint8_t *fb, EpdRect card, int64_t minute,
                                         int64_t before, bool full) {
    enum { COLS = HOME_DOT_DIGIT_COLUMNS, ROWS = HOME_DOT_DIGIT_ROWS, GAP = HOME_DOT_DIGIT_GAP };
    unsigned now[4], old[4];
    dot_clock_digits(minute, now);
    dot_clock_digits(before, old);
    const int pitch_x = (card.width - 34) / (2 * COLS + GAP);
    const int pitch_y = (card.height - 38) / (2 * ROWS + GAP);
    const int pitch = card.width == card.height ? home_dot_square_pitch(card)
        : pitch_x < pitch_y ? pitch_x : pitch_y;
    if (pitch < 3) return (EpdRect){0};
    const int first_x = card.x + (card.width - (2 * COLS + GAP - 1) * pitch) / 2;
    const int first_y = card.y + (card.height - (2 * ROWS + GAP - 1) * pitch) / 2;
    const int radius = pitch / 3;
    EpdRect dirty = {0};
    for (int slot = 0; slot < 4; ++slot) {
        if (!full && now[slot] == old[slot]) continue;
        for (int row = 0; row < ROWS; ++row) {
            const unsigned pattern = home_dot_digits[now[slot]][row];
            const unsigned changed = full ? 0x7f : pattern ^ home_dot_digits[old[slot]][row];
            for (int col = 0; col < COLS; ++col) {
                const unsigned bit = 1u << (COLS - 1 - col);
                if (!(changed & bit)) continue;
                const int x = first_x + ((slot % 2) * (COLS + GAP) + col) * pitch;
                const int y = first_y + ((slot / 2) * (ROWS + GAP) + row) * pitch;
                epd_fill_circle(x, y, radius, pattern & bit ? UI_GRAY_BLACK : 0xb0, fb);
                dirty = ui_rect_union(dirty, (EpdRect){x-radius, y-radius, 2*radius+1, 2*radius+1});
            }
        }
    }
    return dirty;
}

#include "dashboard_dot_weather.inc"

static void home_widget_capsule(uint8_t *fb, float x1, float y1, float x2, float y2,
                                float radius, uint8_t ink) {
    const float dx = x2 - x1, dy = y2 - y1, length = dx * dx + dy * dy;
    const float outer = (radius + .5f) * (radius + .5f);
    const float inner = (radius - .5f) * (radius - .5f);
    const int left = (int)floorf(fminf(x1, x2) - radius), right = (int)ceilf(fmaxf(x1, x2) + radius);
    const int top = (int)floorf(fminf(y1, y2) - radius), bottom = (int)ceilf(fmaxf(y1, y2) + radius);
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            const float along = ((x - x1) * dx + (y - y1) * dy) / length;
            const float fraction = fminf(1, fmaxf(0, along));
            const float u = x - x1 - dx * fraction, v = y - y1 - dy * fraction;
            const float distance = u * u + v * v;
            if (distance <= inner) epd_draw_pixel(x, y, ink, fb);
            else if (distance < outer)
                ui_blend_pixel(x, y, ink, (uint8_t)(255 * (outer - distance) / (outer - inner)), fb);
        }
    }
}

static void draw_home_clock_dial(uint8_t *fb, int cx, int cy, float radius) {
    const uint8_t ink = UI_GRAY_BLACK;
    const float inner = radius * .934f - .5f, outer = radius * 1.067f + .5f;
    const float inner_sq = inner * inner, outer_sq = outer * outer;
    for (int y = 0; y <= (int)outer; ++y) {
        const float y_sq = y * y;
        int start = 0;
        // The face is symmetric. Fill its solid center first and shade only the rim.
        if (y_sq <= inner_sq) {
            const int core = (int)sqrtf(inner_sq - y_sq);
            ui_fill_rect_fast((EpdRect){cx - core, cy + y, 2 * core + 1, 1}, ink, fb);
            if (y) ui_fill_rect_fast((EpdRect){cx - core, cy - y, 2 * core + 1, 1}, ink, fb);
            start = core + 1;
        }
        const int end = (int)sqrtf(outer_sq - y_sq);
        for (int x = start; x <= end; ++x) {
            // The 14 lobes share one smooth radial contour and shallow valleys.
            const float lobe = cosf(14 * atan2f((float)y, (float)x));
            const float second = 2 * lobe * lobe - 1;
            const float third = (4 * lobe * lobe - 3) * lobe;
            const float edge = radius * (1 - .0626f * lobe - .00062f * second + .00324f * third);
            const float coverage = edge - sqrtf(x * x + y_sq) + .5f;
            if (coverage <= 0) continue;
            const uint8_t alpha = coverage >= 1 ? 255 : (uint8_t)(255 * coverage + .5f);
            ui_blend_pixel(cx + x, cy + y, ink, alpha, fb);
            if (x) ui_blend_pixel(cx - x, cy + y, ink, alpha, fb);
            if (y) ui_blend_pixel(cx + x, cy - y, ink, alpha, fb);
            if (x && y) ui_blend_pixel(cx - x, cy - y, ink, alpha, fb);
        }
    }
}

static void draw_home_clock_face(uint8_t *fb, EpdRect r, bool background) {
    if (background) ui_fill_round_rect(fb, r, 42, ui_main_module_gray());
    draw_home_clock_dial(fb, r.x + r.width * 523 / 1000, r.y + r.height / 2, r.width * .358f);
}

static void draw_home_clock(uint8_t *fb, EpdRect r, int64_t minute, bool background, bool draw_face) {
    const int cx = r.x + r.width * 523 / 1000, cy = r.y + r.height / 2;
    const float size = r.width * .358f;
    if (draw_face) draw_home_clock_face(fb, r, background);
    if (minute < 0) {
        const int span = (int)size;
        ui_text_box(fb, (EpdRect){cx - span, cy - 28, span * 2, 56}, 24, "未对时",
                    EPD_DRAW_ALIGN_CENTER, true);
        return;
    }
    const int local_minute = (int)((minute + 480) % 720);
    const float hour = local_minute * (6.2831853f / 720);
    const float minutes = (local_minute % 60) * (6.2831853f / 60);
    const float hx = cx + sinf(hour) * size * .438f, hy = cy - cosf(hour) * size * .438f;
    const float mx = cx + sinf(minutes) * size * .55f, my = cy - cosf(minutes) * size * .55f;
    home_widget_capsule(fb, cx, cy, hx, hy, size * .096f, 0xc0);
    const int dot_size = (int)roundf(size * .19f);
    ui_fill_round_rect(fb, (EpdRect){(int)roundf(mx) - dot_size / 2, (int)roundf(my) - dot_size / 2,
                        dot_size, dot_size}, dot_size / 2, 0xd0);
}

static int home_round_clock_size(EpdRect r) {
    return (r.width < r.height ? r.width : r.height) * 83 / 100;
}

static void draw_home_round_clock_face(uint8_t *fb, EpdRect r, bool background) {
    if (background) ui_fill_round_rect(fb, r, 42, ui_main_module_gray());
    const int size = home_round_clock_size(r);
    const int cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    const EpdRect tile = {cx - size / 2, cy - size / 2, size, size};
    ui_fill_round_rect(fb, tile, size / 9, 0x33);
    epd_fill_circle(tile.x + size / 9, tile.y + size / 9, size * 5 / 100, 0x88, fb);
    epd_fill_circle(cx, cy, size * 415 / 1000, UI_GRAY_WHITE, fb);
}

static void draw_home_round_clock(uint8_t *fb, EpdRect r, int64_t minute, bool background, bool draw_face) {
    if (draw_face) draw_home_round_clock_face(fb, r, background);
    const int size = home_round_clock_size(r);
    const int cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    const int radius = size * 415 / 1000;
    if (minute < 0) {
        ui_text_fixed_ink_vc(fb, cx, cy, size / 12, "未对时", EPD_DRAW_ALIGN_CENTER, 0x50);
        return;
    }
    const int local = (int)((minute + 480) % 720);
    const float hour = local * (6.2831853f / 720);
    const float minutes = (local % 60) * (6.2831853f / 60);
    const float hx = sinf(hour) * radius, hy = -cosf(hour) * radius;
    const float mx = sinf(minutes) * radius, my = -cosf(minutes) * radius;
    home_widget_capsule(fb, cx + hx * .62f, cy + hy * .62f, cx + hx * .82f, cy + hy * .82f,
                        radius * .047f, 0x22);
    home_widget_capsule(fb, cx + mx * .47f, cy + my * .47f, cx + mx * .82f, cy + my * .82f,
                        radius * .047f, 0x22);
}

enum { CLOCK_DIGIT_WIDTH = 166, CLOCK_DIGIT_HEIGHT = 210 };
extern const uint8_t home_clock_digits[] asm("_binary_home_clock_digits_bin_start");

static void draw_home_clock_digit_pixel(uint8_t *fb, int x, int y, uint8_t alpha, uint8_t ink) {
    if (alpha) {
        // The intersection stays visible even when adjacent digits share a grayscale.
        const uint8_t layer = ui_read_pixel(fb, x, y) <= 8 ? 0x66 : ink;
        ui_blend_pixel(x, y, layer, alpha, fb);
    }
}

// The embedded clock and weather masks use an offset table followed by zlib frames.
static bool home_widget_inflate_mask(const uint8_t *asset, unsigned frame_count, unsigned frame,
                                     uint8_t *pixels, size_t size, tinfl_decompressor *inflate) {
    const size_t header_size = (frame_count + 1) * sizeof(uint32_t);
    uint32_t offsets[2];
    memcpy(offsets, asset + frame * sizeof(uint32_t), sizeof(offsets));
    size_t input_size = offsets[1] - offsets[0], output_size = size;
    tinfl_init(inflate);
    return tinfl_decompress(inflate, asset + header_size + offsets[0], &input_size, pixels, pixels,
                            &output_size, TINFL_FLAG_PARSE_ZLIB_HEADER |
                            TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) == TINFL_STATUS_DONE &&
           output_size == size;
}

static bool draw_home_clock_digit(uint8_t *fb, int x, int y, unsigned digit, uint8_t ink,
                                  uint8_t *pixels, tinfl_decompressor *inflate) {
    if (!home_widget_inflate_mask(home_clock_digits, 10, digit, pixels,
                                  CLOCK_DIGIT_WIDTH * CLOCK_DIGIT_HEIGHT / 2, inflate)) return false;
    const uint8_t *mask = pixels;
    for (int row = 0; row < CLOCK_DIGIT_HEIGHT; ++row)
        for (int col = 0; col < CLOCK_DIGIT_WIDTH; col += 2) {
            const unsigned packed = *mask++;
            const uint8_t left = (packed >> 4) * 17, right = (packed & 15) * 17;
            draw_home_clock_digit_pixel(fb, x + col, y + row, left, ink);
            draw_home_clock_digit_pixel(fb, x + col + 1, y + row, right, ink);
        }
    return true;
}

static bool home_wide_clock_date(int64_t minute, char *label, size_t capacity) {
    if (minute < 0) return false;
    const time_t timestamp = (minute + 8 * 60) * 60;
    struct tm date;
    if (!gmtime_r(&timestamp, &date)) return false;
    static const char *const weekdays[] = {"日", "一", "二", "三", "四", "五", "六"};
    snprintf(label, capacity, "%d月%d日 周%s", date.tm_mon + 1, date.tm_mday, weekdays[date.tm_wday]);
    return true;
}

static void draw_home_wide_clock(uint8_t *fb, EpdRect r, int64_t minute, bool background) {
    if (background) ui_fill_round_rect(fb, r, 42, ui_main_module_gray());
    const int origins[] = {0, 127, 324, 442};
    const int center_y = r.y + r.height / 2 + 14;
    const int start = r.x + (r.width - origins[3] - CLOCK_DIGIT_WIDTH) / 2;
    const int top = center_y - CLOCK_DIGIT_HEIGHT / 2;
    const int colon_x = start + 310;
    char date[32];
    if (home_wide_clock_date(minute, date, sizeof(date)))
        ui_text_fixed_ink_vc(fb, r.x + r.width / 2, top - 25, 25, date, EPD_DRAW_ALIGN_CENTER, 0x55);
    const int local = minute < 0 ? -1 : (int)((minute + 480) % 1440);
    const int hour24 = local / 60;
    const int hour = app_settings_clock_12h() ? (hour24 + 11) % 12 + 1 : hour24;
    const int digits[] = {hour / 10, hour % 10, local % 60 / 10, local % 10};
    uint8_t *pixels = local >= 0 ? heap_caps_malloc(CLOCK_DIGIT_WIDTH * CLOCK_DIGIT_HEIGHT / 2, MALLOC_CAP_SPIRAM) : NULL;
    tinfl_decompressor *inflate = pixels ? heap_caps_malloc(sizeof(*inflate), MALLOC_CAP_SPIRAM) : NULL;
    for (int i = 0; i < 4; ++i) {
        const int x = start + origins[i];
        const uint8_t ink = (i & 1) ? 0x22 : 0x44;
        if (inflate && draw_home_clock_digit(fb, x, top, digits[i], ink, pixels, inflate)) continue;
        if (local >= 0) {
            char text[] = {(char)('0' + digits[i]), 0};
            ui_text_fixed_ink_vc(fb, x + CLOCK_DIGIT_WIDTH / 2, center_y, 152, text, EPD_DRAW_ALIGN_CENTER, ink);
        } else {
            home_widget_capsule(fb, x + 43, center_y, x + 113, center_y, 14, ink);
        }
    }
    free(inflate);
    free(pixels);
    epd_fill_circle(colon_x, center_y - 39, 17, 0x77, fb);
    epd_fill_circle(colon_x, center_y + 39, 17, 0x77, fb);
}

static void draw_home_weather_icon(uint8_t *fb, int x, int y, int unit, uint8_t code) {
    if (code == 0) {
        epd_fill_circle(x, y, unit * 2 / 3, UI_GRAY_WHITE, fb);
        for (int ray = 0; ray < 8; ++ray) {
            const float angle = ray * .7853982f;
            const float dx = cosf(angle) * unit, dy = sinf(angle) * unit;
            home_widget_capsule(fb, x + dx * .9f, y + dy * .9f, x + dx * 1.25f, y + dy * 1.25f,
                                unit * .09f, UI_GRAY_WHITE);
        }
        return;
    }
    epd_fill_circle(x - unit / 2, y, unit / 2, UI_GRAY_WHITE, fb);
    epd_fill_circle(x, y - unit / 3, unit * 2 / 3, UI_GRAY_WHITE, fb);
    epd_fill_circle(x + unit / 2, y, unit / 2, UI_GRAY_WHITE, fb);
    ui_fill_round_rect(fb, (EpdRect){x - unit, y - unit / 6, 2 * unit, unit * 2 / 3}, unit / 3, UI_GRAY_WHITE);
    if (code >= 51) {
        const bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
        for (int i = -1; i <= 1; ++i) {
            const int drop = x + i * unit / 2;
            if (snow) epd_fill_circle(drop, y + unit, unit / 8, UI_GRAY_WHITE, fb);
            else home_widget_capsule(fb, drop, y + unit * .83f, drop - unit * .14f, y + unit * 1.12f,
                                     unit * .10f, UI_GRAY_WHITE);
        }
    }
}

static void draw_home_weather(uint8_t *fb, EpdRect r, bool paired, bool background) {
    const int cx = r.x + r.width / 2, cy = r.y + r.height / 2 - (paired ? 2 : 6);
    const float shape = r.width * (paired ? 1.13f : 1.f);
    const float offset = shape * .122f;
    if (background) ui_fill_round_rect(fb, r, 42, ui_main_module_gray());
    home_widget_capsule(fb, cx - offset, cy + offset - 8, cx + offset, cy - offset - 8,
                        shape * .269f, UI_GRAY_BLACK);
    const char *place = home_weather_place();
    const int text_x = cx + r.width / 8;
    const bool valid = s_weather.valid && s_weather.revision == app_settings_home_weather_revision();
    int city_px = r.width / 15;
    const char *city_label = *place ? place : "选择城市";
    const int city_width = ui_text_fixed_width_px(city_px, city_label);
    const int city_limit = r.width / 3;
    if (city_width > city_limit) city_px = city_px * city_limit / city_width;
    ui_text_composite_vc(fb, text_x, cy - r.width * 24 / 100, city_px, city_label,
                         EPD_DRAW_ALIGN_CENTER, UI_GRAY_WHITE);
    if (valid) {
        char temperature[12];
        snprintf(temperature, sizeof(temperature), "%d°", s_weather.temperature);
        int px = r.width * 17 / 100;
        const int width = ui_text_fixed_width_px(px, temperature);
        const int limit = r.width * 38 / 100;
        if (width > limit) px = px * limit / width;
        ui_text_composite_vc(fb, text_x, cy - r.width * 12 / 100, px,
                             temperature, EPD_DRAW_ALIGN_CENTER, UI_GRAY_WHITE);
    } else if (*place) {
        ui_text_composite_vc(fb, text_x, cy - r.width * 11 / 100, r.width / 19, home_weather_status(),
                             EPD_DRAW_ALIGN_CENTER, UI_GRAY_WHITE);
    }
    draw_home_weather_icon(fb, cx - r.width / 8, cy + r.width / 12, r.width / 11, valid ? s_weather.code : 2);
}

enum { WEATHER_ICON_SIZE = 256, WEATHER_ICON_BYTES = WEATHER_ICON_SIZE * WEATHER_ICON_SIZE / 2 };
typedef enum {
    WEATHER_ICON_SUN, WEATHER_ICON_CLOUD, WEATHER_ICON_RAIN, WEATHER_ICON_SNOW,
    WEATHER_ICON_THUNDER, WEATHER_ICON_FOG, WEATHER_ICON_UNKNOWN, WEATHER_ICON_COUNT
} weather_icon_t;

// The reference's full-resolution grayscale masks, with the source shadow removed.
extern const uint8_t home_weather_icons_packed[] asm("_binary_home_weather_icons_packed_bin_start");

static weather_icon_t home_weather_wide_icon(bool valid) {
    if (!valid) return WEATHER_ICON_UNKNOWN;
    if (strstr(s_weather.condition, "雷")) return WEATHER_ICON_THUNDER;
    if (strstr(s_weather.condition, "雾") || strstr(s_weather.condition, "霾")) return WEATHER_ICON_FOG;
    if (s_weather.code == 73) return WEATHER_ICON_SNOW;
    if (s_weather.code == 61) return WEATHER_ICON_RAIN;
    return s_weather.code == 0 ? WEATHER_ICON_SUN : WEATHER_ICON_CLOUD;
}

static unsigned weather_icon_alpha(const uint8_t *mask, int x, int y) {
    const unsigned packed = mask[y * (WEATHER_ICON_SIZE / 2) + x / 2];
    return (x & 1) ? packed & 15 : packed >> 4;
}

static void draw_home_weather_illustration(uint8_t *fb, int x, int y, int size, weather_icon_t icon) {
    uint8_t *mask = heap_caps_malloc(WEATHER_ICON_BYTES, MALLOC_CAP_SPIRAM);
    tinfl_decompressor *inflate = mask ? heap_caps_malloc(sizeof(*inflate), MALLOC_CAP_SPIRAM) : NULL;
    const bool ready = inflate && home_widget_inflate_mask(home_weather_icons_packed, WEATHER_ICON_COUNT,
                                                            icon, mask, WEATHER_ICON_BYTES, inflate);
    free(inflate);
    if (!ready) {
        free(mask);
        return;
    }
    const int step = ((WEATHER_ICON_SIZE - 1) << 8) / (size - 1);
    for (int v = 0; v < size; ++v) {
        const int iy = v * step >> 8, fy = v * step & 255;
        const int ny = iy < WEATHER_ICON_SIZE - 1 ? iy + 1 : iy;
        for (int u = 0; u < size; ++u) {
            const int ix = u * step >> 8, fx = u * step & 255;
            const int nx = ix < WEATHER_ICON_SIZE - 1 ? ix + 1 : ix;
            const unsigned a = weather_icon_alpha(mask, ix, iy) * (256 - fx) + weather_icon_alpha(mask, nx, iy) * fx;
            const unsigned b = weather_icon_alpha(mask, ix, ny) * (256 - fx) + weather_icon_alpha(mask, nx, ny) * fx;
            const uint8_t alpha = ((a * (256 - fy) + b * fy) * 17 + 32768) >> 16;
            if (alpha) ui_blend_pixel(x + u, y + v, 0x55, alpha, fb);
        }
    }
    free(mask);
}

static void draw_home_weather_wide(uint8_t *fb, EpdRect r, bool background) {
    if (background) ui_fill_round_rect_aa(fb, r, 42, ui_main_module_gray());
    const bool valid = s_weather.valid && s_weather.revision == app_settings_home_weather_revision();
    const int split = r.x + r.width * 59 / 100;
    const int icon_size = 266;
    draw_home_weather_illustration(fb, r.x + (split - r.x - icon_size) / 2,
                                  r.y + (r.height - icon_size) / 2, icon_size, home_weather_wide_icon(valid));
    ui_fill_rect_fast((EpdRect){split, r.y + 65, 2, r.height - 130}, 0xc0, fb);

    const int x = split + 39;
    const int text_width = r.x + r.width - 24 - x;
    const char *place = home_weather_place();
    const app_weather_location_t *location = app_settings_home_weather_location();
    if (*place) {
        char label[sizeof(location->city) + sizeof(location->county) + 8];
        if (location->county[0])
            snprintf(label, sizeof(label), "%s · %s", location->city, location->county);
        else
            snprintf(label, sizeof(label), "%s", place);
        int size = 24;
        const int width = ui_text_fixed_width_px(size, label);
        if (width > text_width) size = size * text_width / width;
        ui_text_composite_vc(fb, x, r.y + 42, size, label, EPD_DRAW_ALIGN_LEFT, 0x44);
    }
    char temperature[12] = "--";
    if (valid) snprintf(temperature, sizeof(temperature), "%d", s_weather.temperature);
    const int number_limit = text_width - ui_text_fixed_width_px(35, "°C") - 8;
    int number_px = 102;
    int width = ui_text_fixed_width_px(number_px, temperature);
    if (width > number_limit) {
        number_px = number_px * number_limit / width;
        width = ui_text_fixed_width_px(number_px, temperature);
    }
    ui_text_composite_vc(fb, x, r.y + 108, number_px, temperature, EPD_DRAW_ALIGN_LEFT, 0x33);
    ui_text_composite_vc(fb, x + 1, r.y + 108, number_px, temperature, EPD_DRAW_ALIGN_LEFT, 0x33);
    ui_text_composite_vc(fb, x + width + 8, r.y + 81, 35, "°C", EPD_DRAW_ALIGN_LEFT, 0x44);

    const char *condition = valid ? s_weather.condition : !*place ? "点击选择城市" : home_weather_status();
    int condition_px = 25;
    const int condition_width = ui_text_fixed_width_px(condition_px, condition);
    if (condition_width > text_width) condition_px = condition_px * text_width / condition_width;
    ui_text_composite_vc(fb, x, r.y + 193, condition_px, condition, EPD_DRAW_ALIGN_LEFT, 0x44);
    if (!valid) return;
    int updated_y = r.y + 227;
    if (s_weather.aqi_valid) {
        char air[28];
        snprintf(air, sizeof(air), "空气质量 %d", s_weather.aqi);
        ui_text_composite_vc(fb, x, r.y + 227, 23, air, EPD_DRAW_ALIGN_LEFT, 0x44);
        updated_y = r.y + 260;
        if (s_weather.air_quality[0]) {
            const int badge = ui_text_fixed_width_px(19, s_weather.air_quality) + 18;
            const EpdRect box = {x, r.y + 250, badge, 28};
            ui_fill_round_rect_aa(fb, box, 5, 0x60);
            ui_text_composite_vc(fb, box.x + badge / 2, box.y + box.height / 2, 19, s_weather.air_quality,
                                 EPD_DRAW_ALIGN_CENTER, UI_GRAY_WHITE);
            updated_y = r.y + 299;
        }
    }
    if (s_weather.observed_at[0]) {
        char updated[40];
        snprintf(updated, sizeof(updated), "%s %s", ui_tr("更新于"), s_weather.observed_at);
        ui_text_composite_vc(fb, x, updated_y, 17, updated, EPD_DRAW_ALIGN_LEFT, 0x66);
    }
}

static EpdRect home_widget_layout_button(home_layout_t layout) {
    return (EpdRect){36 + layout * 312, 166, 300, 63};
}
static EpdRect home_widget_element_button(int slot, home_element_t element) {
    return (EpdRect){36, 300 + slot * 235 + (element - HOME_ELEMENT_COVER) * 61, 240, 51};
}
static EpdRect home_widget_preview_card(void) {
    EpdRect card = s_widget_preview;
    if (home_widget_has(s_widget_draft, HOME_ELEMENT_CLOCK) && home_widget_has(s_widget_draft, HOME_ELEMENT_WEATHER))
        card.height = 425;
    return card;
}
static int home_widget_style_count(home_element_t element) {
    const bool pair = home_widget_pair(s_widget_draft);
    if (element == HOME_ELEMENT_CLOCK) return pair ? HOME_CLOCK_WIDE : HOME_CLOCK_STYLE_COUNT;
    return pair ? HOME_WEATHER_WIDE : HOME_WEATHER_STYLE_COUNT;
}
static EpdRect home_widget_style_button(home_element_t element, int index, int count) {
    const bool right = element == HOME_ELEMENT_WEATHER && home_widget_has(s_widget_draft, HOME_ELEMENT_CLOCK);
    const int gap = 8;
    const int width = ((right ? s_widget_preview.width : 240) - (count - 1) * gap) / count;
    const int x = (right ? s_widget_preview.x : 36) + index * (width + gap);
    return (EpdRect){x, home_widget_pair(s_widget_draft) ? 775 : 544, width, 51};
}
static home_weather_style_t home_widget_weather_style(void) {
    if (s_widget_draft == APP_HOME_WIDGET_WEATHER_WIDE) return HOME_WEATHER_WIDE;
    return s_widget_draft_dot_weather ? HOME_WEATHER_DOT : HOME_WEATHER_STANDARD;
}
static void home_widget_select_weather_style(home_weather_style_t style) {
    if (style == HOME_WEATHER_WIDE) {
        s_widget_draft = APP_HOME_WIDGET_WEATHER_WIDE;
        return;
    }
    if (s_widget_draft == APP_HOME_WIDGET_WEATHER_WIDE) s_widget_draft = APP_HOME_WIDGET_WEATHER;
    s_widget_draft_dot_weather = style == HOME_WEATHER_DOT;
}
static const char *home_element_name(home_element_t element) {
    static const char *const names[] = {"", "书籍封面", "时钟", "天气"};
    return names[element];
}
static void draw_home_widget_choice(uint8_t *fb, EpdRect box, const char *name, bool active) {
    ui_fill_round_rect(fb, box, 22, active ? UI_GRAY_BLACK : ui_main_module_gray());
    ui_text_box(fb, (EpdRect){box.x + 8, box.y, box.width - 16, box.height}, 23,
                name, EPD_DRAW_ALIGN_CENTER, active);
}
static void draw_home_widget_menu(uint8_t *fb) {
    ui_text_fixed_vc(fb, 342, 113, 36, s_widget_menu == HOME_WIDGET_CITIES ? "天气城市" : "首页组件",
                     EPD_DRAW_ALIGN_CENTER, false);
    if (s_widget_menu != HOME_WIDGET_CITIES) {
        const bool pair = home_widget_pair(s_widget_draft);
        const home_layout_t layout = home_widget_layout_for(s_widget_draft);
        static const char *const layouts[] = {"单组件 · 居中", "双组件 · 并排"};
        for (home_layout_t item = HOME_LAYOUT_SINGLE; item < HOME_LAYOUT_COUNT; ++item)
            draw_home_widget_choice(fb, home_widget_layout_button(item), layouts[item], layout == item);
        for (int slot = 0; slot < (pair ? 2 : 1); ++slot) {
            ui_text_fixed_vc(fb, 36, 271 + slot * 235, 25, pair ? (slot ? "右侧" : "左侧") : "居中组件",
                             EPD_DRAW_ALIGN_LEFT, false);
            for (home_element_t item = HOME_ELEMENT_COVER; item <= HOME_ELEMENT_WEATHER; ++item)
                draw_home_widget_choice(fb, home_widget_element_button(slot, item), home_element_name(item),
                                        s_widget_elements[s_widget_draft][slot] == item);
        }
        for (home_element_t item = HOME_ELEMENT_CLOCK; item <= HOME_ELEMENT_WEATHER; ++item) {
            if (!home_widget_has(s_widget_draft, item)) continue;
            static const char *const clock_labels[] = {"花边", "圆盘", "点阵", "宽版"};
            static const char *const weather_labels[] = {"标准", "点阵", "宽版"};
            const bool clock = item == HOME_ELEMENT_CLOCK;
            const int count = home_widget_style_count(item);
            const int active = clock ? (int)home_widget_clock_style(s_widget_draft, s_widget_draft_clock)
                                     : (int)home_widget_weather_style();
            const char *const *labels = clock ? clock_labels : weather_labels;
            const EpdRect first = home_widget_style_button(item, 0, count);
            ui_text_fixed_vc(fb, first.x, first.y - 27, 25, clock ? "时钟样式" : "天气样式",
                             EPD_DRAW_ALIGN_LEFT, false);
            for (int i = 0; i < count; ++i)
                draw_home_widget_choice(fb, home_widget_style_button(item, i, count), labels[i], active == i);
        }
        ui_text_fixed_vc(fb, s_widget_preview.x, 271, 25, "首页预览", EPD_DRAW_ALIGN_LEFT, false);

        ui_fill_round_rect(fb, s_widget_background, 22, ui_main_module_gray());
        ui_text_fixed_vc(fb, 59, s_widget_background.y + s_widget_background.height / 2, 26,
                         "显示底色", EPD_DRAW_ALIGN_LEFT, false);
        const EpdRect track = {550, s_widget_background.y + 10, 72, 40};
        ui_fill_round_rect(fb, track, 20, s_widget_draft_background ? UI_GRAY_BLACK : UI_MAIN_CONTROL_GRAY);
        epd_fill_circle(track.x + (s_widget_draft_background ? 52 : 20), track.y + 20, 16, UI_GRAY_WHITE, fb);

        if (home_widget_has(s_widget_draft, HOME_ELEMENT_WEATHER)) {
            const char *place = home_weather_place();
            char label[64];
            snprintf(label, sizeof(label), "天气城市  %s", *place ? place : "未选择");
            draw_home_widget_choice(fb, s_widget_city_button, label, false);
        }
        draw_home_widget_choice(fb, s_widget_apply, "应用", true);
    }
    if (s_widget_notice && s_widget_menu != HOME_WIDGET_CITIES)
        ui_text_fixed_vc(fb, 342, 1017, 20, s_widget_notice, EPD_DRAW_ALIGN_CENTER, false);
}

typedef struct {
    size_t capacity, length;
    bool overflow;
    char body[];
} home_weather_response_t;

static esp_err_t home_weather_http_event(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) return ESP_OK;
    home_weather_response_t *response = event->user_data;
    const size_t length = event->data_len;
    if (length >= response->capacity - response->length) {
        response->overflow = true;
        return ESP_OK;
    }
    memcpy(response->body + response->length, event->data, length);
    response->length += length;
    return ESP_OK;
}

enum { HOME_CITY_MATCH_LIMIT = 6 };
typedef struct {
    app_weather_location_t places[HOME_CITY_MATCH_LIMIT];
    unsigned count;
    unsigned exact_count;
    bool more;
} home_city_matches_t;
typedef struct {
    app_weather_location_t place;
    unsigned code;
    char pinyin[64];
} home_city_entry_t;

// The embedded China Weather city table is losslessly packed for the 4 MiB PICO slot.
extern const uint8_t weather_city_codes_packed[] asm("_binary_weather_city_codes_packed_bin_start");

static char *home_city_table(void) {
    uint32_t length;
    memcpy(&length, weather_city_codes_packed, sizeof(length));
    if (!length || length > 256 * 1024) return NULL;
    char *table = heap_caps_malloc(length, MALLOC_CAP_SPIRAM);
    tinfl_decompressor *inflate = table ? heap_caps_malloc(sizeof(*inflate), MALLOC_CAP_SPIRAM) : NULL;
    const bool valid = inflate && home_widget_inflate_mask(weather_city_codes_packed + sizeof(length),
        1, 0, (uint8_t *)table, length, inflate) && table[length - 1] == '\0';
    free(inflate);
    if (valid) return table;
    free(table);
    return NULL;
}
#if defined(ESP_PLATFORM) && KIIKO_BOARD_METALIO47
#include "esp_attr.h"
static EXT_RAM_BSS_ATTR home_city_matches_t s_city_matches;
#else
static home_city_matches_t s_city_matches;
#endif
static char s_city_query[sizeof(((app_weather_location_t *)0)->city)];
static ui_text_edit_t s_city_input;
static ui_keyboard_update_t s_city_input_update;

static bool home_city_field(const char **cursor, const char *end, char *out, size_t capacity) {
    const char *separator = memchr(*cursor, '\t', end - *cursor);
    if (!separator || (size_t)(separator - *cursor) >= capacity) return false;
    const size_t length = separator - *cursor;
    memcpy(out, *cursor, length);
    out[length] = 0;
    *cursor = separator + 1;
    return true;
}

static bool home_city_next(const char **cursor, home_city_entry_t *entry) {
    while (**cursor) {
        const char *row = *cursor;
        const char *end = strchr(row, '\n');
        if (!end) return false;
        *cursor = end + 1;
        if (*row == '#' || end - row <= 9) continue;
        char *code_end;
        const unsigned long code = strtoul(row, &code_end, 10);
        if (code < 101010000 || code > 101349999 || code_end != row + 9 || *code_end != '\t')
            continue;
        const char *field = code_end + 1;
        if (!home_city_field(&field, end, entry->place.province, sizeof(entry->place.province)) ||
            !home_city_field(&field, end, entry->place.city, sizeof(entry->place.city)) ||
            !home_city_field(&field, end, entry->place.county, sizeof(entry->place.county)))
            continue;
        const size_t length = end - field;
        if (length >= sizeof(entry->pinyin)) continue;
        memcpy(entry->pinyin, field, length);
        entry->pinyin[length] = 0;
        entry->code = (unsigned)code;
        return true;
    }
    return false;
}

static const char *const s_city_suffixes[] = {
    "特别行政区", "维吾尔自治区", "壮族自治区", "回族自治区", "自治区",
    "自治州", "自治县", "新区", "地区", "省", "市", "区", "县", "旗",
};

static size_t home_city_name_length(const char *name) {
    const size_t length = strlen(name);
    for (unsigned i = 0; i < sizeof(s_city_suffixes) / sizeof(*s_city_suffixes); ++i) {
        const size_t suffix = strlen(s_city_suffixes[i]);
        if (length > suffix && !memcmp(name + length - suffix, s_city_suffixes[i], suffix))
            return length - suffix;
    }
    return length;
}

static bool home_city_name_equal(const char *a, const char *b) {
    const size_t size = home_city_name_length(a);
    return size == home_city_name_length(b) && !strncmp(a, b, size);
}

static bool home_city_same(const app_weather_location_t *a, const app_weather_location_t *b) {
    return !strcmp(a->province, b->province) &&
        !strcmp(a->city, b->city) && !strcmp(a->county, b->county);
}

enum { HOME_CITY_EXACT, HOME_CITY_PREFIX, HOME_CITY_PARTIAL, HOME_CITY_NO_MATCH };

static void home_city_compact_query(const char *input, char *out, bool remove_suffixes) {
    while (*input) {
        size_t skip = 0;
        if (strchr(" \t\r\n-/.'", *input)) skip = 1;
        else if (!strncmp(input, "·", sizeof("·") - 1)) skip = sizeof("·") - 1;
        else if (!strncmp(input, "　", sizeof("　") - 1)) skip = sizeof("　") - 1;
        else if (remove_suffixes) {
            for (unsigned i = 0; i < sizeof(s_city_suffixes) / sizeof(*s_city_suffixes); ++i) {
                const size_t length = strlen(s_city_suffixes[i]);
                if (!strncmp(input, s_city_suffixes[i], length)) {
                    skip = length;
                    break;
                }
            }
        }
        if (skip) input += skip;
        else {
            const char byte = *input++;
            *out++ = byte >= 'A' && byte <= 'Z' ? byte + ('a' - 'A') : byte;
        }
    }
    *out = 0;
}

static unsigned home_city_match_name(const char *name, const char *query) {
    const size_t length = strlen(query);
    if (!length) return HOME_CITY_NO_MATCH;
    if (!strcmp(name, query)) return HOME_CITY_EXACT;
    if (!strncmp(name, query, length)) return HOME_CITY_PREFIX;
    return strstr(name, query) ? HOME_CITY_PARTIAL : HOME_CITY_NO_MATCH;
}

static unsigned home_city_rank(const home_city_entry_t *entry, const char *query, const char *plain) {
    const app_weather_location_t *place = &entry->place;
    const char *name = place->county[0] ? place->county : place->city;
    if (!strcmp(name, query) || home_city_name_equal(name, query) ||
        !strcasecmp(entry->pinyin, query)) return HOME_CITY_EXACT;
    const char *match = strstr(entry->pinyin, query);
    unsigned rank = match == entry->pinyin ? HOME_CITY_PREFIX :
        match ? HOME_CITY_PARTIAL : HOME_CITY_NO_MATCH;
    const unsigned name_rank = home_city_match_name(name, query);
    if (name_rank < rank) rank = name_rank;

    char qualified[sizeof(*place) + 1];
    const int city = (int)home_city_name_length(place->city);
    const int district = (int)home_city_name_length(place->county);
    snprintf(qualified, sizeof(qualified), "%.*s%.*s", city, place->city, district, place->county);
    // A bare city name selects its own station. District names can also be scoped with city/province.
    if (strcmp(qualified, place->city) || strcmp(place->province, place->city)) {
        const unsigned city_rank = home_city_match_name(qualified, plain);
        if (city_rank < rank) rank = city_rank;
    }
    if (strcmp(place->province, place->city)) {
        snprintf(qualified, sizeof(qualified), "%.*s%.*s%.*s",
                 (int)home_city_name_length(place->province), place->province, city, place->city,
                 district, place->county);
        const unsigned province_rank = home_city_match_name(qualified, plain);
        if (province_rank < rank) rank = province_rank;
    }
    return rank;
}

static bool home_city_lookup(const char *query, home_city_matches_t *matches) {
    *matches = (home_city_matches_t){0};
    char compact[sizeof(s_city_query)], plain[sizeof(s_city_query)];
    if (strnlen(query, sizeof(compact)) >= sizeof(compact)) return false;
    home_city_compact_query(query, compact, false);
    if (!compact[0]) return true;
    home_city_compact_query(compact, plain, true);
    char *table = home_city_table();
    if (!table) return false;
    uint8_t ranks[HOME_CITY_MATCH_LIMIT];
    const char *cursor = table;
    home_city_entry_t entry;
    while (home_city_next(&cursor, &entry)) {
        const unsigned rank = home_city_rank(&entry, compact, plain);
        if (rank == HOME_CITY_NO_MATCH) continue;
        if (rank == HOME_CITY_EXACT) ++matches->exact_count;
        const uint8_t score = (uint8_t)(rank * 2u + (entry.place.county[0] != 0 ? 1u : 0u));
        unsigned index = 0;
        while (index < matches->count && ranks[index] <= score) ++index;
        if (matches->count == HOME_CITY_MATCH_LIMIT) matches->more = true;
        if (index == HOME_CITY_MATCH_LIMIT) continue;
        if (matches->count < HOME_CITY_MATCH_LIMIT) ++matches->count;
        const size_t tail = matches->count - index - 1;
        memmove(matches->places + index + 1, matches->places + index, tail * sizeof(*matches->places));
        memmove(ranks + index + 1, ranks + index, tail * sizeof(*ranks));
        matches->places[index] = entry.place;
        ranks[index] = score;
    }
    free(table);
    return true;
}

static unsigned home_weather_city_code(const app_weather_location_t *place) {
    char *table = home_city_table();
    if (!table) return 0;
    const char *cursor = table;
    home_city_entry_t entry;
    unsigned inferred = 0, best_rank = 0;
    bool ambiguous = false;
    // Resolve existing settings by name so changing sources needs no NVS migration.
    while (home_city_next(&cursor, &entry)) {
        if (home_city_same(&entry.place, place)) {
            inferred = entry.code;
            ambiguous = false;
            break;
        }
        if (!home_city_name_equal(entry.place.province, place->province) ||
            !home_city_name_equal(entry.place.county, place->county)) continue;
        const unsigned rank = home_city_name_equal(entry.place.city, place->city) ? 2 : place->county[0] ? 1 : 0;
        if (!rank) continue;
        if (rank > best_rank) {
            inferred = entry.code;
            best_rank = rank;
            ambiguous = false;
        } else if (rank == best_rank) {
            ambiguous = true;
        }
    }
    free(table);
    return ambiguous ? 0 : inferred;
}

static bool home_weather_number(const cJSON *item, double min, double max, double *number) {
    const char *text = cJSON_GetStringValue(item);
    double value;
    if (text) {
        char *end;
        value = strtod(text, &end);
        if (end == text || *end) return false;
    } else if (cJSON_IsNumber(item)) {
        value = item->valuedouble;
    } else {
        return false;
    }
    if (!(value >= min && value <= max)) return false;
    *number = value;
    return true;
}

static const char *home_weather_air_quality(int aqi) {
    // HJ 633: grades end at 50, 100, 150, 200 and 300.
    static const int limits[] = {50, 100, 150, 200, 300};
    static const char *const names[] = {"优", "良", "轻度污染", "中度污染", "重度污染", "严重污染"};
    unsigned grade = 0;
    while (grade < sizeof(limits) / sizeof(limits[0]) && aqi > limits[grade]) ++grade;
    return names[grade];
}

static void home_weather_observed_at(const cJSON *json, home_weather_result_t *result) {
    const char *date = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "date"));
    const char *time = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "time"));
    unsigned month, day, hour, minute;
    if (date && time && sscanf(date, "%2u月%2u日", &month, &day) == 2 &&
        sscanf(time, "%2u:%2u", &hour, &minute) == 2 &&
        month >= 1 && month <= 12 && day >= 1 && day <= 31 && hour < 24 && minute < 60)
        snprintf(result->observed_at, sizeof(result->observed_at), "%02u/%02u %02u:%02u",
                 month, day, hour, minute);
}

static const char *home_weather_skip_space(const char *cursor, const char *end) {
    while (cursor < end && strchr(" \t\r\n", *cursor)) ++cursor;
    return cursor;
}

static bool home_weather_parse(const char *body, size_t length, const char *station,
                               home_weather_result_t *result) {
    static const char assignment[] = "var dataSK";
    if (!body || !length || memchr(body, '\0', length)) return false;
    const char *end = body + length;
    const char *value = body;
    if (length >= 3 && !memcmp(value, "\xef\xbb\xbf", 3)) value += 3;
    value = home_weather_skip_space(value, end);
    const size_t prefix_length = sizeof(assignment) - 1;
    if ((size_t)(end - value) <= prefix_length || memcmp(value, assignment, prefix_length))
        return false;
    value = home_weather_skip_space(value + prefix_length, end);
    if (value == end || *value++ != '=') return false;

    const char *json_end;
    cJSON *json = cJSON_ParseWithLengthOpts(value, end - value, &json_end, false);
    if (!cJSON_IsObject(json)) {
        cJSON_Delete(json);
        return false;
    }
    const char *tail = home_weather_skip_space(json_end, end);
    if (tail < end && *tail == ';') tail = home_weather_skip_space(tail + 1, end);
    const char *city = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "city"));
    const char *condition = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "weather"));
    double temperature;
    const bool valid = tail == end && city && !strcmp(city, station) && condition &&
        condition[strspn(condition, " ")] && !strpbrk(condition, "\r\n\t<>") &&
        home_weather_number(cJSON_GetObjectItemCaseSensitive(json, "temp"), -100, 70, &temperature);
    if (valid) {
        result->temperature = (int)lround(temperature);
        snprintf(result->condition, sizeof(result->condition), "%s",
                 strlen(condition) < sizeof(result->condition) ? condition : "天气");
        if (strstr(condition, "雪")) result->code = 73;
        else if (strstr(condition, "雨") || strstr(condition, "冰雹")) result->code = 61;
        else result->code = !strcmp(condition, "晴") ? 0 : 2;
        double aqi;
        if (home_weather_number(cJSON_GetObjectItemCaseSensitive(json, "aqi"), 0, 500, &aqi)) {
            result->aqi = (int)lround(aqi);
            result->aqi_valid = true;
            snprintf(result->air_quality, sizeof(result->air_quality), "%s", home_weather_air_quality(result->aqi));
        }
        home_weather_observed_at(json, result);
    }
    cJSON_Delete(json);
    return valid;
}

static home_weather_response_t *home_weather_http_get(const char *url, size_t capacity) {
#if KIIKO_S31_SINGLE_READER
    home_weather_response_t *response = heap_caps_calloc(1, sizeof(*response) + capacity,
                                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    home_weather_response_t *response = calloc(1, sizeof(*response) + capacity);
#endif
    if (!response) return NULL;
    response->capacity = capacity;
    const esp_http_client_config_t config = {.url = url, .timeout_ms = 8000, .buffer_size = 2048,
        .user_agent = "Mozilla/5.0 (compatible; KiikoRead/1.0)", .event_handler = home_weather_http_event,
        .user_data = response, .disable_auto_redirect = true, .crt_bundle_attach = esp_crt_bundle_attach};
    bool ready = false;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client) {
        if (esp_http_client_set_header(client, "Referer", "https://www.weather.com.cn/") == ESP_OK) {
            const esp_err_t error = esp_http_client_perform(client);
            const int status = esp_http_client_get_status_code(client);
            ready = error == ESP_OK && status == 200 &&
                esp_http_client_is_complete_data_received(client) &&
                response->length > 0 && !response->overflow;
#if KIIKO_S31_SINGLE_READER
            if (!ready)
                ESP_LOGW("home_weather", "request failed: HTTP=%d result=%s bytes=%u",
                         status, esp_err_to_name(error), (unsigned)response->length);
#endif
        }
        esp_http_client_cleanup(client);
    }
    if (ready) return response;
    free(response);
    return NULL;
}

static void home_weather_worker(void *argument) {
    home_weather_result_t result = {.revision = (uintptr_t)argument};
    const unsigned code = home_weather_city_code(&s_weather_job_location);
    if (code) {
        char station[16], url[96];
        snprintf(station, sizeof(station), "%u", code);
        snprintf(url, sizeof(url), "https://d1.weather.com.cn/sk_2d/%s.html", station);
        for (int attempt = 0; attempt < 2 && !result.valid; ++attempt) {
            if (attempt) vTaskDelay(pdMS_TO_TICKS(300));
            home_weather_response_t *response = home_weather_http_get(url, 4096);
            if (response)
                result.valid = home_weather_parse(response->body, response->length, station, &result);
            free(response);
        }
    }
#if KIIKO_S31_SINGLE_READER
    ESP_LOGI("home_weather", "observation %s", result.valid ? "accepted" : "unavailable");
#endif
    portENTER_CRITICAL(&s_weather_lock);
    s_weather_job_result = result;
    s_weather_job_done = true;
    portEXIT_CRITICAL(&s_weather_lock);
    vTaskDelete(NULL);
}

static bool home_weather_valid_time(int64_t seconds) {
    return seconds >= 1704067200 && seconds <= 4102444799LL;
}

static bool home_weather_read_cache(home_weather_cache_t *cache) {
    nvs_handle_t handle;
    if (nvs_open(KIIKO_BOARD_SETTINGS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return false;
    size_t size = sizeof(*cache);
    const esp_err_t err = nvs_get_blob(handle, s_weather_cache_key, cache, &size);
    nvs_close(handle);
    return err == ESP_OK && size == sizeof(*cache) && cache->version == HOME_WEATHER_CACHE_VERSION &&
        memchr(cache->location.province, 0, sizeof(cache->location.province)) &&
        memchr(cache->location.city, 0, sizeof(cache->location.city)) &&
        memchr(cache->location.county, 0, sizeof(cache->location.county)) &&
        home_city_same(&cache->location, &s_weather_location) && cache->weather.valid &&
        memchr(cache->weather.condition, 0, sizeof(cache->weather.condition)) &&
        memchr(cache->weather.air_quality, 0, sizeof(cache->weather.air_quality)) &&
        memchr(cache->weather.observed_at, 0, sizeof(cache->weather.observed_at));
}

static void home_weather_write_cache(const home_weather_result_t *weather) {
    const int64_t seconds = time(NULL);
    const home_weather_cache_t cache = {
        .version = HOME_WEATHER_CACHE_VERSION,
        .fetched_at = home_weather_valid_time(seconds) ? seconds : 0,
        .location = s_weather_location,
        .weather = *weather,
    };
    nvs_handle_t handle;
    if (nvs_open(KIIKO_BOARD_SETTINGS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_blob(handle, s_weather_cache_key, &cache, sizeof(cache)) == ESP_OK)
        (void)nvs_commit(handle);
    nvs_close(handle);
}

static bool home_weather_sync_selection(int64_t now) {
    const uint32_t revision = app_settings_home_weather_revision();
    const app_weather_location_t *location = app_settings_home_weather_location();
    if (revision == s_weather_schedule_revision && home_city_same(location, &s_weather_location))
        return false;

    s_weather_schedule_revision = revision;
    s_weather_location = *location;
    s_weather.valid = false;
    s_weather_due_ms = now;
    s_weather_expires_ms = 0;
    s_weather_next_attempt = 0;
    s_weather_connecting = false;
    s_weather_state = HOME_WEATHER_OFFLINE;

    home_weather_cache_t cache;
    if (!location->province[0] || !home_weather_read_cache(&cache)) return true;
    const int64_t seconds = time(NULL);
    const bool age_known = home_weather_valid_time(seconds) &&
        home_weather_valid_time(cache.fetched_at) && seconds >= cache.fetched_at;
    const int64_t age_ms = age_known ? (seconds - cache.fetched_at) * 1000 : 0;
    if (age_ms >= HOME_WEATHER_EXPIRY_MS) return true;
    s_weather = cache.weather;
    s_weather.revision = revision;
    s_weather_state = HOME_WEATHER_READY;
    s_weather_expires_ms = now + HOME_WEATHER_EXPIRY_MS - age_ms;
    if (age_known && age_ms < HOME_WEATHER_REFRESH_MS)
        s_weather_due_ms = now + HOME_WEATHER_REFRESH_MS - age_ms;
    return true;
}

static void home_weather_fetch(int64_t now, uint32_t revision) {
    s_weather_state = HOME_WEATHER_WAITING;
    s_weather_job_location = s_weather_location;
    s_weather_job_pending = xTaskCreate(home_weather_worker, "home_weather", 8192,
                                        (void *)(uintptr_t)revision, 2, NULL) == pdPASS;
    if (!s_weather_job_pending) {
        s_weather_state = HOME_WEATHER_FAILED;
        s_weather_next_attempt = now + HOME_WEATHER_RETRY_MS;
    }
}

static bool home_weather_tick(int64_t now, bool active, bool allow_start, bool force) {
    const home_weather_state_t previous = s_weather_state;
    bool changed = home_weather_sync_selection(now);
    const uint32_t revision = s_weather_schedule_revision;
    portENTER_CRITICAL(&s_weather_lock);
    const bool done = s_weather_job_done;
    const home_weather_result_t result = s_weather_job_result;
    s_weather_job_done = false;
    portEXIT_CRITICAL(&s_weather_lock);
    if (done) {
        s_weather_job_pending = false;
        if (result.revision == revision && home_city_same(&s_weather_job_location, &s_weather_location)) {
            if (result.valid) {
                s_weather = result;
                s_weather_due_ms = now + HOME_WEATHER_REFRESH_MS;
                s_weather_expires_ms = now + HOME_WEATHER_EXPIRY_MS;
                s_weather_next_attempt = 0;
                home_weather_write_cache(&s_weather);
                changed = true;
            } else {
                s_weather_next_attempt = now + HOME_WEATHER_RETRY_MS;
            }
            s_weather_state = result.valid ? HOME_WEATHER_READY : HOME_WEATHER_FAILED;
        }
    }
    if (s_weather.valid && now >= s_weather_expires_ms) {
        s_weather.valid = false;
        changed = true;
    }
    if (!active || !s_weather_location.province[0]) {
        s_weather_connecting = false;
        return changed;
    }
    if (s_weather_job_pending) return changed || s_weather_state != previous;
    if (!s_weather_connecting && (!allow_start ||
        (!force && (now < s_weather_due_ms || now < s_weather_next_attempt))))
        return changed || s_weather_state != previous;

    read_pico_transfer_status_t network;
    read_pico_transfer_get_status(&network);
    const bool online = network.network_ready && network.mode == READ_PICO_TRANSFER_MODE_STA;
    if (s_weather_connecting) {
        if (online) {
            s_weather_connecting = false;
            home_weather_fetch(now, revision);
        } else if (!network.wifi_enabled || network.state != READ_PICO_TRANSFER_STARTING) {
            s_weather_connecting = false;
            s_weather_state = HOME_WEATHER_FAILED;
            s_weather_next_attempt = now + HOME_WEATHER_RETRY_MS;
        }
        return changed || s_weather_state != previous;
    }
    if (online) {
        home_weather_fetch(now, revision);
        return changed || s_weather_state != previous;
    }
    if (network.wifi_enabled && network.mode == READ_PICO_TRANSFER_MODE_STA) {
        if (network.state == READ_PICO_TRANSFER_STARTING) {
            s_weather_state = HOME_WEATHER_WAITING;
            s_weather_connecting = true;
            return changed || s_weather_state != previous;
        }
        // 清理已失败或未就绪的滞留 STA 会话，避免“重试”与自动轮询长期卡死。
        if (!read_pico_transfer_try_stop_if_idle()) {
            s_weather_next_attempt = now + HOME_WEATHER_RETRY_MS;
            s_weather_state = HOME_WEATHER_FAILED;
            return changed || s_weather_state != previous;
        }
        read_pico_transfer_get_status(&network);
    }
    if (network.wifi_enabled) {
        s_weather_next_attempt = now + HOME_WEATHER_RETRY_MS;
        s_weather_state = HOME_WEATHER_OFFLINE;
    } else {
        bool configured = false;
        char ssid[33] = {0};
        const read_pico_transfer_cfg_t cfg = {
            .mode = READ_PICO_TRANSFER_MODE_STA, .network_only = true, .weather_only = true,
        };
        if (read_pico_transfer_get_saved_wifi(ssid, &configured) != ESP_OK || !configured) {
            s_weather_next_attempt = now + HOME_WEATHER_RETRY_MS;
            s_weather_state = HOME_WEATHER_OFFLINE;
        } else if (read_pico_transfer_start(&cfg) == ESP_OK) {
            s_weather_state = HOME_WEATHER_WAITING;
            s_weather_connecting = true;
        } else {
            s_weather_next_attempt = now + HOME_WEATHER_RETRY_MS;
            s_weather_state = HOME_WEATHER_FAILED;
        }
    }
    return changed || s_weather_state != previous;
}
