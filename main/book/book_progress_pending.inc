/* SPDX-License-Identifier: Apache-2.0 */
// PICO TF 异常时仅保留少量待写检查点，卡内旧格式由原双槽读写器处理。
// Bound the internal queue of unsynced PICO checkpoints and reuse the existing card slots.
enum { PENDING_SLOTS = 4, PENDING_HEADER = 17, PENDING_MAX = PENDING_HEADER + RECORD_CAP };
static const char *const pending_keys[PENDING_SLOTS] = {"p0", "p1", "p2", "p3"};
#if KIIKO_BOARD_METALIO47
static const char *const pending_ns = "mt_pending";
#else
static const char *const pending_ns = "rp_pending";
#endif

static esp_err_t read_pending(nvs_handle_t h, unsigned slot, uint8_t bytes[PENDING_MAX], size_t *length) {
    *length = PENDING_MAX;
    esp_err_t err = nvs_get_blob(h, pending_keys[slot], bytes, length);
    if (err != ESP_OK) return err;
    if (*length <= PENDING_HEADER || memcmp(bytes, "RPP1", 4) || bytes[16] > 1 ||
        !record_valid(bytes + PENDING_HEADER, *length - PENDING_HEADER) ||
        bytes[PENDING_HEADER + 3] != 2 || !record_order(bytes + PENDING_HEADER))
        return ESP_ERR_INVALID_STATE;
    return ESP_OK;
}

static bool same_pending_book(const uint8_t *bytes, const char *path, uint32_t media) {
    return get32(bytes + 4) == media && !strcmp((const char *)bytes + PENDING_HEADER + HEADER_SIZE, path);
}

static bool same_pending_revision(const uint8_t *bytes, int64_t modified, uint32_t size) {
    const uint64_t time = (uint64_t)modified;
    return get32(bytes + 8) == (uint32_t)time && get32(bytes + 12) == (uint32_t)(time >> 32) &&
        get32(bytes + PENDING_HEADER + 4) == size;
}

esp_err_t book_progress_stage(const char *path, uint32_t media, int64_t modified,
                              const book_progress_t *progress, bool latest) {
    uint8_t bytes[PENDING_MAX] = {'R', 'P', 'P', '1'};
    const size_t len = encode_position(bytes + PENDING_HEADER, path, progress);
    if (!len || strncmp(path, "/sdcard/", 8)) return ESP_ERR_INVALID_ARG;
    put32(bytes + 4, media);
    put32(bytes + 8, (uint32_t)(uint64_t)modified);
    put32(bytes + 12, (uint32_t)((uint64_t)modified >> 32));
    bytes[16] = latest;

    nvs_handle_t queue;
    esp_err_t err = nvs_open(pending_ns, NVS_READWRITE, &queue);
    if (err != ESP_OK) return warn_error(err);
    unsigned target = PENDING_SLOTS;
    for (unsigned slot = 0; slot < PENDING_SLOTS; ++slot) {
        uint8_t old[PENDING_MAX]; size_t length;
        esp_err_t read = read_pending(queue, slot, old, &length);
        if (read == ESP_ERR_NVS_NOT_FOUND && target == PENDING_SLOTS) target = slot;
        if (read == ESP_OK && same_pending_book(old, path, media)) {
            target = slot;
            break;
        }
    }
    if (target == PENDING_SLOTS) err = ESP_ERR_NVS_NOT_ENOUGH_SPACE;
    if (err == ESP_OK) {
        nvs_handle_t positions;
        err = nvs_open(NS, NVS_READWRITE, &positions);
        if (err == ESP_OK) {
            err = reserve_sequence(positions, bytes + PENDING_HEADER, progress->last_open_s);
            nvs_close(positions);
        }
    }
    if (err == ESP_OK) err = nvs_set_blob(queue, pending_keys[target], bytes, len + PENDING_HEADER);
    if (err == ESP_OK) err = nvs_commit(queue);
    nvs_close(queue);
    return warn_error(err);
}

bool book_progress_staged(const char *path, uint32_t media, int64_t modified,
                          uint32_t size, book_progress_t *out) {
    nvs_handle_t queue;
    if (nvs_open(pending_ns, NVS_READONLY, &queue) != ESP_OK) return false;
    bool found = false;
    for (unsigned slot = 0; slot < PENDING_SLOTS; ++slot) {
        uint8_t bytes[PENDING_MAX]; size_t length;
        if (read_pending(queue, slot, bytes, &length) != ESP_OK ||
            !same_pending_book(bytes, path, media) || !same_pending_revision(bytes, modified, size)) continue;
        const uint8_t *data = bytes + PENDING_HEADER;
        *out = (book_progress_t){
            .file_size = size, .chapter = (uint16_t)(data[8] | (data[9] << 8)),
            .byte_off = get32(data + 10), .px = data[14], .pct = data[15],
            .last_open_s = record_order(data),
        };
        found = true;
        break;
    }
    nvs_close(queue);
    return found;
}

static bool pending_mount_matches(uint32_t media, uint32_t mount) {
    uint32_t current, epoch;
    return read_pico_sd_cover_identity(&current, &epoch) && current == media && epoch == mount;
}

