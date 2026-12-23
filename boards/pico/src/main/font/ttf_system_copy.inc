// 精简字体重排保留字形，轮廓、组合关系和原度量均保留。
// Renumber the retained glyphs while preserving their outlines, components and metrics.
typedef struct {
    const char *source;
    const char *path;
    size_t max_bytes;
    esp_err_t result;
} system_copy_t;

typedef struct {
    const char *tag;
    uint32_t source, offset, size, checksum;
} system_copy_table_t;

static uint32_t system_copy_checksum(const uint8_t *bytes, size_t count, uint32_t offset) {
    uint32_t sum = 0;
    for (size_t i = 0; i < count; ++i)
        sum += (uint32_t)bytes[i] << (24 - 8 * ((offset + i) & 3));
    return sum;
}

static bool system_copy_write(FILE *out, system_copy_table_t *table, uint32_t offset,
                              const uint8_t *bytes, size_t count) {
    if (fwrite(bytes, 1, count, out) != count) return false;
    table->checksum += system_copy_checksum(bytes, count, offset);
    return true;
}

static bool system_copy_add(uint8_t *keep, uint16_t *queue, size_t *count, int id) {
    if (id < 0 || id >= num_glyphs) return false;
    if (!keep[id]) {
        keep[id] = 1;
        queue[(*count)++] = (uint16_t)id;
    }
    return true;
}

static void system_copy_yield(size_t index) {
#if defined(ESP_PLATFORM) && KIIKO_PICO_RESCUE_LAYOUT
    if (index % 256 == 255) vTaskDelay(1);
#else
    (void)index;
#endif
}

typedef struct {
    uint8_t *keep;
    uint16_t *queue;
    size_t count, budget;
    bool valid;
} system_glyphs_t;

static void system_copy_try_glyph(system_glyphs_t *glyphs, uint32_t cp, bool required) {
    if (!glyphs->valid) return;
    const int id = stbtt_FindGlyphIndex(&font_info, (int)cp);
    if (!id) return;
    if (id < 0 || id >= num_glyphs) {
        glyphs->valid = false;
        return;
    }
    if (glyphs->keep[id]) return;
    // 为轮廓、映射和度量留空间，复合子字形另在成品检查时计入。
    // Budget the outline, cmap and metrics. The final size check includes composite dependencies.
    const size_t cost = file_glyph_len(id) + 20;
    if (!required && cost > glyphs->budget) return;
    glyphs->budget -= cost < glyphs->budget ? cost : glyphs->budget;
    glyphs->valid = system_copy_add(glyphs->keep, glyphs->queue, &glyphs->count, id);
}

#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
static void system_copy_visit_label(const char *label, void *context) {
    system_glyphs_t *glyphs = context;
    while (*label) system_copy_try_glyph(glyphs, decode_utf8(&label), true);
}
#endif

