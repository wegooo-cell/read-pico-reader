#include "book_progress.h"
#include "book_card_records.h"
#include "book_store.h"
/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：把阅读进度、时长、书签、收藏、自定义书名和移出书架状态流式备份到 TF 卡。
 * English: Stream progress, reading time, bookmarks, favorites, titles and shelf removals to TF.
 */
#include "book_history_backup.h"
#if KIIKO_S31_SINGLE_READER
#include "book_store.h"
#endif
#include <stdlib.h>
#include <string.h>
#include "nvs.h"
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("Os")
#endif

#define HISTORY_MAX_RECORDS 512
#define HISTORY_MAX_VALUE 4096
#define HISTORY_RECORD_HEADER 20

static const char *const namespaces[] = {
#if KIIKO_BOARD_METALIO47
    "mt_books", "mt_ticket", "mt_marks", "mt_favs", "mt_titles", "mt_shelf"
#else
    "rp_books", "rp_ticket", "rp_marks", "rp_favs", "rp_titles", "rp_shelf"
#endif
};

static uint32_t hash_bytes(uint32_t hash, const void *data, size_t len) {
    const uint8_t *bytes = data;
    for (size_t i = 0; i < len; ++i) hash = (hash ^ bytes[i]) * UINT32_C(16777619);
    return hash;
}

static bool book_key(const char *key, char prefix) {
    if (key[0] != prefix || key[1] != '_' || strlen(key) != 10) return false;
    for (int i = 2; i < 10; ++i)
        if (!((key[i] >= '0' && key[i] <= '9') || (key[i] >= 'a' && key[i] <= 'f'))) return false;
    return true;
}

static bool valid_record(unsigned ns, uint8_t type, const char *key, const uint8_t *data, size_t len) {
    if (ns >= sizeof(namespaces) / sizeof(namespaces[0]) || !key[0] ||
        strnlen(key, 16) == 16 || !len || len > HISTORY_MAX_VALUE) return false;
    if (ns == 0) {
        if (!strcmp(key, "seq")) return type == NVS_TYPE_U32 && len == 4;
        if (!strcmp(key, "last")) return type == NVS_TYPE_STR && len >= 1 &&
            data[len - 1] == 0 && strnlen((const char *)data, len) == len - 1;
        return book_key(key, 'b') && type == NVS_TYPE_BLOB && len >= 26 &&
            len <= 24 + 288 && !memcmp(data, "RPB", 3) && (data[3] == 1 || data[3] == 2) &&
            ((size_t)data[22] | ((size_t)data[23] << 8)) == len - 24 &&
            strnlen((const char *)data + 24, len - 24) == len - 25;
    }
    if (ns == 1) {
        uint32_t magic = 0;
        if (len >= 4) memcpy(&magic, data, 4);
        if (!strcmp(key, "stats")) return type == NVS_TYPE_BLOB && len == 32 && magic == UINT32_C(0x52505431);
        if (!strcmp(key, "heat32")) return type == NVS_TYPE_BLOB && len == 260 && magic == UINT32_C(0x52504832);
        if (!strcmp(key, "heatmap")) return type == NVS_TYPE_BLOB && len == 244 && magic == UINT32_C(0x52504831);
        if (!strcmp(key, "reading_ms")) return type == NVS_TYPE_BLOB && len == 400 && magic == UINT32_C(0x52505432);
        if (!strcmp(key, "position")) return type == NVS_TYPE_BLOB && len == 432 && magic == UINT32_C(0x52505031);
        return false;
    }
    if (ns == 2) return book_key(key, 'm') && type == NVS_TYPE_BLOB && len >= 300;
    if (ns == 3) return book_key(key, 'f') && type == NVS_TYPE_U8 && len == 1 && data[0] <= 1;
    if (ns == 4) return book_key(key, 't') && type == NVS_TYPE_BLOB && len >= 4;
    // 新命名空间追加在末尾，旧备份的索引保持不变；完整路径与键必须属于同一本书。
    // Append the namespace to preserve legacy indices; the full path must match its hashed key.
    if (!book_key(key, 'h') || type != NVS_TYPE_STR || len < 2 || len > 288 ||
        data[0] != '/' || data[len - 1] != 0 || strnlen((const char *)data, len) != len - 1)
        return false;
    char expected[11];
    snprintf(expected, sizeof(expected), "h_%08lx",
             (unsigned long)hash_bytes(UINT32_C(2166136261), data, len - 1));
    return !strcmp(key, expected);
}

