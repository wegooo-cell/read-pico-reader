/* SPDX-License-Identifier: Apache-2.0
 * 中文：只缓存当前阅读章节的完整摘句，章节变化替换单个缓存；摘句沿用图书缓存原子外壳，渲染不读卡；最多检查32KiB已解析正文。
 * English: Cache a complete sentence for the current chapter, replacing one cache on chapter changes. Sentence caches reuse atomic book-cache files; rendering never reads media, and extraction examines at most 32 KiB of parsed text.
 */
#include "book_excerpt.h"
#include "book_index_cache.h"
#include <string.h>
static uint32_t checksum(const char *s,uint32_t chapter) {
    uint32_t h=(2166136261u^chapter)*16777619u;
    for (; *s; ++s) h=(h^(uint8_t)*s)*16777619u;
    return h;
}
typedef struct { uint32_t chapter,checksum; char text[BOOK_EXCERPT_CAP]; } excerpt_t;
bool book_excerpt_load(const char *source,uint32_t chapter,char out[BOOK_EXCERPT_CAP]) {
    if (!out) return false;
    out[0]=0;
    char path[160]; book_index_cache_header_t key;
    if (!book_index_cache_prepare(source,"quote",2,path,sizeof(path),&key)) return false;
    FILE *file=book_index_cache_open_read(path,&key);
    if (!file) return false;
    excerpt_t value;
    bool ok=fread(&value,1,sizeof(value),file)==sizeof(value) && fgetc(file)==EOF;
    fclose(file);
    ok=ok && value.chapter==chapter && strnlen(value.text,sizeof(value.text))<sizeof(value.text) && value.text[0] && value.checksum==checksum(value.text,value.chapter);
    if (ok) memcpy(out,value.text,sizeof(value.text));
    return ok;
}
static unsigned decode(const char *s, size_t remain, uint32_t *cp) {
    unsigned c=(uint8_t)s[0], n=c<128?1:c>=0xc2&&c<=0xdf?2:c<=0xef&&c>=0xe0?3:c>=0xf0&&c<=0xf4?4:0;
    if (!n || n>remain) return 0;
    *cp=c & (n==1?127:n==2?31:n==3?15:7);
    for (unsigned i=1;i<n;++i) { if (((uint8_t)s[i]&0xc0)!=0x80) return 0; *cp=(*cp<<6)|((uint8_t)s[i]&63); }
    if ((n==2&&*cp<128)||(n==3&&*cp<0x800)||(n==4&&*cp<0x10000)||(*cp>=0xd800&&*cp<=0xdfff)||*cp>0x10ffff) return 0;
    return n;
}
static bool sentence(const char *s,size_t len,unsigned minimum,char *out) {
    size_t start=0; unsigned units=0,chars=0;
    for (size_t i=0;i<len;) {
        uint32_t cp; unsigned n=decode(s+i,len-i,&cp);
        if (!n) { ++i; start=i; units=chars=0; continue; }
        if (cp=='\n'||cp=='\r'||cp==0xfffc) { i+=n; start=i; units=chars=0; continue; }
        if (!chars && (cp<=32||cp==0x3000||cp==0x201c||cp==0x2018)) { i+=n; start=i; continue; }
        units+=cp<128?1:2; ++chars;
        bool end=cp==0x3002||cp==0xff01||cp==0xff1f||cp=='!'||cp=='?' ||
            (cp=='.' && (i+n==len||s[i+n]==' '||s[i+n]=='\n'||s[i+n]=='\r'));
        i+=n;
        if (end) {
            if (chars>=minimum && units<=50 && i-start<BOOK_EXCERPT_CAP) { memcpy(out,s+start,i-start); out[i-start]=0; return true; }
            start=i; units=chars=0;
        }
    }
    return false;
}
void book_excerpt_offer(const char *source,uint32_t chapter,const html_text_t *text) {
    if (!source || !text || !text->utf8 || !text->len) return;
    excerpt_t value={.chapter=chapter};
    if (book_excerpt_load(source,chapter,value.text)) return;
    size_t budget=32768;
    bool plain = !text->count || text->blocks[0].reader_heading == BOOK_HEADING_TXT;
    if (plain) sentence(text->utf8,text->len<budget?text->len:budget,8,value.text);
    for (size_t i=0; !plain&&i<text->count&&budget&&!value.text[0]; ++i) {
        const blk_t *b=&text->blocks[i];
        if (b->heading||b->auxiliary||b->linked||b->image>=0||b->offset>=text->len) continue;
        size_t n=b->len;
        if (n>text->len-b->offset) n=text->len-b->offset;
        if (n>budget) n=budget;
        sentence(text->utf8+b->offset,n,8,value.text); budget-=n;
    }
    if (!value.text[0]) return;
    value.checksum=checksum(value.text,chapter);
    char path[160],temp[176]; book_index_cache_header_t key;
    if (!book_index_cache_prepare(source,"quote",2,path,sizeof(path),&key)) return;
    FILE *file=book_index_cache_open_write(path,&key,temp,sizeof(temp));
    if (file) book_index_cache_finish_write(file,temp,path,fwrite(&value,1,sizeof(value),file)==sizeof(value));
}

typedef struct {
    uint32_t chapter, offset, checksum;
    char text[BOOK_EXCERPT_CAP];
} position_excerpt_t;
static struct {
    book_index_cache_header_t key;
    position_excerpt_t record;
    bool valid, saved;
} s_ticket_excerpt;

static bool ticket_excerpt_key(const char *source, const book_progress_t *position,
                               char path[160], book_index_cache_header_t *key) {
    return book_index_cache_prepare(source, "ticket-quote", 1, path, 160, key) &&
        key->source_size == position->file_size;
}