static bool system_copy_collect(uint8_t *keep, uint16_t *queue, uint8_t *scratch,
                                bool include_common, size_t budget) {
#if !KIIKO_PICO_RESCUE_LAYOUT
    const stbtt_fontinfo *common = reader_builtin_fallback();
    if (!common) return false;
#endif
    size_t count = 0;
    if (!system_copy_add(keep, queue, &count, 0)) return false;
    system_glyphs_t glyphs = {keep, queue, count, budget > 1024 ? budget - 1024 : 0, true};
    for (uint32_t cp = 0x20; cp <= 0x7e; ++cp) system_copy_try_glyph(&glyphs, cp, true);
#if KIIKO_PICO_RESCUE_LAYOUT || KIIKO_S31_SINGLE_READER
    ui_locale_visit_labels(system_copy_visit_label, &glyphs);
    system_copy_visit_label("夜间模式电池状态栏签名首页最近阅读继续书架文件管理传输个性化锁屏与电源连接通用维护"
                            "设置保存失败请重试字体加载转换机身空间不足存储卡闪退恢复配置进度书签年月日周基础界面字已保存仅转换些交午协古另己护拒极核池润程端绝被角送错匹国决迁值批"
                            "正在启动正在重启正在打开书籍正在载入书架"
                            "，。！？、：；（）《》〈〉【】「」『』“”‘’—…·℃°×←→□", &glyphs);
#if KIIKO_PICO_RESCUE_LAYOUT
    (void)include_common;
#endif
#endif
#if !KIIKO_PICO_RESCUE_LAYOUT
    // Use remaining space for common glyphs after the interface labels.
    // Prioritize labels, then the bundled outline and bitmap repertoires for titles, filenames and IME.
    for (int cp = 0x7f; cp <= 0x2ffff && glyphs.budget; ++cp) {
        if (cp == 0x10000) cp = 0x20000;
        if (stbtt_FindGlyphIndex(common, cp)) system_copy_try_glyph(&glyphs, cp, false);
    }
    if (include_common) {
        for (int cp = 0x4e00; cp <= 0x9fff && glyphs.budget; ++cp)
            if (ui_hanzi_has(cp)) system_copy_try_glyph(&glyphs, cp, false);
    }
#endif
    if (!glyphs.valid || glyphs.count <= 1) return false;
    count = glyphs.count;
    // 按原字形顺序读取，减少从 TF 反复跳读。/ Scan glyph headers in source order to avoid repeatedly seeking on TF.
    size_t ordered = 0;
    for (int id = 0; id < num_glyphs; ++id)
        if (keep[id]) queue[ordered++] = (uint16_t)id;
    for (size_t i = 0; i < count; ++i) {
        const int id = queue[i];
        const uint32_t length = file_glyph_len(id);
        if (length > TTF_GLYF_ARENA) return false;
        system_copy_yield(i);
        if (length < 10) continue;
        const uint32_t at = file_glyf_off + file_glyph_off(id);
        if (!file_read_at(at, scratch, 2)) return false;
        if ((int16_t)be16(scratch) >= 0) continue;
        if (!file_read_at(at + 2, scratch + 2, length - 2)) return false;
        int children[TTF_TREE_MAX], child_count = 0;
        if (!enqueue_composite_children(scratch, length, children, &child_count)) return false;
        for (int index = 0; index < child_count; ++index)
            if (!system_copy_add(keep, queue, &count, children[index])) return false;
    }
    return true;
}

// Format 12 supports supplementary characters and coalesces consecutive glyph IDs.
static bool system_copy_group(FILE *out, system_copy_table_t *table, uint32_t index,
                              uint32_t first, uint32_t last, int glyph) {
    if (!out) return true;
    uint8_t entry[12];
    put_be32(entry, first);
    put_be32(entry + 4, last);
    put_be32(entry + 8, (uint32_t)glyph);
    return system_copy_write(out, table, 28 + 12 * index, entry, sizeof(entry));
}

static uint32_t system_copy_cmap(FILE *out, system_copy_table_t *table,
                                 const uint8_t *keep, const uint16_t *remap) {
    if (out) {
        uint8_t header[28] = {0};
        put_be16(header + 2, 1);
        put_be16(header + 4, 3);
        put_be16(header + 6, 10);
        put_be32(header + 8, 12);
        put_be16(header + 12, 12);
        put_be32(header + 16, table->size - 12);
        put_be32(header + 24, (table->size - 28) / 12);
        if (!system_copy_write(out, table, 0, header, sizeof(header))) return 0;
    }
    uint32_t groups = 0, first = 0, last = 0;
    int first_glyph = 0;
    for (uint32_t cp = 0x20; cp <= 0x2ffff; ++cp) {
        if (cp == 0x10000) cp = 0x20000;
        const int source = stbtt_FindGlyphIndex(&font_info, (int)cp);
        if (source <= 0 || source >= num_glyphs || !keep[source]) continue;
        const int glyph = remap[source];
        if (first_glyph && cp == last + 1 && glyph == first_glyph + (int)(cp - first)) {
            last = cp;
            continue;
        }
        if (first_glyph && !system_copy_group(out, table, groups++, first, last, first_glyph)) return 0;
        first = last = cp;
        first_glyph = glyph;
    }
    if (first_glyph && !system_copy_group(out, table, groups++, first, last, first_glyph)) return 0;
    return groups ? 28 + groups * 12 : 0;
}

// 写入复合轮廓前替换每个子字形引用。/ Rewrite component glyph IDs before emitting a composite.
static bool system_copy_remap_components(uint8_t *blob, uint32_t length,
                                         const uint8_t *keep, const uint16_t *remap) {
    if (length < 10 || (int16_t)be16(blob) >= 0) return true;
    uint32_t offset = 10;
    uint16_t flags;
    do {
        if (offset + 4 > length) return false;
        flags = be16(blob + offset);
        const uint16_t child = be16(blob + offset + 2);
        if (child >= num_glyphs || !keep[child]) return false;
        put_be16(blob + offset + 2, remap[child]);
        offset += (flags & 1) ? 8 : 6;
        if (flags & 8) offset += 2;
        else if (flags & 64) offset += 4;
        else if (flags & 128) offset += 8;
        if (offset > length) return false;
    } while (flags & 32);
    return true;
}

