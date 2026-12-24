/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 按书籍路径保存进度，不依赖 UI 或 SD。
 * Per-path reading progress, independent of UI and SD.
 *
 * 冻结：文件大小不同不恢复；失败返回调用方并告警，不擦除其他记录。
 * 为无 RTC 的最近阅读排序，v2 使用持久序号；v1 保留续读但排序置零。
 * Frozen: do not restore changed file sizes; report and warn on failures, never erase other records.
 * Recent ordering without an RTC uses persistent v2 sequences; v1 retains resume data with order zero.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/// 调用方须串行化所有进度写入与遗忘；HTTP 退出并 join 后才交回阅读页。
/// Callers serialize progress writes and forget operations; HTTP stops and joins before returning to reading.

/// RAM change serial for UI caches; no persistent format change.
uint32_t book_progress_revision(void);
void book_progress_notify_changed(void);
/// 首次使用迁移旧 NVS 逐本进度，校验内置存储副本后再移除旧条目。
/// On first use, migrate legacy per-book progress and remove NVS entries only after read-back verification.
void book_progress_prepare(void);
/// Mount before large hardware/font allocations; migrate ahead of boot checkpoints when NVS is nearly full.
void book_progress_prepare_at_boot(void);

typedef esp_err_t (*book_progress_record_fn)(const char *key, const uint8_t *data, size_t len, void *ctx);
esp_err_t book_progress_records(book_progress_record_fn visit, void *ctx);
#ifdef ESP_PLATFORM
/// Prepare progress storage, initializing only an entirely erased data area; retain existing records.
esp_err_t book_progress_prepare_storage(void);
/// 先写独立副本，提交后才选用；中断不删除原记录。/ Stage records separately and select them only at commit; interruptions retain originals.
esp_err_t book_progress_restore_begin(void);
esp_err_t book_progress_restore_commit(void);
uint32_t book_progress_restore_generation(void);
esp_err_t book_progress_restore_rewind(uint32_t generation);
void book_progress_restore_abort(void);
bool book_progress_using_card_storage(void);
esp_err_t book_progress_restore_record(const char *key, const uint8_t *data, size_t len);
esp_err_t book_progress_clear_records(void);
#endif

typedef struct book_progress_watch book_progress_watch_t;
/// 为待保存进度创建路径监视；内存不足返回 NULL。注册/注销仅在 HTTP 停止并 join 后调用。
/// Watch pending progress for one path; return NULL on allocation failure. Register/unregister only while HTTP is stopped and joined.
book_progress_watch_t* book_progress_watch_create(const char* path);
/// HTTP 可将失效位置位；原子读取，直到注销都不复位。/ HTTP may invalidate; read atomically, never reset before destruction.
bool book_progress_watch_invalidated(const book_progress_watch_t* watch);
/// 移除并释放监视；不可与遗忘并发。/ Remove and free a watch; never run concurrently with forget.
void book_progress_watch_destroy(book_progress_watch_t* watch);

typedef struct {
    /// 文件原始字节数。/ Original file size in bytes.
    uint32_t file_size;
    /// 章节索引。/ Chapter index.
    uint16_t chapter;
    /// 章节内 UTF-8 字节偏移。/ UTF-8 byte offset within the chapter.
    uint32_t byte_off;
    /// 阅读字号。/ Reading font size.
    uint8_t px;
    /// 全书百分比。/ Whole-book percentage.
    uint8_t pct;
    /// 持久阅读顺序；保留旧字段名，v1 记录读取为 0。/ Persistent reading order; legacy field name, v1 records load as zero.
    uint32_t last_open_s;
} book_progress_t;

/// 校验版本、完整路径与文件大小后恢复；失败不改 out。/ Restore after version, full-path and size validation; leave out unchanged on failure.
/// ESP_OK为已有进度，NVS_NOT_FOUND为未读/文件替换；其他错误不允许自动写入零进度。
/// Distinguish absence from storage failure; a failed read must never start an automatic zero save.
esp_err_t book_progress_load_checked(const char* path, uint32_t size, book_progress_t* out);
bool book_progress_load(const char* path, uint32_t size, book_progress_t* out);

