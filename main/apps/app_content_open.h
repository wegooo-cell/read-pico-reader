/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：文件管理与首页请求内容页打开指定文件。
 * English: File manager and home request a specific file in the content pages.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool app_book_request_open(const char *path);
bool app_book_request_open_from_home(const char *path);
/// 一次性深睡恢复；保持保存的正文位置与全屏状态。/ One-shot deep-sleep resume with saved position and fullscreen state.
bool app_book_request_resume(const char *path, bool fullscreen);
/// 仅导出已打开阅读上下文。/ Export only an already open reader context.
bool app_book_resume_context(char *path, size_t capacity, bool *fullscreen);
/// 锁屏保存后，当前书的位置已落盘。/ The current book position is durable after the lock save.
bool app_book_checkpoint_ready(void);
bool app_image_request_open(const char *path);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
/// Check a prepared shelf index and any legacy removal record.
bool app_book_shelf_contains_prepared(const char *path);
typedef const char *(*app_image_path_at_t)(size_t index);
bool app_image_request_gallery(const char *selected, uint8_t lock_style,
                               size_t count, app_image_path_at_t path_at);
void app_files_request_image_picker(uint8_t lock_style);
void app_files_resume_image_folder(void);
void app_device_settings_resume_lock_style(void);
#endif
void app_files_request_folder(int folder);
bool app_files_request_book_action(const char *path,bool move);
bool app_book_copy_file_identity(const char *old_path,const char *new_path);
void app_book_request_manage(void);
void app_book_return_from_cover_wifi(bool connected);
/// 共用设置中的书架样式页，返回保留管理上下文。/ Reuse the settings chooser and retain the originating management context.
void app_device_settings_request_shelf_style(void);
void app_book_return_from_shelf_style(void);
bool app_book_reader_body_visible(void);
void app_book_quick_status(char *chapter, size_t chapter_cap, char *page, size_t page_cap);
bool app_book_reading_active(void);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
bool app_book_margin_drag_active(void);
#endif
void app_book_ticket_sample(int64_t now_ms, bool exposed);
/// 系统覆盖层延后计时，不关闭用户自动翻页开关。/ Defer timed turns during overlays without disabling the user switch.
void app_book_pause_auto(void);
/// 全屏触摸图不允许时钟或电量覆盖。/ Full-screen touch diagrams reject clock/power overlays.
bool app_book_status_bar_visible(void);
#if KIIKO_BOARD_METALIO47
#else
/// Pico阅读会话，包括正文上的工具面板；只读且不访问文件。/ Pico reader session, including its panels; pure, without file I/O.
#endif
#if KIIKO_BOARD_METALIO47
#include "app/app.h"
/// 共用看图入口，path可空以显示列表；透明书封只收PNG。/ Shared viewer entry; an empty path opens its list, while transparent covers accept PNG only.
bool app_image_request_lock_picker(const char *path, bool transparent);
/// 从专用看图列表返回锁屏样式，跳转主页时不保留此请求。/ Return from the scoped viewer list to lock styles; home navigation does not queue this.
void app_device_settings_resume_lock_style(void);
/// 阅读音量键固定翻页；非阅读返回false，由原页面处理。/ Fixed volume turns in the reader; false delegates non-reader views to their existing keys.
bool app_book_volume_key(app_ctx_t *ctx, int direction, app_redraw_t *redraw);
/// 仅当前正文允许AI书签，复用原书签保存/提示。/ AI bookmark only on the visible reader body, using existing persistence/notices.
bool app_book_ai_bookmark(void);
/// Return to the current shelf when the resumed file failed on an otherwise mounted card.
void app_book_wake_file_failed(app_ctx_t *ctx);
#endif
/// 模式/对比度变化时释放旧格式封面；绘制前由主循环一次调用。/ Drop obsolete cover formats once on mode/contrast changes, before drawing.
void app_book_cover_mode_changed(void);
void app_home_cover_mode_changed(void);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
/// 首次阅读画面呈现后通知首页。/ Let Home know when the book's first reading frame is presented.
void app_home_note_book_opened(const char *path, uint32_t size, uint8_t percent);
#endif
/// 开书前释放可重建的表盘底图，让解析器使用这部分 PSRAM。/ Release rebuildable clock bases before opening a book so parsing can use that PSRAM.
void app_home_release_clock_cache(void);

#include "app.h"
/// 书架外的主界面空闲时只预热第一页；导航和前台任务可直接取消。
/// Warm only the first shelf page while another root is idle; navigation and foreground work can cancel.
void app_book_shelf_prefetch_first(app_ctx_t *ctx);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
void app_book_shelf_prefetch_after_setup(app_ctx_t *ctx);
#endif
void app_book_shelf_prefetch_cancel(void);
void app_book_shelf_prefetch_reset(void);
