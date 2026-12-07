#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint64_t pico_reader_image_key(const char *book, uint32_t size, int64_t modified,
                               size_t chapter, const char *source, int width, int height);
uint8_t *pico_reader_image_read(uint64_t key, int max_width, int max_height, size_t max_bytes,
                               int *width, int *height);
/// 每次最多写一块，返回 true 时继续调用。调用方持有位图直至完成或取消。
/// Write at most one chunk and return true while pending. The caller owns pixels until completion or cancellation.
bool pico_reader_image_save_step(uint64_t key, const uint8_t *pixels, int width, int height);
void pico_reader_image_save_cancel(void);
