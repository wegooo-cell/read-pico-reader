/* SPDX-License-Identifier: Apache-2.0
 * 中文：Metalio 8bit 扫描，沿用参考 76 时序；不套用 Pico 16bit 档位。
 * English: Metalio 8-bit scan uses reference 76 timing, independent of Pico's 16-bit profile.
 */
#include "read_pico_epd_timing.h"
#include "epdiy.h"
#include "epd_lcd.h"
#include "output_lcd/lcd_driver.h"

// 0.5.0 公开同步快照未包含私有 epdiy 的最小相位节拍钩子；保留弱定义以便公开驱动可链接，
// 当匹配的私有驱动提供强符号时由链接器自动覆盖。未提供时保持驱动原有默认节拍。
// The public sync snapshot has no private minimum-phase pacing hook. Keep a weak fallback so the
// public driver links; a matching private driver strong definition overrides it automatically.
__attribute__((weak)) void epd_lcd_set_min_phase_us(int us) { (void)us; }

static int clock_mhz = 20;
static int s_full_frame_target_us = 12000;
static int s_fast_frame_target_us = 12000;
static int s_ckv_high_01us = 159;
static int s_full_pclk_mhz = 20;
static int s_fast_pclk_mhz = 20;
static read_pico_epd_scan_profile_t s_active_profile = READ_PICO_EPD_SCAN_FULL;

int read_pico_epd_pclk_mhz(void) { return clock_mhz; }
int read_pico_epd_frame_target_us(void) {
    return s_active_profile == READ_PICO_EPD_SCAN_FAST ? s_fast_frame_target_us : s_full_frame_target_us;
}
void read_pico_epd_set_frame_target_us(int us) {
    if (us >= 0 && us <= 20000) s_full_frame_target_us = us;
}
int read_pico_epd_ckv_high_max_01us(void) { return s_ckv_high_01us; }
void read_pico_epd_set_ckv_high_max_01us(int value) {
    if (value >= 10 && value <= 190) s_ckv_high_01us = value;
}

void read_pico_epd_scan(int mhz, read_pico_epd_scan_profile_t profile, read_pico_epd_scan_t *s) {
    if (!s) return;
    if (mhz <= 0) mhz = (profile == READ_PICO_EPD_SCAN_FAST) ? s_fast_pclk_mhz : s_full_pclk_mhz;
    const int le = 9, fp = 4, line_end = 10; // 304 + 9 + 4 + 10 = 327 -> 340 clocks @ 20MHz = 17.0us/line (tail=23)
    const int min_clocks = 304 + le + fp + line_end;
    const int line_us = (min_clocks - 1) / mhz + 1;
    const int line_clocks = line_us * mhz;
    const int frame_us = (profile == READ_PICO_EPD_SCAN_FAST && s_fast_frame_target_us == 0)
        ? line_us * 700
        : ((profile == READ_PICO_EPD_SCAN_FAST) ? s_fast_frame_target_us : s_full_frame_target_us);
    *s = (read_pico_epd_scan_t){
        .pclk_mhz = mhz,
        .px_per_clk = 4,
        .line_start = le,
        .line_back_porch = fp,
        .line_data = 304,
        .line_end = line_clocks - 304 - le - fp,
        .line_clocks = line_clocks,
        .line_us = line_us,
        .frame_lines = 700,
        .frame_us = frame_us > line_us * 700 ? frame_us : line_us * 700,
        .frame_hz_x100 = 100000000 / (frame_us > line_us * 700 ? frame_us : line_us * 700),
        .ckv_high_01us = s_ckv_high_01us,
    };
}

int read_pico_epd_refresh_ms(int mhz, read_pico_epd_scan_profile_t profile, int phases) {
    read_pico_epd_scan_t scan;
    read_pico_epd_scan(mhz, profile, &scan);
    return (phases * scan.frame_us + 500) / 1000;
}

void read_pico_epd_set_pclk(int mhz) {
    if (mhz < READ_PICO_EPD_PCLK_MIN_MHZ) mhz = READ_PICO_EPD_PCLK_MIN_MHZ;
    if (mhz > READ_PICO_EPD_PCLK_MAX_MHZ) mhz = READ_PICO_EPD_PCLK_MAX_MHZ;
    clock_mhz = mhz;
    s_full_pclk_mhz = mhz;
    s_fast_pclk_mhz = mhz;
    read_pico_epd_scan_t scan;
    read_pico_epd_scan(mhz, s_active_profile, &scan);
    const LcdLineTiming_t t = {
        .le_high_time = scan.line_start,
        .line_front_porch = scan.line_back_porch,
        .line_end = scan.line_end,
        .ckv_high_time = scan.ckv_high_01us,
    };
    epd_lcd_set_line_timing(&t);
    epd_set_lcd_pixel_clock_MHz(mhz);
}

void read_pico_epd_use_scan(read_pico_epd_scan_profile_t profile) {
    s_active_profile = profile;
    epd_lcd_set_min_phase_us(profile == READ_PICO_EPD_SCAN_FAST ? s_fast_frame_target_us : s_full_frame_target_us);
}

// 运行时白边屏蔽（0 = 不屏蔽）。
#define METALIO_RUNTIME_WHITE_BORDER_PIXELS 0

void read_pico_epd_init_lcd(const lcd_bus_config_t *bus, int width_bits, int w, int h, const read_pico_epd_scan_t *scan) {
    // Validated 17.0us (340 clocks @ 20MHz, tail=23) with CKV high 15.9us (low 1.1us) prevents trailing-row (py=683) ghosting.
    const int pclk = scan && scan->pclk_mhz > 0 ? scan->pclk_mhz : 20;
    const int fp = scan && scan->line_back_porch > 0 ? scan->line_back_porch : 4;
    const int le = scan && scan->line_start > 0 ? scan->line_start : 9;
    const int end = scan && scan->line_end >= 4 ? scan->line_end : 10;
    const int ckv = scan && scan->ckv_high_01us >= 10 ? scan->ckv_high_01us : 159;
    clock_mhz = pclk;
    epd_lcd_set_min_phase_us(s_full_frame_target_us);
    LcdEpdConfig_t cfg = {
        .pixel_clock = (size_t)pclk * 1000000u,
        .ckv_high_time = ckv,
        .line_front_porch = fp,
        .le_high_time = le,
        .bus_width = width_bits,
        .bus = *bus,
        .dummy_clocks_after_data = end,
        .white_border_pixels = METALIO_RUNTIME_WHITE_BORDER_PIXELS,
    };
    epd_lcd_init(&cfg, w, h);
}