static esp_err_t erase_pending(unsigned slot) {
    nvs_handle_t queue;
    esp_err_t err = nvs_open(pending_ns, NVS_READWRITE, &queue);
    if (err != ESP_OK) return err;
    err = nvs_erase_key(queue, pending_keys[slot]);
    if (err == ESP_OK) err = nvs_commit(queue);
    nvs_close(queue);
    return err;
}

static esp_err_t replay_last(const char *path, uint32_t sequence, uint32_t media, uint32_t mount) {
    char last[PATH_CAP]; size_t len = sizeof(last);
#if KIIKO_S31_SINGLE_READER
    nvs_handle_t reader;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &reader);
    if (err == ESP_OK) {
        err = nvs_get_str(reader, "last", last, &len);
        nvs_close(reader);
    }
#else
    esp_err_t err = book_card_read_legacy(BOOK_CARD_READER, "last", last, &len);
#endif
    if (err == ESP_OK) {
        if (!len || !memchr(last, 0, len) || !path_valid(last)) return ESP_ERR_INVALID_STATE;
        if (!strcmp(last, path)) return ESP_OK;
        char key[11]; uint8_t previous[RECORD_CAP]; len = sizeof(previous);
        make_key(last, key);
        err = disk_read(key, previous, &len, NULL);
        if (err == ESP_OK && strcmp((const char *)previous + HEADER_SIZE, last)) return ESP_ERR_INVALID_STATE;
        if (err == ESP_OK && record_order(previous) >= sequence) return ESP_OK;
    }
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return err;
    if (!pending_mount_matches(media, mount)) return ESP_ERR_INVALID_STATE;
    return book_progress_set_last_path(path);
}

static esp_err_t replay_pending(const uint8_t *bytes, size_t length, uint32_t media, uint32_t mount) {
    const uint8_t *data = bytes + PENDING_HEADER;
    const size_t len = length - PENDING_HEADER;
    const char *path = (const char *)data + HEADER_SIZE;
    char key[11]; uint8_t previous[RECORD_CAP]; size_t previous_len = sizeof(previous);
    make_key(path, key);
    esp_err_t status = disk_read(key, previous, &previous_len, NULL);
    if (status == ESP_OK && strcmp((const char *)previous + HEADER_SIZE, path)) return ESP_ERR_INVALID_STATE;
    if (status != ESP_OK && status != ESP_ERR_NVS_NOT_FOUND) return status;
    const uint32_t sequence = record_order(data);
    // 重放中断后可以认出已写成功的同一条；较新的卡内记录优先。
    // Recognize an already verified write after interruption and preserve newer card data.
    if (status == ESP_OK && record_order(previous) >= sequence) {
        if (previous_len != len || memcmp(previous, data, len)) return ESP_OK;
    } else {
        if (!pending_mount_matches(media, mount)) return ESP_ERR_INVALID_STATE;
        status = disk_write(key, data, len);
        if (status != ESP_OK) return status;
        book_progress_notify_changed();
    }
    return bytes[16] ? replay_last(path, sequence, media, mount) : ESP_OK;
}

void book_progress_sync_staged(void) {
    uint32_t media, mount;
    if (s_restore_active || !read_pico_sd_cover_identity(&media, &mount)) return;
    nvs_handle_t queue;
    if (nvs_open(pending_ns, NVS_READONLY, &queue) != ESP_OK) return;
    static unsigned next;
    for (unsigned count = 0; count < PENDING_SLOTS; ++count) {
        const unsigned slot = next;
        next = (next + 1) % PENDING_SLOTS;
        uint8_t bytes[PENDING_MAX]; size_t length;
        if (read_pending(queue, slot, bytes, &length) != ESP_OK || get32(bytes + 4) != media) continue;
        const char *path = (const char *)bytes + PENDING_HEADER + HEADER_SIZE;
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
            (uint64_t)st.st_size > UINT32_MAX || !same_pending_revision(bytes, st.st_mtime, (uint32_t)st.st_size))
            continue;
        esp_err_t err = replay_pending(bytes, length, media, mount);
        if (err == ESP_OK && pending_mount_matches(media, mount)) err = erase_pending(slot);
        warn_error(err);
        break;
    }
    nvs_close(queue);
}

static esp_err_t pending_forget(const char *path) {
    if (strncmp(path, "/sdcard/", 8)) return ESP_OK;
    nvs_handle_t queue;
    esp_err_t err = nvs_open(pending_ns, NVS_READONLY, &queue);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    uint32_t media, mount;
    const bool card_known = read_pico_sd_cover_identity(&media, &mount);
    unsigned found = PENDING_SLOTS;
    for (unsigned slot = 0; slot < PENDING_SLOTS; ++slot) {
        uint8_t bytes[PENDING_MAX]; size_t length;
        if (read_pending(queue, slot, bytes, &length) != ESP_OK ||
            strcmp((const char *)bytes + PENDING_HEADER + HEADER_SIZE, path)) continue;
        if (!card_known) {err = ESP_ERR_INVALID_STATE; break;}
        if (same_pending_book(bytes, path, media)) {found = slot; break;}
    }
    nvs_close(queue);
    if (err != ESP_OK || found == PENDING_SLOTS) return err;
    if (!pending_mount_matches(media, mount)) return ESP_ERR_INVALID_STATE;
    return erase_pending(found);
}
