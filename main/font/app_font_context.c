/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * 用户修订：异常启动暂用内建字体，避免自动重载故障资源；不覆盖用户字体设置。
 * User revision: recovery starts use the built-in face without retrying faulty resources or overwriting saved font choices.
 * 中文：系统默认使用内建思源黑体子集，TF 卡黑体补足缺字；用户选择的字体覆盖默认外观。
 * English: The built-in Source Han Sans face is the default; the SD face fills missing glyphs and explicit choices override it.
 * 用户修订：票根始终借用系统字体，浅睡解锁恢复锁屏前的实际字体和上下文，不覆盖保存的选择。
 * User revision: tickets always borrow the system face; light-sleep wake restores the actual previous face/context without altering saved choices.
 */
#include "app_font_context.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "settings.h"
#include "boot_state.h"
#include "ttf_font.h"
#include "ui_kit.h"
#include "ui_nav.h"
#if KIIKO_BOARD_METALIO47
#include "esp_timer.h"
#include "esp_log.h"
#include "read_pico_sd.h"
#include "sleep.h"
#endif
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
#include <dirent.h>
#include <errno.h>
#include <unistd.h>
#include "book_store.h"
#include "ui_boot_progress.h"
#include "read_pico_sd.h"
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
#include "setup_state.h"
#include "pico_mfpk.h"
#endif
#if KIIKO_PICO_RESCUE_LAYOUT
#include "esp_vfs_fat.h"
#include "esp_log.h"
#endif
#endif

static bool s_reading;
// 失败字体按退避间隔重试；保持用户选择，避免反复卸载当前槽。/ Back off failed faces without changing the saved choice or repeatedly unloading the active slot.
static char s_rejected[TTF_FONT_PATH_MAX];
static time_t s_rejected_mtime;
static off_t s_rejected_size;
#if KIIKO_BOARD_METALIO47
static int64_t s_rejected_retry_us;
static unsigned s_rejected_attempts;
#endif
static bool font_file(const char *path, struct stat *st) {
    return path && stat(path, st) == 0 && S_ISREG(st->st_mode) && st->st_size > 0;
}

#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
static const char *const s_system_font_banks[] = {
    "/flash/sysfont1/", "/flash/sysfont2/", "/flash/sysfont3/",
};
#if KIIKO_PICO_RESCUE_LAYOUT
enum { FONT_FAT_RESERVE = 4096 };
static uint64_t s_font_available;
#else
enum { INTERNAL_FONT_LIMIT = 2304 * 1024 };
#endif

static bool font_in_bank(const char *path, const char *bank) {
    return path && !strncmp(path, bank, strlen(bank));
}

bool app_font_is_internal(const char *path) {
    for (size_t i = 0; i < sizeof(s_system_font_banks) / sizeof(*s_system_font_banks); ++i)
        if (font_in_bank(path, s_system_font_banks[i])) return true;
    return false;
}
#endif

#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
static const char *system_path(void) {
    const char *chosen = app_settings_system_font_path();
    return !pico_boot_recovery() && chosen[0] ? chosen : TTF_FONT_BUILTIN;
}
#else
static const char* system_path(char fallback[TTF_FONT_PATH_MAX]) {
    if (pico_boot_recovery()) return TTF_FONT_BUILTIN;
#if KIIKO_BOARD_METALIO47
    if(app_sleep_media_pending() || !read_pico_sd_io_ready())return ttf_font_path();
#endif
    const char* chosen = app_settings_system_font_path();
    if (chosen[0]) return chosen;
    if (snprintf(fallback, TTF_FONT_PATH_MAX, "%s/Hei.ttf", app_settings_fonts_dir()) >= TTF_FONT_PATH_MAX)
        return TTF_FONT_BUILTIN;
    struct stat st;
    if (stat(fallback, &st) == 0 && S_ISREG(st.st_mode)) return fallback;
    if (!ttf_font_count()) ttf_font_scan();
    const ttf_font_item_t *item = ttf_font_item(0);
    return item && font_file(item->path, &st) ? item->path : TTF_FONT_BUILTIN;
}

