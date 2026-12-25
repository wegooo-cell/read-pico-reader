/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：TXT 与 EPUB 单实例书源分派，不依赖界面。
 * English: Singleton TXT and EPUB source dispatch without UI dependencies.
 * 冻结：TXT 保留源字节偏移，EPUB 采用累计 spine HTML 字节；兼容纯文本加载；只允许写来源校验的派生章节摘要，不改原书或进度。
 * Frozen: TXT retains source offsets; EPUB uses cumulative spine HTML bytes; retain plain-text loading; only source-validated derived chapter summaries may be written, never books or progress.
 */
#include "book_source_internal.h"
#if defined(ESP_PLATFORM) && (!KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER)
#include "book_cover.h"
#endif
#include "book_epub.h"
#include "book_fb2.h"
#include "book_mobi.h"
#include "book_index_cache.h"
#include "esp_heap_caps.h"
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#if KIIKO_BOARD_METALIO47
#include <sys/stat.h>
#else
#endif
#if defined(ESP_PLATFORM) && KIIKO_BOARD_METALIO47
#include "esp_attr.h"
#define S31_SOURCE_EXT_BSS EXT_RAM_BSS_ATTR
#else
#define S31_SOURCE_EXT_BSS
#endif
static S31_SOURCE_EXT_BSS book_txt_t s_book;
static book_epub_t *s_epub;
static book_fb2_t *s_fb2;
static book_mobi_t *s_mobi;
static bool s_mobi_is_azw3;
#if KIIKO_BOARD_METALIO47
static S31_SOURCE_EXT_BSS char s_io_path[512];
static bool s_io_suspended;
static struct stat s_io_stat;
#else
#endif

