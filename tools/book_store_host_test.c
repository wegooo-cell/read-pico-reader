/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 挂载与目录错误策略测试，不访问真实磁盘。
 * Mount and directory-error policy tests without real disk access.
 */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "book_store.h"
#include "read_pico_sd.h"
#include "esp_vfs_fat.h"
#include "esp_timer.h"

static bool sd_mounted;
static bool sd_invalid_present;
static int mount_calls, format_mount_calls, unmount_calls, mount_error, format_mount_error, mkdir_error, is_directory = 1, fat_error;
static int sd_mkdir_error;
static bool mount_returns_wl, wl_blank_data, wl_read_error;
static int64_t mock_now_us;
static int64_t mock_esp_timer_get_time(void) { return mock_now_us; }
static int file_mode = S_IFREG, file_error, unlink_error, forget_error, unlinks, forgets;
static bool sd_exists = true, flash_exists = true;
static bool legacy_dir;
static bool backup_exists;
static unsigned backup_probes;static bool reject_long_backup;
static int backup_mode = S_IFREG, backup_unlink_error, rename_error;
static char forgotten[BOOK_STORE_PATH_MAX];
const char* app_settings_books_dir(void) { return "/sdcard/books"; }
static int mock_mkdir(const char* path, mode_t mode) {
    (void)mode;
    errno = sd_mkdir_error && !strncmp(path, "/sdcard/", 8) ? sd_mkdir_error : mkdir_error;
    return errno ? -1 : 0;
}
static int mock_stat(const char* path, struct stat* out) {
    if (!strcmp(path, "/sdcard/book")) {
        if (!legacy_dir) { errno = ENOENT; return -1; }
        out->st_mode = S_IFDIR; return 0;
    }
    if (!strcmp(path, "/sdcard")) {
        out->st_mode = is_directory ? S_IFDIR : S_IFREG; return 0;
    }
    if (!strcmp(path, "/sdcard/books") || !strcmp(path, "/flash/books")) {
        out->st_mode = is_directory ? S_IFDIR : S_IFREG; return 0;
    }
    if (strstr(path, ".rename-backup")) {
        ++backup_probes;
        const char *base=strrchr(path,'/');
        if(reject_long_backup&&base&&strlen(base+1)>255){errno=ENAMETOOLONG;return -1;}
        if (!backup_exists) { errno = ENOENT; return -1; }
        out->st_mode = backup_mode; return 0;
    }
    if (file_error) { errno = file_error; return -1; }
    bool exists = !strncmp(path, "/sdcard/", 8) ? sd_exists : flash_exists;
    if (!exists) { errno = ENOENT; return -1; }
    out->st_mode = file_mode; return 0;
}
static int mock_unlink(const char* path) {
    ++unlinks;
    if (strstr(path, ".rename-backup")) {
        if (backup_unlink_error) { errno = backup_unlink_error; return -1; }
        backup_exists = false; return 0;
    }
    if (unlink_error) { errno = unlink_error; return -1; }
    if (!strncmp(path, "/sdcard/", 8)) sd_exists = false; else flash_exists = false;
    return 0;
}
static int mock_rename(const char* from, const char* to) {
    assert(strstr(from, ".rename-backup") && !strstr(to, ".rename-backup"));
    if (rename_error) { errno = rename_error; return -1; }
    assert(backup_exists); backup_exists = false; sd_exists = true; return 0;
}
esp_err_t book_progress_forget(const char* path) {
    ++forgets; strcpy(forgotten, path); return forget_error;
}
#ifndef ESP_ERR_NO_MEM
#define ESP_ERR_NO_MEM 0x101
#endif
#define mkdir mock_mkdir
#define stat(path, out) mock_stat(path, out)
#define lstat(path, out) mock_stat(path, out)
#define unlink mock_unlink
#define rename mock_rename
#define esp_timer_get_time mock_esp_timer_get_time
#include "../main/book/book_store.c"
#undef mkdir
#undef stat
#undef lstat
#undef unlink
#undef rename
#undef esp_timer_get_time