static bool system_copy_hmtx(FILE *out, system_copy_table_t *table, const uint8_t *keep,
                             unsigned source_metrics, unsigned metrics) {
    uint8_t data[4];
    if (!file_read_at(table->source + 4 * (source_metrics - 1), data, 2)) return false;
    const uint16_t last_advance = be16(data);
    uint32_t offset = 0;
    for (unsigned id = 0; id < (unsigned)num_glyphs; ++id) {
        if (!keep[id]) continue;
        if (id < source_metrics) {
            if (!file_read_at(table->source + 4 * id, data, sizeof(data))) return false;
        } else {
            put_be16(data, last_advance);
            if (!file_read_at(table->source + 4 * source_metrics + 2 * (id - source_metrics),
                              data + 2, 2)) return false;
        }
        const unsigned bytes = offset < 4 * metrics ? 4 : 2;
        if (!system_copy_write(out, table, offset, data + 4 - bytes, bytes)) return false;
        offset += bytes;
    }
    return offset == table->size;
}

static bool system_copy_emit(FILE *out, system_copy_table_t *tables, size_t table_count,
                             const uint8_t *keep, const uint16_t *remap,
                             const uint8_t *new_loca, uint8_t *scratch,
                             unsigned glyphs, unsigned source_metrics, unsigned metrics) {
    const uint8_t pad[3] = {0};
    for (size_t i = 0; i < table_count; ++i) {
        system_copy_table_t *t = &tables[i];
        if (fseek(out, t->offset, SEEK_SET) != 0) return false;
        if (!strcmp(t->tag, "cmap")) {
            if (system_copy_cmap(out, t, keep, remap) != t->size) return false;
        } else if (!strcmp(t->tag, "glyf")) {
            uint32_t offset = 0;
            for (int id = 0; id < num_glyphs; ++id) {
                system_copy_yield((size_t)id);
                uint32_t len = keep[id] ? file_glyph_len(id) : 0;
                if (!len) continue;
                if (!file_read_at(file_glyf_off + file_glyph_off(id), scratch, len) ||
                    !system_copy_remap_components(scratch, len, keep, remap) ||
                    !system_copy_write(out, t, offset, scratch, len)) return false;
                offset += len;
            }
        } else if (!strcmp(t->tag, "hmtx")) {
            if (!system_copy_hmtx(out, t, keep, source_metrics, metrics)) return false;
        } else if (!strcmp(t->tag, "loca")) {
            if (!system_copy_write(out, t, 0, new_loca, t->size)) return false;
        } else {
            for (uint32_t offset = 0; offset < t->size;) {
                uint32_t len = t->size - offset;
                if (len > TTF_GLYF_ARENA) len = TTF_GLYF_ARENA;
                if (!file_read_at(t->source + offset, scratch, len)) return false;
                if (offset == 0) {
                    if (!strcmp(t->tag, "head")) memset(scratch + 8, 0, 4);
                    if (!strcmp(t->tag, "hhea")) put_be16(scratch + 34, metrics);
                    if (!strcmp(t->tag, "maxp")) put_be16(scratch + 4, glyphs);
                }
                if (!system_copy_write(out, t, offset, scratch, len)) return false;
                offset += len;
            }
        }
        const uint32_t padding = align4(t->size) - t->size;
        if (fwrite(pad, 1, padding, out) != padding) return false;
    }
    return true;
}

static bool system_copy_finish(FILE *out, const system_copy_table_t *tables) {
    enum { TABLE_COUNT = 7 };
    uint8_t header[12 + TABLE_COUNT * 16] = {0};
    put_be32(header, UINT32_C(0x00010000));
    put_be16(header + 4, TABLE_COUNT);
    put_be16(header + 6, 64);
    put_be16(header + 8, 2);
    put_be16(header + 10, 16 * TABLE_COUNT - 64);
    uint32_t sum = 0, adjust_at = 0;
    for (int i = 0; i < TABLE_COUNT; ++i) {
        const system_copy_table_t *t = &tables[i];
        uint8_t *record = header + 12 + 16 * i;
        memcpy(record, t->tag, 4);
        put_be32(record + 4, t->checksum);
        put_be32(record + 8, t->offset);
        put_be32(record + 12, t->size);
        sum += t->checksum;
        if (!strcmp(t->tag, "head")) adjust_at = t->offset + 8;
    }
    uint8_t adjust[4];
    put_be32(adjust, UINT32_C(0xb1b0afba) - sum - system_copy_checksum(header, sizeof(header), 0));
    return adjust_at && fseek(out, 0, SEEK_SET) == 0 && fwrite(header, 1, sizeof(header), out) == sizeof(header) &&
        fseek(out, adjust_at, SEEK_SET) == 0 && fwrite(adjust, 1, sizeof(adjust), out) == sizeof(adjust) &&
        fflush(out) == 0 && fsync(fileno(out)) == 0;
}

