/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 可变 TTF 字形缓存：卡上字体或内置子集，按字重光栅化后画到 framebuffer。
 *
 * Variable TTF glyph cache: SD fonts or the built-in subset, rasterized
 * at the current weight onto the framebuffer.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "epdiy.h"
#include "esp_err.h"

#define TTF_SIZE_SMALL 0
#define TTF_SIZE_LARGE 1

// 只保存名称/路径索引，不同时加载全部字库。/ Catalogue metadata only; font faces remain loaded on demand.
#define TTF_FONT_MAX 128
#define TTF_FONT_NAME_MAX 64
#define TTF_FONT_PATH_MAX 160

typedef struct {
    char name[TTF_FONT_NAME_MAX];
    char path[TTF_FONT_PATH_MAX];
} ttf_font_item_t;

typedef struct {
    uint32_t glyphs;
    uint32_t hits;
    uint32_t misses;
    int64_t read_us;
    int64_t raster_us;
    int64_t total_us;
} ttf_bench_stats_t;

#define TTF_FONT_BUILTIN "builtin"

/// Book layout uses slot 0 for its base face and slots 1–3 for embedded fonts.
#define TTF_FONT_SLOTS 4
#define TTF_FONT_SLOT_SYSTEM 0

/// 初始化全部槽位；可重复调用。/ Initialise every slot; idempotent.
void ttf_font_slots_init(void);
/// 把一块 TTF 内存装进空闲槽，返回槽号；槽满或字体无效返回 -1。
/// 引擎接管 data，装载失败或关闭槽位时释放，调用方之后不得再碰它。
/// Load a TTF image into a free slot; returns the slot, or -1 when full or invalid.
/// The engine takes ownership of data and frees it on failure or on slot close.
int ttf_font_open_mem(uint8_t* data, size_t len, const char* label);
/// 选定后续 ttf_* 调用作用在哪个槽；越界忽略。返回原槽号。
/// Pick the slot later ttf_* calls act on; out-of-range is ignored. Returns the previous slot.
int ttf_font_select(int slot);
int ttf_font_selected(void);
bool ttf_font_slot_ready(int slot);
/// 该槽的 cmap 是否覆盖 text 的每个字符；槽未就绪时返回 false。
/// Whether the slot's cmap covers every character of text; false when the slot is empty.
bool ttf_font_slot_has_text(int slot, const char* text);
/// Release embedded fonts and restore the current context's base face.
void ttf_font_close_embedded(void);

/// 灰阶字覆盖率伽马。小于 1 抬中间覆盖率，抗锯齿边缘更深；满墨仍是 0。
/// Coverage gamma for gray glyphs. Below 1 lifts mid coverage so AA edges are darker; full ink stays 0.
#ifndef TTF_COVER_GAMMA
#if KIIKO_BOARD_METALIO47
// 用户2026-11-12 调试页实机标定：S31 覆盖率 gamma 0.800 最佳；Pico 保持原 0.5。
// User2026-11-12 hardware tuning via the debug page: S31 wants coverage gamma 0.800; Pico keeps 0.5.
#define TTF_COVER_GAMMA 0.8f
#else
#define TTF_COVER_GAMMA 0.5f
#endif
#endif
#if KIIKO_BOARD_METALIO47
/// 用户2026-11-12 调试页实机标定：S31 补字灰边偏置 256、目标墨量 122% 为最佳。
/// User2026-11-12 hardware tuning via the debug page: S31 supplement edge bias 256, ink 122%.
#define TTF_AA_SUPPLEMENT_EDGE_BIAS 256
#define TTF_AA_SUPPLEMENT_INK_PERCENT 122
#endif