static esp_err_t read_value(nvs_handle_t h, const nvs_entry_info_t *info, uint8_t **value, size_t *len) {
    *value = NULL;
    *len = 0;
    esp_err_t err = ESP_OK;
    if (info->type == NVS_TYPE_U8) *len = 1;
    else if (info->type == NVS_TYPE_U32) *len = 4;
    else if (info->type == NVS_TYPE_STR) err = nvs_get_str(h, info->key, NULL, len);
    else if (info->type == NVS_TYPE_BLOB) err = nvs_get_blob(h, info->key, NULL, len);
    else return ESP_ERR_INVALID_ARG;
    if ((info->type == NVS_TYPE_STR || info->type == NVS_TYPE_BLOB) && err != ESP_OK) return err;
    if (!*len || *len > HISTORY_MAX_VALUE) return ESP_ERR_INVALID_SIZE;
    *value = malloc(*len);
    if (!*value) return ESP_ERR_NO_MEM;
    if (info->type == NVS_TYPE_U8) err = nvs_get_u8(h, info->key, *value);
    else if (info->type == NVS_TYPE_U32) err = nvs_get_u32(h, info->key, (uint32_t *)*value);
    else if (info->type == NVS_TYPE_STR) err = nvs_get_str(h, info->key, (char *)*value, len);
    else err = nvs_get_blob(h, info->key, *value, len);
    if (err != ESP_OK) { free(*value); *value = NULL; }
    return err;
}

typedef struct {
    FILE *file;
    uint32_t hash;
    uint16_t count;
} history_writer_t;

static esp_err_t write_record(history_writer_t *writer, unsigned ns, uint8_t type,
                              const char *key, const uint8_t *value, size_t len) {
    if (!valid_record(ns, type, key, value, len) || writer->count == HISTORY_MAX_RECORDS)
        return ESP_ERR_INVALID_STATE;
    uint8_t head[HISTORY_RECORD_HEADER] = {(uint8_t)ns, type};
    memcpy(head + 2, key, strlen(key));
    head[18] = (uint8_t)len;
    head[19] = (uint8_t)(len >> 8);
    if (fwrite(head, 1, sizeof(head), writer->file) != sizeof(head) ||
        fwrite(value, 1, len, writer->file) != len) return ESP_FAIL;
    writer->hash = hash_bytes(hash_bytes(writer->hash, head, sizeof(head)), value, len);
    ++writer->count;
    return ESP_OK;
}

#ifdef ESP_PLATFORM
static esp_err_t write_progress_record(const char *key, const uint8_t *value, size_t len, void *ctx) {
    return write_record(ctx, 0, NVS_TYPE_BLOB, key, value, len);
}
#endif

#if KIIKO_PICO_RESCUE_LAYOUT
static esp_err_t write_card_record(book_card_group_t group, const char *key,
                                  const uint8_t *data, size_t len, void *context) {
    if (!len) return ESP_OK;
    const unsigned ns = group == BOOK_CARD_MARKS ? 2 : group == BOOK_CARD_TICKET ? 1 : 0;
    return write_record(context, ns, ns ? NVS_TYPE_BLOB : NVS_TYPE_STR, key, data, len);
}

static bool card_record_group(unsigned ns, const char *key, book_card_group_t *group) {
    if (ns == 2) *group = BOOK_CARD_MARKS;
    else if (ns == 1) *group = BOOK_CARD_TICKET;
    else if (!ns && !strcmp(key, "last")) *group = BOOK_CARD_READER;
    else return false;
    return true;
}

