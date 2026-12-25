/*
 * SPDX-License-Identifier: Apache-2.0
 * Share the status glyph cache across the S31 and Pico TrueType engines.
 */

// Retain only the glyphs needed by the status bar when slot 0 switches to the reader face.
static glyph_entry_t *s_status_glyphs;
enum { STATUS_CENTER_SLOTS = 4, STATUS_CENTER_BUDGET = 48 * 1024 };
typedef struct {
    glyph_entry_t *list;
    size_t bytes;
    uint32_t used;
    int px;
    char path[TTF_FONT_PATH_MAX];
    char text[128];
    bool valid;
} status_center_slot_t;

static status_center_slot_t s_center_slots[STATUS_CENTER_SLOTS];
static char s_status_font_path[TTF_FONT_PATH_MAX];
static uint32_t s_status_font_sig;
static int s_center_active = -1;
static uint32_t s_center_clock;
static size_t s_center_total_bytes;

static void status_free_list(glyph_entry_t **head) {
    while (*head) {
        glyph_entry_t *old = *head;
        *head = old->hash_next;
        heap_caps_free(old);
    }
}

static void status_free_center_slot(int idx) {
    if (idx < 0 || idx >= STATUS_CENTER_SLOTS) return;
    status_free_list(&s_center_slots[idx].list);
    if (s_center_total_bytes >= s_center_slots[idx].bytes) s_center_total_bytes -= s_center_slots[idx].bytes;
    else s_center_total_bytes = 0;
    s_center_slots[idx].bytes = 0;
    s_center_slots[idx].used = 0;
    s_center_slots[idx].px = 0;
    s_center_slots[idx].path[0] = 0;
    s_center_slots[idx].text[0] = 0;
    s_center_slots[idx].valid = false;
    if (s_center_active == idx) s_center_active = -1;
}

static void status_clear_all_centers(void) {
    for (int i = 0; i < STATUS_CENTER_SLOTS; ++i) status_free_center_slot(i);
    s_center_active = -1;
    s_center_clock = 0;
}

static const glyph_entry_t *status_glyph_in(const glyph_entry_t *head, uint32_t cp, int px) {
    for (const glyph_entry_t *g = head; g; g = g->hash_next)
        if (g->codepoint == cp && g->size == px) return g;
    return NULL;
}

static const glyph_entry_t *status_glyph(uint32_t cp, int px) {
    const glyph_entry_t *g = status_glyph_in(s_status_glyphs, cp, px);
    if (!g && s_center_active >= 0)
        g = status_glyph_in(s_center_slots[s_center_active].list, cp, px);
    return g;
}

static uint32_t status_current_font_sig(void) {
    return ((uint32_t)s_cur->f_num_glyphs) ^ (s_cur->f_file_glyf_len << 8) ^ s_cur->f_mem_len;
}

void ttf_status_capture(const char *signature, int number_px, int signature_px) {
    while (s_status_glyphs) {
        glyph_entry_t *old = s_status_glyphs;
        s_status_glyphs = old->hash_next;
        heap_caps_free(old);
    }
    const uint32_t cur_sig = font_ready ? status_current_font_sig() : 0;
    const bool keep_centers = signature && font_ready && s_status_font_path[0] &&
        !strcmp(s_status_font_path, font_path) && s_status_font_sig == cur_sig;
    if (!keep_centers) {
        status_clear_all_centers();
        s_status_font_path[0] = 0;
        s_status_font_sig = 0;
    }
    if (!signature || !font_ready) return;
    snprintf(s_status_font_path, sizeof(s_status_font_path), "%s", font_path);
    s_status_font_sig = cur_sig;

    size_t remaining = 48 * 1024;
    const char *samples[] = {"0123456789:%-", signature};
    for (int i = 0; i < 2; ++i) {
        const int px = i == 0 ? number_px : signature_px;
        const char *cursor = samples[i];
        warm_runs(px, cursor);
        while (*cursor) {
            uint32_t cp = decode_utf8(&cursor);
            if (status_glyph_in(s_status_glyphs, cp, px)) continue;
            const glyph_entry_t *g = get_glyph(cp, px);
            if (!g) return;
            size_t size = sizeof(*g) + g->bitmap_bytes;
            if (size > remaining) return;
            glyph_entry_t *copy = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!copy) return;
            *copy = *g;
            if (g->bitmap_bytes) {
                copy->bitmap = (uint8_t *)(copy + 1);
                memcpy(copy->bitmap, g->bitmap, g->bitmap_bytes);
            }
            copy->hash_next = s_status_glyphs;
            s_status_glyphs = copy;
            remaining -= size;
        }
    }
}

typedef struct {
    const char *text;
    int px;
    bool share_primary;
    glyph_entry_t *list;
    size_t bytes;
} status_center_ctx_t;

