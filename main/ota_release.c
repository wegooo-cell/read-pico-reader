/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：公开升级清单的严格解析与版本比较。/ English: strict public release parsing and version comparison.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ota_online.h"
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if KIIKO_BOARD_METALIO47 && defined(ESP_PLATFORM)
#include "esp_log.h"
#include "nvs.h"
#endif

// 内测版兼容 alpha/beta 序号，保留原 rc 格式并拒绝未知后缀。
// Accept bounded release versions with alpha/beta/rc sequences, rejecting unknown suffixes.
static bool version_parts(const char *s, unsigned parts[5]) {
    if (!s || !*s || strlen(s) > 32) return false;
    memset(parts, 0, 5 * sizeof(*parts));
    for (unsigned i = 0; i < 3; ++i) {
        if (!isdigit((unsigned char)*s)) return false;
        if (*s == '0' && isdigit((unsigned char)s[1])) return false;
        char *end; unsigned long n = strtoul(s, &end, 10);
        if (n > 65535) return false;
        parts[i] = (unsigned)n; s = end;
        if (i < 2 && *s++ != '.') return false;
    }
    // 同一版本按 alpha、beta、rc、正式版排序，再比较数字序号。
    // Sort matching versions by alpha, beta, rc and stable, then numeric sequence.
    parts[3] = 3;
    if (!*s) return true;
    bool dotted = false;
    if (!strncmp(s, "-alpha.", 7)) { parts[3] = 0; s += 7; dotted = true; }
    else if (!strncmp(s, "-beta.", 6)) { parts[3] = 1; s += 6; dotted = true; }
    else if (!strncmp(s, "-rc", 3)) { parts[3] = 2; s += 3; }
    else return false;
    if (!isdigit((unsigned char)*s)) return false;
    if (dotted && *s == '0' && isdigit((unsigned char)s[1])) return false;
    char *end; unsigned long n = strtoul(s, &end, 10);
    if (*end || n > 65535) return false;
    parts[4] = (unsigned)n;
    return true;
}
int pico_version_compare(const char *a, const char *b) {
    unsigned left[5], right[5];
    if (!version_parts(a, left) || !version_parts(b, right)) return 0;
    for (unsigned i = 0; i < 5; ++i) {
        if (left[i] < right[i]) return -1;
        if (left[i] > right[i]) return 1;
    }
    return 0;
}
bool pico_release_url_valid(const char *url) {
    // 升级源限定官方 HTTPS 站点，避免重定向泄漏或被替换为任意下载源。
    // Limit updates to the official HTTPS origin; do not follow arbitrary redirects.
    static const char *const prefixes[] = {
#if KIIKO_BOARD_METALIO47
        S31_OTA_GITHUB_PREFIX
#else
        "https://kiikoread.com/", "https://wegooo-cell.github.io/read-pico-reader/"
#endif
    };
    if (!url || strlen(url) >= 256) return false;
    const char *name = NULL;
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        size_t n = strlen(prefixes[i]);
        if (!strncmp(url, prefixes[i], n)) { name = url + n; break; }
    }
    if (!name) return false;
    if (!*name || strstr(name, "..") || strchr(name, '/') || strchr(name, '\\')) return false;
    for (const char *p = name; *p; ++p)
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_' && *p != '.') return false;
    size_t n = strlen(name);
    return n > 4 && !strcmp(name + n - 4, ".bin");
}
static bool field(const cJSON *root, const char *key, char *out, size_t cap) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsString(v) || !v->valuestring || !*v->valuestring || strlen(v->valuestring) >= cap) return false;
    memcpy(out, v->valuestring, strlen(v->valuestring) + 1);
    return true;
}
esp_err_t pico_release_parse(const char *json, size_t length, pico_release_t *release) {
    if (!json || !release || !length || length > 8192 || memchr(json, 0, length)) return ESP_ERR_INVALID_ARG;
    memset(release, 0, sizeof(*release));
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(json, length, &end, false);
    if (!root || !cJSON_IsObject(root)) { cJSON_Delete(root); return ESP_ERR_INVALID_RESPONSE; }
    // 拒绝重复字段与尾随载荷。/ Reject duplicate fields and trailing payloads.
    bool valid = true;
    for (const cJSON *a = root->child; a; a = a->next)
        for (const cJSON *b = a->next; b; b = b->next)
            if (a->string && b->string && !strcmp(a->string, b->string)) valid = false;
    while (end && end < json + length && isspace((unsigned char)*end)) ++end;
    if (!end || end != json + length) valid = false;
    const cJSON *schema = cJSON_GetObjectItemCaseSensitive(root, "schema");
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(root, "size");
    unsigned version[5], base[5];
    valid = valid && cJSON_IsNumber(schema) && schema->valuedouble == 1 &&
        field(root, "version", release->version, sizeof(release->version)) &&
        field(root, "project", release->project, sizeof(release->project)) &&
        field(root, "board", release->board, sizeof(release->board)) &&
        field(root, "layout", release->layout, sizeof(release->layout)) &&
        field(root, "minimum_base_version", release->minimum_base_version, sizeof(release->minimum_base_version)) &&
        field(root, "url", release->url, sizeof(release->url)) &&
        field(root, "sha256", release->sha256, sizeof(release->sha256)) &&
        field(root, "notes", release->notes, sizeof(release->notes)) &&
        cJSON_IsNumber(size) && size->valuedouble >= 288 && size->valuedouble <= PICO_OTA_IMAGE_MAX &&
        size->valuedouble == (uint32_t)size->valuedouble &&
        version_parts(release->version, version) && version_parts(release->minimum_base_version, base) &&
        !strcmp(release->project, PICO_OTA_PROJECT) && !strcmp(release->board, PICO_OTA_BOARD) && !strcmp(release->layout, PICO_OTA_LAYOUT) &&
        pico_release_url_valid(release->url) && strlen(release->sha256) == 64;
    if (valid) {
        for (unsigned i = 0; i < 64; ++i)
            if (!isxdigit((unsigned char)release->sha256[i])) valid = false;
        release->size = (uint32_t)size->valuedouble;
    }
    cJSON_Delete(root);
    if (!valid) { memset(release, 0, sizeof(*release)); return ESP_ERR_INVALID_RESPONSE; }
    return ESP_OK;
}

