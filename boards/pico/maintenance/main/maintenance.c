/* SPDX-License-Identifier: Apache-2.0 */
#include <stdbool.h>
#include <fcntl.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_check.h"
#include "esp_flash_partitions.h"
#if !KIIKO_BOARD_METALIO47
#include "esp_http_server.h"
#endif
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "psa/crypto.h"
#include "read_pico_init.h"
#include "read_pico_pmu.h"
#include "read_pico_sd.h"
#include "maintenance_online.h"
#include "ui_bitmap.h"
#include "ui_hanzi.h"
#if KIIKO_BOARD_METALIO47
#include "metalio_hw.h"
#endif

#if KIIKO_BOARD_METALIO47
#define UPDATE_PATH "/sdcard/Metalio-S31-update.bin"
#define MAINTENANCE_BRAND "KIIKOREAD S31"
// Algorithnm OTA 下载进度页提示（仅 S31 平台 OTA）。/ Slow-link notice for S31 Algorithnm OTA download progress only.
#define OTA_SLOW_NOTICE_1 "因设备硬件限制，OTA速度不佳，请耐心等待。"
#define OTA_SLOW_NOTICE_2 "感谢Algorithnm提供的 OTA 服务。"
#define UPDATE_CHIP ESP_CHIP_ID_ESP32S31
#else
#define UPDATE_PATH "/sdcard/Pico-update.bin"
#define MAINTENANCE_BRAND "KIIKOREAD PICO"
#define UPDATE_CHIP ESP_CHIP_ID_ESP32S3
#endif
#define UPDATE_CHECKSUM UPDATE_PATH ".sha256"
#define UPDATE_PROJECT PICO_OTA_PROJECT
#define MAIN_OFFSET 0x1A0000
#define MAIN_SIZE 0x760000
#define RESCUE_OFFSET 0x20000
#define RESCUE_SIZE 0x180000
#define DIGEST_BYTES 32
#define IO_BYTES 8192
#define MENU_LEFT 48
#define MENU_WIDTH 588
#define MENU_TOP 526
#define MENU_STEP 108
#define MENU_HEIGHT 98
#define PROGRESS_X 80
#define PROGRESS_Y 420
#define PROGRESS_WIDTH 512
#define PROGRESS_HEIGHT 24

static const char *const TAG = "maintenance";
static uint8_t s_buffer[IO_BYTES], s_image_header[IO_BYTES];
static read_pico_handle_t s_hw;
static bool s_display;
static esp_netif_t *s_station;
#if !KIIKO_BOARD_METALIO47
static bool s_ap_ready;
static char s_password[17];
static httpd_handle_t s_server;
static esp_netif_t *s_ap;
#endif
static maintenance_offer_t s_offer;
static bool s_ota_ready;
typedef enum {
    MENU_TF,
#if !KIIKO_BOARD_METALIO47
    MENU_DOT,
#endif
    MENU_GITHUB,
#if KIIKO_BOARD_METALIO47
    MENU_S31_PLATFORM,
#else
    MENU_AP,
#endif
    MENU_READER, MENU_ROWS
} menu_action_t;
static bool s_network_initialized, s_wifi_initialized;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_busy;
static unsigned s_progress;

static void screen(const char *title, const char *detail, bool buttons);
static void begin_progress(const char *title, const char *detail);
static void update_progress(size_t done, size_t total);

typedef int (*update_read_t)(void *, uint8_t *, size_t);

static bool claim(void) {
    portENTER_CRITICAL(&s_lock);
    const bool accepted = !s_busy;
    if (accepted) s_busy = true;
    portEXIT_CRITICAL(&s_lock);
    return accepted;
}
static void release(void) {
    portENTER_CRITICAL(&s_lock);
    s_busy = false;
    portEXIT_CRITICAL(&s_lock);
}

static const esp_partition_t *main_partition(void) {
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *target = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, "reader");
    const esp_partition_t *data = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, "otadata");
    if (!running || running->subtype != ESP_PARTITION_SUBTYPE_APP_FACTORY ||
        running->address != RESCUE_OFFSET || running->size != RESCUE_SIZE ||
        !target || target->address != MAIN_OFFSET || target->size != MAIN_SIZE ||
        !data || data->address != 0xf000 || data->size != 0x2000) return NULL;
    return target;
}

