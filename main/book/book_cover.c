/* SPDX-License-Identifier: Apache-2.0 */
#include "book_cover.h"
#include "metalio_cover_cache.h"
#if KIIKO_BOARD_METALIO47
#ifdef ESP_PLATFORM
#include "metalio_jpeg.h"
#endif
#else
#endif
#include "book_cover_auto.h"
#include "book_epub.h"
#include "book_fb2.h"
#include "book_mobi.h"
#include "book_title.h"
#include "book_weread_cover.h"
#include <dirent.h>
#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_heap_caps.h"
#ifdef ESP_PLATFORM
#include "esp_log.h"
#if !KIIKO_BOARD_METALIO47
#include "esp_timer.h"
#endif
#endif
#include "read_pico_webp.h"
#if KIIKO_BOARD_METALIO47
#else
#if defined(ESP_PLATFORM) || defined(KIIKO_LOWZAG_HOST_TEST)
#include "lowzag.h"
#define KIIKO_USE_LOWZAG 1
#endif
#endif
#include "jpeg_decoder.h"
#include "JPEGDEC.h"
#include "png.h"
#if defined(ESP_PLATFORM) && CONFIG_JD_USE_ROM
#include "rom/tjpgd.h"
typedef unsigned int stream_jpeg_result_t;
typedef unsigned int stream_jpeg_size_t;
#else
#include "tjpgd.h"
typedef int stream_jpeg_result_t;
typedef size_t stream_jpeg_size_t;
#endif
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
static void decode_yield(unsigned at) {
#ifdef ESP_PLATFORM
    if ((at & 63u) == 0) vTaskDelay(1);
#else
    (void)at;
#endif
}