esp_err_t read_pico_sd_get_info(read_pico_sd_info_t* out) {
    memset(out, 0, sizeof(*out)); out->mounted = sd_mounted;
    out->present = sd_mounted || sd_invalid_present; return ESP_OK;
}
esp_err_t esp_vfs_fat_spiflash_mount_rw_wl(const char* path, const char* label,
    const esp_vfs_fat_mount_config_t* config, wl_handle_t* out) {
#if KIIKO_S31_SINGLE_READER
    assert(!strcmp(path, "/flash") && !strcmp(label, "font"));
#else
    assert(!strcmp(path, "/flash") && !strcmp(label, "storage"));
#endif
    assert(config->max_files == 4 && config->allocation_unit_size == 4096);
    ++mount_calls;
    if (config->format_if_mount_failed) {
        ++format_mount_calls;
        if (!format_mount_error) { *out = 1; return ESP_OK; }
        if (mount_returns_wl) *out = 1;
        return format_mount_error;
    }
    if (!mount_error) { *out = 1; return ESP_OK; }
    if (mount_returns_wl) *out = 1;
    return mount_error;
}
esp_err_t wl_unmount(wl_handle_t handle){assert(handle==1);++unmount_calls;return ESP_OK;}
size_t wl_size(wl_handle_t handle){assert(handle==1);return 512;}
esp_err_t wl_read(wl_handle_t handle,size_t at,void *data,size_t size){
    assert(handle==1);(void)at;
    if (wl_read_error) return ESP_FAIL;
    memset(data, wl_blank_data ? 0xff : 0x55, size);
    return ESP_OK;
}
esp_err_t esp_vfs_fat_info(const char* path, uint64_t* total, uint64_t* free_bytes) {
    assert(!strcmp(path, "/flash") || !strcmp(path, "/sdcard"));
    *total = 9999; *free_bytes = 1234; return fat_error;
}