// 后台缓存以TF等待为主，按体积优化以保留Pico原4MiB应用分区。
// Background cache work is IO-bound; size optimization preserves Pico's original 4MiB app slots.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
// 小型章节摘要独立于进度；来源身份变化时自动失效，失败不影响阅读。
// Tiny chapter summaries are independent of progress; source identity changes invalidate them without affecting reading.
static void chapter_summary_save(const char *path,uint32_t size,int64_t modified,uint16_t count) {
    if(!count)return;
    char cache[112],temp[120];book_index_cache_header_t key;
    if(!book_index_cache_prepare_file(path,"chapters",1,size,modified,cache,sizeof(cache),&key))return;
    uint32_t payload[]={count,(uint32_t)count^UINT32_C(0x73524331)};
    FILE *f=book_index_cache_open_write(cache,&key,temp,sizeof(temp));if(!f)return;
    (void)book_index_cache_finish_write(f,temp,cache,fwrite(payload,1,sizeof(payload),f)==sizeof(payload));
}
static uint16_t chapter_summary_read(const char *path,uint32_t size,int64_t modified) {
    char cache[112];book_index_cache_header_t key;
    if(!book_index_cache_prepare_file(path,"chapters",1,size,modified,cache,sizeof(cache),&key))return 0;
    FILE *f=book_index_cache_open_read(cache,&key);if(!f)return 0;
    uint32_t p[2];bool ok=fread(p,1,sizeof(p),f)==sizeof(p)&&p[0]&&p[0]<=UINT16_MAX&&
        p[1]==(p[0]^UINT32_C(0x73524331))&&fgetc(f)==EOF&&!ferror(f);
    fclose(f);return ok?(uint16_t)p[0]:0;
}
static void chapter_summary_opened(const char *path) {
    struct stat st;size_t count=book_chapter_count();
    if(count&&count<=UINT16_MAX&&!stat(path,&st)&&S_ISREG(st.st_mode)&&st.st_size>=0&&(uint64_t)st.st_size<=UINT32_MAX)
        chapter_summary_save(path,(uint32_t)st.st_size,(int64_t)st.st_mtime,(uint16_t)count);
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

esp_err_t book_open(const char *path) {
    book_close();
#if KIIKO_BOARD_METALIO47
    if (!path || !*path || strlen(path) >= sizeof(s_io_path)) return ESP_ERR_INVALID_ARG;
    snprintf(s_io_path, sizeof(s_io_path), "%s", path);
#else
    if (!path || !*path) return ESP_ERR_INVALID_ARG;
#endif
    const char *ext = strrchr(path, '.');
    if (ext && !strcasecmp(ext, ".epub")) {
        esp_err_t err=book_epub_open(path,&s_epub);if(err==ESP_OK)chapter_summary_opened(path);return err;
    }
    if (ext && !strcasecmp(ext, ".fb2")) {
        esp_err_t err=book_fb2_open(path,&s_fb2);if(err==ESP_OK)chapter_summary_opened(path);return err;
    }
    if (ext && (!strcasecmp(ext, ".mobi") || !strcasecmp(ext, ".azw3"))) {
        s_mobi_is_azw3 = !strcasecmp(ext, ".azw3");
        esp_err_t err=book_mobi_open(path,&s_mobi);if(err==ESP_OK)chapter_summary_opened(path);return err;
    }
    if (!ext || strcasecmp(ext, ".txt")) return ESP_ERR_NOT_SUPPORTED;
    esp_err_t err = book_txt_open(&s_book, path);
    if (err != ESP_OK) book_close();
    else chapter_summary_opened(path);
    return err;
}
void book_close(void) {
#if KIIKO_BOARD_METALIO47
    s_io_suspended = false; s_io_path[0] = 0;
#else
#endif
    book_epub_close(s_epub); s_epub = NULL;
    book_fb2_close(s_fb2); s_fb2 = NULL;
    book_mobi_close(s_mobi); s_mobi = NULL; s_mobi_is_azw3 = false;
    book_txt_close(&s_book);
}
void book_set_embedded_fonts(bool on) {
    if (s_epub) book_epub_set_fonts_enabled(s_epub, on);
}
size_t book_chapter_count(void) {
    if (s_epub) return book_epub_chapter_count(s_epub);
    if (s_fb2) return book_fb2_chapter_count(s_fb2);
    if (s_mobi) return book_mobi_chapter_count(s_mobi);
    return s_book.count;
}
size_t book_navigation_count(void) {
    if (s_epub) return book_epub_navigation_count(s_epub);
    if (s_fb2) return book_fb2_chapter_count(s_fb2);
    if (s_mobi) return book_mobi_chapter_count(s_mobi);
    return s_book.nav_count?s_book.nav_count:s_book.count;
}
bool book_navigation_is_fallback(void) {
    return !s_epub && !s_fb2 && !s_mobi && s_book.count && !s_book.nav_count;
}
size_t book_navigation_chapter(size_t position) {
    if (s_epub) return book_epub_navigation_chapter(s_epub, position);
    if (s_fb2) return position < book_fb2_chapter_count(s_fb2) ? position : SIZE_MAX;
    if (s_mobi) return position < book_mobi_chapter_count(s_mobi) ? position : SIZE_MAX;
    return s_book.nav_count?book_txt_nav_chapter(&s_book,position):position<s_book.count?position:SIZE_MAX;
}
esp_err_t book_navigation_title(size_t position, char *buf, size_t cap) {
    if (s_epub) return book_epub_navigation_title(s_epub, position, buf, cap);
    if (s_fb2) return book_fb2_chapter_title(s_fb2, position, buf, cap);
    if (s_mobi) return book_mobi_chapter_title(s_mobi, position, buf, cap);
    return s_book.nav_count?book_txt_title(&s_book,position,true,buf,cap):book_chapter_title(position,buf,cap);
}
const char *book_navigation_anchor(size_t position) {
    return s_epub ? book_epub_navigation_anchor(s_epub, position) : NULL;
}
size_t book_navigation_source_offset(size_t position) {
    if (s_epub) return book_epub_navigation_source_offset(s_epub, position);
    if (s_fb2 || s_mobi) return SIZE_MAX;
    return s_book.nav_count?book_txt_nav_source_offset(&s_book,position):SIZE_MAX;
}
size_t book_navigation_position(size_t chapter,size_t text_offset) {
    return (s_epub||s_fb2||s_mobi)?SIZE_MAX:book_txt_nav_position(&s_book,chapter,text_offset);
}
size_t book_navigation_volume_count(void) {
    if (s_epub) return book_epub_navigation_volume_count(s_epub);
    if (s_fb2 || s_mobi) return 0;
    return s_book.volume_count;
}
bool book_navigation_volume(size_t index,book_volume_t *out) {
    if (s_epub) return book_epub_navigation_volume(s_epub, index, out);
    if (s_fb2 || s_mobi) return false;
    if(!out || index>=s_book.volume_count)return false;
    const book_txt_volume_t *v=&s_book.volumes[index];
    *out=(book_volume_t){.begin=v->begin,.end=v->end,
                         .title=v->title==UINT16_MAX?SIZE_MAX:v->title,.number=v->number};
    return true;
}
size_t book_navigation_volume_for(size_t position) {
    size_t lo=0,hi=book_navigation_volume_count();
    if (!hi || position>=book_navigation_count()) return SIZE_MAX;
    while (lo+1<hi) {
        size_t mid=lo+(hi-lo)/2;
        book_volume_t v;
        if (!book_navigation_volume(mid,&v)) return SIZE_MAX;
        if (v.begin<=position) lo=mid;
        else hi=mid;
    }
    return lo;
}
esp_err_t book_navigation_volume_title(size_t index,char *buf,size_t cap) {
    book_volume_t v;
    if(!buf || !cap || !book_navigation_volume(index,&v))return ESP_ERR_INVALID_ARG;
    if(v.title!=SIZE_MAX)return book_navigation_title(v.title,buf,cap);
    int n=v.number?snprintf(buf,cap,"第 %u 卷",v.number):snprintf(buf,cap,"卷首内容");
    return n>=0&&(size_t)n<cap?ESP_OK:ESP_ERR_INVALID_SIZE;
}
esp_err_t book_chapter_title(size_t i, char *buf, size_t cap) {
    if (s_epub) return book_epub_chapter_title(s_epub, i, buf, cap);
    if (s_fb2) return book_fb2_chapter_title(s_fb2, i, buf, cap);
    if (s_mobi) return book_mobi_chapter_title(s_mobi, i, buf, cap);
    return book_txt_title(&s_book,i,false,buf,cap);
}
esp_err_t book_chapter_load(size_t i, char **utf8, size_t *len) {
    if (!utf8 || !len) return ESP_ERR_INVALID_ARG;
    *utf8 = NULL; *len = 0;
    if (s_epub || s_fb2 || s_mobi) {
        html_text_t text = {0};
        esp_err_t err = s_epub ? book_epub_load(s_epub, i, &text)
                      : s_fb2  ? book_fb2_load(s_fb2, i, &text)
                               : book_mobi_load(s_mobi, i, &text);
        if (err != ESP_OK) return err;
        *utf8 = text.utf8; *len = text.len; text.utf8 = NULL;
        html_text_free(&text); return ESP_OK;
    }
    if (!s_book.file || i >= s_book.count) return ESP_ERR_INVALID_ARG;
    return book_txt_load(&s_book, i, utf8, len);
}
esp_err_t book_chapter_load_blocks(size_t i, html_text_t *out) {
    return book_chapter_load_blocks_target(i, NULL, SIZE_MAX, NULL, out);
}
esp_err_t book_chapter_load_blocks_anchor(size_t i, const char *anchor,
                                           size_t *anchor_offset, html_text_t *out) {
    return book_chapter_load_blocks_target(i, anchor, SIZE_MAX, anchor_offset, out);
}
esp_err_t book_chapter_load_blocks_target(size_t i, const char *anchor,
                                           size_t source_offset, size_t *text_offset,
                                           html_text_t *out) {
    if(!out)return ESP_ERR_INVALID_ARG;
    if (text_offset) *text_offset = 0;
    if (s_epub) return book_epub_load_target(s_epub, i, anchor, source_offset, text_offset, out);
    if (s_fb2) return book_fb2_load(s_fb2, i, out);
    if (s_mobi) return book_mobi_load(s_mobi, i, out);
    memset(out,0,sizeof(*out));
    esp_err_t err = book_txt_load_target(&s_book,i,source_offset,text_offset,&out->utf8,&out->len);
    if (err == ESP_OK) book_txt_heading_blocks(&s_book,out);
    return err;
}
esp_err_t book_chapter_preload(size_t chapter, html_text_t *out, book_chapter_map_t *map) {
    if (!out) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (map) memset(map, 0, sizeof(*map));
    if (s_epub) {
        if (chapter >= book_epub_chapter_count(s_epub)) return ESP_ERR_INVALID_ARG;
        if (book_epub_chapter_windowed(s_epub, chapter)) return ESP_ERR_NOT_SUPPORTED;
        return book_epub_load(s_epub, chapter, out);
    }
    if (s_fb2) return book_fb2_load(s_fb2, chapter, out);
    if (s_mobi) return book_mobi_load(s_mobi, chapter, out);
    if (!s_book.file || chapter >= s_book.count) return ESP_ERR_INVALID_ARG;
    const book_chapter_map_t saved = {
        s_book.mapped_chapter, s_book.mapped_begin, s_book.mapped_end, s_book.mapped_title, s_book.mapped
    };
    esp_err_t err = book_txt_load_target(&s_book, chapter, SIZE_MAX, NULL, &out->utf8, &out->len);
    if (err == ESP_OK) {
        book_txt_heading_blocks(&s_book, out);
        if (map) {
            *map = (book_chapter_map_t){
                s_book.mapped_chapter, s_book.mapped_begin, s_book.mapped_end, s_book.mapped_title, s_book.mapped
            };
        }
    }
    // 预载只能读取，绝不能覆盖当前正在阅读章节的 TXT 目录映射。
    // Preloading is read-only for the active chapter and must never clobber its TXT navigation map.
    s_book.mapped_chapter = saved.chapter;
    s_book.mapped_begin = saved.begin;
    s_book.mapped_end = saved.end;
    s_book.mapped_title = saved.title;
    s_book.mapped = saved.mapped;
    return err;
}
void book_chapter_commit_map(const book_chapter_map_t *map) {
    if (s_epub || s_fb2 || s_mobi || !map || !map->mapped || !s_book.file || map->chapter >= s_book.count) return;
    s_book.mapped = true;
    s_book.mapped_chapter = map->chapter;
    s_book.mapped_begin = map->begin;
    s_book.mapped_end = map->end;
    s_book.mapped_title = map->title;
}
esp_err_t book_chapter_load_part(size_t i, size_t offset, bool last, const char *anchor,
                                size_t source_offset, size_t *local, html_text_t *out) {
    if (s_epub) return book_epub_load_part(s_epub, i, offset, last, anchor, source_offset, local, out);
    esp_err_t err = book_chapter_load_blocks_target(i, anchor, source_offset, local, out);
    if (!anchor && source_offset == SIZE_MAX) *local = offset;
    return err;
}

uint32_t book_total_bytes(void) {
    if (s_epub) return book_epub_total_bytes(s_epub);
    if (s_fb2) return book_fb2_total_bytes(s_fb2);
    if (s_mobi) return book_mobi_total_bytes(s_mobi);
    return s_book.total;
}
uint32_t book_chapter_byte_offset(size_t i) {
    if (s_epub) return book_epub_chapter_byte_offset(s_epub, i);
    if (s_fb2) return book_fb2_chapter_byte_offset(s_fb2, i);
    if (s_mobi) return book_mobi_chapter_byte_offset(s_mobi, i);
    return i < s_book.count ? s_book.entries[i].offset : 0;
}
book_kind_t book_kind(void) {
    if (s_epub) return BOOK_KIND_EPUB;
    if (s_fb2) return BOOK_KIND_FB2;
    if (s_mobi) return s_mobi_is_azw3 ? BOOK_KIND_AZW3 : BOOK_KIND_MOBI;
    return BOOK_KIND_TXT;
}
#if KIIKO_BOARD_METALIO47
int book_chapter_prefetch_step(size_t chapter) {
    return s_epub?book_epub_prefetch_step(s_epub,chapter):-1;
}
#else
#endif
esp_err_t book_chapter_image(size_t chapter, const char *src, uint8_t **data, size_t *size, bool *png) {
    if (!s_epub && !s_fb2 && !s_mobi) return ESP_ERR_NOT_SUPPORTED;
    size_t budget = 4u * 1024u * 1024u;
#ifdef ESP_PLATFORM
    // Keep space for the page bitmap, decoder and ZIP workspace before extracting the asset.
    const size_t reserve = 1536u * 1024u;
    const unsigned caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    size_t free_bytes = heap_caps_get_free_size(caps);
    size_t room = free_bytes > reserve ? free_bytes - reserve : 0;
    size_t contiguous = heap_caps_get_largest_free_block(caps);
    if (budget > room) budget = room;
    if (budget > contiguous) budget = contiguous;
#endif
    if (s_fb2) return book_fb2_image_bounded(s_fb2, src, data, size, png, budget);
    if (s_mobi) return book_mobi_image_bounded(s_mobi, src, data, size, png, budget);
    return book_epub_image_bounded(s_epub, chapter, src, data, size, png, budget);
}

esp_err_t book_chapter_image_dimensions(size_t chapter, const char *src, unsigned *width, unsigned *height) {
    if (s_epub) return book_epub_image_dimensions(s_epub, chapter, src, width, height);
    if (s_fb2) return book_fb2_image_dimensions(s_fb2, src, width, height);
    if (s_mobi) return book_mobi_image_dimensions(s_mobi, src, width, height);
    return ESP_ERR_NOT_SUPPORTED;
}

#if defined(ESP_PLATFORM) && (!KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER)
esp_err_t book_chapter_png_info(size_t chapter, const char *src, size_t *bytes, unsigned *width, unsigned *height) {
    return s_epub ? book_epub_png_open(s_epub, chapter, src, NULL, bytes, width, height) : ESP_ERR_NOT_SUPPORTED;
}

typedef struct { zip_stream_t *stream; esp_err_t error; } chapter_png_input_t;
static bool chapter_png_read(void *context, uint8_t *out, size_t count) {
    chapter_png_input_t *input = context;
    size_t received = 0;
    input->error = zip_stream_read(input->stream, out, count, &received);
    return input->error == ESP_OK && received == count;
}

esp_err_t book_chapter_png_grayscale(size_t chapter, const char *src, unsigned width, unsigned height, uint8_t *out) {
    if (!s_epub) return ESP_ERR_NOT_SUPPORTED;
    chapter_png_input_t input = {0};
    size_t bytes = 0;
    unsigned source_width, source_height;
    esp_err_t err = book_epub_png_open(s_epub, chapter, src, &input.stream, &bytes, &source_width, &source_height);
    if (err != ESP_OK) return err;
    const bool decoded = book_png_read_grayscale(chapter_png_read, &input, bytes, width, height, out);
    // 读到 ZIP 条目末尾，核验 IEND 后剩余字节和 CRC。/ Drain past IEND to verify the entire ZIP entry.
    uint8_t tail[512];
    size_t received;
    if (decoded) {
        do {
            err = zip_stream_read(input.stream, tail, sizeof(tail), &received);
        } while (err == ESP_OK && received);
    }
    zip_stream_close(input.stream);
    if (input.error != ESP_OK) return input.error;
    if (err != ESP_OK) return err;
    return decoded ? ESP_OK : ESP_FAIL;
}
#endif
#if KIIKO_BOARD_METALIO47

esp_err_t book_suspend_io(void) {
    if (s_epub) return book_epub_suspend_io(s_epub);
    if (!s_book.file || s_io_suspended) return ESP_OK;
    if (fstat(fileno(s_book.file), &s_io_stat)) return ESP_FAIL;
    int result = fclose(s_book.file);
    s_book.file = NULL; s_io_suspended = true;
    return result ? ESP_FAIL : ESP_OK;
}
esp_err_t book_resume_io(void) {
    if (s_epub) return book_epub_resume_io(s_epub);
    if (!s_io_suspended) return ESP_OK;
    FILE *file = fopen(s_io_path, "rb");
    struct stat now;
    if (!file || fstat(fileno(file), &now) || now.st_size != s_io_stat.st_size ||
        now.st_mtime != s_io_stat.st_mtime) {
        if (file) fclose(file);
        return ESP_FAIL;
    }
    s_book.file = file; s_io_suspended = false;
    return ESP_OK;
}
// EPUB恢复由其ZIP对象管理；非空EPUB保守地视为仍需媒体。
// EPUB owns its ZIP state; conservatively require media while that object exists.
bool book_io_pending(void) { return s_io_suspended || s_epub != NULL; }
#else
#endif

uint16_t book_cached_chapter_count(const char *path,uint32_t size,int64_t modified) {
    if(!path)return 0;
    uint16_t count=chapter_summary_read(path,size,modified);if(count)return count;
    const char *ext=strrchr(path,'.');
    if(ext&&!strcasecmp(ext,".epub"))count=book_epub_cached_chapter_count(path,size,modified);
    else if(ext&&!strcasecmp(ext,".txt"))count=book_txt_cached_chapter_count(path,size,modified);
    if(count)chapter_summary_save(path,size,modified,count);
    return count;
}

esp_err_t book_source_search_stream_open(size_t chapter, book_source_search_stream_t **out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    if (!s_epub) return ESP_ERR_NOT_SUPPORTED;
    book_epub_search_t *sc = NULL;
    esp_err_t err = book_epub_search_open(s_epub, chapter, &sc);
    if (err == ESP_OK) *out = (book_source_search_stream_t *)sc;
    return err;
}

int book_source_search_stream_step(book_source_search_stream_t *stream, size_t max_raw_bytes,
                                   book_search_chunk_cb_t cb, void *user, size_t *raw_advanced) {
    if (!stream || !s_epub) {
        if (raw_advanced) *raw_advanced = 0;
        return -1;
    }
    return book_epub_search_step((book_epub_search_t *)stream, max_raw_bytes,
                                 (book_epub_search_cb_t)cb, user, raw_advanced);
}

void book_source_search_stream_close(book_source_search_stream_t *stream) {
    book_epub_search_close((book_epub_search_t *)stream);
}

esp_err_t book_source_search_chapter(size_t chapter, book_search_chunk_cb_t cb, void *user,
                                     size_t *chapter_text_len) {
    if (chapter_text_len) *chapter_text_len = 0;
    if (!cb) return ESP_ERR_INVALID_ARG;
    if (s_epub) return ESP_ERR_NOT_SUPPORTED;
    if (s_fb2 || s_mobi) {
        html_text_t text = {0};
        esp_err_t err = s_fb2 ? book_fb2_load(s_fb2, chapter, &text)
                              : book_mobi_load(s_mobi, chapter, &text);
        if (err == ESP_OK) {
            if (chapter_text_len) *chapter_text_len = text.len;
            if (text.utf8 && text.len) (void)cb(text.utf8, text.len, NULL, 0, 0, text.len, user);
            html_text_free(&text);
        }
        return err;
    }
    return book_txt_search_chapter(&s_book, chapter, cb, user, chapter_text_len);
}

esp_err_t book_source_search_title(size_t chapter, size_t byte_offset, size_t source_offset,
                                   char *buf, size_t cap) {
    if (!buf || !cap) return ESP_ERR_INVALID_ARG;
    buf[0] = 0;
    if (s_epub) return book_epub_search_title(s_epub, chapter, source_offset, buf, cap);
    if (!s_fb2 && !s_mobi && s_book.nav_count) {
        size_t pos = book_txt_nav_position(&s_book, chapter, byte_offset);
        if (pos != SIZE_MAX && book_txt_title(&s_book, pos, true, buf, cap) == ESP_OK && buf[0])
            return ESP_OK;
    }
    if (book_chapter_title(chapter, buf, cap) == ESP_OK && buf[0]) return ESP_OK;
    snprintf(buf, cap, "第 %u 节", (unsigned)chapter + 1);
    return ESP_OK;
}