#endif

static bool activate(const char* path) {
#if KIIKO_BOARD_METALIO47
    // 有意暂停TF时不stat/卸载旧槽；挂载恢复后沿原选择重试。
    // Do not stat/unload retained faces while media is intentionally paused; retry the saved choice after mount.
#if KIIKO_S31_SINGLE_READER
    if (app_font_is_internal(path) && book_store_prepare_flash() != ESP_OK) path = TTF_FONT_BUILTIN;
    if (!strncmp(path, "/sdcard/", 8) && (app_sleep_media_pending() || !read_pico_sd_io_ready())) return false;
#else
    if (!ttf_font_path_is_builtin(path) && (app_sleep_media_pending() || !read_pico_sd_io_ready())) return false;
#endif
    const bool had_builtin=ttf_font_ready()&&ttf_font_is_builtin();
#else
    if ((app_font_is_internal(path) && book_store_prepare_flash() != ESP_OK) ||
        (!strncmp(path, "/sdcard/", 8) && (read_pico_sd_space_busy() || !read_pico_sd_io_ready())))
        path = TTF_FONT_BUILTIN;
#endif
    struct stat st = {0};
    bool builtin = ttf_font_path_is_builtin(path);
    bool valid = builtin || font_file(path, &st);
    bool rejected = !builtin && !strcmp(s_rejected, path) &&
        s_rejected_mtime == st.st_mtime && s_rejected_size == st.st_size;
#if KIIKO_BOARD_METALIO47
    // 唤醒时的解析错误也可能是短暂状态；所有失败都有限速的下一次机会。
    // Wake-time parse failures may be transient too; every failure gets a rate-limited retry.
    if (valid && ttf_font_ready() && !strcmp(ttf_font_path(), path)) {
        if (!builtin) { s_rejected[0]=0; s_rejected_attempts=0; }
        return false;
    }
    if (rejected && s_rejected_retry_us && esp_timer_get_time() >= s_rejected_retry_us)
        rejected=false;
#endif
    if (!valid || rejected) path = TTF_FONT_BUILTIN;
    if (ttf_font_ready() && !strcmp(ttf_font_path(), path)) return false;
#if KIIKO_BOARD_METALIO47
    esp_err_t err=ttf_font_open(path);
    if (err == ESP_OK) {
#else
    if (ttf_font_open(path) == ESP_OK) {
#endif
        if (!ttf_font_path_is_builtin(path)) s_rejected[0] = 0;
#if KIIKO_BOARD_METALIO47
        if (!ttf_font_path_is_builtin(path)) s_rejected_attempts=0;
#endif
        return true;
    }
    if (!ttf_font_path_is_builtin(path)) {
#if KIIKO_BOARD_METALIO47
        if (strcmp(s_rejected,path) || s_rejected_mtime!=st.st_mtime || s_rejected_size!=st.st_size)
            s_rejected_attempts=0;
        static const unsigned retry_ms[]={1000,3000,10000,30000,300000};
        unsigned index=s_rejected_attempts<4?s_rejected_attempts:4;
        if(s_rejected_attempts<5)++s_rejected_attempts;
        s_rejected_retry_us=esp_timer_get_time()+(int64_t)retry_ms[index]*1000;
        ESP_LOGW("font_context","font load failed: %s err=%s retry_ms=%u",path,esp_err_to_name(err),retry_ms[index]);
#endif
        snprintf(s_rejected, sizeof(s_rejected), "%s", path);
        s_rejected_mtime = st.st_mtime;
        s_rejected_size = st.st_size;
    }
#if KIIKO_BOARD_METALIO47
    if (ttf_font_ready() && ttf_font_is_builtin()) return !had_builtin;
#else
    if (ttf_font_ready() && ttf_font_is_builtin()) return false;
#endif
    return ttf_font_open_builtin() == ESP_OK;
}

bool app_font_activate_system(void) {
    s_reading = false;
#if !KIIKO_BOARD_METALIO47
    ttf_font_set_reader_context(false);
#endif
    ttf_set_stroke_adjust(0);
    ttf_set_antialias(true);
    const char* chosen = app_settings_system_font_path();
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    char fallback[TTF_FONT_PATH_MAX];
    const char* path = system_path(fallback);
#else
    const char *path = system_path();
#endif
    bool changed = activate(path);
    // 未选字体时由内建思源黑体绘制界面；TTF 仍保留完整字库供文件名缺字回退。
    // Built-in Source Han Sans draws default UI; the full TTF remains loaded for missing glyphs.
    ui_text_set_system_font(!pico_boot_recovery() && chosen[0] && ttf_font_ready() &&
                           !strcmp(chosen, ttf_font_path()) && !ttf_font_is_builtin());
    ui_text_set_system_scale(true);
    ui_nav_status_font_context(false, changed);
    return changed;
}

#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
static void clear_system_font_bank(const char *bank) {
    DIR *dir = opendir(bank);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char path[TTF_FONT_PATH_MAX];
        const int n = snprintf(path, sizeof(path), "%s%s", bank, entry->d_name);
        if (n > 0 && n < (int)sizeof(path)) (void)unlink(path);
    }
    closedir(dir);
}

