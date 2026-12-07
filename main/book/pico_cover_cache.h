/* SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

bool pico_cover_cache_available(void);
bool pico_cover_cache_can_fill(void);
bool pico_cover_cache_read(const char *path, bool home, uint8_t *gray,
                           unsigned *width, unsigned *height, struct stat *source);
void pico_cover_cache_stage(const char *path, bool home, const struct stat *source,
                            const uint8_t *gray, unsigned width, unsigned height, uint64_t art_stamp);
void pico_cover_cache_flush(bool keep);