enum { BOOK_PROGRESS_BATCH_MAX = 64 };
typedef struct {
    const char *path; ///< 已核验完整路径 / Validated full path
    uint32_t file_size; ///< 目录扫描取得的字节数 / Size from directory scanning
    book_progress_t progress; ///< 仅found时有效 / Valid only when found
    bool found; ///< 完整路径、大小及记录校验均通过 / Path, size and record validation passed
} book_progress_query_t;
/// 最多64项共用一次只读NVS会话；打开失败返回false，旧进度与输出内容保持，found清零。
/// Up to64 queries share one read-only NVS session; errors retain progress values and clear found.
/// 命名空间不存在视为正常无进度，不重复逐本查询。/ A missing namespace is a successful empty result without repeated per-book queries.
bool book_progress_load_batch(book_progress_query_t *queries, size_t count);


/// 遍历回调：progress 只在回调期间有效，返回 false 提前结束。
/// Visit callback: progress is valid only for the duration of the call; return false to stop early.
typedef bool (*book_progress_visit_fn)(const char* path, const book_progress_t* progress, void* ctx);
/// 枚举全部已保存进度的书籍；损坏或未知版本的记录跳过并继续，顺序不保证。
/// Enumerate every path with saved progress; skip unusable or unknown-version records and keep
/// going. Order is unspecified. Returns ESP_OK when the walk finishes, including an empty set.
esp_err_t book_progress_list(book_progress_visit_fn visit, void* ctx);
/// 保存 v2 进度，忽略输入 last_open_s 并预留持久单调序号；路径最长 287 字节，碰撞拒绝覆盖。
/// Save v2 progress, replacing input last_open_s with a reserved persistent sequence; paths up to 287 bytes, reject collision overwrites.
esp_err_t book_progress_save(const char* path, const book_progress_t* progress);
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
/// PICO 的机内待写进度，绑定原卡和书籍版本。/ Persistent PICO checkpoint bound to the source card and file revision.
esp_err_t book_progress_stage(const char *path, uint32_t media, int64_t modified,
                              const book_progress_t *progress, bool latest);
/// 仅为对应原卡读取暂存位置。/ Read the staged position for the matching card only.
bool book_progress_staged(const char *path, uint32_t media, int64_t modified,
                          uint32_t size, book_progress_t *out);
/// 空闲时重放一条记录，成功后再清除机内副本。/ Replay one entry while idle and remove it after verified writes.
void book_progress_sync_staged(void);
#endif
/// 清除此路径的进度，不删除碰撞记录。/ Clear this path without deleting colliding records.
#define BOOK_PROGRESS_MOVE_CONFLICT ((esp_err_t)0x6b01)
/// Copy progress without advancing recent order; preserve source and refuse conflicting target history.
esp_err_t book_progress_copy_to(const char *old_path,const char *new_path,uint32_t size);
esp_err_t book_progress_clear(const char* path);
/// 清除此路径进度及匹配的 last；任一步失败返回错误，允许幂等重试，保留碰撞记录。
/// Forget this path's progress and matching last; return any failure, allow idempotent retries, preserve colliding records.
/// 有效路径在首次 NVS 操作前使对应待保存监视失效，失败也不回写旧文件进度。
/// Invalidate matching pending watches before any NVS operation so failures cannot restore an old file's progress.
esp_err_t book_progress_forget(const char* path);
/// 读取最后一本的路径；失败输出空串。/ Read the last book path; output an empty string on failure.
bool book_progress_last_path(char* out, size_t cap);
/// 保存最后路径；空串清除自动恢复入口。/ Save last path; empty string clears automatic restore.
esp_err_t book_progress_set_last_path(const char* path);