static void *cover_alloc(size_t n) {
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
static size_t image_work_budget(size_t limit) {
#ifdef ESP_PLATFORM
    const size_t reserve = 512u * 1024u;
    size_t free_bytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t room = free_bytes > reserve ? free_bytes - reserve : 0;
    if (limit > room) return room;
#endif
    return limit;
}
static uint8_t luminance(uint8_t r, uint8_t g, uint8_t b) {
    return (uint8_t)(((unsigned)r * 77 + (unsigned)g * 150 + (unsigned)b * 29) >> 8);
}

// 目标下标映射回源窗口坐标：中心对齐，Q8 定点，整数部分进 *out_at、小数部分 0..255 进
// *out_frac。原来每个目标像素直接取一个源像素，缩放后细节整块丢掉；中心对齐保证裁出来的
// 窗口正落在目标上，不会差半个像素。
// Map a destination index back to source-window coordinates: centre-aligned, Q8 fixed point, the
// integer part into *out_at and the 0..255 fraction into *out_frac. Sampling a single source pixel
// per destination pixel dropped detail wholesale once scaled down; centre-aligning keeps the crop
// window landing on the destination instead of half a pixel off.
static void scale_axis(unsigned at, unsigned dst_n, unsigned src_n, int *out_at, int *out_frac) {
    if (dst_n < 2 || src_n < 2) { *out_at = 0; *out_frac = 0; return; }
    // 源坐标 = ((2·at + 1)·src_n − dst_n) / (2·dst_n)。/ Source = ((2*at + 1)*src_n - dst_n) / (2*dst_n).
    int64_t q = (((2 * (int64_t)at + 1) * src_n - (int64_t)dst_n) * 256) / (2 * (int64_t)dst_n);
    if (q < 0) q = 0;
    const int64_t last = (int64_t)src_n - 1;
    if ((q >> 8) > last) q = last << 8;
    *out_at = (int)(q >> 8);
    *out_frac = (int)(q & 0xFF);
}

typedef struct { uint16_t at; uint8_t frac; } scale_step_t;

// 一根轴的映射表，放在 PSRAM：同一根轴上每个像素的权重都一样，算一次就够。
// One axis's map, kept in PSRAM: the weights repeat along an axis, so they are computed once.
static scale_step_t *scale_map(unsigned dst_n, unsigned src_n) {
    scale_step_t *map = cover_alloc(sizeof(scale_step_t) * (dst_n ? dst_n : 1));
    if (!map) return NULL;
    for (unsigned i = 0; i < dst_n; ++i) {
        int at = 0, frac = 0;
        scale_axis(i, dst_n, src_n, &at, &frac);
        map[i].at = (uint16_t)at;
        map[i].frac = (uint8_t)frac;
    }
    return map;
}

// 取相邻的下一个源下标，到边界就停住，相当于把边缘像素拉出去用。
// The next source index, clamped at the edge so the border pixel is stretched outwards.
static inline int scale_next(int at, unsigned src_n) {
    return (unsigned)(at + 1) < src_n ? at + 1 : at;
}

// 四点双线性：a b 在上、c d 在下，fx 与 fy 是 0..255 的权重。
// Four-point bilinear: a b on top, c d below, fx and fy are 0..255 weights.
static inline uint8_t bilinear4(int a, int b, int c, int d, int fx, int fy) {
    const int top = a + (((b - a) * fx + 128) >> 8);
    const int bot = c + (((d - c) * fx + 128) >> 8);
    return (uint8_t)(top + (((bot - top) * fy + 128) >> 8));
}

// RGB565 一个像素的亮度，双线性要连着取几个点所以单列。
// Luminance of one RGB565 pixel; separate because bilinear reads several per output pixel.
static inline int rgb565_gray(const uint8_t *row, unsigned at) {
    const uint8_t *p = row + (size_t)at * 2;
    const uint16_t color = (uint16_t)p[0] | (uint16_t)p[1] << 8;
    const uint8_t r = (uint8_t)((color >> 11) & 31);
    const uint8_t g = (uint8_t)((color >> 5) & 63);
    const uint8_t b = (uint8_t)(color & 31);
    return luminance((uint8_t)((r << 3) | (r >> 2)), (uint8_t)((g << 2) | (g >> 4)),
                     (uint8_t)((b << 3) | (b >> 2)));
}

book_crop_t book_cover_crop(unsigned src_width, unsigned src_height,
                            unsigned dst_width, unsigned dst_height) {
    book_crop_t crop = {0, 0, src_width, src_height};
    if (!src_width || !src_height || !dst_width || !dst_height) return crop;
    // 比较 dst_w/src_w 与 dst_h/src_h，用交叉相乘避免浮点。
    // Compare dst_w/src_w against dst_h/src_h by cross-multiplying, avoiding floating point.
    if ((uint64_t)dst_width * src_height >= (uint64_t)dst_height * src_width) {
        // 宽边受限：占满整宽，上下居中裁。/ Width-bound: keep the full width, crop top and bottom.
        unsigned height = (unsigned)((uint64_t)dst_height * src_width / dst_width);
        if (height < 1) height = 1;
        if (height > src_height) height = src_height;
        crop.height = height;
        crop.y = (src_height - height) / 2;
    } else {
        // 高边受限：占满整高，左右居中裁。/ Height-bound: keep the full height, crop left and right.
        unsigned width = (unsigned)((uint64_t)dst_width * src_height / dst_height);
        if (width < 1) width = 1;
        if (width > src_width) width = src_width;
        crop.width = width;
        crop.x = (src_width - width) / 2;
    }
    return crop;
}

/* ---- JPEG 帧头 / JPEG frame header ---- */

// 读 SOF 标记与帧尺寸，只走标记段、不解码。
// 0xC0 是基线，0xC2 是渐进式；ROM TJpgDec 只解基线，所以渐进式要交给 JPEGDEC。
// Walk the marker segments and read the SOF marker plus the frame size. 0xC0 is baseline and
// 0xC2 is progressive; the ROM TJpgDec decodes baseline only, so progressive frames go to
// JPEGDEC.


/* ---- 渐进式 JPEG / Progressive JPEG ---- */

// EIGHT_BIT_GRAYSCALE 下 pPixels 每像素一个字节。JPEGDEC 按 MCU 块回调：块内 stride 是
// iWidth，只有 iWidthUsed 列有效，坐标落在 JPEGDEC 缩放后的空间里。
// Under EIGHT_BIT_GRAYSCALE pPixels holds one byte per pixel. JPEGDEC calls back per MCU
// block: the stride inside a block is iWidth, only iWidthUsed columns are valid, and the
// coordinates live in JPEGDEC's reduced space.
typedef struct {
    uint8_t *plane;
    unsigned stride, height;
} jpegdec_plane_t;

static int jpegdec_collect(JPEGDRAW *draw) {
    jpegdec_plane_t *plane = draw->pUser;
    if (!plane || !plane->plane || draw->iBpp != 8 || !draw->pPixels || draw->iWidth < 1) return 0;
    const uint8_t *src = (const uint8_t *)draw->pPixels;
    const int columns = draw->iWidthUsed < draw->iWidth ? draw->iWidthUsed : draw->iWidth;
    for (int row = 0; row < draw->iHeight; ++row) {
        size_t y = (size_t)draw->y + row;
        if (draw->y + row < 0 || y >= plane->height) break;
        for (int column = 0; column < columns; ++column) {
            if (draw->x + column < 0) continue;
            size_t x = (size_t)draw->x + column;
            if (x >= plane->stride) continue;
            plane->plane[y * plane->stride + x] = src[(size_t)row * draw->iWidth + column];
        }
    }
    return 1;
}

// ESP-IDF 下 JPEGDEC 只提供 C++ 类，组件里有一层 extern "C" 包装。
// Under ESP-IDF JPEGDEC only offers the C++ class; the component wraps it with C linkage.
extern int jpegdec_gray_progressive(const uint8_t *data, int size, JPEG_DRAW_CALLBACK *draw,
                                    void *user, int *drawn_width, int *drawn_height);
extern int jpegdec_gray_ram(const uint8_t *data, int size, int divisor, JPEG_DRAW_CALLBACK *draw,
                            void *user, int *drawn_width, int *drawn_height);

bool book_cover_resample_gray(const uint8_t *plane, unsigned stride, unsigned height,
                               unsigned out_width, unsigned out_height, uint8_t *out) {
    if (!plane || !out || !stride || !height || !out_width || !out_height) return false;
    const book_crop_t crop = book_cover_crop(stride, height, out_width, out_height);
    scale_step_t *xmap = scale_map(out_width, crop.width);
    scale_step_t *ymap = scale_map(out_height, crop.height);
    if (!xmap || !ymap) { free(xmap); free(ymap); return false; }
    for (unsigned y = 0; y < out_height; ++y) {
        const int sy = ymap[y].at, fy = ymap[y].frac;
        const int sy1 = scale_next(sy, crop.height);
        const uint8_t *r0 = plane + (size_t)(crop.y + (unsigned)sy) * stride;
        const uint8_t *r1 = plane + (size_t)(crop.y + (unsigned)sy1) * stride;
        for (unsigned x = 0; x < out_width; ++x) {
            const int sx = xmap[x].at, fx = xmap[x].frac;
            const int sx1 = scale_next(sx, crop.width);
            out[y * out_width + x] = bilinear4(
                r0[crop.x + (unsigned)sx], r0[crop.x + (unsigned)sx1],
                r1[crop.x + (unsigned)sx], r1[crop.x + (unsigned)sx1], fx, fy);
        }
        decode_yield(y);
    }
    free(xmap);
    free(ymap);
    return true;
}

// ROM 解码器失败时的兜底：JPEGDEC 直接解 1/2..1/8 小平面，内存占用远低于整幅 RGB565。
// Fallback when the ROM decoder path fails: JPEGDEC decodes a 1/2..1/8 plane directly, far
// less memory than a full RGB565 frame.
static bool jpegdec_gray_fallback(const uint8_t *data, size_t size, unsigned frame_width,
                                  unsigned frame_height, unsigned out_width, unsigned out_height,
                                  uint8_t *out) {
    if (!data || size < 4 || size > INT32_MAX || !frame_width || !frame_height) return false;
    unsigned divisor = 1;
    while (divisor < 8 && frame_width / (divisor * 2) >= out_width &&
           frame_height / (divisor * 2) >= out_height) divisor *= 2;
    jpegdec_plane_t plane = {0};
    const size_t budget = image_work_budget(4u * 1024u * 1024u);
    for (; divisor <= 8; divisor *= 2) {
        plane.stride = (frame_width + divisor - 1) / divisor;
        plane.height = (frame_height + divisor - 1) / divisor;
        if (plane.stride > 4096 || plane.height > 4096) continue;
        size_t bytes = (size_t)plane.stride * plane.height;
        if (bytes <= budget && (plane.plane = cover_alloc(bytes))) break;
    }
    if (!plane.plane) return false;
    memset(plane.plane, 0xFF, (size_t)plane.stride * plane.height);
    const bool decoded = jpegdec_gray_ram(data, (int)size, (int)divisor, jpegdec_collect, &plane,
                                          NULL, NULL) != 0;
    const bool ok = decoded && book_cover_resample_gray(plane.plane, plane.stride, plane.height,
                                                  out_width, out_height, out);
    free(plane.plane);
    return ok;
}

// 渐进式只取 DC 扫描，JPEGDEC 因此固定输出 1/8 分辨率；平面尺寸由帧头算出，
// 与小平面一起缩到目标尺寸。对封面（176×240）来说已经足够，也避开了整幅系数数组。
// Progressive decoding reads the DC scan only, so JPEGDEC always emits 1/8 resolution. The plane
// size comes from the frame header and is resampled to the requested size: plenty for a 176x240
// cover, and it never holds the full coefficient array.
static bool jpegdec_gray(const uint8_t *data, size_t size, unsigned frame_width,
                         unsigned frame_height, unsigned out_width, unsigned out_height,
                         uint8_t *out) {
    if (!data || size < 4 || size > INT32_MAX || !frame_width || !frame_height) return false;
    jpegdec_plane_t plane = {
        .stride = (frame_width + 7) / 8,
        .height = (frame_height + 7) / 8,
    };
    if (plane.stride > 4096 || plane.height > 4096 ||
        (size_t)plane.stride * plane.height > image_work_budget(4u * 1024u * 1024u)) return false;
    plane.plane = cover_alloc((size_t)plane.stride * plane.height);
    if (!plane.plane) return false;
    memset(plane.plane, 0xFF, (size_t)plane.stride * plane.height);
    const bool decoded = jpegdec_gray_progressive(data, (int)size, jpegdec_collect, &plane,
                                                 NULL, NULL) != 0;
    bool ok = false;
    if (decoded) {
        // 1/8 小平面同样按长边铺满 + 居中裁剪映射到目标。
        // The 1/8 plane maps to the target the same way: fill the longer side, centre-crop.
        const book_crop_t crop = book_cover_crop(plane.stride, plane.height, out_width, out_height);
        scale_step_t *xmap = scale_map(out_width, crop.width);
        scale_step_t *ymap = scale_map(out_height, crop.height);
        if (xmap && ymap) {
            for (unsigned y = 0; y < out_height; ++y) {
                const int sy = ymap[y].at, fy = ymap[y].frac;
                const int sy1 = scale_next(sy, crop.height);
                const uint8_t *r0 = plane.plane + (size_t)(crop.y + (unsigned)sy) * plane.stride;
                const uint8_t *r1 = plane.plane + (size_t)(crop.y + (unsigned)sy1) * plane.stride;
                for (unsigned x = 0; x < out_width; ++x) {
                    const int sx = xmap[x].at, fx = xmap[x].frac;
                    const int sx1 = scale_next(sx, crop.width);
                    out[y * out_width + x] = bilinear4(
                        r0[crop.x + (unsigned)sx], r0[crop.x + (unsigned)sx1],
                        r1[crop.x + (unsigned)sx], r1[crop.x + (unsigned)sx1], fx, fy);
                }
                decode_yield(y);
            }
            ok = true;
        }
        free(xmap);
        free(ymap);
    }
    free(plane.plane);
    return ok;
}

// RGB565 平面 → 目标灰度：长边铺满、居中裁剪、双线性；基线 JPEG 与 WebP 共用。
// RGB565 plane to target gray: fill the longer side, centre-crop, bilinear; shared by baseline
// JPEG and WebP.
static bool rgb565_plane_gray(const uint8_t *pixels, unsigned source_width, unsigned source_height,
                              unsigned out_width, unsigned out_height, uint8_t *out) {
    if (!pixels || !source_width || !source_height) return false;
    const book_crop_t crop = book_cover_crop(source_width, source_height, out_width, out_height);
    scale_step_t *xmap = scale_map(out_width, crop.width);
    scale_step_t *ymap = scale_map(out_height, crop.height);
    if (!xmap || !ymap) { free(xmap); free(ymap); return false; }
    for (unsigned y = 0; y < out_height; ++y) {
        const int sy = ymap[y].at, fy = ymap[y].frac;
        const int sy1 = scale_next(sy, crop.height);
        const uint8_t *r0 = pixels + (size_t)(crop.y + (unsigned)sy) * source_width * 2;
        const uint8_t *r1 = pixels + (size_t)(crop.y + (unsigned)sy1) * source_width * 2;
        for (unsigned x = 0; x < out_width; ++x) {
            const int sx = xmap[x].at, fx = xmap[x].frac;
            const int sx1 = scale_next(sx, crop.width);
            out[y * out_width + x] = bilinear4(
                rgb565_gray(r0, crop.x + (unsigned)sx), rgb565_gray(r0, crop.x + (unsigned)sx1),
                rgb565_gray(r1, crop.x + (unsigned)sx), rgb565_gray(r1, crop.x + (unsigned)sx1),
                fx, fy);
        }
        decode_yield(y);
    }
    free(xmap);
    free(ymap);
    return true;
}

#ifdef KIIKO_USE_LOWZAG
/* ---- 渐进式 JPEG（lowzag）/ Progressive JPEG via lowzag ---- */

typedef struct { const uint8_t *data; size_t size, pos; } lowzag_mem_input_t;
static int lowzag_mem_read(void *ctx, uint8_t *buf, size_t len) {
    lowzag_mem_input_t *input = (lowzag_mem_input_t *)ctx;
    if (!input || !buf) return -1;
    if (input->pos >= input->size) return 0;
    size_t room = input->size - input->pos;
    if (len > room) len = room;
    memcpy(buf, input->data + input->pos, len);
    input->pos += len;
    return (int)len;
}

typedef struct {
    uint8_t *rows[2];            // 两行缩小后的亮度环 / ring of two reduced-luma rows
    unsigned width;              // 缩小图宽度 / reduced width
    const scale_step_t *xmap, *ymap;
    unsigned crop_x, crop_y, crop_w, crop_h;
    unsigned out_w, out_h;
    uint8_t *out;
    unsigned next_row;
} lowzag_stream_t;

// lowzag 逐行交回 RGB；这里只留亮度，并在两行都到位时直接把输出行画进最终位图，
// 不再为整幅缩小图分配一块平面（设备上那 300-500 KB 正是选档的瓶颈）。
// lowzag returns RGB rows; keep luminance and paint each output row as soon as both of its
// reduced rows are available, instead of holding a whole reduced plane (that 300-500 KB plane is
// exactly what forced a coarser scale on the device).
static void lowzag_row_stream(void *ctx, int y, int w, const uint8_t *rgb) {
    lowzag_stream_t *s = (lowzag_stream_t *)ctx;
    if (!s || !s->out || !rgb || w <= 0 || y < 0) return;
    const unsigned row = (unsigned)y;
    if (row < s->crop_y || row >= s->crop_y + s->crop_h) return;
    const unsigned local = row - s->crop_y;
    uint8_t *row_data = s->rows[local & 1u];
    const unsigned width = (unsigned)w < s->width ? (unsigned)w : s->width;
    for (unsigned x = 0; x < width; ++x)
        row_data[x] = luminance(rgb[(size_t)x * 3], rgb[(size_t)x * 3 + 1], rgb[(size_t)x * 3 + 2]);
    // 输出行按源行顺序推进：某输出行的两行都到位就画。
    // Emit output rows in source order once both of their reduced rows have arrived.
    while (s->next_row < s->out_h) {
        const unsigned j = s->next_row;
        const int sy = s->ymap[j].at;
        const int sy1 = scale_next(sy, s->crop_h);
        if ((unsigned)sy1 != local) break;
        const int fy = s->ymap[j].frac;
        const uint8_t *row_a = (unsigned)sy == local ? row_data : s->rows[(local - 1u) & 1u];
        uint8_t *dst = s->out + (size_t)j * s->out_w;
        for (unsigned x = 0; x < s->out_w; ++x) {
            const int sx = s->xmap[x].at, fx = s->xmap[x].frac;
            const int sx1 = scale_next(sx, s->crop_w);
            dst[x] = bilinear4(row_a[s->crop_x + (unsigned)sx], row_a[s->crop_x + (unsigned)sx1],
                               row_data[s->crop_x + (unsigned)sx], row_data[s->crop_x + (unsigned)sx1],
                               fx, fy);
        }
        ++s->next_row;
    }
}

static void *lowzag_psram_alloc(void *ctx, size_t size) {
    (void)ctx;
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
static void lowzag_psram_free(void *ctx, void *ptr) {
    (void)ctx;
    heap_caps_free(ptr);
}

// 渐进式 JPEG：lowzag 在 1/1..1/8 里按“够清晰、装得下”两件事选档，避免 JPEGDEC 的固定 1/8。
// 选档顺序是 1/1 → 1/8（先清晰后省内存）：输出不小于目标 3/4 才接受，同时不超过目标 3 倍，
// 免得为 176×240 封面去解整幅 1200×1600。
// Progressive JPEG: lowzag picks among 1/1..1/8 for "sharp enough and it fits" instead of
// JPEGDEC's fixed 1/8. The ladder runs 1/1 -> 1/8 (quality first): an output at least 3/4 of the
// target is accepted, and at most 3x the target so a 176x240 cover does not decode a whole frame.
static bool lowzag_gray(const uint8_t *data, size_t size, unsigned out_width, unsigned out_height,
                        uint8_t *out) {
    if (!data || !size || !out || !out_width || !out_height) return false;
    int source_w = 0, source_h = 0;
    if (lowzag_probe(data, size, &source_w, &source_h) != LOWZAG_OK) return false;
    if (source_w <= 0 || source_h <= 0) return false;
    const size_t budget = image_work_budget(6u * 1024u * 1024u);
    if (budget <= 512u * 1024u) return false;

    lowzag_cfg_t cfg = LOWZAG_CFG_INIT;
    lowzag_mem_input_t input = {data, size, 0};
    cfg.read = lowzag_mem_read;
    cfg.read_ctx = &input;
    cfg.alloc = lowzag_psram_alloc;
    cfg.alloc_ctx = NULL;
    cfg.free = lowzag_psram_free;

    // 目标下界：不小于显示尺寸的 3/4；上界：不超过 3 倍，避免白算。
    // Lower bound: at least 3/4 of the display size; upper bound: at most 3x it, so no wasted work.
    const int64_t min_w = ((int64_t)out_width * 3 + 3) / 4;
    const int64_t min_h = ((int64_t)out_height * 3 + 3) / 4;
    const int64_t max_w = (int64_t)out_width * 3;
    const int64_t max_h = (int64_t)out_height * 3;

    int chosen_scale = 0, chosen_w = 0, chosen_h = 0;
    for (int pass = 0; pass < 2 && !chosen_scale; ++pass) {
        // pass 0 要清晰度；pass 1 只要求装得下，宁可粗一点也不留 1/8 兜底。
        // Pass 0 demands sharpness; pass 1 only demands it fits, rather than dropping to 1/8.
        for (int d = 1; d <= 8; d <<= 1) {
            const int ow = (source_w + d - 1) / d;
            const int oh = (source_h + d - 1) / d;
            if (pass == 0 && ((int64_t)ow < min_w || (int64_t)oh < min_h ||
                              (int64_t)ow > max_w || (int64_t)oh > max_h)) continue;
            // 输出平面改成逐行直写，不再占一块比系数还大的中间图；预算几乎全给 lowzag。
            // The output plane is streamed row by row now, so nearly the whole budget goes to
            // lowzag instead of to a middle plane larger than the coefficients.
            cfg.mem_limit = budget;
            cfg.force_scale = d;
            lowzag_estimate_t est = LOWZAG_ESTIMATE_INIT;
            if (lowzag_estimate(&cfg, data, size, &est) != LOWZAG_OK) continue;
            if (!est.out_w || !est.out_h) continue;
            if (est.alloc_bytes > budget) continue;
            chosen_scale = d;
            chosen_w = est.out_w;
            chosen_h = est.out_h;
            break;
        }
    }
    if (!chosen_scale) return false;

    // 缩小图 → 显示尺寸的裁剪与双线性映射，边收边画。
    // Crop and bilinear mapping from the reduced image to the display size, painted as rows arrive.
    const book_crop_t crop = book_cover_crop((unsigned)chosen_w, (unsigned)chosen_h,
                                             out_width, out_height);
    if (!crop.width || !crop.height || crop.x + crop.width > (unsigned)chosen_w ||
        crop.y + crop.height > (unsigned)chosen_h) return false;
    scale_step_t *xmap = scale_map(out_width, crop.width);
    scale_step_t *ymap = scale_map(out_height, crop.height);
    if (!xmap || !ymap) { free(xmap); free(ymap); return false; }
    uint8_t *rows[2] = {cover_alloc((size_t)chosen_w), cover_alloc((size_t)chosen_w)};
    if (!rows[0] || !rows[1]) {
        free(rows[0]);
        free(rows[1]);
        free(xmap);
        free(ymap);
        return false;
    }
    lowzag_stream_t stream = {
        .rows = {rows[0], rows[1]},
        .width = (unsigned)chosen_w,
        .xmap = xmap,
        .ymap = ymap,
        .crop_x = crop.x,
        .crop_y = crop.y,
        .crop_w = crop.width,
        .crop_h = crop.height,
        .out_w = out_width,
        .out_h = out_height,
        .out = out,
    };
    cfg.force_scale = chosen_scale;
    cfg.row = lowzag_row_stream;
    cfg.row_ctx = &stream;
    input.pos = 0;

    lowzag_info_t info = LOWZAG_INFO_INIT;
    const lowzag_err_t err = lowzag_decode(&cfg, &info);
    const bool ok = err == LOWZAG_OK && stream.next_row == out_height;
    free(rows[0]);
    free(rows[1]);
    free(xmap);
    free(ymap);
    return ok;
}

#endif

static bool jpeg_gray(const uint8_t *data, size_t size, unsigned out_width,
                      unsigned out_height, uint8_t *out) {
    if (size > UINT32_MAX) return false;
    uint8_t sof = 0;
    unsigned frame_width = 0, frame_height = 0;
    const bool have_frame = book_jpeg_frame(data, size, &sof, &frame_width, &frame_height);
#if KIIKO_BOARD_METALIO47
#ifdef ESP_PLATFORM
    if(metalio_jpeg_gray(data,size,NULL,out_width,out_height,out))return true;
    // 用户2026-11-05：S31 大尺寸/渐进式封面在内存紧时会让整幅解码失败；先让 JPEGDEC 直接解
    // 1/2..1/8 小平面兜底（占地远小于整幅系数/位图），再考虑其它解码器。
    // User2026-11-05: oversized/progressive S31 covers can exhaust the full-frame decoder; try
    // JPEGDEC's 1/2..1/8 plane first, which needs far less memory than coefficients or a bitmap.
    if (have_frame && jpegdec_gray_fallback(data, size, frame_width, frame_height,
                                           out_width, out_height, out)) return true;
    if(!metalio_jpeg_fallback_allowed())return false;
#endif
#endif
    if (have_frame && sof == 0xC2) {
#ifdef KIIKO_USE_LOWZAG
        if(lowzag_gray(data,size,out_width,out_height,out))return true;
#endif
        return jpegdec_gray(data, size, frame_width, frame_height, out_width, out_height, out);
    }
    // 试验：基线 JPEG 也先交给 JPEGDEC 的全平面灰度解码（1/1~1/8，按目标尺寸选取），
    // 与 TJpgDec 同级的清晰度，失败仍回落 TJpgDec。
    // Trial: decode baseline JPEGs with JPEGDEC's full plane (1/1..1/8 chosen from the target size),
    // matching TJpgDec's sharpness; TJpgDec remains the fallback.
    if (have_frame && sof != 0xC2 &&
        jpegdec_gray_fallback(data, size, frame_width, frame_height, out_width, out_height, out))
        return true;
    esp_jpeg_image_cfg_t cfg = { .indata = (uint8_t *)data, .indata_size = (uint32_t)size,
                                 .out_format = JPEG_IMAGE_FORMAT_RGB565 };
    esp_jpeg_image_output_t info = {0};
    size_t limit = image_work_budget(out_width <= BOOK_COVER_W && out_height <= BOOK_COVER_H
        ? 3u * 1024u * 1024u : 6u * 1024u * 1024u);
    bool decoded = false;
    for (int scale = JPEG_IMAGE_SCALE_0; scale <= JPEG_IMAGE_SCALE_1_8; ++scale) {
        cfg.out_scale = scale;
        // 取信息失败或整幅 RGB565 超预算时继续尝试更小的缩放，最后交给 JPEGDEC 兜底。
        // On info failure or an over-budget RGB565 frame, try a smaller scale and finally the
        // JPEGDEC fallback instead of giving up.
        if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK) break;
        if (!info.width || !info.height || !info.output_len || info.output_len > limit) continue;
        uint8_t *pixels = cover_alloc(info.output_len);
        if (!pixels) continue;
        cfg.outbuf = pixels;
        cfg.outbuf_size = info.output_len;
        if (esp_jpeg_decode(&cfg, &info) == ESP_OK)
            decoded = rgb565_plane_gray(pixels, info.width, info.height, out_width, out_height, out);
        free(pixels);
        if (decoded) break;
    }
    if (decoded) return true;
    // 大尺寸 Exif JPEG 在部分基线上会让 ROM 解码器失败；JPEGDEC 直接解 1/2..1/8 小平面。
    // Large Exif baseline JPEGs can defeat the ROM decoder; let JPEGDEC decode a 1/2..1/8 plane.
    return have_frame && jpegdec_gray_fallback(data, size, frame_width, frame_height,
                                               out_width, out_height, out);
}

// WebP：先整幅/限幅解成 RGB565 平面，再走与基线 JPEG 相同的裁剪缩放。
// WebP: decode a (size-capped) RGB565 plane, then reuse the same crop/scale as baseline JPEG.
static bool webp_gray(const uint8_t *data, size_t size, unsigned out_width, unsigned out_height,
                      uint8_t *out) {
    // 与 jpeg_gray 同一预算：封面尺寸 3 MiB，其余 6 MiB；RGB565 两字节一像素。
    // Same budget as jpeg_gray: 3 MiB for cover-sized output, 6 MiB otherwise; two bytes per pixel.
    const size_t limit = image_work_budget(out_width <= BOOK_COVER_W && out_height <= BOOK_COVER_H
        ? 3u * 1024u * 1024u : 6u * 1024u * 1024u);
    uint8_t *plane = NULL;
    unsigned source_width = 0, source_height = 0;
    if (limit < 4 || !read_pico_webp_rgb565(data, size, limit / 4, &plane, &source_width, &source_height))
        return false;
    const bool ok = rgb565_plane_gray(plane, source_width, source_height, out_width, out_height, out);
    free(plane);
    return ok;
}

#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
bool book_webp_file_layer(const char *path, unsigned width, unsigned height, uint8_t *gray, uint8_t *alpha) {
    if (!path || !width || !height || width > 684 || height > 1216 || !gray || !alpha) return false;
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        (uint64_t)st.st_size > 12u * 1024u * 1024u) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    const size_t bytes = (size_t)st.st_size;
    uint8_t *source = cover_alloc(bytes);
    const bool read = source && fread(source, 1, bytes, file) == bytes;
    fclose(file);

    uint8_t *rgba = NULL;
    unsigned sw, sh;
    const size_t budget = image_work_budget(6u * 1024u * 1024u);
    const bool decoded = read && budget >= 8 &&
        read_pico_webp_rgba(source, bytes, budget / 8, &rgba, &sw, &sh);
    free(source);
    if (!decoded) return false;
    const book_crop_t crop = book_cover_crop(sw, sh, width, height);
    for (unsigned y = 0; y < height; ++y) {
        const unsigned sy = crop.y + (uint64_t)y * crop.height / height;
        for (unsigned x = 0; x < width; ++x) {
            const unsigned sx = crop.x + (uint64_t)x * crop.width / width;
            const uint8_t *p = rgba + ((size_t)sy * sw + sx) * 4;
            const size_t at = (size_t)y * width + x;
            const unsigned light = (77u * p[0] + 150u * p[1] + 29u * p[2] + 128u) >> 8;
            alpha[at] = p[3];
            gray[at] = (light * p[3] + 127u) / 255u;
        }
    }
    free(rgba);
    return true;
}
#endif

