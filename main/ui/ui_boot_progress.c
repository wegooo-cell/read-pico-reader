/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_boot_progress.h"

#include <math.h>
#include <stdatomic.h>

#include "continuous_du.h"
#include "display.h"
#include "display_main_waveform.h"
#include "e0470_epaper_waveform.h"
#include "esp_log.h"
#include "esp_private/cache_utils.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "ui_kit.h"
#include "ota_online.h"

enum {
    RING_RADIUS = UI_LOADING_RING_RADIUS,
    RING_STEPS = UI_LOADING_RING_STEPS,
    RING_SUBSTEPS = 5,
    RING_ARC_STEPS = RING_STEPS * RING_SUBSTEPS,
    RING_FRAME_MS = 16,
    FONT_PROGRESS_SEGMENT = 4,
    FONT_SWEEP_EASE_US = 2000000,
    FONT_SWEEP_LIMIT = RING_ARC_STEPS * 11 / 12,
};
static const char *TAG = "boot_progress";
static bool s_finish_pending;
static enum EpdDrawError s_track_error;

typedef enum { FONT_RING_CONVERTING, FONT_RING_COMPLETE, FONT_RING_ABORT } font_ring_state_t;
static atomic_int s_font_ring_state;
static atomic_int s_font_ring_progress;
static bool s_font_ring_started;
static enum EpdDrawError s_font_ring_error;
static StaticSemaphore_t s_font_ring_done_storage;
static SemaphoreHandle_t s_font_ring_done;

typedef struct { int x, y; } arc_vector_t;

static EpdRect ring_bounds(void) {
    const int diameter = RING_RADIUS * 2 + 1;
    return (EpdRect){epd_rotated_display_width() / 2 - RING_RADIUS,
                     epd_rotated_display_height() / 2 - RING_RADIUS,
                     diameter, diameter};
}

static void draw_ring_track(uint8_t *fb, int cx, int cy) {
    ui_loading_ring_draw(fb, cx, cy, RING_RADIUS, UI_GRAY_WHITE, 0);
}

static arc_vector_t arc_vector(unsigned step) {
    if (step == 0 || step == RING_ARC_STEPS) return (arc_vector_t){0, -32768};
    const float angle = step * (6.28318530718f / RING_ARC_STEPS);
    return (arc_vector_t){lroundf(sinf(angle) * 32768), -lroundf(cosf(angle) * 32768)};
}

EpdRect ui_loading_ring_rect(int cx, int cy, int radius) {
    return (EpdRect){cx - radius, cy - radius, radius * 2 + 1, radius * 2 + 1};
}

static int ring_hole_radius(int radius) {
    return radius - (radius >= 24 ? 6 : 4);
}

static void draw_ring_sector(uint8_t *fb, int cx, int cy, int radius, unsigned begin, unsigned stop,
                             uint8_t ink, int phases) {
    const arc_vector_t start = arc_vector(begin);
    const arc_vector_t end = arc_vector(stop);
    const int inner = ring_hole_radius(radius) + 1;
    const int outer = radius - 1;
    // Only the ring core moves. The original soft gray edges stay on the panel throughout.
    for (int y = -outer; y <= outer; ++y) {
        for (int x = -outer; x <= outer; ++x) {
            const int radius_sq = x * x + y * y;
            if (radius_sq < inner * inner || radius_sq > outer * outer) continue;
            // Include the starting ray only, so adjoining sectors never drive the same pixel twice.
            if (start.x * y - start.y * x < 0 || x * end.y - y * end.x <= 0) continue;
            const int lx = cx + x;
            const int ly = cy + y;
            epd_draw_pixel(lx, ly, ink, fb);
            if (phases) continuous_du_mark_rect(continuous_du_rect_from_logical((EpdRect){lx, ly, 1, 1}), phases);
        }
    }
}

