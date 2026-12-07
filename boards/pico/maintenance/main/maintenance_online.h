/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdio.h>

#include "esp_netif.h"
#include "ota_online.h"

typedef struct {
    pico_release_t release;
    char image_url[256];
    pico_update_source_t source;
    bool local;
} maintenance_offer_t;

typedef void (*maintenance_progress_t)(size_t received, size_t total);

esp_err_t maintenance_online_connect(esp_netif_t *station);
esp_err_t maintenance_online_check(pico_update_source_t source, const char *current,
                                   maintenance_offer_t *offer, bool *available);
// Leaves a synced partial on TF when the network fails. A complete file is positioned for reading.
esp_err_t maintenance_online_download(const maintenance_offer_t *offer, FILE **image, maintenance_progress_t progress);
void maintenance_online_clear_download(void);