static bool image_matches(const uint8_t *bytes, size_t size) {
    const size_t offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    if (size < offset + sizeof(esp_app_desc_t)) return false;
    esp_image_header_t image;
    esp_app_desc_t desc;
    memcpy(&image, bytes, sizeof(image));
    memcpy(&desc, bytes + offset, sizeof(desc));
    return image.magic == ESP_IMAGE_HEADER_MAGIC && image.chip_id == UPDATE_CHIP && image.hash_appended &&
           desc.magic_word == ESP_APP_DESC_MAGIC_WORD &&
           !strncmp(desc.project_name, UPDATE_PROJECT, sizeof(desc.project_name));
}

static int hex_value(unsigned value) {
    if (value >= '0' && value <= '9') return (int)value - '0';
    if (value >= 'a' && value <= 'f') return (int)value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return (int)value - 'A' + 10;
    return -1;
}

static bool parse_digest(const char *text, uint8_t digest[DIGEST_BYTES]) {
    if (strlen(text) < DIGEST_BYTES * 2 ||
        (text[DIGEST_BYTES * 2] && text[DIGEST_BYTES * 2] != ' ' && text[DIGEST_BYTES * 2] != '\r' &&
         text[DIGEST_BYTES * 2] != '\n')) return false;
    for (unsigned i = 0; i < DIGEST_BYTES; ++i) {
        const int hi = hex_value((unsigned char)text[i * 2]);
        const int lo = hex_value((unsigned char)text[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        digest[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

static int file_read(void *source, uint8_t *data, size_t size) {
    return (int)fread(data, 1, size, source);
}
#if !KIIKO_BOARD_METALIO47
static int request_read(void *source, uint8_t *data, size_t size) {
    return httpd_req_recv(source, (char *)data, size);
}

#endif

static bool read_exact(update_read_t read, void *source, uint8_t *data, size_t size) {
    while (size) {
        const int count = read(source, data, size);
        if (count <= 0 || (size_t)count > size) return false;
        size -= (size_t)count;
        data += count;
    }
    return true;
}

static esp_err_t stream_image(update_read_t read, void *source, size_t total,
                              const uint8_t expected[DIGEST_BYTES], bool install) {
    const esp_partition_t *target = main_partition();
    if (!target || total > target->size || total < 512) return ESP_ERR_INVALID_SIZE;
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    if (psa_hash_setup(&hash, PSA_ALG_SHA_256) != PSA_SUCCESS) return ESP_FAIL;
    esp_ota_handle_t handle = 0;
    bool opened = false;
    esp_err_t result = ESP_OK;
    for (size_t offset = 0; offset < total;) {
        const size_t remaining = total - offset;
        const size_t count = remaining < sizeof(s_buffer) ? remaining : sizeof(s_buffer);
        if (!read_exact(read, source, s_buffer, count)) {
            result = ESP_ERR_INVALID_SIZE;
            break;
        }
        if (offset == 0) {
            if (!image_matches(s_buffer, count)) {
                result = ESP_ERR_INVALID_RESPONSE;
                break;
            }
            if (install) {
                // Drop any old boot selection before the only main image is overwritten.
                result = esp_ota_set_boot_partition(esp_ota_get_running_partition());
                if (result == ESP_OK) result = esp_ota_begin(target, total, &handle);
                if (result != ESP_OK) break;
                opened = true;
            }
        }
        if (psa_hash_update(&hash, s_buffer, count) != PSA_SUCCESS) {
            result = ESP_FAIL;
            break;
        }
        if (opened && !offset) memcpy(s_image_header, s_buffer, count);
        else if (opened) {
            result = esp_ota_write_with_offset(handle, s_buffer, count, (uint32_t)offset);
            if (result != ESP_OK) break;
        }
        offset += count;
        if (offset < total) update_progress(offset, total);
    }
    uint8_t digest[DIGEST_BYTES];
    size_t length = 0;
    if (result == ESP_OK &&
        (psa_hash_finish(&hash, digest, sizeof(digest), &length) != PSA_SUCCESS ||
         length != sizeof(digest) || memcmp(digest, expected, sizeof(digest))))
        result = ESP_ERR_INVALID_CRC;
    psa_hash_abort(&hash);
    if (!opened) {
        if (result == ESP_OK) update_progress(total, total);
        return result;
    }
    if (result != ESP_OK) {
        esp_ota_abort(handle);
        // A complete but wrong-hash stream must also be unbootable via "Start reader".
        esp_partition_erase_range(target, 0, 4096);
        return result;
    }
    // Withhold the first block until the whole payload matches, including during a power cut.
    const size_t first = total < sizeof(s_image_header) ? total : sizeof(s_image_header);
    result = esp_ota_write_with_offset(handle, s_image_header, first, 0);
    if (result == ESP_OK) result = esp_ota_end(handle);
    else esp_ota_abort(handle);
    if (result == ESP_OK) {
        result = esp_ota_set_boot_partition(target);
        if (result == ESP_OK) update_progress(total, total);
        return result;
    }
    esp_partition_erase_range(target, 0, 4096);
    return result;
}

static esp_err_t install_checked_file(FILE *image, size_t size, const uint8_t digest[DIGEST_BYTES]) {
    // Verify the complete payload before the only reader partition can be erased.
    begin_progress("正在校验固件", "请保持设备供电");
    esp_err_t result = stream_image(file_read, image, size, digest, false);
    if (result == ESP_OK && (fgetc(image) != EOF || ferror(image))) result = ESP_ERR_INVALID_SIZE;
    if (result == ESP_OK) {
        if (fseek(image, 0, SEEK_SET)) return ESP_FAIL;
        begin_progress("正在写入固件", "请保持设备供电");
        result = stream_image(file_read, image, size, digest, true);
    }
    return result;
}

static esp_err_t install_from_card(void) {
    if (!read_pico_sd_io_ready()) {
        read_pico_sd_start_probe();
        return ESP_ERR_INVALID_STATE;
    }
    FILE *checksum = fopen(UPDATE_CHECKSUM, "r");
    if (!checksum) return ESP_ERR_NOT_FOUND;
    char line[128];
    uint8_t digest[DIGEST_BYTES];
    const bool valid = fgets(line, sizeof(line), checksum) && parse_digest(line, digest);
    fclose(checksum);
    if (!valid) return ESP_ERR_INVALID_CRC;
    struct stat info;
    if (stat(UPDATE_PATH, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0)
        return ESP_ERR_NOT_FOUND;
    FILE *image = fopen(UPDATE_PATH, "rb");
    if (!image) return ESP_ERR_NOT_FOUND;
    const esp_err_t result = install_checked_file(image, (size_t)info.st_size, digest);
    fclose(image);
    return result;
}

static void draw_text(int x, int y, int scale, const char *text) {
    static const uint8_t dot[7] = {0,0,0,0,0,0,4}, dash[7] = {0,0,0,31,0,0,0};
    static const uint8_t colon[7] = {0,0,4,0,4,0,0};
    for (; *text && x + scale * 5 < 684; ++text, x += scale * 6) {
        int c = *text;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        const uint8_t *rows = c >= 'A' && c <= 'Z' ? rescue_letters[c - 'A'] :
                              c >= '0' && c <= '9' ? rescue_letters[26 + c - '0'] :
                              c == '-' ? dash : c == '.' ? dot : c == ':' ? colon : NULL;
        if (!rows) continue;
        for (int dy = 0; dy < 7; ++dy)
            for (int dx = 0; dx < 5; ++dx)
                if (rows[dy] & (16 >> dx))
                    epd_fill_rect((EpdRect){x + dx * scale, y + dy * scale, scale, scale},
                                  0, s_hw.framebuffer);
    }
}

static void draw_hanzi(int x, int y, int size, const char *text, uint8_t color) {
    for (const unsigned char *p = (const unsigned char *)text; *p && x < 648;) {
        if (*p < 128) {
            char ascii[] = {(char)*p++, 0};
            const int scale = (size + 5) / 12;
            draw_text(x + 2, y + size / 7, scale, ascii);
            x += ascii[0] == ' ' ? 3 * scale : 6 * scale + 2;
            continue;
        }
        if (*p < 0xe0 || *p > 0xef || !p[1] || !p[2]) break;
        const uint16_t cp = ((p[0] & 15u) << 12) | ((p[1] & 63u) << 6) | (p[2] & 63u);
        p += 3;
        const uint8_t *glyph = NULL;
        for (size_t i = 0; i < sizeof(maintenance_glyphs) / sizeof(*maintenance_glyphs); ++i) {
            if (maintenance_glyphs[i].codepoint == cp) {
                glyph = maintenance_glyphs[i].pixels;
                break;
            }
        }
        if (x + size > 648) break;
        if (glyph) {
            for (int row = 0; row < MAINTENANCE_GLYPH_WIDTH; ++row) {
                for (int col = 0; col < MAINTENANCE_GLYPH_WIDTH; ++col) {
                    const int bit = row * MAINTENANCE_GLYPH_WIDTH + col;
                    if ((glyph[bit / 8] >> (bit % 8)) & 1u) {
                        const int left = col * size / MAINTENANCE_GLYPH_WIDTH;
                        const int top = row * size / MAINTENANCE_GLYPH_WIDTH;
                        const int right = (col + 1) * size / MAINTENANCE_GLYPH_WIDTH;
                        const int bottom = (row + 1) * size / MAINTENANCE_GLYPH_WIDTH;
                        epd_fill_rect((EpdRect){x + left, y + top, right - left, bottom - top},
                                      color, s_hw.framebuffer);
                    }
                }
            }
        }
        x += size * 7 / 8;
    }
}

static EpdRect menu_rect(int index) {
    return (EpdRect){MENU_LEFT, MENU_TOP + index * MENU_STEP, MENU_WIDTH, MENU_HEIGHT};
}

static void render_screen(const char *title, const char *detail, bool buttons, bool progress) {
    ESP_LOGI(TAG, "%s %s", title, detail);
    if (!s_display) return;
    epd_hl_set_all_white(&s_hw.hl);
    draw_text(48, 91, 3, MAINTENANCE_BRAND);
    draw_hanzi(45, 142, 56, "维护模式", 0);
    epd_fill_rect((EpdRect){48, 224, 588, 2}, 0, s_hw.framebuffer);

    epd_fill_rect((EpdRect){48, 266, 588, 236}, 0xee, s_hw.framebuffer);
    epd_fill_rect((EpdRect){48, 266, 5, 236}, 0x55, s_hw.framebuffer);
    draw_hanzi(73, 282, 36, title, 0);
#if KIIKO_BOARD_METALIO47
    if (progress && !strcmp(detail, OTA_SLOW_NOTICE_1)) {
        draw_hanzi(73, 330, 27, detail, 0);
        draw_hanzi(73, 368, 27, OTA_SLOW_NOTICE_2, 0);
    } else
#endif
        draw_hanzi(73, 330, 27, detail, 0x44);
    if (progress) {
        epd_fill_rect((EpdRect){PROGRESS_X, PROGRESS_Y, PROGRESS_WIDTH, PROGRESS_HEIGHT}, 0xff, s_hw.framebuffer);
        epd_draw_rect((EpdRect){PROGRESS_X - 2, PROGRESS_Y - 2, PROGRESS_WIDTH + 4, PROGRESS_HEIGHT + 4}, 0,
                      s_hw.framebuffer);
    }
#if !KIIKO_BOARD_METALIO47
    if (s_ap_ready && buttons) {
        draw_text(75, 379, 2, "KIIKOREAD-RECOVERY");
        draw_text(75, 413, 2, "192.168.4.1");
        draw_hanzi(73, 451, 26, "密码", 0x44);
        draw_text(133, 456, 3, s_password);
    }
#endif
    if (buttons) {
        const char *const labels[] = {
            "TF 卡升级",
#if !KIIKO_BOARD_METALIO47
            s_ota_ready && s_offer.source == PICO_UPDATE_SOURCE_MINDRESET ? "确认 OTA 安装" : "Dot OTA",
#endif
#if KIIKO_BOARD_METALIO47
            s_ota_ready && s_offer.source == PICO_UPDATE_SOURCE_GITHUB ? "确认 OTA 安装" : "GitHub OTA",
            s_ota_ready && s_offer.source == PICO_UPDATE_SOURCE_S31_PLATFORM ? "确认 OTA 安装" : "Algorithnm OTA",
#else
            s_ota_ready && s_offer.source == PICO_UPDATE_SOURCE_GITHUB ? "确认 OTA 安装" : "GitHub OTA",
#endif
#if !KIIKO_BOARD_METALIO47
            "热点上传",
#endif
            "返回阅读器",
        };
        const char *const help[] = {"使用卡根目录的升级包",
#if !KIIKO_BOARD_METALIO47
                                    "连接已保存的网络并检查更新",
#endif
                                    "连接已保存的网络并检查更新",
#if KIIKO_BOARD_METALIO47
                                    "连接已保存的网络并检查更新",
#endif
#if !KIIKO_BOARD_METALIO47
                                    "连接本机热点后在浏览器安装",
#endif
                                    "退出维护并启动系统"};
        for (int i = 0; i < MENU_ROWS; ++i) {
            const EpdRect row = menu_rect(i);
            epd_fill_rect(row, 0xf2, s_hw.framebuffer);
            epd_draw_rect(row, 0xbb, s_hw.framebuffer);
            draw_hanzi(row.x + 24, row.y + 11, 36, labels[i], 0);
            draw_hanzi(row.x + 24, row.y + 56, 27, help[i], 0x44);
            const int cx = row.x + row.width - 34, cy = row.y + row.height / 2;
            epd_draw_line(cx - 6, cy - 8, cx + 2, cy, 0, s_hw.framebuffer);
            epd_draw_line(cx + 2, cy, cx - 6, cy + 8, 0, s_hw.framebuffer);
        }
    }
    draw_hanzi(48, 1078, 27, "升级期间请勿断电", 0x44);
    epd_poweron();
    epd_hl_update_screen(&s_hw.hl, MODE_GC16, 25);
    epd_poweroff();
}

static void screen(const char *title, const char *detail, bool buttons) {
    render_screen(title, detail, buttons, false);
}

static void begin_progress(const char *title, const char *detail) {
    s_progress = 0;
    render_screen(title, detail, false, true);
}

static void update_progress(size_t done, size_t total) {
    if (!s_display || !total) return;
    // 1% 粒度更新，避免慢速网络在前 10% 长时间显示 0%。/ Update every 1% so slow links do not sit at 0% for the first tenth.
    const unsigned percent = done >= total ? 100 : (unsigned)((uint64_t)done * 100 / total);
    if (percent == s_progress) return;
    const int old_width = PROGRESS_WIDTH * s_progress / 100;
    const int new_width = PROGRESS_WIDTH * percent / 100;
    const int left = new_width < old_width ? new_width : old_width;
    const int width = new_width < old_width ? old_width - new_width : new_width - old_width;
    const EpdRect changed = {PROGRESS_X + left, PROGRESS_Y, width, PROGRESS_HEIGHT};
    const int aligned_left = changed.x & ~7;
    const int aligned_right = (changed.x + changed.width + 7) & ~7;
    epd_fill_rect(changed, percent < s_progress ? 0xff : 0, s_hw.framebuffer);
    epd_poweron();
    const enum EpdDrawError result = epd_hl_update_area(&s_hw.hl, MODE_DU, 25,
        (EpdRect){aligned_left, PROGRESS_Y, aligned_right - aligned_left, PROGRESS_HEIGHT});
    epd_poweroff();
    if (result == EPD_DRAW_SUCCESS) s_progress = percent;
}

static const char *update_error(esp_err_t error) {
    switch (error) {
        case ESP_ERR_NOT_FOUND: return "未找到固件或校验文件";
        case ESP_ERR_INVALID_STATE: return "未能读取 TF 卡，请重试";
        case ESP_ERR_INVALID_CRC: return "固件校验失败";
        case ESP_ERR_INVALID_SIZE: return "固件大小不符或传输中断";
        case ESP_ERR_INVALID_RESPONSE: return "固件与当前机型不匹配";
        default: return "操作失败，请重试";
    }
}

#if !KIIKO_BOARD_METALIO47
extern const char update_page[] asm("_binary_update_html_start");

static esp_err_t home_get(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, update_page, HTTPD_RESP_USE_STRLEN);
}
static esp_err_t install_post(httpd_req_t *req) {
    char hex[DIGEST_BYTES * 2 + 1];
    char type[32];
    uint8_t digest[DIGEST_BYTES];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type)) != ESP_OK ||
        strcmp(type, "application/octet-stream") ||
        httpd_req_get_hdr_value_str(req, "X-Image-SHA256", hex, sizeof(hex)) != ESP_OK ||
        !parse_digest(hex, digest)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "缺少校验值或固件格式无效");
    }
    if (!claim()) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "另一个操作正在进行");
    }
    begin_progress("正在接收固件", "请保持无线连接");
    const esp_err_t err = stream_image(request_read, req, req->content_len, digest, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wireless install failed: %s", esp_err_to_name(err));
        screen("升级失败", update_error(err), true);
        release();
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        httpd_resp_set_status(req, "422 Unprocessable Content");
        return httpd_resp_sendstr(req, update_error(err));
    }
    httpd_resp_sendstr(req, "OK");
    screen("升级完成", "正在启动阅读器", false);
    vTaskDelay(pdMS_TO_TICKS(400));
    esp_restart();
    return ESP_OK;
}

