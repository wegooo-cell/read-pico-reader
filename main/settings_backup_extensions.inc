/* SPDX-License-Identifier: Apache-2.0
 * 完整备份v29的有标记扩展；兼容文件仍是v25。/ Tagged v29 full-backup extension; interchange stays v25.
 */
typedef struct {
    uint8_t lowghost, covers, margin_y;
    bool has_lowghost, has_covers, has_margin_y;
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    uint8_t reader_lock;
#endif
} settings_backup_extra_t;

static uint32_t backup_extra_hash(const uint8_t *bytes, size_t size) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

static bool backup_extra_write(FILE *file) {
    uint8_t block[12] = {'K', 'R', 'E', 1, 0, 1, s_book_margin_y, 0};
#if KIIKO_BOARD_METALIO47
    block[4] = s_low_ghost;
#endif
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    block[7] = s_reader_lock_style + 1;
#endif
    uint32_t hash = backup_extra_hash(block, 8);
    for (unsigned i = 0; i < 4; ++i) block[8+i] = hash >> (8*i);
    return fwrite(block, 1, sizeof(block), file) == sizeof(block);
}

static bool backup_extra_read(FILE *file, unsigned version, settings_backup_extra_t *extra) {
    *extra = (settings_backup_extra_t){.covers=1};
#if KIIKO_BOARD_METALIO47
    extra->lowghost = s_low_ghost;
#endif
    if (version < 28) return true;
    if (version == 28) {
        // 已交付的本地v28是五字节低残影块；页边距草案用互补的两个字节。
        // Delivered local v28 has a five-byte low-ghost block; the margin draft uses two complements.
        uint8_t first[2];
        if (fread(first, 1, 2, file) != 2) return false;
        if (first[0] <= 48 && (first[0] ^ first[1]) == 255) {
            extra->margin_y = first[0]; extra->has_margin_y = true;
            return true;
        }
        settings_backup_hold_t legacy = {.action=first[0], .checksum={first[1]}};
        if (fread(legacy.checksum+1, 1, 3, file) != 3 || legacy.action > 1 || !backup_hold_valid(&legacy)) return false;
        // 上游合并版v28在封面块后连写两字节边距；历史流的RP前缀不会与其混淆。
        // The combined upstream v28 appends two margin bytes after covers; history's RP prefix is distinct.
        long history = ftell(file);
        uint8_t margin[2];
        if (history < 0 || fread(margin, 1, 2, file) != 2) return false;
        if (margin[0] <= 48 && (margin[0] ^ margin[1]) == 255) {
            extra->covers = legacy.action; extra->has_covers = true;
            extra->margin_y = margin[0]; extra->has_margin_y = true;
            return true;
        }
        if (fseek(file, history, SEEK_SET)) return false;
        // 未发布的封面草案也用了同一布局，不能由这些字节推断封面开关。
        // The unpublished cover draft used identical bytes: never infer its cover switch here.
        extra->lowghost = legacy.action; extra->has_lowghost = true;
        return true;
    }
    uint8_t block[12];
    if (version != 29 || fread(block, 1, sizeof(block), file) != sizeof(block) ||
        memcmp(block, "KRE\1", 4) || block[4] > 1 || block[5] > 1 || block[6] > 48) return false;
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    if (block[7]) return false;
#else
    if (block[7] != 0 && block[7] != APP_LOCK_TICKET + 1 && block[7] != APP_LOCK_PNG_COVER + 1)
        return false;
#endif
    uint32_t hash = 0;
    for (unsigned i = 0; i < 4; ++i) hash |= (uint32_t)block[8+i] << (8*i);
    if (hash != backup_extra_hash(block, 8)) return false;
    *extra = (settings_backup_extra_t){.lowghost=block[4], .covers=block[5], .margin_y=block[6],
        .has_lowghost=true, .has_covers=true, .has_margin_y=true};
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    extra->reader_lock = block[7];
#endif
    return true;
}
