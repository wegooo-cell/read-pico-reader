/* SPDX-License-Identifier: Apache-2.0 */
#include "maintenance_online.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "read_pico_pmu.h"
#include "read_pico_sd.h"
#include "transfer_credentials_store.h"

#if KIIKO_BOARD_METALIO47
#define OTA_PARTIAL "/sdcard/.Metalio-S31-ota-download.bin"
#define OTA_CHECKPOINT "/sdcard/.Metalio-S31-ota-download.state"
#else
#define LOCAL_CONFIG_PATH "/sdcard/Pico-ota-test.txt"
#define LOCAL_FEED "/update.json"
#define OTA_PARTIAL "/sdcard/.Pico-ota-download.bin"
#define OTA_CHECKPOINT "/sdcard/.Pico-ota-download.state"
#endif
#if KIIKO_BOARD_METALIO47
#define FEED_LIMIT S31_OTA_PLATFORM_FEED_MAX
#else
#define FEED_LIMIT 8192
#endif
#define HTTP_TIMEOUT_MS 12000
#define DOWNLOAD_MAX_US INT64_C(180000000)
#define GITHUB_DOWNLOAD_MAX_US INT64_C(600000000)
// 自建平台经公网/自建线路，弱信号下留足20分钟；1%界面进度让慢速传输可见。
#define S31_PLATFORM_DOWNLOAD_MAX_US INT64_C(1200000000)
#define OTA_CHECKPOINT_TEMP OTA_CHECKPOINT ".tmp"
#define OTA_CHECKPOINT_INTERVAL (128 * 1024)
static const char *const checkpoint_paths[] = {OTA_CHECKPOINT ".0", OTA_CHECKPOINT ".1"};

static bool https_url(const char *url) { return url && !strncmp(url, "https://", 8); }

static bool station_ready(esp_netif_t *station) {
    esp_netif_ip_info_t ip;
    wifi_ap_record_t ap;
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK && esp_netif_get_ip_info(station, &ip) == ESP_OK && ip.ip.addr != 0;
}

esp_err_t maintenance_online_connect(esp_netif_t *station) {
    if (station_ready(station)) {
        (void)esp_wifi_set_ps(WIFI_PS_NONE);
        return ESP_OK;
    }

    transfer_credentials_t saved;
    esp_err_t err = load_credentials(&saved);
    if (err == ESP_OK && saved.version != 1) err = ESP_ERR_NVS_NOT_FOUND;
    if (err != ESP_OK) {
        clear_secret(&saved, sizeof(saved));
        return err;
    }
    wifi_config_t config = {0};
    memcpy(config.sta.ssid, saved.ssid, strlen(saved.ssid));
    memcpy(config.sta.password, saved.password, strlen(saved.password));
    config.sta.threshold.authmode = saved.password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    clear_secret(&saved, sizeof(saved));
    (void)esp_wifi_stop();
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_STA, &config);
    clear_secret(&config, sizeof(config));
    // 对齐 CloudZao 上游 S31 STA 配置：启动前关闭省电，仅用 b/g/n 自动速率，明确关闭 802.11ax。
    // 本机实测 11ax 偶发无法关联；切到11n后首次即关联，但TCP吞吐仍约9–12 KB/s，瓶颈不在协议档位。
    // Match CloudZao upstream STA profile: no modem sleep and 802.11b/g/n only (disable 802.11ax) before start.
    if (err == ESP_OK) err = esp_wifi_set_ps(WIFI_PS_NONE);
    if (err == ESP_OK) err = esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err == ESP_OK) err = esp_wifi_connect();
    if (err != ESP_OK) return err;

    const int64_t end = esp_timer_get_time() + INT64_C(20000000);
    while (esp_timer_get_time() < end) {
        if (station_ready(station)) {
            // 关联完成后再关闭802.11省电；避免小块HTTP读取被DTIM休眠拖到每秒几KB。
            // Disable modem sleep after association so DTIM wakeups do not throttle small HTTP reads.
            (void)esp_wifi_set_ps(WIFI_PS_NONE);
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    esp_wifi_stop();
    return ESP_ERR_TIMEOUT;
}

static bool sync_tls_clock(void) {
    if (time(NULL) >= 1704067200) return true;
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    if (pmu && pmu->time_synced && pmu->unix_sec >= 1704067200) {
        const struct timeval tv = {.tv_sec = pmu->unix_sec};
        if (settimeofday(&tv, NULL) == 0) return true;
    }
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("time.cloudflare.com");
    if (esp_netif_sntp_init(&config) != ESP_OK) return false;
    const esp_err_t result = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000));
    esp_netif_sntp_deinit();
    return result == ESP_OK && time(NULL) >= 1704067200;
}