// GIF：只解第一帧（书内小图标/内嵌插图常是 GIF，动图也只显示首帧）；
// 透明像素保留白底，调色板亮度直接进灰度。
// GIF: decode only the first frame (inline book icons/illustrations are often GIF; animated
// files show their first frame). Transparent pixels keep a white background and palette entries
// convert straight to gray by luminance.
typedef struct { const uint8_t *data; size_t size, at; uint8_t block[256]; int block_len, block_pos; } gif_stream_t;

static int gif_stream_byte(gif_stream_t *s) {
    if (s->block_pos >= s->block_len) {
        if (s->at >= s->size) return -1;
        const int n = s->data[s->at++];
        if (n <= 0 || s->at + (size_t)n > s->size) return -1;
        memcpy(s->block, s->data + s->at, (size_t)n);
        s->at += (size_t)n;
        s->block_len = n;
        s->block_pos = 0;
    }
    return s->block[s->block_pos++];
}

// 标准 GIF LZW 解码；interlace 按四遍行序落盘，索引表尺寸由调用方保证。
// Standard GIF LZW decode; interlace writes the four-pass row order into the caller's index plane.
static bool gif_lzw_decode(const uint8_t *data, size_t size, size_t start, int min_code,
                           unsigned width, unsigned height, uint8_t *idx) {
    if (min_code < 2 || min_code > 8 || !width || !height) return false;
    const int clear = 1 << min_code, end = clear + 1;
    // 字典放 PSRAM：这几张表约 20 KiB，放主任务栈会直接溢出（开书/解码路径栈很紧）。
    // Keep the dictionary in PSRAM: ~20 KiB on the main task stack overflows the tight
    // open/decode path.
    uint8_t *dict = cover_alloc(4096u * 2u + 4096u * 3u);
    if (!dict) return false;
    int16_t *prefix = (int16_t*)dict;
    uint8_t *suffix = dict + 4096u * 2u;
    uint8_t *first = suffix + 4096u;
    uint8_t *stack = first + 4096u;
    for (int i = 0; i < clear; ++i) { prefix[i] = -1; suffix[i] = first[i] = (uint8_t)i; }
    gif_stream_t s = { .data = data, .size = size, .at = start };
    int code_size = min_code + 1, next = clear + 2, prev = -1;
    uint32_t acc = 0;
    int bits = 0;
    unsigned x = 0, row = 0;
    for (;;) {
        while (bits < code_size) {
            const int b = gif_stream_byte(&s);
            if (b < 0) do { free(dict); return false; } while (0);
            acc |= (uint32_t)b << bits;
            bits += 8;
        }
        int code = (int)(acc & ((1u << code_size) - 1));
        acc >>= code_size; bits -= code_size;
        if (code == clear) { code_size = min_code + 1; next = clear + 2; prev = -1; continue; }
        if (code == end) break;
        if (code > next) do { free(dict); return false; } while (0);
        const int code_in = code;
        int sp = 0;
        uint8_t first_char;
        if (code == next) {
            if (prev < 0) do { free(dict); return false; } while (0);
            first_char = first[prev];
            stack[sp++] = first_char;
            code = prev;
        } else {
            first_char = first[code];
        }
        int c = code;
        while (c >= 0 && sp < 4096) { stack[sp++] = suffix[c]; c = prefix[c]; }
        if (c >= 0) do { free(dict); return false; } while (0);
        while (sp > 0) {
            if (row >= height) do { free(dict); return false; } while (0);
            idx[(size_t)row * width + x] = stack[--sp];
            if (++x >= width) {
                x = 0; ++row;
            }
        }
        if (prev >= 0 && next < 4096) {
            prefix[next] = (int16_t)prev;
            suffix[next] = first_char;
            first[next] = first[prev];
            if (++next >= (1 << code_size) && code_size < 12) ++code_size;
        }
        // 字典链必须接本次读到的码，不能用临时展开后的码，否则 KwKwK 之后全部错位。
        // The dictionary chain links the code just read, not the temporary expanded code;
        // otherwise every pixel after the first KwKwK case shifts.
        prev = code_in;
    }
    free(dict);
    // 结束码不能代替缺失像素，否则会读取未初始化的索引。/ An end code cannot stand in for missing pixels.
    return row == height && x == 0;
}

static bool gif_gray(const uint8_t *data, size_t size, unsigned out_width, unsigned out_height,
                     uint8_t *out) {
    unsigned gw = 0, gh = 0;
    if (!book_gif_frame(data, size, &gw, &gh)) return false;
    const size_t screen_bytes = (size_t)gw * gh;
    if (!screen_bytes || screen_bytes > 4u * 1024u * 1024u) return false;
    bool gct = (data[10] & 0x80) != 0;
    const int gct_size = gct ? (2 << (data[10] & 7)) : 0;
    const uint8_t *gct_ptr = gct ? data + 13 : NULL;
    size_t at = gct ? 13 + (size_t)gct_size * 3 : 13;
    if (at > size) return false;
    int transparent = -1;
    while (at < size) {
        const uint8_t tag = data[at++];
        if (tag == 0x3B) break;
        if (tag == 0x21) {
            if (at >= size) return false;
            const uint8_t label = data[at++];
            if (label == 0xF9 && at + 5 <= size) {
                const uint8_t len = data[at++];
                if (len >= 4 && at + len <= size) {
                    const uint8_t packed = data[at];
                    if (packed & 1) transparent = data[at + 3];
                }
                at += len;
                if (at < size) ++at;
                continue;
            }
            while (at < size) {
                const uint8_t n = data[at++];
                if (!n) break;
                at += n;
                if (at > size) return false;
            }
            continue;
        }
        if (tag != 0x2C || at + 9 > size) return false;
        const unsigned left = data[at] | (data[at + 1] << 8);
        const unsigned top = data[at + 2] | (data[at + 3] << 8);
        const unsigned fw = data[at + 4] | (data[at + 5] << 8);
        const unsigned fh = data[at + 6] | (data[at + 7] << 8);
        const uint8_t packed = data[at + 8];
        at += 9;
        const uint8_t *pal = gct_ptr;
        int pal_size = gct_size;
        if (packed & 0x80) {
            const int lsize = 2 << (packed & 7);
            if (at + (size_t)lsize * 3 > size) return false;
            pal = data + at;
            pal_size = lsize;
            at += (size_t)lsize * 3;
        }
        if (!pal || !pal_size || !fw || !fh || fw > 2048 || fh > 2048) return false;
        const size_t frame_bytes = (size_t)fw * fh;
        if (frame_bytes + screen_bytes + 32u * 1024u > image_work_budget(8u * 1024u * 1024u) ||
            at >= size) return false;
        const int min_code = data[at++];
        uint8_t *idx = cover_alloc((size_t)fw * fh);
        if (!idx) return false;
        const bool interlace = (packed & 0x40) != 0;
        if (!gif_lzw_decode(data, size, at, min_code, fw, fh, idx)) {
            free(idx);
            return false;
        }
        uint8_t *screen = cover_alloc(screen_bytes);
        if (!screen) { free(idx); return false; }
        memset(screen, 255, screen_bytes);
        // 交错 GIF 的存储行序按四遍扫描重排到画布行；逐行写入避免整帧索引乱序。
        // Interlaced GIFs store rows in four passes; reorder them onto canvas rows while copying.
        static const unsigned pass_start[4] = {0, 4, 2, 1}, pass_step[4] = {8, 8, 4, 2};
        unsigned pass = 0, target_row = 0;
        for (unsigned yy = 0; yy < fh; ++yy) {
            const unsigned draw_y = interlace ? target_row : yy;
            if (top + draw_y < gh) {
                for (unsigned xx = 0; xx < fw; ++xx) {
                    const uint8_t index = idx[(size_t)yy * fw + xx];
                    if ((int)index == transparent) continue;
                    const unsigned px = left + xx;
                    if (px >= gw) continue;
                    const uint8_t *rgb = pal + (size_t)(index % (unsigned)pal_size) * 3;
                    screen[(size_t)(top + draw_y) * gw + px] =
                        (uint8_t)(((unsigned)rgb[0] * 77 + (unsigned)rgb[1] * 150 + (unsigned)rgb[2] * 29) >> 8);
                }
            }
            if (interlace) {
                target_row += pass_step[pass];
                while (pass < 3 && target_row >= fh) {
                    ++pass;
                    target_row = pass_start[pass];
                }
            }
        }
        const bool ok = book_cover_resample_gray(screen, gw, gh, out_width, out_height, out);
        free(screen);
        free(idx);
        return ok;
    }
    return false;
}

typedef struct {
    const uint8_t *data;
    size_t size, pos;
    FILE *file;
    book_image_read_fn read;
    void *read_context;
} png_input_t;
static void png_read_mem(png_structp png, png_bytep dst, png_size_t count) {
    png_input_t *input = png_get_io_ptr(png);
    if (count > input->size - input->pos) png_error(png, "truncated PNG");
    if (input->read) {
        if (!input->read(input->read_context, dst, count)) png_error(png, "PNG stream read failed");
    } else if (input->file) { if (fread(dst, 1, count, input->file) != count) png_error(png, "truncated PNG file"); }
    else memcpy(dst, input->data + input->pos, count);
    input->pos += count;
}
#include "book_png_interlace.inc"
static bool png_gray_rows(const uint8_t *data, size_t size, FILE *file, unsigned out_width,
                     unsigned out_height, uint8_t *out, uint8_t *alpha,
                     bool (*sink)(void *, unsigned, unsigned, const uint8_t *, const uint8_t *), void *context,
                     book_image_read_fn read,void *read_context) {
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) return false;
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, NULL, NULL); return false; }
    uint8_t *volatile row = NULL;
    // 双线性要相邻两行，所以窗口内留两行灰度：行号按奇偶分别落在两个缓冲里。
    // Bilinear needs two adjacent rows, so two window rows of gray are kept, indexed by row parity.
    //
    // 这三个必须使用 volatile 并声明在 setjmp 之前：goto done 会跳过 setjmp 之后的初始化，在那里 free()
    // 未初始化的指针会崩。
    // These must be volatile and declared before setjmp: goto done skips the initialisers that follow it, and
    // freeing an uninitialised pointer there would crash.
    scale_step_t *volatile xmap = NULL, *volatile ymap = NULL;
    uint8_t *volatile rows[4] = {NULL, NULL, NULL, NULL};
    uint8_t *volatile masks[4] = {NULL, NULL, NULL, NULL};
    uint8_t *volatile output_row = NULL;
    png_input_t input = {data, size, 0, file,read,read_context};
    bool ok = false;
    const bool keep_alpha = alpha != NULL || sink != NULL;
    if (setjmp(png_jmpbuf(png))) goto done;
#if defined(ESP_PLATFORM) && defined(PNG_SET_USER_LIMITS_SUPPORTED)
    png_set_user_limits(png, 8192, 8192);
    png_set_chunk_malloc_max(png, 256u * 1024u);
    png_set_chunk_cache_max(png, 32);