#endif

static esp_err_t initialize_network(void) {
    if (!s_network_initialized) {
        esp_err_t err = esp_netif_init();
        if (err != ESP_OK) return err;
        err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
        s_network_initialized = true;
    }
    if (!s_wifi_initialized) {
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        cfg.nvs_enable = false;
        esp_err_t err = esp_wifi_init(&cfg);
        if (err != ESP_OK) return err;
        s_wifi_initialized = true;
    }
    return esp_wifi_set_storage(WIFI_STORAGE_RAM);
}

#if !KIIKO_BOARD_METALIO47
static esp_err_t start_ap(void) {
    if (s_server) return ESP_OK;
    ESP_RETURN_ON_ERROR(initialize_network(), TAG, "network");
    if (!s_ap) s_ap = esp_netif_create_default_wifi_ap();
    if (!s_ap) return ESP_ERR_NO_MEM;
    (void)esp_wifi_stop();
    snprintf(s_password, sizeof(s_password), "%08lX%08lX",
             (unsigned long)esp_random(), (unsigned long)esp_random());
    wifi_config_t wifi = {.ap = {.ssid = "KIIKOREAD-RECOVERY", .channel = 6, .max_connection = 1,
                                .authmode = WIFI_AUTH_WPA2_PSK, .pmf_cfg = {.required = false}}};
    memcpy(wifi.ap.password, s_password, sizeof(s_password));
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "wifi mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &wifi), TAG, "wifi config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "wifi start");
    httpd_config_t server = HTTPD_DEFAULT_CONFIG();
    server.recv_wait_timeout = 12;
    esp_err_t err = httpd_start(&s_server, &server);
    if (err == ESP_OK) {
        const httpd_uri_t home = {.uri = "/", .method = HTTP_GET, .handler = home_get};
        const httpd_uri_t install = {.uri = "/install", .method = HTTP_POST, .handler = install_post};
        err = httpd_register_uri_handler(s_server, &home);
        if (err == ESP_OK) err = httpd_register_uri_handler(s_server, &install);
    }
    if (err != ESP_OK) {
        if (s_server) httpd_stop(s_server);
        s_server = NULL;
        esp_wifi_stop();
    } else {
        s_ap_ready = true;
        ESP_LOGI(TAG, "Join KIIKOREAD-RECOVERY, password %s, open http://192.168.4.1/", s_password);
    }
    return err;
}

