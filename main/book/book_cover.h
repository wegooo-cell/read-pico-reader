#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BOOK_COVER_W 176
#define BOOK_COVER_H 240

// Output is one grayscale byte per pixel (0=black, 255=white).
bool book_cover_thumbnail(const uint8_t *data, size_t size, bool png,
                          uint8_t out[BOOK_COVER_W * BOOK_COVER_H]);
// Decode an image to a chosen grayscale size; output is one byte per pixel.
bool book_image_grayscale(const uint8_t *data, size_t size, bool png,
                          unsigned out_width, unsigned out_height, uint8_t *out);
bool book_image_dimensions(const uint8_t *data, size_t size, bool png,
                           unsigned *width, unsigned *height);

/// 从顺序输入逐行解码非交错 PNG。/ Decode non-interlaced PNG from a sequential input.
typedef bool (*book_image_read_fn)(void *context, uint8_t *out, size_t bytes);
bool book_png_read_grayscale(book_image_read_fn read, void *context, size_t bytes,
                             unsigned width, unsigned height, uint8_t *out);

/// 源图取样窗口，按「填满目标再居中裁剪」计算。
/// 长宽比不同时按长边铺满、裁掉多余的一边，绝不拉伸。
/// Source sampling window computed as cover-then-centre-crop: the longer side fills the target
/// and the excess on the other axis is cropped, so a mismatched aspect ratio is never stretched.
typedef struct {
    unsigned x, y, width, height;
} book_crop_t;

book_crop_t book_cover_crop(unsigned src_width, unsigned src_height,
                            unsigned dst_width, unsigned dst_height);

/// 居中裁剪并双线性缩放灰度封面。/ Center-crop and bilinearly resample a grayscale cover.
bool book_cover_resample_gray(const uint8_t *src, unsigned width, unsigned height,
                              unsigned out_width, unsigned out_height, uint8_t *out);

/// 优先读取书内封面，缺少或无法解码时按书籍标识生成并缓存灰阶封面。
/// Prefer a valid embedded cover; otherwise generate and cache a deterministic grayscale cover.
bool book_cover_load_gray(const char *path, const char *title, const char *author,
                          uint8_t out[BOOK_COVER_W * BOOK_COVER_H],
                          bool allow_decode, bool *pending);

// TF 图片按文件流解码；输入最多 50 MiB，输出仍限制为一屏。/ Stream TF images up to 50 MiB, with a one-screen output bound.
#define BOOK_IMAGE_FILE_MAX (50u * 1024u * 1024u)
bool book_image_file_dimensions(const char *path, bool png, unsigned *width, unsigned *height);
bool book_image_file_grayscale(const char *path, bool png, unsigned width, unsigned height, uint8_t *out);

/// 星瞳云壁纸使用的 XTH：22 字节头 + 双位平面、列主序 4 级灰阶。
/// Xteink cloud wallpapers use XTH: a 22-byte header plus column-major dual bit-planes,
/// four gray levels (0 white, 1 dark gray, 2 light gray, 3 black).
bool book_image_xth_dimensions(const char *path, unsigned *width, unsigned *height);
bool book_image_file_xth_grayscale(const char *path, unsigned width, unsigned height, uint8_t *out);

bool book_jpeg_frame(const uint8_t *data, size_t size, uint8_t *sof, unsigned *width, unsigned *height);

/// 是否是 WebP（RIFF....WEBP）。/ Whether the bytes are WebP (RIFF....WEBP).
bool book_webp_is(const uint8_t *data, size_t size);
/// 从 WebP 头取宽高，不解码正文；VP8X/VP8/VP8L 三种块都认。
/// WebP header dimensions without decoding; accepts VP8X, VP8 and VP8L chunks.
bool book_webp_frame(const uint8_t *data, size_t size, unsigned *width, unsigned *height);

/// 是否是 GIF（GIF87a/GIF89a）。书内正文常有内嵌 GIF 小图。
/// Whether the bytes are GIF (GIF87a/GIF89a); inline book illustrations/icons are often GIF.
bool book_gif_is(const uint8_t *data, size_t size);
/// 从 GIF 逻辑屏幕描述符取画布宽高，不解码帧数据。/ GIF canvas dimensions from the logical screen descriptor, no frame decode.
bool book_gif_frame(const uint8_t *data, size_t size, unsigned *width, unsigned *height);

/// 列表封面缓存保留完整原比例；输出不超过176×240，宽高返回有效像素区。/ Cache uncropped list covers, bounded to 176x240, returning the valid pixel dimensions.
bool book_cover_load_list_gray(const char *path, const char *title, const char *author,
                               uint8_t out[BOOK_COVER_W * BOOK_COVER_H], bool allow_decode,
                               bool *pending, unsigned *width, unsigned *height);

#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
/// Reuse a verified shelf cover across the filename and metadata variants used by lock screens.
bool book_cover_read_lock_cached(const char *path, const char *title, const char *author,
        uint8_t *out, unsigned *width, unsigned *height);
#endif

#if KIIKO_BOARD_METALIO47
// S31 shared fast thumbnails and bounded idle disk-to-RAM prefetch.
bool book_cover_fast_cache_get(const char *path,const char *title,const char *author,unsigned style,
                               unsigned width,unsigned height,unsigned contrast,unsigned phase,
                               uint8_t *bits,size_t bytes,bool *white_edge);
void book_cover_fast_cache_put(const char *path,const char *title,const char *author,unsigned style,
                               unsigned width,unsigned height,unsigned contrast,unsigned phase,
                               const uint8_t *bits,size_t bytes,bool white_edge);