static bool validate_system_font(void *unused) {
    (void)unused;
    return ttf_font_slot_ready(ttf_font_selected());
}

#if KIIKO_PICO_RESCUE_LAYOUT
enum { APP_FONT_ERR_VOLUME_UNAVAILABLE = 0x7f01 };
static esp_err_t install_system_pack(const char *source, const char *destination,
                                     size_t available, pico_mfpk_progress_fn progress) {
    // 精简 TTF 暂放未使用的字体目录，给成品包的索引和 FAT 分配留余量。
    // Stage the subset in the inactive bank, allowing space for the final index and FAT allocation.
    const size_t overhead = 16 * 1024;
    if (available <= 2 * overhead) return PICO_MFPK_ERR_NO_SPACE;
    char staging[TTF_FONT_PATH_MAX];
    const size_t bank_len = strrchr(destination, '/') - destination + 1;
    snprintf(staging, sizeof(staging), "%.*s.ui-subset.ttf", (int)bank_len, destination);

    esp_err_t status = ttf_font_convert_system(source, staging, available - 2 * overhead);
    if (status == ESP_ERR_INVALID_SIZE) status = PICO_MFPK_ERR_NO_SPACE;
    if (status == ESP_OK) {
        struct stat subset;
        if (!font_file(staging, &subset)) status = ESP_FAIL;
        else status = pico_mfpk_install_ui_subset(source, staging, destination,
                                                  available - (size_t)subset.st_size - overhead, progress);
    }
    (void)unlink(staging);
    uint32_t media, mount;
    if (status == ESP_OK && (!read_pico_sd_cover_identity(&media, &mount) ||
        !pico_mfpk_ui_origin_save(destination, source, media))) status = ESP_FAIL;
    return status;
}
#endif

