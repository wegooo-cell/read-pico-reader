/* SPDX-License-Identifier: Apache-2.0
 * 中文：Pico 阅读器主题预设与两槽自定义排版 NVS 存档（不保存 TF 字体路径，避免换卡失效）。
 * English: Pico reader theme presets and 2-slot custom layout NVS persistence (omits TF font paths).
 */
#define NVS_KEY_BOOK_THEME "bk_theme"
#define NVS_KEY_LAYOUT_PRESETS "rd_lpre"
#define NVS_KEY_READER_SHOW_STATUS "rd_status"
#define NVS_KEY_READER_STATUS_CHAPTER "rd_st_ch"
#define NVS_KEY_BOOK_BG_STATUS_MODE "bk_bg_sm"
#define NVS_KEY_READER_SHOW_FOOTNOTES "rd_fn"
#define NVS_KEY_TICKET_DARK "tk_dark"
#define NVS_KEY_COLLAGE_NAME "cl_name"
#define LAYOUT_PRESET_MAGIC UINT32_C(0x524c5031)

typedef struct {
    uint32_t magic;
    uint32_t checksum;
    app_book_layout_preset_t slots[APP_BOOK_CUSTOM_PRESET_COUNT];
} layout_preset_blob_t;

static app_book_theme_t s_book_theme = APP_BOOK_THEME_NONE;
static app_book_layout_preset_t s_layout_presets[APP_BOOK_CUSTOM_PRESET_COUNT];
static bool s_reader_show_status = true;
static bool s_reader_status_chapter = true;
static uint8_t s_book_bg_status_mode = 0;
static bool s_reader_show_footnotes = true;
static bool s_ticket_dark = false;
static char s_collage_name[48];

static uint32_t layout_preset_checksum(const app_book_layout_preset_t slots[APP_BOOK_CUSTOM_PRESET_COUNT]) {
    uint32_t h = UINT32_C(2166136261);
    const uint8_t *p = (const uint8_t *)slots;
    for (size_t i = 0; i < sizeof(app_book_layout_preset_t) * APP_BOOK_CUSTOM_PRESET_COUNT; ++i) {
        h ^= p[i];
        h *= UINT32_C(16777619);
    }
    return h;
}

static bool layout_preset_valid(const app_book_layout_preset_t *p) {
    if (!p || !p->valid) return false;
    return p->px >= BOOK_READER_PX_MIN && p->px <= BOOK_READER_PX_MAX &&
           p->line >= BOOK_READER_LINE_MIN && p->line <= BOOK_READER_LINE_MAX &&
           p->para >= BOOK_READER_PARAGRAPH_MIN && p->para <= BOOK_READER_PARAGRAPH_MAX &&
           (p->para % BOOK_READER_PARAGRAPH_STEP) == 0 &&
           p->tracking < APP_BOOK_TRACK_COUNT &&
           p->indent <= 3 &&
           p->indent_adjust >= -100 && p->indent_adjust <= 100 &&
           p->reading_line <= 2 &&
           p->reading_line_full <= 1 &&
           p->reading_line_offset >= -8 && p->reading_line_offset <= 8 &&
           (p->reading_line_offset % 2) == 0 &&
           p->theme < APP_BOOK_THEME_COUNT &&
           reader_edges_valid(p->edges);
}

static void book_layout_presets_load(nvs_handle_t h) {
    s_book_theme = APP_BOOK_THEME_NONE;
    s_reader_show_status = true;
    s_reader_status_chapter = true;
    s_book_bg_status_mode = 0;
    s_reader_show_footnotes = true;
    s_ticket_dark = false;
    s_collage_name[0] = 0;
    memset(s_layout_presets, 0, sizeof(s_layout_presets));
    uint8_t theme = 0, flag = 0;
    if (nvs_get_u8(h, NVS_KEY_BOOK_THEME, &theme) == ESP_OK && theme < APP_BOOK_THEME_COUNT)
        s_book_theme = (app_book_theme_t)theme;
    if (nvs_get_u8(h, NVS_KEY_READER_SHOW_STATUS, &flag) == ESP_OK && flag <= 1)
        s_reader_show_status = flag != 0;
    if (nvs_get_u8(h, NVS_KEY_READER_STATUS_CHAPTER, &flag) == ESP_OK && flag <= 1)
        s_reader_status_chapter = flag != 0;
    if (nvs_get_u8(h, NVS_KEY_BOOK_BG_STATUS_MODE, &flag) == ESP_OK && flag <= 1)
        s_book_bg_status_mode = flag;
    if (nvs_get_u8(h, NVS_KEY_READER_SHOW_FOOTNOTES, &flag) == ESP_OK && flag <= 1)
        s_reader_show_footnotes = flag != 0;
    if (nvs_get_u8(h, NVS_KEY_TICKET_DARK, &flag) == ESP_OK && flag <= 1)
        s_ticket_dark = flag != 0;
    size_t name_len = sizeof(s_collage_name);
    if (nvs_get_str(h, NVS_KEY_COLLAGE_NAME, s_collage_name, &name_len) != ESP_OK)
        s_collage_name[0] = 0;
    s_collage_name[sizeof(s_collage_name) - 1] = 0;
    layout_preset_blob_t blob;
    size_t size = sizeof(blob);
    if (nvs_get_blob(h, NVS_KEY_LAYOUT_PRESETS, &blob, &size) == ESP_OK &&
        size == sizeof(blob) && blob.magic == LAYOUT_PRESET_MAGIC &&
        blob.checksum == layout_preset_checksum(blob.slots)) {
        for (unsigned i = 0; i < APP_BOOK_CUSTOM_PRESET_COUNT; ++i) {
            if (layout_preset_valid(&blob.slots[i])) s_layout_presets[i] = blob.slots[i];
        }
    }
}

