/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 版本化小端进度记录，以完整路径校验哈希碰撞。
 * Versioned little-endian progress records with full-path collision checks.
 *
 * 冻结：旧进度兼容 rp_books 命名空间；不擦除分区、不覆盖碰撞书籍。为可靠最近阅读排序，
 * v2 改用持久序号，v1 仍可恢复但排序为 0；遗忘只清指定路径，部分失败允许重试。
 * Frozen: retain compatibility with rp_books; never erase partitions or overwrite collisions. Recent ordering uses
 * persistent v2 sequences; v1 resumes with order zero. Forget only the given path, retrying partial failures.
 */
#include "book_progress.h"
#include "book_card_records.h"
#include "book_font_size.h"
#include "book_store.h"
#if KIIKO_S31_SINGLE_READER
#include "kiiko_board_config.h"
#endif

#include <inttypes.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "nvs.h"
#ifdef ESP_PLATFORM
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
#include "read_pico_sd.h"
#endif
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("Os")
#endif
#endif

#define PATH_CAP BOOK_STORE_PATH_MAX
#define HEADER_SIZE 24
#define RECORD_CAP (HEADER_SIZE + PATH_CAP)
static const char* TAG = "book_progress";
#if KIIKO_BOARD_METALIO47
static const char* NS = "mt_books";
#else
static const char* NS = "rp_books";
#endif

// 列表拓扑仅在 HTTP 停止并 join 后修改；HTTP 只原子标记已有节点。
// Mutate list topology only after HTTP stops and joins; HTTP only atomically marks existing nodes.
struct book_progress_watch {
    char path[PATH_CAP];
    atomic_bool invalidated;
    struct book_progress_watch* next;
};
static book_progress_watch_t* s_watches;
static atomic_uint s_progress_revision;
uint32_t book_progress_revision(void){return atomic_load_explicit(&s_progress_revision,memory_order_relaxed);}
void book_progress_notify_changed(void){atomic_fetch_add_explicit(&s_progress_revision,1,memory_order_relaxed);}

static bool path_valid(const char* path) {
    return path != NULL && path[0] != '\0' && strnlen(path, PATH_CAP) < PATH_CAP;
}

book_progress_watch_t* book_progress_watch_create(const char* path) {
    if (!path_valid(path)) return NULL;
    book_progress_watch_t* watch = malloc(sizeof(*watch));
    if (!watch) return NULL;
    strcpy(watch->path, path);
    atomic_init(&watch->invalidated, false);
    watch->next = s_watches;
    s_watches = watch;
    return watch;
}

bool book_progress_watch_invalidated(const book_progress_watch_t* watch) {
    return watch && atomic_load(&watch->invalidated);
}

void book_progress_watch_destroy(book_progress_watch_t* watch) {
    book_progress_watch_t** p = &s_watches;
    while (*p && *p != watch) p = &(*p)->next;
    if (*p) { *p = watch->next; free(watch); }
}

static void make_key(const char* path, char key[11]) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char* p = (const unsigned char*)path; *p; ++p) {
        hash = (hash ^ *p) * UINT32_C(16777619);
    }
    snprintf(key, 11, "b_%08" PRIx32, hash);
}