#endif

static esp_err_t connect_for_ota(void) {
    ESP_RETURN_ON_ERROR(initialize_network(), TAG, "network");
#if !KIIKO_BOARD_METALIO47
    if (s_server) {
        httpd_stop(s_server);
        s_server = NULL;
        s_ap_ready = false;
        (void)esp_wifi_stop();
    }
#endif
    if (!s_station) s_station = esp_netif_create_default_wifi_sta();
    if (!s_station) return ESP_ERR_NO_MEM;
    return maintenance_online_connect(s_station);
}

static const char *ota_source_label(void) {
#if !KIIKO_BOARD_METALIO47
    if (s_offer.local) return "本地测试源";
    if (s_offer.source == PICO_UPDATE_SOURCE_MINDRESET) return "Dot 更新源";
#endif
#if KIIKO_BOARD_METALIO47
    return s_offer.source == PICO_UPDATE_SOURCE_S31_PLATFORM ? "Algorithnm OTA" : "GitHub 更新源";
#else
    return "GitHub 更新源";
#endif
}

static esp_err_t check_ota(pico_update_source_t source) {
    screen("正在检查 OTA", "正在连接已保存的网络", false);
    esp_err_t result = connect_for_ota();
    if (result != ESP_OK) return result;

    char current[sizeof(((esp_app_desc_t *)0)->version)] = "";
    const esp_partition_t *target = main_partition();
    esp_app_desc_t reader;
    uint8_t digest[DIGEST_BYTES];
    if (target && esp_ota_get_partition_description(target, &reader) == ESP_OK &&
        memchr(reader.version, 0, sizeof(reader.version)) &&
        esp_partition_get_sha256(target, digest) == ESP_OK)
        memcpy(current, reader.version, sizeof(current));
    result = maintenance_online_check(source, current, &s_offer, &s_ota_ready);
    if (result == ESP_OK) {
        if (s_ota_ready) {
#if KIIKO_BOARD_METALIO47
            const char *title = source == PICO_UPDATE_SOURCE_S31_PLATFORM ? "发现 Algorithnm OTA" : "发现 GitHub OTA";
#else
            const char *title = "发现 GitHub OTA";
#endif
#if !KIIKO_BOARD_METALIO47
            if (s_offer.local) title = "发现本地 OTA";
            else if (source == PICO_UPDATE_SOURCE_MINDRESET) title = "发现 Dot OTA";
#endif
            screen(title, s_offer.release.version, true);
        }
        else
            screen("当前已是最新版本", ota_source_label(), true);
    }
    return result;
}