esp_err_t ttf_font_init(void);
esp_err_t ttf_font_open(const char* path);
esp_err_t ttf_font_open_builtin(void);
#if !KIIKO_BOARD_METALIO47
void ttf_font_set_reader_context(bool reading);
#endif
#if KIIKO_BOARD_METALIO47
#include <stdatomic.h>
typedef struct ttf_font_prepared ttf_font_prepared_t;
/// 后台准备独立字体，失败不动活动槽；取消在每次文件读取前检查。
/// Prepare an independent face off-thread without touching live slots; reads cooperate with cancellation.
ttf_font_prepared_t *ttf_font_prepare(const char *path, const atomic_bool *cancel, esp_err_t *error);
/// 持绘制锁交换新旧字体；对象随后持有旧字体，可再次交换回滚。
/// Swap while holding the draw lock; the object retains the old face for rollback.
void ttf_font_publish(ttf_font_prepared_t *prepared);
/// 未发布对象可在后台释放，旧活动字体须在绘制锁内释放。
/// Discard unpublished faces off-thread; retired live faces require the draw lock.
void ttf_font_prepared_free(ttf_font_prepared_t *prepared);
/// 名称预览复用活动字库或短借空槽；调用方持有绘制锁，无整份字体常驻，不覆盖书内槽。
/// Draw a centered name using the active face or an empty temporary slot; caller holds the draw lock.
bool ttf_font_draw_preview(const char *path, uint8_t *fb, int x, int y, int px,
                           const char *text, int width);
#else
#endif
typedef bool (*ttf_face_draw_fn)(void *context);
/// 绘制期间使用指定字体，随后还原活动槽和字体分段；调用方持有绘制锁。
/// Use the chosen face for the draw and restore the prior slot and runs. Caller holds the draw lock.
bool ttf_font_draw_with_path(const char *path, ttf_face_draw_fn draw, void *context);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
/// 生成不依赖原文件的系统字形子集。/ Build a standalone system-face subset within the storage budget.
esp_err_t ttf_font_convert_system(const char *source, const char *destination, size_t limit);
#endif
#if defined(ESP_PLATFORM) && KIIKO_S31_SINGLE_READER
void ttf_draw_ui_text_px(uint8_t *fb, int x, int y, int px, const char *text,
                         enum EpdFontFlags align, uint8_t fg);
#endif
bool ttf_font_is_builtin(void);
bool ttf_font_path_is_builtin(const char* path);
void ttf_font_unload(void);
int ttf_font_scan(void);
int ttf_font_count(void);
const ttf_font_item_t* ttf_font_item(int index);
const char* ttf_font_path(void);
const char* ttf_font_display_name(void);
/// 已知随附字体的中文名称；未知名称原样返回。/ Chinese names for bundled fonts; unknown names pass through.
const char* ttf_font_localized_name(const char* stem);
bool ttf_font_ready(void);
/// 只检查当前字体的字符映射，不读卡、不生成字形或切换字体。
/// Check only the active cmap, without card reads, rasterization or font changes.
bool ttf_font_has_text(const char *text);
int ttf_ascender(int size);
int ttf_ascender_px(int pixel_height);
/// 将设计的 em 字号换算为活动字体的原生栅格高度，不缩放字形位图。
/// Convert a design em size to the active face's native raster height without bitmap scaling.
int ttf_em_height_px(int em_size);

void ttf_draw_text(
    uint8_t* framebuffer, int x, int y, int size, const char* text,
    enum EpdFontFlags align, uint8_t fg, uint8_t bg
);

void ttf_draw_text_px(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    enum EpdFontFlags align, uint8_t fg, uint8_t bg
);
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
void ttf_draw_ui_text_px(uint8_t *fb, int x, int y, int px, const char *text,
                         enum EpdFontFlags align, uint8_t fg);
#endif
/// Cache the system status glyphs before switching the active font. NULL clears the cache.
void ttf_status_capture(const char *signature, int number_px, int signature_px);
/// Draw from the status cache without selecting a font or reading the card.
bool ttf_status_draw(uint8_t *fb, int x, int y, int px, const char *text,
                     enum EpdFontFlags align);
/// Cache center status text (signature or chapter title) from the chosen system font during reading.
void ttf_status_prepare_center(const char *path, const char *text, int px);
/// Measure text strictly from the cached system status glyphs; returns false if any glyph is uncached.
bool ttf_status_text_width_px(int px, const char *text, int *out_width);