static uint32_t get32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put32(uint8_t* p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

static bool record_valid(const uint8_t* data, size_t len) {
    if (len < HEADER_SIZE + 2 || len > RECORD_CAP || memcmp(data, "RPB", 3) != 0 ||
        (data[3] != 1 && data[3] != 2)) return false;
    size_t path_len = len - HEADER_SIZE;
    if (data[3] == 1 && (path_len > 160 || data[23] != 0)) return false;
    return ((size_t)data[22] | ((size_t)data[23] << 8)) == path_len &&
        strnlen((const char*)data + HEADER_SIZE, path_len) == path_len - 1;
}

static esp_err_t warn_error(esp_err_t err) {
    if (err != ESP_OK) ESP_LOGW(TAG, "progress persistence: %s", esp_err_to_name(err));
    return err;
}

#ifdef ESP_PLATFORM
#include "book_progress_files.inc"
#else
void book_progress_prepare(void) {}
void book_progress_prepare_at_boot(void) {}
#endif

static esp_err_t read_record(nvs_handle_t h, const char *key, uint8_t *data, size_t *len) {
#ifdef ESP_PLATFORM
    size_t capacity=*len;
    bool from_active=false;
    esp_err_t disk_error = disk_read_ex(key,data,len,NULL,&from_active);
    if(disk_error==ESP_OK && from_active)return ESP_OK;
    if(!h)return disk_error;
    uint8_t legacy[RECORD_CAP];size_t legacy_len=sizeof(legacy);
    esp_err_t err=nvs_get_blob(h,key,legacy,&legacy_len);
    if(err==ESP_OK && record_valid(legacy,legacy_len) &&
        (disk_error!=ESP_OK || record_newer(legacy,data))) {
        if(capacity<legacy_len)return ESP_ERR_INVALID_SIZE;
        memcpy(data,legacy,legacy_len);*len=legacy_len;return ESP_OK;
    }
    if(disk_error==ESP_OK)return ESP_OK;
    if(err==ESP_OK)return ESP_ERR_INVALID_STATE;
    return err==ESP_ERR_NVS_NOT_FOUND && disk_error!=ESP_ERR_NVS_NOT_FOUND ? disk_error : err;
#else
    return h ? nvs_get_blob(h, key, data, len) : ESP_ERR_NVS_NOT_FOUND;
#endif
}

// 旧18/19px记录仍有效，仅迁移字号，保留原阅读位置。/ Legacy 18/19px records retain their position while their size migrates to the new minimum.
static esp_err_t progress_read_checked(nvs_handle_t h, const char* path, uint32_t size, book_progress_t* out) {
    if (!path_valid(path) || !out) return ESP_ERR_INVALID_ARG;
    char key[11];
    make_key(path, key);
    uint8_t data[RECORD_CAP];
    size_t len = sizeof(data);
    esp_err_t err = read_record(h, key, data, &len);
    if (err != ESP_OK) return err;
    if (!record_valid(data, len) || strcmp((const char*)data + HEADER_SIZE, path) ||
        data[14] < 18 || data[14] > BOOK_READER_PX_MAX || data[15] > 100)
        return ESP_ERR_INVALID_STATE;
    if (get32(data + 4) != size) return ESP_ERR_NVS_NOT_FOUND;
    *out = (book_progress_t){
        .file_size = get32(data + 4), .chapter = (uint16_t)(data[8] | (data[9] << 8)),
        .byte_off = get32(data + 10), .px = data[14] < BOOK_READER_PX_MIN ? BOOK_READER_PX_MIN : data[14], .pct = data[15],
        .last_open_s = data[3] == 2 ? get32(data + 16) : 0,
    };
    return ESP_OK;
}
static bool progress_read(nvs_handle_t h, const char* path, uint32_t size, book_progress_t* out) {
    return progress_read_checked(h, path, size, out) == ESP_OK;
}

esp_err_t book_progress_load_checked(const char* path, uint32_t size, book_progress_t* out) {
    if (!path_valid(path) || !out) return ESP_ERR_INVALID_ARG;
#ifdef ESP_PLATFORM
    esp_err_t storage = disk_prepare();
    // 挂载失败仍可读取已校验的旧NVS记录；没有有效副本时保留错误，禁止当作零进度。
    // A mount failure may still leave a valid legacy NVS record; retain errors when no checked copy exists.
#endif
    nvs_handle_t h = 0;
    esp_err_t opened = nvs_open(NS, NVS_READONLY, &h);
    if (opened != ESP_OK && opened != ESP_ERR_NVS_NOT_FOUND) {
#ifdef ESP_PLATFORM
        esp_err_t existing = progress_read_checked(0, path, size, out);
        return existing == ESP_OK ? ESP_OK : storage != ESP_OK ? storage : opened;
#else
        return opened;
#endif
    }
    esp_err_t err = progress_read_checked(h, path, size, out);
    if (h) nvs_close(h);
#ifdef ESP_PLATFORM
    if (err != ESP_OK && storage != ESP_OK) return storage;
#endif
    return err;
}

bool book_progress_load(const char* path, uint32_t size, book_progress_t* out) {
    return book_progress_load_checked(path, size, out) == ESP_OK;
}

bool book_progress_load_batch(book_progress_query_t *queries, size_t count) {
    if (!queries || !count || count > BOOK_PROGRESS_BATCH_MAX) return false;
    for (size_t i=0; i<count; ++i) queries[i].found=false;
    nvs_handle_t h = 0;
    esp_err_t err=nvs_open(NS,NVS_READONLY,&h);
    if (err != ESP_OK) h = 0;
#ifdef ESP_PLATFORM
    if (!disk_available() && err != ESP_OK)
#else
    if (err != ESP_OK)
#endif
        return err == ESP_ERR_NVS_NOT_FOUND;
    for (size_t i=0; i<count; ++i)
        queries[i].found=progress_read(h,queries[i].path,queries[i].file_size,&queries[i].progress);
    if (h) nvs_close(h);
    return true;
}

#ifdef ESP_PLATFORM
typedef struct {nvs_handle_t h;book_progress_record_fn visit;void *ctx;bool from_active;} progress_record_walk_t;
static esp_err_t visit_checked_file(const char *key,const uint8_t *value,size_t size,void *ctx) {
    progress_record_walk_t *walk=ctx;
    if(!record_valid(value,size))return ESP_OK;
    if(!walk->from_active && walk->h){
        uint8_t legacy[RECORD_CAP];size_t legacy_len=sizeof(legacy);
        if(nvs_get_blob(walk->h,key,legacy,&legacy_len)==ESP_OK && record_valid(legacy,legacy_len) &&
           record_newer(legacy,value))
            return walk->visit(key,legacy,legacy_len,walk->ctx);
    }
    return walk->visit(key,value,size,walk->ctx);
}
#endif

esp_err_t book_progress_records(book_progress_record_fn visit, void *ctx) {
    if (!visit) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h=0;esp_err_t opened=nvs_open(NS,NVS_READONLY,&h);
    if(opened!=ESP_OK)h=0;
#ifdef ESP_PLATFORM
    progress_seen_t visited_ok={0};
    progress_record_walk_t walk={h,visit,ctx,false};
    esp_err_t file_err=disk_walk_ex(visit_checked_file,&walk,false,&visited_ok,&walk.from_active);
    if(file_err!=ESP_OK){progress_seen_free(&visited_ok);if(h)nvs_close(h);return file_err;}
#endif
    if(opened==ESP_ERR_NVS_NOT_FOUND){
#ifdef ESP_PLATFORM
        progress_seen_free(&visited_ok);
#endif
        return ESP_OK;
    }
    if(opened!=ESP_OK){
#ifdef ESP_PLATFORM
        progress_seen_free(&visited_ok);
#endif
        return warn_error(opened);
    }
    nvs_iterator_t it=NULL;
    esp_err_t err=nvs_entry_find(NVS_DEFAULT_PART_NAME,NS,NVS_TYPE_BLOB,&it);
    uint8_t data[RECORD_CAP];
    while(err==ESP_OK){
        nvs_entry_info_t info;
        if(nvs_entry_info(it,&info)==ESP_OK){
            size_t len=sizeof(data);
#ifdef ESP_PLATFORM
            uint32_t khash=0;
            if(!visited_ok.overflow && progress_key_hash(info.key,&khash) && progress_seen_has(&visited_ok,khash)){
                err=nvs_entry_next(&it);continue;
            }
            if(disk_read(info.key,data,&len,NULL)==ESP_OK){err=nvs_entry_next(&it);continue;}
            len=sizeof(data);
#endif
            if(nvs_get_blob(h,info.key,data,&len)==ESP_OK && record_valid(data,len) &&
               (err=visit(info.key,data,len,ctx))!=ESP_OK)break;
        }
        err=nvs_entry_next(&it);
    }
    nvs_release_iterator(it);nvs_close(h);
#ifdef ESP_PLATFORM
    progress_seen_free(&visited_ok);
#endif
    return err==ESP_ERR_NVS_NOT_FOUND?ESP_OK:err;
}

typedef struct {
    book_progress_visit_fn visit;
    void *ctx;
} progress_walk_t;

static esp_err_t visit_progress(const char *key, const uint8_t *data, size_t len, void *ctx) {
    (void)key;
    (void)len;
    progress_walk_t *walk = ctx;
    if (data[14] < 18 || data[14] > BOOK_READER_PX_MAX || data[15] > 100) return ESP_OK;
    book_progress_t value = {
        .file_size = get32(data + 4), .chapter = (uint16_t)(data[8] | (data[9] << 8)),
        .byte_off = get32(data + 10), .px = data[14] < BOOK_READER_PX_MIN ? BOOK_READER_PX_MIN : data[14], .pct = data[15],
        .last_open_s = data[3] == 2 ? get32(data + 16) : 0,
    };
    return walk->visit((const char *)data + HEADER_SIZE, &value, walk->ctx) ? ESP_OK : ESP_ERR_NOT_FINISHED;
}

esp_err_t book_progress_list(book_progress_visit_fn visit, void *ctx) {
    if (!visit) return ESP_ERR_INVALID_ARG;
    progress_walk_t walk = {.visit = visit, .ctx = ctx};
    esp_err_t err = book_progress_records(visit_progress, &walk);
    return err == ESP_ERR_NOT_FINISHED ? ESP_OK : err;
}

// 旧记录必须可识别且属于同一路径；损坏或未知版本也不盲目覆盖。
// Existing records must be recognized and owned by this path; preserve corrupt or unknown versions too.
static esp_err_t check_owner(nvs_handle_t h, const char* key, const char* path) {
    uint8_t data[RECORD_CAP];
    size_t len = sizeof(data);
    esp_err_t err = read_record(h, key, data, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    return record_valid(data, len) && strcmp((const char*)data + HEADER_SIZE, path) == 0
        ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t erase_record(nvs_handle_t h, const char *key) {
#ifdef ESP_PLATFORM
    if (!disk_available()) return ESP_ERR_INVALID_STATE;
#endif
    esp_err_t err = nvs_erase_key(h, key);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) err = nvs_commit(h);
#ifdef ESP_PLATFORM
    if (err == ESP_OK) err = disk_erase(key);
#endif
    return err;
}

static size_t encode_position(uint8_t data[RECORD_CAP], const char *path, const book_progress_t *progress) {
    if (!path_valid(path) || progress == NULL || progress->px < BOOK_READER_PX_MIN || progress->px > BOOK_READER_PX_MAX ||
        progress->pct > 100) return 0;
    memset(data, 0, HEADER_SIZE);
    memcpy(data, "RPB\2", 4);
    put32(data + 4, progress->file_size);
    data[8] = (uint8_t)progress->chapter;
    data[9] = (uint8_t)(progress->chapter >> 8);
    put32(data + 10, progress->byte_off);
    data[14] = progress->px;
    data[15] = progress->pct;
    size_t path_len = strlen(path) + 1;
    data[22] = (uint8_t)path_len;
    data[23] = (uint8_t)(path_len >> 8);
    memcpy(data + HEADER_SIZE, path, path_len);
    return HEADER_SIZE + path_len;
}

static esp_err_t reserve_sequence(nvs_handle_t h, uint8_t *data, uint32_t floor) {
    uint32_t sequence = 0;
    esp_err_t err = nvs_get_u32(h, "seq", &sequence);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (sequence < floor) sequence = floor;
    if (err == ESP_OK && sequence == UINT32_MAX) err = ESP_ERR_INVALID_STATE;
    // 先持久化序号，写入中断可以留下空号，但重启后不能倒序。
    // Reserve the sequence durably before writing. An interruption may leave a gap, never a reversal.
    if (err == ESP_OK) err = nvs_set_u32(h, "seq", ++sequence);
    if (err == ESP_OK) err = nvs_commit(h);
    if (err == ESP_OK) put32(data + 16, sequence);
    return err;
}

#if defined(ESP_PLATFORM) && (KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER)
#include "book_progress_pending.inc"
#endif

esp_err_t book_progress_save(const char* path, const book_progress_t* progress) {
    uint8_t data[RECORD_CAP];
    const size_t length = encode_position(data, path, progress);
    if (!length) return ESP_ERR_INVALID_ARG;
    char key[11];
    make_key(path, key);
    book_progress_prepare();
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = check_owner(h, key, path);
    uint32_t order_floor = 0;
#ifdef ESP_PLATFORM
    uint8_t original[RECORD_CAP];size_t original_len=sizeof(original);
    if(err==ESP_OK && read_record(h,key,original,&original_len)==ESP_OK) {
        data[20]=original[20];data[21]=original[21];
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
        order_floor = record_order(original);
#endif
#if !KIIKO_PICO_RESCUE_LAYOUT && !KIIKO_S31_SINGLE_READER
    } else if(err==ESP_OK && !book_store_flash_ready()) data[21]=0x80;
#else
    }
#endif
#endif
    if (err == ESP_OK) err = reserve_sequence(h, data, order_floor);
#ifdef ESP_PLATFORM
    if (err == ESP_OK) err = disk_write(key, data, length);
#else
    if (err == ESP_OK) err = nvs_set_blob(h, key, data, length);
#endif
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    book_progress_notify_changed();
    return warn_error(err);
}

// Copy a rename/move without pretending the book was read again; retain the source for rollback.
esp_err_t book_progress_copy_to(const char *old_path,const char *new_path,uint32_t size){
    if(!path_valid(old_path)||!path_valid(new_path))return ESP_ERR_INVALID_ARG;
    book_progress_t progress;esp_err_t err=book_progress_load_checked(old_path,size,&progress);
    bool source_found=err==ESP_OK;
    if(err!=ESP_OK&&err!=ESP_ERR_NVS_NOT_FOUND)return err;
    nvs_handle_t h;err=nvs_open(NS,NVS_READWRITE,&h);if(err!=ESP_OK)return err;
    char old_key[11],key[11];make_key(old_path,old_key);make_key(new_path,key);
    uint8_t target[RECORD_CAP];size_t target_length=sizeof(target);
    esp_err_t target_error=read_record(h,key,target,&target_length);
    if(!source_found){nvs_close(h);return target_error==ESP_ERR_NVS_NOT_FOUND?ESP_OK:target_error==ESP_OK?BOOK_PROGRESS_MOVE_CONFLICT:target_error;}
    uint8_t data[RECORD_CAP];size_t length=sizeof(data);err=read_record(h,old_key,data,&length);
    if(err==ESP_OK)err=check_owner(h,key,new_path);
    if(err==ESP_OK){
        size_t path_length=strlen(new_path)+1;data[22]=(uint8_t)path_length;data[23]=(uint8_t)(path_length>>8);
        memcpy(data+HEADER_SIZE,new_path,path_length);length=HEADER_SIZE+path_length;
        // A reused path can contain a newer unrelated sequence. Never let that record
        // win slot selection or resume the moved book at another book's position.
        if(target_error==ESP_OK){
            bool same=target_length==length&&!memcmp(target,data,length);nvs_close(h);
            return same?ESP_OK:BOOK_PROGRESS_MOVE_CONFLICT;
        }
        if(target_error!=ESP_ERR_NVS_NOT_FOUND){nvs_close(h);return target_error;}
#ifdef ESP_PLATFORM
        err=disk_write(key,data,length);
#else
        err=nvs_set_blob(h,key,data,length);
#endif
        if(err==ESP_OK)err=nvs_commit(h);
    }
    nvs_close(h);book_progress_notify_changed();return warn_error(err);
}

esp_err_t book_progress_clear(const char* path) {
    if (!path_valid(path)) return ESP_ERR_INVALID_ARG;
#if defined(ESP_PLATFORM) && (KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER)
    esp_err_t pending = pending_forget(path);
    if (pending != ESP_OK) return warn_error(pending);
#endif
    char key[11];
    make_key(path, key);
#ifdef ESP_PLATFORM
    (void)disk_available();
#endif
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = check_owner(h, key, path);
    if (err == ESP_OK) err = erase_record(h, key);
    nvs_close(h);
    book_progress_notify_changed();
    return warn_error(err);
}

esp_err_t book_progress_forget(const char* path) {
    if (!path_valid(path)) return ESP_ERR_INVALID_ARG;
    for (book_progress_watch_t* watch = s_watches; watch; watch = watch->next)
        if (!strcmp(watch->path, path)) atomic_store(&watch->invalidated, true);
#if defined(ESP_PLATFORM) && (KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER)
    esp_err_t pending = pending_forget(path);
    if (pending != ESP_OK) return warn_error(pending);
#endif
    char key[11];
    make_key(path, key);
#ifdef ESP_PLATFORM
    (void)disk_available();
#endif
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = check_owner(h, key, path);
    char last[PATH_CAP];
    size_t len = sizeof(last);
    bool matching_last = false;
    if (err == ESP_OK) {
#if KIIKO_PICO_RESCUE_LAYOUT
        err = book_card_read_legacy(BOOK_CARD_READER, "last", last, &len);
#else
        err = nvs_get_str(h, "last", last, &len);
#endif
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        else if (err == ESP_OK) matching_last = strcmp(last, path) == 0;
    }
    // 先移除自动恢复入口；失败不继续清进度，重试也不会波及其他书。
    // Remove automatic resume first; on failure retain progress, and retries never touch other books.
    if (err == ESP_OK && matching_last) {
#if KIIKO_PICO_RESCUE_LAYOUT
        err = book_card_write(BOOK_CARD_READER, "last", NULL, 0);
#else
        err = nvs_erase_key(h, "last");
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        if (err == ESP_OK) err = nvs_commit(h);
#endif
    }
    if (err == ESP_OK) err = erase_record(h, key);
    nvs_close(h);
    book_progress_notify_changed();
    return warn_error(err);
}

bool book_progress_last_path(char* out, size_t cap) {
    if (out == NULL || cap == 0) return false;
    out[0] = '\0';
#if KIIKO_PICO_RESCUE_LAYOUT
    size_t len = cap;
    const esp_err_t err = book_card_read_legacy(BOOK_CARD_READER, "last", out, &len);
    if (err == ESP_OK && (!len || !memchr(out, 0, len))) {
        out[0] = 0;
        return false;
    }
#else
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = cap;
    esp_err_t err = nvs_get_str(h, "last", out, &len);
    nvs_close(h);
#endif
    if (err != ESP_OK || !path_valid(out)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

esp_err_t book_progress_set_last_path(const char* path) {
    if (path == NULL || strnlen(path, PATH_CAP) >= PATH_CAP) return ESP_ERR_INVALID_ARG;
#if KIIKO_PICO_RESCUE_LAYOUT
    const esp_err_t err = book_card_write(BOOK_CARD_READER, "last", path, strlen(path) + 1);
#else
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = nvs_set_str(h, "last", path);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
#endif
    book_progress_notify_changed();
    return warn_error(err);
}