static esp_err_t install_ota(void) {
    if (!read_pico_sd_io_ready()) {
        read_pico_sd_start_probe();
        return ESP_ERR_INVALID_STATE;
    }
#if KIIKO_BOARD_METALIO47
    begin_progress("正在下载 OTA", s_offer.source == PICO_UPDATE_SOURCE_S31_PLATFORM ? OTA_SLOW_NOTICE_1 : ota_source_label());
#else
    begin_progress("正在下载 OTA", ota_source_label());
#endif
    esp_err_t result = connect_for_ota();
    if (result != ESP_OK) return result;

    FILE *image = NULL;
    const pico_release_t *release = &s_offer.release;
    result = maintenance_online_download(&s_offer, &image, update_progress);
    if (result != ESP_OK) return result;
    uint8_t digest[DIGEST_BYTES];
    if (result == ESP_OK) {
        const size_t offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
        esp_app_desc_t desc;
        const size_t count = fread(s_buffer, 1, offset + sizeof(desc), image);
        if (!image_matches(s_buffer, count)) result = ESP_ERR_INVALID_RESPONSE;
        else {
            memcpy(&desc, s_buffer + offset, sizeof(desc));
            if (strncmp(desc.version, release->version, sizeof(desc.version)))
                result = ESP_ERR_INVALID_RESPONSE;
        }
    }
    if (result == ESP_OK) {
        if (!parse_digest(release->sha256, digest) || fseek(image, 0, SEEK_SET) != 0) result = ESP_ERR_INVALID_CRC;
        else {
            ESP_LOGI(TAG, "下载完成，正在检查完整性");
#if KIIKO_BOARD_METALIO47
            // 平台 OTA 在写入唯一的阅读器分区前记录待确认时间戳与版本；安装失败则清除待确认。
            // Remember the platform stamp/version before touching the only reader slot; drop it on failure.
            if (s_offer.source == PICO_UPDATE_SOURCE_S31_PLATFORM)
                result = pico_platform_ota_mark_pending(release->published_at, release->version);
#endif
            if (result == ESP_OK) result = install_checked_file(image, release->size, digest);
#if KIIKO_BOARD_METALIO47
            if (result == ESP_OK && s_offer.source == PICO_UPDATE_SOURCE_S31_PLATFORM)
                result = pico_platform_ota_confirm_install(release->published_at);
            if (result != ESP_OK && s_offer.source == PICO_UPDATE_SOURCE_S31_PLATFORM)
                (void)pico_platform_ota_clear_pending();
#endif
        }
    }
    fclose(image);
    maintenance_online_clear_download();
    return result;
}

