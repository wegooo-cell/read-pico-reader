/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#if KIIKO_PICO_RESCUE_LAYOUT
typedef enum { BOOK_CARD_MARKS = 'm', BOOK_CARD_TICKET = 't', BOOK_CARD_READER = 'r' } book_card_group_t;
typedef esp_err_t (*book_card_visit_t)(book_card_group_t group, const char *key,
                                       const uint8_t *data, size_t size, void *context);

// Size zero writes a tombstone so deleted notes cannot reappear from legacy NVS.
esp_err_t book_card_read(book_card_group_t group, const char *key, void *data, size_t *size);
esp_err_t book_card_read_legacy(book_card_group_t group, const char *key, void *data, size_t *size);
esp_err_t book_card_write(book_card_group_t group, const char *key, const void *data, size_t size);
esp_err_t book_card_records(book_card_visit_t visit, void *context);
// Old built-in books are copied to /sdcard/books during migration.
bool book_card_migrate_path(const char *old_path, char *path, size_t capacity);
#endif