static esp_err_t install_system_font(const char *source, const char *destination,
                                     size_t available, const char *prior, bool show_progress) {
    const bool installing = source && destination[0];
    if (installing) {
#if KIIKO_PICO_RESCUE_LAYOUT
        const esp_err_t status = install_system_pack(source, destination, available,
                                                      show_progress ? ui_loading_centered_report : NULL);
#else
        (void)show_progress;
#if KIIKO_S31_SINGLE_READER
        uint32_t media, mount;
        if (!read_pico_sd_cover_identity(&media, &mount)) return ESP_ERR_INVALID_STATE;
#endif
        esp_err_t status = ttf_font_convert_system(source, destination, available);
#if KIIKO_S31_SINGLE_READER
        uint32_t current_media, current_mount;
        if (status == ESP_OK && (!read_pico_sd_cover_identity(&current_media, &current_mount) ||
            media != current_media || mount != current_mount ||
            !pico_mfpk_ui_origin_save(destination, source, media)))
            status = ESP_ERR_INVALID_STATE;
#endif
#endif
        if (status != ESP_OK) {
            (void)unlink(destination);
            return status;
        }
    }
    if (destination[0] && !ttf_font_draw_with_path(destination, validate_system_font, NULL)) {
        if (installing) (void)unlink(destination);
        return ESP_ERR_INVALID_RESPONSE;
    }
#if KIIKO_PICO_RESCUE_LAYOUT
    if (show_progress) ui_loading_centered_report(92);
#endif

    app_settings_set_system_font_path(destination);
    if (strcmp(destination, app_settings_system_font_path())) {
        if (installing) (void)unlink(destination);
        return ESP_FAIL;
    }
    s_rejected[0] = 0;
    app_font_activate_system();
    const char *active = destination[0] ? destination : TTF_FONT_BUILTIN;
    if (strcmp(active, ttf_font_path())) {
        app_settings_set_system_font_path(prior);
        if (!strcmp(prior, app_settings_system_font_path())) {
            app_font_activate_system();
            if (installing) (void)unlink(destination);
        }
        return ESP_ERR_INVALID_RESPONSE;
    }
    const char *reader = app_settings_font_path();
    if (app_font_is_internal(prior) && strcmp(prior, destination) && (strcmp(prior, reader)
#if KIIKO_PICO_RESCUE_LAYOUT
        || !pico_mfpk_name(reader)
#endif
        )) {
        (void)unlink(prior);
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
        pico_mfpk_ui_origin_remove(prior);
#endif
    }
#if KIIKO_PICO_RESCUE_LAYOUT
    if (show_progress) ui_loading_centered_report(96);
#endif
    return ESP_OK;
}