static bool status_capture_center_cb(void *arg) {
    status_center_ctx_t *ctx = (status_center_ctx_t *)arg;
    const bool borrowed = s_cur_index != TTF_FONT_SLOT_SYSTEM;
    const int saved_stroke = s_stroke_adjust;
    const bool saved_aa = s_antialias;
    const int saved_weight = s_cur->f_weight;
    if (borrowed) {
        s_stroke_adjust = 0;
        s_cur->f_weight = 400;
    }
    s_antialias = true;
    warm_runs(ctx->px, ctx->text);
    size_t remaining = 32 * 1024;
    bool ok = true;
    const char *cursor = ctx->text;
    while (*cursor) {
        uint32_t cp = decode_utf8(&cursor);
        if (ctx->share_primary && status_glyph_in(s_status_glyphs, cp, ctx->px)) continue;
        if (status_glyph_in(ctx->list, cp, ctx->px)) continue;
        const glyph_entry_t *g = get_glyph(cp, ctx->px);
        if (!g) { ok = false; break; }
        size_t size = sizeof(*g) + g->bitmap_bytes;
        if (size > remaining) { ok = false; break; }
        glyph_entry_t *copy = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!copy) { ok = false; break; }
        *copy = *g;
        if (g->bitmap_bytes) {
            copy->bitmap = (uint8_t *)(copy + 1);
            memcpy(copy->bitmap, g->bitmap, g->bitmap_bytes);
        }
        copy->hash_next = ctx->list;
        ctx->list = copy;
        ctx->bytes += size;
        remaining -= size;
    }
    s_antialias = saved_aa;
    if (borrowed) {
        s_stroke_adjust = saved_stroke;
        s_cur->f_weight = saved_weight;
    }
    return ok;
}

static int status_center_lru_victim(void) {
    int victim = -1;
    uint32_t oldest = UINT32_MAX;
    for (int i = 0; i < STATUS_CENTER_SLOTS; ++i) {
        if (!s_center_slots[i].valid) return i;
        if (victim < 0 || s_center_slots[i].used < oldest) {
            oldest = s_center_slots[i].used;
            victim = i;
        }
    }
    return victim >= 0 ? victim : 0;
}

void ttf_status_prepare_center(const char *path, const char *text, int px) {
    if (!path || !path[0] || !text || !text[0] || px <= 0) return;
    for (int i = 0; i < STATUS_CENTER_SLOTS; ++i) {
        if (s_center_slots[i].valid && s_center_slots[i].px == px &&
            !strcmp(s_center_slots[i].path, path) && !strcmp(s_center_slots[i].text, text)) {
            s_center_slots[i].used = ++s_center_clock;
            s_center_active = i;
            return;
        }
    }
    const bool share_primary = s_status_glyphs && s_status_font_path[0] && !strcmp(s_status_font_path, path);
    if (share_primary) {
        bool covered = true;
        for (const char *p = text; *p;) {
            if (!status_glyph_in(s_status_glyphs, decode_utf8(&p), px)) { covered = false; break; }
        }
        if (covered) {
            s_center_active = -1;
            return;
        }
    }
    if (s_status_font_path[0] && strcmp(s_status_font_path, path)) {
        status_free_list(&s_status_glyphs);
        status_clear_all_centers();
        s_status_font_path[0] = 0;
        s_status_font_sig = 0;
    }
    status_center_ctx_t ctx = {.text = text, .px = px, .share_primary = share_primary, .list = NULL, .bytes = 0};
    const bool ok = ttf_font_draw_with_path(path, status_capture_center_cb, &ctx);
    if (!ok) {
        status_free_list(&ctx.list);
        ctx.bytes = 0;
    }
    // Evict LRU chapter slots while exceeding total 48 KB budget.
    while (s_center_total_bytes + ctx.bytes > STATUS_CENTER_BUDGET) {
        int evict = -1;
        uint32_t oldest = UINT32_MAX;
        for (int i = 0; i < STATUS_CENTER_SLOTS; ++i) {
            if (!s_center_slots[i].valid || !s_center_slots[i].bytes) continue;
            if (evict < 0 || s_center_slots[i].used < oldest) {
                oldest = s_center_slots[i].used;
                evict = i;
            }
        }
        if (evict < 0) break;
        status_free_center_slot(evict);
    }
    const int slot = status_center_lru_victim();
    status_free_center_slot(slot);
    s_center_slots[slot].list = ctx.list;
    s_center_slots[slot].bytes = ctx.bytes;
    s_center_total_bytes += ctx.bytes;
    s_center_slots[slot].used = ++s_center_clock;
    s_center_slots[slot].px = px;
    snprintf(s_center_slots[slot].path, sizeof(s_center_slots[slot].path), "%s", path);
    snprintf(s_center_slots[slot].text, sizeof(s_center_slots[slot].text), "%s", text);
    s_center_slots[slot].valid = true;
    s_center_active = slot;
}

bool ttf_status_text_width_px(int px, const char *text, int *out_width) {
    if (!text || !out_width) return false;
    if (!s_status_glyphs && s_center_active < 0) return false;
    int width = 0;
    for (const char *p = text; *p;) {
        const glyph_entry_t *g = status_glyph(decode_utf8(&p), px);
        if (!g) return false;
        width += g->advance_x;
    }
    *out_width = width;
    return true;
}

bool ttf_status_draw(uint8_t *fb, int x, int y, int px, const char *text,
                     enum EpdFontFlags align) {
    if (!s_status_glyphs && s_center_active < 0) return false;
    int width = 0, above = 0, below = 0;
    for (const char *p = text; *p;) {
        const glyph_entry_t *g = status_glyph(decode_utf8(&p), px);
        if (!g) return false;
        width += g->advance_x;
        if (g->top > above) above = g->top;
        if (g->height - g->top > below) below = g->height - g->top;
    }
    if (align == EPD_DRAW_ALIGN_CENTER) x -= width / 2;
    if (align == EPD_DRAW_ALIGN_RIGHT) x -= width;
    y += (above - below) / 2;
    ttf_cover_lut_init();
    while (*text) {
        const glyph_entry_t *g = status_glyph(decode_utf8(&text), px);
        blit_upright(fb, x, y, g, 0, 15, true);
        x += g->advance_x;
    }
    return true;
}
