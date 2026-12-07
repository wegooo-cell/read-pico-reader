/* SPDX-License-Identifier: Apache-2.0 */
// Included by book_progress.c: share the existing publish/rewind generation for all history.
#if KIIKO_PICO_RESCUE_LAYOUT
#include <pthread.h>
#define CARD_RECORD_MAX 4096
static pthread_mutex_t card_write_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    uint8_t magic[4];
    uint32_t order, size, seal;
} card_header_t;

static bool card_group_valid(book_card_group_t group) {
    return group == BOOK_CARD_MARKS || group == BOOK_CARD_TICKET || group == BOOK_CARD_READER;
}
static bool card_key_valid(const char *key) {
    const size_t len = strnlen(key, 16);
    return len && len < 16 && strspn(key, "abcdefghijklmnopqrstuvwxyz0123456789_") == len;
}
static void card_path(char path[PROGRESS_FILE_MAX], const char *dir, book_card_group_t group,
                      const char *key, unsigned slot) {
    snprintf(path, PROGRESS_FILE_MAX, "%s/%c-%s.%u", dir, (char)group, key, slot);
}

static uint32_t card_seal(card_header_t head, const void *data) {
    head.seal = record_seal(data, head.size);
    return record_seal((const uint8_t *)&head, sizeof(head));
}

static esp_err_t card_slot(const char *dir, book_card_group_t group, const char *key, unsigned slot,
                           card_header_t *head, void *data) {
    char path[PROGRESS_FILE_MAX];
    card_path(path, dir, group, key, slot);
    FILE *file = fopen(path, "rb");
    if (!file) return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    const bool ok = fread(head, 1, sizeof(*head), file) == sizeof(*head) &&
        !memcmp(head->magic, "KCR1", 4) && head->order && head->size <= CARD_RECORD_MAX &&
        (!head->size || fread(data, 1, head->size, file) == head->size) &&
        head->seal == card_seal(*head, data) && fgetc(file) == EOF && !ferror(file);
    const bool closed = fclose(file) == 0;
    return ok && closed ? ESP_OK : ESP_ERR_INVALID_CRC;
}

static esp_err_t card_read_at(const char *dir, book_card_group_t group, const char *key,
                              void *data, size_t *size, unsigned *slot, uint32_t *order) {
    uint8_t *buffer = malloc(CARD_RECORD_MAX * 2u);
    if (!buffer) return ESP_ERR_NO_MEM;
    card_header_t head[2];
    const esp_err_t a = card_slot(dir, group, key, 0, &head[0], buffer);
    const esp_err_t b = card_slot(dir, group, key, 1, &head[1], buffer + CARD_RECORD_MAX);
    esp_err_t result;
    if (a == ESP_OK || b == ESP_OK) {
        const unsigned current = b == ESP_OK && (a != ESP_OK || head[1].order > head[0].order);
        if (slot) *slot = current;
        if (order) *order = head[current].order;
        if (data && *size < head[current].size) result = ESP_ERR_INVALID_SIZE;
        else {
            if (data && head[current].size)
                memcpy(data, buffer + current * CARD_RECORD_MAX, head[current].size);
            *size = head[current].size;
            result = ESP_OK;
        }
    } else if (a == ESP_ERR_NOT_FOUND && b == ESP_ERR_NOT_FOUND) result = ESP_ERR_NOT_FOUND;
    else result = a == ESP_ERR_INVALID_CRC || b == ESP_ERR_INVALID_CRC ? ESP_ERR_INVALID_CRC : ESP_FAIL;
    free(buffer);
    return result;
}

static esp_err_t card_write_locked(const char *dir, book_card_group_t group, const char *key,
                               const void *data, size_t size) {
    unsigned active = 1;
    uint32_t order = 0;
    size_t prior_size = 0;
    const esp_err_t prior = card_read_at(dir, group, key, NULL, &prior_size, &active, &order);
    if (prior != ESP_OK && prior != ESP_ERR_NOT_FOUND) return prior;
    if (order == UINT32_MAX) return ESP_ERR_INVALID_STATE;
    card_header_t head = {{'K','C','R','1'}, order + 1, (uint32_t)size, 0};
    head.seal = card_seal(head, data);
    char path[PROGRESS_FILE_MAX];
    card_path(path, dir, group, key, 1 - active);
    FILE *file = fopen(path, "wb");
    if (!file) return ESP_FAIL;
    const bool saved = fwrite(&head, 1, sizeof(head), file) == sizeof(head) &&
        (!size || fwrite(data, 1, size, file) == size) && fflush(file) == 0 && fsync(fileno(file)) == 0;
    if (fclose(file) != 0 || !saved) {
        (void)unlink(path);
        return ESP_FAIL;
    }
    uint8_t *verify = malloc(CARD_RECORD_MAX);
    if (!verify) return ESP_ERR_NO_MEM;
    card_header_t readback;
    const esp_err_t checked = card_slot(dir, group, key, 1 - active, &readback, verify);
    const bool matches = checked == ESP_OK && readback.order == head.order &&
        readback.size == size && (!size || memcmp(verify, data, size) == 0);
    free(verify);
    if (!matches) (void)unlink(path);
    return matches ? ESP_OK : ESP_FAIL;
}

