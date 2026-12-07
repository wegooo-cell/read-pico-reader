/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t left, top, advance;
    uint16_t width, height;
} pico_gfc_metrics_t;

uint64_t pico_gfc_face_key(int fd, const char *path, const uint8_t *source_sha);
bool pico_gfc_get(bool reader, uint64_t face, uint32_t media, uint32_t mount,
                  uint32_t codepoint, uint16_t px, uint16_t style,
                  pico_gfc_metrics_t *metrics, uint8_t **bitmap);
void pico_gfc_put(bool reader, uint64_t face, uint32_t media, uint32_t mount,
                  uint32_t codepoint, uint16_t px, uint16_t style,
                  const pico_gfc_metrics_t *metrics, const uint8_t *bitmap);
void pico_gfc_flush(uint32_t media, uint32_t mount);
void pico_gfc_release(void);
