/* SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
 * 中文：按Metalio公开网络文档统一S31运行期策略；不存取网络凭据。
 * English: Apply the documented Metalio S31 runtime profile without touching credentials.
 * Reference: CloudZao/Metalio-E-INK4-Plus@ad8edf4 docs/ap-file-transfer.md (MIT).
 */
#pragma once
#include <stdbool.h>
#include "esp_wifi.h"
#define TRANSFER_S31_MAX_TX_POWER 48
static inline esp_err_t transfer_s31_radio_profile(wifi_interface_t interface) {
    esp_err_t err = esp_wifi_set_ps(WIFI_PS_NONE);
    if (err == ESP_OK) err = esp_wifi_set_protocol(interface,
        WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
    if (err == ESP_OK) err = esp_wifi_set_max_tx_power(TRANSFER_S31_MAX_TX_POWER);
    return err;
}

// SDK: AMPDU接收池应覆盖BA窗口；只给独占传书补齐，最大16槽，日常STA/BLE不增占用。
// SDK: cover the BA window with static RX buffers; bulk-only, capped at16, retaining normal STA/BLE memory.
static inline void transfer_s31_bulk_receive_config(wifi_init_config_t *init, bool bulk) {
    if (!init || !bulk || !init->ampdu_rx_enable || init->rx_ba_win <= 0 ||
        init->rx_ba_win > 16 ||
        (init->dynamic_rx_buf_num && init->dynamic_rx_buf_num < init->rx_ba_win)) return;
    int window=init->rx_ba_win;
#ifdef CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP
    // 独占传书统一到SDK建议的16槽；原静态池已经够大也不能跳过BA设置。
    // Bulk PSRAM reception uses the SDK's16-slot recommendation even when the static pool was already large.
    if (!init->dynamic_rx_buf_num || init->dynamic_rx_buf_num >= 16)window=16;
#endif
    init->rx_ba_win=window;
    if(init->static_rx_buf_num<window)init->static_rx_buf_num=window;
}

// Cover downloads do not need aggregation. Keep the S31 ROM block-ACK path
// out of this connection, including when using credentials from an earlier session.
static inline void transfer_s31_cover_receive_config(wifi_init_config_t *init) {
    init->ampdu_rx_enable = 0;
    init->ampdu_tx_enable = 0;
}

// Provisioning uses only low-volume management traffic. Leave internal DMA
// memory for the receive pool even when the display and setup UI are resident.
static inline void transfer_s31_provision_receive_config(wifi_init_config_t *init) {
    transfer_s31_cover_receive_config(init);
    if (init->static_rx_buf_num > 4) init->static_rx_buf_num = 4;
    if (init->static_tx_buf_num > 3) init->static_tx_buf_num = 3;
    if (init->mgmt_sbuf_num > 6) init->mgmt_sbuf_num = 6;
    if (!init->dynamic_rx_buf_num || init->dynamic_rx_buf_num > 16) init->dynamic_rx_buf_num = 16;
}

// Ultra-tight DMA profile for in-reader Wi-Fi when internal DMA is fragmented
// (<40 KiB free or <16 KiB largest): stay at ESP-IDF Kconfig minimums
// (static_rx >= 2, static_tx >= 1, mgmt_sbuf >= 6) so esp_wifi_init succeeds
// on the first attempt instead of half-allocating and hitting deinit 0x3001.
static inline void transfer_s31_tight_receive_config(wifi_init_config_t *init) {
    transfer_s31_provision_receive_config(init);
    if (init->static_rx_buf_num > 2) init->static_rx_buf_num = 2;
    if (init->static_tx_buf_num > 2) init->static_tx_buf_num = 2;
    if (!init->dynamic_rx_buf_num || init->dynamic_rx_buf_num > 12) init->dynamic_rx_buf_num = 12;
}