#endif
    png_set_read_fn(png, &input, png_read_mem);
    png_read_info(png, info);
    png_uint_32 width = png_get_image_width(png, info), height = png_get_image_height(png, info);
    if (!width || !height || width > 8192 || height > 8192) goto done;
    int color = png_get_color_type(png, info), depth = png_get_bit_depth(png, info);
    const bool has_alpha = (color & PNG_COLOR_MASK_ALPHA) || png_get_valid(png, info, PNG_INFO_tRNS);
    const bool interlaced = png_get_interlace_type(png, info) != PNG_INTERLACE_NONE;
    if (depth == 16) png_set_strip_16(png);
    if (color == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color == PNG_COLOR_TYPE_GRAY && depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    // 非交错无透明 PNG 按原 1/3 通道解码，避免强扩 RGBA 与逐像素 /255 混合。
    const bool raw_opaque = !interlaced && !keep_alpha && !has_alpha;
    const unsigned bpp = raw_opaque
        ? ((color == PNG_COLOR_TYPE_GRAY) ? 1u : 3u)
        : 4u;
    if (!raw_opaque) {
        if (color == PNG_COLOR_TYPE_GRAY || color == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
        if (!has_alpha) png_set_filler(png, 0xff, PNG_FILLER_AFTER);
    }
    const int passes=png_set_interlace_handling(png);
    png_read_update_info(png, info);
    png_size_t stride = png_get_rowbytes(png, info);
    if (stride < (png_size_t)width * bpp || stride > 65536) goto done;
    row = cover_alloc(stride);
    if (!row) goto done;
    unsigned next_y = 0;
    // 流式读取时裁剪窗口同时作用于行与列：窗口外的行直接丢弃，列按窗口取样。
    // The streaming reader applies the crop window to rows and columns alike: rows outside the
    // window are dropped and columns are sampled inside it.
    const book_crop_t crop = book_cover_crop(width, height, out_width, out_height);
    if (passes>1) {
        if (!crop.width || !crop.height) goto done;
        xmap=scale_map(out_width,crop.width); ymap=scale_map(out_height,crop.height);
        size_t bytes=(size_t)out_width*out_height;
        // 四角分开申请，避免交错图再次需要数MiB连续块。
        // Allocate corners separately so interlaced input does not reintroduce a multi-MiB contiguous block.
        for(int i=0;i<4;++i){
            rows[i]=cover_alloc(bytes);
            if(keep_alpha)masks[i]=cover_alloc(bytes);
            if(!rows[i]||(keep_alpha&&!masks[i]))goto done;
            memset(rows[i],0,bytes);
            if(keep_alpha)memset(masks[i],0,bytes);
        }
        if (sink) output_row=cover_alloc(2u*out_width);
        if (!xmap || !ymap || !rows[0] || (keep_alpha && !masks[0]) || (sink && !output_row)) goto done;
        if (!png_gray_adam7(png,row,height,crop,xmap,ymap,out_width,out_height,rows,masks,
                           out,alpha,output_row,sink,context)) goto done;
        png_read_end(png,NULL); ok=true;
        goto done;
    }
    if (crop.width && crop.height) {
        xmap = scale_map(out_width, crop.width);
        ymap = scale_map(out_height, crop.height);
        rows[0] = cover_alloc(crop.width);
        rows[1] = cover_alloc(crop.width);
        if (keep_alpha) { masks[0] = cover_alloc(crop.width); masks[1] = cover_alloc(crop.width); }
    }
    if (sink) output_row = cover_alloc(2u * out_width);
    if (xmap && ymap && rows[0] && rows[1] && (!keep_alpha || (masks[0] && masks[1])) && (!sink || output_row)) {
        for (png_uint_32 y = 0; y < height; ++y) {
            png_read_row(png, row, NULL);
            decode_yield((unsigned)y);
            const int wy = (int)y - (int)crop.y;
            if (wy < 0 || wy >= (int)crop.height) continue;
            uint8_t *cur = rows[wy & 1];
            if (bpp == 1u) {
                memcpy(cur, row + crop.x, crop.width);
            } else if (bpp == 3u) {
                const uint8_t *p = row + (size_t)crop.x * 3u;
                for (unsigned x = 0; x < crop.width; ++x, p += 3)
                    cur[x] = luminance(p[0], p[1], p[2]);
            } else {
                const uint8_t *p = row + (size_t)crop.x * 4u;
                for (unsigned x = 0; x < crop.width; ++x, p += 4) {
                    const uint8_t a = p[3];
                    if (a == 255u) {
                        cur[x] = luminance(p[0], p[1], p[2]);
                    } else if (a == 0u) {
                        cur[x] = keep_alpha ? 0u : 255u;
                    } else {
                        const uint8_t gray = luminance(p[0], p[1], p[2]);
                        // 透明层保留预乘灰度与独立alpha，避免缩放后出现白边。/ Preserve premultiplied gray and alpha for layers, avoiding white scaling fringes.
                        cur[x] = (uint8_t)(((unsigned)gray * a + (keep_alpha ? 0 : 255u * (255u - a)) + 127u) / 255u);
                    }
                    if (keep_alpha) masks[wy & 1][x] = a;
                }
            }
            // 两行都齐了的目标行可以一次输出完：同一源行可能对应多个目标行（放大时）。
            // Every destination row whose two source rows are now present can be emitted: one source
            // row may serve several destination rows when scaling up.
            while (next_y < out_height) {
                const int sy = ymap[next_y].at, fy = ymap[next_y].frac;
                const int sy1 = scale_next(sy, crop.height);
                if (wy < sy1) break;
                const uint8_t *r0 = rows[sy & 1], *r1 = rows[sy1 & 1];
                uint8_t *destination = sink ? output_row : out + (size_t)next_y * out_width;
                uint8_t *opacity = sink ? output_row + out_width : alpha ? alpha + (size_t)next_y * out_width : NULL;
                for (unsigned x = 0; x < out_width; ++x) {
                    const int sx = xmap[x].at, fx = xmap[x].frac;
                    const int sx1 = scale_next(sx, crop.width);
                    destination[x] = bilinear4(r0[sx], r0[sx1], r1[sx], r1[sx1], fx, fy);
                    if (opacity) opacity[x] = bilinear4(masks[sy & 1][sx], masks[sy & 1][sx1],
                        masks[sy1 & 1][sx], masks[sy1 & 1][sx1], fx, fy);
                }
                if (sink && !sink(context, next_y, out_width, destination, opacity)) goto done;
                ++next_y;
            }
        }
    }
    if (next_y == out_height) { png_read_end(png, NULL); ok = true; }
done:
    free((void *)output_row);
    free(xmap);
    free(ymap);
    for(int i=0;i<4;++i){free((void*)rows[i]);free((void*)masks[i]);}
    free((void *)row);
    png_destroy_read_struct(&png, &info, NULL);
    return ok;
}

static bool png_gray_input(const uint8_t *data, size_t size, FILE *file, unsigned width,
                          unsigned height, uint8_t *out, uint8_t *alpha) {
    return png_gray_rows(data, size, file, width, height, out, alpha, NULL, NULL, NULL, NULL);
}

bool book_png_read_grayscale(book_image_read_fn read, void *context, size_t bytes,
                             unsigned width, unsigned height, uint8_t *out) {
    if (!read || !out || !bytes || !width || !height ||
        width > 1216 || height > 1216 || (size_t)width * height > 684u * 1216u) return false;
    return png_gray_rows(NULL, bytes, NULL, width, height, out, NULL, NULL, NULL, read, context);
}

bool book_cover_thumbnail(const uint8_t *data, size_t size, bool png,
                          uint8_t out[BOOK_COVER_W * BOOK_COVER_H]) {
    return book_image_grayscale(data, size, png, BOOK_COVER_W, BOOK_COVER_H, out);
}

bool book_image_grayscale(const uint8_t *data, size_t size, bool png,
                          unsigned out_width, unsigned out_height, uint8_t *out) {
    if (!data || !size || !out || !out_width || !out_height ||
        out_width > 1216 || out_height > 1216 || (size_t)out_width * out_height > 684u * 1216u)
        return false;
    // 格式按签名分派：WebP 的 png 标记为 false，不能落进 JPEG 分支。
    // Dispatch on the signature: WebP arrives with png=false and must not fall into JPEG.
    if (book_webp_is(data, size)) return webp_gray(data, size, out_width, out_height, out);
    if (book_gif_is(data, size)) return gif_gray(data, size, out_width, out_height, out);
    return png ? png_gray_input(data, size, NULL, out_width, out_height, out, NULL)
               : jpeg_gray(data, size, out_width, out_height, out);
}



/* ---- 共享封面缓存 / Shared cover cache ---- */

#define COVER_CACHE_MAGIC UINT32_C(0x52435041)
// 用户2026-11-05：旧版本会把“解码失败后生成的默认封面”当成真封面缓存，schema升到4作废这批记录，
// 下次重新解码真封面；默认封面只在本机内存里复用，不再落盘。
// User2026-11-05: older builds cached the generated default cover as if it were real. Schema 4
// invalidates those entries so the real cover is retried; the default cover stays in RAM only.
#define COVER_CACHE_SCHEMA 5u

typedef struct {
    uint32_t magic, schema, template_version, width, height;
    uint64_t file_size;
    int64_t modified;
    uint64_t path_hash, text_hash;
} cover_cache_header_t;

static uint64_t cover_hash(uint64_t hash, const char *text) {
    if (!text) text = "";
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    return (hash ^ 0xffu) * UINT64_C(1099511628211);
}

static void cover_cache_identity(const char *source, const char *title, const char *author,
                                 uint64_t size, int64_t modified, uint64_t font_key,
                                 cover_cache_header_t *header) {
    uint64_t path_hash = cover_hash(UINT64_C(14695981039346656037), source);
    uint64_t text_hash = cover_hash(cover_hash(UINT64_C(14695981039346656037), title), author);
    const char *ext = source ? strrchr(source, '.') : NULL;
    if (ext && !strcasecmp(ext, ".txt"))
        text_hash = (text_hash ^ font_key) * UINT64_C(1099511628211);
    *header = (cover_cache_header_t){
        .magic = COVER_CACHE_MAGIC, .schema = COVER_CACHE_SCHEMA,
        .template_version = BOOK_AUTO_COVER_VERSION,
        .width = BOOK_COVER_W, .height = BOOK_COVER_H,
        .file_size = size, .modified = modified,
        .path_hash = path_hash, .text_hash = text_hash,
    };
}
/* ---- 封面缓存分组目录 / Grouped cover cache folders ---- */
// 用户2026-11-24：200本书的封面缓存都放在同一个 covers 文件夹里有上千个文件，FAT 查不到一个文件要把整个目录
// 扫一遍（约0.1秒），新写一个文件要扫好几遍（0.4秒以上）。按书路径哈希的高6位分进64个子文件夹，每次只扫
// 几十个文件。旧 covers 与更早的板级目录只回退读取灰度封面和完整列表封面（解码代价高），其余缓存从灰度重建。
// User2026-11-24: with 200 books the flat covers folder holds over a thousand files; FAT scans the whole
// folder for every missing name (~0.1 s) and several times per new file (0.4 s or more). Covers now go into
// 64 subfolders chosen by the top six bits of the book path hash, so each lookup scans a few dozen files.
// The old covers folder and the older board roots are only read back for gray and full list covers, which
// are costly to decode; every other cache is rebuilt from the gray cover.
#define COVER_DIR "/sdcard/.kiikoread/coverdb"
static bool cover_file_path(char *path, size_t cap, uint64_t hash, const char *suffix) {
    const int n = snprintf(path, cap, COVER_DIR "/%02x/%016llx-%s", (unsigned)(hash >> 58),
                           (unsigned long long)hash, suffix);
    return n > 0 && (size_t)n < cap;
}
// 写入前建好根目录与分组目录。/ Create the root and group folders before a write.
static bool cover_dir_ready(const char *path) {
    char dir[160];
    const char *slash = strrchr(path, '/');
    const size_t n = slash ? (size_t)(slash - path) : 0;
    if (!n || n >= sizeof(dir)) return false;
    memcpy(dir, path, n); dir[n] = 0;
    return (!mkdir("/sdcard/.kiikoread", 0777) || errno == EEXIST) &&
           (!mkdir(COVER_DIR, 0777) || errno == EEXIST) && (!mkdir(dir, 0777) || errno == EEXIST);
}
// 分组目录未命中时按文件名查旧的平铺目录，再查更早的板级目录。/ On a group miss, try the flat folder, then the older board root.
static FILE *cover_legacy_open(const char *path) {
    const char *name = strrchr(path, '/');
    char legacy[160];
    if (!name) return NULL;
    FILE *file = NULL;
    if (snprintf(legacy, sizeof(legacy), "/sdcard/.kiikoread/covers/%s", name + 1) < (int)sizeof(legacy))
        file = fopen(legacy, "rb");
    if (!file &&
#if KIIKO_BOARD_METALIO47
        snprintf(legacy, sizeof(legacy), "/sdcard/.metalio_s31/covers/%s", name + 1) < (int)sizeof(legacy)
#else
        snprintf(legacy, sizeof(legacy), "/sdcard/.readpico/covers/%s", name + 1) < (int)sizeof(legacy)
#endif
    ) file = fopen(legacy, "rb");
    return file;
}
/* ---- 旧平铺目录迁移 / Flat folder migration ---- */
// 封面后台空闲时每次处理旧平铺目录里的一个文件：灰度封面和完整列表封面改名进分组目录（分组已有则删旧件），
// 其他缓存可由灰度封面很快重建，直接删除。TXT在线封面记录留给旧固件，读到时另存一份进分组目录。
// 目录只剩这些记录或已清空时返回0，本次开机不再处理。
// When the cover worker is idle, handle one file of the old flat folder per step: gray and full list
// covers are renamed into their group folder (or deleted when the group already has them), and every
// other cache, quickly rebuilt from the gray cover, is deleted. TXT online cover records stay for older
// firmware and are copied into the group folders when read. Returns 0 once only those records remain.
#define COVER_LEGACY_DIR "/sdcard/.kiikoread/covers"
static bool cover_legacy_kept(const char *name) {
    const size_t n = strlen(name);
    return !strncmp(name, "wr-", 3) && n > 7 && !strcmp(name + n - 4, ".bin");
}
static bool cover_legacy_movable(const char *name, uint64_t *hash) {
    if (strlen(name) < 17 || name[16] != '-') return false;
    uint64_t value = 0;
    for (int i = 0; i < 16; ++i) {
        const char c = name[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) return false;
        value = value << 4 | (uint64_t)digit;
    }
    *hash = value;
    return !strcmp(name + 17, "176x240.bin") || !strcmp(name + 17, "176x240-list.bin");
}
int book_cover_legacy_sweep_step(void) {
    DIR *dir = opendir(COVER_LEGACY_DIR);
    if (!dir) return 0;
    char name[96] = "";
    bool kept = false;
    for (struct dirent *entry; (entry = readdir(dir));) {
        if (entry->d_name[0] == '.') continue; // 只处理自己写的文件。/ Only files this firmware wrote.
        if (cover_legacy_kept(entry->d_name) || strlen(entry->d_name) >= sizeof(name)) { kept = true; continue; }
        // 分组已有文件时保留旧件供损坏回退，不让一件旧缓存阻塞其他迁移。
        // Retain the legacy copy when a target exists, for corruption fallback; keep scanning other entries.
        uint64_t existing_hash; char existing_path[160]; struct stat existing;
        if (cover_legacy_movable(entry->d_name, &existing_hash) &&
            cover_file_path(existing_path, sizeof(existing_path), existing_hash, entry->d_name + 17) &&
            !stat(existing_path, &existing)) { kept = true; continue; }
        strcpy(name, entry->d_name);
        break;
    }
    closedir(dir);
    if (!name[0]) {
        if (!kept) (void)rmdir(COVER_LEGACY_DIR);
        return 0;
    }
    char from[160], to[160];
    uint64_t hash;
    snprintf(from, sizeof(from), COVER_LEGACY_DIR "/%s", name);
    struct stat st;
    if (cover_legacy_movable(name, &hash)) {
        // 迁移失败时保留唯一原件；读卡/建目录/改名错误不能当作可删除缓存。
        // Preserve the sole source on I/O, mkdir or rename failure.
        if (!cover_file_path(to, sizeof(to), hash, name + 17)) return 0;
        if (!stat(to, &st) || errno != ENOENT || !cover_dir_ready(to)) return 0;
        return rename(from, to) == 0;
    }
    const bool moved = false;
    // 删不掉（只读卡等）就停下，免得反复处理同一个文件。/ Stop if a file cannot be removed (read-only card) instead of looping on it.
    if (!moved && unlink(from)) return 0;
    return 1;
}

static bool cover_cache_key(const char *source, const char *title, const char *author,
                            char *path, size_t cap, cover_cache_header_t *header) {
    struct stat st;
    if (stat(source, &st) || !S_ISREG(st.st_mode) || st.st_size < 0) return false;
    cover_cache_identity(source, title, author, st.st_size, st.st_mtime, book_auto_cover_font_key(), header);
    char suffix[16];
    snprintf(suffix, sizeof(suffix), "%ux%u.bin", BOOK_COVER_W, BOOK_COVER_H);
    return cover_file_path(path, cap, header->path_hash, suffix);
}

static metalio_cover_key_t ram_key(const cover_cache_header_t *key,uint64_t variant) {
    return (metalio_cover_key_t){.field={key->path_hash,key->text_hash,key->file_size,
        (uint64_t)key->modified,variant,key->template_version,key->schema,0}};
}
// 分组目录未生成时回退读旧目录，升级后第一次开机就能复用旧成品灰度图，不必逐本重新解码。
// Fall back to the old folders until the group copy exists, so the first boot after upgrading reuses
// finished gray covers instead of decoding every book.
static void cover_cache_write(const char *path, const cover_cache_header_t *header,
                              const uint8_t out[BOOK_COVER_W * BOOK_COVER_H]);
static uint64_t cover_epub_empty_author_hash(const char *source, const char *title, const char *author) {
    const char *ext = source ? strrchr(source, '.') : NULL;
    if (!ext || strcasecmp(ext, ".epub") || !author || !author[0]) return 0;
    return cover_hash(cover_hash(UINT64_C(14695981039346656037), title), "");
}
static bool cover_cache_read_alt(const char *path, const cover_cache_header_t *expected,
                                 uint64_t alt_text_hash, uint8_t out[BOOK_COVER_W * BOOK_COVER_H]) {
    FILE *file = fopen(path, "rb");
    const bool moved = !file;
    if (!file) file = cover_legacy_open(path);
    if (!file) return false;
    cover_cache_header_t found;
    bool ok = fread(&found, 1, sizeof(found), file) == sizeof(found) &&
              found.magic == expected->magic && found.schema == expected->schema &&
              found.template_version == expected->template_version &&
              found.width == expected->width && found.height == expected->height &&
              found.file_size == expected->file_size && found.modified == expected->modified &&
              found.path_hash == expected->path_hash &&
              (found.text_hash == expected->text_hash || (alt_text_hash && found.text_hash == alt_text_hash)) &&
              fread(out, 1, BOOK_COVER_W * BOOK_COVER_H, file) == BOOK_COVER_W * BOOK_COVER_H &&
              fgetc(file) == EOF;
    fclose(file);
    // 旧目录命中后写进分组目录，下次不再查旧目录。/ A legacy hit is copied into its group folder so later reads skip the old folders.
    if (ok && moved) cover_cache_write(path, expected, out);
    return ok;
}
static bool cover_cache_read(const char *path, const cover_cache_header_t *expected,
                             uint8_t out[BOOK_COVER_W * BOOK_COVER_H]) {
    return cover_cache_read_alt(path, expected, 0, out);
}

static void cover_cache_write(const char *path, const cover_cache_header_t *header,
                              const uint8_t out[BOOK_COVER_W * BOOK_COVER_H]) {
    if (!cover_dir_ready(path)) return;
    char temp[128];
    if (snprintf(temp, sizeof(temp), "%s.tmp", path) >= (int)sizeof(temp)) return;
    FILE *file = fopen(temp, "wb");
    if (!file) return;
    bool ok = fwrite(header, 1, sizeof(*header), file) == sizeof(*header) &&
              fwrite(out, 1, BOOK_COVER_W * BOOK_COVER_H, file) == BOOK_COVER_W * BOOK_COVER_H;
    if (fclose(file)) ok = false;
    if (ok) {
        remove(path);
        if (!rename(temp, path)) return;
    }
    remove(temp);
}

/* ---- 无封面标记 / No-artwork marker ---- */
// 书内确认没有封面图时落盘一个小标记，按原书路径、大小与修改时间失效；
// 之后开机或翻回该页不再打开压缩包解析目录。改进封面查找规则时递增版本以重新探测。
// Persist a small marker once a book is confirmed to carry no cover image, invalidated by the
// source path, size and mtime, so later boots and page visits skip reopening the archive.
// Bump the revision when cover discovery improves so every book is probed again.
#define NO_ART_MAGIC UINT32_C(0x5241414E)
#define NO_ART_REVISION 1u
typedef struct {
    uint32_t magic, revision;
    uint64_t path_hash, file_size;
    int64_t modified;
} no_art_marker_t;
static bool no_art_path(const cover_cache_header_t *key, char path[120]) {
    return cover_file_path(path, 120, key->path_hash, "noart.bin");
}
static bool no_art_known(const cover_cache_header_t *key) {
    char path[120];
    if (!no_art_path(key, path)) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    no_art_marker_t found;
    bool ok = fread(&found, 1, sizeof(found), file) == sizeof(found) && fgetc(file) == EOF &&
              found.magic == NO_ART_MAGIC && found.revision == NO_ART_REVISION &&
              found.path_hash == key->path_hash && found.file_size == key->file_size &&
              found.modified == key->modified;
    fclose(file);
    return ok;
}
static void no_art_remember(const cover_cache_header_t *key) {
    char path[120], temp[128];
    if (!no_art_path(key, path) || snprintf(temp, sizeof(temp), "%s.tmp", path) >= (int)sizeof(temp)) return;
    if (!cover_dir_ready(path)) return;
    const no_art_marker_t marker = {NO_ART_MAGIC, NO_ART_REVISION, key->path_hash, key->file_size, key->modified};
    FILE *file = fopen(temp, "wb");
    if (!file) return;
    bool ok = fwrite(&marker, 1, sizeof(marker), file) == sizeof(marker);
    if (fclose(file)) ok = false;
    // FAT 的 rename 不覆盖已有文件，先删除旧标记。/ FAT rename never replaces a file, so drop the old marker first.
    if (ok) {
        remove(path);
        if (!rename(temp, path)) return;
    }
    remove(temp);
}

/* ---- 解码内存 / Decode headroom ---- */
// 用户2026-11-23：200本书库实测，翻几页后内存封面缓存把空闲PSRAM压到解码保留线，之后每本封面预算都不足而失败。
// 可用预算不到1 MiB时，先按缺口让出最久未用的内存封面（可重建，TF缓存仍在）再计算。
// User 2026-11-23: on a 200-book shelf the RAM cover cache pressed free PSRAM down to the decode reserve
// after a few pages, so every later cover failed for lack of budget. Below 1 MiB, yield least-recently-used
// RAM covers (rebuildable; the TF cache remains) for the shortfall before computing the budget.
#define COVER_DECODE_ROOM (1024u * 1024u)
static size_t cover_decode_budget(size_t reserve) {
    size_t free_bytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t budget = free_bytes > reserve ? free_bytes - reserve : 0;
    if (budget >= COVER_DECODE_ROOM || !metalio_cover_cache_yield(COVER_DECODE_ROOM - budget)) return budget;
    free_bytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return free_bytes > reserve ? free_bytes - reserve : 0;
}

static bool book_cover_load_gray_impl(const char *path, const char *title, const char *author,
                          uint8_t out[BOOK_COVER_W * BOOK_COVER_H],
                          bool allow_decode, bool *pending, bool allow_auto, bool *auto_cache) {
    if (pending) *pending = false;
    if (!path || !*path || !out) return false;
    if (book_weread_cover_read(path, out, BOOK_COVER_W, BOOK_COVER_H)) return true;
    char canonical_title[256];
    if (book_title_from_path(path, canonical_title, sizeof(canonical_title))) title = canonical_title;
    else if (!title || !*title) return false;
    char cache_path[120];
    cover_cache_header_t key;
    bool cacheable = cover_cache_key(path, title, author, cache_path, sizeof(cache_path), &key);
    if (!cacheable) return false;
    const metalio_cover_key_t ram=ram_key(&key,0);
    metalio_cover_meta_t meta={BOOK_COVER_W,BOOK_COVER_H,false};
    if(metalio_cover_cache_get(&ram,out,BOOK_COVER_W*BOOK_COVER_H,NULL)) return true;
    const uint64_t alt_text_hash = cover_epub_empty_author_hash(path, title, author);
    if (cover_cache_read_alt(cache_path, &key, alt_text_hash, out)) {
        metalio_cover_cache_put(&ram,out,BOOK_COVER_W*BOOK_COVER_H,meta); return true;
    }
    if (!allow_decode) { if (pending) *pending = true; return false; }

    bool good = false;
    bool auto_used = false;
    bool cache_result = true;
    const char *ext = strrchr(path, '.');
    const bool is_epub = ext && !strcasecmp(ext, ".epub");
    const bool is_fb2 = ext && !strcasecmp(ext, ".fb2");
    const bool is_mobi = ext && (!strcasecmp(ext, ".mobi") || !strcasecmp(ext, ".azw3"));
    if (is_epub || is_fb2 || is_mobi) {
        uint8_t *data = NULL;
        size_t size = 0;
        bool png = false;
        size_t budget=cover_decode_budget(2u*1024u*1024u);
        esp_err_t err = ESP_ERR_NOT_FOUND;
        if (!no_art_known(&key)) {
            err = !budget ? ESP_ERR_NO_MEM
                : is_epub ? book_epub_cover_bounded(path,&data,&size,&png,budget)
                : is_fb2  ? book_fb2_cover_bounded(path,&data,&size,&png,budget)
                          : book_mobi_cover_bounded(path,&data,&size,&png,budget);
            if (err == ESP_ERR_NOT_FOUND) no_art_remember(&key);
        }
        if (err == ESP_OK) good = book_cover_thumbnail(data, size, png, out);
#ifdef ESP_PLATFORM
        else ESP_LOGW("cover", "epub cover fail %s err=%d", path, (int)err);
#endif
        if (err == ESP_OK && !good) {
            cache_result = false;
#ifdef ESP_PLATFORM
            uint8_t log_sof = 0; unsigned log_fw = 0, log_fh = 0;
            (void)book_jpeg_frame(data, size, &log_sof, &log_fw, &log_fh);
            ESP_LOGW("cover", "cover decode fail %s size=%u png=%d sig=%02x%02x%02x%02x sof=%02x fw=%u fh=%u",
                     path, (unsigned)size, (int)png,
                     size > 3 ? data[0] : 0, size > 3 ? data[1] : 0,
                     size > 3 ? data[2] : 0, size > 3 ? data[3] : 0,
                     (unsigned)log_sof, log_fw, log_fh);
#endif
        }
        free(data);
        if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) cache_result = false;
    }
    if (!good && !allow_auto) { if(pending)*pending=true;if(auto_cache)*auto_cache=cache_result;return false; }
#if KIIKO_BOARD_METALIO47
    if (!good) { good = book_auto_cover_render(title, author, BOOK_COVER_W, BOOK_COVER_H, out); auto_used = good; }
#else
    if (!good) { good = book_auto_cover_render_for_path(path, title, BOOK_COVER_W, BOOK_COVER_H, out); auto_used = good; }
#endif
#ifdef ESP_PLATFORM
    if (auto_used) ESP_LOGW("cover", "auto cover %s", path);
#endif
    // 真实封面独立落盘；生成的 TXT 成品由作业队列按字体缓存于内存。
    // Persist real covers here; the cover queue caches generated TXT rasters in RAM per face.
    if (good && cache_result && !auto_used) {
        cover_cache_write(cache_path, &key, out);
        metalio_cover_cache_put(&ram,out,BOOK_COVER_W*BOOK_COVER_H,meta);
    }
    return good;
}