void ui_loading_ring_draw(uint8_t *fb, int cx, int cy, int radius, uint8_t background, unsigned progress) {
    const uint8_t track = background == UI_GRAY_WHITE ? ui_main_module_gray() : UI_MAIN_SURFACE_GRAY;
    ui_fill_round_rect(fb, ui_loading_ring_rect(cx, cy, radius), radius, track);
    const int hole = ring_hole_radius(radius);
    ui_fill_round_rect(fb, ui_loading_ring_rect(cx, cy, hole), hole, background);
    for (unsigned step = 0; step < progress && step < RING_STEPS; ++step)
        draw_ring_sector(fb, cx, cy, radius, step * RING_SUBSTEPS, (step + 1) * RING_SUBSTEPS,
                         UI_GRAY_BLACK, 0);
}

static void draw_centered_track(EpdiyHighlevelState *hl, EpdRect ring, const char *label) {
    ui_clear_page(hl->front_fb);
    if (label) ui_text_fixed_vc(hl->front_fb, ring.x + RING_RADIUS, ring.y - 35, 23,
                                label, EPD_DRAW_ALIGN_CENTER, false);
    draw_ring_track(hl->front_fb, ring.x + RING_RADIUS, ring.y + RING_RADIUS);
}

enum EpdDrawError ui_loading_centered_show(EpdiyHighlevelState *hl, const char *label) {
    draw_centered_track(hl, ring_bounds(), label);
    const EpdRect screen = {0, 0, epd_rotated_display_width(), epd_rotated_display_height()};
    const enum EpdDrawError error =
        update_display_area_diff_with(hl, display_main_ui_waveform(), MODE_GL16, screen);
    guard_draw_result(hl, error);
    return error;
}

// Short, labeled warm-ups have no byte count, so keep their original timed sweep.
static unsigned font_ring_target(int64_t elapsed_us) {
    return (unsigned)(FONT_SWEEP_LIMIT * elapsed_us / (elapsed_us + FONT_SWEEP_EASE_US));
}

static enum EpdDrawError animate_ring(EpdiyHighlevelState *hl, int cx, int cy, int radius,
                                     unsigned sectors_per_frame, bool (*finish_now)(void *), void *context,
                                     bool during_conversion) {
    const EpdRect bounds = ui_loading_ring_rect(cx, cy, radius);
    const EpdRect physical = continuous_du_rect_from_logical(bounds);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    const bool night = display_night_active();
#else
    const bool night = false;
#endif
    const int phases = night ? -continuous_du_light_phases() : continuous_du_dark_phases();
    const uint8_t committed_ink = night ? UI_GRAY_WHITE : UI_GRAY_BLACK;
    const int prefill = epd_lcd_prefill_lines();
    const int pclk = read_pico_epd_pclk_mhz();
    // Prefill the line queues before starting each fast panel scan.
    epd_lcd_set_prefill_lines(112);
    read_pico_epd_set_pclk(DISPLAY_PCLK_SAFE_MHZ);
    epd_poweron();

    unsigned step = 0, shown_percent = 0;
    unsigned scans = 0, intervals = 0;
    int64_t last_scan = 0, interval_us = 0;
    const int64_t started = esp_timer_get_time() - RING_FRAME_MS * 1000;
    enum EpdDrawError error = EPD_DRAW_SUCCESS;
    while (step < RING_ARC_STEPS || continuous_du_busy()) {
        const TickType_t began = xTaskGetTickCount();
        unsigned stop = step + sectors_per_frame * RING_SUBSTEPS;
        if (stop > RING_ARC_STEPS || (finish_now && finish_now(context))) stop = RING_ARC_STEPS;
        if (during_conversion) {
            const font_ring_state_t state = atomic_load(&s_font_ring_state);
            const int progress = atomic_load(&s_font_ring_progress);
            if (state == FONT_RING_ABORT) {
                if (!continuous_du_busy()) break;
                stop = step;
            } else if (progress >= 0) {
                const unsigned ready_percent = state == FONT_RING_COMPLETE ? 100u : (unsigned)progress;
                if (shown_percent < ready_percent) shown_percent += FONT_PROGRESS_SEGMENT;
                stop = shown_percent * RING_ARC_STEPS / 100;
            } else if (state == FONT_RING_CONVERTING) {
                const unsigned target = font_ring_target(esp_timer_get_time() - started);
                if (target < stop) stop = target;
            }
        }
        while (step < stop) {
            const unsigned next = stop - step > RING_SUBSTEPS ? step + RING_SUBSTEPS : stop;
            draw_ring_sector(hl->front_fb, cx, cy, radius, step, next, UI_GRAY_BLACK, phases);
            step = next;
        }
        if (continuous_du_busy()) {
            const bool display_held = pico_online_display_begin();
            // Main flash can disable both cores' caches. Let each panel scan finish before those operations.
#if !CONFIG_FREERTOS_UNICORE
            if (during_conversion) spi_flash_op_lock();
#endif
            const int64_t scan_start = esp_timer_get_time();
            if (last_scan) {
                interval_us += scan_start - last_scan;
                ++intervals;
            }
            last_scan = scan_start;
            error = continuous_du_scan(hl, physical);
#if !CONFIG_FREERTOS_UNICORE
            if (during_conversion) spi_flash_op_unlock();
#endif
            pico_online_display_end(display_held);
            if (error != EPD_DRAW_SUCCESS) break;
            ++scans;
        }
        const TickType_t elapsed = xTaskGetTickCount() - began;
        const TickType_t frame = pdMS_TO_TICKS(RING_FRAME_MS);
        vTaskDelay(elapsed < frame ? frame - elapsed : 1);
    }

    if (error == EPD_DRAW_SUCCESS) {
        // Continuous DU bypasses high-level tracking. Commit the pixels driven by this ring only.
        for (int y = bounds.y; y < bounds.y + bounds.height; ++y)
            for (int x = bounds.x; x < bounds.x + bounds.width; ++x)
                if (!ui_read_pixel(hl->front_fb, x, y)) epd_draw_pixel(x, y, committed_ink, hl->back_fb);
        ESP_LOGI(TAG, "%s: %u steps, %u scans, mean interval %lld us",
                 step == RING_ARC_STEPS ? "ring complete" : "ring cancelled",
                 step / RING_SUBSTEPS, scans, (long long)(intervals ? interval_us / intervals : 0));
    } else {
        continuous_du_reset();
    }
    read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
    read_pico_epd_set_pclk(pclk);
    epd_lcd_set_prefill_lines(prefill);
    rails_keepalive();
    return error;
}

