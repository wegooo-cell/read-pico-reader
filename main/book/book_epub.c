/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：有界 EPUB 元数据解析；ZIP 和正文解析由独立后端负责。
 * English: Bounded EPUB metadata parsing; separate backends own ZIP and body conversion.
 *
 * 冻结：只读；不解析外部实体；最多 8192 个清单项与章节；累计原始 HTML 字节用于进度。
 * Frozen: Read-only; no external entity resolution; at most 8192 manifest items and chapters; progress uses source HTML bytes.
 * 为兼容图片较多的大 EPUB 扩大清单容量，章节仍保持有界。
 * The manifest capacity grows for image-rich EPUBs while chapter allocation remains bounded.
 * 目录兼容 EPUB 3 的 type/role 标记和无标记单导航；正文编号题头优先并写入索引。
 * Navigation accepts EPUB 3 type/role markers and an unmarked nav; numbered body headings take priority and are cached.
 */
#include "book_epub.h"
#include "book_cover.h"
#include "book_index_cache.h"
#include "zip_reader.h"
#include "ttf_font.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <ctype.h>
#include "book_chapter_lead.h"
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static inline void epub_yield_tick(size_t step) {
    if ((step & 511u) == 511u) vTaskDelay(1);
}
#else
static inline void epub_yield_tick(size_t step) { (void)step; }
#endif

#define EPUB_MANIFEST_MAX 32767
#define EPUB_CHAPTER_MAX 16384
#define EPUB_NAV_MAX 16384
#define EPUB_XML_DEPTH 64
#define EPUB_PATH_CAP 512
#define EPUB_ID_CAP 128
#define EPUB_TITLE_CAP 160
#define EPUB_ENTRY_MAX (4u * 1024u * 1024u)
#define EPUB_PART_THRESHOLD (128u * 1024u)
// 索引载荷格式随标题/锚点池化而变：旧缓存里的定长字段读不出指针，必须整体失效。
// The index payload changed with the title/anchor pooling: fixed fields in an old cache cannot be
// turned back into pointers, so every older cache has to lapse.
// 16：重建曾以正文题头替换正式目录的索引。/ 16: rebuild indexes that replaced authored navigation with body headings.
// 17：保留已核实篇名下的分节顺序。/ 17: preserve verified named entries above numbered sections.
// 18：书前信息与卷页识别共用正文规则。/ 18: align front-matter and volume-page recognition with the reader.
// 19：记录直连图片 spine 项（media_kind）并扩容漫画 EPUB 上限。/ 19: record direct-image spine media_kind and expand comic EPUB bounds.
#define EPUB_CACHE_VERSION 19u
#define EPUB_META_CACHE_VERSION 1u
#define EPUB_CSS_MAX (256u * 1024u)
#define EPUB_CSS_FILE_MAX (128u * 1024u)
#define EPUB_FACE_MAX 8
#define EPUB_FACE_NAME_CAP 96
#define EPUB_FACE_SRC_CAP 256

static const char* TAG = "book_epub";

// 书内自带的字体。family 是样式表里写的名字，也可能是字体文件的文件名主干——
// 很多书只把字体丢进包里而不写 @font-face，那时按主干匹配。
// An embedded face. `family` is either the name a stylesheet declares or the font file's
// stem: plenty of books ship the file without any @font-face, and the stem covers those.
typedef struct {
    char family[EPUB_FACE_NAME_CAP];
    char path[EPUB_PATH_CAP]; ///< ZIP 内路径 / In-zip path
    int zip_index;
    uint8_t slot; ///< 装载后的字体槽，0 表示还没装 / Loaded slot, 0 while not loaded
    bool failed; ///< 装过且失败，不再重试 / Tried and failed, never retried
} epub_face_t;

// 标题与锚点原先各占 160/128 字节的定长数组：3884 章加约 3000 条目录就是 1.5 MB 常驻，
// 而真实标题平均只有三十来字节。现在它们按实际长度放进一个块链表池，条目里只留指针。
// 用块链表而不是一段可 realloc 的缓冲，是因为池一旦搬家，已经发出去的指针就全废了。
// Titles and anchors used to be fixed 160/128-byte arrays: 3884 chapters plus ~3000 TOC entries
// is 1.5 MB resident, while a real title averages about thirty bytes. They now live in a pool of
// fixed blocks, sized to their real length, with entries holding pointers.
// A block chain rather than one realloc-able buffer, because moving the pool would invalidate
// every pointer already handed out.
typedef struct text_block {
    struct text_block* next;
    size_t used, cap;
    char data[];
} text_block_t;

typedef struct {
    int zip_index; ///< ZIP 条目 / ZIP entry
    uint32_t offset; ///< spine 累计原始字节 / Cumulative source bytes in spine
    const char* title; ///< 池内标题 / Title inside the pool
    uint8_t media_kind; ///< 0=XHTML/SVG，1=spine 直接指向图片 / 0=XHTML/SVG, 1=direct image spine item
    bool titled; ///< 已从目录命名 / Named from navigation
    bool nav_titled; ///< 正式 NCX/NAV 指向本章 / Linked by the authored navigation
    bool heading_checked; ///< 缺目录标题时已检查正文 / Body checked for a missing navigation label
    bool toc_visible; ///< 目录选择结果，打开目录时计算 / Visibility calculated when opening the TOC
} chapter_t;
typedef struct {
    uint16_t chapter;
    bool valid, visible;
    uint32_t source_offset; ///< XHTML 起始标签偏移；没有时为 UINT32_MAX / Source tag offset or UINT32_MAX
    const char* title;
    const char* anchor;
} nav_entry_t;
typedef struct epub_parts epub_parts_t;
static void epub_parts_close(epub_parts_t *parts);

struct book_epub {
    zip_reader_t *zip; ///< ZIP 所有权 / ZIP ownership
    epub_parts_t *parts;
    chapter_t *chapters; ///< 按实际章节数分配的 PSRAM 表 / PSRAM table sized to actual spine
    size_t count; ///< 章节数 / Chapter count
    size_t chapter_capacity;
    uint32_t total; ///< 原始 HTML 字节总量 / Total source HTML bytes
    char source_path[EPUB_PATH_CAP]; ///< 延迟目录缓存来源 / Source for lazy navigation cache
    bool headings_dirty; ///< 标题需要写回 / Titles need caching
    bool navigation_ready; ///< 本次打开已筛选目录 / Navigation prepared for this open
    size_t navigation_count; ///< 可见目录条数 / Visible navigation entries
    nav_entry_t *navigation; ///< 独立于 spine 的 NCX/NAV 目录 / Authored TOC, independent of spine
    uint16_t *visible_index; ///< 可见目录位置直接映射 / Direct index for visible navigation
    uint16_t *volume_starts; ///< 可见目录中的卷首 / Volume starts in the visible TOC
    size_t volume_count;
    bool volumes_ready, volume_front_matter;
    size_t authored_count;
    size_t navigation_capacity;
    bool body_scanned; ///< 正文编号标题已检查并缓存 / Numbered body headings already indexed
    epub_face_t *faces; ///< 书内字体表 / Embedded faces
    size_t face_count, face_capacity;
    bool fonts_scanned; ///< 已按文件名扫过包里的字体 / Font files already scanned by name
    bool fonts_enabled; ///< 用户开关，默认开 / User toggle, on by default
    text_block_t* text_blocks; ///< 标题与锚点池 / Pool for titles and anchors
    text_block_t* text_last; ///< 池的尾块 / Tail block of the pool
};
typedef struct {
    uint32_t count;
    uint32_t total;
    uint32_t authored_count;
    uint8_t body_scanned;
} epub_cache_payload_t;
typedef struct {
    char title[256];
    char author[160];
} epub_meta_cache_payload_t;
enum { ITEM_NAV = 1u, ITEM_NCX = 2u, ITEM_HTML = 4u, ITEM_IMAGE = 8u };
typedef struct {
    const char *id; ///< manifest 标识（临时池内） / Manifest identifier inside temporary pool
    int zip_index; ///< 借用 ZIP 条目名称，不为每个项目保存 512 字节路径 / Borrow ZIP name
    uint8_t flags; ///< ITEM_* 媒体用途位掩码 / ITEM_* media role flags
} item_t;
typedef struct { const char *p; size_t n; } span_t;
typedef enum { XML_OPEN, XML_CLOSE, XML_TEXT } xml_kind_t;
typedef struct {
    xml_kind_t kind; ///< token 类型 / Token kind
    span_t name, attrs, text; ///< 输入借用片段 / Borrowed input spans
    size_t depth; ///< 当前元素深度 / Current element depth
    bool empty, cdata; ///< 自闭合及原文段 / Self-closing and literal text
} token_t;
typedef struct {
    const char *p, *end; ///< 输入范围 / Input bounds
    span_t stack[EPUB_XML_DEPTH]; ///< 嵌套名称 / Nested names
    size_t depth; ///< 当前嵌套 / Current nesting
    size_t roots; ///< 根节点数 / Root element count
    bool failed; ///< 解析错误 / Parse error
} xml_t;
static void *psram(size_t n);

/* ---- 标题与锚点池 / Title and anchor pool ---- */

#define TEXT_BLOCK_MIN 4096u

static const char* text_blocks_intern(text_block_t** head, text_block_t** last,
                                      const char* text, size_t len) {
    if (text == NULL) return NULL;
    text_block_t* blk = *last;
    if (blk == NULL || blk->cap - blk->used < len + 1) {
        size_t cap = len + 1 > TEXT_BLOCK_MIN ? len + 1 : TEXT_BLOCK_MIN;
        text_block_t* next = psram(sizeof(*next) + cap);
        if (next == NULL) return NULL;
        next->next = NULL;
        next->used = 0;
        next->cap = cap;
        if (blk != NULL) blk->next = next;
        else *head = next;
        *last = next;
        blk = next;
    }
    char* at = blk->data + blk->used;
    memcpy(at, text, len);
    at[len] = 0;
    blk->used += len + 1;
    return at;
}

static void text_blocks_free(text_block_t** head, text_block_t** last) {
    text_block_t* blk = *head;
    while (blk != NULL) {
        text_block_t* next = blk->next;
        free(blk);
        blk = next;
    }
    *head = NULL;
    *last = NULL;
}

static const char* text_intern(book_epub_t* book, const char* text, size_t len) {
    const char* at = text_blocks_intern(&book->text_blocks, &book->text_last, text, len);
    // 池分配失败时退回一个静态空串：标题在几十处被 strlen/strcmp 直接读，不能是空指针。
    // Falls back to a static empty string if the pool cannot grow: titles are read with
    // strlen/strcmp in dozens of places and must never be null.
    return at != NULL ? at : "";
}

// 定长字段变成指针之后，原先靠 sizeof 兜住的长度要显式截断。
// With fixed fields turned into pointers, the length those sizeof expressions used to bound has
// to be applied explicitly.
static const char* text_intern_cap(book_epub_t* book, const char* text, size_t cap) {
    size_t len = strlen(text);
    if (len > cap - 1) len = cap - 1;
    return text_intern(book, text, len);
}

static void text_pool_free(book_epub_t* book) {
    text_blocks_free(&book->text_blocks, &book->text_last);
}

// 池里的字符串按 uint16 长度加字节写盘；上限就是它替下来的那个定长缓冲。
// A pooled string is written as a uint16 length plus its bytes; the cap is the fixed buffer it
// replaced.
static bool cache_write_text(FILE* cache, const char* text) {
    size_t len = text != NULL ? strlen(text) : 0;
    if (len > EPUB_TITLE_CAP) len = EPUB_TITLE_CAP;
    uint16_t n = (uint16_t)len;
    return fwrite(&n, sizeof(n), 1, cache) == 1 &&
           (len == 0 || fwrite(text, 1, len, cache) == len);
}

static bool cache_read_text(book_epub_t* book, FILE* cache, const char** out) {
    uint16_t n = 0;
    if (fread(&n, sizeof(n), 1, cache) != 1 || n > EPUB_TITLE_CAP) return false;
    char buf[EPUB_TITLE_CAP];
    if (n != 0 && fread(buf, 1, n, cache) != n) return false;
    buf[n] = 0;
    *out = text_intern(book, buf, n);
    return *out != NULL;
}

static bool epub_cache_load(const char* source, book_epub_t* book) {
    char path[112]; book_index_cache_header_t key;
    if (!book_index_cache_prepare(source, "epub", EPUB_CACHE_VERSION, path, sizeof(path), &key)) return false;
    FILE* cache = book_index_cache_open_read(path, &key);
    if (!cache) return false;
    epub_cache_payload_t payload;
    bool ok = fread(&payload, 1, sizeof(payload), cache) == sizeof(payload) &&
        payload.count > 0 && payload.count <= EPUB_CHAPTER_MAX &&
        payload.authored_count <= EPUB_NAV_MAX && payload.body_scanned <= 1;
    // 结构体里的标题现在是指针，不能整块落盘：先读元数据，再按同样的顺序把字符串接回池里。
    // The entry's title is a pointer now and cannot be dumped as a block: read the metadata, then
    // rebind each string into the pool in the same order.
    if (ok) {
        book->chapters = psram(payload.count * sizeof(*book->chapters));
        ok = book->chapters != NULL;
        if (ok) book->chapter_capacity = payload.count;
    }
    for (size_t i = 0; ok && i < payload.count; ++i) {
        chapter_t entry;
        ok = fread(&entry, sizeof(entry), 1, cache) == 1;
        if (!ok) break;
        entry.title = NULL;
        book->chapters[i] = entry;
        ok = cache_read_text(book, cache, &book->chapters[i].title);
    }
    if (ok && payload.authored_count) {
        book->navigation = psram(payload.authored_count * sizeof(*book->navigation));
        ok = book->navigation != NULL;
    }
    for (size_t i = 0; ok && i < payload.authored_count; ++i) {
        nav_entry_t entry;
        ok = fread(&entry, sizeof(entry), 1, cache) == 1;
        if (!ok) break;
        entry.title = NULL;
        entry.anchor = NULL;
        book->navigation[i] = entry;
        ok = cache_read_text(book, cache, &book->navigation[i].title) &&
             cache_read_text(book, cache, &book->navigation[i].anchor);
    }
    if (ok) ok = fgetc(cache) == EOF;
    fclose(cache);
    uint32_t previous = 0;
    for (size_t i = 0; ok && i < payload.count; ++i) {
        chapter_t* chapter = &book->chapters[i];
        ok = chapter->zip_index >= 0 && zip_entry_name(book->zip, chapter->zip_index) &&
            chapter->offset >= previous && chapter->offset <= payload.total &&
            chapter->media_kind <= 1 && chapter->title != NULL;
        previous = chapter->offset;
    }
    for (size_t i = 0; ok && i < payload.authored_count; ++i) {
        nav_entry_t *entry = &book->navigation[i];
        ok = entry->chapter < payload.count &&
             (entry->source_offset == UINT32_MAX ||
              entry->source_offset < zip_entry_size(book->zip, book->chapters[entry->chapter].zip_index)) &&
             entry->title != NULL && entry->anchor != NULL;
    }
    if (!ok) {
        // 损坏或写入中断的索引必须释放两张表；随后才重建正文目录。
        // Release both partially loaded tables before rebuilding a damaged index.
        free(book->navigation); book->navigation = NULL; book->navigation_capacity = 0;
        free(book->chapters); book->chapters = NULL; book->chapter_capacity = 0;
        text_pool_free(book);
        return false;
    }
    book->count = payload.count; book->total = payload.total; book->authored_count = payload.authored_count;
    book->navigation_capacity = payload.authored_count;
    book->body_scanned = payload.body_scanned != 0;
    return true;
}


static bool epub_cache_skip_text(FILE *file) {
    uint16_t n;char bytes[64];
    if(fread(&n,sizeof(n),1,file)!=1||n>EPUB_TITLE_CAP)return false;
    while(n){size_t k=n<sizeof(bytes)?n:sizeof(bytes);if(fread(bytes,1,k,file)!=k)return false;n-=(uint16_t)k;}
    return true;
}
// 不打开ZIP或创建书源；只验证已有索引的有界记录与字符串。
// Do not open ZIP or create a source; validate only bounded records/strings from an existing index.
uint16_t book_epub_cached_chapter_count(const char *source,uint32_t size,int64_t modified) {
    char path[112];book_index_cache_header_t key;
    if(!book_index_cache_prepare_file(source,"epub",EPUB_CACHE_VERSION,size,modified,path,sizeof(path),&key))return 0;
    FILE *cache=book_index_cache_open_read(path,&key);if(!cache)return 0;
    epub_cache_payload_t p={0};
    bool ok=fread(&p,1,sizeof(p),cache)==sizeof(p)&&p.count&&p.count<=EPUB_CHAPTER_MAX&&
        p.authored_count<=EPUB_NAV_MAX&&p.body_scanned<=1;
    uint32_t previous=0;
    for(uint32_t i=0;ok&&i<p.count;++i){
        chapter_t e;ok=fread(&e,sizeof(e),1,cache)==1&&e.zip_index>=0&&e.offset>=previous&&e.offset<=p.total&&e.media_kind<=1;
        if(ok){previous=e.offset;ok=epub_cache_skip_text(cache);}
    }
    for(uint32_t i=0;ok&&i<p.authored_count;++i){
        nav_entry_t e;ok=fread(&e,sizeof(e),1,cache)==1&&e.chapter<p.count&&
            epub_cache_skip_text(cache)&&epub_cache_skip_text(cache);
    }
    ok=ok&&fgetc(cache)==EOF&&!ferror(cache);fclose(cache);
    return ok?(uint16_t)p.count:0;
}

static void epub_cache_save(const char* source, const book_epub_t* book) {
    char path[112], temp[120]; book_index_cache_header_t key;
    if (!book_index_cache_prepare(source, "epub", EPUB_CACHE_VERSION, path, sizeof(path), &key)) return;
    FILE* cache = book_index_cache_open_write(path, &key, temp, sizeof(temp));
    if (!cache) return;
    epub_cache_payload_t payload = {.count = (uint32_t)book->count, .total = book->total,
                                    .authored_count = (uint32_t)book->authored_count,
                                    .body_scanned = book->body_scanned ? 1 : 0};
    bool ok = fwrite(&payload, 1, sizeof(payload), cache) == sizeof(payload);
    for (size_t i = 0; ok && i < book->count; ++i) {
        chapter_t entry = book->chapters[i];
        entry.title = NULL;
        ok = fwrite(&entry, sizeof(entry), 1, cache) == 1 &&
             cache_write_text(cache, book->chapters[i].title);
    }
    for (size_t i = 0; ok && i < book->authored_count; ++i) {
        nav_entry_t entry = book->navigation[i];
        entry.title = NULL;
        entry.anchor = NULL;
        ok = fwrite(&entry, sizeof(entry), 1, cache) == 1 &&
             cache_write_text(cache, book->navigation[i].title) &&
             cache_write_text(cache, book->navigation[i].anchor);
    }
    (void)book_index_cache_finish_write(cache, temp, path, ok);
}

/* ---- XML 边界与实体 / XML bounds and entities ---- */