static esp_err_t restore_card_record(book_card_group_t group, const char *key,
                                     uint8_t *data, size_t len) {
    char mapped[BOOK_STORE_PATH_MAX];
    char derived[16];
    size_t path_offset = 0;
    if (group == BOOK_CARD_MARKS) {
        uint32_t version;
        memcpy(&version, data, 4);
        if (version == UINT32_C(0x52504d31)) path_offset = 14;
        else if (version == UINT32_C(0x52504d32)) path_offset = 12;
        else return ESP_ERR_INVALID_RESPONSE;
    } else if (group == BOOK_CARD_TICKET && !strcmp(key, "position")) path_offset = 15;
    if (group == BOOK_CARD_READER || path_offset) {
        const size_t cap = group == BOOK_CARD_READER ? len : BOOK_STORE_PATH_MAX;
        if (len < path_offset + cap || !memchr(data + path_offset, '\0', cap) ||
            !book_card_migrate_path((const char *)data + path_offset, mapped, sizeof(mapped)))
            return ESP_ERR_INVALID_RESPONSE;
        if (group == BOOK_CARD_READER)
            return book_card_write(group, key, mapped, strlen(mapped) + 1);
        if (strcmp((const char *)data + path_offset, mapped)) {
            memset(data + path_offset, 0, cap);
            memcpy(data + path_offset, mapped, strlen(mapped) + 1);
            if (group == BOOK_CARD_MARKS) {
                const uint32_t hash = hash_bytes(UINT32_C(2166136261), mapped, strlen(mapped));
                snprintf(derived, sizeof(derived), "m_%08lx", (unsigned long)hash);
                key = derived;
            }
        }
    }
    return book_card_write(group, key, data, len);
}
#endif

esp_err_t book_history_backup_write(FILE *file) {
    if (!file) return ESP_ERR_INVALID_ARG;
    static const char magic[8] = {'R','P','H','I','S','T','1',0};
    if (fwrite(magic, 1, 8, file) != 8) return ESP_FAIL;
    history_writer_t writer = {.file = file, .hash = UINT32_C(2166136261)};
#ifdef ESP_PLATFORM
    book_progress_prepare();
    esp_err_t progress_err = book_progress_records(write_progress_record, &writer);
    if (progress_err != ESP_OK) return progress_err;
#endif
#if KIIKO_PICO_RESCUE_LAYOUT
    esp_err_t card_err = book_card_records(write_card_record, &writer);
    if (card_err != ESP_OK) return card_err;
#endif
    for (unsigned ns = 0; ns < sizeof(namespaces) / sizeof(namespaces[0]); ++ns) {
        nvs_handle_t h;
        esp_err_t err = nvs_open(namespaces[ns], NVS_READONLY, &h);
        if (err == ESP_ERR_NVS_NOT_FOUND) continue;
        if (err != ESP_OK) return err;
        nvs_iterator_t it = NULL;
        err = nvs_entry_find_in_handle(h, NVS_TYPE_ANY, &it);
        while (err == ESP_OK) {
            nvs_entry_info_t info;
            err = nvs_entry_info(it, &info);
            if (err != ESP_OK) break;
#ifdef ESP_PLATFORM
            if (!ns && info.type == NVS_TYPE_BLOB) {
                err = nvs_entry_next(&it);
                continue;
            }
#endif
#if KIIKO_PICO_RESCUE_LAYOUT
            book_card_group_t group;
            if (card_record_group(ns, info.key, &group)) {
                size_t check_size = 0;
                const esp_err_t check = book_card_read(group, info.key, NULL, &check_size);
                if (check == ESP_OK) {
                    err = nvs_entry_next(&it);
                    continue;
                }
                if (check != ESP_ERR_NOT_FOUND) { err = check; break; }
            }
#endif
            uint8_t *value = NULL;
            size_t len = 0;
            err = read_value(h, &info, &value, &len);
            if (err == ESP_OK) err = write_record(&writer, ns, info.type, info.key, value, len);
            free(value);
            if (err != ESP_OK) break;
            err = nvs_entry_next(&it);
        }
        nvs_release_iterator(it);
        nvs_close(h);
        if (err != ESP_ERR_NVS_NOT_FOUND) return err;
    }
    uint8_t end[HISTORY_RECORD_HEADER] = {0xff};
    uint32_t hash = writer.hash;
    uint16_t count = writer.count;
    uint8_t seal[6] = {(uint8_t)count, (uint8_t)(count >> 8),
        (uint8_t)hash, (uint8_t)(hash >> 8), (uint8_t)(hash >> 16), (uint8_t)(hash >> 24)};
    return fwrite(end, 1, sizeof(end), file) == sizeof(end) &&
           fwrite(seal, 1, sizeof(seal), file) == sizeof(seal) ? ESP_OK : ESP_FAIL;
}