#if KIIKO_S31_SINGLE_READER
static esp_err_t system_copy_complete(const system_copy_t *job, const struct stat *source) {
    enum { BLOCK = 16 * 1024 };
    uint8_t *buffer = heap_caps_malloc(BLOCK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buffer) return ESP_ERR_NO_MEM;
    FILE *out = fopen(job->path, "wb");
    bool ok = out != NULL;
    for (uint32_t offset = 0; ok && offset < (uint32_t)source->st_size;) {
        size_t count = (uint32_t)source->st_size - offset;
        if (count > BLOCK) count = BLOCK;
        ok = file_read_at(offset, buffer, count) && fwrite(buffer, 1, count, out) == count;
        offset += count;
    }
    if (out) {
        if (ok) ok = fflush(out) == 0 && fsync(fileno(out)) == 0;
        if (fclose(out)) ok = false;
    }
    struct stat latest;
    ok = ok && stat(job->source, &latest) == 0 &&
        latest.st_size == source->st_size && latest.st_mtime == source->st_mtime;
    if (!ok) unlink(job->path);
    heap_caps_free(buffer);
    return ok ? ESP_OK : ESP_FAIL;
}
#endif

static bool system_copy_current(void *context) {
    system_copy_t *job = context;
    struct stat source, opened;
    uint8_t header[12 + 32 * 16];
    job->result = ESP_ERR_INVALID_RESPONSE;
#if KIIKO_PICO_RESCUE_LAYOUT
    if (cff_outline || pico_mfpk_is_ui_subset(s_cur->f_pack)) {
        job->result = ESP_ERR_NOT_SUPPORTED;
        return false;
    }
#endif
    if (font_fd < 0 || num_glyphs < 2 || num_glyphs > UINT16_MAX ||
        stat(job->source, &source) != 0 || fstat(font_fd, &opened) != 0 ||
        source.st_size != opened.st_size || source.st_size < (off_t)sizeof(header) ||
        (uint64_t)source.st_size > UINT32_MAX || !file_read_at(0, header, sizeof(header))) return false;
#if KIIKO_S31_SINGLE_READER
    if ((uint64_t)source.st_size <= job->max_bytes) {
        job->result = system_copy_complete(job, &source);
        return job->result == ESP_OK;
    }
    if (cff_outline) job->result = ESP_ERR_NOT_SUPPORTED;
#endif
    if (cff_outline) return false;
    uint32_t source_size = (uint32_t)source.st_size;
#if KIIKO_PICO_RESCUE_LAYOUT
    if (s_cur->f_pack) source_size = pico_mfpk_length(s_cur->f_pack);
#endif

    const uint32_t loca_width = loca_long ? 4 : 2;
    const uint32_t loca_size = (num_glyphs + 1u) * loca_width;
    if (file_loca_len < loca_size || file_glyf_off > source_size || file_glyf_len > source_size - file_glyf_off) return false;
    uint32_t previous = 0;
    for (int id = 0; id <= num_glyphs; ++id) {
        const uint32_t offset = file_glyph_off(id);
        if (offset < previous || offset > file_glyf_len) return false;
        previous = offset;
    }

    system_copy_table_t tables[] = {
        {.tag = "cmap"}, {.tag = "glyf"}, {.tag = "head"}, {.tag = "hhea"},
        {.tag = "hmtx"}, {.tag = "loca", .size = loca_size}, {.tag = "maxp"},
    };
    for (size_t i = 0; i < sizeof(tables) / sizeof(tables[0]); ++i) {
        system_copy_table_t *t = &tables[i];
        if (i < 2 || t->size) continue;
        if (!find_sfnt_table(header, sizeof(header), t->tag, &t->source, &t->size) ||
            t->source > source_size || t->size > source_size - t->source) return false;
    }
    enum { HEAD = 2, HHEA, HMTX, LOCA, MAXP };
    uint8_t count_bytes[2];
    if (tables[HEAD].size < 54 || tables[HHEA].size < 36 || tables[MAXP].size < 6 ||
        !file_read_at(tables[HHEA].source + 34, count_bytes, sizeof(count_bytes))) return false;
    const unsigned source_metrics = be16(count_bytes);
    if (!source_metrics || source_metrics > (unsigned)num_glyphs ||
        tables[HMTX].size < 4 * source_metrics + 2 * (num_glyphs - source_metrics)) return false;

    job->result = ESP_ERR_NO_MEM;
    uint8_t *keep = heap_caps_calloc(num_glyphs, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint16_t *queue = heap_caps_malloc((size_t)num_glyphs * sizeof(*queue), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *loca = heap_caps_malloc(loca_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *scratch = heap_caps_malloc(TTF_GLYF_ARENA, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!keep || !queue || !loca || !scratch) goto cleanup;

    const size_t table_count = sizeof(tables) / sizeof(tables[0]);
    bool fits = false;
    unsigned glyphs = 0, metrics = 0;
#if KIIKO_PICO_RESCUE_LAYOUT
    const int try_common = 0;
#elif KIIKO_S31_SINGLE_READER
    const int try_common = 2;
#else
    const int try_common = 1;
#endif
    for (int common = try_common; common >= 0 && !fits; --common) {
        memset(keep, 0, (size_t)num_glyphs);
        job->result = ESP_ERR_INVALID_RESPONSE;
#if KIIKO_PICO_RESCUE_LAYOUT
        const size_t budget = common ? job->max_bytes : job->max_bytes - job->max_bytes / 12;
#elif KIIKO_S31_SINGLE_READER
        const size_t budget = common == 2 ? job->max_bytes - job->max_bytes / 12 :
                              common == 1 ? job->max_bytes - job->max_bytes / 4 : 0;
#else
        const size_t budget = SIZE_MAX;
#endif
        if (!system_copy_collect(keep, queue, scratch, common != 0, budget)) {
            if (common) continue;
            goto cleanup;
        }
        // 收集完成后复用队列空间保存旧编号到新编号的映射。/ Reuse the collection queue for the old-to-new glyph map.
        glyphs = metrics = 0;
        uint32_t outlines = 0;
        for (int id = 0; id <= num_glyphs; ++id) {
            if (id < num_glyphs && !keep[id]) continue;
            if (loca_long) put_be32(loca + glyphs * loca_width, outlines);
            else put_be16(loca + glyphs * loca_width, (uint16_t)(outlines / 2));
            if (id < num_glyphs) {
                queue[id] = (uint16_t)glyphs++;
                if ((unsigned)id < source_metrics) ++metrics;
                outlines += file_glyph_len(id);
            }
        }
        tables[0].size = system_copy_cmap(NULL, NULL, keep, queue);
        tables[1].size = outlines;
        // 保留首个共享字宽，之后只写侧边距。/ Emit one shared advance; the remaining glyphs only need bearings.
        if (metrics < glyphs) ++metrics;
        tables[HMTX].size = 4 * metrics + 2 * (glyphs - metrics);
        tables[LOCA].size = (glyphs + 1) * loca_width;
        if (!tables[0].size) goto cleanup;

        uint64_t size = 12 + 16 * table_count;
        job->result = ESP_ERR_INVALID_SIZE;
        for (size_t i = 0; i < table_count; ++i) {
            tables[i].offset = (uint32_t)size;
            size += (tables[i].size + UINT64_C(3)) & ~UINT64_C(3);
        }
        fits = size <= job->max_bytes && size <= UINT32_MAX;
    }
    if (!fits) goto cleanup;

    job->result = ESP_FAIL;
    FILE *out = fopen(job->path, "wb");
    if (out) {
        const bool written = system_copy_emit(out, tables, table_count, keep, queue, loca, scratch, glyphs, source_metrics, metrics) &&
            system_copy_finish(out, tables);
        const int closed = fclose(out);
        if (written && closed == 0) {
            struct stat latest;
            if (stat(job->source, &latest) == 0 && latest.st_size == source.st_size &&
                latest.st_mtime == source.st_mtime) job->result = ESP_OK;
        }
        if (job->result != ESP_OK) unlink(job->path);
    }

cleanup:
    heap_caps_free(scratch);
    heap_caps_free(loca);
    heap_caps_free(queue);
    heap_caps_free(keep);
    return job->result == ESP_OK;
}

esp_err_t ttf_font_convert_system(const char *source, const char *destination, size_t limit) {
    system_copy_t copy = {.source = source, .path = destination, .max_bytes = limit,
                          .result = ESP_ERR_INVALID_RESPONSE};
    (void)ttf_font_draw_with_path(source, system_copy_current, &copy);
    return copy.result;
}