/// 将活动字体的原生字形写入有界覆盖率遮罩，复用现有字形缓存，不切换字库。
/// Rasterize the active native face into a bounded coverage mask, reusing its glyph cache.
bool ttf_text_mask_px(uint8_t *mask, unsigned width, unsigned height, int x,
                      int baseline, int pixel_height, const char *text);
/// 从左向右绘制，并在相邻字符之间加入固定像素间距。/ Draw left-aligned text with extra pixels between adjacent characters.
void ttf_draw_text_px_spaced(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    int tracking_px, uint8_t fg, uint8_t bg
);
/// 在汉字间均摊行尾余量；标点溢出时可小幅压缩字距。/ Distribute spare width across CJK gaps or slightly compress for hanging punctuation.
void ttf_draw_text_px_fitted(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    int tracking_px, int target_width, uint8_t fg, uint8_t bg
);
/// 在下一次正文行绘制时同步记录指定字节区间的真实像素左右边界；slot_widths[i]>0 时跳过原文改用紧凑槽宽占位（供圆形脚注角标）。
/// Record exact pixel x bounds for byte spans; when slot_widths[i]>0, skip raw glyphs and reserve that compact slot width.
void ttf_draw_set_span_probe(const size_t* starts, const size_t* ends,
                             const int* slot_widths,
                             int* out_x0, int* out_x1, int count);
/// 覆盖率过半才落墨，像素只有 fg/bg。/ Ink only when coverage is over half; pixels are fg/bg only.
void ttf_draw_text_px_bw(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    enum EpdFontFlags align, uint8_t fg, uint8_t bg
);

/// 竖排：把每个字形在字身框内顺时针转 90° 后沿列向下排，返回推进的列高。
/// 字身框是 pixel_height 见方，(x, y) 是第一个字身框的左上角；拉丁字母、数字、括号和
/// 横向符号用它，汉字与假名保持正立由调用方直接绘制。
/// Vertical setting: turn each glyph 90° clockwise inside its em box and stack the boxes down a
/// column, returning the height consumed. The em box is pixel_height square and (x, y) is the
/// first box's top-left. Latin letters, digits, brackets and horizontal marks use it; ideographs
/// and kana stay upright and the caller draws them directly.
int ttf_draw_text_px_rotated(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    uint8_t fg, uint8_t bg
);

/// 竖排单列：从 (x, y) 的字身框起逐字向下，汉字与假名正立、全角句读抬到右上角、拉丁与括号
/// 转 90°；tracking_px 加在字与字之间，用来摊平列内余量。返回推进的列高。
/// One vertical column: glyphs run down from the em box at (x, y), with ideographs and kana
/// upright, fullwidth stops lifted to the top-right corner and Latin and brackets turned 90°.
/// tracking_px goes between glyphs and spreads a column's slack. Returns the height consumed.
int ttf_draw_text_px_vertical(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    int tracking_px, uint8_t fg, uint8_t bg
);

/// 竖排下一列能放多少像素：ttf_draw_text_px_vertical 的返回值口径，供界面排版预留位置。
/// How many pixels a vertical column of this text takes; same measure ttf_draw_text_px_vertical
/// returns, so UI layout can reserve room for it.
int ttf_vertical_text_height_px(int pixel_height, const char* text, int tracking_px);

void ttf_measure_line(int size, const char* text, int* above, int* below);
void ttf_measure_line_px(int pixel_height, const char* text, int* above, int* below);
#if KIIKO_PICO_RESCUE_LAYOUT
/// Exact raster bounds for pagination, without allocating or writing glyph bitmaps.
void ttf_measure_layout_line_px(int pixel_height, const char *text, int *above, int *below);
/// 临时切换排版测量的笔画粗细并返回旧值，调用者须在绘制前恢复。/ Swap the layout measurement stroke; restore the returned value before drawing.
int ttf_layout_measure_stroke(int stroke);
#endif
int ttf_text_width_px(int pixel_height, const char* text);