static const char *ota_error(esp_err_t error, bool installing) {
    switch (error) {
        case ESP_ERR_NVS_NOT_FOUND: return "请先在阅读器中保存无线网络";
        case ESP_ERR_TIMEOUT: return "连接网络超时，请重试";
        case ESP_ERR_NOT_FOUND: return installing ? "找不到升级文件" : "更新源暂未提供固件";
        case ESP_ERR_NOT_SUPPORTED: return "请先更新基础固件";
        case ESP_ERR_INVALID_ARG: return "本地测试源配置无效";
        case ESP_ERR_INVALID_STATE: return installing ? "请插入可写的 TF 卡" : "检查网络与设备时间";
        default: return update_error(error);
    }
}

void app_main(void) {
    psa_crypto_init();
    // Maintenance never erases the device settings on an NVS initialization error.
    (void)nvs_flash_init();
#if KIIKO_BOARD_METALIO47
    metalio_usb_serial_startup();
#endif
    // Nonblocking USB stdin needs the JTAG driver's receive ring buffer.
    usb_serial_jtag_driver_config_t console = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    if (usb_serial_jtag_is_driver_installed() || usb_serial_jtag_driver_install(&console) == ESP_OK)
        usb_serial_jtag_vfs_use_driver();
    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK);
    s_display = read_pico_init(&s_hw) == ESP_OK;
    if (s_display && s_hw.pmu_ready) {
#if KIIKO_BOARD_METALIO47
        uint16_t vcom_mv = 1500;
        nvs_handle_t hw;
        if (nvs_open("metalio_hw", NVS_READONLY, &hw) == ESP_OK) {
            uint16_t saved;
            if (nvs_get_u16(hw, "vcom_mv", &saved) == ESP_OK &&
                saved >= 900 && saved <= 4000 && saved % 10 == 0) vcom_mv = saved;
            nvs_close(hw);
        }
        epd_set_vcom(vcom_mv);
#else
        int vcom_mv;
        if (read_pico_pmu_vcom_get(&vcom_mv) == ESP_OK) epd_set_vcom((uint16_t)vcom_mv);
#endif
    }
    if (s_display) {
        epd_poweron();
        epd_clear();
        epd_poweroff();
    }
    screen("请选择操作", "升级会保留设置和书籍", true);
