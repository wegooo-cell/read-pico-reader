#include "ui_root_raw.h"

#include <string.h>
#include "esp_heap_caps.h"
#ifdef KIIKO_LOCAL_LATENCY
#include "esp_log.h"
#endif
#include "esp_timer.h"
#include "settings.h"
#include "setup_state.h"
#include "ttf_font.h"
#include "ui_kit.h"
#include "ui_root_style.h"

enum { RAW_SLOTS = 4, RAW_LIMIT = 1408 * 1024, RAW_RESERVE = 1024 * 1024 };
static const uint32_t s_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

// The cache belongs to the UI task. LCD workers only see normal display framebuffers.
typedef struct {
    unsigned id;
    unsigned style[7];
    uint64_t revision;
    EpdRect rect;
} raw_key_t;

static struct {
    raw_key_t key;
    uint8_t *pixels;
    uint32_t last_used;
} s_slots[RAW_SLOTS];
static struct {
    raw_key_t key;
    uint8_t *fb;
    unsigned step;
} s_prime;
static size_t s_allocated;
static uint32_t s_clock;
static int64_t s_next_prime;

unsigned ttf_pico_raster_revision(void);
bool ui_text_pico_system_font(void);

static raw_key_t make_key(const ui_root_raw_art_t *art) {
    return (raw_key_t){
        .id = art->id,
        .revision = art->revision,
        .style = {epd_get_rotation(), epd_width(), epd_height(), app_settings_system_font_size(),
                  app_settings_system_contrast(), ttf_pico_raster_revision(),
                  (unsigned)app_setup_english() | ((unsigned)ui_text_pico_system_font() << 1)},
        .rect = ui_rotate_rect_to_fb(art->area),
    };
}

static bool same_key(const raw_key_t *a, const raw_key_t *b) {
    return a->id == b->id && a->revision == b->revision && !memcmp(a->style, b->style, sizeof(a->style)) &&
        a->rect.x == b->rect.x && a->rect.y == b->rect.y &&
        a->rect.width == b->rect.width && a->rect.height == b->rect.height;
}

static size_t raw_bytes(EpdRect r) {
    return (size_t)(r.width / 2) * r.height;
}

static bool packable(EpdRect r) {
    return r.x >= 0 && r.y >= 0 && r.width > 0 && r.height > 0 &&
        r.x + r.width <= epd_width() && r.y + r.height <= epd_height() &&
        !((r.x | r.width) & 1);
}

static void blit(uint8_t *fb, uint8_t *pixels, EpdRect r, bool capture) {
    const size_t stride = epd_width() / 2;
    const size_t row_bytes = r.width / 2;
    uint8_t *row = fb + (size_t)r.y * stride + r.x / 2;
    for (int y = 0; y < r.height; ++y) {
        if (capture) memcpy(pixels + y * row_bytes, row + y * stride, row_bytes);
        else memcpy(row + y * stride, pixels + y * row_bytes, row_bytes);
    }
}

static int find_slice(const raw_key_t *key) {
    for (int i = 0; i < RAW_SLOTS; ++i) {
        if (s_slots[i].pixels && same_key(key, &s_slots[i].key)) return i;
    }
    return -1;
}

static void drop_slice(int i) {
    if (!s_slots[i].pixels) return;
    s_allocated -= raw_bytes(s_slots[i].key.rect);
    heap_caps_free(s_slots[i].pixels);
    s_slots[i].pixels = NULL;
}

static int oldest_slice(int keep) {
    int oldest = -1;
    for (int i = 0; i < RAW_SLOTS; ++i) {
        if (s_slots[i].pixels && (int)s_slots[i].key.id != keep && (oldest < 0 ||
            s_clock - s_slots[i].last_used > s_clock - s_slots[oldest].last_used)) oldest = i;
    }
    return oldest;
}

static bool make_room(size_t bytes) {
    if (bytes > RAW_LIMIT) return false;
    while (s_allocated > RAW_LIMIT - bytes || heap_caps_get_free_size(s_caps) < RAW_RESERVE + bytes) {
        const int oldest = oldest_slice(-1);
        if (oldest < 0) return false;
        drop_slice(oldest);
    }
    return true;
}

