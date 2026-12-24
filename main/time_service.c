/* SPDX-License-Identifier: Apache-2.0
 * 中文：S3 RTC 离线走时；在线每小时校准，离线每六小时短连已保存 WiFi。
 * English: S3 RTC keeps offline time; calibrate hourly online or briefly every six hours offline.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "time_service.h"
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "read_pico_transfer.h"
#include "sleep.h"
#if KIIKO_BOARD_METALIO47 && defined(ESP_PLATFORM)
#include <sys/time.h>
#include "read_pico_pmu.h"
#include "read_pico_pmu_protocol.h"
#endif

#define CLOCK_VALID_MIN 1704067200ULL
#define CLOCK_VALID_MAX 4102444799ULL
#define CLOCK_ONLINE_INTERVAL 3600ULL
#define CLOCK_OFFLINE_INTERVAL (6ULL * 3600)
#define CLOCK_RETRY_US (5LL * 60 * 1000000)
static atomic_bool s_running;
static bool s_loaded,s_force_online,s_online_pending;
static uint64_t s_last_sync;
static int64_t s_next_attempt_us = 15000000;

static void clock_worker(void *arg) {
    (void)arg;
    uint32_t utc = 0;
    esp_err_t err = read_pico_transfer_sync_time_auto(&utc);
    ESP_LOGI("clock", "background calibration: %s", esp_err_to_name(err));
    atomic_store(&s_running, false);
    vTaskDelete(NULL);
}

void app_time_service_request_online_sync(void){
    s_online_pending=true;
    if(!atomic_load(&s_running)){s_force_online=true;s_next_attempt_us=0;}
}
bool app_time_service_online_sync_pending(void){return s_online_pending;}

void app_time_service_poll(bool idle) {
    if (!idle) return;
    if (!s_loaded) {
        nvs_handle_t handle;
#if KIIKO_BOARD_METALIO47
        if (nvs_open("mt_clock", NVS_READONLY, &handle) == ESP_OK) {
#else
        if (nvs_open("kiiko_clock", NVS_READONLY, &handle) == ESP_OK) {
#endif
            if (nvs_get_u64(handle, "last_ntp", &s_last_sync) != ESP_OK) s_last_sync = 0;
            nvs_close(handle);
        }
        if (s_last_sync < CLOCK_VALID_MIN || s_last_sync > CLOCK_VALID_MAX) s_last_sync = 0;
        s_loaded = true;
    }
    uint32_t received;
    if (read_pico_transfer_take_time_sync(&received)) {
        // 只有真实网络成功才持久化；普通重启/手动设时间不能伪装成网络校准。
        // Persist only a real network success; reboot/manual edits do not count as calibration.
        s_last_sync = received;
        (void)app_sync_time_to_pmu();
        nvs_handle_t handle;
#if KIIKO_BOARD_METALIO47
        if (nvs_open("mt_clock", NVS_READWRITE, &handle) == ESP_OK) {
#else
        if (nvs_open("kiiko_clock", NVS_READWRITE, &handle) == ESP_OK) {
#endif
            if (nvs_set_u64(handle, "last_ntp", s_last_sync) == ESP_OK) (void)nvs_commit(handle);
            nvs_close(handle);
        }
    }
    if(s_online_pending&&!s_force_online&&!atomic_load(&s_running))s_online_pending=false;
    const int64_t monotonic = esp_timer_get_time();
#if KIIKO_BOARD_METALIO47 && defined(ESP_PLATFORM)
    static int64_t s_rtc_retry_us;
    time_t sys_now = time(NULL);
    if ((sys_now < (time_t)CLOCK_VALID_MIN || sys_now > (time_t)CLOCK_VALID_MAX) &&
        monotonic >= s_rtc_retry_us) {
        s_rtc_retry_us = monotonic + 5000000LL;
        if (read_pico_pmu_cmd(PMU_CMD_TIME_GET, NULL, 0) == ESP_OK) {
            const pmu_snapshot_t *pmu = read_pico_pmu_get();
            if (pmu && pmu->time_ok && pmu->time_synced &&
                pmu->unix_sec >= CLOCK_VALID_MIN && pmu->unix_sec <= CLOCK_VALID_MAX) {
                struct timeval tv = {.tv_sec = (time_t)pmu->unix_sec, .tv_usec = 0};
                if (settimeofday(&tv, NULL) == 0)
                    ESP_LOGI("clock", "system clock recovered from Metalio PCF8563");
            }
        }
    }
#endif
    if (atomic_load(&s_running) || monotonic < s_next_attempt_us) return;
    read_pico_transfer_status_t status;
    read_pico_transfer_get_status(&status);
    bool online = status.state == READ_PICO_TRANSFER_READY &&
                  status.mode == READ_PICO_TRANSFER_MODE_STA && status.network_ready;
    if(s_force_online&&!online)return;
    if (!online && status.state != READ_PICO_TRANSFER_STOPPED) return;
    time_t now = time(NULL);
    uint64_t interval = online ? CLOCK_ONLINE_INTERVAL : CLOCK_OFFLINE_INTERVAL;
    if (!s_force_online&&now >= (time_t)s_last_sync && s_last_sync && (uint64_t)now - s_last_sync < interval) return;
    s_next_attempt_us = monotonic + CLOCK_RETRY_US;
    if (!online) {
        char ssid[33]; bool configured = false;
        if (read_pico_transfer_get_saved_wifi(ssid, &configured) != ESP_OK || !configured) return;
    }
    atomic_store(&s_running, true);
    // 仅对时期间保留任务栈；不创建常驻无线任务或页面缓存。
    // Keep a task stack only during calibration; no permanent radio task or page cache.
    if (xTaskCreate(clock_worker, "rtc_sync", 6144, NULL, 1, NULL) != pdPASS) {
        atomic_store(&s_running, false);
        ESP_LOGW("clock", "background calibration deferred: no task memory");
    }else s_force_online=false;
}