int main(void) {
    book_store_root_t roots[BOOK_STORE_ROOT_MAX], upload;
    (void)roots; (void)upload;
    int n = -1;
    assert(!book_store_flash_ready());
    assert(book_store_roots(NULL, &n) == ESP_ERR_INVALID_ARG);

    /* Fault-injection: non-blank ESP_FAIL with WL handle probes once and blocks background retries (incl. flash_root). */
    mount_calls = format_mount_calls = unmount_calls = 0;
    mock_now_us = 1000000;
    mount_error = ESP_FAIL; format_mount_error = 0; mount_returns_wl = true; wl_blank_data = false; wl_read_error = false;
    assert(book_store_prepare_flash() == ESP_FAIL);
    assert(mount_calls == 1 && format_mount_calls == 0 && unmount_calls == 1 && s_flash_format_blocked && !book_store_flash_ready());
    assert(book_store_prepare_flash() == ESP_FAIL && mount_calls == 1 && unmount_calls == 1);
    mock_now_us += INT64_C(30000000);
    assert(book_store_prepare_flash() == ESP_FAIL && mount_calls == 1 && unmount_calls == 1);
#if !KIIKO_PICO_RESCUE_LAYOUT && !KIIKO_S31_SINGLE_READER
    assert(book_store_roots(roots, &n) == ESP_FAIL && n == 0 && mount_calls == 1 && unmount_calls == 1);
    assert(book_store_roots_degraded() && book_store_root_errors() == BOOK_STORE_ROOT_ERROR_FLASH);
#endif
    /* Explicit retry probes once; still non-blank -> remains blocked. */
    assert(book_store_retry_flash() == ESP_FAIL && mount_calls == 2 && unmount_calls == 2 && s_flash_format_blocked);
    mock_now_us += INT64_C(30000000);
    assert(book_store_prepare_flash() == ESP_FAIL && mount_calls == 2 && unmount_calls == 2);

    /* Erase to blank -> explicit retry auto-formats, clears lock, and recovers. */
    wl_blank_data = true;
    unsigned rev_before_format = book_store_revision();
    assert(book_store_retry_flash() == ESP_OK);
    assert(mount_calls == 4 && format_mount_calls == 1 && unmount_calls == 3);
    assert(book_store_flash_ready() && !s_flash_format_blocked && s_flash_retry_us == 0);
    assert(book_store_revision() == rev_before_format + 1);

    /* Transient errors (ESP_ERR_NO_MEM, wl_mount failure without handle, blank format failure) never falsely lock. */
    s_wl = WL_INVALID_HANDLE; s_flash_error = ESP_OK; s_flash_retry_us = 0; s_flash_format_blocked = false;
    mount_calls = format_mount_calls = unmount_calls = 0;
    mount_error = ESP_ERR_NO_MEM; mount_returns_wl = false;
    assert(book_store_prepare_flash() == ESP_ERR_NO_MEM && !s_flash_format_blocked && mount_calls == 1);
    assert(book_store_prepare_flash() == ESP_ERR_NO_MEM && mount_calls == 1);
    mock_now_us += INT64_C(10000000);
    mount_error = ESP_FAIL; mount_returns_wl = false;
    assert(book_store_prepare_flash() == ESP_FAIL && !s_flash_format_blocked && mount_calls == 2 && unmount_calls == 0);
#if !KIIKO_PICO_RESCUE_LAYOUT && !KIIKO_S31_SINGLE_READER
    assert(book_store_roots(roots, &n) == ESP_FAIL && mount_calls == 2);
#endif
    mock_now_us += INT64_C(10000000);
    mount_error = ESP_FAIL; mount_returns_wl = true; wl_blank_data = true; format_mount_error = ESP_FAIL;
    assert(book_store_prepare_flash() == ESP_FAIL && !s_flash_format_blocked && mount_calls == 4 && format_mount_calls == 1 && unmount_calls == 2);
    mock_now_us += INT64_C(10000000);
    format_mount_error = 0;
    assert(book_store_prepare_flash() == ESP_OK && book_store_flash_ready() && !s_flash_format_blocked);

    /* Reset state for existing book_store root/delete regression suite. */
    s_wl = WL_INVALID_HANDLE; s_flash_error = ESP_OK; s_flash_retry_us = 0; s_flash_format_blocked = false;
    mount_calls = format_mount_calls = unmount_calls = 0;
    mount_returns_wl = false; wl_blank_data = false; format_mount_error = 0;
#if !KIIKO_S31_SINGLE_READER
    mount_error = ESP_FAIL;
    assert(book_store_roots(roots, &n) == ESP_FAIL && n == 0);
    assert(book_store_roots_degraded());
    assert(book_store_root_errors()==BOOK_STORE_ROOT_ERROR_FLASH);
    sd_mounted = true;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && !roots[0].is_flash);
    assert(book_store_roots_degraded());
    assert(book_store_root_errors()==BOOK_STORE_ROOT_ERROR_FLASH);
    assert(book_store_upload_root(&upload) == ESP_OK && !upload.is_flash);
    unsigned before_recovery=book_store_revision();
    mount_error = 0;
    mock_now_us += INT64_C(10000000);
    assert(book_store_roots(roots, &n) == ESP_OK && n == 2);
    assert(!book_store_roots_degraded());
    assert(!roots[0].is_flash && roots[1].is_flash && book_store_flash_ready());
    assert(book_store_root_errors()==0&&book_store_revision()==before_recovery+1);
    legacy_dir = true;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 3);
    assert(!strcmp(roots[0].path, "/sdcard/book") && !strcmp(roots[1].path, "/sdcard/books") && roots[2].is_flash);
    legacy_dir = false;
    int calls = mount_calls;
    assert(book_store_roots(roots, &n) == ESP_OK && mount_calls == calls);
    sd_mkdir_error = EACCES;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && roots[0].is_flash && book_store_roots_degraded());
    assert(book_store_root_errors()==BOOK_STORE_ROOT_ERROR_CARD);
    sd_mkdir_error = 0;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 2 && !book_store_roots_degraded());
    assert(book_store_file_limit(&roots[0]) == SIZE_MAX);
    assert(book_store_file_limit(&roots[1]) == 1024 * 1024);
    assert(book_store_free_bytes(&roots[1]) == 1234);
    fat_error = ESP_FAIL; assert(book_store_free_bytes(&roots[0]) == 0);
    mkdir_error = EEXIST;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 2);
    is_directory = 0;
    assert(book_store_roots(roots, &n) == ESP_FAIL && n == 0);
    assert(book_store_root_errors()==(BOOK_STORE_ROOT_ERROR_CARD|BOOK_STORE_ROOT_ERROR_FLASH));
    assert(book_store_upload_root(&upload) == ESP_FAIL);
    mkdir_error = EACCES;
    assert(book_store_upload_root(&upload) == ESP_FAIL);
    mkdir_error = 0; sd_mounted = false;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && roots[0].is_flash);
    assert(!book_store_roots_degraded());
    assert(book_store_upload_root(&upload) == ESP_OK && upload.is_flash);
    sd_invalid_present = true;
    assert(book_store_upload_root(&upload) == ESP_ERR_INVALID_STATE && !upload.path[0]);
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && book_store_roots_degraded());
    assert(book_store_root_errors()==BOOK_STORE_ROOT_ERROR_CARD);
    book_store_root_t removed_root = {.path = "/sdcard/books", .is_flash = false};
    assert(book_store_free_bytes(&removed_root) == 0);
    sd_invalid_present = false;
    // 取消由调用方不调用删除实现；以下计数从零开始。/ Cancellation is represented by no delete call; counters start at zero.
    assert(!unlinks && !forgets);
    sd_mounted = true; is_directory = 1;
    const char* path = "/sdcard/books/同名.TXT";
    bool removed = true;
    unsigned revision = book_store_revision();
    const char* invalid[] = {"/sdcard/books/../escape.txt", "/sdcard/../escape.txt", "/sdcard//x.txt",
        "/sdcard/books/sub/", "/sdcard/books2/x.bin",
        "/flash/books/..\\x.epub", "/flash/books/x.bin", "/sdcard/books/", "/other/books/x.txt"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        assert(book_store_delete(invalid[i], &removed) != ESP_OK && !removed);
    }
    file_mode = S_IFDIR;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed);
    file_mode = S_IFLNK;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed);
    file_mode = S_IFREG; file_error = EACCES;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed);
    file_error = 0; unlink_error = EACCES;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed && !forgets && sd_exists);
    unlink_error = 0; forget_error = ESP_FAIL;
    assert(book_store_delete(path, &removed) == ESP_FAIL && removed && !sd_exists && flash_exists);
    assert(forgets == 1 && !strcmp(forgotten, path));
    int prior_unlinks = unlinks;
    forget_error = 0;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && unlinks == prior_unlinks && forgets == 2);
    assert(book_store_delete("/flash/books/同名.epub", &removed) == ESP_OK && removed && !flash_exists);
    assert(!strcmp(forgotten, "/flash/books/同名.epub"));
    assert(book_store_revision() == revision);
    // 模拟下次启动恢复条件：删除成功不得留可复活的备份。/ Successful deletion must leave no backup eligible for startup restoration.
    sd_exists = backup_exists = true;
    backup_unlink_error = EACCES;
    int previous_forgets = forgets;
    assert(book_store_delete(path, &removed) == ESP_FAIL && !removed && sd_exists && backup_exists && forgets == previous_forgets);
    backup_unlink_error = 0;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && !sd_exists && !backup_exists);
    backup_exists = true; rename_error = EACCES;
    assert(book_store_delete(path, &removed) == ESP_FAIL && !removed && !sd_exists && backup_exists);
    rename_error = 0; unlink_error = EACCES;
    assert(book_store_delete(path, &removed) == ESP_FAIL && !removed && sd_exists && !backup_exists);
    unlink_error = 0;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && !sd_exists && !backup_exists);
    backup_exists = true;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && !sd_exists && !backup_exists);
    sd_exists = backup_exists = true; backup_mode = S_IFLNK;
    assert(book_store_delete(path, &removed) == ESP_ERR_INVALID_ARG && !removed && sd_exists && backup_exists);
    backup_mode = S_IFDIR;
    assert(book_store_delete(path, &removed) == ESP_ERR_INVALID_ARG && !removed && sd_exists && backup_exists);
    backup_exists = false; backup_mode = S_IFREG;
    char long_path[BOOK_STORE_PATH_MAX];
    strcpy(long_path, "/sdcard/books/");
    memset(long_path + 14, 'x', 251);
    strcpy(long_path + 265, ".txt");
    sd_exists = true;
    assert(book_store_delete(long_path, &removed) == ESP_OK && removed && !strcmp(forgotten, long_path));
    memset(long_path + 14, 'x', 252);
    strcpy(long_path + 266, ".txt");
    assert(book_store_delete(long_path, &removed) == ESP_ERR_INVALID_ARG && !removed);
    // 最大合法英文文件名不能探测根本不存在的超长备份；UTF-8按字符单元而非字节判断。
    // Maximal ASCII names must not probe impossible backups; UTF-8 uses character units, not bytes.
    strcpy(long_path,"/sdcard/books/");memset(long_path+14,'x',251);strcpy(long_path+265,".txt");
    sd_exists=true;reject_long_backup=true;unsigned probes=backup_probes;
    assert(book_store_delete(long_path,&removed)==ESP_OK&&removed&&backup_probes==probes);
    strcpy(long_path,"/sdcard/books/");for(unsigned i=0;i<80;++i)memcpy(long_path+14+3*i,"书",3);strcpy(long_path+254,".txt");
    sd_exists=true;reject_long_backup=false;probes=backup_probes;
    assert(book_store_delete(long_path,&removed)==ESP_OK&&removed&&backup_probes==probes+1);
    sd_exists=true;assert(book_store_delete("/sdcard/books/很长...的书名.epub",&removed)==ESP_OK&&removed);
    assert(book_store_delete("/sdcard/books/../foreign.epub",&removed)==ESP_ERR_INVALID_ARG&&!removed);
    assert(book_store_delete("/sdcard/books/./foreign.epub",&removed)==ESP_ERR_INVALID_ARG&&!removed);
    sd_mounted = false;
    assert(book_store_delete(path, &removed) == ESP_ERR_INVALID_STATE && !removed);
    s_wl = WL_INVALID_HANDLE;
    assert(book_store_delete("/flash/books/同名.epub", &removed) == ESP_ERR_INVALID_STATE && !removed);
    assert(book_store_delete(NULL, &removed) == ESP_ERR_INVALID_ARG && !removed);
    assert(book_store_delete(path, NULL) == ESP_ERR_INVALID_ARG);
    // 书架会列出 books 子目录里的书，也会补入文件管理在卡内任意位置打开过的书；这些书也必须能删。
    // The shelf lists nested books and books opened elsewhere on the card, so deletion must accept them.
    sd_mounted = true; sd_exists = true; backup_exists = false; file_error = 0; file_mode = S_IFREG;
    const char* nested[] = {"/sdcard/books/sub/深层/某本.txt", "/sdcard/小说/另一本.EPUB", "/sdcard/另一本.epub"};
    for (size_t i = 0; i < sizeof(nested) / sizeof(*nested); ++i) {
        sd_exists = true;
        assert(book_store_delete(nested[i], &removed) == ESP_OK && removed && !sd_exists);
        assert(!strcmp(forgotten, nested[i]));
    }
    puts("book store: mount fallback, precedence, capacity, lazy init and directory errors passed");
    puts("book delete: path bounds, symlinks, unlink failure, partial cleanup, retry and root isolation passed");
#else
    puts("book store (S31 single-reader): format block, explicit retry, blank auto-format and transient retries passed");
#endif
}