static void *psram(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
static bool nav_reserve(book_epub_t *book, size_t needed) {
    if (needed <= book->navigation_capacity) return true;
    size_t cap = book->navigation_capacity ? book->navigation_capacity * 2 : 16;
    if (cap < needed) cap = needed;
    if (cap > EPUB_NAV_MAX) cap = EPUB_NAV_MAX;
    nav_entry_t *items = heap_caps_realloc(book->navigation, cap * sizeof(*items),
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!items) return false;
    book->navigation = items; book->navigation_capacity = cap;
    return true;
}
static bool equal(span_t s, const char *text) { return s.n == strlen(text) && !memcmp(s.p, text, s.n); }
static bool local_name(span_t s, const char *name) {
    for (size_t i = 0; i < s.n; ++i) if (s.p[i] == ':') { s.n -= i + 1; s.p += i + 1; break; }
    return equal(s, name);
}
static bool begins(const char *p, const char *end, const char *s) {
    size_t n = strlen(s); return (size_t)(end - p) >= n && !memcmp(p, s, n);
}
static const char *find_end(const char *p, const char *end, const char *marker) {
    size_t n = strlen(marker);
    while ((size_t)(end - p) >= n) { if (!memcmp(p, marker, n)) return p; ++p; }
    return NULL;
}
static bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static bool name_char(char c) { return !space(c) && c != '/' && c != '>' && c != '=' && c != '<' && c != '\'' && c != '"'; }
static size_t utf8_encode(uint32_t cp, char out[4]) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = 0xc0 | (cp >> 6); out[1] = 0x80 | (cp & 63); return 2; }
    if (cp < 0x10000) { out[0] = 0xe0 | (cp >> 12); out[1] = 0x80 | ((cp >> 6) & 63); out[2] = 0x80 | (cp & 63); return 3; }
    out[0] = 0xf0 | (cp >> 18); out[1] = 0x80 | ((cp >> 12) & 63); out[2] = 0x80 | ((cp >> 6) & 63); out[3] = 0x80 | (cp & 63); return 4;
}
static size_t utf8_read(const char *p, size_t n, uint32_t *cp) {
    unsigned char a = (unsigned char)p[0];
    if (a < 0x80) { *cp = a; return 1; }
    size_t count = a >= 0xc2 && a <= 0xdf ? 2 : a >= 0xe0 && a <= 0xef ? 3 : a >= 0xf0 && a <= 0xf4 ? 4 : 0;
    if (!count || count > n) return 0;
    uint32_t value = a & (0x7f >> count);
    for (size_t i = 1; i < count; ++i) {
        unsigned char b = (unsigned char)p[i]; if ((b & 0xc0) != 0x80) return 0;
        value = (value << 6) | (b & 63);
    }
    if ((count == 2 && value < 0x80) || (count == 3 && value < 0x800) || (count == 4 && value < 0x10000) || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return 0;
    *cp = value; return count;
}
static int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static bool entity(span_t s, uint32_t *cp) {
    if (equal(s, "amp")) *cp = '&';
    else if (equal(s, "lt")) *cp = '<';
    else if (equal(s, "gt")) *cp = '>';
    else if (equal(s, "quot")) *cp = '"';
    else if (equal(s, "apos")) *cp = '\'';
    else if (equal(s, "nbsp")) *cp = 160;
    else if (s.n > 1 && s.p[0] == '#') {
        size_t i = 1; unsigned base = 10;
        if (s.p[i] == 'x' || s.p[i] == 'X') { base = 16; ++i; }
        if (i == s.n) return false;
        uint32_t value = 0;
        for (; i < s.n; ++i) {
            int digit = hex(s.p[i]); if (digit < 0 || (unsigned)digit >= base || value > (0x10ffffu - (unsigned)digit) / base) return false;
            value = value * base + (unsigned)digit;
        }
        if (!value || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return false;
        *cp = value;
    } else return false;
    return true;
}
// 属性必须完整容纳；目录标题可在标量边界截断。/ Attributes must fit fully; navigation labels may truncate at scalar boundaries.
static bool decode(span_t s, char *out, size_t cap, bool label, bool literal) {
    size_t used = strlen(out); bool full = false;
    for (size_t i = 0; i < s.n;) {
        uint32_t cp; size_t n;
        if (!literal && s.p[i] == '&') {
            size_t end = i + 1; while (end < s.n && s.p[end] != ';' && end - i < 20) ++end;
            if (end == s.n || s.p[end] != ';' || !entity((span_t){s.p + i + 1, end - i - 1}, &cp)) return false;
            n = end - i + 1;
        } else { n = utf8_read(s.p + i, s.n - i, &cp); if (!n) return false; }
        i += n;
        if (!cp || (cp < 32 && cp != '\n' && cp != '\r' && cp != '\t')) return false;
        if (label && (cp == 160 || cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r')) {
            if (!used || out[used - 1] == ' ') continue;
            cp = ' ';
        }
        char bytes[4]; size_t bytes_n = utf8_encode(cp, bytes);
        if (full || used + bytes_n >= cap) { if (!label) return false; full = true; continue; }
        memcpy(out + used, bytes, bytes_n); used += bytes_n; out[used] = 0;
    }
    return true;
}
static bool attr_next(span_t attrs, size_t *offset, span_t *name, span_t *value) {
    size_t i = *offset; while (i < attrs.n && space(attrs.p[i])) ++i;
    if (i == attrs.n) { *offset = i; return false; }
    size_t start = i; while (i < attrs.n && name_char(attrs.p[i])) ++i;
    if (i == start) { *offset = SIZE_MAX; return false; }
    *name = (span_t){attrs.p + start, i - start};
    while (i < attrs.n && space(attrs.p[i])) ++i;
    if (i == attrs.n || attrs.p[i++] != '=') { *offset = SIZE_MAX; return false; }
    while (i < attrs.n && space(attrs.p[i])) ++i;
    if (i == attrs.n || (attrs.p[i] != '\'' && attrs.p[i] != '"')) { *offset = SIZE_MAX; return false; }
    char quote = attrs.p[i++]; start = i;
    while (i < attrs.n && attrs.p[i] != quote) { if (attrs.p[i] == '<') { *offset = SIZE_MAX; return false; } ++i; }
    if (i == attrs.n) { *offset = SIZE_MAX; return false; }
    *value = (span_t){attrs.p + start, i - start}; *offset = i + 1; return true;
}
static bool attribute(token_t t, const char *wanted, char *out, size_t cap) {
    size_t offset = 0; span_t name, value; bool found = false; out[0] = 0;
    while (attr_next(t.attrs, &offset, &name, &value)) if (equal(name, wanted)) {
        if (found || !decode(value, out, cap, false, false)) return false;
        found = true;
    }
    return offset != SIZE_MAX;
}
static bool xml_next(xml_t *xml, token_t *t) {
    memset(t, 0, sizeof(*t));
    while (xml->p < xml->end && !xml->failed) {
        const char *p = xml->p;
        if (*p != '<') {
            const char *start = p; while (p < xml->end && *p != '<') ++p;
            if (!xml->depth) {
                const char *q = start; while (q < p && space(*q)) ++q;
                if (q != p) break;
            }
            t->kind = XML_TEXT; t->text = (span_t){start, (size_t)(p - start)}; t->depth = xml->depth; xml->p = p; return true;
        }
        if (begins(p, xml->end, "<!--") || begins(p, xml->end, "<?")) {
            bool comment = p[1] == '!'; const char *marker = comment ? "-->" : "?>";
            const char *end = find_end(p + (comment ? 4 : 2), xml->end, marker);
            if (!end) break;
            xml->p = end + strlen(marker); continue;
        }
        if (begins(p, xml->end, "<![CDATA[")) {
            if (!xml->depth) break;
            const char *end = find_end(p + 9, xml->end, "]]>"); if (!end) break;
            t->kind = XML_TEXT; t->cdata = true; t->text = (span_t){p + 9, (size_t)(end - p - 9)}; t->depth = xml->depth; xml->p = end + 3; return true;
        }
        if (begins(p, xml->end, "<!DOCTYPE")) {
            // 跳过声明但从不读取外部 DTD；内部实体也不展开。/ Skip declarations without loading external DTDs or expanding internal entities.
            int brackets = 0; char quote = 0; p += 9;
            while (p < xml->end) {
                char c = *p++;
                if (quote) { if (c == quote) quote = 0; continue; }
                if (c == '\'' || c == '"') quote = c;
                else if (c == '[') ++brackets;
                else if (c == ']') { if (!brackets) break; --brackets; }
                else if (c == '>' && !brackets) { xml->p = p; break; }
            }
            if (xml->p != p || quote || brackets) break;
            continue;
        }
        ++p; bool closing = p < xml->end && *p == '/'; if (closing) ++p;
        const char *name = p; while (p < xml->end && name_char(*p)) ++p;
        if (p == name) break;
        t->name = (span_t){name, (size_t)(p - name)};
        const char *attrs = p; char quote = 0;
        while (p < xml->end) {
            if (quote) { if (*p == quote) quote = 0; }
            else if (*p == '\'' || *p == '"') quote = *p;
            else if (*p == '>') break;
            ++p;
        }
        if (p == xml->end || quote) break;
        const char *end = p; while (end > attrs && space(end[-1])) --end;
        if (end > attrs && end[-1] == '/') { t->empty = true; --end; }
        t->attrs = (span_t){attrs, (size_t)(end - attrs)};
        size_t at = 0; span_t an, av; while (attr_next(t->attrs, &at, &an, &av)) {}
        if (at == SIZE_MAX) break;
        if (closing) {
            if (t->empty || !xml->depth || t->attrs.n) {
                bool only_space = !t->empty && xml->depth;
                for (size_t i = 0; i < t->attrs.n; ++i) if (!space(t->attrs.p[i])) only_space = false;
                if (!only_space) break;
            }
            span_t top = xml->stack[xml->depth - 1];
            if (top.n != t->name.n || memcmp(top.p, t->name.p, top.n)) break;
            t->kind = XML_CLOSE; t->depth = xml->depth; --xml->depth;
        } else {
            if (xml->depth == EPUB_XML_DEPTH) break;
            if (!xml->depth && ++xml->roots != 1) break;
            t->kind = XML_OPEN; t->depth = xml->depth + 1;
            if (!t->empty) xml->stack[xml->depth++] = t->name;
        }
        xml->p = p + 1; return true;
    }
    if (xml->p != xml->end || xml->depth || xml->roots != 1) xml->failed = true;
    return false;
}
static void xml_reader(xml_t *xml, const char *text, size_t n) {
    memset(xml, 0, sizeof(*xml)); xml->p = text; xml->end = text + n;
    if (memchr(text, 0, n)) xml->failed = true;
    if (n >= 3 && !memcmp(text, "\xef\xbb\xbf", 3)) xml->p += 3;
}

/* ---- ZIP 路径及内容 / ZIP paths and content ---- */

static bool resolve_path(const char *base, const char *href, char out[EPUB_PATH_CAP]) {
    char decoded[EPUB_PATH_CAP]; size_t used = 0; bool first_segment = true;
    for (size_t i = 0; href[i] && href[i] != '#'; ++i) {
        unsigned char c = (unsigned char)href[i];
        if (c == '%') {
            if (!href[i + 1] || !href[i + 2]) return false;
            int a = hex(href[i + 1]), b = hex(href[i + 2]); if (a < 0 || b < 0) return false;
            c = (unsigned char)((a << 4) | b); i += 2;
        }
        // 只拒绝首段里的冒号：那位置只可能是协议或盘符。段中是合法的 ZIP 条目名，部分工具
        // 会把章节文件名打散成 `*` 与 `:` 的组合，整本按原规则会解析失败。
        // Only a colon in the first segment is refused: there it can only be a scheme or drive
        // letter. Inside a segment it is a legal ZIP entry name, and some tools scatter chapter
        // names into `*` and `:` patterns that the old rule rejected wholesale.
        if (c == ':' && first_segment) return false;
        if (c == '/') first_segment = false;
        if (c < 32 || c == 127 || c == '\\' || c == '?' || used + 1 >= sizeof(decoded)) return false;
        decoded[used++] = (char)c;
    }
    decoded[used] = 0;
    if (!used) {
        if (href[0] != '#' || !base[0] || strlen(base) >= EPUB_PATH_CAP) return false;
        strcpy(out, base); return true;
    }
    if (decoded[0] == '/') return false;
    size_t length = 0;
    const char *slash = strrchr(base, '/'); if (slash) length = (size_t)(slash - base);
    if (length >= EPUB_PATH_CAP) return false;
    memcpy(out, base, length);
    for (size_t i = 0; decoded[i];) {
        size_t start = i; while (decoded[i] && decoded[i] != '/') ++i;
        size_t n = i - start; if (decoded[i]) ++i;
        if (!n || (n == 1 && decoded[start] == '.')) continue;
        if (n == 2 && decoded[start] == '.' && decoded[start + 1] == '.') {
            if (!length) return false;
            while (length && out[length - 1] != '/') --length;
            if (length) --length;
            continue;
        }
        if (length + (length != 0) + n >= EPUB_PATH_CAP) return false;
        if (length) out[length++] = '/';
        memcpy(out + length, decoded + start, n); length += n;
    }
    out[length] = 0; return length != 0;
}
static esp_err_t load_entry(book_epub_t *book, int index, char **out, size_t *len) {
    *out = NULL; *len = 0;
    if (index < 0) return ESP_ERR_NOT_FOUND;
    size_t n = zip_entry_size(book->zip, index); if (n > EPUB_ENTRY_MAX) return ESP_ERR_INVALID_SIZE;
    char *text = psram(n + 1); if (!text) return ESP_ERR_NO_MEM;
    esp_err_t err = zip_extract(book->zip, index, text, n);
    if (err != ESP_OK) { free(text); return err; }
    text[n] = 0; *out = text; *len = n; return ESP_OK;
}
static bool word(const char *list, const char *needle) {
    size_t n = strlen(needle);
    while (*list) {
        while (space(*list)) ++list;
        const char *start = list; while (*list && !space(*list)) ++list;
        if ((size_t)(list - start) == n && !memcmp(start, needle, n)) return true;
    }
    return false;
}
static int epub_find_zip(const zip_reader_t *zip, const char *path) {
    int idx = zip_find(zip, path);
    return idx >= 0 ? idx : zip_find_ci(zip, path);
}
static bool media_is(const char *media, const char *expected) {
    if (!media || !expected) return false;
    while (space(*media)) ++media;
    size_t n = 0;
    while (media[n] && media[n] != ';' && !space(media[n])) ++n;
    return n == strlen(expected) && !strncasecmp(media, expected, n);
}
static esp_err_t container_path(book_epub_t *book, char out[EPUB_PATH_CAP]) {
    char *text; size_t len; esp_err_t err = load_entry(book, epub_find_zip(book->zip, "META-INF/container.xml"), &text, &len);
    if (err != ESP_OK) return err;
    xml_t xml; xml_reader(&xml, text, len); token_t t; bool found = false, root = false;
    while (xml_next(&xml, &t)) if (t.kind == XML_OPEN) {
        if (t.depth == 1 && local_name(t.name, "container")) root = true;
        if (root && local_name(t.name, "rootfile") && !found) {
            char href[EPUB_PATH_CAP], media[80];
            if (!attribute(t, "full-path", href, sizeof(href)) || !attribute(t, "media-type", media, sizeof(media))) { xml.failed = true; break; }
            if ((!media[0] || media_is(media, "application/oebps-package+xml")) && href[0]) {
                if (!resolve_path("", href, out)) { xml.failed = true; break; } found = true;
            }
        }
    }
    free(text); return !xml.failed && root && found ? ESP_OK : ESP_ERR_INVALID_ARG;
}

/* ---- manifest 与 spine / Manifest and spine ---- */

static uint32_t item_hash(const char *id) {
    uint32_t hash = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)id; *p; ++p)
        hash = (hash ^ *p) * 16777619u;
    return hash;
}
static int item_find(const item_t *items, const uint16_t *slots, size_t mask, const char *id) {
    size_t slot = item_hash(id) & mask;
    while (slots[slot]) {
        int index = slots[slot] - 1;
        if (!strcmp(items[index].id, id)) return index;
        slot = (slot + 1) & mask;
    }
    return -1;
}
static size_t package_child_count(const char *text, size_t len,
                                  const char *section, const char *child) {
    xml_t xml; token_t t; size_t depth = 0, count = 0;
    xml_reader(&xml, text, len);
    while (xml_next(&xml, &t)) {
        if (t.kind == XML_OPEN && local_name(t.name, section)) depth = t.depth;
        if (t.kind == XML_CLOSE && t.depth == depth) depth = 0;
        if (t.kind == XML_OPEN && depth && t.depth == depth + 1 && local_name(t.name, child)) ++count;
    }
    return xml.failed ? 0 : count;
}
static esp_err_t package_parse(book_epub_t *book, const char *opf, char ncx[EPUB_PATH_CAP], char nav[EPUB_PATH_CAP]) {
    char *text; size_t len; esp_err_t err = load_entry(book, epub_find_zip(book->zip, opf), &text, &len);
    if (err != ESP_OK) return err;
    size_t manifest_capacity = package_child_count(text, len, "manifest", "item");
    size_t chapter_capacity = package_child_count(text, len, "spine", "itemref");
    if (!manifest_capacity || manifest_capacity > EPUB_MANIFEST_MAX ||
        !chapter_capacity || chapter_capacity > EPUB_CHAPTER_MAX) {
        free(text); return ESP_ERR_INVALID_SIZE;
    }
    item_t *items = psram(manifest_capacity * sizeof(*items));
    size_t slot_count = 16;
    while (slot_count < manifest_capacity * 2) slot_count *= 2;
    uint16_t *slots = psram(slot_count * sizeof(*slots));
    book->chapters = psram(chapter_capacity * sizeof(*book->chapters));
    if (!items || !slots || !book->chapters) {
        free(items); free(slots); free(text); return ESP_ERR_NO_MEM;
    }
    memset(slots, 0, slot_count * sizeof(*slots));
    memset(book->chapters, 0, chapter_capacity * sizeof(*book->chapters));
    book->chapter_capacity = chapter_capacity;
    text_block_t *id_blocks = NULL, *id_last = NULL;
    size_t count = 0, manifest_depth = 0; bool root = false;
    xml_t xml; xml_reader(&xml, text, len); token_t t;
    while (xml_next(&xml, &t)) {
        if (t.kind == XML_OPEN && t.depth == 1 && local_name(t.name, "package")) root = true;
        if (t.kind == XML_OPEN && local_name(t.name, "manifest")) manifest_depth = t.depth;
        if (t.kind == XML_CLOSE && t.depth == manifest_depth) manifest_depth = 0;
        if (t.kind != XML_OPEN || !manifest_depth || t.depth != manifest_depth + 1 || !local_name(t.name, "item")) continue;
        if (count == manifest_capacity) { err = ESP_ERR_INVALID_SIZE; break; }
        epub_yield_tick(count);
        item_t *item = &items[count]; memset(item, 0, sizeof(*item));
        char id_buf[EPUB_ID_CAP], href[EPUB_PATH_CAP], media[80], properties[256];
        char resolved[EPUB_PATH_CAP];
        if (!attribute(t, "id", id_buf, sizeof(id_buf)) || !attribute(t, "href", href, sizeof(href)) || !attribute(t, "media-type", media, sizeof(media)) || !attribute(t, "properties", properties, sizeof(properties)) || !id_buf[0] || !href[0] || item_find(items, slots, slot_count - 1, id_buf) >= 0 || !resolve_path(opf, href, resolved)) { err = ESP_ERR_INVALID_ARG; break; }
        item->id = text_blocks_intern(&id_blocks, &id_last, id_buf, strlen(id_buf));
        if (!item->id) { err = ESP_ERR_NO_MEM; break; }
        item->zip_index = epub_find_zip(book->zip, resolved);
        if (word(properties, "nav")) item->flags |= ITEM_NAV;
        if (media_is(media, "application/x-dtbncx+xml")) item->flags |= ITEM_NCX;
        if (media_is(media, "application/xhtml+xml") || media_is(media, "text/html") ||
            media_is(media, "image/svg+xml")) item->flags |= ITEM_HTML;
        if (media_is(media, "image/jpeg") || media_is(media, "image/jpg") ||
            media_is(media, "image/png") || media_is(media, "image/webp") ||
            media_is(media, "image/gif")) item->flags |= ITEM_IMAGE;
        size_t slot = item_hash(item->id) & (slot_count - 1);
        while (slots[slot]) slot = (slot + 1) & (slot_count - 1);
        slots[slot] = (uint16_t)(++count);
    }
    if (err == ESP_OK && (xml.failed || !root || !count)) err = ESP_ERR_INVALID_ARG;
    if (err == ESP_OK) {
        for (size_t i = 0; i < count; ++i) {
            const char *name = zip_entry_name(book->zip, items[i].zip_index);
            if (!nav[0] && (items[i].flags & ITEM_NAV) && name) strcpy(nav, name);
            if (!ncx[0] && (items[i].flags & ITEM_NCX) && name) strcpy(ncx, name);
        }
        xml_reader(&xml, text, len); size_t spine_depth = 0; bool seen_spine = false;
        while (xml_next(&xml, &t)) {
            if (t.kind == XML_OPEN && local_name(t.name, "spine")) {
                if (seen_spine) { err = ESP_ERR_INVALID_ARG; break; }
                seen_spine = true; spine_depth = t.depth; char toc[EPUB_ID_CAP] = {0};
                // EPUB3 的目录来自 nav 文档，spine 的 toc 属性可以缺省。
                // EPUB3 navigation comes from the nav document, so the spine toc attribute is optional.
                const bool has_toc = attribute(t, "toc", toc, sizeof(toc));
                int index = has_toc ? item_find(items, slots, slot_count - 1, toc) : -1;
                const char *name = index >= 0 ? zip_entry_name(book->zip, items[index].zip_index) : NULL;
                if (name && (items[index].flags & ITEM_NCX)) strcpy(ncx, name);
            }
            if (t.kind == XML_CLOSE && t.depth == spine_depth) spine_depth = 0;
            if (t.kind != XML_OPEN || !spine_depth || t.depth != spine_depth + 1 || !local_name(t.name, "itemref")) continue;
            if (book->count == book->chapter_capacity) { err = ESP_ERR_INVALID_SIZE; break; }
            epub_yield_tick(book->count);
            char id[EPUB_ID_CAP]; if (!attribute(t, "idref", id, sizeof(id))) { err = ESP_ERR_INVALID_ARG; break; }
            int item_index = item_find(items, slots, slot_count - 1, id);
            if (item_index < 0 || !(items[item_index].flags & (ITEM_HTML | ITEM_IMAGE))) { err = ESP_ERR_NOT_SUPPORTED; break; }
            int entry = items[item_index].zip_index;
            if (entry < 0) { err = ESP_ERR_NOT_FOUND; break; }
            const bool direct_image = (items[item_index].flags & ITEM_IMAGE) != 0 &&
                                      !(items[item_index].flags & ITEM_HTML);
            const size_t max_bytes = direct_image ? ZIP_STREAM_MAX : EPUB_ENTRY_MAX;
            size_t bytes = zip_entry_size(book->zip, entry);
            if (bytes > max_bytes || bytes > UINT32_MAX - book->total) { err = ESP_ERR_INVALID_SIZE; break; }
            chapter_t *chapter = &book->chapters[book->count];
            chapter->zip_index = entry;
            chapter->offset = book->total;
            chapter->media_kind = direct_image ? 1u : 0u;
            // 无名页先留空：目录会命名，正文题头也会补真名；编造的「第 N 节」不再出现。
            // Start unnamed: the TOC and body headings supply real names, and no invented
            // "第 N 节" label ever reaches a page.
            chapter->title = text_intern_cap(book, "", 1);
            book->total += (uint32_t)bytes; ++book->count;
        }
        if (err == ESP_OK && (xml.failed || !book->count)) err = ESP_ERR_INVALID_ARG;
    }
    text_blocks_free(&id_blocks, &id_last);
    free(slots); free(items); free(text); return err;
}

/* ---- NCX 与 EPUB 3 导航 / NCX and EPUB 3 navigation ---- */

static bool front_matter_title(const char *title);
static void assign_title(book_epub_t *book, const int16_t *chapter_by_zip,
                         const char *base, const char *href,
                         char title[EPUB_TITLE_CAP], size_t slot) {
    size_t n = strlen(title); while (n && title[n - 1] == ' ') title[--n] = 0;
    if (!n || !href[0] || slot >= EPUB_NAV_MAX) return;
    char path[EPUB_PATH_CAP]; if (!resolve_path(base, href, path)) return;
    int index = epub_find_zip(book->zip, path); if (index < 0) return;
    size_t first = chapter_by_zip ?
        (chapter_by_zip[index] >= 0 ? (size_t)chapter_by_zip[index] : book->count) : 0;
    for (size_t i = first; i < book->count; ++i) if (book->chapters[i].zip_index == index) {
        nav_entry_t *entry = &book->navigation[slot];
        // href 不带 # 时锚点不会被写；指针字段必须先清空，否则留下的是野指针。
        // An href without a # leaves the anchor unwritten; a pointer field has to start null or
        // it stays wild.
        entry->title = NULL;
        entry->anchor = "";
        const char *fragment = strchr(href, '#');
        entry->chapter = (uint16_t)i;
        entry->title = text_intern_cap(book, title, EPUB_TITLE_CAP);
        if (fragment && fragment[1]) {
            char anchor[EPUB_ID_CAP];
            size_t used = 0;
            for (const char *p = fragment + 1; *p && used + 1 < sizeof(anchor); ++p) {
                if (*p == '%' && p[1] && p[2]) {
                    int a = hex(p[1]), b = hex(p[2]);
                    if (a >= 0 && b >= 0) { anchor[used++] = (char)((a << 4) | b); p += 2; continue; }
                }
                anchor[used++] = *p;
            }
            anchor[used] = 0;
            entry->anchor = text_intern_cap(book, anchor, sizeof(anchor));
        }
        entry->valid = true;
        if (!book->chapters[i].titled ||
            (front_matter_title(book->chapters[i].title) && !front_matter_title(title))) {
            book->chapters[i].title = text_intern_cap(book, title, EPUB_TITLE_CAP);
            book->chapters[i].titled = true;
            book->chapters[i].nav_titled = true;
        }
        return;
    }
}
typedef struct {
    size_t depth, label_depth; ///< 节点与标签深度 / Node and label depths
    size_t slot;
    char href[EPUB_PATH_CAP]; ///< 内容目标 / Content target
    char title[EPUB_TITLE_CAP]; ///< 当前节点标题 / Current node title
} nav_node_t;
static bool nav_is_toc(token_t t) {
    char value[128];
    if (!attribute(t, "epub:type", value, sizeof(value))) return false;
    if (word(value, "toc")) return true;
    if (!attribute(t, "type", value, sizeof(value))) return false;
    if (word(value, "toc")) return true;
    if (!attribute(t, "role", value, sizeof(value))) return false;
    return word(value, "doc-toc");
}
static esp_err_t navigation_parse(book_epub_t *book, const char *path, bool ncx) {
    char *text; size_t len; esp_err_t err = load_entry(book, epub_find_zip(book->zip, path), &text, &len);
    if (err != ESP_OK) return err;
    if (ncx && !book->navigation) {
        // NCX 的节点数可先数出，避免大书目录反复扩容时同时占住新旧两块 PSRAM。
        // Count NCX nodes first to avoid holding old and new PSRAM arrays during growth.
        xml_t scan; token_t node; size_t expected = 0;
        xml_reader(&scan, text, len);
        while (xml_next(&scan, &node))
            if (node.kind == XML_OPEN && local_name(node.name, "navPoint") && ++expected > EPUB_NAV_MAX) break;
        if (!scan.failed && expected && expected <= EPUB_NAV_MAX) {
            book->navigation = psram(expected * sizeof(*book->navigation));
            if (book->navigation) {
                book->navigation_capacity = expected;
                // 标题和锚点现在是指针：没被显式写过的条目必须是空指针而不是野指针。
                // Titles and anchors are pointers now, so entries that never get written must be
                // null rather than wild.
                memset(book->navigation, 0, expected * sizeof(*book->navigation));
            }
        }
    }
    bool explicit_toc = false;
    if (!ncx) {
        xml_t scan; token_t candidate;
        xml_reader(&scan, text, len);
        while (xml_next(&scan, &candidate))
            if (candidate.kind == XML_OPEN && local_name(candidate.name, "nav") && nav_is_toc(candidate))
                explicit_toc = true;
        if (scan.failed) { free(text); return ESP_ERR_INVALID_ARG; }
    }
    nav_node_t *nodes = psram(sizeof(*nodes) * EPUB_XML_DEPTH);
    if (!nodes) { free(text); return ESP_ERR_NO_MEM; }
    size_t zip_count = zip_entry_count(book->zip);
    int16_t *chapter_by_zip = psram(zip_count * sizeof(*chapter_by_zip));
    if (chapter_by_zip) {
        memset(chapter_by_zip, 0xff, zip_count * sizeof(*chapter_by_zip));
        for (size_t i = 0; i < book->count; ++i)
            if (chapter_by_zip[book->chapters[i].zip_index] < 0)
                chapter_by_zip[book->chapters[i].zip_index] = (int16_t)i;
    }
    // Keep the TOC rollback bitmap in PSRAM: this call runs under the UI task.
    // 目录回退位图放在 PSRAM，避免和界面事件栈叠加。
    unsigned char *previously_titled = psram(EPUB_CHAPTER_MAX / 8);
    if (!previously_titled) {
        free(chapter_by_zip); free(nodes); free(text);
        return ESP_ERR_NO_MEM;
    }
    memset(previously_titled, 0, EPUB_CHAPTER_MAX / 8);
    for (size_t i = 0; i < book->count; ++i) if (book->chapters[i].titled) previously_titled[i / 8] |= (unsigned char)(1u << (i % 8));
    size_t original_count = book->authored_count;
    size_t count = 0, toc_depth = 0; bool fallback_used = false;
    xml_t xml; xml_reader(&xml, text, len); token_t t;
    while (xml_next(&xml, &t)) {
        if (!ncx && t.kind == XML_OPEN && local_name(t.name, "nav")) {
            if (!t.empty && (nav_is_toc(t) || (!explicit_toc && !fallback_used))) {
                toc_depth = t.depth;
                if (!explicit_toc) fallback_used = true;
            }
        }
        if (!ncx && t.kind == XML_CLOSE && t.depth == toc_depth) toc_depth = 0;
        bool node_open = t.kind == XML_OPEN && (ncx ? local_name(t.name, "navPoint") : toc_depth && local_name(t.name, "a"));
        if (node_open) {
            if (count == EPUB_XML_DEPTH || book->authored_count == EPUB_NAV_MAX) { xml.failed = true; break; }
            if (!nav_reserve(book, book->authored_count + 1)) { err = ESP_ERR_NO_MEM; break; }
            epub_yield_tick(book->authored_count);
            nav_node_t *node = &nodes[count++]; memset(node, 0, sizeof(*node)); node->depth = t.depth;
            node->slot = book->authored_count++;
            memset(&book->navigation[node->slot], 0, sizeof(*book->navigation));
            book->navigation[node->slot].source_offset = UINT32_MAX;
            if (!ncx) { node->label_depth = t.depth; if (!attribute(t, "href", node->href, sizeof(node->href))) { xml.failed = true; break; } }
            if (t.empty) --count;
            continue;
        }
        if (!count) continue;
        nav_node_t *node = &nodes[count - 1];
        if (ncx && t.kind == XML_OPEN && local_name(t.name, "navLabel")) node->label_depth = t.depth;
        if (t.kind == XML_TEXT && node->label_depth && !decode(t.text, node->title, sizeof(node->title), true, t.cdata)) { xml.failed = true; break; }
        if (ncx && t.kind == XML_OPEN && local_name(t.name, "content")) {
            if (!attribute(t, "src", node->href, sizeof(node->href))) { xml.failed = true; break; }
            assign_title(book, chapter_by_zip, path, node->href, node->title, node->slot);
        }
        if (t.kind == XML_CLOSE && t.depth == node->label_depth) node->label_depth = 0;
        if (t.kind == XML_CLOSE && t.depth == node->depth) {
            assign_title(book, chapter_by_zip, path, node->href, node->title, node->slot); --count;
        }
    }
    if (xml.failed) {
        err = ESP_ERR_INVALID_ARG;
        book->authored_count = original_count;
        // 损坏目录不留下部分命名，确保备用目录可完整接管。/ A broken TOC leaves no partial labels so fallback navigation can take over fully.
        for (size_t i = 0; i < book->count; ++i) if (!(previously_titled[i / 8] & (1u << (i % 8)))) {
            book->chapters[i].titled = false;
            book->chapters[i].nav_titled = false;
            book->chapters[i].title = text_intern_cap(book, "", 1);
        }
    }
    if (err == ESP_OK) {
        size_t write = original_count;
        for (size_t i = original_count; i < book->authored_count; ++i)
            if (book->navigation[i].valid) book->navigation[write++] = book->navigation[i];
        book->authored_count = write;
    }
    free(previously_titled); free(chapter_by_zip); free(nodes); free(text); return err;
}

// 统计正式目录覆盖的正文文件；不完整 NCX 不能仅凭首条有效项屏蔽更完整的 NAV。
// Count distinct spine files referenced by an authored directory. A short NCX must not
// suppress a more complete EPUB 3 NAV just because its first entry was valid.
static size_t navigation_coverage(const book_epub_t *book) {
    uint8_t *covered = psram(EPUB_CHAPTER_MAX / 8);
    if (!covered) return 0;
    memset(covered, 0, EPUB_CHAPTER_MAX / 8);
    size_t count = 0;
    for (size_t i = 0; i < book->authored_count; ++i) {
        const nav_entry_t *entry = &book->navigation[i];
        if (!entry->valid || entry->chapter >= book->count) continue;
        size_t chapter = entry->chapter;
        uint8_t bit = (uint8_t)(1u << (chapter % 8));
        if (!(covered[chapter / 8] & bit)) {
            covered[chapter / 8] |= bit;
            ++count;
        }
    }
    free(covered);
    return count;
}

static size_t navigation_entries_for_chapter(const nav_entry_t *items, size_t count,
                                             uint16_t chapter) {
    size_t found = 0;
    for (size_t i = 0; i < count; ++i)
        if (items[i].valid && items[i].chapter == chapter) ++found;
    return found;
}

static bool navigation_same_target(const nav_entry_t *a, const nav_entry_t *b,
                                   size_t a_chapter_entries, size_t b_chapter_entries) {
    if (a->chapter != b->chapter) return false;
    if (!strcmp(a->anchor, b->anchor)) return true;
    // 若某格式没有锚点，而两边在该文件都只有一条，视作相同章节。
    // One format may omit a fragment for a file containing just one chapter.
    return (!a->anchor[0] || !b->anchor[0]) &&
           a_chapter_entries == 1 && b_chapter_entries == 1;
}

// NAV 提供基本顺序，再按正文顺序插入仅见于 NCX 的目标。
// NAV supplies the book's reading order; retain NCX-only targets in spine order.
static void navigation_merge(book_epub_t *book, book_epub_t *nav_book) {
    nav_entry_t *ncx = book->navigation;
    size_t ncx_count = book->authored_count;
    book->navigation = nav_book->navigation;
    book->authored_count = nav_book->authored_count;
    book->navigation_capacity = nav_book->navigation_capacity;
    nav_book->navigation = NULL;
    nav_book->authored_count = nav_book->navigation_capacity = 0;
    uint16_t *ncx_counts = book->count ? psram(book->count * sizeof(*ncx_counts)) : NULL;
    uint16_t *nav_counts = book->count ? psram(book->count * sizeof(*nav_counts)) : NULL;
    if (ncx_counts && nav_counts) {
        memset(ncx_counts, 0, book->count * sizeof(*ncx_counts));
        memset(nav_counts, 0, book->count * sizeof(*nav_counts));
        for (size_t i = 0; i < ncx_count; ++i)
            if (ncx[i].valid && ncx[i].chapter < book->count && ncx_counts[ncx[i].chapter] < UINT16_MAX)
                ++ncx_counts[ncx[i].chapter];
        for (size_t i = 0; i < book->authored_count; ++i)
            if (book->navigation[i].valid && book->navigation[i].chapter < book->count &&
                nav_counts[book->navigation[i].chapter] < UINT16_MAX)
                ++nav_counts[book->navigation[i].chapter];
    } else {
        free(ncx_counts); free(nav_counts);
        ncx_counts = nav_counts = NULL;
    }
    for (size_t i = 0; i < ncx_count && book->authored_count < EPUB_NAV_MAX; ++i) {
        epub_yield_tick(i);
        const nav_entry_t *candidate = &ncx[i];
        if (!candidate->valid) continue;
        size_t ncx_entries = (ncx_counts && candidate->chapter < book->count)
            ? ncx_counts[candidate->chapter]
            : navigation_entries_for_chapter(ncx, ncx_count, candidate->chapter);
        size_t nav_entries = (nav_counts && candidate->chapter < book->count)
            ? nav_counts[candidate->chapter]
            : navigation_entries_for_chapter(book->navigation, book->authored_count, candidate->chapter);
        bool duplicate = false;
        if (nav_entries > 0) {
            for (size_t j = 0; j < book->authored_count; ++j) {
                if (navigation_same_target(candidate, &book->navigation[j], ncx_entries, nav_entries)) {
                    book->navigation[j] = *candidate;
                    duplicate = true;
                    break;
                }
            }
        }
        if (duplicate) continue;
        if (!nav_reserve(book, book->authored_count + 1)) {
            // 内存不足时保留原 NCX，避免用残缺的合并结果替换它。
            // Keep the original NCX if the union cannot fit in memory.
            free(ncx_counts); free(nav_counts);
            free(book->navigation);
            book->navigation = ncx;
            book->authored_count = ncx_count;
            book->navigation_capacity = ncx_count;
            return;
        }
        size_t at = 0;
        while (at < book->authored_count && book->navigation[at].chapter <= candidate->chapter) ++at;
        memmove(book->navigation + at + 1, book->navigation + at,
                (book->authored_count - at) * sizeof(*book->navigation));
        book->navigation[at] = *candidate;
        ++book->authored_count;
        if (nav_counts && candidate->chapter < book->count && nav_counts[candidate->chapter] < UINT16_MAX)
            ++nav_counts[candidate->chapter];
    }
    free(ncx_counts);
    free(nav_counts);
    free(ncx);
}

/* ---- 后端公共接口 / Backend public interface ---- */

esp_err_t book_epub_open(const char *path, book_epub_t **out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL; if (!path || !*path) return ESP_ERR_INVALID_ARG;
    book_epub_t *book = psram(sizeof(*book)); if (!book) return ESP_ERR_NO_MEM;
    memset(book, 0, sizeof(*book));
    // 内嵌字体默认开启；读设置是阅读页的事，这里只给默认值。
    // Embedded faces are on by default; reading the setting is the reader page's job.
    book->fonts_enabled = true;
    if (strlen(path) < sizeof(book->source_path)) strcpy(book->source_path, path);
    char (*paths)[EPUB_PATH_CAP] = psram(3 * EPUB_PATH_CAP);
    if (!paths) { free(book); return ESP_ERR_NO_MEM; }
    memset(paths, 0, 3 * EPUB_PATH_CAP);
    char *opf = paths[0], *ncx = paths[1], *nav = paths[2];
    esp_err_t err = zip_open(path, &book->zip);
    if (err == ESP_OK && epub_cache_load(path, book)) {
        free(paths);
        *out = book;
        return ESP_OK;
    }
    if (err == ESP_OK) err = container_path(book, opf);
    if (err == ESP_OK) err = package_parse(book, opf, ncx, nav);
    if (err == ESP_OK) {
        // NCX 有缺项时补入 NAV 的有效目标；两者都不可用时按 spine 生成备用目录。
        // Complete a partial NCX from NAV; spine remains the fallback.
        if (ncx[0]) (void)navigation_parse(book, ncx, true);
        if (nav[0] && !book->authored_count) (void)navigation_parse(book, nav, false);
        // 小书也核对同一正文文件内的多个锚点；大书仅在 NCX 缺正文文件时额外解析 NAV。
        // Check intra-file anchors for small books; avoid a second full TOC parse on large complete books.
        else if (nav[0] && (book->count <= 256 || navigation_coverage(book) < book->count)) {
            book_epub_t *nav_book = psram(sizeof(*nav_book));
            if (nav_book) {
                memset(nav_book, 0, sizeof(*nav_book));
                nav_book->zip = book->zip;
                nav_book->chapters = book->chapters;
                nav_book->count = book->count;
                // 标题要写进主书的池：nav_book 合并之后就被丢掉，它自己池里的字符串会跟着悬空。
                // Titles go into the main book's pool: nav_book is dropped right after the merge
                // and strings in a pool of its own would dangle with it.
                nav_book->text_blocks = book->text_blocks;
                nav_book->text_last = book->text_last;
                esp_err_t nav_err = navigation_parse(nav_book, nav, false);
                if (nav_err == ESP_OK && nav_book->authored_count)
                    navigation_merge(book, nav_book);
                // 解析可能推进了池的尾块，两个指针都要还回主书。
                // Parsing may have advanced the pool's tail, so both pointers go back.
                book->text_blocks = nav_book->text_blocks;
                book->text_last = nav_book->text_last;
                free(nav_book->navigation);
                free(nav_book);
            }
        }
        if (book->navigation) {
            if (!book->authored_count) { free(book->navigation); book->navigation = NULL; book->navigation_capacity = 0; }
            else {
                nav_entry_t *compact = heap_caps_realloc(book->navigation,
                    book->authored_count * sizeof(*book->navigation), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (compact) { book->navigation = compact; book->navigation_capacity = book->authored_count; }
            }
        }
        epub_cache_save(path, book);
    }
    free(paths);
    if (err != ESP_OK) { book_epub_close(book); return err; }
    *out = book; return ESP_OK;
}
void book_epub_close(book_epub_t *book) {
    if (!book) return;
    epub_parts_close(book->parts);
    if (book->headings_dirty && book->source_path[0]) epub_cache_save(book->source_path, book);
    // 书内字体装在全局槽里，关书必须还回去，否则下一本书会读到上一本的字形。
    // Embedded faces live in global slots: closing the book must hand them back, or the next
    // book would read the previous one's glyphs.
    if (book->face_count) ttf_font_close_embedded();
    text_pool_free(book);
    zip_close(book->zip); free(book->visible_index); free(book->navigation); free(book->volume_starts);
    free(book->chapters); free(book->faces); free(book);
}
// 书内字体装在全局字体槽里，换书由阅读页自己收尾；缺省的 close 也还回去。
// Embedded faces live in global font slots; the reader page closes the old book first, and
// the default close hands them back as well.
void book_epub_set_fonts_enabled(book_epub_t *book, bool on) {
    if (book) book->fonts_enabled = on;
}
size_t book_epub_chapter_count(const book_epub_t *book) { return book ? book->count : 0; }
bool book_epub_chapter_windowed(const book_epub_t *book, size_t index) {
    return book && index < book->count && !book->chapters[index].media_kind &&
           zip_entry_size(book->zip, book->chapters[index].zip_index) > EPUB_PART_THRESHOLD;
}
// 目录缺项时只解析当前可见章节的标题，不在开书时解压所有章节。
// Resolve missing navigation labels lazily so opening a large book remains fast.
static void chapter_heading(book_epub_t *book, size_t i) {
    chapter_t *chapter = &book->chapters[i];
    if (chapter->titled || chapter->heading_checked) return;
    chapter->heading_checked = true;
    if (chapter->media_kind) return;
    size_t len = zip_entry_size(book->zip, chapter->zip_index);
    if (len > 16384) len = 16384;
    if (!len) return;
    char *html = psram(len + 1);
    if (!html) return;
    if (zip_extract_prefix(book->zip, chapter->zip_index, html, len) != ESP_OK) {
        free(html);
        return;
    }
    html[len] = 0;
    const char *end = html + len;
    const char *at = html;
    while (at < end && *at) {
        const char *open = memchr(at, '<', (size_t)(end - at));
        if (!open || end - open < 4) break;
        if ((open[1] == 'h' || open[1] == 'H') && open[2] >= '1' && open[2] <= '3' &&
            (space(open[3]) || open[3] == '>')) {
            const char *body = memchr(open + 3, '>', (size_t)(end - open - 3));
            if (!body) break;
            ++body;
            char title[EPUB_TITLE_CAP] = "";
            const char *cursor = body;
            while (cursor < end && (size_t)(cursor - body) < 1024) {
                const char *tag = memchr(cursor, '<', (size_t)(end - cursor));
                if (!tag) break;
                if (!decode((span_t){cursor, (size_t)(tag - cursor)}, title, sizeof(title), true, false)) break;
                if (end - tag >= 4 && tag[1] == '/' && (tag[2] == 'h' || tag[2] == 'H') && tag[3] == open[2]) {
                    size_t n = strlen(title);
                    while (n && title[n - 1] == ' ') title[--n] = 0;
                    if (n) { chapter->title = text_intern_cap(book, title, EPUB_TITLE_CAP); chapter->titled = true; book->headings_dirty = true; }
                    break;
                }
                cursor = memchr(tag, '>', (size_t)(end - tag));
                if (!cursor) break;
                ++cursor;
            }
            if (chapter->titled) break;
        }
        at = open + 1;
    }
    free(html);
}

static bool front_matter_title(const char *title) {
    // 标题字段是指针：目录里没被写过的条目留的是空指针，这里先兜住。
    // The title field is a pointer now, and entries the parser never touched keep a null one.
    if (title == NULL) return false;
    if (chapter_label_auxiliary(title)) return true;
    static const char *const chinese[] = {
        "封面", "扉页", "书名页", "版权", "出版信息", "出版社", "作者信息",
        "作者简介", "关于作者", "图书信息", "书籍信息", "制作信息", NULL
    };
    static const char *const english[] = {
        "cover", "title page", "copyright", "publisher", "publication information",
        "about the author", "author information", "imprint", "colophon", NULL
    };
    while (*title == ' ' || *title == '\t') ++title;
    if (!strcmp(title, "目录") || !strcmp(title, "目次") || !strcmp(title, "简介") ||
        !strcmp(title, "内容简介") || !strcasecmp(title, "contents") ||
        !strcasecmp(title, "table of contents")) return true;
    if (!strcmp(title, "作者") || !strcmp(title, "出版") || !strcmp(title, "出版者")) return true;
    for (int i = 0; chinese[i]; ++i)
        if (!strncmp(title, chinese[i], strlen(chinese[i]))) return true;
    for (int i = 0; english[i]; ++i)
        if (!strncasecmp(title, english[i], strlen(english[i]))) return true;
    return false;
}

static bool front_matter_path(const char *path) {
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    static const char *const names[] = {
        "cover", "front", "titlepage", "copyright", "publisher", "imprint",
        "colophon", "bookinfo", "authorinfo", "metadata", "toc.", "nav.", "contents.",
        "preface.", "foreword.", "dedication.", NULL
    };
    for (int i = 0; names[i]; ++i)
        if (!strncasecmp(name, names[i], strlen(names[i]))) return true;
    return false;
}

static bool numbered_chapter_title(const char *title) {
    return chapter_label_parse(title, true).kind != CHAPTER_LABEL_NONE;
}

typedef struct {
    nav_entry_t *items;
    size_t count, capacity;
    // 正文标题扫描是临时的，它的字符串用一块自己的池，扫完随表一起释放。
    // The body-heading scan is temporary, so its strings get a pool of their own that is
    // released with the table.
    text_block_t *text_blocks, *text_last;
} body_headings_t;

static bool block_title(const html_text_t *text, size_t i, char title[EPUB_TITLE_CAP]) {
    const blk_t *block = &text->blocks[i];
    if (block->image >= 0 || !block->len || block->len >= EPUB_TITLE_CAP) return false;
    memcpy(title, text->utf8 + block->offset, block->len);
    title[block->len] = 0;
    return true;
}

static bool authored_body_title(const book_epub_t *book, size_t chapter, const char *title,
                                size_t first, size_t last) {
    for (size_t i = first; i < last; ++i) {
        const nav_entry_t *entry = &book->navigation[i];
        if (entry->valid && entry->chapter == chapter && !front_matter_title(entry->title) &&
            epub_chapter_name_equal(entry->title, title)) return true;
    }
    return false;
}

// 连续的目录条目没有正文；副题可以紧跟章名，图片也可以位于正文开头。
// A list of TOC labels has no following body; allow a subtitle or illustration before chapter text.
static bool body_follows(const html_text_t *text, size_t i, const char *original) {
    bool consecutive = true;
    for (size_t j = i + 1; j < text->count && j - i <= 32; ++j) {
        const blk_t *block = &text->blocks[j];
        if (block->auxiliary || block->linked) return false;
        if (block->image >= 0) { consecutive = false; continue; }
        char title[EPUB_TITLE_CAP];
        bool short_text = block_title(text, j, title);
        if (consecutive && short_text && chapter_label_repeats(original, title, block->heading))
            continue;
        consecutive = false;
        if (short_text && front_matter_title(title)) return false;
        if (short_text) {
            chapter_label_t candidate = chapter_label_parse(title, block->heading);
            if (candidate.kind && (candidate.kind != CHAPTER_LABEL_BARE || block->heading)) return false;
        }
        if (block->heading_level) continue;
        // 空白段不算正文；其余长度不作限制，兼容短诗及很短的章节。
        // Ignore whitespace-only blocks without imposing a minimum prose length.
        const char *p = text->utf8 + block->offset;
        for (size_t k = 0; k < block->len; ++k)
            if (!space(p[k]) && p[k] != '\f') return true;
    }
    return false;
}

static void chapter_breaks_prepare(book_epub_t *book, size_t chapter, html_text_t *text) {
    const char *path = zip_entry_name(book->zip, book->chapters[chapter].zip_index);
    if (front_matter_path(path)) return;
    size_t first = book->authored_count, last = 0;
    for (size_t i = 0; i < book->authored_count; ++i) {
        if (!book->navigation[i].valid || book->navigation[i].chapter != chapter) continue;
        if (first == book->authored_count) first = i;
        last = i + 1;
    }
    uint8_t main_level = 0;
    for (size_t i = 0; i < text->count; ++i) {
        blk_t *block = &text->blocks[i];
        // Disabling the book's fonts also allows reader styling on chapter headings.
        // CSS metrics remain available for the rest of the book.
        if (!book->fonts_enabled) block->authored_heading_layout = false;
        char title[EPUB_TITLE_CAP];
        if (block->linked || block->auxiliary || !block->heading_level || block->heading_level > 2 ||
            !block_title(text, i, title) || front_matter_title(title) || !body_follows(text, i, title)) continue;
        if (chapter_label_parse(title, true).kind == CHAPTER_LABEL_VOLUME) continue;
        if (!main_level || block->heading_level < main_level) main_level = block->heading_level;
    }
    uint8_t auxiliary_level = 0;
    bool seen_prose = false;
    for (size_t i = 0; i < text->count; ++i) {
        blk_t *block = &text->blocks[i]; char title[EPUB_TITLE_CAP];
        if (block->repeated_heading || block->heading_subtitle || block->auxiliary || block->linked || block->image >= 0) continue;
        if (!block_title(text, i, title)) { seen_prose = true; continue; }
        if (block->heading_level && !block->auxiliary && front_matter_title(title)) auxiliary_level = block->heading_level;
        if (front_matter_title(title)) continue;
        chapter_label_t label = chapter_label_parse(title, block->heading);
        bool bare_in_prose = label.kind == CHAPTER_LABEL_BARE && !block->heading &&
                             block->align != 1 && seen_prose;
        bool numbered = label.kind && !bare_in_prose;
        if (!block->heading && !numbered) seen_prose = true;
        const bool volume = label.kind == CHAPTER_LABEL_VOLUME &&
            (block->heading || authored_body_title(book, chapter, title, first, last));
        if (!volume && !body_follows(text, i, title)) continue;
        bool primary = main_level && block->heading_level == main_level;
        // 介绍/目录后的普通编号列表不能仅靠文字脱离书前区；正式正文题头可开始新章。
        // A numbered list after front matter cannot escape it by label alone; a body heading can.
        const bool nav_title = authored_body_title(book, chapter, title, first, last);
        // 正式章名下的数字/节号只是小节，不能再次套章首样式并强制分页。
        // Bare-number/section headings below the main chapter level remain subsections without forced chapter pages.
        if (main_level && block->heading_level > main_level &&
            (label.kind == CHAPTER_LABEL_BARE || label.kind == CHAPTER_LABEL_SECTION)) continue;
        if (auxiliary_level && block->heading_level > auxiliary_level && nav_title) {
            bool repeated_later = false;
            for (size_t j = i + 1; j < text->count; ++j) {
                char later[EPUB_TITLE_CAP];
                const blk_t *candidate = &text->blocks[j];
                if (candidate->heading && !candidate->auxiliary && !candidate->linked &&
                    block_title(text,j,later) && epub_chapter_name_equal(title,later)) {
                    repeated_later = true;
                    break;
                }
            }
            // 目录/序言内的同名小节不能抢占后面正式章节的名字。
            // A front-matter subsection cannot claim a later body chapter's matching title.
            if (repeated_later) continue;
        }
        if (auxiliary_level && (!block->heading_level ||
            (block->heading_level > auxiliary_level && !nav_title &&
             (!numbered || label.kind == CHAPTER_LABEL_BARE)))) continue;
        bool authored = !numbered && nav_title;
        // 章号和章名分成相邻两块时只在章号前分页，避免把题头拆成两页。
        // A chapter number followed by its title needs one break, not two title-only pages.
        if (i && text->blocks[i - 1].chapter_start && !text->blocks[i - 1].volume_start &&
            (!numbered || label.kind == CHAPTER_LABEL_BARE)) continue;
        if (numbered || authored || (primary && !last)) {
            block->chapter_start = true;
            block->volume_start = volume;
            blk_t *next_title = i + 1 < text->count ? &text->blocks[i + 1] : NULL;
            char subtitle[EPUB_TITLE_CAP];
            const bool paired = numbered && !*label.subtitle && next_title && next_title->heading &&
                !next_title->auxiliary && !next_title->linked &&
                block_title(text, i + 1, subtitle) && !front_matter_title(subtitle) &&
                !chapter_label_parse(subtitle, true).kind &&
                !chapter_label_repeats(title, subtitle, next_title->heading);
            const bool styled_subtitle = paired && next_title->authored_heading_layout;
            const bool opening_art = book->fonts_enabled && !seen_prose && i &&
                text->blocks[i - 1].image >= 0 && !text->blocks[i - 1].auxiliary;
            if (!block->authored_heading_layout && !styled_subtitle && !opening_art) {
                block->reader_heading = BOOK_HEADING_EPUB;
                // 相邻章号/卷号与副题合排，不能留一份普通大字再重复显示。
                // Compose an adjacent subtitle with its number instead of leaving another native heading behind.
                if (paired) next_title->heading_subtitle = true;
            }
            auxiliary_level = 0;
            for (size_t j = i + 1; j < text->count && j - i <= 4; ++j) {
                blk_t *next = &text->blocks[j];
                char candidate[EPUB_TITLE_CAP];
                if (next->linked || next->auxiliary || !block_title(text, j, candidate) ||
                    !chapter_label_repeats(title, candidate, next->heading)) break;
                next->repeated_heading = true;
            }
        }
    }
}

static bool auxiliary_xml(token_t t) {
    if (local_name(t.name, "nav")) return true;
    char value[160];
    static const char *const attrs[] = {"epub:type", "type", "role", "id", "class"};
    static const char *const types[] = {"toc", "contents", "doc-toc", "copyright", "doc-copyright",
        "titlepage", "cover", "frontmatter", "colophon", "imprint", "dedication", "abstract",
        "preface", "foreword", "introduction", "doc-preface", "doc-foreword", "doc-introduction"};
    for (size_t a = 0; a < sizeof(attrs) / sizeof(attrs[0]); ++a) {
        if (!attribute(t, attrs[a], value, sizeof(value))) continue;
        for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i)
            if (word(value, types[i])) return true;
    }
    return false;
}

static bool body_heading_add(body_headings_t *found, size_t chapter, size_t source_offset,
                             const char *title) {
    if (found->count == EPUB_NAV_MAX) return false;
    if (found->count) {
        const nav_entry_t *last = &found->items[found->count - 1];
        if (last->chapter == chapter && !strcmp(last->title, title) &&
            source_offset >= last->source_offset && source_offset - last->source_offset < 1024)
            return true;
    }
    if (found->count == found->capacity) {
        size_t cap = found->capacity ? found->capacity * 2 : 16;
        if (cap > EPUB_NAV_MAX) cap = EPUB_NAV_MAX;
        nav_entry_t *items = heap_caps_realloc(found->items, cap * sizeof(*items),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!items) return false;
        found->items = items; found->capacity = cap;
    }
    nav_entry_t *entry = &found->items[found->count++];
    memset(entry, 0, sizeof(*entry));
    entry->chapter = (uint16_t)chapter;
    entry->source_offset = (uint32_t)source_offset;
    entry->anchor = "";
    entry->valid = true;
    entry->title = text_blocks_intern(&found->text_blocks, &found->text_last,
                                      title, strlen(title));
    if (entry->title == NULL) { --found->count; return false; }
    return true;
}

static bool body_headings_scan(book_epub_t *book, body_headings_t *found) {
    for (size_t chapter = 0; chapter < book->count; ++chapter) {
        if (book->chapters[chapter].media_kind) continue;
        const char *chapter_path = zip_entry_name(book->zip, book->chapters[chapter].zip_index);
        const char *name = strrchr(chapter_path, '/');
        name = name ? name + 1 : chapter_path;
        if (front_matter_path(name)) continue;
        char *html = NULL; size_t length = 0;
        if (load_entry(book, book->chapters[chapter].zip_index, &html, &length) != ESP_OK) return false;
        size_t before = found->count;
        xml_t xml; token_t t;
        xml_reader(&xml, html, length);
        size_t skipped = 0, candidate = 0, source_offset = 0;
        bool strong = false, label_ok = true, auxiliary_section = false, pending_strong = false;
        bool plain_text = false, seen_prose = false;
        size_t pending_offset = 0, link_depth = 0;
        char pending_title[EPUB_TITLE_CAP] = "";
        char title[EPUB_TITLE_CAP] = "";
        while (xml_next(&xml, &t)) {
            if (t.kind == XML_CLOSE && t.depth == link_depth) link_depth = 0;
            if (t.kind == XML_OPEN && (local_name(t.name, "head") ||
                local_name(t.name, "script") || local_name(t.name, "style") ||
                auxiliary_xml(t))) {
                if (!skipped && !t.empty) skipped = t.depth;
            }
            if (skipped) {
                if (t.kind == XML_CLOSE && t.depth == skipped) skipped = 0;
                continue;
            }
            if (t.kind == XML_OPEN && !candidate && !t.empty) {
                bool heading = local_name(t.name, "h1") || local_name(t.name, "h2") ||
                               local_name(t.name, "h3") || local_name(t.name, "h4");
                bool paragraph = local_name(t.name, "p");
                if (heading || paragraph) {
                    candidate = t.depth; strong = heading; label_ok = true; plain_text = false; link_depth = 0;
                    source_offset = (size_t)(t.name.p - html - 1); title[0] = 0;
                }
            } else if (candidate && t.kind == XML_OPEN && local_name(t.name, "a")) {
                size_t offset = 0; span_t key, value;
                while (attr_next(t.attrs, &offset, &key, &value))
                    if (equal(key, "href") && value.n) { label_ok = false; link_depth = t.depth; }
            } else if (candidate && t.kind == XML_TEXT && t.depth >= candidate) {
                if (!link_depth) for (size_t i = 0; i < t.text.n; ++i)
                    if (!space(t.text.p[i])) { plain_text = true; break; }
                if (label_ok) label_ok = decode(t.text, title, sizeof(title), true, t.cdata);
            } else if (candidate && t.kind == XML_CLOSE && t.depth == candidate) {
                size_t n = strlen(title);
                while (n && title[n - 1] == ' ') title[--n] = 0;
                if (strong && front_matter_title(title)) {
                    auxiliary_section = true;
                    pending_title[0] = 0;
                }
                chapter_label_t label = label_ok ? chapter_label_parse(title, strong) : (chapter_label_t){0};
                const chapter_t *spine = &book->chapters[chapter];
                if (strong && label_ok && !label.kind && spine->nav_titled &&
                    epub_chapter_name_equal(spine->title, title))
                    seen_prose = true;
                bool numbered = label.kind && (strong || strlen(title) <= 96) &&
                    (label.kind != CHAPTER_LABEL_BARE || strong || !seen_prose);
                // 编号列表本身不够：等到随后出现正文才收录，连续编号目录项不会互相作证。
                // Wait for following prose; consecutive numbered TOC labels cannot validate each other.
                if (pending_title[0] && label_ok && chapter_label_repeats(pending_title, title, strong)) {
                    pending_strong |= strong;
                } else if (numbered) {
                    chapter_label_t pending = chapter_label_parse(pending_title, pending_strong);
                    if (pending.kind == CHAPTER_LABEL_VOLUME && pending_strong &&
                        label.kind != CHAPTER_LABEL_VOLUME && strong && !auxiliary_section &&
                        !body_heading_add(found, chapter, pending_offset, pending_title)) {
                        free(html); return false;
                    }
                    pending_title[0] = 0;
                    if (strong || !auxiliary_section) {
                        strcpy(pending_title, title);
                        pending_offset = source_offset;
                        pending_strong = strong;
                    }
                } else if (!strong && plain_text && !front_matter_title(title)) {
                    seen_prose = true;
                    if (pending_title[0] && (!auxiliary_section || pending_strong)) {
                        if (!body_heading_add(found, chapter, pending_offset, pending_title)) {
                            free(html); return false;
                        }
                        auxiliary_section = false;
                    }
                    pending_title[0] = 0;
                } else if (!label_ok) {
                    pending_title[0] = 0;
                }
                candidate = 0;
            }
        }
        if (xml.failed) found->count = before;
        free(html);
    }
    return true;
}

static void body_headings_prepare(book_epub_t *book) {
    if (book->body_scanned) return;
    // 大书（含数百上千页漫画）不在首次进入阅读/目录前同步解压全书章节，避免阻塞和看门狗复位。
    // Never inflate hundreds or thousands of chapters synchronously on large books/comics.
    if (book->count > 256) return;
    for (size_t i = 0; i < book->count; ++i)
        if (!book->chapters[i].media_kind &&
            zip_entry_size(book->zip, book->chapters[i].zip_index) > EPUB_PART_THRESHOLD) return;
    body_headings_t found = {0};
    if (!body_headings_scan(book, &found)) {
        free(found.items);
        text_blocks_free(&found.text_blocks, &found.text_last);
        return;
    }
    size_t authored_visible = 0;
    size_t matched = 0, matched_numbers = 0, cursor = 0;
    bool authored_volumes = false;
    for (size_t i = 0; i < book->authored_count; ++i) {
        const nav_entry_t *entry = &book->navigation[i];
        if (!entry->valid || front_matter_title(entry->title)) continue;
        ++authored_visible;
        chapter_label_t label = chapter_label_parse(entry->title, true);
        if (label.kind == CHAPTER_LABEL_VOLUME) authored_volumes = true;
        while (cursor < found.count && found.items[cursor].chapter < entry->chapter) ++cursor;
        for (size_t j = cursor; j < found.count && found.items[j].chapter == entry->chapter; ++j) {
            const char *body = found.items[j].title;
            if (chapter_label_repeats(entry->title, body, true) ||
                chapter_label_repeats(body, entry->title, true)) {
                ++matched;
                if (label.kind) ++matched_numbers;
                cursor = j + 1;
                break;
            }
        }
    }
    // 正文扫描只采编号题头，原目录还可能含后记或附录。编号与目标已互相印证时保留原目录。
    // The body scan only collects numbered headings. Once corroborated, retain authored links and extra entries.
    bool keep_authored = authored_volumes ||
        (authored_visible && (matched == found.count ||
         (matched_numbers >= 2 && found.count <= authored_visible && matched * 4 >= found.count * 3)));
    for (size_t i = 0; i < found.count; ++i) {
        nav_entry_t *entry = &found.items[i];
        chapter_t *chapter = &book->chapters[entry->chapter];
        if ((keep_authored && chapter->nav_titled) || (i && found.items[i - 1].chapter == entry->chapter))
            continue;
        chapter->title = text_intern_cap(book, entry->title, EPUB_TITLE_CAP);
        chapter->titled = true;
        chapter->heading_checked = true;
    }
    size_t reference = authored_visible ? authored_visible : book->count;
    bool prefer_body = !keep_authored && found.count &&
        (found.count >= 2 || reference <= 1) &&
        found.count >= authored_visible && found.count * 4 >= reference * 3;
    if (prefer_body) {
        free(book->navigation);
        book->navigation = found.items;
        book->authored_count = found.count;
        book->navigation_capacity = found.capacity;
        found.items = NULL;
        // 池跟着条目一起交给主书：条目的标题指着这些块，池留在这里被释放就全悬空了。
        // The pool goes with the entries: their titles point into these blocks, and freeing the
        // pool here would dangle every one of them.
        if (found.text_blocks != NULL) {
            if (book->text_last != NULL) book->text_last->next = found.text_blocks;
            else book->text_blocks = found.text_blocks;
            book->text_last = found.text_last;
            found.text_blocks = NULL;
            found.text_last = NULL;
        }
    } else if (!keep_authored && book->authored_count && found.count) {
        unsigned char *used = psram(EPUB_NAV_MAX / 8);
        if (used) {
            memset(used, 0, EPUB_NAV_MAX / 8);
            for (size_t j = 0; j < found.count; ++j) {
                for (size_t i = 0; i < book->authored_count; ++i) {
                    nav_entry_t *entry = &book->navigation[i];
                    if (entry->chapter != found.items[j].chapter ||
                        front_matter_title(entry->title) || used[i / 8] & (1u << (i % 8))) continue;
                    if (strcmp(entry->title, found.items[j].title)) {
                        entry->title = text_intern_cap(book, found.items[j].title, EPUB_TITLE_CAP);
                        entry->source_offset = found.items[j].source_offset;
                        entry->anchor = text_intern_cap(book, "", EPUB_ID_CAP);
                    }
                    used[i / 8] |= (unsigned char)(1u << (i % 8));
                    break;
                }
            }
            free(used);
        }
    }
    free(found.items);
    text_blocks_free(&found.text_blocks, &found.text_last);
    book->body_scanned = true;
    if (book->source_path[0]) epub_cache_save(book->source_path, book);
}

static void navigation_prepare(book_epub_t *book) {
    if (!book || book->navigation_ready) return;
    body_headings_prepare(book);
    bool authored = book->authored_count != 0;
    size_t capacity = authored ? book->authored_count : book->count;
    book->visible_index = psram(capacity * sizeof(*book->visible_index));
    if (authored) {
        for (size_t i = 0; i < book->authored_count; ++i) {
            nav_entry_t *entry = &book->navigation[i];
            entry->visible = entry->valid && !front_matter_title(entry->title);
            if (entry->visible) {
                if (book->visible_index) book->visible_index[book->navigation_count] = (uint16_t)i;
                ++book->navigation_count;
            }
        }
        book->navigation_ready = true;
        return;
    }
    bool reached_chapters = false;
    for (size_t i = 0; i < book->count; ++i) {
        chapter_t *chapter = &book->chapters[i];
        // 无正式目录时仅检查书前少量正文题头，避免打开大 EPUB 时解压全部章节。
        // With no authored TOC, inspect only early headings instead of inflating every chapter.
        if (!authored && !reached_chapters && i < 6 && !chapter->titled) chapter_heading(book, i);
        bool front = front_matter_title(chapter->title) ||
                     (!chapter->titled && front_matter_path(zip_entry_name(book->zip, chapter->zip_index)));
        chapter->toc_visible = !front;
        if (chapter->toc_visible) {
            if (book->visible_index) book->visible_index[book->navigation_count] = (uint16_t)i;
            ++book->navigation_count;
        }
        if (!front && numbered_chapter_title(chapter->title)) reached_chapters = true;
    }
    book->navigation_ready = true;
}

size_t book_epub_navigation_count(book_epub_t *book) {
    navigation_prepare(book);
    return book ? book->navigation_count : 0;
}

size_t book_epub_navigation_chapter(book_epub_t *book, size_t position) {
    navigation_prepare(book);
    if (!book || position >= book->navigation_count) return SIZE_MAX;
    if (book->visible_index) {
        size_t index = book->visible_index[position];
        return book->authored_count ? book->navigation[index].chapter : index;
    }
    if (book->authored_count) {
        for (size_t i = 0; i < book->authored_count; ++i)
            if (book->navigation[i].visible && position-- == 0) return book->navigation[i].chapter;
        return SIZE_MAX;
    }
    for (size_t i = 0; i < book->count; ++i)
        if (book->chapters[i].toc_visible && position-- == 0) return i;
    return SIZE_MAX;
}

static nav_entry_t *navigation_entry(book_epub_t *book, size_t position) {
    navigation_prepare(book);
    if (!book || !book->authored_count || position >= book->navigation_count) return NULL;
    if (book->visible_index) return &book->navigation[book->visible_index[position]];
    for (size_t i = 0; i < book->authored_count; ++i)
        if (book->navigation[i].visible && position-- == 0) return &book->navigation[i];
    return NULL;
}

static const char *known_navigation_title(book_epub_t *book, size_t position) {
    nav_entry_t *entry = navigation_entry(book, position);
    if (entry) return entry->title;
    const size_t chapter = book_epub_navigation_chapter(book, position);
    return chapter < book->count && book->chapters[chapter].titled ? book->chapters[chapter].title : NULL;
}

size_t book_epub_navigation_volume_count(book_epub_t *book) {
    if (!book) return 0;
    navigation_prepare(book);
    if (!book->volumes_ready) {
        book->volumes_ready = true;
        // Without the positional index, keep a flat TOC rather than rescan it for every row.
        // 缺少位置索引时保持平铺，避免逐行重复扫描。
        if (!book->visible_index) return 0;
        size_t count = 0, first = 0;
        for (size_t i = 0; i < book->navigation_count; ++i) {
            if (chapter_label_parse(known_navigation_title(book, i), true).kind != CHAPTER_LABEL_VOLUME)
                continue;
            if (!count) first = i;
            ++count;
        }
        if (!count) return 0;
        book->volume_front_matter = first != 0;
        book->volume_starts = psram((count + book->volume_front_matter) * sizeof(*book->volume_starts));
        if (!book->volume_starts) return 0;
        if (book->volume_front_matter) book->volume_starts[book->volume_count++] = 0;
        for (size_t i = first; i < book->navigation_count; ++i) {
            if (chapter_label_parse(known_navigation_title(book, i), true).kind == CHAPTER_LABEL_VOLUME)
                book->volume_starts[book->volume_count++] = (uint16_t)i;
        }
    }
    return book->volume_count;
}

bool book_epub_navigation_volume(book_epub_t *book, size_t index, book_volume_t *out) {
    if (!out || index >= book_epub_navigation_volume_count(book)) return false;
    size_t begin = book->volume_starts[index];
    size_t end = index + 1 < book->volume_count ? book->volume_starts[index + 1] : book->navigation_count;
    bool front = index == 0 && book->volume_front_matter;
    *out = (book_volume_t){.begin = begin, .end = end, .title = front ? SIZE_MAX : begin,
                           .number = front ? 0 : (unsigned)(index + !book->volume_front_matter),
                           .include_title = !front};
    return true;
}

esp_err_t book_epub_navigation_title(book_epub_t *book, size_t position, char *buf, size_t cap) {
    if (!buf || !cap) return ESP_ERR_INVALID_ARG;
    nav_entry_t *entry = navigation_entry(book, position);
    if (!entry) {
        size_t chapter = book_epub_navigation_chapter(book, position);
        if (chapter == SIZE_MAX) return ESP_ERR_INVALID_ARG;
        esp_err_t err = book_epub_chapter_title(book, chapter, buf, cap);
        // 只有按 spine 生成的备用目录需要一行标签；正文、题头和书签不给无名页编名。
        // Only the spine-generated TOC needs a row label; pages, headings and bookmarks stay unnamed.
        if (err == ESP_OK && !buf[0]) snprintf(buf, cap, "第 %u 节", (unsigned)position + 1);
        return err;
    }
    size_t n = strlen(entry->title);
    if (n >= cap) return ESP_ERR_INVALID_SIZE;
    memcpy(buf, entry->title, n + 1);
    return ESP_OK;
}

const char *book_epub_navigation_anchor(book_epub_t *book, size_t position) {
    nav_entry_t *entry = navigation_entry(book, position);
    return entry && entry->anchor && entry->anchor[0] ? entry->anchor : NULL;
}
size_t book_epub_navigation_source_offset(book_epub_t *book, size_t position) {
    nav_entry_t *entry = navigation_entry(book, position);
    return entry && entry->source_offset != UINT32_MAX ? entry->source_offset : SIZE_MAX;
}

esp_err_t book_epub_chapter_title(book_epub_t *book, size_t i, char *buf, size_t cap) {
    if (!book || i >= book->count || !buf || !cap) return ESP_ERR_INVALID_ARG;
    chapter_heading(book, i);
    buf[0] = 0; size_t n = strlen(book->chapters[i].title);
    if (n >= cap) return ESP_ERR_INVALID_SIZE;
    memcpy(buf, book->chapters[i].title, n + 1); return ESP_OK;
}
/* ---- 书内字体 / Embedded faces ---- */

// 单个字体的字节上限。正文汉字字体常见几百 KB，两 MB 已属超大；再大就只可能是
// 打包错误，不值得占着 PSRAM。
// Per-face byte cap. A CJK body face is normally a few hundred KB and two MB is already
// huge; anything larger is a packaging mistake and not worth the PSRAM.
#define EPUB_FACE_SIZE_MAX (4u * 1024u * 1024u)

static bool font_entry_name(const char* name) {
    static const char* const exts[] = {".ttf", ".otf", ".ttc", ".otc", ".woff", ".woff2"};
    size_t n = strlen(name);
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); ++i) {
        size_t e = strlen(exts[i]);
        if (n > e && !strncasecmp(name + n - e, exts[i], e)) return true;
    }
    return false;
}

