/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 书源根目录、挂载与容量策略，不包含界面。
 * Book roots, mounting and capacity policy without UI.
 *
 * 冻结：SD优先，内置书文件最多1MiB；进度存储早期挂载，仅经完整空白校验的逻辑区允许初始化。
 * Frozen: prefer SD; flash books stay within1MiB. Mount progress early; initialize only a fully verified erased logical data area.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define BOOK_STORE_FLASH_FILE_MAX (1024U * 1024U)
#define BOOK_STORE_PATH_MAX 288
#define BOOK_STORE_ROOT_MAX 3
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
#define BOOK_STORE_FONT_LABEL "font"
#define BOOK_STORE_FONT_SUBTYPE 0x40u
#define BOOK_STORE_FONT_ADDRESS 0x900000u
#if KIIKO_S31_SINGLE_READER
#define BOOK_STORE_FONT_SIZE 0x6f0000u
#define BOOK_STORE_LEGACY_INTERNAL_PREFIX "/flash/books/"
#define BOOK_STORE_MIGRATED_INTERNAL_PREFIX "/sdcard/books/Metalio-Internal/"
int book_store_migrate_internal_path(const char *source, char *destination, size_t capacity);
#else
#define BOOK_STORE_FONT_SIZE 0x700000u
#endif
#endif

typedef struct {
    /// 书目录绝对路径。/ Absolute book directory path.
    char path[128];
    /// 内置存储标记。/ Internal-storage marker.
    bool is_flash;
} book_store_root_t;

/// 返回可用目录，SD 在前；至少一个可用即成功。可能首次格式化内置分区。
/// Return usable roots, SD first; succeeds if any is usable. May initially format flash.
esp_err_t book_store_roots(book_store_root_t out[BOOK_STORE_ROOT_MAX], int* n);
/// 最近一次 roots 扫描有来源失败；未插 SD 不算失败，成功返回也可能为 true。
/// Whether the last roots scan lost a source; absent SD is not failure, and a successful call may still be degraded.
bool book_store_roots_degraded(void);
enum {
    BOOK_STORE_ROOT_ERROR_CARD = 1u << 0,
    BOOK_STORE_ROOT_ERROR_FLASH = 1u << 1,
};
/// 最近一次根扫描失败的来源；可用来源仍可正常读取。/ Failed sources from the last roots scan; usable roots remain readable.
unsigned book_store_root_errors(void);
/// 选择上传目录；SD 已挂载时不回退掩盖其目录错误。/ Select upload root; do not hide a mounted SD directory error.
esp_err_t book_store_upload_root(book_store_root_t* out);
/// 单文件限制；SD 为 SIZE_MAX。/ File limit; SIZE_MAX for SD.
size_t book_store_file_limit(const book_store_root_t* root);
/// 查询实时剩余容量，错误返回 0。/ Query current free capacity, returning zero on error.
uint64_t book_store_free_bytes(const book_store_root_t* root);
/// 仅查询内置分区是否已挂载，不触发挂载。/ Inspect flash mount state without mounting.
bool book_store_flash_ready(void);
/// TF卡已挂载；不探测、不重挂、不格式化。/ Inspect the mounted TF snapshot without probing,remounting or formatting.
bool book_store_card_ready(void);
/// 按需挂载机内文件系统，失败后受重试间隔限制。/ Mount internal storage with a retry interval after failure.
esp_err_t book_store_prepare_flash(void);
/// 存储维护主动检查或重建后立即重挂机内分区。/ Retry the internal mount immediately during maintenance.
esp_err_t book_store_retry_flash(void);
/// 删除已挂载根（书目录、TF 卡或内置 storage）内的普通 TXT/EPUB 书籍，然后清对应进度及 last。
/// Delete a regular TXT/EPUB book under a mounted root — a book directory, the SD card or internal
/// storage — then forget its progress and last path. Nested paths are accepted because the shelf
/// lists books in books subfolders and books the file manager opened elsewhere on the card.
/// 拒绝目录穿越、目录或链接替换以及非书籍扩展名；先清同名普通覆盖备份，仅有备份时先恢复再删除，
/// 失败不声称文件已删。
/// Rejects traversal, directories, links and non-book extensions; clear a matching regular
/// replacement backup first, restore backup-only files before deletion, and report failures as not removed.
/// removed 为文件已删或已不存在；此时 NVS 仍可能失败，可再次调用清理。调用方负责关闭句柄及通知版本。
/// removed means deleted or already absent; NVS may still fail and cleanup can be retried. Caller closes handles and notifies revision.
esp_err_t book_store_delete(const char* path, bool* removed);
/// 上传结束后由UI线程通知书架重扫；不修改已保存的阅读进度。
/// Notify a shelf rescan from the UI thread after upload without changing saved progress.
void book_store_notify_changed(void);
/// 当前内容版本，仅由UI线程读写。/ Content revision, accessed only by the UI thread.
unsigned book_store_revision(void);