static bool ticket_excerpt_matches(const book_index_cache_header_t *key, const book_progress_t *position) {
    return s_ticket_excerpt.valid && s_ticket_excerpt.key.path_hash == key->path_hash &&
        s_ticket_excerpt.key.source_size == key->source_size && s_ticket_excerpt.key.modified == key->modified &&
        s_ticket_excerpt.record.chapter == position->chapter && s_ticket_excerpt.record.offset == position->byte_off;
}

bool book_excerpt_load_position(const char *source, const book_progress_t *position, char out[BOOK_EXCERPT_CAP]) {
    if (!out) return false;
    out[0] = 0;
    if (!position) return false;
    char path[160];
    book_index_cache_header_t key;
    if (!ticket_excerpt_key(source, position, path, &key)) return false;
    if (ticket_excerpt_matches(&key, position) && s_ticket_excerpt.record.text[0]) {
        memcpy(out, s_ticket_excerpt.record.text, BOOK_EXCERPT_CAP);
        return true;
    }
    FILE *file = book_index_cache_open_read(path, &key);
    if (file) {
        position_excerpt_t value;
        const bool read = fread(&value, 1, sizeof(value), file) == sizeof(value) && fgetc(file) == EOF;
        fclose(file);
        if (read && value.chapter == position->chapter && value.offset == position->byte_off &&
            value.text[0] && memchr(value.text, 0, sizeof(value.text)) &&
            value.checksum == checksum(value.text, value.chapter ^ value.offset)) {
            memcpy(out, value.text, BOOK_EXCERPT_CAP);
            return true;
        }
    }
    return book_excerpt_load(source, position->chapter, out);
}

static void excerpt_fragment(const char *text, size_t length, char out[BOOK_EXCERPT_CAP]) {
    size_t start = 0, stop = 0;
    unsigned units = 0;
    for (size_t i = 0; i < length;) {
        uint32_t cp;
        const unsigned size = decode(text + i, length - i, &cp);
        const bool boundary = !size || cp == '\n' || cp == '\r' || cp == 0xfffc;
        if (boundary || (!units && (cp <= 32 || cp == 0x3000))) {
            if (units >= 8) break;
            i += size ? size : 1;
            start = stop = i;
            units = 0;
            continue;
        }
        units += cp < 128 ? 1 : 2;
        if (units > 42) break;
        stop = i += size;
    }
    while (stop > start && (unsigned char)text[stop - 1] <= ' ') --stop;
    if (stop > start) {
        memcpy(out, text + start, stop - start);
        strcpy(out + stop - start, "…");
    }
}

static void ticket_excerpt_extract(const html_text_t *text, size_t page, bool plain, size_t anchor, char *out) {
    size_t start = anchor <= page ? anchor : 0, end = text->len;
    for (size_t i = 0; i < text->count; ++i) {
        const blk_t *b = &text->blocks[i];
        const bool heading = plain ? b->reader_heading == BOOK_HEADING_TXT : b->chapter_start;
        if (!heading || !b->len || b->auxiliary || b->repeated_heading || b->offset < start || b->offset >= end) continue;
        if (b->offset > page) { end = b->offset; break; }
        const size_t after = b->offset + (b->len < end - b->offset ? b->len : end - b->offset);
        if (after <= page) start = after;
    }

    size_t budget = 32768;
    if (plain || !text->count) {
        const size_t length = end - start < budget ? end - start : budget;
        if (!sentence(text->utf8 + start, length, 3, out)) excerpt_fragment(text->utf8 + start, length, out);
        return;
    }
    const char *fallback = NULL;
    size_t fallback_length = 0;
    for (size_t i = 0; i < text->count && budget; ++i) {
        const blk_t *b = &text->blocks[i];
        if (b->offset >= end) break;
        if (b->offset < start || b->heading || b->heading_subtitle || b->auxiliary || b->linked || b->image >= 0) continue;
        size_t length = b->len < end - b->offset ? b->len : end - b->offset;
        if (length > budget) length = budget;
        if (sentence(text->utf8 + b->offset, length, 3, out)) return;
        if (length && !fallback) { fallback = text->utf8 + b->offset; fallback_length = length; }
        budget -= length;
    }
    if (fallback) excerpt_fragment(fallback, fallback_length, out);
}

void book_excerpt_offer_position(const char *source, const book_progress_t *position,
                                 const html_text_t *text, bool plain, size_t anchor, bool saved) {
    if (!position || !text || !text->utf8 || position->byte_off < text->part_base) return;
    const size_t page = position->byte_off - text->part_base;
    if (page >= text->len) return;
    char path[160], temp[176];
    book_index_cache_header_t key;
    if (!ticket_excerpt_key(source, position, path, &key)) return;
    if (!ticket_excerpt_matches(&key, position)) {
        s_ticket_excerpt.key = key;
        s_ticket_excerpt.record = (position_excerpt_t){.chapter=position->chapter,.offset=position->byte_off};
        ticket_excerpt_extract(text, page, plain, anchor, s_ticket_excerpt.record.text);
        s_ticket_excerpt.record.checksum = checksum(s_ticket_excerpt.record.text, position->chapter ^ position->byte_off);
        s_ticket_excerpt.valid = true;
        s_ticket_excerpt.saved = false;
    }
    if (!saved || s_ticket_excerpt.saved || !s_ticket_excerpt.record.text[0]) return;
    FILE *file = book_index_cache_open_write(path, &key, temp, sizeof(temp));
    if (file) s_ticket_excerpt.saved = book_index_cache_finish_write(file, temp, path,
        fwrite(&s_ticket_excerpt.record, 1, sizeof(s_ticket_excerpt.record), file) == sizeof(s_ticket_excerpt.record));
}