static void font_stem_of(const char* name, char out[EPUB_FACE_NAME_CAP]) {
    const char* base = name;
    for (const char* p = name; *p; ++p) {
        if (*p == '/') base = p + 1;
    }
    size_t n = strlen(base);
    for (size_t i = 0; i < n; ++i) {
        if (base[i] == '.') { n = i; break; }
    }
    if (n >= EPUB_FACE_NAME_CAP) n = EPUB_FACE_NAME_CAP - 1;
    memcpy(out, base, n);
    out[n] = 0;
}

// 同名只留先到的那条：样式表声明的名字比文件名主干更权威，而扫描在前。
// Keep the first entry per name: a declared name is more authoritative than a file stem, and
// the scan runs first.
static void face_add(book_epub_t* book, const char* family, const char* path, int zip_index) {
    if (!family[0] || !path[0] || book->face_count >= EPUB_FACE_MAX) return;
    for (size_t i = 0; i < book->face_count; ++i) {
        if (!strcasecmp(book->faces[i].family, family)) return;
    }
    if (book->face_count == book->face_capacity) {
        size_t cap = book->face_capacity ? book->face_capacity * 2 : 4;
        if (cap > EPUB_FACE_MAX) cap = EPUB_FACE_MAX;
        epub_face_t* faces = heap_caps_realloc(
            book->faces, cap * sizeof(*faces), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
        );
        if (!faces) return;
        book->faces = faces;
        book->face_capacity = cap;
    }
    epub_face_t* face = &book->faces[book->face_count++];
    memset(face, 0, sizeof(*face));
    snprintf(face->family, sizeof(face->family), "%s", family);
    snprintf(face->path, sizeof(face->path), "%s", path);
    face->zip_index = zip_index;
}