#if !KIIKO_BOARD_METALIO47
static bool valid_local_origin(const char *origin) {
    if (strncmp(origin, "http://", 7)) return false;
    const char *host = origin + 7;
    const char *port = strchr(host, ':');
    char address[16];
    if (!port || port == host || (size_t)(port - host) >= sizeof(address)) return false;
    memcpy(address, host, (size_t)(port - host));
    address[port - host] = 0;
    struct in_addr ip;
    if (inet_pton(AF_INET, address, &ip) != 1) return false;
    const uint32_t number = ntohl(ip.s_addr);
    if ((number >> 24) != 10 && (number >> 20) != 0xac1 && (number >> 16) != 0xc0a8) return false;

    size_t port_size = strlen(++port);
    if (!port_size || port_size > 5) return false;
    for (const char *digit = port; *digit; ++digit)
        if (!isdigit((unsigned char)*digit)) return false;
    const unsigned long parsed = strtoul(port, NULL, 10);
    return parsed > 0 && parsed <= 65535;
}

static bool read_line(FILE *file, char *line, size_t size) {
    if (!fgets(line, size, file)) return false;
    const size_t end = strcspn(line, "\r\n");
    if (!line[end] && !feof(file)) return false;
    line[end] = 0;
    return true;
}

static esp_err_t local_config(char *origin, size_t capacity, char digest[68], bool *present) {
    *present = false;
    if (!read_pico_sd_io_ready()) return ESP_OK;
    FILE *file = fopen(LOCAL_CONFIG_PATH, "r");
    if (!file) return ESP_OK;
    *present = true;
    const bool valid = read_line(file, origin, capacity) && valid_local_origin(origin) &&
        read_line(file, digest, 68) && strlen(digest) == 64 &&
        strspn(digest, "0123456789abcdefABCDEF") == 64 && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    return valid ? ESP_OK : ESP_ERR_INVALID_ARG;
}

#endif

typedef struct {
#if !KIIKO_BOARD_METALIO47
    char *url;
    unsigned count;
#endif
    size_t offset, size;
    unsigned ranges;
    bool range_matches;
} ota_headers_t;

static esp_err_t capture_headers(esp_http_client_event_t *event) {
    ota_headers_t *headers = event->user_data;
    if (!headers || event->event_id != HTTP_EVENT_ON_HEADER || !event->header_key || !event->header_value)
        return ESP_OK;
#if !KIIKO_BOARD_METALIO47
    if (headers->url && !strcasecmp(event->header_key, "Location")) {
        const size_t length = strnlen(event->header_value, PICO_MINDRESET_CDN_URL_MAX);
        if (++headers->count == 1 && length < PICO_MINDRESET_CDN_URL_MAX)
            memcpy(headers->url, event->header_value, length + 1);
    } else
#endif
    if (headers->offset && !strcasecmp(event->header_key, "Content-Range")) {
        char expected[72];
        snprintf(expected, sizeof(expected), "bytes %zu-%zu/%zu", headers->offset, headers->size - 1, headers->size);
        headers->range_matches = ++headers->ranges == 1 && !strcmp(expected, event->header_value);
    }
    return ESP_OK;
}