#if KIIKO_BOARD_METALIO47
// 自建 OTA 平台的公开清单与 GitHub Pages 的 schema=1 清单不同：设备只用平台返回的
// urls.app、files.app 与 publishedAt；下载地址固定在本平台，不接受任意外部 URL 或重定向。
// The self-hosted platform uses its own public schema: pin urls.app to this origin and
// consume only files.app plus publishedAt. No management key is ever stored in firmware.
static bool platform_stamp_valid(const char *value) {
    if (!value || strlen(value) != S31_OTA_PLATFORM_STAMP_CHARS) return false;
    for (size_t i = 0; i < S31_OTA_PLATFORM_STAMP_CHARS; ++i)
        if (!isdigit((unsigned char)value[i])) return false;
    return true;
}
bool pico_platform_update_newer(const char *published_at, const char *confirmed_stamp) {
    if (!platform_stamp_valid(published_at)) return false;
    return !platform_stamp_valid(confirmed_stamp) || strcmp(published_at, confirmed_stamp) > 0;
}
static bool platform_members_unique(const cJSON *object) {
    if (!cJSON_IsObject(object)) return false;
    for (const cJSON *a = object->child; a; a = a->next) {
        if (!a->string) return false;
        for (const cJSON *b = a->next; b; b = b->next)
            if (b->string && !strcmp(a->string, b->string)) return false;
    }
    return true;
}
static bool platform_version_valid(const char *value) {
    if (!value || !*value || strlen(value) > 31 || !isalnum((unsigned char)value[0])) return false;
    for (const char *p = value; *p; ++p)
        if (!isalnum((unsigned char)*p) && !strchr("._+-", *p)) return false;
    return true;
}
static bool platform_release_id_valid(const char *value) {
    if (!value || strncmp(value, "r_", 2)) return false;
    const size_t length = strlen(value);
    if (length < 3 || length > 64) return false;
    for (size_t i = 2; i < length; ++i)
        if (!isalnum((unsigned char)value[i]) && value[i] != '_' && value[i] != '-') return false;
    return true;
}
static bool platform_hex_digest(const char *value) {
    if (!value || strlen(value) != 64) return false;
    for (size_t i = 0; i < 64; ++i)
        if (!isxdigit((unsigned char)value[i])) return false;
    return true;
}
static void platform_notes_copy(const char *source, char out[384]) {
    memset(out, 0, 384);
    if (!source) return;
    size_t length = strlen(source);
    if (length > 383) {
        length = 383;
        while (length && ((unsigned char)source[length] & 0xc0) == 0x80) --length;
    }
    memcpy(out, source, length);
    out[length] = 0;
}
esp_err_t pico_release_parse_platform(const char *json, size_t length, pico_release_t *release) {
    if (!json || !release || !length || length > S31_OTA_PLATFORM_FEED_MAX || memchr(json, 0, length))
        return ESP_ERR_INVALID_ARG;
    memset(release, 0, sizeof(*release));
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(json, length, &end, false);
    if (!root || !platform_members_unique(root)) { cJSON_Delete(root); return ESP_ERR_INVALID_RESPONSE; }
    while (end && end < json + length && isspace((unsigned char)*end)) ++end;
    bool valid = end == json + length;
    const cJSON *urls = cJSON_GetObjectItemCaseSensitive(root, "urls");
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(root, "files");
    const cJSON *app = files ? cJSON_GetObjectItemCaseSensitive(files, "app") : NULL;
    const cJSON *size = app ? cJSON_GetObjectItemCaseSensitive(app, "size") : NULL;
    const cJSON *published = cJSON_GetObjectItemCaseSensitive(root, "publishedAt");
    const cJSON *notes = cJSON_GetObjectItemCaseSensitive(root, "notes");
    char release_id[65] = {0};
    valid = valid && platform_members_unique(urls) && platform_members_unique(files) && platform_members_unique(app) &&
        field(root, "version", release->version, sizeof(release->version)) && platform_version_valid(release->version) &&
        field(root, "releaseId", release_id, sizeof(release_id)) && platform_release_id_valid(release_id) &&
        cJSON_IsString(published) && published->valuestring && platform_stamp_valid(published->valuestring) &&
        cJSON_IsString(notes) && notes->valuestring &&
        field(urls, "app", release->url, sizeof(release->url)) &&
        field(app, "sha256", release->sha256, sizeof(release->sha256)) && platform_hex_digest(release->sha256) &&
        cJSON_IsNumber(size) && size->valuedouble >= 288 && size->valuedouble <= PICO_OTA_IMAGE_MAX &&
        size->valuedouble == (uint32_t)size->valuedouble;
    const cJSON *filename = app ? cJSON_GetObjectItemCaseSensitive(app, "filename") : NULL;
    valid = valid && cJSON_IsString(filename) && filename->valuestring && *filename->valuestring && strlen(filename->valuestring) < 128;
    if (valid) {
        char expected[256];
        const int written = snprintf(expected, sizeof(expected), "%s/firmware/files/%s/app", S31_OTA_PLATFORM_ORIGIN, release_id);
        if (written <= 0 || (size_t)written >= sizeof(expected) || strcmp(expected, release->url)) valid = false;
    }
    if (valid) {
        memcpy(release->published_at, published->valuestring, S31_OTA_PLATFORM_STAMP_SIZE);
        platform_notes_copy(notes->valuestring, release->notes);
        memcpy(release->project, PICO_OTA_PROJECT, sizeof(PICO_OTA_PROJECT));
        memcpy(release->board, PICO_OTA_BOARD, sizeof(PICO_OTA_BOARD));
        memcpy(release->layout, PICO_OTA_LAYOUT, sizeof(PICO_OTA_LAYOUT));
        memcpy(release->minimum_base_version, S31_OTA_PLATFORM_MIN_BASE, sizeof(S31_OTA_PLATFORM_MIN_BASE));
        release->size = (uint32_t)size->valuedouble;
    }
    cJSON_Delete(root);
    if (!valid) { memset(release, 0, sizeof(*release)); return ESP_ERR_INVALID_RESPONSE; }
    return ESP_OK;
}