// 按文件名认一遍包里的字体。按魔数逐条嗅探要给每个条目解压一次，代价太高，
// 所以文件名先筛；真正的字体校验交给装载时的 stb 初始化。
// Name-scan the package for faces. Sniffing magic bytes would inflate every entry, so the
// file name filters first and stb's initialisation rejects impostors at load time.
static void epub_scan_faces(book_epub_t* book) {
    book->fonts_scanned = true;
    size_t n = zip_entry_count(book->zip);
    for (size_t i = 0; i < n; ++i) {
        const char* name = zip_entry_name(book->zip, i);
        if (name == NULL || !font_entry_name(name)) continue;
        char stem[EPUB_FACE_NAME_CAP];
        font_stem_of(name, stem);
        face_add(book, stem, name, (int)i);
    }
}

// 真正把字体装进槽：解压到 PSRAM 后交给字体引擎，引擎接管这块内存。
// Load a face into a slot: inflate into PSRAM and hand it to the font engine, which takes
// ownership of the bytes.
// 装载字体前要留出来的 PSRAM。实测：插图解码单张要 384–414 KB，章节文本约 500 KB，
// 字形缓存 320 KB，再留一点周转。留不够的症状不是字体差，而是翻几页之后插图整页消失
// （诊断日志：`no PSRAM for 393408 px (free 269720)`）。
// PSRAM held back before loading a face. Measured: one illustration needs 384-414 KB to decode,
// chapter text about 500 KB, the glyph cache 320 KB, plus some slack. Being short does not show
// up as a worse face but as illustrations vanishing after a few page turns (diagnostics:
// `no PSRAM for 393408 px (free 269720)`).
#define EPUB_FACE_RESERVE (1600u * 1024u)