// 与网格缓存分离，不能把已经裁剪的封面当作完整原图。
// Separate from grid thumbnails: a cropped cache cannot represent the complete source.

// 后台缓存以TF等待为主，按体积优化以保留Pico原4MiB应用分区。
// Background cache work is IO-bound; size optimization preserves Pico's original 4MiB app slots.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static uint64_t fast_cover_checksum(const uint8_t *data,size_t size);
static bool list_cache_path(char *path,size_t cap,unsigned width,unsigned height) {
    char *suffix=strrchr(path,'.');if(!suffix)return false;
    size_t left=cap-(size_t)(suffix-path);
    int n=width==BOOK_COVER_W&&height==BOOK_COVER_H?snprintf(suffix,left,"-list.bin"):
        snprintf(suffix,left,"-s%ux%u.bin",width,height);
    return n>0&&(size_t)n<left;
}
static void list_cache_commit(const char *temp,const char *path,bool ok) {
    if(ok){int result=rename(temp,path);if(result&&errno==EEXIST&&!remove(path))result=rename(temp,path);ok=result==0;}
    if(!ok)(void)remove(temp);
}
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
// 半字节灰阶在原缓冲内打包和展开。/ Pack and expand 4-bit gray in the same buffer.
static void pico_thumb_unpack(uint8_t *pixels, size_t count) {
    for (size_t i = count; i-- > 0;) {
        const unsigned pair = pixels[i / 2];
        pixels[i] = (uint8_t)((i & 1 ? pair & 15 : pair >> 4) * 17);
    }
}
static void pico_thumb_write(const char *path, const cover_cache_header_t *key, uint8_t *pixels) {
    char tmp[136];
    if (!cover_dir_ready(path) ||
        snprintf(tmp, sizeof(tmp), "%s.%08x.tmp", path, (unsigned)esp_timer_get_time()) >= (int)sizeof(tmp)) return;
    FILE *file = fopen(tmp, "wb");
    if (!file) return;
    const size_t count = (size_t)key->width * key->height;
    const size_t bytes = (count + 1) / 2;
    for (size_t i = 0; i < count; i += 2)
        pixels[i / 2] = (pixels[i] & 0xf0) | (i + 1 < count ? pixels[i + 1] >> 4 : 0);
    const uint64_t sum = fast_cover_checksum(pixels, bytes);
    bool saved = fwrite(key, 1, sizeof(*key), file) == sizeof(*key) &&
        fwrite(pixels, 1, bytes, file) == bytes && fwrite(&sum, sizeof(sum), 1, file) == 1;
    if (fclose(file)) saved = false;
    list_cache_commit(tmp, path, saved);
    pico_thumb_unpack(pixels, count);
}
#endif