bool book_cover_prefetch_cached(const char *path,const char *title,const char *author,bool list);
#else
#endif
/// 快刷已处理的点阵封面；按书源身份、尺寸、对比度与抖动相位失效，像素带校验。
/// Finished fast-cover pixels: invalidate by source, geometry, contrast and dither phase; validate payload.
typedef struct { unsigned width, height, stride, contrast, phase; } book_fast_cover_key_t;
bool book_cover_fast_cache_read(const char *path, const char *title, const char *author,
                                book_fast_cover_key_t key, uint8_t *out, bool *white_edge);
void book_cover_fast_cache_write(const char *path, const char *title, const char *author,
                                 book_fast_cover_key_t key, const uint8_t *out, bool white_edge);

/// 仅文件/图像工作，不调用字库；1完成、0需要UI生成封面、-1失败。
/// File/image work only, no font calls:1 ready,0 UI-generated cover needed,-1 failure.
int book_cover_load_io(const char *path,const char *title,const char *author,uint8_t *out,bool list,unsigned *width,unsigned *height,bool *auto_cache);
#if defined(ESP_PLATFORM) && !KIIKO_BOARD_METALIO47
/// PICO 先读灰阶成品；传 grid_hit 才允许回退旧网格。/ Prefer ready PICO thumbnails; pass grid_hit to allow old grid rasters.
int book_cover_load_pico_thumb_io(const char *path, const char *title, const char *author,
        uint8_t *out, bool decode, unsigned *width, unsigned *height, bool *auto_cache, bool *grid_hit);
#endif
/// 仅读取有效列表缓存的尺寸头，点阵命中时无需分配灰阶像素。/ Read validated list dimensions without a gray allocation on a packed-cache hit.
bool book_cover_list_cache_dimensions(const char *path,const char *title,const char *author,unsigned *width,unsigned *height);
/// 后台持久化UI生成的176x240封面。/ Persist an UI-generated176x240 cover in the worker.
void book_cover_store_generated(const char *path,const char *title,const char *author,const uint8_t *pixels,bool list,int64_t size,int64_t modified);

/// 异步结果仅在来源尺寸/修改时间仍匹配时持久化，防止换书后固化旧像素。
/// Persist asynchronous pixels only under their original source identity, never a replaced book's key.
/// 迁移旧平铺封面目录中的一个文件；返回1表示还有，0表示已处理完。只在封面后台线程调用。
/// Migrate one file of the old flat cover folder; 1 means more remain, 0 means done. Cover worker only.
int book_cover_legacy_sweep_step(void);
void book_cover_fast_cache_write_checked(const char *path,const char *title,const char *author,book_fast_cover_key_t key,const uint8_t *pixels,bool edge,int64_t size,int64_t modified);

#include "metalio_cover_cache.h"
/// 用书架已知的文件身份读取成品，不访问存储。/ Read finished rasters using the catalog identity, with no storage I/O.
bool book_cover_shelf_ram_read(const char *path, const char *title, const char *author,
        uint64_t size, int64_t modified, bool list, bool fast, book_fast_cover_key_t raster,
        void *out, size_t capacity, metalio_cover_meta_t *meta);
/// TXT 生成封面存于有界 RAM。/ Store generated TXT covers in the bounded RAM cache.
void book_cover_shelf_ram_store(const char *path, const char *title, const char *author,
        uint64_t size, int64_t modified, uint64_t font_key, bool list, bool fast, book_fast_cover_key_t raster,
        const uint8_t *pixels, bool white_edge);
bool book_cover_shelf_no_artwork(const char *path, const char *title, const char *author,
        uint64_t size, int64_t modified, bool remember);
#if KIIKO_BOARD_METALIO47
/// RAM 专用命中；前台未命中时不打开 TF 缓存文件。/ RAM-only lookup; no TF open on foreground misses.
bool book_cover_peek_gray(const char *path,const char *title,const char *author,bool list,
                         uint8_t *out,unsigned *width,unsigned *height);
bool book_cover_fast_cache_peek(const char *path,const char *title,const char *author,
                               book_fast_cover_key_t key,uint8_t *out,bool *white_edge);
bool book_cover_prefetch_fast_cached(const char *path,const char *title,const char *author,
                                    book_fast_cover_key_t key);

#else
#endif
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
bool book_webp_file_layer(const char *path, unsigned width, unsigned height, uint8_t *gray, uint8_t *alpha);
#endif
/// PNG预乘灰度及alpha；输出缓冲各width*height字节。/ Premultiplied PNG gray and alpha; each output buffer holds width*height bytes.
bool book_png_file_layer(const char *path,unsigned width,unsigned height,uint8_t *gray,uint8_t *alpha);
/// 流式透明层：仅保留源行窗口和一条输出行。/ Stream premultiplied gray/alpha through bounded row buffers.
bool book_png_file_layer_rows(const char *path, unsigned width, unsigned height,
    bool (*sink)(void *, unsigned, unsigned, const uint8_t *, const uint8_t *), void *context);

/// 列表专用最终尺寸缓存；与完整原比例封面隔离，IO阶段不调用字库。
/// List-only final-size caches, isolated from uncropped covers; IO never calls fonts.
int book_cover_load_sized_io(const char *path,const char *title,const char *author,uint8_t *out,
                            unsigned width,unsigned height,bool *auto_cache);
void book_cover_store_sized(const char *path,const char *title,const char *author,const uint8_t *pixels,
                            unsigned width,unsigned height,int64_t size,int64_t modified);