static uint8_t epub_load_face(book_epub_t* book, epub_face_t* face) {
    size_t size = zip_entry_size(book->zip, face->zip_index);
    if (size < 64 || size > EPUB_FACE_SIZE_MAX) return 0;
    if (size + EPUB_FACE_RESERVE >
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) {
        ESP_LOGW(TAG, "face %s needs %u KB; PSRAM left is short of the reserve",
                 face->family, (unsigned)(size / 1024));
        return 0;
    }
    uint8_t* data = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (data == NULL) return 0;
    if (zip_extract(book->zip, face->zip_index, data, size) != ESP_OK) {
        heap_caps_free(data);
        return 0;
    }
    int slot = ttf_font_open_mem(data, size, face->family);
    if (slot <= 0) {
        // 引擎在失败时已经释放了这块内存，这里不能再碰。
        // The engine already freed the bytes on failure; they must not be touched again.
        ESP_LOGW(TAG, "embedded face %s rejected (%u KB)", face->family, (unsigned)(size / 1024));
        return 0;
    }
    ESP_LOGI(TAG, "embedded face %s -> slot %d (%u KB)", face->family, slot,
             (unsigned)(size / 1024));
    return (uint8_t)slot;
}

// CSS font-family 到字体槽。按需装载：只装这本书真正用到的字体，槽满或装不上就回退。
// CSS font-family to a font slot. Loaded on demand, so only the faces this book really uses
// are inflated; a full or unwilling slot falls back to the system face.
static uint8_t epub_face_slot(void* ctx, const char* family, size_t len) {
    book_epub_t* book = ctx;
    if (!book->fonts_enabled || len == 0 || len >= EPUB_FACE_NAME_CAP) return 0;
    for (size_t i = 0; i < book->face_count; ++i) {
        epub_face_t* face = &book->faces[i];
        if (face->failed || strlen(face->family) != len) continue;
        if (strncasecmp(face->family, family, len)) continue;
        if (face->slot == 0) face->slot = epub_load_face(book, face);
        if (face->slot == 0) face->failed = true;
        return face->slot;
    }
    return 0;
}

static const char* css_find_key(const char* at, const char* end, const char* key) {
    size_t n = strlen(key);
    for (const char* p = at; p + n < end; ++p) {
        if (strncasecmp(p, key, n)) continue;
        const char* q = p + n;
        while (q < end && space(*q)) ++q;
        if (q < end && *q == ':') return q + 1;
    }
    return NULL;
}

static void css_trim_copy(const char* at, const char* end, char* out, size_t cap) {
    while (at < end && (space(*at) || *at == '"' || *at == '\'')) ++at;
    while (end > at && (space(end[-1]) || end[-1] == '"' || end[-1] == '\'')) --end;
    size_t n = (size_t)(end - at);
    if (n >= cap) n = cap - 1;
    memcpy(out, at, n);
    out[n] = 0;
}

static bool css_declaration(const char* at, const char* end, const char* key,
                            char* out, size_t cap) {
    const char* value = css_find_key(at, end, key);
    if (value == NULL) return false;
    const char* stop = value;
    while (stop < end && *stop != ';') ++stop;
    css_trim_copy(value, stop, out, cap);
    return out[0] != 0;
}

// src 可以是 local(...) 与 url(...) 的列表，取第一个 url。
// A src is a list of local(...) and url(...) entries; take the first url.
static bool css_first_url(const char* src, char* out, size_t cap) {
    for (const char* at = src; *at; ++at) {
        if (strncasecmp(at, "url(", 4)) continue;
        const char* close = strchr(at + 4, ')');
        if (close == NULL) return false;
        css_trim_copy(at + 4, close, out, cap);
        if (out[0] != 0) return true;
        at = close;
    }
    return false;
}