void app_settings_book_builtin_preset(app_book_theme_t theme, app_book_layout_preset_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->valid = 1;
    out->tracking = (uint8_t)(-APP_BOOK_TRACK_MIN);
    out->indent = 2;
    switch (theme) {
    case APP_BOOK_THEME_GRIDNOTE:
        // 紧凑速读：38px · 行115% · 段10% · 字距-1 · 边18/18 · 2字缩进 · 无阅读线（段距按10%步进由15%取整）
        out->px = 38; out->line = 115; out->para = 10;
        out->tracking = (uint8_t)(-1 - APP_BOOK_TRACK_MIN);
        out->edges = reader_edges_symmetric(18, 0);
        out->theme = APP_BOOK_THEME_GRIDNOTE;
        break;
    case APP_BOOK_THEME_JOURNAL:
        // 稀疏舒朗：44px · 行192% · 段100% · 字距+4 · 边58/58 · 无缩进 · 无阅读线
        out->px = 44; out->line = 192; out->para = 100;
        out->tracking = (uint8_t)(4 - APP_BOOK_TRACK_MIN);
        out->indent = 0;
        out->edges = reader_edges_symmetric(58, 0);
        out->theme = APP_BOOK_THEME_JOURNAL;
        break;
    case APP_BOOK_THEME_MODERNIST:
        // 大字省力：56px · 行146% · 段60% · 字距+1 · 边26/26 · 2字缩进 · 无阅读线
        out->px = 56; out->line = 146; out->para = 60;
        out->tracking = (uint8_t)(1 - APP_BOOK_TRACK_MIN);
        out->edges = reader_edges_symmetric(26, 0);
        out->theme = APP_BOOK_THEME_MODERNIST;
        break;
    default:
        // 均衡书卷（默认）：46px · 行142% · 段50% · 字距+1 · 边34/34 · 2字缩进 · 保留原竖线题头
        out->px = 46; out->line = 142; out->para = 50;
        out->tracking = (uint8_t)(1 - APP_BOOK_TRACK_MIN);
        out->edges = reader_edges_symmetric(34, 0);
        out->theme = APP_BOOK_THEME_NONE;
        break;
    }
}

app_book_theme_t app_settings_book_theme(void) { return s_book_theme; }

bool app_settings_set_book_theme(app_book_theme_t theme) {
    if ((unsigned)theme >= APP_BOOK_THEME_COUNT) return false;
    if (theme == s_book_theme) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u8(h, NVS_KEY_BOOK_THEME, (uint8_t)theme);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    s_book_theme = theme;
    return true;
}

const app_book_layout_preset_t *app_settings_book_custom_preset(unsigned slot) {
    if (slot >= APP_BOOK_CUSTOM_PRESET_COUNT) return NULL;
    return &s_layout_presets[slot];
}

static bool layout_presets_commit_slots(const app_book_layout_preset_t next[APP_BOOK_CUSTOM_PRESET_COUNT]) {
    layout_preset_blob_t blob;
    blob.magic = LAYOUT_PRESET_MAGIC;
    memcpy(blob.slots, next, sizeof(blob.slots));
    blob.checksum = layout_preset_checksum(blob.slots);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_blob(h, NVS_KEY_LAYOUT_PRESETS, &blob, sizeof(blob));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    memcpy(s_layout_presets, next, sizeof(s_layout_presets));
    return true;
}