static bool book_cover_load_list_gray_sized_impl(const char *path, const char *title, const char *author,
                               uint8_t out[BOOK_COVER_W * BOOK_COVER_H], bool allow_decode,
                               bool *pending, unsigned *width, unsigned *height, bool allow_auto, bool *auto_cache,unsigned limit_w,unsigned limit_h, bool *grid_hit) {
    if (pending) *pending = false;
    if (!path || !out || !width || !height || !limit_w || !limit_h || limit_w>BOOK_COVER_W || limit_h>BOOK_COVER_H) return false;
    const bool compact=limit_w!=BOOK_COVER_W||limit_h!=BOOK_COVER_H;
    *width=limit_w;*height=limit_h;
    if (book_weread_cover_read(path, out, limit_w, limit_h)) return true;
    char canonical[256], cache_path[120];
    if (book_title_from_path(path, canonical, sizeof(canonical))) title = canonical;
    if (!title || !*title) return false;
    cover_cache_header_t key;
    if (!cover_cache_key(path, title, author, cache_path, sizeof(cache_path), &key)) return false;
    metalio_cover_key_t ram=ram_key(&key,1);if(compact)ram.field[7]=((uint64_t)limit_w<<32)|limit_h;
    metalio_cover_meta_t meta;
    if(metalio_cover_cache_get(&ram,out,(size_t)limit_w*limit_h,&meta)) {
        *width=meta.width; *height=meta.height; return true;
    }
    char grid_path[120];
    if (grid_hit) strcpy(grid_path, cache_path);
    if(!list_cache_path(cache_path,sizeof(cache_path),limit_w,limit_h))return false;
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
    char packed_path[120];
    const bool packable = !compact;
    if (packable) {
        strcpy(packed_path, cache_path);
        strcpy(strrchr(packed_path, '.'), ".p4");
    }
    bool packed = packable;
retry_pico_thumb:
    ;
    FILE *file = fopen(packed ? packed_path : cache_path, "rb");
    if (packed && !file) { packed = false; goto retry_pico_thumb; }
#else
    FILE *file = fopen(cache_path, "rb");
#endif
    // 旧目录只回退完整列表封面；小图可从灰度封面快速重建。/ Only full list covers fall back to old folders; thumbnails rebuild quickly.
    if (!file && !compact) file = cover_legacy_open(cache_path);
    const uint64_t alt_text_hash = cover_epub_empty_author_hash(path, title, author);
    if (file) {
        cover_cache_header_t found;
        bool good = fread(&found, 1, sizeof(found), file) == sizeof(found) &&
            found.magic == key.magic && found.schema == key.schema &&
            found.template_version == key.template_version && found.file_size == key.file_size &&
            found.modified == key.modified && found.path_hash == key.path_hash &&
            (found.text_hash == key.text_hash || (alt_text_hash && found.text_hash == alt_text_hash)) &&
            found.width && found.height && found.width <= limit_w && found.height <= limit_h &&
            (!compact||(found.width==limit_w&&found.height==limit_h));
        size_t bytes = good ? (size_t)found.width * found.height : 0;
        size_t payload = bytes;
        bool checksummed = compact;
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
        if (packed) { payload = (bytes + 1) / 2; checksummed = true; }
#endif
        if(good)good=fread(out,1,payload,file)==payload;
        if(good&&checksummed){uint64_t checksum;good=fread(&checksum,sizeof(checksum),1,file)==1&&checksum==fast_cover_checksum(out,payload);}
        if(good)good=fgetc(file)==EOF&&!ferror(file);
        fclose(file);
        if (good) {
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
            if (packed) pico_thumb_unpack(out, bytes);
            else if (packable && allow_decode) pico_thumb_write(packed_path, &found, out);
#endif
            *width = found.width; *height = found.height;
            metalio_cover_cache_put(&ram,out,bytes,(metalio_cover_meta_t){*width,*height,false});
            return true;
        }
    }
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
    if (packed) { packed = false; goto retry_pico_thumb; }
#endif
    // 旧网格已经裁剪，只供书架封面复用，不能写成首页用的完整比例封面。
    // A pre-cropped grid raster can serve the shelf, but must not replace uncropped Home artwork.
    if (grid_hit && cover_cache_read_alt(grid_path, &key, alt_text_hash, out)) {
        *grid_hit = true;
        *width = BOOK_COVER_W;
        *height = BOOK_COVER_H;
        return true;
    }

    if (!allow_decode && allow_auto) { if (pending) *pending = true; return false; }
    bool good = false, cacheable = true, auto_used = false;
    if(compact&&heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)>=BOOK_COVER_W*BOOK_COVER_H+1536u*1024u){
        uint8_t *legacy=heap_caps_malloc(BOOK_COVER_W*BOOK_COVER_H,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        unsigned lw=0,lh=0;bool pending=false;
        bool have=legacy&&book_cover_load_list_gray_sized_impl(path,title,author,legacy,false,&pending,&lw,&lh,false,NULL,BOOK_COVER_W,BOOK_COVER_H,NULL);
        // 用户2026-11-24：200本书实测，列表小图缺缓存时每本从EPUB重解约0.7秒。网格灰阶缓存同为居中铺满裁剪，
        // 宽高比（0.733）与列表格（0.729）几乎相同，直接缩出小图；只读不收录，不让42KB网格图挤掉列表小图。
        // User 2026-11-24: on a 200-book shelf each missing list thumbnail re-decoded its EPUB in about 0.7 s.
        // The grid gray cache is also a centred aspect fill with nearly the same ratio (0.733 vs 0.729), so
        // scale the thumbnail from it; read without admission so a 42 KB grid raster never evicts list thumbnails.
        if(legacy&&!have){
            char grid_path[120];cover_cache_header_t grid_key;metalio_cover_key_t grid_ram;
            if(cover_cache_key(path,title,author,grid_path,sizeof(grid_path),&grid_key)){
                grid_ram=ram_key(&grid_key,0);
                have=metalio_cover_cache_get(&grid_ram,legacy,BOOK_COVER_W*BOOK_COVER_H,NULL)||
                     cover_cache_read_alt(grid_path,&grid_key,alt_text_hash,legacy);
                if(have){lw=BOOK_COVER_W;lh=BOOK_COVER_H;}
            }
        }
        if(have){
            // 按源像素窗口取平均缩小，避免约3.4倍最近邻缩小带来的锯齿和细线丢失。
            // Box-average each source window so the ~3.4x reduction does not alias or drop thin lines.
            book_crop_t crop=book_cover_crop(lw,lh,limit_w,limit_h);
            for(unsigned y=0;y<limit_h;++y){
                unsigned y0=crop.y+(uint64_t)y*crop.height/limit_h,y1=crop.y+(uint64_t)(y+1)*crop.height/limit_h;
                if(y1<=y0)y1=y0+1;
                for(unsigned x=0;x<limit_w;++x){
                    unsigned x0=crop.x+(uint64_t)x*crop.width/limit_w,x1=crop.x+(uint64_t)(x+1)*crop.width/limit_w;
                    if(x1<=x0)x1=x0+1;
                    unsigned sum=0;
                    for(unsigned sy=y0;sy<y1;++sy)for(unsigned sx=x0;sx<x1;++sx)sum+=legacy[(size_t)sy*lw+sx];
                    out[(size_t)y*limit_w+x]=(uint8_t)((sum+(y1-y0)*(x1-x0)/2)/((y1-y0)*(x1-x0)));
                }
            }
            good=true;
        }
        free(legacy);
    }
    const char *ext = strrchr(path, '.');
    if (!good && !allow_decode) { if (pending) *pending = true; return false; }
    const bool list_epub = ext && !strcasecmp(ext, ".epub");
    const bool list_fb2 = ext && !strcasecmp(ext, ".fb2");
    const bool list_mobi = ext && (!strcasecmp(ext, ".mobi") || !strcasecmp(ext, ".azw3"));
    if (!good && (list_epub || list_fb2 || list_mobi)) {
        uint8_t *data = NULL; size_t size = 0; bool png = false;
        size_t budget = cover_decode_budget(1536u*1024u);
        if (budget > 4u*1024u*1024u) budget = 4u*1024u*1024u;
        esp_err_t error = ESP_ERR_NOT_FOUND;
        if (!no_art_known(&key)) {
            error = !budget ? ESP_ERR_NO_MEM
                  : list_epub ? book_epub_cover_bounded(path, &data, &size, &png, budget)
                  : list_fb2  ? book_fb2_cover_bounded(path, &data, &size, &png, budget)
                              : book_mobi_cover_bounded(path, &data, &size, &png, budget);
            if (error == ESP_ERR_NOT_FOUND) no_art_remember(&key);
        }
#ifdef ESP_PLATFORM
        if (error != ESP_OK) ESP_LOGW("cover", "epub cover fail(list) %s err=%d", path, (int)error);
#endif
        unsigned sw = 0, sh = 0;
        if (error == ESP_OK && book_image_dimensions(data, size, png, &sw, &sh) && sw && sh) {
            if(compact){*width=limit_w;*height=limit_h;}
            else if ((uint64_t)sw*BOOK_COVER_H > (uint64_t)sh*BOOK_COVER_W) {
                *width = BOOK_COVER_W; *height = ((uint64_t)sh*BOOK_COVER_W + sw/2)/sw;
            } else { *height = BOOK_COVER_H; *width = ((uint64_t)sw*BOOK_COVER_H + sh/2)/sh; }
            if (!*width) *width = 1;
            if (!*height) *height = 1;
            good = book_image_grayscale(data, size, png, *width, *height, out);
        }
        free(data);
        if ((error != ESP_OK && error != ESP_ERR_NOT_FOUND) || (error == ESP_OK && !good)) cacheable = false;
    }
    if (!good && !allow_auto) { if(pending)*pending=true;if(auto_cache)*auto_cache=cacheable;return false; }
    if (!good) {
        *width=limit_w;*height=limit_h;
#if KIIKO_BOARD_METALIO47
        good = book_auto_cover_render(title, author, *width, *height, out);
#else
        good = book_auto_cover_render_for_path(path, title, *width, *height, out);
#endif
        auto_used = good;
#ifdef ESP_PLATFORM
        if (auto_used) ESP_LOGW("cover", "auto cover(list) %s", path);
#endif
    }
    // 默认封面不写盘，避免把“解码失败”固化成真封面缓存。
    // Never persist a default cover, so a transient decode failure cannot become the real cache.
    if (good && cacheable && !auto_used) {
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
        if (packable && allow_decode) {
            key.width = *width;
            key.height = *height;
            pico_thumb_write(packed_path, &key, out);
            metalio_cover_cache_put(&ram,out,(size_t)*width * *height,(metalio_cover_meta_t){*width,*height,false});
            return true;
        }
#endif
        metalio_cover_cache_put(&ram,out,(size_t)*width * *height,(metalio_cover_meta_t){*width,*height,false});
        // 有效尺寸和像素一起原子落盘；最多一张小图，无整页解码工作区。
        // Persist dimensions and pixels atomically; one small image, never a whole-page decode workspace.
        key.width = *width; key.height = *height;
        char temp[128];
        if (allow_decode && cover_dir_ready(cache_path) &&
            snprintf(temp,sizeof(temp),"%s.tmp",cache_path)<(int)sizeof(temp)) {
            file = fopen(temp,"wb");
            if (file) {
                size_t bytes = (size_t)*width * *height;
                bool saved = fwrite(&key,1,sizeof(key),file)==sizeof(key) && fwrite(out,1,bytes,file)==bytes;
                if(saved&&compact){uint64_t checksum=fast_cover_checksum(out,bytes);saved=fwrite(&checksum,sizeof(checksum),1,file)==1;}
                if (fclose(file)) saved = false;
                list_cache_commit(temp,cache_path,saved);
            }
        }
    }
    return good;
}
static bool book_cover_load_list_gray_impl(const char *path,const char *title,const char *author,
        uint8_t *out,bool decode,bool *pending,unsigned *width,unsigned *height,bool allow_auto,bool *auto_cache) {
    return book_cover_load_list_gray_sized_impl(path,title,author,out,decode,pending,width,height,allow_auto,auto_cache,BOOK_COVER_W,BOOK_COVER_H,NULL);
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

#if KIIKO_BOARD_METALIO47


// 快刷缩略图的键包含尺寸、对比度与点阵相位。/ Fast raster keys include size, contrast and dither phase.
static bool fast_ram_key(const char *path,const char *title,const char *author,unsigned style,
                          unsigned width,unsigned height,unsigned contrast,unsigned phase,metalio_cover_key_t *out) {
    char canonical[256],disk[120]; cover_cache_header_t key;
    if(book_title_from_path(path,canonical,sizeof(canonical))) title=canonical;
    if(!title || !*title || !cover_cache_key(path,title,author,disk,sizeof(disk),&key)) return false;
    *out=ram_key(&key,2);
    out->field[6]=((uint64_t)style<<32)|((uint64_t)width<<16)|height;
    out->field[7]=((uint64_t)contrast<<32)|phase;
    return true;
}
bool book_cover_fast_cache_get(const char *path,const char *title,const char *author,unsigned style,
                               unsigned width,unsigned height,unsigned contrast,unsigned phase,
                               uint8_t *bits,size_t bytes,bool *white_edge) {
    metalio_cover_key_t key; metalio_cover_meta_t meta;
    if(!fast_ram_key(path,title,author,style,width,height,contrast,phase,&key) ||
       !metalio_cover_cache_get(&key,bits,bytes,&meta)) return false;
    *white_edge=meta.white_edge; return true;
}
void book_cover_fast_cache_put(const char *path,const char *title,const char *author,unsigned style,
                               unsigned width,unsigned height,unsigned contrast,unsigned phase,
                               const uint8_t *bits,size_t bytes,bool white_edge) {
    metalio_cover_key_t key;
    if(fast_ram_key(path,title,author,style,width,height,contrast,phase,&key))
        metalio_cover_cache_put(&key,bits,bytes,(metalio_cover_meta_t){width,height,white_edge});
}
bool book_cover_prefetch_cached(const char *path,const char *title,const char *author,bool list) {
    uint8_t *scratch=heap_caps_malloc(BOOK_COVER_W*BOOK_COVER_H,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!scratch) return false;
    bool pending=false; unsigned w,h;
    // 只读已生成封面；不在前台空闲轮询里解包大EPUB。/ Idle prefetch never decompresses cold EPUBs.
    bool ok=list?book_cover_load_list_gray(path,title,author,scratch,false,&pending,&w,&h):
                 book_cover_load_gray(path,title,author,scratch,false,&pending);
    free(scratch); return ok;
}
#endif

/* ---- 已处理的黑白点阵落卡 / Persistent finished monochrome raster ---- */
// 更改封面点阵算法时递增此版本；首页与书架各保留一个快刷结果，不按相位累积文件。
// Bump for changes to dithering; retain one Home and one shelf raster per book, not one per phase.
#define FAST_COVER_REVISION 3u
typedef struct {
    cover_cache_header_t source;
    uint32_t revision, width, height, stride, contrast, phase, white_edge;
    uint64_t checksum;
} fast_cover_header_t;
static uint64_t fast_cover_checksum(const uint8_t *data, size_t size) {
    uint64_t hash = UINT64_C(14695981039346656037);
    while (size--) hash = (hash ^ *data++) * UINT64_C(1099511628211);
    return hash;
}
static bool fast_cover_key(const char *source, const char *title, const char *author,
                            book_fast_cover_key_t key, char path[120], fast_cover_header_t *header) {
    const bool home = key.width == 172 && key.height == 250;
    if (!source || !*source || !key.width || key.width > 176 || !key.height ||
        (key.height > 240 && !home) ||
        key.stride < (key.width+7)/8 || key.stride > 22 || key.phase > 15 || key.contrast > 200) return false;
    char canonical[256];
    if (book_title_from_path(source, canonical, sizeof(canonical))) title = canonical;
    if (!title || !*title) return false;
    memset(header, 0, sizeof(*header));
    if (!cover_cache_key(source, title, author, path, 120, &header->source)) return false;
    if (!cover_file_path(path, 120, header->source.path_hash, home ? "home-fast.bin" : "fast.bin")) return false;
    header->revision = FAST_COVER_REVISION; header->width = key.width; header->height = key.height;
    header->stride = key.stride; header->contrast = key.contrast; header->phase = key.phase;
    return true;
}
static metalio_cover_key_t finished_fast_ram_key(const fast_cover_header_t *header) {
    metalio_cover_key_t key = ram_key(&header->source, 3);
    key.field[6] = ((uint64_t)header->revision << 48) | ((uint64_t)header->stride << 32) |
        ((uint64_t)header->width << 16) | header->height;
    key.field[7] = ((uint64_t)header->contrast << 32) | header->phase;
    return key;
}
static cover_cache_header_t shelf_cover_identity(const char *source, const char *title,
        const char *author, uint64_t size, int64_t modified) {
    char canonical[256];
    if (book_title_from_path(source, canonical, sizeof(canonical))) title = canonical;
    cover_cache_header_t header;
    cover_cache_identity(source, title, author, size, modified, 0, &header);
    return header;
}
bool book_cover_shelf_no_artwork(const char *source, const char *title, const char *author,
        uint64_t size, int64_t modified, bool remember) {
    cover_cache_header_t header = shelf_cover_identity(source, title, author, size, modified);
    metalio_cover_key_t key = ram_key(&header, 5);
    uint8_t marker = 1;
    return remember ? metalio_cover_cache_put(&key, &marker, sizeof(marker), (metalio_cover_meta_t){0})
                    : metalio_cover_cache_get(&key, &marker, sizeof(marker), NULL);
}
static metalio_cover_key_t shelf_cover_raster_key(const char *source, const char *title,
        const char *author, uint64_t size, int64_t modified, uint64_t font_key, bool list, bool fast,
        book_fast_cover_key_t raster) {
    char canonical[256];
    if (book_title_from_path(source, canonical, sizeof(canonical))) title = canonical;
    cover_cache_header_t header;
    cover_cache_identity(source, title, author, size, modified, font_key, &header);
    if (fast) {
        fast_cover_header_t packed = {
            .source = header, .revision = FAST_COVER_REVISION, .width = raster.width,
            .height = raster.height, .stride = raster.stride, .contrast = raster.contrast,
            .phase = raster.phase,
        };
        return finished_fast_ram_key(&packed);
    }
    metalio_cover_key_t key = ram_key(&header, list ? 1 : 0);
    if (list) key.field[7] = ((uint64_t)raster.width << 32) | raster.height;
    return key;
}

bool book_cover_shelf_ram_read(const char *source, const char *title, const char *author,
        uint64_t size, int64_t modified, bool list, bool fast, book_fast_cover_key_t raster,
        void *out, size_t capacity, metalio_cover_meta_t *meta) {
    metalio_cover_key_t key = shelf_cover_raster_key(source, title, author, size, modified, book_auto_cover_font_key(), list, fast, raster);
    return metalio_cover_cache_get(&key, out, capacity, meta);
}

void book_cover_shelf_ram_store(const char *source, const char *title, const char *author,
        uint64_t size, int64_t modified, uint64_t font_key, bool list, bool fast, book_fast_cover_key_t raster,
        const uint8_t *pixels, bool white_edge) {
    metalio_cover_key_t key = shelf_cover_raster_key(source, title, author, size, modified, font_key, list, fast, raster);
    const size_t bytes = (size_t)(fast ? raster.stride : raster.width) * raster.height;
    (void)metalio_cover_cache_put(&key, pixels, bytes,
        (metalio_cover_meta_t){raster.width, raster.height, white_edge});
}
#if KIIKO_BOARD_METALIO47
bool book_cover_peek_gray(const char *source,const char *title,const char *author,bool list,
                         uint8_t *out,unsigned *width,unsigned *height) {
    if(!source||!title||!out||!width||!height)return false;
    char canonical[256],disk[120];cover_cache_header_t header;
    if(book_title_from_path(source,canonical,sizeof(canonical)))title=canonical;
    if(!cover_cache_key(source,title,author,disk,sizeof(disk),&header))return false;
    metalio_cover_key_t key=ram_key(&header,list?1:0);metalio_cover_meta_t meta;
    if(!metalio_cover_cache_get(&key,out,BOOK_COVER_W*BOOK_COVER_H,&meta))return false;
    *width=meta.width;*height=meta.height;return true;
}
bool book_cover_fast_cache_peek(const char *source,const char *title,const char *author,
                               book_fast_cover_key_t key,uint8_t *out,bool *white_edge) {
    char path[120];fast_cover_header_t header;metalio_cover_meta_t meta;
    if(!out||!white_edge||!fast_cover_key(source,title,author,key,path,&header))return false;
    metalio_cover_key_t ram=finished_fast_ram_key(&header);
    if(!metalio_cover_cache_get(&ram,out,(size_t)key.stride*key.height,&meta))return false;
    *white_edge=meta.white_edge;return true;
}
bool book_cover_prefetch_fast_cached(const char *source,const char *title,const char *author,
                                    book_fast_cover_key_t key) {
    if(!key.stride||!key.height||key.height>BOOK_COVER_H||key.stride>BOOK_COVER_W)return false;
    uint8_t *pixels=heap_caps_malloc((size_t)key.stride*key.height,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!pixels)return false;
    bool edge=false,ok=book_cover_fast_cache_read(source,title,author,key,pixels,&edge);
    free(pixels);return ok;
}
#else
#endif
bool book_cover_fast_cache_read(const char *source, const char *title, const char *author,
                                book_fast_cover_key_t key, uint8_t *out, bool *white_edge) {
    char path[120]; fast_cover_header_t expected, found;
    if (!out || !white_edge || !fast_cover_key(source, title, author, key, path, &expected)) return false;
    const size_t bytes = (size_t)key.stride * key.height;
    metalio_cover_key_t ram = finished_fast_ram_key(&expected);
    metalio_cover_meta_t meta;
    if (metalio_cover_cache_get(&ram, out, bytes, &meta)) { *white_edge = meta.white_edge; return true; }
    // 快刷点阵不回退旧目录：从灰度封面重建只要几十毫秒，比在旧目录里查不到便宜。
    // Fast rasters skip old folders: rebuilding from the gray cover costs tens of ms, less than a miss there.
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fread(&found, 1, sizeof(found), file) == sizeof(found) &&
        found.source.magic == expected.source.magic && found.source.schema == expected.source.schema &&
        found.source.template_version == expected.source.template_version &&
        found.source.file_size == expected.source.file_size && found.source.modified == expected.source.modified &&
        found.source.path_hash == expected.source.path_hash && found.source.text_hash == expected.source.text_hash &&
        found.revision == expected.revision && found.width == key.width && found.height == key.height &&
        found.stride == key.stride && found.contrast == key.contrast && found.phase == key.phase &&
        found.white_edge <= 1 && fread(out, 1, bytes, file) == bytes && fgetc(file) == EOF &&
        fast_cover_checksum(out, bytes) == found.checksum;
    fclose(file);
    if (ok) {
        *white_edge = found.white_edge != 0;
        (void)metalio_cover_cache_put(&ram, out, bytes,
            (metalio_cover_meta_t){key.width, key.height, *white_edge});
    }
    return ok;
}
static void fast_cache_write(const char *source,const char *title,const char *author,
                             book_fast_cover_key_t key,const uint8_t *out,bool white_edge,int64_t size,int64_t modified) {
    char path[120], temp[128]; fast_cover_header_t header;
    if (!out || !fast_cover_key(source, title, author, key, path, &header)) return;
    if(size>=0&&(header.source.file_size!=(uint64_t)size||header.source.modified!=modified))return;
    metalio_cover_key_t ram = finished_fast_ram_key(&header);
    (void)metalio_cover_cache_put(&ram, out, (size_t)key.stride * key.height,
        (metalio_cover_meta_t){key.width, key.height, white_edge});
    if (!cover_dir_ready(path)) return;
    if (snprintf(temp, sizeof(temp), "%s.tmp", path) >= (int)sizeof(temp)) return;
    header.white_edge = white_edge;
    const size_t bytes = (size_t)key.stride * key.height;
    header.checksum = fast_cover_checksum(out, bytes);
    FILE *file = fopen(temp, "wb"); if (!file) return;
    bool ok = fwrite(&header, 1, sizeof(header), file) == sizeof(header) && fwrite(out, 1, bytes, file) == bytes;
    if (fclose(file)) ok = false;
    // FAT 的 rename 遇到已有文件直接失败；格子换了抖动相位后旧点阵必须能被替换。
    // FAT rename fails on an existing name; a cell with a new dither phase must replace the old raster.
    if (ok) {
        int result = rename(temp, path);
        if (result && errno == EEXIST && !remove(path)) result = rename(temp, path);
        if (!result) return;
    }
    (void)remove(temp);
}

static bool file_frame(FILE *file, bool png, uint8_t *sof, unsigned *width, unsigned *height) {
    if (fseek(file, 0, SEEK_SET)) return false;
    if (png) {
        uint8_t header[24];
        return fread(header, 1, sizeof(header), file) == sizeof(header) && book_image_dimensions(header, sizeof(header), true, width, height);
    }
    if (fgetc(file) != 0xff || fgetc(file) != 0xd8) return false;
    for (unsigned segment = 0; segment < 4096; ++segment) {
        int first = fgetc(file);
        if (first == EOF) return false;
        if (first != 0xff) continue;
        int marker;
        do { marker = fgetc(file); } while (marker == 0xff);
        if (marker == EOF || marker == 0xda || marker == 0xd9) return false;
        if (marker == 0x01 || (marker >= 0xd0 && marker <= 0xd8)) continue;
        int high = fgetc(file), low = fgetc(file);
        if (high < 0 || low < 0) return false;
        unsigned length = (unsigned)high * 256 + (unsigned)low;
        if (length < 2) return false;
        if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc) {
            uint8_t frame[5];
            if (length < 7 || fread(frame, 1, sizeof(frame), file) != sizeof(frame)) return false;
            *height = (unsigned)frame[1] * 256 + frame[2];
            *width = (unsigned)frame[3] * 256 + frame[4];
            if (sof) *sof = (uint8_t)marker;
            return *width && *height && *width <= 8192 && *height <= 8192 && frame[0] == 8;
        }
        if (fseek(file, (long)length - 2, SEEK_CUR)) return false;
    }
    return false;
}
bool book_image_file_dimensions(const char *path, bool png, unsigned *width, unsigned *height) {
    if (!path || !width || !height) return false;
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    *width = *height = 0;
    // WebP 的尺寸在文件头 32 字节内，先按签名认，避免把整本图片读进来。
    // WebP sizes live in the first 32 bytes; recognise the signature before reading the whole file.
    uint8_t head[64];
    const size_t got = fread(head, 1, sizeof(head), file);
    bool ok = false;
    if (book_webp_is(head, got)) {
        unsigned w = 0, h = 0;
        ok = book_webp_frame(head, got, &w, &h) && w > 0 && h > 0 && w <= 8192 && h <= 8192;
        if (ok) { *width = w; *height = h; }
    } else if (!fseek(file, 0, SEEK_SET)) {
        ok = file_frame(file, png, NULL, width, height);
    }
    fclose(file);
    return ok;
}
typedef struct {
    uint8_t *out;
    unsigned width, height, source_w, source_h;
    size_t pixels;
    unsigned blocks;
    FILE *file;
} jpeg_file_plane_t;
static int jpeg_file_collect(JPEGDRAW *draw) {
    jpeg_file_plane_t *plane = draw->pUser;
    if (!plane || !draw->pPixels || draw->iBpp != 8 || draw->iWidth <= 0 || draw->iHeight <= 0 || draw->x < 0 || draw->y < 0) return 0;
    book_crop_t crop = book_cover_crop(plane->source_w, plane->source_h, plane->width, plane->height);
    const uint8_t *block = (const uint8_t *)draw->pPixels;
    // 只绘制映射到当前 MCU 的目标采样点；输出最多一屏，不创建源图平面。
    // Sample only destination pixels mapped into this MCU, without a source-sized plane.
    decode_yield(++plane->blocks);
    unsigned y0 = (unsigned)draw->y > crop.y ? ((uint64_t)(draw->y - crop.y) * plane->height + crop.height - 1) / crop.height : 0;
    unsigned y1 = (unsigned)(draw->y + draw->iHeight) > crop.y ? ((uint64_t)(draw->y + draw->iHeight - crop.y) * plane->height + crop.height - 1) / crop.height : 0;
    unsigned x0 = (unsigned)draw->x > crop.x ? ((uint64_t)(draw->x - crop.x) * plane->width + crop.width - 1) / crop.width : 0;
    unsigned x1 = (unsigned)(draw->x + draw->iWidthUsed) > crop.x ? ((uint64_t)(draw->x + draw->iWidthUsed - crop.x) * plane->width + crop.width - 1) / crop.width : 0;
    if (y1 > plane->height) y1 = plane->height;
    if (x1 > plane->width) x1 = plane->width;
    for (unsigned y = y0; y < y1; ++y) {
        unsigned sy = crop.y + (uint64_t)y * crop.height / plane->height;
        if (sy < (unsigned)draw->y || sy >= (unsigned)(draw->y + draw->iHeight)) continue;
        for (unsigned x = x0; x < x1; ++x) {
            unsigned sx = crop.x + (uint64_t)x * crop.width / plane->width;
            if (sx < (unsigned)draw->x || sx >= (unsigned)(draw->x + draw->iWidthUsed)) continue;
            plane->out[(size_t)y * plane->width + x] = block[(size_t)(sy - draw->y) * draw->iWidth + sx - draw->x];
            ++plane->pixels;
        }
    }
    return 1;
}
static stream_jpeg_size_t jpeg_stream_read(JDEC *decoder, uint8_t *bytes, stream_jpeg_size_t count) {
    jpeg_file_plane_t *plane = decoder->device;
    if (!plane || !plane->file) return 0;
    if (!bytes) return fseek(plane->file, (long)count, SEEK_CUR) == 0 ? count : 0;
    return (stream_jpeg_size_t)fread(bytes, 1, count, plane->file);
}
static stream_jpeg_result_t jpeg_stream_collect(JDEC *decoder, void *bitmap, JRECT *rect) {
    jpeg_file_plane_t *plane = decoder->device;
    unsigned width = rect->right - rect->left + 1, height = rect->bottom - rect->top + 1;
    if (!width || !height || width * height > 256) return 0;
    uint8_t gray[256];
    const uint8_t *rgb = bitmap;
    for (unsigned i = 0; i < width * height; ++i) gray[i] = luminance(rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]);
    JPEGDRAW draw = {.x = rect->left, .y = rect->top, .iWidth = (int)width, .iHeight = (int)height,
        .iWidthUsed = (int)width, .iBpp = 8, .pPixels = (uint16_t *)gray, .pUser = plane};
    return (stream_jpeg_result_t)jpeg_file_collect(&draw);
}
static bool jpeg_baseline_file(FILE *file, unsigned source_w, unsigned source_h,
                               unsigned width, unsigned height, jpeg_file_plane_t *plane) {
    unsigned scale = 0;
    while (scale < 3 && source_w / (2u << scale) >= width && source_h / (2u << scale) >= height) ++scale;
    plane->file = file; plane->source_w = source_w >> scale; plane->source_h = source_h >> scale;
    void *workspace = cover_alloc(4096);
    if (!workspace) return false;
    JDEC decoder;
    bool ok = jd_prepare(&decoder, jpeg_stream_read, workspace, 4096, plane) == JDR_OK &&
              jd_decomp(&decoder, jpeg_stream_collect, (uint8_t)scale) == JDR_OK;
    free(workspace);
    return ok;
}
extern int jpegdec_gray_file(FILE *, int, unsigned, unsigned, unsigned, unsigned, bool,
                             JPEG_DRAW_CALLBACK *, void *, unsigned *, unsigned *);