#if KIIKO_BOARD_METALIO47
    ESP_LOGI(TAG, "TF: %s plus %s. USB console: T card, G GitHub OTA, A Algorithnm OTA, R reader.",
             UPDATE_PATH, UPDATE_CHECKSUM);
#else
    ESP_LOGI(TAG, "TF: %s plus %s. USB console: T card, G GitHub OTA, R reader.",
             UPDATE_PATH, UPDATE_CHECKSUM);
#endif
#if !KIIKO_BOARD_METALIO47
    ESP_LOGI(TAG, "O Dot OTA, W access point");
#endif
    bool down = false;
    for (;;) {
        int action = -1;
        cst836u_touch_t touch = {0};
        if (s_display && s_hw.touch_ready && cst836u_read(s_hw.touch, &touch) == ESP_OK) {
            if (touch.touched && !down && touch.x >= MENU_LEFT && touch.x < MENU_LEFT + MENU_WIDTH &&
                touch.y >= MENU_TOP) {
                const int relative = touch.y - MENU_TOP;
                if (relative < MENU_ROWS * MENU_STEP && relative % MENU_STEP < MENU_HEIGHT)
                    action = relative / MENU_STEP;
            }
            down = touch.touched;
        }
        const int ch = getchar();
        if (ch == EOF) clearerr(stdin);
        if (ch == 't' || ch == 'T') action = MENU_TF;
#if !KIIKO_BOARD_METALIO47
        else if (ch == 'o' || ch == 'O') action = MENU_DOT;
#endif
        else if (ch == 'g' || ch == 'G') action = MENU_GITHUB;
#if KIIKO_BOARD_METALIO47
        else if (ch == 'a' || ch == 'A') action = MENU_S31_PLATFORM;
#else
        else if (ch == 'w' || ch == 'W') action = MENU_AP;
#endif
        else if (ch == 'r' || ch == 'R') action = MENU_READER;
        if (action >= 0 && claim()) {
            esp_err_t err = ESP_OK;
#if KIIKO_BOARD_METALIO47
            pico_update_source_t source = action == MENU_GITHUB ? PICO_UPDATE_SOURCE_GITHUB :
                action == MENU_S31_PLATFORM ? PICO_UPDATE_SOURCE_S31_PLATFORM : PICO_UPDATE_SOURCE_NONE;
#else
            pico_update_source_t source = action == MENU_GITHUB ? PICO_UPDATE_SOURCE_GITHUB : PICO_UPDATE_SOURCE_NONE;
#endif
#if !KIIKO_BOARD_METALIO47
            if (action == MENU_DOT) source = PICO_UPDATE_SOURCE_MINDRESET;
#endif
            const bool installing_ota = source != PICO_UPDATE_SOURCE_NONE && s_ota_ready && source == s_offer.source;
            if (!installing_ota) s_ota_ready = false;
            if (action == MENU_TF) {
                err = install_from_card();
            } else if (source != PICO_UPDATE_SOURCE_NONE) {
                err = installing_ota ? install_ota() : check_ota(source);
#if !KIIKO_BOARD_METALIO47
            } else if (action == MENU_AP) {
                err = start_ap();
                if (err == ESP_OK) screen("热点已开启", "连接热点并打开浏览器", true);
#endif
            } else {
                const esp_partition_t *target = main_partition();
                esp_app_desc_t main_desc;
                err = target ? esp_ota_get_partition_description(target, &main_desc) : ESP_ERR_NOT_FOUND;
                if (err == ESP_OK && strncmp(main_desc.project_name, UPDATE_PROJECT, sizeof(main_desc.project_name)))
                    err = ESP_ERR_INVALID_RESPONSE;
                if (err == ESP_OK) err = esp_ota_set_boot_partition(target);
            }
            if ((action == MENU_TF || action == MENU_READER || installing_ota) && err == ESP_OK) {
                screen("正在启动阅读器", "请稍候", false);
                esp_restart();
            }
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Maintenance action %d failed: %s", action, esp_err_to_name(err));
                const char *detail =
#if !KIIKO_BOARD_METALIO47
                                     action == MENU_AP ? "热点开启失败，请重试" :
#endif
                                     action == MENU_READER ? "主程序不可用，请先安装固件" :
                                     source != PICO_UPDATE_SOURCE_NONE ? ota_error(err, installing_ota) : update_error(err);
                screen("操作未完成", detail, true);
            }
            release();
        }
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}