esp_err_t app_font_select_system(const char *source, EpdiyHighlevelState *hl) {
    if (!source) source = "";
    char prior[TTF_FONT_PATH_MAX];
    strlcpy(prior, app_settings_system_font_path(), sizeof(prior));
    if ((!source[0] || app_font_is_internal(source)) && !strcmp(prior, source)) return ESP_OK;
    if (source[0] && (strncmp(source, "/sdcard/", 8) || !read_pico_sd_io_ready())) return ESP_ERR_INVALID_STATE;

    const char *bank = NULL;
    char destination[TTF_FONT_PATH_MAX] = "";
    struct stat input;
    size_t available = 0;
    if (source[0]) {
        if (!font_file(source, &input)) return ESP_ERR_INVALID_STATE;
        esp_err_t status = book_store_prepare_flash();
#if KIIKO_PICO_RESCUE_LAYOUT
        if (status != ESP_OK && status != ESP_ERR_NO_MEM) return APP_FONT_ERR_VOLUME_UNAVAILABLE;
#endif
        if (status != ESP_OK) return status;
        const char *reader = app_settings_font_path();
#if KIIKO_PICO_RESCUE_LAYOUT
        s_font_available = 0;
        uint32_t media, mount;
        char current_source[TTF_FONT_PATH_MAX];
        if (app_font_is_internal(prior) && read_pico_sd_cover_identity(&media, &mount) &&
            pico_mfpk_ui_origin_read(prior, media, current_source, sizeof(current_source)) &&
            !strcmp(source, current_source) && pico_mfpk_matches_source(prior, source)) return ESP_OK;
        // Legacy installed subsets could only be the interface font.
        if (!pico_mfpk_name(reader)) reader = NULL;
#endif
        for (size_t i = 0; i < sizeof(s_system_font_banks) / sizeof(*s_system_font_banks); ++i) {
            const char *candidate = s_system_font_banks[i];
            if (font_in_bank(prior, candidate) || font_in_bank(reader, candidate)) continue;
            clear_system_font_bank(candidate);
            if (!bank) bank = candidate;
        }
        if (!bank) return ESP_ERR_INVALID_STATE;
        char directory[32];
        snprintf(directory, sizeof(directory), "%.*s", (int)strlen(bank) - 1, bank);
        if (mkdir(directory, 0775) != 0 && errno != EEXIST) return ESP_FAIL;
        const char *name = strrchr(source, '/') + 1;
#if KIIKO_PICO_RESCUE_LAYOUT
        const char *extension = strrchr(name, '.');
        if (!extension || extension == name) return ESP_ERR_INVALID_ARG;
        const int n = snprintf(destination, sizeof(destination), "%s%.*s.mfpk", bank,
                               (int)(extension - name), name);
#else
        const int n = snprintf(destination, sizeof(destination), "%s%s", bank, name);
#endif
        if (n <= 0 || n >= (int)sizeof(destination)) return ESP_ERR_INVALID_ARG;
#if KIIKO_PICO_RESCUE_LAYOUT
        uint64_t total = 0, free_bytes = 0;
        status = esp_vfs_fat_info("/flash", &total, &free_bytes);
        if (status != ESP_OK) {
            ESP_LOGW("font_context", "font partition space query failed: %s", esp_err_to_name(status));
            return ESP_FAIL;
        }
        s_font_available = free_bytes > FONT_FAT_RESERVE ? free_bytes - FONT_FAT_RESERVE : 0;
        available = (size_t)s_font_available;
        ESP_LOGI("font_context", "font partition total=%lu free=%lu install=%lu",
                 (unsigned long)total, (unsigned long)free_bytes, (unsigned long)available);
        if (!available) return PICO_MFPK_ERR_NO_SPACE;
#else
        const book_store_root_t flash = {.path = "/flash", .is_flash = true};
        const uint64_t free_bytes = book_store_free_bytes(&flash);
        if (free_bytes < 4096) return ESP_ERR_INVALID_SIZE;
        const uint64_t usable = free_bytes - 4096;
        available = usable > INTERNAL_FONT_LIMIT ? INTERNAL_FONT_LIMIT : (size_t)usable;
#endif
    }

    if (hl) {
#if KIIKO_PICO_RESCUE_LAYOUT
        const bool english = app_setup_english();
        const char *label = source[0] ? (english ? "Converting font" : "正在转换字体")
                                      : (english ? "Loading font" : "正在加载字体");
        ui_loading_centered_start(hl, label);
#elif KIIKO_S31_SINGLE_READER
        const bool english = app_setup_english();
        ui_loading_centered_start_labeled(hl, source[0]
            ? (english ? "Converting font" : "正在转换字体")
            : (english ? "Loading font" : "正在加载字体"));
#else
        ui_loading_centered_start_labeled(hl, NULL);
#endif
    }
    const esp_err_t status = install_system_font(source, destination, available, prior, hl != NULL);
    if (hl) ui_loading_centered_finish(hl, status == ESP_OK);
    return status;
}

const char *app_font_import_error(esp_err_t status) {
    switch (status) {
#if KIIKO_PICO_RESCUE_LAYOUT
    case APP_FONT_ERR_VOLUME_UNAVAILABLE: return "机身字体区不可用，请到「系统修复」检查";
    case PICO_MFPK_ERR_NO_SPACE: {
        static char notice[100];
        // 用 KiB 保留可安装容量的精度。/ Report the actual remaining install budget.
        snprintf(notice, sizeof(notice), "字体区还可用 %lu KiB，装不下此字库",
                 (unsigned long)(s_font_available / 1024));
        return notice;
    }
    case ESP_ERR_INVALID_SIZE: return "字体包长度异常，请重新复制";
#else
    case ESP_ERR_INVALID_SIZE: return "机身空间不足，无法保存此字体";
#endif
    case ESP_ERR_INVALID_ARG: return "字体文件名太长";
    case ESP_ERR_INVALID_STATE: return "请确认 TF 卡和字体文件可用";
    case ESP_ERR_INVALID_RESPONSE: return "字体无法转换或加载";
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    case ESP_ERR_NOT_FOUND: return "找不到选中的字体，请检查 TF 卡";
    case ESP_ERR_NO_MEM: return "可用内存不足，请重试";
    case ESP_ERR_NOT_SUPPORTED: return "此字体格式暂不支持";
    case ESP_ERR_INVALID_CRC: return "字体校验失败，请重新复制";
#endif
    default: return "导入字体失败，请重试";
    }
}
#endif