bool book_image_file_grayscale(const char *path, bool png, unsigned width, unsigned height, uint8_t *out) {
    if (!path || !out || !width || !height || width > 1216 || height > 1216 || (uint64_t)width * height > 684u * 1216u) return false;
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = false;
    uint8_t head[64];
    const size_t got=fread(head,1,sizeof(head),file);
    if(book_webp_is(head,got)) {
        if((uint64_t)st.st_size<=12u*1024u*1024u&&!fseek(file,0,SEEK_SET)) {
            uint8_t *image=cover_alloc((size_t)st.st_size);
            if(image) {
                if(fread(image,1,(size_t)st.st_size,file)==(size_t)st.st_size)
                    ok=webp_gray(image,(size_t)st.st_size,width,height,out);
                free(image);
            }
        }
    } else if(!fseek(file,0,SEEK_SET)) {
        if (png) ok = png_gray_input(NULL, (size_t)st.st_size, file, width, height, out, NULL);
        else {
#if KIIKO_BOARD_METALIO47
#ifdef ESP_PLATFORM
            ok=metalio_jpeg_gray(NULL,(size_t)st.st_size,file,width,height,out);
            if(ok){fclose(file);return true;}
            if(!metalio_jpeg_fallback_allowed()){fclose(file);return false;}
            clearerr(file);
            if(fseek(file,0,SEEK_SET)){fclose(file);return false;}
#endif
#endif
            uint8_t sof = 0;
            unsigned source_w = 0, source_h = 0;
            if (file_frame(file, false, &sof, &source_w, &source_h) && !fseek(file, 0, SEEK_SET)) {
                jpeg_file_plane_t plane = {.out = out, .width = width, .height = height};
                memset(out, 255, (size_t)width * height);
                if(sof==0xc2) {
#ifdef KIIKO_USE_LOWZAG
                    if((uint64_t)st.st_size<=24u*1024u*1024u) {
                        uint8_t *image=cover_alloc((size_t)st.st_size);
                        if(image) {
                            if(fread(image,1,(size_t)st.st_size,file)==(size_t)st.st_size)
                                ok=lowzag_gray(image,(size_t)st.st_size,width,height,out);
                            free(image);
                        }
                    }
#endif
                    if(!ok&&!fseek(file,0,SEEK_SET)) {
                        ok=jpegdec_gray_file(file,(int)st.st_size,source_w,source_h,width,height,true,
                            jpeg_file_collect,&plane,&plane.source_w,&plane.source_h)!=0;
                        ok=ok&&plane.pixels>=(size_t)width*height;
                    }
                } else {
                    ok=jpeg_baseline_file(file,source_w,source_h,width,height,&plane);
                    ok=ok&&plane.pixels>=(size_t)width*height;
                    // ROM TJpgDec 只解三分量 YCbCr；灰度等其他基线 JPEG 失败时由 JPEGDEC 从头再解一次，
                    // 与内存解码的兜底一致。
                    // The ROM TJpgDec decodes three-component YCbCr only; when grayscale or other baseline
                    // JPEGs fail, let JPEGDEC decode the file again, matching the in-memory fallback.
                    if(!ok&&!fseek(file,0,SEEK_SET)) {
                        plane=(jpeg_file_plane_t){.out=out,.width=width,.height=height};
                        memset(out,255,(size_t)width*height);
                        ok=jpegdec_gray_file(file,(int)st.st_size,source_w,source_h,width,height,false,
                            jpeg_file_collect,&plane,&plane.source_w,&plane.source_h)!=0;
                        ok=ok&&plane.pixels>=(size_t)width*height;
                    }
                }
            }
        }
    }
    fclose(file);
    return ok;
}

