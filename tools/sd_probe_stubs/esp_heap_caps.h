#pragma once
#include <stdlib.h>
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_DMA 2
static inline void *heap_caps_malloc(size_t n, int caps) {(void)caps;return malloc(n);}
static inline size_t heap_caps_get_free_size(int caps) {(void)caps;return 128u * 1024;}
static inline void *heap_caps_aligned_alloc(size_t alignment, size_t size, int caps) {
    (void)caps;
    return aligned_alloc(alignment, size);
}
static inline void heap_caps_free(void *p) {free(p);}