static esp_err_t card_write_at(const char *dir, book_card_group_t group, const char *key,
                               const void *data, size_t size) {
    if (pthread_mutex_lock(&card_write_lock)) return ESP_FAIL;
    const esp_err_t err = card_write_locked(dir, group, key, data, size);
    pthread_mutex_unlock(&card_write_lock);
    return err;
}

esp_err_t book_card_read(book_card_group_t group, const char *key, void *data, size_t *size) {
    if (!size || !card_group_valid(group) || !card_key_valid(key)) return ESP_ERR_INVALID_ARG;
    if (!progress_card_ready()) return ESP_ERR_INVALID_STATE;
    char active[PROGRESS_ROOT_MAX];
    if (progress_active_dir(active, NULL)) {
        const esp_err_t err = card_read_at(active, group, key, data, size, NULL, NULL);
        if (err != ESP_ERR_NOT_FOUND) return err;
    }
    return card_read_at(BOOK_PROGRESS_SD_DIR, group, key, data, size, NULL, NULL);
}

esp_err_t book_card_read_legacy(book_card_group_t group, const char *key, void *data, size_t *size) {
    const esp_err_t err = book_card_read(group, key, data, size);
    if (err == ESP_OK && !*size) return ESP_ERR_NVS_NOT_FOUND;
    if (err != ESP_ERR_NOT_FOUND) return err;
    nvs_handle_t handle;
    const char *ns = group == BOOK_CARD_MARKS ? "rp_marks" : group == BOOK_CARD_TICKET ? "rp_ticket" : "rp_books";
    esp_err_t result = nvs_open(ns, NVS_READONLY, &handle);
    if (result != ESP_OK) return result;
    result = group == BOOK_CARD_READER ? nvs_get_str(handle, key, data, size)
                                       : nvs_get_blob(handle, key, data, size);
    nvs_close(handle);
    return result;
}

esp_err_t book_card_write(book_card_group_t group, const char *key, const void *data, size_t size) {
    if (!card_group_valid(group) || !card_key_valid(key) || size > CARD_RECORD_MAX ||
        (size && !data)) return ESP_ERR_INVALID_ARG;
    if (s_restore_active) return card_write_at(s_restore_dir, group, key, data, size);
    const esp_err_t err = progress_card_prepare();
    if (err != ESP_OK) return err;
    char active[PROGRESS_ROOT_MAX];
    const char *dir = progress_active_dir(active, NULL) ? active : BOOK_PROGRESS_SD_DIR;
    return card_write_at(dir, group, key, data, size);
}

static esp_err_t card_walk(const char *dir, const char *shadow, book_card_visit_t visit, void *context) {
    DIR *folder = opendir(dir);
    if (!folder) return errno == ENOENT ? ESP_OK : ESP_FAIL;
    uint8_t *buffer = malloc(CARD_RECORD_MAX);
    if (!buffer) { closedir(folder); return ESP_ERR_NO_MEM; }
    esp_err_t err = ESP_OK;
    for (struct dirent *item; err == ESP_OK && (item = readdir(folder));) {
        const char *name = item->d_name;
        const size_t len = strlen(name);
        const book_card_group_t group = (unsigned char)name[0];
        if (len < 5 || len > 19 || !card_group_valid(group) || name[1] != '-' ||
            name[len - 2] != '.' || (name[len - 1] != '0' && name[len - 1] != '1')) continue;
        char key[16] = {0};
        memcpy(key, name + 2, len - 4);
        if (!card_key_valid(key)) continue;
        if (shadow) {
            size_t ignored = 0;
            const esp_err_t previous = card_read_at(shadow, group, key, NULL, &ignored, NULL, NULL);
            if (previous == ESP_OK) continue;
            if (previous != ESP_ERR_NOT_FOUND) { err = previous; break; }
        }
        size_t size = CARD_RECORD_MAX;
        unsigned slot = 0;
        err = card_read_at(dir, group, key, buffer, &size, &slot, NULL);
        if (err == ESP_OK && slot == (unsigned)(name[len - 1] - '0'))
            err = visit(group, key, buffer, size, context);
    }
    free(buffer);
    closedir(folder);
    return err;
}

esp_err_t book_card_records(book_card_visit_t visit, void *context) {
    if (!progress_card_ready()) return ESP_ERR_INVALID_STATE;
    char active[PROGRESS_ROOT_MAX];
    const bool has_active = progress_active_dir(active, NULL);
    esp_err_t err = has_active ? card_walk(active, NULL, visit, context) : ESP_OK;
    return err == ESP_OK ? card_walk(BOOK_PROGRESS_SD_DIR, has_active ? active : NULL, visit, context) : err;
}

static esp_err_t card_stage_record(book_card_group_t group, const char *key, const uint8_t *data,
                                  size_t size, void *context) {
    return card_write_at(context, group, key, data, size);
}

bool book_card_migrate_path(const char *old_path, char *path, size_t capacity) {
    static const char old_prefix[] = "/flash/books/";
    const int len = !strncmp(old_path, old_prefix, sizeof(old_prefix) - 1)
                  ? snprintf(path, capacity, "/sdcard/books/%s", old_path + sizeof(old_prefix) - 1)
                  : snprintf(path, capacity, "%s", old_path);
    return len >= 0 && (size_t)len < capacity;
}
#endif