#if KIIKO_S31_SINGLE_READER
static esp_err_t remap_s31_history(unsigned ns, char key[16], uint8_t **record, size_t *length) {
    size_t offset = 0, capacity = *length;
    if (ns == 1 && !strcmp(key, "position")) {
        offset = 15;
        capacity = BOOK_STORE_PATH_MAX;
    } else if (ns == 2) {
        uint32_t magic;
        memcpy(&magic, *record, sizeof(magic));
        if (magic == UINT32_C(0x52504d31)) offset = 14;
        else if (magic == UINT32_C(0x52504d32)) offset = 12;
        else return ESP_ERR_INVALID_RESPONSE;
        capacity = BOOK_STORE_PATH_MAX;
    } else if (ns != 4 && ns != 5 && (ns != 0 || strcmp(key, "last"))) return ESP_OK;
    if (offset + capacity > *length) return ESP_ERR_INVALID_RESPONSE;
    const char *old_path = (const char *)*record + offset;
    const size_t old_size = strnlen(old_path, capacity);
    if (old_size == capacity) return ESP_ERR_INVALID_RESPONSE;
    char mapped[BOOK_STORE_PATH_MAX];
    const int mapped_size = book_store_migrate_internal_path(old_path, mapped, sizeof(mapped));
    if (mapped_size < 0) return ESP_ERR_INVALID_SIZE;
    if (!mapped_size) return ESP_OK;
    if (offset) {
        memset(*record + offset, 0, capacity);
        memcpy(*record + offset, mapped, mapped_size);
    } else {
        const size_t old_prefix = old_size + 1;
        const size_t suffix = *length - old_prefix;
        uint8_t *updated = malloc((size_t)mapped_size + suffix);
        if (!updated) return ESP_ERR_NO_MEM;
        memcpy(updated, mapped, mapped_size);
        memcpy(updated + mapped_size, *record + old_prefix, suffix);
        free(*record);
        *record = updated;
        *length = (size_t)mapped_size + suffix;
    }
    if (ns == 2 || ns == 4 || ns == 5) {
        const uint32_t hash = hash_bytes(UINT32_C(2166136261), (const uint8_t *)mapped, mapped_size - 1);
        snprintf(key + 2, 14, "%08lx", (unsigned long)hash);
    }
    return ESP_OK;
}
#endif

