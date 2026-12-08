/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define PICO_MFPK_ERR_NO_SPACE ((esp_err_t)0x7d01)

typedef struct pico_mfpk pico_mfpk_t;
typedef void (*pico_mfpk_progress_fn)(unsigned percent);

// ESP file descriptors stay owned by the caller.
esp_err_t pico_mfpk_open(int fd, bool verify_body, pico_mfpk_t **out);
void pico_mfpk_close(pico_mfpk_t *pack);
void pico_mfpk_release_blocks(pico_mfpk_t *pack);
bool pico_mfpk_read(pico_mfpk_t *pack, uint32_t offset, void *data, size_t length);
uint32_t pico_mfpk_length(const pico_mfpk_t *pack);
const uint8_t *pico_mfpk_sha(const pico_mfpk_t *pack);
bool pico_mfpk_is_ui_subset(const pico_mfpk_t *pack);
bool pico_mfpk_ui_source_matches(const pico_mfpk_t *pack, const char *source);
esp_err_t pico_mfpk_install(const char *source, const char *destination, size_t limit);
// Reports completed work through flash verification. The caller still activates the font.
esp_err_t pico_mfpk_install_with_progress(const char *source, const char *destination, size_t limit,
                                        pico_mfpk_progress_fn progress);
esp_err_t pico_mfpk_install_ui_subset(const char *source, const char *subset, const char *destination,
                                     size_t limit, pico_mfpk_progress_fn progress);
bool pico_mfpk_name(const char *name);
bool pico_mfpk_matches_source(const char *installed, const char *source);

// Bind an internal UI subset to the exact original on its TF card.
bool pico_mfpk_ui_origin_save(const char *installed, const char *source, uint32_t media);
bool pico_mfpk_ui_origin_read(const char *installed, uint32_t media, char *source, size_t capacity);
void pico_mfpk_ui_origin_remove(const char *installed);