bool app_settings_save_book_custom_preset(unsigned slot) {
    if (slot >= APP_BOOK_CUSTOM_PRESET_COUNT) return false;
    app_book_layout_preset_t next[APP_BOOK_CUSTOM_PRESET_COUNT];
    memcpy(next, s_layout_presets, sizeof(next));
    app_book_layout_preset_t *p = &next[slot];
    memset(p, 0, sizeof(*p));
    p->valid = 1;
    p->px = s_book_px;
    p->line = (uint16_t)s_book_line;
    p->para = (int8_t)s_book_para;
    p->tracking = s_book_tracking;
    p->indent = s_book_indent;
    p->indent_adjust = app_settings_book_indent_adjust();
    p->reading_line = s_book_reading_line;
    p->reading_line_full = s_book_rule_full ? 1 : 0;
    p->reading_line_offset = app_settings_book_reading_line_offset();
    p->theme = (uint8_t)s_book_theme;
    p->edges = s_book_edges;
    if (!layout_preset_valid(p)) return false;
    return layout_presets_commit_slots(next);
}

bool app_settings_clear_book_custom_preset(unsigned slot) {
    if (slot >= APP_BOOK_CUSTOM_PRESET_COUNT) return false;
    app_book_layout_preset_t next[APP_BOOK_CUSTOM_PRESET_COUNT];
    memcpy(next, s_layout_presets, sizeof(next));
    memset(&next[slot], 0, sizeof(next[slot]));
    return layout_presets_commit_slots(next);
}

bool app_settings_apply_book_layout_values(const app_book_layout_preset_t *p) {
    if (!layout_preset_valid(p)) return false;
    if (!app_settings_try_book_layout_edges(p->px, p->line, p->para, p->edges)) return false;
    app_settings_set_book_tracking(p->tracking);
    app_settings_set_book_indent(p->indent);
    app_settings_set_book_indent_adjust(p->indent_adjust);
    (void)book_rule_set_format(p->reading_line, p->reading_line_full != 0);
    app_settings_set_book_reading_line_offset(p->reading_line_offset);
    if (!app_settings_set_book_theme((app_book_theme_t)p->theme)) return false;
    return true;
}

static bool pico_ext_put_u8(const char *key, uint8_t value) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u8(h, key, value);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK;
}

bool app_settings_reader_show_status(void) { return s_reader_show_status; }

bool app_settings_set_reader_show_status(bool show) {
    if (show == s_reader_show_status) return true;
    if (!pico_ext_put_u8(NVS_KEY_READER_SHOW_STATUS, show ? 1 : 0)) return false;
    s_reader_show_status = show;
    return true;
}

bool app_settings_reader_status_chapter(void) { return s_reader_status_chapter; }

bool app_settings_set_reader_status_chapter(bool chapter) {
    if (chapter == s_reader_status_chapter) return true;
    if (!pico_ext_put_u8(NVS_KEY_READER_STATUS_CHAPTER, chapter ? 1 : 0)) return false;
    s_reader_status_chapter = chapter;
    return true;
}

uint8_t app_settings_book_background_status_mode(void) { return s_book_bg_status_mode; }

bool app_settings_set_book_background_status_mode(uint8_t mode) {
    if (mode > 1) return false;
    if (mode == s_book_bg_status_mode) return true;
    if (!pico_ext_put_u8(NVS_KEY_BOOK_BG_STATUS_MODE, mode)) return false;
    s_book_bg_status_mode = mode;
    return true;
}

bool app_settings_reader_show_footnotes(void) { return s_reader_show_footnotes; }

bool app_settings_set_reader_show_footnotes(bool show) {
    if (show == s_reader_show_footnotes) return true;
    if (!pico_ext_put_u8(NVS_KEY_READER_SHOW_FOOTNOTES, show ? 1 : 0)) return false;
    s_reader_show_footnotes = show;
    return true;
}

bool app_settings_ticket_dark(void) { return s_ticket_dark; }

bool app_settings_set_ticket_dark(bool dark) {
    if (dark == s_ticket_dark) return true;
    if (!pico_ext_put_u8(NVS_KEY_TICKET_DARK, dark ? 1 : 0)) return false;
    s_ticket_dark = dark;
    return true;
}

const char *app_settings_collage_name(void) { return s_collage_name; }

bool app_settings_set_collage_name(const char *name) {
    char clean[sizeof(s_collage_name)];
    if (!name) name = "";
    snprintf(clean, sizeof(clean), "%s", name);
    if (!strcmp(clean, s_collage_name)) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = clean[0] ? nvs_set_str(h, NVS_KEY_COLLAGE_NAME, clean)
                             : nvs_erase_key(h, NVS_KEY_COLLAGE_NAME);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    snprintf(s_collage_name, sizeof(s_collage_name), "%s", clean);
    return true;
}