static bool ring_can_use_direct_du(void) {
    return epd_get_rotation() == EPD_ROT_INVERTED_PORTRAIT && continuous_du_init() && !continuous_du_busy();
}

enum EpdDrawError ui_loading_ring_present(EpdiyHighlevelState *hl, int cx, int cy, int radius,
                                          bool (*finish_now)(void *), void *context) {
    const EpdRect bounds = ui_loading_ring_rect(cx, cy, radius);
    enum EpdDrawError scan = EPD_DRAW_SUCCESS;
    if (ring_can_use_direct_du()) {
        scan = animate_ring(hl, cx, cy, radius, 2, finish_now, context, false);
        if (scan == EPD_DRAW_SUCCESS) return scan;
    }
    for (unsigned step = 0; step < RING_STEPS; ++step)
        draw_ring_sector(hl->front_fb, cx, cy, radius, step * RING_SUBSTEPS, (step + 1) * RING_SUBSTEPS,
                         UI_GRAY_BLACK, 0);
    if (scan != EPD_DRAW_SUCCESS)
        return update_display_area_full_with(hl, &E0470_FULL_WAVEFORM, MODE_GC16, bounds);
    return update_display_area_diff_with(hl, display_main_ui_waveform(), MODE_GL16, bounds);
}

void ui_boot_progress_show(EpdiyHighlevelState *hl, bool animate, const char *label) {
    draw_centered_track(hl, ring_bounds(), label);
    s_track_error = update_display_from_white(hl);
    guard_draw_result(hl, s_track_error);
    s_finish_pending = animate;
}