/* ---- XTH 云壁纸 / XTH cloud wallpapers ---------------------------------- */
// 用户2026-11-12：星瞳云下发的壁纸是 XTH（4 级灰阶），按官方格式解析：
// 22 字节小端头（"XTH\0"、宽、高、colorMode、compression、dataSize、md5），
// 数据为两个位平面，列主序、从右到左、每字节 8 个纵向像素（MSB 在上）。
// User2026-11-12: the Xteink cloud delivers wallpapers as XTH (4-level grayscale):
// a 22-byte little-endian header followed by two bit-planes, column-major right-to-left,
// eight vertical pixels per byte (MSB topmost).
#define XTH_HEADER_BYTES 22u
#define XTH_MAGIC UINT32_C(0x00485458) // "XTH\0" little-endian

static uint16_t xth_le16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t xth_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// 解析头并校验 payload 大小；只接受列主序双平面（官方编码器输出）。
// Parse the header and validate the payload size; only column-major dual planes (official encoder).
static bool xth_parse_header(FILE *file, unsigned *width, unsigned *height, size_t *plane_bytes) {
    uint8_t header[XTH_HEADER_BYTES];
    if (!file || fread(header, 1, sizeof(header), file) != sizeof(header)) return false;
    if (xth_le32(header) != XTH_MAGIC || header[9] != 0) return false;
    const unsigned w = xth_le16(header + 4), h = xth_le16(header + 6);
    if (!w || !h || w > 8192 || h > 8192) return false;
    const uint32_t data_size = xth_le32(header + 10);
    const size_t col_bytes = ((size_t)h + 7u) / 8u;
    const size_t plane = (size_t)w * col_bytes;
    if (data_size != (uint32_t)(plane * 2u)) {
        ESP_LOGW("xth", "unsupported payload size=%u (expect %u, column-major)",
                 (unsigned)data_size, (unsigned)(plane * 2u));
        return false;
    }
    *width = w;
    *height = h;
    *plane_bytes = plane;
    return true;
}

bool book_image_xth_dimensions(const char *path, unsigned *width, unsigned *height) {
    if (!path || !width || !height) return false;
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    size_t plane = 0;
    const bool ok = xth_parse_header(file, width, height, &plane) &&
                    (uint64_t)st.st_size >= (uint64_t)XTH_HEADER_BYTES + plane * 2u;
    fclose(file);
    return ok;
}

bool book_image_file_xth_grayscale(const char *path, unsigned width, unsigned height, uint8_t *out) {
    if (!path || !out || !width || !height || width > 1216 || height > 1216 ||
        (uint64_t)width * height > 684u * 1216u) return false;
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    unsigned source_w = 0, source_h = 0;
    size_t plane = 0;
    bool ok = xth_parse_header(file, &source_w, &source_h, &plane);
    uint8_t *planes = NULL;
    if (ok) {
        planes = heap_caps_malloc(plane * 2u, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!planes) ok = false;
    }
    if (ok) ok = fread(planes, 1, plane * 2u, file) == plane * 2u;
    if (ok) {
        const size_t col_bytes = ((size_t)source_h + 7u) / 8u;
        const book_crop_t crop = book_cover_crop(source_w, source_h, width, height);
        for (unsigned y = 0; y < height; ++y) {
            const unsigned sy = crop.y + (unsigned)((uint64_t)y * crop.height / height);
            const size_t byte_in_col = sy / 8u;
            const unsigned bit = 7u - (sy % 8u);
            for (unsigned x = 0; x < width; ++x) {
                const unsigned sx = crop.x + (unsigned)((uint64_t)x * crop.width / width);
                const size_t column = (size_t)(source_w - 1u - sx) * col_bytes + byte_in_col;
                const unsigned bit1 = (planes[column] >> bit) & 1u;
                const unsigned bit2 = (planes[plane + column] >> bit) & 1u;
                const unsigned level = (bit1 << 1) | bit2;
                out[(size_t)y * width + x] = level == 0 ? 255u : level == 1 ? 96u : level == 2 ? 176u : 0u;
            }
        }
    }
    free(planes);
    fclose(file);
    return ok;
}

bool book_cover_load_gray(const char *p,const char *t,const char *a,uint8_t out[BOOK_COVER_W * BOOK_COVER_H],bool decode,bool *pending) {
    return book_cover_load_gray_impl(p,t,a,out,decode,pending,true,NULL);
}
bool book_cover_load_list_gray(const char *p,const char *t,const char *a,uint8_t out[BOOK_COVER_W * BOOK_COVER_H],bool decode,bool *pending,unsigned *w,unsigned *h) {
    return book_cover_load_list_gray_impl(p,t,a,out,decode,pending,w,h,true,NULL);
}
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
bool book_cover_read_lock_cached(const char *path, const char *title, const char *author,
        uint8_t *out, unsigned *width, unsigned *height) {
    if (!path || !out || !width || !height) return false;
    // The same real cover may have been cached before EPUB author metadata was read.
    char name[256], file_author[128] = {0}, metadata_author[128] = {0};
    const char *authors[] = {author ? author : "", file_author, metadata_author, ""};
    for (unsigned i = 0; i < sizeof(authors) / sizeof(authors[0]); ++i) {
        if (i == 1 && !book_name_from_path(path, name, sizeof(name), file_author, sizeof(file_author)))
            file_author[0] = 0;
        if (i == 2 && book_epub_metadata_cached(path, name, sizeof(name), metadata_author,
                                                sizeof(metadata_author)) != ESP_OK)
            metadata_author[0] = 0;
        bool duplicate = false;
        for (unsigned j = 0; j < i; ++j)
            if (!strcmp(authors[i], authors[j])) { duplicate = true; break; }
        if (duplicate) continue;
        if (book_cover_load_list_gray(path, title, authors[i], out, false, NULL, width, height)) return true;
        if (book_cover_load_gray(path, title, authors[i], out, false, NULL)) {
            *width = BOOK_COVER_W;
            *height = BOOK_COVER_H;
            return true;
        }
    }
    return false;
}
#endif
int book_cover_load_io(const char *p,const char *t,const char *a,uint8_t *out,bool list,unsigned *w,unsigned *h,bool *auto_cache) {
    bool automatic=false;*w=BOOK_COVER_W;*h=BOOK_COVER_H;
    bool ready=list?book_cover_load_list_gray_impl(p,t,a,out,true,&automatic,w,h,false,auto_cache):
                    book_cover_load_gray_impl(p,t,a,out,true,&automatic,false,auto_cache);
    return ready?1:automatic?0:-1;
}
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
int book_cover_load_pico_thumb_io(const char *path, const char *title, const char *author,
        uint8_t *out, bool decode, unsigned *width, unsigned *height, bool *auto_cache, bool *grid_hit) {
    bool automatic = false;
    const bool ready = book_cover_load_list_gray_sized_impl(path, title, author, out, decode,
        &automatic, width, height, false, auto_cache, *width, *height, grid_hit);
    return ready ? 1 : decode && automatic ? 0 : -1;
}
#endif
bool book_cover_list_cache_dimensions(const char *p,const char *t,const char *a,unsigned *w,unsigned *h) {
    char canonical[256],path[120];cover_cache_header_t key,found;
    if(book_title_from_path(p,canonical,sizeof(canonical)))t=canonical;
    if(!cover_cache_key(p,t,a,path,sizeof(path),&key))return false;
    char *suffix=strrchr(path,'.');if(!suffix)return false;
    FILE *f = NULL;
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
    strcpy(suffix, "-list.p4");
    f = fopen(path, "rb");
#endif
    if (!f) { strcpy(suffix, "-list.bin"); f = fopen(path, "rb"); }
    if(!f)return false;
    bool ok=fread(&found,1,sizeof(found),f)==sizeof(found)&&found.magic==key.magic&&found.schema==key.schema&&
        found.template_version==key.template_version&&found.file_size==key.file_size&&found.modified==key.modified&&
        found.path_hash==key.path_hash&&found.text_hash==key.text_hash&&found.width&&found.height&&
        found.width<=BOOK_COVER_W&&found.height<=BOOK_COVER_H;
    fclose(f);if(ok){*w=found.width;*h=found.height;}return ok;
}
// 用户2026-11-05：默认封面绝不写入真封面缓存——旧行为会把一次解码失败固化成“真封面”，
// 之后永远显示默认封面。默认封面只在本机内存里复用。
// User2026-11-05: never persist a generated default cover. The old path turned one transient
// decode failure into a permanent fake "real" cover; keep generated art in RAM only.
void book_cover_store_generated(const char *p,const char *t,const char *a,const uint8_t *pixels,bool list,int64_t size,int64_t modified) {
    (void)p;(void)t;(void)a;(void)pixels;(void)list;(void)size;(void)modified;
}

void book_cover_fast_cache_write(const char *p,const char *t,const char *a,book_fast_cover_key_t key,const uint8_t *pixels,bool edge) {
    fast_cache_write(p,t,a,key,pixels,edge,-1,0);
}
void book_cover_fast_cache_write_checked(const char *p,const char *t,const char *a,book_fast_cover_key_t key,const uint8_t *pixels,bool edge,int64_t size,int64_t modified) {
    fast_cache_write(p,t,a,key,pixels,edge,size,modified);
}

// 与壁纸解码共用行窗口，不保留整张源RGBA图。/ Reuse wallpaper row windows without retaining full-source RGBA.
bool book_png_file_layer(const char *path, unsigned width, unsigned height, uint8_t *gray, uint8_t *alpha) {
    struct stat st;
    if (!path || !gray || !alpha || !width || !height || width > 684 || height > 1216 ||
        stat(path, &st) || st.st_size <= 0 || (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = png_gray_input(NULL, (size_t)st.st_size, file, width, height, gray, alpha);
    fclose(file);
    return ok;
}

bool book_png_file_layer_rows(const char *path, unsigned width, unsigned height,
        bool (*sink)(void *, unsigned, unsigned, const uint8_t *, const uint8_t *), void *context) {
    struct stat st;
    if (!path || !sink || !width || !height || width > 684 || height > 1216 ||
        stat(path, &st) || st.st_size <= 0 || (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = png_gray_rows(NULL, (size_t)st.st_size, file, width, height, NULL, NULL, sink, context, NULL, NULL);
    fclose(file);
    return ok;
}

int book_cover_load_sized_io(const char *path,const char *title,const char *author,uint8_t *out,
        unsigned width,unsigned height,bool *auto_cache) {
    bool automatic=false;unsigned w=width,h=height;
    bool ok=book_cover_load_list_gray_sized_impl(path,title,author,out,true,&automatic,&w,&h,false,auto_cache,width,height,NULL);
    return ok?1:automatic?0:-1;
}
void book_cover_store_sized(const char *path,const char *title,const char *author,const uint8_t *pixels,
        unsigned width,unsigned height,int64_t size,int64_t modified) {
    if(!pixels||!width||!height||width>BOOK_COVER_W||height>BOOK_COVER_H)return;
    char canonical[256],cache[120],temp[128];cover_cache_header_t key;
    if(book_title_from_path(path,canonical,sizeof(canonical)))title=canonical;
    if(!cover_cache_key(path,title,author,cache,sizeof(cache),&key)||key.file_size!=(uint64_t)size||key.modified!=modified||
       !list_cache_path(cache,sizeof(cache),width,height))return;
    key.width=width;key.height=height;size_t bytes=(size_t)width*height;
#if KIIKO_BOARD_METALIO47
    metalio_cover_key_t ram=ram_key(&key,1);ram.field[7]=((uint64_t)width<<32)|height;
    metalio_cover_cache_put(&ram,pixels,bytes,(metalio_cover_meta_t){width,height,false});
#endif
    if (!cover_dir_ready(cache)) return;
    if(snprintf(temp,sizeof(temp),"%s.tmp",cache)>=(int)sizeof(temp))return;
    FILE *f=fopen(temp,"wb");if(!f)return;uint64_t checksum=fast_cover_checksum(pixels,bytes);
    bool ok=fwrite(&key,1,sizeof(key),f)==sizeof(key)&&fwrite(pixels,1,bytes,f)==bytes&&fwrite(&checksum,sizeof(checksum),1,f)==1;
    if(fclose(f))ok=false;
    list_cache_commit(temp,cache,ok);
}