// @font-face 的解析缓冲。四个数组加起来 1.4 KB，而 chapter_css 自己的 1.2 KB 还压在同一个
// 栈帧下面，两条一起就把开书路径的栈吃掉一大截；放 PSRAM。
// Parse buffers for @font-face. The four arrays are 1.4 KB, and chapter_css's own 1.2 KB sits
// below them in the same stack, so the pair eats a large slice of the open path's stack; they
// live in PSRAM instead.
typedef struct {
    char family[EPUB_FACE_NAME_CAP];
    char src[EPUB_FACE_SRC_CAP];
    char url[EPUB_PATH_CAP];
    char path[EPUB_PATH_CAP];
} face_scratch_t;

// 从一份样式表里挑出 @font-face 的名字与来源。url 相对样式表自身解析，所以每份文件
// 都要在拼接前单独处理，不能等合并成一大块再找。
// Pick the family name and source out of each @font-face. A url resolves against its own
// stylesheet, so every file is handled before the CSS is concatenated.
static void css_add_faces(book_epub_t* book, const char* css_path, const char* css, size_t len) {
    face_scratch_t* sc = heap_caps_malloc(sizeof(*sc), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (sc == NULL) return;
    const char* end = css + len;
    for (const char* at = css; at + 10 <= end;) {
        const char* face = NULL;
        for (const char* p = at; p + 10 <= end; ++p) {
            if (!strncasecmp(p, "@font-face", 10)) { face = p; break; }
        }
        if (face == NULL) break;
        const char* open = memchr(face + 10, '{', (size_t)(end - face - 10));
        if (open == NULL) break;
        const char* shut = memchr(open + 1, '}', (size_t)(end - open - 1));
        if (shut == NULL) break;
        at = shut + 1;

        sc->family[0] = sc->src[0] = sc->url[0] = 0;
        if (!css_declaration(open + 1, shut, "font-family", sc->family, sizeof(sc->family))) continue;
        if (!css_declaration(open + 1, shut, "src", sc->src, sizeof(sc->src))) continue;
        if (!css_first_url(sc->src, sc->url, sizeof(sc->url))) continue;   // 只有 local(...)，不是内嵌字体
        if (!resolve_path(css_path, sc->url, sc->path)) continue;
        int index = epub_find_zip(book->zip, sc->path);
        if (index >= 0) face_add(book, sc->family, sc->path, index);
    }
    free(sc);
}

// 一个待装载的候选：字体表下标和它的字节数，用来按大小排序。
// One load candidate: index into the face table plus its byte size, for size ordering.
typedef struct {
    size_t face;
    size_t size;
} face_pick_t;

// CSS 的 font-family 是候选列表，第一个认得出来的才有意义；这里只挑出还没装载的名字，
// 交给调用方排序后再装。
// A CSS font-family is a candidate list and only the first known name counts. This picks the
// names that are not loaded yet and leaves the ordered loading to the caller.
static void epub_collect_picks(book_epub_t* book, const char* value, const char* end,
                               face_pick_t* picks, size_t* pick_n) {
    for (const char* p = value; p < end;) {
        while (p < end && (space(*p) || *p == ',')) ++p;
        const char* name = p;
        while (p < end && *p != ',') ++p;
        const char* name_end = p;
        while (name_end > name && space(name_end[-1])) --name_end;
        if (name_end > name && (*name == '"' || *name == '\'')) {
            char quote = *name++;
            if (name_end > name && name_end[-1] == quote) --name_end;
        }
        if (name_end <= name) continue;
        size_t len = (size_t)(name_end - name);
        for (size_t i = 0; i < book->face_count; ++i) {
            epub_face_t* face = &book->faces[i];
            if (face->failed || strlen(face->family) != len) continue;
            if (strncasecmp(face->family, name, len)) continue;
            if (!face->slot) {
                bool known = false;
                for (size_t k = 0; k < *pick_n; ++k) {
                    if (picks[k].face == i) { known = true; break; }
                }
                if (!known && *pick_n < EPUB_FACE_MAX) {
                    picks[*pick_n].face = i;
                    picks[*pick_n].size = zip_entry_size(book->zip, face->zip_index);
                    ++*pick_n;
                }
            }
            break;
        }
    }
}

// 样式表里真正“选字体”的 font-family 在这里一次装完；@font-face 块跳过——那是在给字体
// 本身命名，装它只会白占槽位。
// 装载必须走这条浅栈路径：挂在解析回调上的话，它压在 html_text 的规则表与解析器帧之上，
// 再叠一次 inflate 就把主任务的 8 KB 栈顶穿了（实测溢出点）。
// Pre-load every face the stylesheet actually selects, skipping @font-face blocks, which name a
// face rather than select one and would only waste a slot.
// Loading has to happen on this shallow stack: driven from the parse callback it sits on top of
// html_text's rule table and parser frames, and one more inflate overruns the 8 KB main stack --
// which is exactly where the overflow was measured.
static void epub_preload_faces(book_epub_t* book, const char* css, size_t len) {
    if (!book->fonts_enabled || css == NULL || len == 0 || book->face_count == 0) return;
    face_pick_t picks[EPUB_FACE_MAX];
    size_t pick_n = 0;
    const char* end = css + len;
    for (const char* at = css; at < end;) {
        const char* open = memchr(at, '{', (size_t)(end - at));
        if (open == NULL) break;
        const char* shut = memchr(open + 1, '}', (size_t)(end - open - 1));
        if (shut == NULL) break;
        bool at_rule = false;
        for (const char* p = at; p < open; ++p) {
            if (space(*p)) continue;
            at_rule = *p == '@';
            break;
        }
        if (!at_rule) {
            const char* value = css_find_key(at, open, "font-family");
            if (value != NULL) {
                const char* stop = value;
                while (stop < open && *stop != ';') ++stop;
                epub_collect_picks(book, value, stop, picks, &pick_n);
            }
        }
        at = shut + 1;
    }
    // 小字体先装：它们才是正文里反复用的那些，大字体只影响少数标题字。这样预算不够时
    // 被跳过的总是那个最贵的。
    // Smallest first: those are the ones body text keeps using, while a big face only covers a
    // handful of heading glyphs. When the budget runs out it is then always the priciest face
    // that gets skipped.
    for (size_t i = 0; i + 1 < pick_n; ++i) {
        for (size_t j = i + 1; j < pick_n; ++j) {
            if (picks[j].size < picks[i].size) {
                face_pick_t swap = picks[i];
                picks[i] = picks[j];
                picks[j] = swap;
            }
        }
    }
    for (size_t i = 0; i < pick_n; ++i) {
        epub_face_t* face = &book->faces[picks[i].face];
        uint8_t slot = epub_face_slot(book, face->family, strlen(face->family));
        if (slot == 0) face->failed = true;
    }
}

// <link> 的解析缓冲。1.2 KB 压在解析循环的每一轮上，而 css_add_faces 就在下面被调用，
// 两条叠加正是开书路径的栈大头；放 PSRAM。
// Parse buffers for <link>. 1.2 KB rides on every loop iteration and css_add_faces is called
// right below it, so the pair is the open path's stack hog; they live in PSRAM.
typedef struct {
    char rel[80];
    char href[EPUB_PATH_CAP];
    char type[80];
    char path[EPUB_PATH_CAP];
} css_link_scratch_t;

// 仅提取章节引用的本地样式，超过预算的 CSS 忽略但不阻断正文。顺便把 @font-face
// 记进字体表：样式表已经解压到手上，再单独读一遍是浪费。
// Load bounded in-book stylesheets; oversized CSS never blocks chapter text. The same pass
// records @font-face entries: the stylesheet is already in hand, so reading it twice would
// be waste.
static char *chapter_css(book_epub_t *book, const char *chapter_path,
                         const char *html, size_t len, size_t *css_len) {
    char *css = NULL; *css_len = 0;
    if (!book->fonts_scanned) epub_scan_faces(book);
    css_link_scratch_t* sc = heap_caps_malloc(sizeof(*sc), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (sc == NULL) return NULL;
    const char *at = html, *end = html + len;
    while (at < end) {
        const char *tag = at;
        while (tag + 5 <= end && strncasecmp(tag, "<link", 5)) ++tag;
        if (tag + 5 > end) break;
        const char *close = memchr(tag + 5, '>', (size_t)(end - tag - 5));
        if (!close) break;
        const char *attrs_end = close;
        while (attrs_end > tag + 5 && space(attrs_end[-1])) --attrs_end;
        if (attrs_end > tag + 5 && attrs_end[-1] == '/') --attrs_end;
        token_t t = {.attrs = {tag + 5, (size_t)(attrs_end - tag - 5)}};
        if (attribute(t, "rel", sc->rel, sizeof(sc->rel)) &&
            attribute(t, "href", sc->href, sizeof(sc->href)) &&
            attribute(t, "type", sc->type, sizeof(sc->type)) && sc->href[0] &&
            (word(sc->rel, "stylesheet") || !strcasecmp(sc->type, "text/css"))) {
            if (resolve_path(chapter_path, sc->href, sc->path)) {
                int index = epub_find_zip(book->zip, sc->path);
                size_t n = index >= 0 ? zip_entry_size(book->zip, index) : 0;
                if (n && n <= EPUB_CSS_FILE_MAX && *css_len < EPUB_CSS_MAX &&
                    n < EPUB_CSS_MAX - *css_len) {
                    char *next = heap_caps_realloc(css, *css_len + n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                    if (next) {
                        css = next;
                        if (zip_extract(book->zip, index, css + *css_len, n) == ESP_OK) {
                            css_add_faces(book, sc->path, css + *css_len, n);
                            *css_len += n; css[(*css_len)++] = '\n';
                        }
                    }
                }
            }
        }
        at = close + 1;
    }
    free(sc);
    return css;
}

// 跨文件脚注：正文链接 "文件#片段" 的注释文本在另一个 XHTML 里，解析前先把文本抽出来。
// 只收 ref/normal 注号；注释页里指回正文的 key/back 链接不算脚注。
// 缓存上一份解压后的目标文件，避免同章几十条脚注重复解压同一个 notes.xhtml。
// 大章分片时，不带文件名的 "#片段" 也回查整章 ZIP 条目（限 EPUB_NOTE_FILE_MAX）。
// Cross-file notes: extract text behind "file#fragment" links before parsing. Only ref/normal
// markers qualify; key/back/backlink links are skipped. The last extracted target file is cached
// across the scan, and chunked chapters also resolve bare "#fragment" against the full chapter.
#define EPUB_NOTE_MAX 96
#define EPUB_NOTE_FILE_MAX (1024u * 1024u)
#define EPUB_NOTE_TEXT_MAX 8192u
typedef struct {
    char href[192]; ///< 正文原样 href / Verbatim body href
    char* text; ///< 已提取的注释文本 / Extracted note text
    size_t len; ///< 文本字节数 / Text bytes
} epub_ext_note_t;

static bool epub_attr_contains_ci(token_t t, const char* attr, const char* needle) {
    char val[64];
    if (!attribute(t, attr, val, sizeof(val)) || !val[0]) return false;
    size_t nlen = strlen(needle);
    for (const char* s = val; *s; ++s)
        if (!strncasecmp(s, needle, nlen)) return true;
    return false;
}

static size_t epub_collect_ext_notes(book_epub_t* book, const char* chapter_path,
                                     const char* html, size_t len, bool is_part,
                                     epub_ext_note_t* notes, size_t max) {
    size_t count = 0;
    const char* p = html;
    const char* end = html + len;
    int last_index = -1;
    char* last_page = NULL;
    size_t last_len = 0;
    while (p < end && count < max) {
        if (*p != '<') { ++p; continue; }
        if (end - p >= 4 && !memcmp(p, "<!--", 4)) {
            const char* ce = find_end(p + 4, end, "-->");
            p = ce ? ce + 3 : end;
            continue;
        }
        if (p + 2 >= end || (p[1] != 'a' && p[1] != 'A') ||
            (!space(p[2]) && p[2] != '>' && p[2] != '/')) { ++p; continue; }
        const char* close = p + 2;
        char quote = 0;
        while (close < end) {
            if (quote) { if (*close == quote) quote = 0; }
            else if (*close == '\'' || *close == '"') quote = *close;
            else if (*close == '>') break;
            ++close;
        }
        if (close >= end) break;
        token_t t = {.attrs = {p + 2, (size_t)(close - p - 2)}};
        char href[EPUB_PATH_CAP];
        if (!epub_attr_contains_ci(t, "epub:type", "backlink") &&
            !epub_attr_contains_ci(t, "role", "backlink") &&
            attribute(t, "href", href, sizeof(href))) {
            char* hash = strchr(href, '#');
            bool bare_part_hash = hash == href && is_part;
            if (hash && (hash > href || bare_part_hash) && hash[1] &&
                strncmp(hash + 1, "key", 3) && strncmp(hash + 1, "noteref", 7) &&
                strncmp(hash + 1, "back", 4)) {
                char target[EPUB_PATH_CAP];
                char file[EPUB_PATH_CAP];
                size_t file_len = (size_t)(hash - href);
                bool duplicate = false;
                for (size_t k = 0; k < count && !duplicate; ++k)
                    duplicate = !strcmp(notes[k].href, href);
                bool resolved = false;
                if (bare_part_hash) {
                    size_t cplen = strlen(chapter_path);
                    if (cplen > 0 && cplen < sizeof(target)) {
                        memcpy(target, chapter_path, cplen + 1);
                        resolved = true;
                    }
                } else if (file_len > 0 && file_len < sizeof(file)) {
                    memcpy(file, href, file_len);
                    file[file_len] = 0;
                    resolved = resolve_path(chapter_path, file, target);
                }
                int index = duplicate || !resolved ? -1 : epub_find_zip(book->zip, target);
                size_t n = index >= 0 ? zip_entry_size(book->zip, index) : 0;
                if (!duplicate && index >= 0 && n > 0 && n <= EPUB_NOTE_FILE_MAX) {
                    if (index != last_index) {
                        free(last_page);
                        last_page = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                        last_len = 0;
                        last_index = -1;
                        if (last_page && zip_extract(book->zip, index, last_page, n) == ESP_OK) {
                            last_index = index;
                            last_len = n;
                        } else {
                            free(last_page);
                            last_page = NULL;
                        }
                    }
                    if (last_page && last_len > 0) {
                        size_t text_len = 0;
                        char* text = html_extract_id_text(last_page, last_len, hash + 1, &text_len);
                        if (text && text_len >= 2 && text_len <= EPUB_NOTE_TEXT_MAX) {
                            size_t copy_len = strlen(href);
                            if (copy_len >= sizeof(notes[count].href)) copy_len = sizeof(notes[count].href) - 1;
                            memcpy(notes[count].href, href, copy_len);
                            notes[count].href[copy_len] = 0;
                            notes[count].text = text;
                            notes[count].len = text_len;
                            ++count;
                        } else {
                            free(text);
                        }
                    }
                }
            }
        }
        p = close + 1;
    }
    free(last_page);
    return count;
}

static esp_err_t parse_chapter_html(book_epub_t *book, size_t i, const char *text, size_t len,
                                    const char *css, size_t css_len, const char *anchor,
                                    size_t source_offset, size_t *anchor_offset, html_text_t *out) {
    // 先装字体再解析：装载挂在解析回调上，inflate 会压在 html_text 的解析器帧之上，
    // 主任务栈就是那样被顶穿的。内联 style 里的写法仍由回调兜底。
    // Load the faces before parsing: driven from the parse callback the inflate sits on top of
    // html_text's parser frames, which is how the main stack got overrun. Inline styles still
    // fall back to the callback.
    epub_preload_faces(book, css, css_len);
    html_font_map_t fonts = {0};
    if (book->fonts_enabled && book->face_count) {
        fonts.resolve = epub_face_slot;
        fonts.ctx = book;
    }
    // 跨文件脚注：先把注释文本抽出来，解析器按原样 href 命中后复制进脚注表。
    // 两张表都放在 PSRAM，避免占用主任务栈；内存紧张时仍可继续读正文。
    // Cross-file notes: keep both workspaces in PSRAM off the main task stack.
    epub_ext_note_t *ext = psram(EPUB_NOTE_MAX * sizeof(*ext));
    html_ext_note_t *ext_map = ext ? psram(EPUB_NOTE_MAX * sizeof(*ext_map)) : NULL;
    size_t ext_count = 0;
    bool is_part = zip_entry_size(book->zip, book->chapters[i].zip_index) > EPUB_PART_THRESHOLD;
    if (ext && ext_map) {
        memset(ext, 0, EPUB_NOTE_MAX * sizeof(*ext));
        ext_count = epub_collect_ext_notes(book, zip_entry_name(book->zip, book->chapters[i].zip_index),
                                           text, len, is_part, ext, EPUB_NOTE_MAX);
        for (size_t k = 0; k < ext_count; ++k)
            ext_map[k] = (html_ext_note_t){ext[k].href, ext[k].text, ext[k].len};
    }
    esp_err_t err = html_to_blocks_with_css_notes(text, len, css, css_len,
                                         fonts.resolve ? &fonts : NULL,
                                         anchor, source_offset,
                                         ext_count ? ext_map : NULL, ext_count,
                                         anchor_offset, out);
    for (size_t k = 0; k < ext_count; ++k) free(ext[k].text);
    free(ext_map);
    free(ext);
    if (err == ESP_OK) chapter_breaks_prepare(book, i, out);
    return err;
}

esp_err_t book_epub_load_target(book_epub_t *book, size_t i, const char *anchor,
                                size_t source_offset, size_t *anchor_offset, html_text_t *out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!book || i >= book->count) return ESP_ERR_INVALID_ARG;
    if (book->chapters[i].media_kind) {
        static const char direct_img[] = "<html><body><img src=\".\"/></body></html>";
        return parse_chapter_html(book, i, direct_img, sizeof(direct_img) - 1,
                                  NULL, 0, anchor, source_offset, anchor_offset, out);
    }
    char *text;
    size_t len, css_len;
    esp_err_t err = load_entry(book, book->chapters[i].zip_index, &text, &len);
    if (err != ESP_OK) return err;
    char *css = chapter_css(book, zip_entry_name(book->zip, book->chapters[i].zip_index), text, len, &css_len);
    err = parse_chapter_html(book, i, text, len, css, css_len, anchor, source_offset, anchor_offset, out);
    free(css);
    free(text);
    return err;
}

#include "book_epub_parts.inc"

esp_err_t book_epub_load_anchor(book_epub_t *book, size_t i, const char *anchor,
                                size_t *anchor_offset, html_text_t *out) {
    return book_epub_load_target(book, i, anchor, SIZE_MAX, anchor_offset, out);
}
esp_err_t book_epub_load(book_epub_t *book, size_t i, html_text_t *out) {
    return book_epub_load_anchor(book, i, NULL, NULL, out);
}
#if KIIKO_BOARD_METALIO47
int book_epub_prefetch_step(book_epub_t *book,size_t chapter) {
    if(!book||chapter>=book->count)return -1;
    return zip_prefetch_step(book->zip,book->chapters[chapter].zip_index);
}
#else
#endif
static int svg_image_entry(book_epub_t *book, const char *path, const uint8_t *image, size_t n) {
    char nested[EPUB_PATH_CAP] = {0};
    for (size_t i = 0; i + 4 < n && !nested[0]; ++i) {
        if (strncasecmp((const char *)image + i, "href", 4)) continue;
        size_t p = i + 4;
        while (p < n && (image[p] == ' ' || image[p] == '\t' || image[p] == '\r' || image[p] == '\n')) ++p;
        if (p >= n || image[p++] != '=') continue;
        while (p < n && (image[p] == ' ' || image[p] == '\t' || image[p] == '\r' || image[p] == '\n')) ++p;
        if (p >= n || (image[p] != '\'' && image[p] != '"')) continue;
        uint8_t quote = image[p++]; size_t start = p;
        while (p < n && image[p] != quote) ++p;
        size_t length = p - start;
        if (!length || length >= sizeof(nested)) continue;
        char href[EPUB_PATH_CAP] = {0};
        if (!decode((span_t){(const char *)image + start, length}, href, sizeof(href), false, false) ||
            !resolve_path(path, href, nested)) nested[0] = 0;
    }
    return nested[0] ? epub_find_zip(book->zip, nested) : -1;
}

static esp_err_t epub_resolve_image_entry(book_epub_t *book, size_t chapter, const char *src,
                                          char path[EPUB_PATH_CAP], int *entry_out) {
    *entry_out = -1;
    const char *chap_path = zip_entry_name(book->zip, book->chapters[chapter].zip_index);
    if (!chap_path) return ESP_ERR_NOT_FOUND;
    if (book->chapters[chapter].media_kind && !strcmp(src, ".")) {
        if (strlen(chap_path) >= EPUB_PATH_CAP) return ESP_ERR_INVALID_SIZE;
        strcpy(path, chap_path);
        *entry_out = book->chapters[chapter].zip_index;
        return ESP_OK;
    }
    if (!resolve_path(chap_path, src, path)) return ESP_ERR_INVALID_ARG;
    int entry = epub_find_zip(book->zip, path);
    if (entry < 0) return ESP_ERR_NOT_FOUND;
    *entry_out = entry;
    return ESP_OK;
}

esp_err_t book_epub_image_bounded(book_epub_t *book, size_t chapter, const char *src,
                                 uint8_t **data, size_t *size, bool *png, size_t budget) {
    if (!book || chapter >= book->count || !src || !data || !size || !png) return ESP_ERR_INVALID_ARG;
    *data = NULL; *size = 0; *png = false;
    char path[EPUB_PATH_CAP];
    int entry = -1;
    esp_err_t resolve_err = epub_resolve_image_entry(book, chapter, src, path, &entry);
    if (resolve_err != ESP_OK) return resolve_err;
    size_t n = zip_entry_size(book->zip, entry);
    if (!n || n > ZIP_OUTPUT_MAX) return ESP_ERR_INVALID_SIZE;
    if (n > budget) return ESP_ERR_NO_MEM;
    uint8_t *image = psram(n);
    if (!image) return ESP_ERR_NO_MEM;
    esp_err_t err = zip_extract(book->zip, entry, image, n);
    if (err != ESP_OK) { free(image); return err; }
    bool is_png = n >= 8 && !memcmp(image, "\x89PNG\r\n\x1a\n", 8);
    bool is_jpeg = n >= 3 && image[0] == 0xff && image[1] == 0xd8 && image[2] == 0xff;
    bool is_webp = book_webp_is(image, n);
    bool is_gif = book_gif_is(image, n);
    if (!is_png && !is_jpeg && !is_webp && !is_gif) {
        // 许多中文 EPUB 用 SVG 只包一张 JPEG/PNG。解析这一层引用即可复用现有低内存解码器。
        // Many Chinese EPUBs wrap one JPEG/PNG in SVG. Resolve that one reference and reuse the bounded decoder.
        entry = svg_image_entry(book, path, image, n);
        free(image); image = NULL;
        n = entry >= 0 ? zip_entry_size(book->zip, entry) : 0;
        if (entry < 0) return ESP_ERR_NOT_FOUND;
        if (!n || n > ZIP_OUTPUT_MAX) return ESP_ERR_INVALID_SIZE;
        if (n > budget) return ESP_ERR_NO_MEM;
        image = psram(n);
        if (!image) return ESP_ERR_NO_MEM;
        err = zip_extract(book->zip, entry, image, n);
        if (err != ESP_OK) { free(image); return err; }
        is_png = n >= 8 && !memcmp(image, "\x89PNG\r\n\x1a\n", 8);
        is_jpeg = n >= 3 && image[0] == 0xff && image[1] == 0xd8 && image[2] == 0xff;
        is_webp = book_webp_is(image, n);
        is_gif = book_gif_is(image, n);
        if (!is_png && !is_jpeg && !is_webp && !is_gif) { free(image); return ESP_ERR_NOT_SUPPORTED; }
    }
    *data = image; *size = n; *png = is_png;
    return ESP_OK;
}
esp_err_t book_epub_image(book_epub_t *book, size_t chapter, const char *src,
                          uint8_t **data, size_t *size, bool *png) {
    return book_epub_image_bounded(book, chapter, src, data, size, png, ZIP_OUTPUT_MAX);
}
esp_err_t book_epub_png_open(book_epub_t *book, size_t chapter, const char *src,
                             zip_stream_t **stream, size_t *bytes, unsigned *width, unsigned *height) {
    if (stream) *stream = NULL;
    if (!book || chapter >= book->count || !src || !bytes || !width || !height) return ESP_ERR_INVALID_ARG;
    *bytes = 0;
    *width = *height = 0;
    char path[EPUB_PATH_CAP];
    int entry = -1;
    esp_err_t resolve_err = epub_resolve_image_entry(book, chapter, src, path, &entry);
    if (resolve_err != ESP_OK) return resolve_err;
    size_t n = zip_entry_size(book->zip, entry);
    if (!n || n > ZIP_STREAM_MAX) return ESP_ERR_INVALID_SIZE;
    uint8_t header[32];
    if (n < sizeof(header)) return ESP_ERR_NOT_SUPPORTED;
    esp_err_t err = zip_extract_prefix(book->zip, entry, header, sizeof(header));
    if (err != ESP_OK) return err;
    if (memcmp(header, "\x89PNG\r\n\x1a\n", 8) || header[28] > 1 ||
        !book_image_dimensions(header, sizeof(header), true, width, height)) return ESP_ERR_NOT_SUPPORTED;
    if (stream) {
        err = zip_stream_open(book->zip, entry, stream);
        if (err != ESP_OK) return err;
    }
    *bytes = n;
    return ESP_OK;
}
uint32_t book_epub_total_bytes(const book_epub_t *book) { return book ? book->total : 0; }
uint32_t book_epub_chapter_byte_offset(const book_epub_t *book, size_t i) { return book && i < book->count ? book->chapters[i].offset : 0; }

static esp_err_t metadata_cached_read(const char *cache_path, const book_index_cache_header_t *cache_key,
                                       char *title, size_t title_cap, char *author, size_t author_cap) {
    FILE* cache = book_index_cache_open_read(cache_path, cache_key);
    if (cache) {
        epub_meta_cache_payload_t payload;
        bool ok = fread(&payload, 1, sizeof(payload), cache) == sizeof(payload) &&
            fgetc(cache) == EOF && memchr(payload.title, 0, sizeof(payload.title)) &&
            memchr(payload.author, 0, sizeof(payload.author));
        fclose(cache);
        if (ok) {
            size_t tn = strlen(payload.title), an = strlen(payload.author);
            if (tn >= title_cap || an >= author_cap) return ESP_ERR_INVALID_SIZE;
            memcpy(title, payload.title, tn + 1); memcpy(author, payload.author, an + 1);
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t book_epub_metadata_cached(const char *path, char *title, size_t title_cap,
                                    char *author, size_t author_cap) {
    if (!path || !title || !title_cap || !author || !author_cap) return ESP_ERR_INVALID_ARG;
    title[0]=author[0]=0;
    char cache_path[112]; book_index_cache_header_t key;
    if (!book_index_cache_prepare(path,"epmeta",EPUB_META_CACHE_VERSION,cache_path,sizeof(cache_path),&key))
        return ESP_ERR_NOT_FOUND;
    return metadata_cached_read(cache_path,&key,title,title_cap,author,author_cap);
}

esp_err_t book_epub_metadata_cached_for_file(const char *path, uint64_t size, int64_t modified,
                                             char *title, size_t title_cap, char *author, size_t author_cap) {
    if (!path || !title || !title_cap || !author || !author_cap) return ESP_ERR_INVALID_ARG;
    title[0]=author[0]=0;
    char cache_path[112]; book_index_cache_header_t key;
    if (!book_index_cache_prepare_file(path,"epmeta",EPUB_META_CACHE_VERSION,size,modified,cache_path,sizeof(cache_path),&key))
        return ESP_ERR_NOT_FOUND;
    return metadata_cached_read(cache_path,&key,title,title_cap,author,author_cap);
}

// 首页/书架封面入口使用受检 PSRAM 工作区，不能在嵌套 ZIP 调用上叠加大块栈数组。
// Home/shelf artwork uses checked PSRAM scratch instead of stacking large arrays above nested ZIP calls.
typedef struct {
    char opf[EPUB_PATH_CAP];
    xml_t xml;
    epub_meta_cache_payload_t payload;
} metadata_scratch_t;
typedef struct {
    char opf[EPUB_PATH_CAP], cover_path[EPUB_PATH_CAP], fallback[EPUB_PATH_CAP], href[EPUB_PATH_CAP];
    char cover_id[EPUB_ID_CAP], id[EPUB_ID_CAP], media[80], props[256], name[64], content[EPUB_ID_CAP];
    xml_t xml;
} cover_scratch_t;

esp_err_t book_epub_metadata(const char *path, char *title, size_t title_cap, char *author, size_t author_cap) {
    if (!path || !title || !title_cap || !author || !author_cap) return ESP_ERR_INVALID_ARG;
    if (book_epub_metadata_cached(path, title, title_cap, author, author_cap) == ESP_OK) return ESP_OK;
    char cache_path[112]; book_index_cache_header_t cache_key;
    bool cacheable = book_index_cache_prepare(path, "epmeta", EPUB_META_CACHE_VERSION,
                                              cache_path, sizeof(cache_path), &cache_key);
    book_epub_t *book = psram(sizeof(*book));
    if (!book) return ESP_ERR_NO_MEM;
    metadata_scratch_t *scratch = psram(sizeof(*scratch));
    if (!scratch) { free(book); return ESP_ERR_NO_MEM; }
    memset(scratch, 0, sizeof(*scratch));
    memset(book, 0, sizeof(*book));
    esp_err_t err = zip_open(path, &book->zip);

    if (err == ESP_OK) err = container_path(book, scratch->opf);
    char *text = NULL; size_t len = 0;
    if (err == ESP_OK) err = load_entry(book, epub_find_zip(book->zip, scratch->opf), &text, &len);
    if (err == ESP_OK) {
        token_t t; xml_reader(&scratch->xml, text, len);
        size_t title_depth = 0, creator_depth = 0;
        while (xml_next(&scratch->xml, &t)) {
            if (t.kind == XML_OPEN && !title[0] && local_name(t.name, "title")) title_depth = t.depth;
            else if (t.kind == XML_OPEN && !author[0] && local_name(t.name, "creator")) creator_depth = t.depth;
            else if (t.kind == XML_TEXT && title_depth && t.depth == title_depth) {
                if (!decode(t.text, title, title_cap, true, t.cdata)) title[0] = 0;
                title_depth = 0;
            } else if (t.kind == XML_TEXT && creator_depth && t.depth == creator_depth) {
                if (!decode(t.text, author, author_cap, true, t.cdata)) author[0] = 0;
                creator_depth = 0;
            }
            if (title[0] && author[0]) break;
        }
        if (!title[0]) err = ESP_ERR_NOT_FOUND;
        else if (cacheable) {
            epub_meta_cache_payload_t *payload = &scratch->payload;
            snprintf(payload->title, sizeof(payload->title), "%s", title);
            snprintf(payload->author, sizeof(payload->author), "%s", author);
            char temp[120];
            FILE* cache = book_index_cache_open_write(cache_path, &cache_key, temp, sizeof(temp));
            if (cache) {
                bool ok = fwrite(payload, 1, sizeof(*payload), cache) == sizeof(*payload);
                (void)book_index_cache_finish_write(cache, temp, cache_path, ok);
            }
        }
    }
    free(scratch); free(text); book_epub_close(book);
    return err;
}

// 无封面声明的旧书只接受明确的封面文件名，不猜首张图片（可能是logo/广告）。
// Undeclared legacy books accept exact cover basenames, never an arbitrary first logo/banner.
static bool explicit_cover_name(const char *path){
    const char *base=strrchr(path,'/');base=base?base+1:path;char name[40];size_t n=strcspn(base,".?#");
    if(!n||n>=sizeof(name))return false;
    for(size_t i=0;i<n;++i){unsigned char c=(unsigned char)base[i];name[i]=(char)(c>='A'&&c<='Z'?c+32:c);}name[n]=0;
    return !strcmp(name,"cover")||!strcmp(name,"frontcover")||!strcmp(name,"front-cover")||!strcmp(name,"cover-image")||!strcmp(name,"封面");
}

esp_err_t book_epub_cover_bounded(const char *path, uint8_t **data, size_t *size,
                                  bool *is_png, size_t budget) {
    if (!path || !data || !size || !is_png) return ESP_ERR_INVALID_ARG;
    *data = NULL; *size = 0; *is_png = false;
    book_epub_t *book = psram(sizeof(*book));
    if (!book) return ESP_ERR_NO_MEM;
    cover_scratch_t *scratch = psram(sizeof(*scratch));
    if (!scratch) { free(book); return ESP_ERR_NO_MEM; }
    memset(scratch, 0, sizeof(*scratch));
    memset(book, 0, sizeof(*book));
    esp_err_t err = zip_open(path, &book->zip);

    if (err == ESP_OK) err = container_path(book, scratch->opf);
    char *xml_text = NULL; size_t xml_len = 0;
    if (err == ESP_OK) err = load_entry(book, epub_find_zip(book->zip, scratch->opf), &xml_text, &xml_len);
    if (err == ESP_OK) {

        bool cover_png = false, fallback_png = false;
        token_t t; xml_reader(&scratch->xml, xml_text, xml_len);
        while (xml_next(&scratch->xml, &t)) {
            if (t.kind == XML_OPEN && local_name(t.name, "meta")) {

                if (attribute(t, "name", scratch->name, sizeof(scratch->name)) && attribute(t, "content", scratch->content, sizeof(scratch->content)) && !strcmp(scratch->name, "cover"))
                    snprintf(scratch->cover_id, sizeof(scratch->cover_id), "%s", scratch->content);
            }
        }
        if (!scratch->xml.failed) {
            xml_reader(&scratch->xml, xml_text, xml_len);
            while (xml_next(&scratch->xml, &t)) {
                if (t.kind != XML_OPEN || !local_name(t.name, "item")) continue;

                if (!attribute(t, "id", scratch->id, sizeof(scratch->id)) || !attribute(t, "href", scratch->href, sizeof(scratch->href)) ||
                    !attribute(t, "media-type", scratch->media, sizeof(scratch->media)) || !attribute(t, "properties", scratch->props, sizeof(scratch->props))) continue;
                bool png = media_is(scratch->media, "image/png");
                bool jpeg = media_is(scratch->media, "image/jpeg") || media_is(scratch->media, "image/jpg");
                bool webp = media_is(scratch->media, "image/webp");
                if (!(png || jpeg || webp)) continue;
                if(!scratch->fallback[0]&&explicit_cover_name(scratch->href)&&
                   resolve_path(scratch->opf,scratch->href,scratch->fallback))fallback_png=png;
                if(!(word(scratch->props,"cover-image")||(scratch->cover_id[0]&&!strcmp(scratch->id,scratch->cover_id))))continue;
                if (resolve_path(scratch->opf, scratch->href, scratch->cover_path)) { cover_png = png; break; }
            }
        }
        if(!scratch->xml.failed&&!scratch->cover_path[0]&&scratch->fallback[0]){
            snprintf(scratch->cover_path,sizeof(scratch->cover_path),"%s",scratch->fallback);
            cover_png=fallback_png;
        }
        if (!scratch->cover_path[0]) err = ESP_ERR_NOT_FOUND;
        else {
            int index = epub_find_zip(book->zip, scratch->cover_path);
            size_t bytes = zip_entry_size(book->zip, index);
            if (index < 0) err = ESP_ERR_NOT_FOUND;
            else if (!bytes || bytes > ZIP_OUTPUT_MAX || bytes > budget) err = ESP_ERR_INVALID_SIZE;
            else {
                uint8_t *image = psram(bytes);
                if (!image) err = ESP_ERR_NO_MEM;
                else {
                    err = zip_extract(book->zip, index, image, bytes);
                    if (err == ESP_OK) { *data = image; *size = bytes; *is_png = cover_png; }
                    else free(image);
                }
            }
        }
    }
    free(scratch); free(xml_text); book_epub_close(book); return err;
}

esp_err_t book_epub_cover(const char *path, uint8_t **data, size_t *size, bool *is_png) {
    return book_epub_cover_bounded(path, data, size, is_png, ZIP_OUTPUT_MAX);
}

esp_err_t book_epub_image_info(book_epub_t *book, size_t chapter, const char *src,
                             unsigned *width, unsigned *height, size_t *bytes) {
    if (!book || chapter >= book->count || !src || !width || !height) return ESP_ERR_INVALID_ARG;
    *width = *height = 0;
    if (bytes) *bytes = 0;
    char path[EPUB_PATH_CAP];
    int entry = -1;
    esp_err_t resolve_err = epub_resolve_image_entry(book, chapter, src, path, &entry);
    if (resolve_err != ESP_OK) return resolve_err;
    const char *ext = strrchr(path, '.');
    if (ext && !strcasecmp(ext, ".svg")) {
        size_t size = zip_entry_size(book->zip, entry);
        if (size > 8192) size = 8192;
        uint8_t *markup = size ? psram(size) : NULL;
        if (!markup) return ESP_ERR_NO_MEM;
        esp_err_t err = zip_extract_prefix(book->zip, entry, markup, size);
        if (err == ESP_OK) entry = svg_image_entry(book, path, markup, size);
        free(markup);
        if (err != ESP_OK) return err;
        if (entry < 0) return ESP_ERR_NOT_SUPPORTED;
    }
    size_t resource_size = zip_entry_size(book->zip, entry);
    if (bytes) *bytes = resource_size;
    if (!resource_size || resource_size > ZIP_STREAM_MAX) return ESP_ERR_INVALID_SIZE;
    // PNG的尺寸在前24字节；不要为每幅漫画读64KiB或完整图片。
    // PNG dimensions fit in the first24 bytes; do not read64KiB or the full comic page for each probe.
    uint8_t first[32];
    size_t size = resource_size < sizeof(first) ? resource_size : sizeof(first);
    esp_err_t err = zip_extract_prefix(book->zip, entry, first, size);
    if (err != ESP_OK) return err;
    bool png = size >= 8 && !memcmp(first, "\x89PNG\r\n\x1a\n", 8);
    if (!png && resource_size > ZIP_OUTPUT_MAX) return ESP_ERR_INVALID_SIZE;
    if (book_image_dimensions(first, size, png, width, height)) return ESP_OK;
    if (size >= 2 && first[0] == 0xff && first[1] == 0xd8) {
        // JPEG按需扩大到4KiB/64KiB；更晚帧头仍走原有有界完整提取。
        // Grow JPEG probes to4KiB/64KiB only as needed; later frames retain bounded full extraction.
        const size_t limits[] = {4096, 65536};
        for (size_t i = 0; i < sizeof(limits) / sizeof(limits[0]) && size < resource_size; ++i) {
            size = resource_size < limits[i] ? resource_size : limits[i];
            uint8_t *header = psram(size);
            if (!header) return ESP_ERR_NO_MEM;
            err = zip_extract_prefix(book->zip, entry, header, size);
            bool found = err == ESP_OK && book_image_dimensions(header, size, false, width, height);
            free(header);
            if (err != ESP_OK) return err;
            if (found) return ESP_OK;
        }
    }
    // Retain compatibility with small JPEGs whose metadata pushes the frame past 64 KiB.
    if (resource_size <= 256u * 1024u && size < resource_size && first[0] == 0xff) {
        uint8_t *header = psram(resource_size);
        if (!header) return ESP_ERR_NO_MEM;
        err = zip_extract(book->zip, entry, header, resource_size);
        bool found = err == ESP_OK && book_image_dimensions(header, resource_size, false, width, height);
        free(header);
        if (err != ESP_OK) return err;
        if (found) return ESP_OK;
    }
    return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t book_epub_image_dimensions(book_epub_t *book, size_t chapter, const char *src,
                                     unsigned *width, unsigned *height) {
    return book_epub_image_info(book, chapter, src, width, height, NULL);
}

#if KIIKO_BOARD_METALIO47

esp_err_t book_epub_suspend_io(book_epub_t *book) {
    return book && !book->source_path[0] ? ESP_FAIL : zip_suspend_io(book ? book->zip : NULL);
}
esp_err_t book_epub_resume_io(book_epub_t *book) {
    return zip_resume_io(book ? book->zip : NULL, book ? book->source_path : NULL);
}
#else
#endif

// 全书流式搜索：使用独立 zip_stream_t 与轻量 HTML 标签/实体剥离，不触碰阅读分页、CSS 或字体状态。
// Full-book streaming search: independent zip_stream_t with lightweight HTML tag/entity stripping;
// never touches active reader part streams, CSS, or font slots.
#define EPUB_SEARCH_RAW_CAP 4096u
#define EPUB_SEARCH_PLAIN_CAP 8192u
#define EPUB_SEARCH_KEEP_LEFT 128u
#define EPUB_SEARCH_KEEP_RIGHT 128u
#define EPUB_SEARCH_KEEP_TAIL (EPUB_SEARCH_KEEP_LEFT + EPUB_SEARCH_KEEP_RIGHT)

enum {
    EPUB_SC_TEXT = 0,
    EPUB_SC_TAG_NAME = 1,
    EPUB_SC_TAG_BODY = 2,
    EPUB_SC_COMMENT = 3,
    EPUB_SC_CDATA = 4,
    EPUB_SC_ENTITY = 5,
    EPUB_SC_DECL = 6,
};

struct book_epub_search {
    book_epub_t *book;
    zip_stream_t *stream;
    size_t chapter;
    size_t total_bytes;
    size_t raw_pos;
    size_t raw_len;
    size_t raw_at;
    size_t plain_len;
    size_t scan_start;
    bool eof;
    bool done;
    bool tag_closing;
    bool prev_space;
    uint8_t state;
    uint8_t skip_tag; // 0=none, 1=head, 2=style, 3=script
    uint8_t marker_stage;
    char tag_quote;
    char tag_last;
    char tag_name[16];
    size_t tag_name_len;
    uint32_t tag_start_off;
    char entity_buf[16];
    size_t entity_len;
    uint32_t entity_start_off;
    uint8_t raw_buf[EPUB_SEARCH_RAW_CAP];
    char plain[EPUB_SEARCH_PLAIN_CAP + 32];
    uint32_t src_off[EPUB_SEARCH_PLAIN_CAP + 32];
};

static void epub_sc_emit_byte(book_epub_search_t *sc, char ch, uint32_t off) {
    if (sc->plain_len >= EPUB_SEARCH_PLAIN_CAP + 28) return;
    sc->plain[sc->plain_len] = ch;
    sc->src_off[sc->plain_len] = off;
    ++sc->plain_len;
}

static void epub_sc_emit_space(book_epub_search_t *sc, uint32_t off) {
    if (!sc->prev_space && sc->plain_len > 0) {
        epub_sc_emit_byte(sc, ' ', off);
    }
    sc->prev_space = true;
}

static void epub_sc_emit_cp(book_epub_search_t *sc, uint32_t cp, uint32_t off) {
    if (cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n' || cp == 0xa0u) {
        epub_sc_emit_space(sc, off);
        return;
    }
    sc->prev_space = false;
    if (cp < 0x80u) {
        epub_sc_emit_byte(sc, (char)cp, off);
    } else if (cp < 0x800u) {
        epub_sc_emit_byte(sc, (char)(0xc0u | (cp >> 6)), off);
        epub_sc_emit_byte(sc, (char)(0x80u | (cp & 0x3fu)), off);
    } else if (cp < 0x10000u) {
        epub_sc_emit_byte(sc, (char)(0xe0u | (cp >> 12)), off);
        epub_sc_emit_byte(sc, (char)(0x80u | ((cp >> 6) & 0x3fu)), off);
        epub_sc_emit_byte(sc, (char)(0x80u | (cp & 0x3fu)), off);
    } else if (cp <= 0x10ffffu) {
        epub_sc_emit_byte(sc, (char)(0xf0u | (cp >> 18)), off);
        epub_sc_emit_byte(sc, (char)(0x80u | ((cp >> 12) & 0x3fu)), off);
        epub_sc_emit_byte(sc, (char)(0x80u | ((cp >> 6) & 0x3fu)), off);
        epub_sc_emit_byte(sc, (char)(0x80u | (cp & 0x3fu)), off);
    }
}

static bool epub_sc_decode_entity(const char *s, size_t n, uint32_t *cp) {
    if (!n) return false;
    if (s[0] == '#') {
        uint32_t val = 0;
        if (n >= 2 && (s[1] == 'x' || s[1] == 'X')) {
            if (n == 2) return false;
            for (size_t i = 2; i < n; ++i) {
                char c = s[i];
                uint32_t d;
                if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
                else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
                else return false;
                if (val > 0x10ffffu / 16u) return false;
                val = val * 16u + d;
            }
        } else {
            if (n == 1) return false;
            for (size_t i = 1; i < n; ++i) {
                if (s[i] < '0' || s[i] > '9') return false;
                if (val > 0x10ffffu / 10u) return false;
                val = val * 10u + (uint32_t)(s[i] - '0');
            }
        }
        if (!val || val > 0x10ffffu || (val >= 0xd800u && val <= 0xdfffu)) return false;
        *cp = val;
        return true;
    }
    if (n == 3 && !memcmp(s, "amp", 3)) { *cp = '&'; return true; }
    if (n == 2 && !memcmp(s, "lt", 2)) { *cp = '<'; return true; }
    if (n == 2 && !memcmp(s, "gt", 2)) { *cp = '>'; return true; }
    if (n == 4 && !memcmp(s, "quot", 4)) { *cp = '"'; return true; }
    if (n == 4 && !memcmp(s, "apos", 4)) { *cp = '\''; return true; }
    if (n == 4 && !memcmp(s, "nbsp", 4)) { *cp = 0xa0u; return true; }
    if (n == 5 && !memcmp(s, "mdash", 5)) { *cp = 0x2014u; return true; }
    if (n == 5 && !memcmp(s, "ndash", 5)) { *cp = 0x2013u; return true; }
    if (n == 6 && !memcmp(s, "hellip", 6)) { *cp = 0x2026u; return true; }
    if (n == 5 && !memcmp(s, "ldquo", 5)) { *cp = 0x201cu; return true; }
    if (n == 5 && !memcmp(s, "rdquo", 5)) { *cp = 0x201du; return true; }
    if (n == 5 && !memcmp(s, "lsquo", 5)) { *cp = 0x2018u; return true; }
    if (n == 5 && !memcmp(s, "rsquo", 5)) { *cp = 0x2019u; return true; }
    if (n == 6 && !memcmp(s, "middot", 6)) { *cp = 0x00b7u; return true; }
    return false;
}

static bool epub_sc_is_block(const char *nm) {
    if (!nm[0]) return false;
    if (nm[0] == 'h' && nm[1] >= '1' && nm[1] <= '6' && !nm[2]) return true;
    static const char *const k_blocks[] = {
        "p", "div", "br", "hr", "li", "tr", "td", "th", "blockquote", "section",
        "article", "header", "footer", "nav", "aside", "pre", "dt", "dd", "figcaption"
    };
    for (size_t i = 0; i < sizeof(k_blocks) / sizeof(k_blocks[0]); ++i)
        if (!strcmp(nm, k_blocks[i])) return true;
    return false;
}

static void epub_sc_finish_tag(book_epub_search_t *sc, bool self_closing) {
    sc->tag_name[sc->tag_name_len] = 0;
    const char *colon = strchr(sc->tag_name, ':');
    const char *nm = colon ? colon + 1 : sc->tag_name;
    if (sc->skip_tag) {
        if (sc->tag_closing &&
            ((sc->skip_tag == 1 && !strcmp(nm, "head")) ||
             (sc->skip_tag == 2 && !strcmp(nm, "style")) ||
             (sc->skip_tag == 3 && !strcmp(nm, "script")))) {
            sc->skip_tag = 0;
        }
        return;
    }
    if (!sc->tag_closing && !self_closing) {
        if (!strcmp(nm, "head")) { sc->skip_tag = 1; return; }
        if (!strcmp(nm, "style")) { sc->skip_tag = 2; return; }
        if (!strcmp(nm, "script")) { sc->skip_tag = 3; return; }
    }
    if (epub_sc_is_block(nm)) epub_sc_emit_space(sc, sc->tag_start_off);
}

static void epub_sc_emit_raw_text(book_epub_search_t *sc, uint8_t c, uint32_t off) {
    if (sc->skip_tag) return;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        epub_sc_emit_space(sc, off);
    } else {
        sc->prev_space = false;
        epub_sc_emit_byte(sc, (char)c, off);
    }
}

static bool epub_sc_flush(book_epub_search_t *sc, book_epub_search_cb_t cb, void *user, bool is_eof) {
    if (!sc->plain_len) return true;
    size_t scan_limit = is_eof ? sc->plain_len
        : (sc->plain_len > EPUB_SEARCH_KEEP_RIGHT ? sc->plain_len - EPUB_SEARCH_KEEP_RIGHT : 0);
    if (!is_eof) {
        while (scan_limit > sc->scan_start && ((uint8_t)sc->plain[scan_limit] & 0xc0u) == 0x80u)
            --scan_limit;
    }
    sc->plain[sc->plain_len] = 0;
    bool cont = true;
    if (scan_limit > sc->scan_start) {
        cont = cb(sc->plain, sc->plain_len, sc->src_off, 0, sc->scan_start, scan_limit, user);
    }
    if (!cont || is_eof) {
        sc->plain_len = 0;
        sc->scan_start = 0;
        return cont;
    }
    size_t shift = sc->plain_len > EPUB_SEARCH_KEEP_TAIL ? sc->plain_len - EPUB_SEARCH_KEEP_TAIL : 0;
    while (shift < scan_limit && ((uint8_t)sc->plain[shift] & 0xc0u) == 0x80u) ++shift;
    size_t keep = sc->plain_len - shift;
    memmove(sc->plain, sc->plain + shift, keep);
    memmove(sc->src_off, sc->src_off + shift, keep * sizeof(uint32_t));
    sc->plain_len = keep;
    sc->scan_start = scan_limit > shift ? scan_limit - shift : 0;
    return true;
}

esp_err_t book_epub_search_open(book_epub_t *book, size_t chapter, book_epub_search_t **out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    if (!book || chapter >= book->count) return ESP_ERR_INVALID_ARG;
    if (book->chapters[chapter].media_kind) return ESP_OK; // 漫画直连图片页无正文可搜 / Skip image-only spine items
    int zip_index = book->chapters[chapter].zip_index;
    size_t bytes = zip_index >= 0 ? zip_entry_size(book->zip, zip_index) : 0;
    if (zip_index < 0 || !bytes) return ESP_OK;
    book_epub_search_t *sc = psram(sizeof(*sc));
    if (!sc) return ESP_ERR_NO_MEM;
    memset(sc, 0, offsetof(book_epub_search_t, raw_buf));
    sc->book = book;
    sc->chapter = chapter;
    sc->total_bytes = bytes;
    esp_err_t err = zip_stream_open(book->zip, zip_index, &sc->stream);
    if (err != ESP_OK) { free(sc); return err; }
    *out = sc;
    return ESP_OK;
}

void book_epub_search_close(book_epub_search_t *sc) {
    if (!sc) return;
    zip_stream_close(sc->stream);
    free(sc);
}

int book_epub_search_step(book_epub_search_t *sc, size_t max_raw_bytes,
                          book_epub_search_cb_t cb, void *user, size_t *raw_advanced) {
    if (raw_advanced) *raw_advanced = 0;
    if (!sc || !cb) return -1;
    if (sc->done) return 0;
    size_t processed = 0;
    if (!max_raw_bytes) max_raw_bytes = 64u * 1024u;
    while (processed < max_raw_bytes) {
        if (sc->raw_at >= sc->raw_len) {
            if (sc->eof) {
                if (sc->state == EPUB_SC_ENTITY && !sc->skip_tag) {
                    epub_sc_emit_raw_text(sc, '&', sc->entity_start_off);
                    for (size_t k = 0; k < sc->entity_len; ++k)
                        epub_sc_emit_raw_text(sc, (uint8_t)sc->entity_buf[k], sc->entity_start_off);
                    sc->state = EPUB_SC_TEXT;
                }
                (void)epub_sc_flush(sc, cb, user, true);
                sc->done = true;
                if (raw_advanced) *raw_advanced = processed;
                return 0;
            }
            size_t got = 0;
            esp_err_t err = zip_stream_read(sc->stream, sc->raw_buf, sizeof(sc->raw_buf), &got);
            if (err != ESP_OK) {
                sc->done = true;
                if (raw_advanced) *raw_advanced = processed;
                return -1;
            }
            sc->raw_at = 0;
            sc->raw_len = got;
            if (!got) { sc->eof = true; continue; }
        }
        uint8_t c = sc->raw_buf[sc->raw_at++];
        uint32_t cur_off = (uint32_t)sc->raw_pos++;
        ++processed;

        reprocess:
        switch (sc->state) {
        case EPUB_SC_TEXT:
            if (c == '<') {
                sc->tag_start_off = cur_off;
                sc->tag_name_len = 0;
                sc->tag_closing = false;
                sc->tag_quote = 0;
                sc->tag_last = 0;
                sc->state = EPUB_SC_TAG_NAME;
            } else if (!sc->skip_tag && c == '&') {
                sc->entity_start_off = cur_off;
                sc->entity_len = 0;
                sc->state = EPUB_SC_ENTITY;
            } else {
                epub_sc_emit_raw_text(sc, c, cur_off);
            }
            break;

        case EPUB_SC_TAG_NAME:
            if (sc->skip_tag && !sc->tag_closing && sc->tag_name_len == 0) {
                if (c == '/') { sc->tag_closing = true; break; }
                sc->state = EPUB_SC_TEXT;
                break;
            }
            if (!sc->tag_closing && sc->tag_name_len == 0) {
                if (c == '/') { sc->tag_closing = true; break; }
                if (c == '?') { sc->state = EPUB_SC_DECL; break; }
                if (c == '!') { sc->tag_name[sc->tag_name_len++] = '!'; break; }
            }
            if (sc->tag_name_len > 0 && sc->tag_name[0] == '!') {
                if (c == '>') { sc->state = EPUB_SC_TEXT; break; }
                if (sc->tag_name_len < 8) sc->tag_name[sc->tag_name_len++] = (char)c;
                if (sc->tag_name_len == 3 && !memcmp(sc->tag_name, "!--", 3)) {
                    sc->state = EPUB_SC_COMMENT;
                    sc->marker_stage = 0;
                } else if (sc->tag_name_len == 8 && !memcmp(sc->tag_name, "![CDATA[", 8)) {
                    sc->state = EPUB_SC_CDATA;
                    sc->marker_stage = 0;
                } else if (sc->tag_name_len >= 2 && sc->tag_name[1] != '-' && sc->tag_name[1] != '[') {
                    sc->state = EPUB_SC_DECL;
                } else if (sc->tag_name_len == 3 && sc->tag_name[1] == '-' && sc->tag_name[2] != '-') {
                    sc->state = EPUB_SC_DECL;
                } else if (sc->tag_name_len >= 3 && sc->tag_name[1] == '[' &&
                           memcmp(sc->tag_name, "![CDATA[", sc->tag_name_len) != 0) {
                    sc->state = EPUB_SC_DECL;
                }
                break;
            }
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == ':' || c == '-' || c == '_') {
                if (sc->tag_name_len < sizeof(sc->tag_name) - 1)
                    sc->tag_name[sc->tag_name_len++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
            } else if (c == '>') {
                epub_sc_finish_tag(sc, false);
                sc->state = EPUB_SC_TEXT;
            } else {
                sc->tag_quote = (c == '"' || c == '\'') ? (char)c : 0;
                sc->tag_last = (c == ' ' || c == '\t' || c == '\r' || c == '\n') ? 0 : (char)c;
                sc->state = EPUB_SC_TAG_BODY;
            }
            break;

        case EPUB_SC_TAG_BODY:
            if (sc->tag_quote) {
                if (c == (uint8_t)sc->tag_quote) sc->tag_quote = 0;
            } else if (c == '"' || c == '\'') {
                sc->tag_quote = (char)c;
            } else if (c == '>') {
                epub_sc_finish_tag(sc, sc->tag_last == '/');
                sc->state = EPUB_SC_TEXT;
            } else if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                sc->tag_last = (char)c;
            }
            break;

        case EPUB_SC_COMMENT:
            if (c == '-') {
                if (sc->marker_stage < 2) ++sc->marker_stage;
            } else if (c == '>' && sc->marker_stage == 2) {
                sc->state = EPUB_SC_TEXT;
                sc->marker_stage = 0;
            } else {
                sc->marker_stage = 0;
            }
            break;

        case EPUB_SC_CDATA:
            if (c == ']') {
                if (sc->marker_stage < 2) ++sc->marker_stage;
                else epub_sc_emit_raw_text(sc, ']', cur_off);
            } else if (c == '>' && sc->marker_stage == 2) {
                sc->state = EPUB_SC_TEXT;
                sc->marker_stage = 0;
            } else {
                while (sc->marker_stage) {
                    epub_sc_emit_raw_text(sc, ']', cur_off);
                    --sc->marker_stage;
                }
                epub_sc_emit_raw_text(sc, c, cur_off);
            }
            break;

        case EPUB_SC_ENTITY:
            if (c == ';') {
                uint32_t cp = 0;
                if (epub_sc_decode_entity(sc->entity_buf, sc->entity_len, &cp)) {
                    epub_sc_emit_cp(sc, cp, sc->entity_start_off);
                } else {
                    epub_sc_emit_raw_text(sc, '&', sc->entity_start_off);
                    for (size_t k = 0; k < sc->entity_len; ++k)
                        epub_sc_emit_raw_text(sc, (uint8_t)sc->entity_buf[k], sc->entity_start_off);
                    epub_sc_emit_raw_text(sc, ';', cur_off);
                }
                sc->state = EPUB_SC_TEXT;
            } else if (sc->entity_len < sizeof(sc->entity_buf) - 1 &&
                       ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '#')) {
                sc->entity_buf[sc->entity_len++] = (char)c;
            } else {
                epub_sc_emit_raw_text(sc, '&', sc->entity_start_off);
                for (size_t k = 0; k < sc->entity_len; ++k)
                    epub_sc_emit_raw_text(sc, (uint8_t)sc->entity_buf[k], sc->entity_start_off);
                sc->state = EPUB_SC_TEXT;
                goto reprocess;
            }
            break;

        case EPUB_SC_DECL:
            if (c == '>') sc->state = EPUB_SC_TEXT;
            break;
        }

        if (sc->plain_len >= EPUB_SEARCH_PLAIN_CAP - 32) {
            if (!epub_sc_flush(sc, cb, user, false)) {
                sc->done = true;
                if (raw_advanced) *raw_advanced = processed;
                return 0;
            }
        }
    }
    if (raw_advanced) *raw_advanced = processed;
    return 1;
}

esp_err_t book_epub_search_title(book_epub_t *book, size_t chapter, size_t source_offset,
                                 char *buf, size_t cap) {
    if (!book || !buf || !cap || chapter >= book->count) return ESP_ERR_INVALID_ARG;
    buf[0] = 0;
    size_t nav_count = book_epub_navigation_count(book);
    size_t best = SIZE_MAX;
    size_t first_in_ch = SIZE_MAX;
    size_t best_off = 0;
    bool have_best_off = false;
    for (size_t i = 0; i < nav_count; ++i) {
        if (book_epub_navigation_chapter(book, i) != chapter) continue;
        if (first_in_ch == SIZE_MAX) first_in_ch = i;
        size_t off = book_epub_navigation_source_offset(book, i);
        if (source_offset == SIZE_MAX) { best = i; break; }
        if (off == SIZE_MAX) {
            if (!have_best_off) best = i;
        } else if (off <= source_offset && (!have_best_off || off >= best_off)) {
            best = i;
            best_off = off;
            have_best_off = true;
        }
    }
    if (best == SIZE_MAX) best = first_in_ch;
    if (best != SIZE_MAX && book_epub_navigation_title(book, best, buf, cap) == ESP_OK && buf[0])
        return ESP_OK;
    if (book_epub_chapter_title(book, chapter, buf, cap) == ESP_OK && buf[0])
        return ESP_OK;
    snprintf(buf, cap, "第 %u 节", (unsigned)chapter + 1);
    return ESP_OK;
}