#if defined(ESP_PLATFORM)
// NVS 状态与 howtouse.md 一致：pending 仅在下载/安装前记录，阅读器硬件与界面启动成功后转正。
// 保存待确认版本，旧版本即使错误启动也不会把新平台的发布时间戳确认掉。
// Keep pending_stamp and pending_version in NVS; promote only after the healthy reader starts.
#define S31_OTA_STATE_NAMESPACE "ota_state"
#define S31_OTA_STATE_STAMP "stamp"
#define S31_OTA_STATE_PENDING_STAMP "pending_stamp"
#define S31_OTA_STATE_PENDING_VERSION "pending_version"
static const char *TAG = "ota_platform";
bool pico_platform_ota_confirmed_stamp(char out[S31_OTA_PLATFORM_STAMP_SIZE]) {
    if (out) out[0] = 0;
    nvs_handle_t handle;
    if (nvs_open(S31_OTA_STATE_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return false;
    char value[S31_OTA_PLATFORM_STAMP_SIZE + 1] = {0};
    size_t length = sizeof(value);
    const bool valid = nvs_get_str(handle, S31_OTA_STATE_STAMP, value, &length) == ESP_OK &&
        length == S31_OTA_PLATFORM_STAMP_SIZE && platform_stamp_valid(value);
    nvs_close(handle);
    if (valid && out) memcpy(out, value, S31_OTA_PLATFORM_STAMP_SIZE);
    return valid;
}
esp_err_t pico_platform_ota_mark_pending(const char *stamp, const char *version) {
    if (!platform_stamp_valid(stamp) || !version || !*version || strlen(version) > 31)
        return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle;
    esp_err_t error = nvs_open(S31_OTA_STATE_NAMESPACE, NVS_READWRITE, &handle);
    if (error != ESP_OK) return error;
    error = nvs_set_str(handle, S31_OTA_STATE_PENDING_VERSION, version);
    if (error == ESP_OK) error = nvs_set_str(handle, S31_OTA_STATE_PENDING_STAMP, stamp);
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    return error;
}
esp_err_t pico_platform_ota_clear_pending(void) {
    nvs_handle_t handle;
    esp_err_t error = nvs_open(S31_OTA_STATE_NAMESPACE, NVS_READWRITE, &handle);
    if (error != ESP_OK) return error;
    esp_err_t erased = nvs_erase_key(handle, S31_OTA_STATE_PENDING_STAMP);
    if (erased != ESP_OK && erased != ESP_ERR_NVS_NOT_FOUND) error = erased;
    erased = nvs_erase_key(handle, S31_OTA_STATE_PENDING_VERSION);
    if (error == ESP_OK && erased != ESP_OK && erased != ESP_ERR_NVS_NOT_FOUND) error = erased;
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    return error;
}
static esp_err_t platform_store_confirmed(const char *stamp) {
    if (!platform_stamp_valid(stamp)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle;
    esp_err_t error = nvs_open(S31_OTA_STATE_NAMESPACE, NVS_READWRITE, &handle);
    if (error != ESP_OK) return error;
    error = nvs_set_str(handle, S31_OTA_STATE_STAMP, stamp);
    esp_err_t erased = nvs_erase_key(handle, S31_OTA_STATE_PENDING_STAMP);
    if (error == ESP_OK && erased != ESP_OK && erased != ESP_ERR_NVS_NOT_FOUND) error = erased;
    erased = nvs_erase_key(handle, S31_OTA_STATE_PENDING_VERSION);
    if (error == ESP_OK && erased != ESP_OK && erased != ESP_ERR_NVS_NOT_FOUND) error = erased;
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    return error;
}
esp_err_t pico_platform_ota_confirm_install(const char *stamp) {
    // 单阅读器维护程序在整包 SHA-256、镜像身份与写入全部成功后直接转正；已发布 beta.5
    // 阅读器尚无 pending 回调，此路径保证平台 OTA 仍能建立已确认时间戳。
    // The rescue app promotes only after full verification/install; this also works with the
    // published beta.5 reader that predates the pending-stamp callback.
    const esp_err_t error = platform_store_confirmed(stamp);
    if (error == ESP_OK) ESP_LOGI(TAG, "confirmed installed platform OTA publishedAt=%s", stamp);
    return error;
}
bool pico_platform_ota_confirm(const char *running_version) {
    if (!running_version || !*running_version) return false;
    nvs_handle_t handle;
    if (nvs_open(S31_OTA_STATE_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return false;
    char stamp[S31_OTA_PLATFORM_STAMP_SIZE + 1] = {0}, version[33] = {0};
    size_t stamp_length = sizeof(stamp), version_length = sizeof(version);
    const bool pending = nvs_get_str(handle, S31_OTA_STATE_PENDING_STAMP, stamp, &stamp_length) == ESP_OK &&
        stamp_length == S31_OTA_PLATFORM_STAMP_SIZE && platform_stamp_valid(stamp) &&
        nvs_get_str(handle, S31_OTA_STATE_PENDING_VERSION, version, &version_length) == ESP_OK &&
        version_length > 1 && version_length <= sizeof(version) && !strcmp(version, running_version);
    nvs_close(handle);
    if (!pending) return false;
    const esp_err_t error = platform_store_confirmed(stamp);
    if (error == ESP_OK) ESP_LOGI(TAG, "confirmed platform OTA %s, publishedAt=%s", running_version, stamp);
    return error == ESP_OK;
}
#endif
#endif