static esp_err_t read_stream(FILE *file, bool restore) {
    char magic[8];
    if (fread(magic, 1, sizeof(magic), file) != sizeof(magic) || memcmp(magic, "RPHIST1", 8))
        return ESP_ERR_INVALID_RESPONSE;
    uint32_t hash = UINT32_C(2166136261);
    uint16_t count = 0;
    nvs_handle_t h = 0;
    int open_ns = -1;
    esp_err_t result = ESP_OK;
    for (;;) {
        uint8_t head[HISTORY_RECORD_HEADER];
        if (fread(head, 1, sizeof(head), file) != sizeof(head)) { result = ESP_ERR_INVALID_RESPONSE; break; }
        if (head[0] == 0xff) {
            for (unsigned i = 1; i < sizeof(head); ++i)
                if (head[i]) { result = ESP_ERR_INVALID_RESPONSE; break; }
            break;
        }
        unsigned ns = head[0];
        uint8_t type = head[1];
        char key[16]; memcpy(key, head + 2, sizeof(key));
        size_t len = (size_t)head[18] | ((size_t)head[19] << 8);
        if (result != ESP_OK || ns >= sizeof(namespaces) / sizeof(namespaces[0]) ||
            strnlen(key, sizeof(key)) == sizeof(key) || !len || len > HISTORY_MAX_VALUE ||
            count == HISTORY_MAX_RECORDS) { result = ESP_ERR_INVALID_RESPONSE; break; }
        uint8_t *value = malloc(len);
        if (!value) { result = ESP_ERR_NO_MEM; break; }
        if (fread(value, 1, len, file) != len || !valid_record(ns, type, key, value, len)) {
            free(value); result = ESP_ERR_INVALID_RESPONSE; break;
        }
        hash = hash_bytes(hash, head, sizeof(head));
        hash = hash_bytes(hash, value, len);
        ++count;
        if (restore) {
#if KIIKO_S31_SINGLE_READER
            result = remap_s31_history(ns, key, &value, &len);
            if (result != ESP_OK) {
                free(value);
                break;
            }
#endif
#if KIIKO_PICO_RESCUE_LAYOUT
            book_card_group_t group;
            if (card_record_group(ns, key, &group)) {
                result = restore_card_record(group, key, value, len);
                free(value);
                if (result != ESP_OK) break;
                continue;
            }
#endif
            if (open_ns != (int)ns) {
                if (open_ns >= 0) { result = nvs_commit(h); nvs_close(h); }
                open_ns = -1;
                if (result == ESP_OK) result = nvs_open(namespaces[ns], NVS_READWRITE, &h);
                if (result == ESP_OK) open_ns = (int)ns;
            }
            if (result == ESP_OK) {
                if (type == NVS_TYPE_U8) result = nvs_set_u8(h, key, value[0]);
                else if (type == NVS_TYPE_U32) { uint32_t v; memcpy(&v, value, 4); uint32_t current=0;
                    if(!ns && !strcmp(key,"seq") && nvs_get_u32(h,key,&current)==ESP_OK && current>v)v=current;
                    result = nvs_set_u32(h, key, v); }
                else if (type == NVS_TYPE_STR) result = nvs_set_str(h, key, (const char *)value);
#ifdef ESP_PLATFORM
                else if (!ns) result = book_progress_restore_record(key, value, len);
#endif
                else result = nvs_set_blob(h, key, value, len);
            }
        }
        free(value);
        if (result != ESP_OK) break;
    }
    if (open_ns >= 0) {
        esp_err_t commit = result == ESP_OK ? nvs_commit(h) : result;
        nvs_close(h);
        if (result == ESP_OK) result = commit;
        if (restore) book_progress_notify_changed();
    }
    if (result != ESP_OK) return result;
    uint8_t seal[6];
    if (fread(seal, 1, sizeof(seal), file) != sizeof(seal)) return ESP_ERR_INVALID_RESPONSE;
    uint16_t stored_count = (uint16_t)seal[0] | (uint16_t)seal[1] << 8;
    uint32_t stored_hash = (uint32_t)seal[2] | (uint32_t)seal[3] << 8 |
                           (uint32_t)seal[4] << 16 | (uint32_t)seal[5] << 24;
    return stored_count == count && stored_hash == hash && fgetc(file) == EOF && !ferror(file)
        ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

bool book_history_backup_validate(FILE *file) { return read_stream(file, false) == ESP_OK; }
esp_err_t book_history_backup_restore(FILE *file) {
    if (!file) return ESP_ERR_INVALID_ARG;
    long start = ftell(file);
    if (start < 0 || !book_history_backup_validate(file) || fseek(file, start, SEEK_SET))
        return ESP_ERR_INVALID_RESPONSE;
    // 用户要求保留原数据；只替换备份含有的键，不清空书架或整块存储。
    // Merge backed-up keys without clearing unrelated user records or whole namespaces.
    return read_stream(file, true);
}

#ifdef ESP_PLATFORM
#include "book_history_checkpoint.inc"
#endif