/// 绘制期的字体切换点：从 offset 起改用 slot，直到下一个切换点。
/// A face switch while drawing: bytes from `offset` use `slot` until the next switch.
typedef struct {
    uint32_t offset; ///< text 内的字节偏移，首项必须为 0 / byte offset in text, first must be 0
    uint8_t slot; ///< 对应字体槽 / matching font slot
} ttf_run_t;

/// 指定下一次绘制按 run 换字体。runs 借用，须在整个绘制调用期间存活；
/// 传 NULL 或 0 恢复单字体。不改变行宽、字距与两端对齐的算法。
/// Set per-run faces for the next draw. runs are borrowed and must stay alive for the whole
/// call; NULL or 0 restores single-face drawing. Width, tracking and justification math is
/// unchanged.
void ttf_draw_set_runs(const ttf_run_t* runs, size_t count);
/// 首字符左侧留白，不生成位图；用于段首开标点的视觉对齐。
/// First-glyph left bearing without rasterizing; used for paragraph-opening punctuation alignment.
int ttf_text_left_bearing_px(int pixel_height, const char* text);
void ttf_set_weight(int wght);
/// Reader stroke adjustment -2..2, zero preserves native rasterization.
void ttf_set_stroke_adjust(int level);
int ttf_get_stroke_adjust(void);
/// 1/16像素笔画覆盖率微调，不改变字宽。/ Adjust stroke coverage in 1/16-pixel steps without changing advances.
void ttf_set_stroke_adjust_fine(int steps);
int ttf_get_stroke_adjust_fine(void);
/// 绘制时使用灰阶覆盖或二值边缘，复用同一份字形缓存，不改变字宽。/ Select gray coverage or binary edges while drawing, reusing glyphs without changing advances.
void ttf_set_antialias(bool enabled);
bool ttf_get_antialias(void);
#if KIIKO_BOARD_METALIO47 && defined(ESP_PLATFORM)
void ttf_set_reader_body_aa(bool enabled);
#endif
int ttf_get_weight(void);

void ttf_font_cache_clear(void);
/// 清空所有槽的字形位图与分块缓冲并把占用还回去，字体本身保持装载；返回回收的字节数。
/// 开书前调用：系统字体的缓存是 PSRAM 里最容易腾的一块，书内字体要的正是这块地方。
/// Drop every slot's glyph bitmaps and block buffers and hand the memory back, keeping the
/// faces loaded; returns the bytes reclaimed. Call it before opening a book: the system face's
/// cache is the easiest PSRAM to reclaim and embedded faces need exactly that room.
size_t ttf_font_cache_clear_all(void);
/// 释放文件字体常驻 PSRAM 的 glyf/gvar 整表映射与分块缓冲，保留字体装载并自动回退流式读取。
/// Release whole-table glyf/gvar PSRAM maps and block buffers on file-backed slots, keeping faces loaded in streaming mode.
size_t ttf_font_release_maps(void);
#if KIIKO_PICO_RESCUE_LAYOUT
void ttf_font_flush_glyph_cache(void);
#endif
void ttf_bench_begin(void);
void ttf_bench_end(ttf_bench_stats_t* out);
#if KIIKO_BOARD_METALIO47

/// 浅睡保留字库/字形缓存和槽位，只暂停 TF 文件句柄。/ Keep faces/glyph caches while pausing TF handles.
esp_err_t ttf_font_suspend_io(void);
bool ttf_font_io_pending(void);
esp_err_t ttf_font_resume_io(void);
/// 用户2026-11-12：S31 调试页抗锯齿微调入口；只用于本地微调，选定数值后再固化默认。
/// User2026-11-12: S31 debug-page AA tuning entry; local tuning only, defaults are baked afterwards.
void ttf_aa_tune_set_cover_gamma(float gamma);
float ttf_aa_tune_get_cover_gamma(void);
void ttf_aa_tune_set_edge_bias(int bias);
int ttf_aa_tune_get_edge_bias(void);
void ttf_aa_tune_set_ink_percent(int percent);
int ttf_aa_tune_get_ink_percent(void);
void ttf_aa_tune_reset(void);
#else
#endif