static bool capture_slice(const raw_key_t *key, uint8_t *fb) {
    if (!packable(key->rect)) return false;
    const size_t bytes = raw_bytes(key->rect);
    for (int i = 0; i < RAW_SLOTS; ++i) {
        if (s_slots[i].pixels && s_slots[i].key.id == key->id) drop_slice(i);
    }
    if (!make_room(bytes)) return false;

    int index = 0;
    while (index < RAW_SLOTS && s_slots[index].pixels) ++index;
    if (index == RAW_SLOTS) {
        index = oldest_slice(-1);
        drop_slice(index);
    }
    uint8_t *pixels = heap_caps_malloc(bytes, s_caps);
    if (!pixels) return false;
    blit(fb, pixels, key->rect, true);
    s_slots[index].key = *key;
    s_slots[index].pixels = pixels;
    s_slots[index].last_used = ++s_clock;
    s_allocated += bytes;
    return true;
}

void ui_root_raw_stop(void) {
    if (!s_prime.fb) return;
    s_allocated -= (size_t)s_prime.key.style[1] * s_prime.key.style[2] / 2;
    heap_caps_free(s_prime.fb);
    s_prime.fb = NULL;
}

void ui_root_raw_trim_for_shelf(size_t min_free) {
    while (heap_caps_get_free_size(s_caps) < min_free) {
        const int oldest = oldest_slice(UI_ROOT_RAW_HOME_ART);
        if (oldest < 0) return;
        drop_slice(oldest);
    }
}

void ui_root_raw_release(void) {
    ui_root_raw_stop();
    for (int i = 0; i < RAW_SLOTS; ++i) drop_slice(i);
    s_next_prime = 0;
}

#ifdef KIIKO_LOCAL_LATENCY
static bool s_probe_enabled = true;
bool ui_root_raw_probe_enabled(void) { return s_probe_enabled; }
void ui_root_raw_set_probe(bool enabled) {
    ui_root_raw_release();
    s_probe_enabled = enabled;
}
#endif

void ui_root_raw_draw(uint8_t *fb, const ui_root_raw_art_t *art) {
    const raw_key_t key = make_key(art);
    int index = find_slice(&key);
#ifdef KIIKO_LOCAL_LATENCY
    ESP_LOGI("root-raw", "paint art=%u hit=%d", key.id, index >= 0);
#endif
    if (index >= 0) {
        blit(fb, s_slots[index].pixels, key.rect, false);
        s_slots[index].last_used = ++s_clock;
        return;
    }
    ui_root_raw_stop();
    for (unsigned i = 0; i < art->steps; ++i) art->draw_step(fb, art->id, i);
#ifdef KIIKO_LOCAL_LATENCY
    if (!s_probe_enabled) return;
#endif
    (void)capture_slice(&key, fb);
}

bool ui_root_raw_prime(const ui_root_raw_art_t *art) {
#ifdef KIIKO_LOCAL_LATENCY
    if (!s_probe_enabled) return false;
#endif
    const raw_key_t key = make_key(art);
    if (find_slice(&key) >= 0 || !packable(key.rect)) return false;
    const int64_t now = esp_timer_get_time();
    if (now < s_next_prime) return false;
    if (s_prime.fb && !same_key(&s_prime.key, &key)) ui_root_raw_stop();
    if (!s_prime.fb) {
        const size_t canvas_bytes = (size_t)epd_width() * epd_height() / 2;
        if (make_room(canvas_bytes + raw_bytes(key.rect))) {
            s_prime.fb = heap_caps_malloc(canvas_bytes, s_caps);
        }
        if (!s_prime.fb) {
            s_next_prime = now + 1000000;
            return false;
        }
        s_allocated += canvas_bytes;
        s_prime.key = key;
        s_prime.step = 0;
        memset(s_prime.fb, 255, canvas_bytes);
        if (!art->white_background) ui_root_background(s_prime.fb);
    }
    art->draw_step(s_prime.fb, art->id, s_prime.step++);
    if (s_prime.step == art->steps) {
        const bool captured = capture_slice(&key, s_prime.fb);
        ui_root_raw_stop();
        if (!captured) s_next_prime = now + 1000000;
    }
    return true;
}