bool app_font_activate_reading(void) {
    s_reading = true;
#if !KIIKO_BOARD_METALIO47
    ttf_font_set_reader_context(true);
#endif
    ttf_set_stroke_adjust_fine(app_settings_book_weight_fine());
    ttf_set_antialias(app_settings_book_antialias());
    const char* saved = pico_boot_recovery() ? TTF_FONT_BUILTIN : app_settings_font_path();
#if !KIIKO_BOARD_METALIO47
    if (app_font_is_internal(saved)
#if KIIKO_PICO_RESCUE_LAYOUT
        && !pico_mfpk_name(saved)
#endif
        ) saved = TTF_FONT_BUILTIN;
#endif
    bool changed = activate(ttf_font_path_is_builtin(saved) ? TTF_FONT_BUILTIN : saved);
    ui_text_set_system_font(false);
    ui_text_set_system_scale(false);
    ui_nav_status_font_context(true, changed);
    return changed;
}

bool app_font_retry_active(void) {
    return s_reading ? app_font_activate_reading() : app_font_activate_system();
}
#if KIIKO_BOARD_METALIO47
bool app_font_recover_media(void) {
    s_rejected[0] = 0;
    s_rejected_attempts = 0;
    s_rejected_retry_us = 0;
    return app_font_retry_active();
}
#endif

void app_font_begin_lock(app_lock_font_t *saved) {
    if (!saved) return;
    snprintf(saved->path, sizeof(saved->path), "%s", ttf_font_path());
    saved->reading = s_reading;
    app_font_activate_system();
}

void app_font_end_lock(const app_lock_font_t *saved) {
    if (!saved) return;
    s_reading = saved->reading;
#if KIIKO_BOARD_METALIO47
    const char *restore=saved->path;
    // 暂时退回内建不能覆盖阅读意图；锁屏前未加载成功的TF字体在解锁时再尝试。
    // A temporary built-in fallback does not replace reader intent; retry the selected TF face on unlock.
    if (pico_boot_recovery()) restore=TTF_FONT_BUILTIN;
    else if(s_reading && ttf_font_path_is_builtin(restore)) restore=app_settings_font_path();
    if(ttf_font_path_is_builtin(restore)) restore=TTF_FONT_BUILTIN;
    // activate的false也表示“暂缓/未改变”，不能据此卸载仍待恢复的字体。
    // False also means deferred/unchanged; it must not discard a face still awaiting IO restoration.
    if (!app_sleep_media_pending() &&
        (ttf_font_path_is_builtin(restore)||read_pico_sd_io_ready())) (void)activate(restore);
#else
    ttf_font_set_reader_context(s_reading);
    (void)activate(saved->path);
#endif
    ttf_set_stroke_adjust_fine(s_reading ? app_settings_book_weight_fine() : 0);
    ttf_set_antialias(!s_reading || app_settings_book_antialias());
    const char *chosen = app_settings_system_font_path();
    ui_text_set_system_font(!s_reading && !pico_boot_recovery() && chosen[0] &&
                           !strcmp(chosen, ttf_font_path()) && !ttf_font_is_builtin());
    ui_text_set_system_scale(!s_reading);
    ui_nav_status_font_context(s_reading, false);
}
