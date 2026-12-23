/* SPDX-License-Identifier: Apache-2.0
 * 中文：轻量底栏边界，绘制和刷新共用，防止局部扫描碰到固定图标。
 * English: Lightweight navigation bounds shared by painting and presentation to protect fixed icons.
 */
#pragma once
#define UI_NAV_TOP 1096
// 只扩大触控热区，不移动图标或改变内容/底栏的刷新边界。
// Expand touch admission only; icons and content/navigation refresh boundaries stay fixed.
#define UI_NAV_TOUCH_TOP (UI_NAV_TOP - 16)
#define UI_NAV_MARKER_TOP (UI_NAV_TOP + 1)
#define UI_NAV_MARKER_BOTTOM (UI_NAV_TOP + 6)
#define UI_NAV_MARKER_SCAN_END ((UI_NAV_MARKER_BOTTOM + 31) & ~31)
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
#define UI_NAV_SELECTION_TOP (UI_NAV_TOP + 20)
#define UI_NAV_SELECTION_BOTTOM (UI_NAV_SELECTION_TOP + 64)
#define UI_NAV_BACK_TOP 1163
#define UI_NAV_KEY_CENTER_Y 1191
#if KIIKO_S31_SINGLE_READER
#define UI_NAV_S31_CIRCLE_X 52
#define UI_NAV_S31_LEFT_X 442
#define UI_NAV_S31_RIGHT_X 606
#define UI_NAV_BACK_LEFT (UI_NAV_S31_RIGHT_X - 64)
#define UI_NAV_BACK_WIDTH 128
#else
#define UI_NAV_BACK_LEFT 506
#define UI_NAV_BACK_WIDTH 128
#endif
#endif
// 内容向内收至32列边界。
// Round content inward to 32 columns; marker-only or fused fast scans end before any icon ink.
#define UI_NAV_REFRESH_END (UI_NAV_TOP & ~31)
#if KIIKO_S31_SINGLE_READER
#define UI_HOME_COVERS_REFRESH_TOP 768
#define UI_HOME_COVERS_REFRESH_END 1024
#endif