static void finish_centered_ring(EpdiyHighlevelState *hl, enum EpdDrawError error) {
    const EpdRect bounds = ring_bounds();
    const int cx = bounds.x + RING_RADIUS, cy = bounds.y + RING_RADIUS;
    if (error == EPD_DRAW_SUCCESS && ring_can_use_direct_du()) {
        error = animate_ring(hl, cx, cy, RING_RADIUS, 1, NULL, NULL, false);
        if (error == EPD_DRAW_SUCCESS) return;
        guard_draw_result(hl, error);
    }

    // If fast output is unavailable, present the completed ring with the regular waveform.
    ESP_LOGW(TAG, "fast progress unavailable, draw completed ring (%d)", error);
    for (unsigned step = 0; step < RING_STEPS; ++step)
        draw_ring_sector(hl->front_fb, cx, cy, RING_RADIUS,
                         step * RING_SUBSTEPS, (step + 1) * RING_SUBSTEPS, UI_GRAY_BLACK, 0);
    guard_draw_result(hl, update_display_area_full_with(hl, &E0470_FULL_WAVEFORM, MODE_GC16, bounds));
}

static void font_ring_task(void *context) {
    const EpdRect bounds = ring_bounds();
    s_font_ring_error = animate_ring(context, bounds.x + RING_RADIUS, bounds.y + RING_RADIUS,
                                    RING_RADIUS, 1, NULL, NULL, true);
    xSemaphoreGive(s_font_ring_done);
    vTaskDelete(NULL);
}

static void start_loading(EpdiyHighlevelState *hl, const char *label, int initial_progress) {
    s_font_ring_error = ui_loading_centered_show(hl, label);
    if (!s_font_ring_done) s_font_ring_done = xSemaphoreCreateBinaryStatic(&s_font_ring_done_storage);
    atomic_store(&s_font_ring_state, FONT_RING_CONVERTING);
    atomic_store(&s_font_ring_progress, initial_progress);
    s_font_ring_started = s_font_ring_error == EPD_DRAW_SUCCESS &&
        ring_can_use_direct_du() &&
        xTaskCreatePinnedToCore(font_ring_task, "font_ring", 4096, hl, 3, NULL,
                                CONFIG_FREERTOS_NUMBER_OF_CORES - 1) == pdPASS;
    if (!s_font_ring_started) ESP_LOGW(TAG, "live font ring unavailable");
}

void ui_loading_centered_start_labeled(EpdiyHighlevelState *hl, const char *label) {
    start_loading(hl, label, -1);
}

void ui_loading_centered_start(EpdiyHighlevelState *hl, const char *label) {
    start_loading(hl, label, 0);
}

void ui_loading_centered_report(unsigned percent) {
    if (percent > 100 - FONT_PROGRESS_SEGMENT) percent = 100 - FONT_PROGRESS_SEGMENT;
    const int next = (int)(percent - percent % FONT_PROGRESS_SEGMENT);
    if (next > atomic_load(&s_font_ring_progress)) atomic_store(&s_font_ring_progress, next);
}

static void finish_loading(EpdiyHighlevelState *hl, bool completed) {
    if (s_font_ring_started) {
        atomic_store(&s_font_ring_state, completed ? FONT_RING_COMPLETE : FONT_RING_ABORT);
        xSemaphoreTake(s_font_ring_done, portMAX_DELAY);
    }
    if (completed && (!s_font_ring_started || s_font_ring_error != EPD_DRAW_SUCCESS))
        finish_centered_ring(hl, s_font_ring_error);
    else if (s_font_ring_error != EPD_DRAW_SUCCESS)
        guard_draw_result(hl, s_font_ring_error);
    s_font_ring_started = false;
}

void ui_loading_centered_finish_labeled(EpdiyHighlevelState *hl) {
    finish_loading(hl, true);
}

void ui_loading_centered_finish(EpdiyHighlevelState *hl, bool completed) {
    finish_loading(hl, completed);
    guard_draw_result(hl, update_display_white(hl));
}

void ui_loading_centered_stop(EpdiyHighlevelState *hl) {
    finish_loading(hl, false);
}

void ui_boot_progress_cancel(void) {
    s_finish_pending = false;
}

void ui_boot_progress_finish(EpdiyHighlevelState *hl) {
    if (!s_finish_pending) return;
    s_finish_pending = false;
    finish_centered_ring(hl, s_track_error);
    guard_draw_result(hl, update_display_white(hl));
}
