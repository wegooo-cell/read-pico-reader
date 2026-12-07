/* SPDX-License-Identifier: Apache-2.0 */
#ifdef PICO_MAINTENANCE_BOOTSTRAP
#include "pico_maintenance_install.h"

#include <string.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "ota_online.h"
#include "psa/crypto.h"

enum { BLOCK_SIZE = 4096, DIGEST_SIZE = 32 };
extern const uint8_t maintenance_start[] asm("_binary_Pico_maintenance_bin_start");
extern const uint8_t maintenance_end[] asm("_binary_Pico_maintenance_bin_end");

static bool valid_image(const uint8_t *image, size_t size) {
    const size_t app_offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    if (size <= app_offset + sizeof(esp_app_desc_t) + DIGEST_SIZE || size % 16) return false;
    esp_image_header_t header;
    esp_app_desc_t app;
    memcpy(&header, image, sizeof(header));
    memcpy(&app, image + app_offset, sizeof(app));
    if (header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != ESP_CHIP_ID_ESP32S3 || !header.hash_appended ||
        app.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        strncmp(app.project_name, "KiikoRead_Rescue", sizeof(app.project_name))) return false;
    uint8_t digest[DIGEST_SIZE];
    size_t written = 0;
    return psa_crypto_init() == PSA_SUCCESS &&
           psa_hash_compute(PSA_ALG_SHA_256, image, size - DIGEST_SIZE, digest, sizeof(digest), &written) == PSA_SUCCESS &&
           written == sizeof(digest) && !memcmp(digest, image + size - DIGEST_SIZE, sizeof(digest));
}

static esp_err_t put_block(const esp_partition_t *target, const uint8_t *image, uint8_t *buffer,
                           size_t offset, size_t length) {
    memcpy(buffer, image + offset, length);
    esp_err_t error = esp_partition_write(target, offset, buffer, length);
    if (error != ESP_OK) return error;
    error = esp_partition_read(target, offset, buffer, length);
    if (error != ESP_OK) return error;
    return memcmp(buffer, image + offset, length) ? ESP_ERR_INVALID_CRC : ESP_OK;
}

esp_err_t pico_maintenance_install(void) {
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *target = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
            ESP_PARTITION_SUBTYPE_APP_FACTORY, "rescue");
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (!running || !boot || running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
        running->address != 0x1a0000 || running->size != 0x760000 || strcmp(running->label, "reader") ||
        boot->address != running->address || !target || target->address != 0x20000 ||
        target->size != 0x180000 || target->erase_size != BLOCK_SIZE) return ESP_ERR_INVALID_STATE;

    const uint8_t *image = maintenance_start;
    const size_t size = (size_t)((uintptr_t)maintenance_end - (uintptr_t)maintenance_start);
    if (size > target->size || !valid_image(image, size)) return ESP_ERR_INVALID_RESPONSE;
    uint8_t digest[DIGEST_SIZE];
    if (esp_partition_get_sha256(target, digest) == ESP_OK &&
        !memcmp(digest, image + size - DIGEST_SIZE, sizeof(digest))) return ESP_OK;

    uint8_t *buffer = heap_caps_malloc(BLOCK_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buffer) return ESP_ERR_NO_MEM;
    bool held = pico_online_display_begin();
    esp_err_t error = held ? esp_partition_erase_range(target, 0, (size + BLOCK_SIZE - 1) & ~(BLOCK_SIZE - 1))
                           : ESP_ERR_INVALID_STATE;
    // Keep the first block erased until the body reads back correctly. Boot still points at the reader.
    for (size_t offset = BLOCK_SIZE; error == ESP_OK && offset < size; offset += BLOCK_SIZE) {
        const size_t remaining = size - offset;
        error = put_block(target, image, buffer, offset, remaining < BLOCK_SIZE ? remaining : BLOCK_SIZE);
    }
    if (error == ESP_OK) {
        error = put_block(target, image, buffer, 0, size < BLOCK_SIZE ? size : BLOCK_SIZE);
        if (error == ESP_OK) {
            const esp_partition_pos_t position = {.offset = target->address, .size = target->size};
            esp_image_metadata_t metadata;
            error = esp_image_verify(ESP_IMAGE_VERIFY, &position, &metadata);
        }
        if (error != ESP_OK) (void)esp_partition_erase_range(target, 0, BLOCK_SIZE);
    }
    pico_online_display_end(held);
    heap_caps_free(buffer);
    return error;
}
#endif