static esp_http_client_handle_t open_response(const char *url, bool tls, const char *body,
                                             ota_headers_t *headers, int64_t *length, esp_err_t *result) {
    esp_http_client_config_t config = {
        .url = url, .timeout_ms = HTTP_TIMEOUT_MS, .buffer_size = 2048,
        .disable_auto_redirect = true, .crt_bundle_attach = tls ? esp_crt_bundle_attach : NULL,
        .event_handler = capture_headers, .user_data = headers,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    *result = client ? esp_http_client_set_header(client, "Accept-Encoding", "identity") : ESP_ERR_NO_MEM;
    if (*result == ESP_OK && body) {
        *result = esp_http_client_set_method(client, HTTP_METHOD_POST);
        if (*result == ESP_OK) *result = esp_http_client_set_header(client, "Content-Type", "application/json");
    }
    if (*result == ESP_OK && headers && headers->offset) {
        char range[36];
        snprintf(range, sizeof(range), "bytes=%zu-", headers->offset);
        *result = esp_http_client_set_header(client, "Range", range);
    }
    const size_t body_size = body ? strlen(body) : 0;
    if (*result == ESP_OK) *result = esp_http_client_open(client, (int)body_size);
    const int64_t deadline = esp_timer_get_time() + HTTP_TIMEOUT_MS * INT64_C(1000);
    for (size_t sent = 0; *result == ESP_OK && sent < body_size;) {
        if (esp_timer_get_time() >= deadline) {
            *result = ESP_ERR_TIMEOUT;
            break;
        }
        const int count = esp_http_client_write(client, body + sent, (int)(body_size - sent));
        if (count <= 0 || (size_t)count > body_size - sent) *result = ESP_FAIL;
        else sent += (size_t)count;
    }
    if (*result == ESP_OK) {
        *length = esp_http_client_fetch_headers(client);
        const int code = esp_http_client_get_status_code(client);
#if !KIIKO_BOARD_METALIO47
        if (headers && headers->url) {
            if (code == 302 && headers->count == 1 && pico_mindreset_cdn_url_valid(headers->url)) return client;
        } else
#endif
        if (headers && headers->offset) {
            if (code == 206 && *length >= 0 && headers->range_matches) return client;
            if (code == 200) {
                esp_http_client_cleanup(client);
                *result = ESP_ERR_NOT_SUPPORTED;
                return NULL;
            }
        } else if (code == 200 && *length >= 0) return client;
        *result = code == 404 ? ESP_ERR_NOT_FOUND : ESP_ERR_INVALID_RESPONSE;
    }
    if (client) esp_http_client_cleanup(client);
    return NULL;
}

esp_err_t maintenance_online_check(pico_update_source_t source, const char *current,
                                   maintenance_offer_t *offer, bool *available) {
    *available = false;
    memset(offer, 0, sizeof(*offer));
    offer->source = source;
#if KIIKO_BOARD_METALIO47
    // S31 0.5.0 维护程序同时保留 GitHub Pages 官方清单与 Algorithnm OTA 平台两个独立来源。
    // The S31 single-reader maintenance app keeps GitHub Pages and the Algorithnm OTA platform as independent sources.
    const char *url;
    if (source == PICO_UPDATE_SOURCE_GITHUB) url = PICO_OTA_FEED_URL;
    else if (source == PICO_UPDATE_SOURCE_S31_PLATFORM) url = S31_OTA_PLATFORM_FEED_URL;
    else return ESP_ERR_NOT_SUPPORTED;
    const char *request = NULL;
    esp_err_t err;
#else
    char origin[40], expected[68], feed[256], body[256];
    const bool dot = source == PICO_UPDATE_SOURCE_MINDRESET;
    const char *url = PICO_MINDRESET_QUERY_URL;
    esp_err_t err;
    if (dot) {
        if (pico_mindreset_query_body(current, body, sizeof(body)) != ESP_OK) return ESP_ERR_NOT_SUPPORTED;
    } else {
        err = local_config(origin, sizeof(origin), expected, &offer->local);
        if (err != ESP_OK) return err;
        if (offer->local) snprintf(feed, sizeof(feed), "%s%s", origin, LOCAL_FEED);
        else snprintf(feed, sizeof(feed), "%s", PICO_OTA_FEED_URL);
        url = feed;
    }
    const char *request = dot ? body : NULL;
#endif
    const bool tls = https_url(url);
    if (tls && !sync_tls_clock()) return ESP_ERR_INVALID_STATE;
    int64_t length = 0;
    esp_http_client_handle_t client = open_response(url, tls, request, NULL, &length, &err);
    if (!client) return err;
    char *json = malloc(FEED_LIMIT + 1);
    if (!json || length > FEED_LIMIT) err = json ? ESP_ERR_INVALID_SIZE : ESP_ERR_NO_MEM;
    size_t used = 0;
    while (err == ESP_OK && used <= FEED_LIMIT) {
        int count = esp_http_client_read(client, json + used, FEED_LIMIT + 1 - used);
        if (count < 0) err = ESP_FAIL;
        if (count <= 0) break;
        used += (size_t)count;
    }
    if (err == ESP_OK && (!used || used > FEED_LIMIT || !esp_http_client_is_complete_data_received(client)))
        err = ESP_ERR_INVALID_RESPONSE;
    esp_http_client_cleanup(client);
#if KIIKO_BOARD_METALIO47
    const bool dot = false;
    if (err == ESP_OK) {
        err = source == PICO_UPDATE_SOURCE_S31_PLATFORM
            ? pico_release_parse_platform(json, used, &offer->release)
            : pico_release_parse(json, used, &offer->release);
    }
#else
    bool need_update = false;
    if (err == ESP_OK) {
        err = dot ? pico_mindreset_parse(json, used, current, &offer->release, &need_update)
                  : pico_release_parse(json, used, &offer->release);
    }
#endif
    free(json);
    if (err != ESP_OK) return err;

    const pico_release_t *release = &offer->release;
#if !KIIKO_BOARD_METALIO47
    if (dot && !need_update) return ESP_OK;
    if (dot && !release->size) return ESP_ERR_NOT_FOUND;
#endif
#if KIIKO_BOARD_METALIO47
    if (source == PICO_UPDATE_SOURCE_S31_PLATFORM) {
        // Algorithnm 平台按 publishedAt 排序：回滚重发旧版本也会得到更大的时间戳；没有确认记录时先安装一次并确认。
        // Algorithnm platform updates are ordered by publishedAt (rollbacks republish older versions with a newer stamp).
        if (*current) {
            if (pico_version_compare(release->minimum_base_version, current) > 0) return ESP_ERR_NOT_SUPPORTED;
            char confirmed[S31_OTA_PLATFORM_STAMP_SIZE];
            const bool have_confirmed = pico_platform_ota_confirmed_stamp(confirmed);
            if (have_confirmed && !pico_platform_update_newer(release->published_at, confirmed)) return ESP_OK;
        }
    } else {
        // GitHub Pages 官方清单仍按固件版本判断；其安装不改变 Algorithnm OTA 的已确认时间戳。
        // GitHub Pages keeps version-based decisions and never alters the Algorithnm platform stamp.
        if (*current && pico_version_compare(release->version, current) <= 0) return ESP_OK;
        if (*current && pico_version_compare(release->minimum_base_version, current) > 0) return ESP_ERR_NOT_SUPPORTED;
    }
#else
    if (!dot && *current && pico_version_compare(release->version, current) <= 0) return ESP_OK;
    if (!dot && *current && pico_version_compare(release->minimum_base_version, current) > 0)
        return ESP_ERR_NOT_SUPPORTED;
#endif

#if !KIIKO_BOARD_METALIO47
    if (offer->local) {
        // The TF marker is an explicit opt-in and pins the exact image before local transport is used.
        if (strcasecmp(expected, release->sha256)) return ESP_ERR_INVALID_CRC;
        const char *name = strrchr(release->url, '/');
        if (!name) return ESP_ERR_INVALID_RESPONSE;
        int written = snprintf(offer->image_url, sizeof(offer->image_url), "%s%s", origin, name);
        if (written <= 0 || (size_t)written >= sizeof(offer->image_url)) return ESP_ERR_INVALID_SIZE;
    } else
#endif
        memcpy(offer->image_url, release->url, strlen(release->url) + 1);
    *available = true;
    return ESP_OK;
}

#if !KIIKO_BOARD_METALIO47
// Accept one authenticated HTTPS redirect from the Dot download endpoint to its CDN.
static esp_http_client_handle_t open_dot_download(const char *url, ota_headers_t *range,
                                                  int64_t *length, esp_err_t *result) {
    if (!pico_mindreset_url_valid(url)) {
        *result = ESP_ERR_INVALID_RESPONSE;
        return NULL;
    }
    ota_headers_t redirect = {.url = calloc(PICO_MINDRESET_CDN_URL_MAX, 1)};
    if (!redirect.url) {
        *result = ESP_ERR_NO_MEM;
        return NULL;
    }
    esp_http_client_handle_t grant = open_response(url, true, NULL, &redirect, length, result);
    esp_http_client_handle_t client = NULL;
    if (grant) {
        esp_http_client_cleanup(grant);
        client = open_response(redirect.url, true, NULL, range, length, result);
    }
    free(redirect.url);
    return client;
}
#endif

typedef struct {
    uint32_t size, received, generation;
    uint8_t source, local;
    char sha256[65];
} ota_checkpoint_t;

void maintenance_online_clear_download(void) {
    for (size_t i = 0; i < 2; ++i) (void)unlink(checkpoint_paths[i]);
    (void)unlink(OTA_CHECKPOINT_TEMP);
    (void)unlink(OTA_PARTIAL);
}

static bool save_checkpoint(FILE *file, ota_checkpoint_t *state, size_t received) {
    if (fflush(file) || fsync(fileno(file))) return false;
    ota_checkpoint_t next = *state;
    next.received = received;
    ++next.generation;
    FILE *record = fopen(OTA_CHECKPOINT_TEMP, "wb");
    if (!record) return false;
    bool ok = fwrite(&next, 1, sizeof(next), record) == sizeof(next) && !fflush(record) && !fsync(fileno(record));
    if (fclose(record)) ok = false;
    // FAT rename does not replace an existing file. Keep the other valid slot during this update.
    const char *target = checkpoint_paths[next.generation % 2];
    if (ok) (void)unlink(target);
    if (!ok || rename(OTA_CHECKPOINT_TEMP, target)) {
        (void)unlink(OTA_CHECKPOINT_TEMP);
        return false;
    }
    *state = next;
    return true;
}

static FILE *open_partial(ota_checkpoint_t *state) {
    FILE *existing = fopen(OTA_PARTIAL, "r+b");
    if (existing) {
        struct stat info;
        ota_checkpoint_t latest = {0};
        if (!fstat(fileno(existing), &info) && info.st_size >= 0 && (uint64_t)info.st_size <= state->size) {
            for (size_t i = 0; i < 2; ++i) {
                FILE *record = fopen(checkpoint_paths[i], "rb");
                if (!record) continue;
                ota_checkpoint_t saved;
                if (fread(&saved, 1, sizeof(saved), record) == sizeof(saved) && fgetc(record) == EOF &&
                    !ferror(record) && saved.generation > latest.generation && saved.size == state->size &&
                    saved.received <= (uint64_t)info.st_size && saved.source == state->source &&
                    saved.local == state->local && !memcmp(saved.sha256, state->sha256, sizeof(saved.sha256)))
                    latest = saved;
                fclose(record);
            }
            if (latest.generation && (info.st_size == latest.received || !ftruncate(fileno(existing), latest.received)) &&
                !fseek(existing, latest.received, SEEK_SET)) {
                *state = latest;
                return existing;
            }
        }
        fclose(existing);
    }
    maintenance_online_clear_download();
    FILE *file = fopen(OTA_PARTIAL, "w+b");
    if (file && !save_checkpoint(file, state, 0)) {
        fclose(file);
        maintenance_online_clear_download();
        return NULL;
    }
    return file;
}

esp_err_t maintenance_online_download(const maintenance_offer_t *offer, FILE **image, maintenance_progress_t progress) {
    *image = NULL;
    ota_checkpoint_t state = {.size = offer->release.size, .source = offer->source, .local = offer->local};
    memcpy(state.sha256, offer->release.sha256, sizeof(state.sha256));
    FILE *file = open_partial(&state);
    if (!file) return ESP_ERR_INVALID_STATE;
    ESP_LOGI("maintenance_ota", "download start size=%lu existing=%zu source=%d", (unsigned long)state.size, state.received, (int)offer->source);
    char *buffer = malloc(8192);
    if (!buffer) {
        fclose(file);
        return ESP_ERR_NO_MEM;
    }
    size_t total = state.received;
    size_t next_report = total + 512 * 1024;
    esp_err_t err = ESP_OK;
    bool restart_on_retry = false;
    int64_t download_limit = DOWNLOAD_MAX_US;
#if KIIKO_BOARD_METALIO47
    // 自建平台的 app 直链只返回完整 200（不支持 Range）；断流后备稍后从零下载而不是要求 206。
    // The platform's app endpoint sends the whole file with 200 and ignores Range; retry from zero.
    restart_on_retry = offer->source == PICO_UPDATE_SOURCE_S31_PLATFORM;
    if (!offer->local && offer->source == PICO_UPDATE_SOURCE_GITHUB) download_limit = GITHUB_DOWNLOAD_MAX_US;
    if (restart_on_retry) download_limit = S31_PLATFORM_DOWNLOAD_MAX_US;
#else
    if (!offer->local && offer->source == PICO_UPDATE_SOURCE_GITHUB) download_limit = GITHUB_DOWNLOAD_MAX_US;
#endif
    const int64_t deadline = esp_timer_get_time() + download_limit;
    // 平台不支持续传：旧的部分文件会在首轮从零重建，不能先把旧字节数显示成进度。
    // The platform is not resumable: stale partial bytes are reset before showing progress.
    if (progress && !restart_on_retry) progress(total, state.size);
    if (total && !restart_on_retry) ESP_LOGI("maintenance_ota", "Resuming at %zu/%lu bytes", total, (unsigned long)state.size);

    for (unsigned attempt = 0; total < state.size && attempt < 4 && esp_timer_get_time() < deadline; ++attempt) {
        if (restart_on_retry && total) {
            if (fseek(file, 0, SEEK_SET) || ftruncate(fileno(file), 0) || !save_checkpoint(file, &state, 0)) {
                err = ESP_FAIL;
                break;
            }
            total = 0;
            next_report = 512 * 1024;
            if (progress) progress(0, state.size);
        }
        ota_headers_t range = {.offset = restart_on_retry ? 0 : total, .size = state.size};
        int64_t length = 0;
        esp_http_client_handle_t client;
        ESP_LOGI("maintenance_ota", "opening app offset=%zu attempt=%u", range.offset, attempt);
#if !KIIKO_BOARD_METALIO47
        if (offer->source == PICO_UPDATE_SOURCE_MINDRESET)
            client = open_dot_download(offer->image_url, &range, &length, &err);
        else
#endif
            client = open_response(offer->image_url, https_url(offer->image_url), NULL, &range, &length, &err);
        if (!client) {
            ESP_LOGW("maintenance_ota", "open failed err=%d offset=%zu", (int)err, range.offset);
            if (err == ESP_ERR_NOT_SUPPORTED && total) {
                if (fseek(file, 0, SEEK_SET) || ftruncate(fileno(file), 0) || !save_checkpoint(file, &state, 0)) {
                    err = ESP_FAIL;
                    break;
                }
                total = 0;
                next_report = 512 * 1024;
                if (progress) progress(0, state.size);
                err = ESP_OK;
            } else if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_INVALID_RESPONSE) break;
            continue;
        }
        ESP_LOGI("maintenance_ota", "response length=%lld remaining=%zu", (long long)length, state.size - total);
        if (length > 0 && (uint64_t)length != state.size - total) err = ESP_ERR_INVALID_SIZE;
        bool storage_ok = true;
        bool first_read_logged = false;
        while (err == ESP_OK && total < state.size && esp_timer_get_time() < deadline) {
            const int count = esp_http_client_read(client, buffer, 8192);
            if (count <= 0) {
                ESP_LOGW("maintenance_ota", "read ended count=%d total=%zu", count, total);
                break;
            }
            if (!first_read_logged) {
                first_read_logged = true;
                ESP_LOGI("maintenance_ota", "first read=%d", count);
            }
            if ((size_t)count > state.size - total) {
                err = ESP_ERR_INVALID_SIZE;
                break;
            }
            if (fwrite(buffer, 1, (size_t)count, file) != (size_t)count) {
                storage_ok = false;
                break;
            }
            total += count;
            if (total - state.received >= OTA_CHECKPOINT_INTERVAL && !save_checkpoint(file, &state, total)) {
                storage_ok = false;
                break;
            }
            if (total >= next_report && progress) ESP_LOGI("maintenance_ota", "progress update at %zu/%lu", total, (unsigned long)state.size);
            if (progress) progress(total, state.size);
            if (total >= next_report || total == state.size) {
                ESP_LOGI("maintenance_ota", "Downloaded %zu/%lu bytes", total, (unsigned long)state.size);
                next_report = total + 512 * 1024;
            }
        }
        const bool complete = esp_http_client_is_complete_data_received(client);
        esp_http_client_cleanup(client);
        if (!storage_ok || (total != state.received && !save_checkpoint(file, &state, total))) {
            err = ESP_FAIL;
            break;
        }
        if (err != ESP_OK) break;
        if (total == state.size) {
            if (!complete) err = ESP_ERR_INVALID_RESPONSE;
            break;
        }
        ESP_LOGW("maintenance_ota", "Retry from %zu/%lu bytes", total, (unsigned long)state.size);
    }
    free(buffer);
    if (err == ESP_OK && total != state.size)
        err = esp_timer_get_time() >= deadline ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_SIZE;
    if (err == ESP_OK && fseek(file, 0, SEEK_SET) != 0) err = ESP_FAIL;
    if (err == ESP_OK) *image = file;
    else {
        fclose(file);
        if (total == state.size) maintenance_online_clear_download();
    }
    return err;
}
