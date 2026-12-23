/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：四个产品主页面共用的底部导航；阅读页自行隐藏。
 * English: Shared four-tab product navigation; the reader hides it.
 */
#pragma once

#include "app.h"
#include "ui_nav_layout.h"
#include "ui_surface_palette.h"

#define UI_NAV_BACK_BORDER_GRAY 0x58
#define UI_NAV_BACKGROUND_GRAY UI_SURFACE_SHADE(0xe0)

void ui_nav_draw(uint8_t *fb, int active);
void ui_nav_status(uint8_t *fb);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
void ui_nav_status_reader(uint8_t *fb, const char *center_override);
#endif
EpdRect ui_nav_status_area(void);
/// 电量/充电变化且状态栏可见时重画；调用方只差分推状态栏区域。
/// Paint changed power state only when visible; callers present only the status-bar diff.
bool ui_nav_refresh_power(uint8_t *fb);
/// 系统字体就绪时缓存状态栏字宽和字形，阅读页直接复用。
/// Cache system status metrics and glyphs for the reader.
void ui_nav_status_font_context(bool reading, bool face_changed);
/// 当前 UTC 分钟，用于显示更新判断；不读取卡或请求网络校时。
/// Current UTC minute for display updates, without card IO or network time requests.
int64_t ui_nav_clock_minute(void);
/// 只绘制状态栏时间，供主页面按分钟局部更新。/ Draw only the status clock for local minute updates.
void ui_nav_clock_draw(uint8_t *fb);
/// 绘制设置页与状态栏共用的 WiFi 标志。/ Draw the WiFi mark shared by Settings and the status bar.
void ui_nav_wifi_icon(uint8_t *fb, int cx, int cy, int size, uint8_t gray);
/// 二级页面共用的圆形返回按钮。/ Shared circular back control for secondary pages.
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
#include "../assets/ui_icons.h"
bool ui_nav_refresh_status(uint8_t *fb, bool minute_changed);
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
/// 在返回页状态栏短暂提示已暂存。/ Briefly show the staged checkpoint in the destination status bar.
void ui_nav_show_staged_progress(int64_t now_ms);
#endif
bool ui_nav_status_power_changed(const uint8_t *fb);
enum { UI_STATUS_REGION_COUNT = 3 };
void ui_nav_status_regions(EpdRect areas[UI_STATUS_REGION_COUNT]);
ui_icon_t ui_nav_tab_icon(int tab, bool selected);
/// 只画设置滑块换位的中间姿态。/ Draw only the intermediate pose of the Settings sliders.
EpdRect ui_nav_draw_settings_midpoint(uint8_t *fb);
#if KIIKO_S31_SINGLE_READER
unsigned ui_nav_draw_touch_selection_rects(uint8_t *fb, int from, int to, EpdRect areas[2]);
EpdRect ui_nav_draw_touch_selection(uint8_t *fb, int from, int to);
#endif
void ui_nav_frame_begin(void);
void ui_nav_draw_back_hint(uint8_t *fb);
void ui_nav_draw_reader_back_hint(uint8_t *fb);
void ui_nav_draw_return_icon(uint8_t *fb, int center_x, int center_y);
void ui_nav_draw_page_keys(uint8_t *fb, int page, int pages);
void ui_nav_draw_image_keys(uint8_t *fb, int page, int pages);
int ui_nav_key_center_x(int key);
int ui_nav_page_key_hit(uint16_t x, uint16_t y);
int ui_nav_page_key_step(int key, int page, int pages);
void ui_nav_draw_reader_back_key(uint8_t *fb);
EpdRect ui_nav_reader_back_rect(void);
bool ui_nav_back_hint_contains(int x, int y);
bool ui_nav_old_back_contains(int x, int y);
bool ui_nav_back_target(uint16_t *x, uint16_t *y);
#endif
void ui_nav_back(uint8_t *fb, int x, int y);
/// 四栏整列热区向上扩16px，互不重叠；不改变画面和刷新区域。/ Four nonoverlapping full-column hits extend 16px upward, without changing paint or refresh bounds.
int ui_nav_hit(uint16_t x, uint16_t y);
void ui_nav_request(app_ctx_t *ctx, int index);
