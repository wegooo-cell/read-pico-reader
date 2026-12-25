/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：锁屏票根从持久进度与真实阅读计数生成；没有可靠时钟时不编造今日数据。
 * 票面上下以裁纸缺口绘制，最近阅读的封面作为灰阶背景。
 * English: Build the ticket from persisted progress and measured reading data; omit daily data without a valid clock.
 * Scalloped paper edges sit over a grayscale wallpaper made from the latest book cover.
 * 用户修订：锁屏入口统一系统字体，截短测量须与实际界面字体及字号一致。
 * User revision: lock entry selects the system face; truncation must measure the actual UI face and size.
 */
#include "book_ticket.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include "app_content_open.h"
#include "boot_state.h"
#include "book_cover.h"
#include "book_cover_auto.h"
#include "book_excerpt.h"
#include "book_weread_cover.h"
#include "book_epub.h"
#include "book_progress.h"
#include "book_store.h"
#include "book_title.h"
#include "epdiy.h"
#include "esp_heap_caps.h"
#include "nvs.h"
#include "read_pico_pmu.h"
#include "settings.h"
#include "ttf_font.h"
#include "ui_kit.h"
#include "ui_image_dither.h"

#include "book/book_ticket_data.inc"

static uint8_t *cover_load(const char *path, const char *title, const char *author,
                           unsigned *width, unsigned *height) {
    uint8_t *gray = heap_caps_malloc(BOOK_COVER_W * BOOK_COVER_H,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!gray) return NULL;
    *width = BOOK_COVER_W;
    *height = BOOK_COVER_H;
    if (book_weread_cover_is_txt(path)) {
        if (book_weread_cover_read(path, gray, *width, *height)) return gray;
    } else if (pico_boot_asset_allowed(path)) {
        if (book_cover_read_lock_cached(path, title, author, gray, width, height) ||
            book_cover_load_io(path, title, author, gray, true, width, height, NULL) > 0) return gray;
    }
    *width = BOOK_COVER_W;
    *height = BOOK_COVER_H;
    if (book_auto_cover_render_for_path(path, title, *width, *height, gray)) return gray;
    free(gray);
    return NULL;
}

// 保留参考样式的封面裁切和亮度，增加采样点以保留更多封面轮廓。
// Keep the reference crop and tone while sampling more finely to retain cover contours.
enum { BACKDROP_WIDTH = 64, BACKDROP_HEIGHT = 112, BACKDROP_BLUR_RADIUS = 3 };

static uint8_t cover_blur_sample(const uint8_t *gray, unsigned width, unsigned height, int x, int y) {
    unsigned sum = 0, count = 0;
    for (int sy = y - BACKDROP_BLUR_RADIUS; sy <= y + BACKDROP_BLUR_RADIUS; sy += 2) {
        if (sy < 0 || (unsigned)sy >= height) continue;
        for (int sx = x - BACKDROP_BLUR_RADIUS; sx <= x + BACKDROP_BLUR_RADIUS; sx += 2) {
            if (sx < 0 || (unsigned)sx >= width) continue;
            sum += gray[sy * width + sx];
            ++count;
        }
    }
    return count ? (sum + count / 2) / count : gray[(size_t)y * width + x];
}

static void cover_background_draw(uint8_t *fb, const uint8_t *gray, unsigned width, unsigned height,
                                  uint8_t blurred[BACKDROP_HEIGHT][BACKDROP_WIDTH]) {
    if (!gray) {
        ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, 0xb0, fb);
        return;
    }
    const book_crop_t crop = book_cover_crop(width, height, UI_LOCK_WIDTH, UI_LOCK_HEIGHT);
    unsigned sum = 0, bright = 0;
    for (unsigned y = 0; y < BACKDROP_HEIGHT; ++y) {
        const int sy = crop.y + y * (crop.height - 1) / (BACKDROP_HEIGHT - 1);
        for (unsigned x = 0; x < BACKDROP_WIDTH; ++x) {
            const int sx = crop.x + x * (crop.width - 1) / (BACKDROP_WIDTH - 1);
            const uint8_t value = cover_blur_sample(gray, width, height, sx, sy);
            blurred[y][x] = value;
            sum += value;
            bright += value >= 192;
        }
    }
    const unsigned samples = BACKDROP_WIDTH * BACKDROP_HEIGHT;
    if (sum >= 180 * samples || bright * 100 >= 55 * samples) {
        for (unsigned y = 0; y < BACKDROP_HEIGHT; ++y)
            for (unsigned x = 0; x < BACKDROP_WIDTH; ++x)
                blurred[y][x] = (blurred[y][x] * 3 + 2) / 4;
    }
    for (int y = 0; y < UI_LOCK_HEIGHT; ++y) {
        const unsigned fy = y * (BACKDROP_HEIGHT - 1) * 256 / UI_LOCK_HEIGHT;
        const uint8_t *upper = blurred[fy >> 8], *lower = blurred[(fy >> 8) + 1];
        const unsigned dy = fy & 255;
        for (int x = 0; x < UI_LOCK_WIDTH; ++x) {
            const unsigned fx = x * (BACKDROP_WIDTH - 1) * 256 / UI_LOCK_WIDTH;
            const unsigned sx = fx >> 8, dx = fx & 255;
            const unsigned a = upper[sx] * (256 - dx) + upper[sx + 1] * dx;
            const unsigned b = lower[sx] * (256 - dx) + lower[sx + 1] * dx;
            const uint8_t value = (a * (256 - dy) + b * dy + 32768u) >> 16;
            epd_draw_pixel(x, y, ui_contrast_gray(value), fb);
        }
    }
}
enum {
    TICKET_LEFT = 86, TICKET_RIGHT = 598,
    TICKET_TOP = 115, TICKET_BOTTOM = 1093,
    TICKET_STUB_Y = 904,
    TICKET_WIDTH = TICKET_RIGHT - TICKET_LEFT,
    TICKET_CONTENT_LEFT = TICKET_LEFT + 30, TICKET_CONTENT_RIGHT = TICKET_RIGHT - 30,
    TICKET_CONTENT_WIDTH = TICKET_CONTENT_RIGHT - TICKET_CONTENT_LEFT,
    TICKET_STROKE_WIDTH = 2, TICKET_STROKE_GRAY = 0x90,
    TICKET_TOP_CORNER = 34, TICKET_BOTTOM_CORNER = 27,
    TICKET_BOTTOM_HOLE_RADIUS = 20, TICKET_BOTTOM_HOLE_STEP = TICKET_WIDTH / 7,
    TICKET_SHADOW_RADIUS = 26, TICKET_SHADOW_Y = 9,
    TICKET_CONTACT_RADIUS = 11, TICKET_CONTACT_X = 4, TICKET_CONTACT_Y = 12,
};

typedef struct { uint8_t top, bottom, side; } ticket_cut_t;
typedef struct {
    ticket_cut_t cuts[TICKET_WIDTH];
    uint16_t wide[TICKET_WIDTH + 1], near[TICKET_WIDTH + 1];
} ticket_paper_work_t;

static int ticket_notch(int distance, int radius) {
    return distance < radius ? (int)(sqrtf((float)(radius * radius - distance * distance)) + 0.5f) : 0;
}

static void ticket_shape(ticket_cut_t cuts[TICKET_WIDTH]) {
    for (int x = 0; x < TICKET_WIDTH; ++x) {
        const int opposite = TICKET_WIDTH - 1 - x;
        const int edge = x < opposite ? x : opposite;
        const int hole = (edge + TICKET_BOTTOM_HOLE_STEP / 2) / TICKET_BOTTOM_HOLE_STEP;
        const int bottom = hole ? ticket_notch(abs(edge - hole * TICKET_BOTTOM_HOLE_STEP),
                                                TICKET_BOTTOM_HOLE_RADIUS)
                                : ticket_notch(edge, TICKET_BOTTOM_CORNER);
        cuts[x] = (ticket_cut_t){ticket_notch(edge, TICKET_TOP_CORNER), bottom, ticket_notch(edge, 17)};
    }
}

static const ticket_cut_t *ticket_cuts(void) {
#if defined(ESP_PLATFORM) && KIIKO_BOARD_METALIO47
    static EXT_RAM_BSS_ATTR ticket_cut_t cuts[TICKET_WIDTH];
#else
    static ticket_cut_t cuts[TICKET_WIDTH];
#endif
    static bool ready;
    if (!ready) {
        ticket_shape(cuts);
        ready = true;
    }
    return cuts;
}

bool book_ticket_contains(int x, int y) {
    if (x < TICKET_LEFT || x >= TICKET_RIGHT) return false;
    const ticket_cut_t cut = ticket_cuts()[x - TICKET_LEFT];
    if (y < TICKET_TOP + cut.top || y >= TICKET_BOTTOM - cut.bottom) return false;
    if (y >= TICKET_STUB_Y - cut.side && y < TICKET_STUB_Y + cut.side) return false;
    return true;
}

static int shadow_overlap(int from, int to, int lo, int hi) {
    if (lo > from) from = lo;
    if (hi < to) to = hi;
    return to > from ? to - from : 0;
}

// A horizontal prefix sum of vertical coverage gives a box blur of the actual perforated silhouette.
static void shadow_row(uint16_t sum[TICKET_WIDTH + 1], const ticket_cut_t cuts[TICKET_WIDTH],
                       int y, int radius) {
    const int from = y - radius, to = y + radius + 1;
    sum[0] = 0;
    for (int x = 0; x < TICKET_WIDTH; ++x)
        sum[x + 1] = sum[x] +
            shadow_overlap(from, to, TICKET_TOP + cuts[x].top, TICKET_STUB_Y - cuts[x].side) +
            shadow_overlap(from, to, TICKET_STUB_Y + cuts[x].side, TICKET_BOTTOM - cuts[x].bottom);
}

static unsigned shadow_alpha(const uint16_t sum[TICKET_WIDTH + 1], int x, int radius, unsigned strength) {
    int left = x - radius, right = x + radius + 1;
    if (left < 0) left = 0;
    if (right > TICKET_WIDTH) right = TICKET_WIDTH;
    if (left >= right) return 0;
    const unsigned size = radius * 2 + 1;
    return (sum[right] - sum[left]) * strength / (size * size);
}

static void ticket_paper_column(uint8_t *fb, int x, ticket_cut_t cut, uint8_t ink) {
    const int top = TICKET_TOP + cut.top, bottom = TICKET_BOTTOM - cut.bottom;
    const int upper_end = TICKET_STUB_Y - cut.side, lower_start = TICKET_STUB_Y + cut.side;
    ui_fill_rect_fast((EpdRect){TICKET_LEFT + x, top, 1, upper_end - top}, ink, fb);
    ui_fill_rect_fast((EpdRect){TICKET_LEFT + x, lower_start, 1, bottom - lower_start}, ink, fb);
}

static void ticket_paper(uint8_t *fb, ticket_paper_work_t *work, bool reader_shadow) {
    ticket_cut_t *cuts = work->cuts;
    uint16_t *wide = work->wide, *near = work->near;
    const int shadow_radius = reader_shadow ? 34 : TICKET_SHADOW_RADIUS;
    const int shadow_y = reader_shadow ? 4 : TICKET_SHADOW_Y;
    const int contact_radius = reader_shadow ? 16 : TICKET_CONTACT_RADIUS;
    const int contact_x = reader_shadow ? 0 : TICKET_CONTACT_X;
    const int contact_y = reader_shadow ? 7 : TICKET_CONTACT_Y;
    const unsigned shadow_strength = reader_shadow ? 115 : 72;
    const unsigned contact_strength = reader_shadow ? 156 : 73;
    ticket_shape(cuts);
    for (int y = TICKET_TOP + shadow_y - shadow_radius;
             y < TICKET_BOTTOM + shadow_y + shadow_radius; ++y) {
        shadow_row(wide, cuts, y - shadow_y, shadow_radius);
        shadow_row(near, cuts, y - contact_y, contact_radius);
        for (int x = -shadow_radius; x < TICKET_WIDTH + shadow_radius; ++x) {
            if (x >= 0 && x < TICKET_WIDTH &&
                y >= TICKET_TOP + cuts[x].top && y < TICKET_BOTTOM - cuts[x].bottom &&
                (y < TICKET_STUB_Y - cuts[x].side || y >= TICKET_STUB_Y + cuts[x].side)) continue;
            const unsigned ambient = shadow_alpha(wide, x, shadow_radius, shadow_strength);
            const unsigned contact = shadow_alpha(near, x - contact_x, contact_radius, contact_strength);
            if (!ambient && !contact) continue;
            const int px = TICKET_LEFT + x;
            const unsigned bg = ui_read_pixel(fb, px, y) * 17u;
            const unsigned gray = (bg * (255u - ambient) * (255u - contact) + 32512u) / 65025u;
            epd_draw_pixel(px, y, ui_image_dither_gray(gray, px, y), fb);
        }
    }
    for (int x = 0; x < TICKET_WIDTH; ++x) {
        ticket_paper_column(fb, x, cuts[x], TICKET_STROKE_GRAY);
        if (x < TICKET_STROKE_WIDTH || x >= TICKET_WIDTH - TICKET_STROKE_WIDTH) continue;
        // Inset the paper fill from the silhouette, including the teeth and side notches.
        ticket_cut_t inside = {0};
        for (int dx = -TICKET_STROKE_WIDTH; dx <= TICKET_STROKE_WIDTH; ++dx) {
            const ticket_cut_t neighbor = cuts[x + dx];
            const int inset = TICKET_STROKE_WIDTH - abs(dx);
            if (inside.top < neighbor.top + inset) inside.top = neighbor.top + inset;
            if (inside.bottom < neighbor.bottom + inset) inside.bottom = neighbor.bottom + inset;
            if (neighbor.side && inside.side < neighbor.side + inset) inside.side = neighbor.side + inset;
        }
        ticket_paper_column(fb, x, inside, UI_MAIN_MODULE_GRAY);
    }
}

static void ticket_text(uint8_t *fb, int x, int y, int px, int min_px, int width,
                        const char *text, enum EpdFontFlags align) {
    if (!text[0]) return;
    char shown[256];
    snprintf(shown, sizeof(shown), "%s", text);
    px = ui_text_title_fit(NULL, px, width, text);
    while (px > min_px && ui_text_title_width_px(px, shown, text) > width) --px;
    if (ui_text_title_width_px(px, shown, text) > width) {
        const int dots = ui_text_title_width_px(px, "...", text);
        px = ui_text_title_fit(shown, px, width - dots, text);
        const size_t used = strlen(shown);
        snprintf(shown + used, sizeof(shown) - used, "...");
    }
    ui_text_title_vc(fb, x, y, px, shown, text, align);
}

static EpdRect ticket_cover_rect(void) {
    const int height = 482;
    const int width = height * BOOK_COVER_W / BOOK_COVER_H;
    return (EpdRect){(UI_LOCK_WIDTH - width) / 2, 159, width, height};
}

static void ticket_cover(uint8_t *fb, const uint8_t *gray, unsigned width, unsigned height) {
    if (!gray) return;
    const EpdRect cover = ticket_cover_rect();
    const book_crop_t crop = book_cover_crop(width, height, cover.width, cover.height);
    for (int y = 0; y < cover.height; ++y) {
        const unsigned sy = crop.y + y * crop.height / cover.height;
        for (int x = 0; x < cover.width; ++x) {
            const unsigned sx = crop.x + x * crop.width / cover.width;
            epd_draw_pixel(cover.x + x, cover.y + y,
                           ui_contrast_gray(gray[sy * width + sx]), fb);
        }
    }
}

enum { QUOTE_LINES = 4, QUOTE_PX = 30, QUOTE_STEP = 42 };
typedef struct {
    char quoted[BOOK_EXCERPT_CAP + 8];
    char lines[QUOTE_LINES][BOOK_EXCERPT_CAP + 8];
} ticket_quote_work_t;

static void ticket_stub(uint8_t *fb, const char *excerpt, ticket_quote_work_t *work) {
    for (int x = TICKET_CONTENT_LEFT; x + 6 <= TICKET_CONTENT_RIGHT; x += 13)
        ui_fill_rect_fast((EpdRect){x, TICKET_STUB_Y, 6, 2}, 0xc0, fb);
    if (!excerpt[0]) return;

    char *quoted = work->quoted;
    snprintf(quoted, sizeof(work->quoted), "“%s”", excerpt);
    int count = 0;
    int px = QUOTE_PX;
    const char *rest = quoted;
    while (*rest && count < QUOTE_LINES) {
        char *line = work->lines[count];
        snprintf(line, sizeof(work->lines[count]), "%.*s",
                 (int)sizeof(work->lines[count]) - 1, rest);
        px = ui_text_title_fit(line, QUOTE_PX, TICKET_CONTENT_WIDTH - 10, quoted);
        if (!line[0]) break;
        size_t consumed = strlen(line);
        if ((unsigned char)rest[consumed] > ' ' && (unsigned char)rest[consumed] < 0x80 &&
            (unsigned char)line[consumed - 1] > ' ' && (unsigned char)line[consumed - 1] < 0x80) {
            char *space = strrchr(line, ' ');
            if (space && space - line >= (ptrdiff_t)consumed / 2) {
                consumed = space - line;
                *space = 0;
            }
        }
        rest += consumed;
        while (*rest == ' ') ++rest;
        ++count;
    }
    const int center_y = (TICKET_STUB_Y + TICKET_BOTTOM - 18) / 2;
    const int start_y = center_y - (count - 1) * QUOTE_STEP / 2;
    for (int i = 0; i < count; ++i)
        ui_text_title_vc(fb, UI_LOCK_WIDTH / 2, start_y + i * QUOTE_STEP, px,
                         work->lines[i], quoted, EPD_DRAW_ALIGN_CENTER);
}

// The backdrop, paper and text are drawn in sequence. Share one transient PSRAM
// allocation so previews and sleep entry leave room on the main task stack.
typedef union {
    uint8_t blurred[BACKDROP_HEIGHT][BACKDROP_WIDTH];
    ticket_paper_work_t paper;
    ticket_quote_work_t quote;
} ticket_draw_work_t;

typedef struct {
    const char *title, *author, *chapter, *percent, *elapsed, *excerpt;
    unsigned read;
} ticket_details_t;

static void ticket_details_draw(uint8_t *fb, const ticket_details_t *details, ticket_quote_work_t *work) {
    ui_fill_rect_fast((EpdRect){TICKET_CONTENT_LEFT, 666, TICKET_CONTENT_WIDTH, 2}, 0xc0, fb);
    enum { TITLE_Y = 710, AUTHOR_Y = 752, TODAY_PX = 22, TODAY_MAX_WIDTH = 252, COLUMN_GAP = 18 };
    const char *today = "今日阅读";
    const int today_width = ui_text_title_width_px(TODAY_PX, today, today);
    const int elapsed_width = ui_text_title_width_px(TODAY_PX, details->elapsed, details->elapsed);
    const int elapsed_reserved = elapsed_width < TODAY_MAX_WIDTH ? elapsed_width : TODAY_MAX_WIDTH;
    ticket_text(fb, TICKET_CONTENT_LEFT, TITLE_Y, 36, 24, TICKET_CONTENT_WIDTH - today_width - COLUMN_GAP,
                details->title, EPD_DRAW_ALIGN_LEFT);
    ticket_text(fb, TICKET_CONTENT_RIGHT, TITLE_Y, TODAY_PX, 18, TODAY_MAX_WIDTH, today, EPD_DRAW_ALIGN_RIGHT);
    ticket_text(fb, TICKET_CONTENT_LEFT, AUTHOR_Y, 25, 18, TICKET_CONTENT_WIDTH - elapsed_reserved - COLUMN_GAP,
                details->author, EPD_DRAW_ALIGN_LEFT);
    ticket_text(fb, TICKET_CONTENT_RIGHT, AUTHOR_Y, TODAY_PX, 18, TODAY_MAX_WIDTH,
                details->elapsed, EPD_DRAW_ALIGN_RIGHT);
    ticket_text(fb, TICKET_CONTENT_LEFT, 817, 26, 20, TICKET_CONTENT_WIDTH - 114,
                details->chapter, EPD_DRAW_ALIGN_LEFT);
    ticket_text(fb, TICKET_CONTENT_RIGHT, 817, 30, 24, 96, details->percent, EPD_DRAW_ALIGN_RIGHT);

    const EpdRect bar = {TICKET_CONTENT_LEFT, 851, TICKET_CONTENT_WIDTH, 12};
    ui_fill_round_rect(fb, bar, bar.height / 2, 0xc0);
    EpdRect filled = bar;
    filled.width = (bar.width * details->read + 50) / 100;
    if (filled.width < filled.height) {
        filled.y += (filled.height - filled.width) / 2;
        filled.height = filled.width;
    }
    if (filled.width) ui_fill_round_rect(fb, filled, filled.height / 2, UI_GRAY_BLACK);
    ticket_stub(fb, details->excerpt, work);
}

typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    uint32_t size, opened;
} ticket_book_t;

static bool ticket_book_size(const char *path, uint32_t *size) {
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        (uint64_t)st.st_size > UINT32_MAX) return false;
    *size = st.st_size;
    return true;
}

static bool ticket_collect_recent(const char *path, const book_progress_t *progress, void *context) {
    ticket_book_t *book = context;
    if (book->path[0] && (progress->last_open_s < book->opened ||
        (progress->last_open_s == book->opened && strcmp(path, book->path) >= 0))) return true;
    uint32_t size;
    if (ticket_book_size(path, &size) && progress->file_size == size) {
        snprintf(book->path, sizeof(book->path), "%s", path);
        book->size = size;
        book->opened = progress->last_open_s;
    }
    return true;
}

static bool ticket_select_book(ticket_book_t *book, bool from_reader) {
    bool fullscreen;
    if (from_reader && app_book_resume_context(book->path, sizeof(book->path), &fullscreen) &&
        ticket_book_size(book->path, &book->size)) return true;
    if (book_progress_last_path(book->path, sizeof(book->path)) &&
        ticket_book_size(book->path, &book->size)) return true;
    *book = (ticket_book_t){0};
    (void)book_progress_list(ticket_collect_recent, book);
    return book->path[0] != 0;
}

static void ticket_book_name(const char *path, char title[256], char author[128]) {
    if (!book_name_from_path(path, title, 256, author, 128))
        snprintf(title, 256, "未命名");
    (void)book_weread_cover_metadata(path, title, 256, author, 128);
    char metadata_title[256], metadata_author[128];
    if (book_epub_metadata_cached(path, metadata_title, sizeof(metadata_title),
                                  metadata_author, sizeof(metadata_author)) == ESP_OK) {
        if (metadata_title[0]) snprintf(title, 256, "%s", metadata_title);
        const bool chinese = book_author_clean_display(metadata_author, sizeof(metadata_author));
        if (metadata_author[0] && (chinese || !book_author_clean_display(author, 128)))
            snprintf(author, 128, "%s", metadata_author);
    }
    if (book_title_get(path, metadata_title, sizeof(metadata_title)))
        snprintf(title, 256, "%s", metadata_title);
}

static void ticket_invert_paper(uint8_t *fb) {
    ticket_cut_t cuts[TICKET_WIDTH];
    ticket_shape(cuts);
    for (int x = 0; x < TICKET_WIDTH; ++x) {
        if (x < TICKET_STROKE_WIDTH || x >= TICKET_WIDTH - TICKET_STROKE_WIDTH) continue;
        ticket_cut_t inside = {0};
        for (int dx = -TICKET_STROKE_WIDTH; dx <= TICKET_STROKE_WIDTH; ++dx) {
            const ticket_cut_t neighbor = cuts[x + dx];
            const int inset = TICKET_STROKE_WIDTH - abs(dx);
            if (inside.top < neighbor.top + inset) inside.top = neighbor.top + inset;
            if (inside.bottom < neighbor.bottom + inset) inside.bottom = neighbor.bottom + inset;
            if (neighbor.side && inside.side < neighbor.side + inset) inside.side = neighbor.side + inset;
        }
        const int px = TICKET_LEFT + x;
        const int top = TICKET_TOP + inside.top, bottom = TICKET_BOTTOM - inside.bottom;
        const int upper_end = TICKET_STUB_Y - inside.side, lower_start = TICKET_STUB_Y + inside.side;
        for (int y = top; y < upper_end; ++y) {
            const uint8_t v = ui_read_pixel(fb, px, y);
            epd_draw_pixel(px, y, (uint8_t)((15u - v) << 4), fb);
        }
        for (int y = lower_start; y < bottom; ++y) {
            const uint8_t v = ui_read_pixel(fb, px, y);
            epd_draw_pixel(px, y, (uint8_t)((15u - v) << 4), fb);
        }
    }
}

static bool ticket_draw_book(uint8_t *fb, const ticket_book_t *book, bool reader_background,
                             bool from_reader) {
    const char *path = book->path;
    book_progress_t progress = {0};
    const bool saved = book_progress_load(path, book->size, &progress);
    char chapter[128] = {0};
    const bool progress_valid =
        position_for_ticket(path, book->size, from_reader, saved, &progress, chapter);
    char title[256] = {0}, author[128] = {0};
    ticket_book_name(path, title, author);
    ticket_stats_t stats; stats_load(&stats);
    const uint32_t day = local_day();
    ticket_draw_work_t *work = heap_caps_malloc(sizeof(*work), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!work) return false;
    unsigned cover_width, cover_height;
    uint8_t *gray = cover_load(path, title, author, &cover_width, &cover_height);
    if (!reader_background) cover_background_draw(fb, gray, cover_width, cover_height, work->blurred);
    const bool dark = app_settings_ticket_dark();
    ticket_paper(fb, &work->paper, reader_background);

    const unsigned read = progress_valid ? (progress.pct > 100 ? 100 : progress.pct) : 0;
    char percent[16] = "—", elapsed[64] = "—";
    if (progress_valid) snprintf(percent, sizeof(percent), "%u%%", read);
    if (day) book_ticket_format_time(elapsed, sizeof(elapsed), stats_day(&stats, day).milliseconds);
    char excerpt[BOOK_EXCERPT_CAP] = {0};
    if (progress_valid) {
        const bool live = from_reader && s_position.magic == TICKET_POSITION_MAGIC &&
            s_position.size == book->size && !strcmp(s_position.path, path);
        if (live) {
            progress.file_size = s_position.size;
            progress.chapter = s_position.block;
            progress.byte_off = s_position.offset;
        }
        (void)book_excerpt_load_position(path, &progress, excerpt);
    }

    const ticket_details_t details = {title, author, chapter, percent, elapsed, excerpt, read};
    ticket_details_draw(fb, &details, &work->quote);
    if (dark) ticket_invert_paper(fb);
    if (gray) ticket_cover(fb, gray, cover_width, cover_height);
    else book_auto_cover_draw_placeholder(fb, ticket_cover_rect(), path, title);
    free(gray);
    free(work);
    return true;
}

bool book_ticket_draw(uint8_t *fb, bool reader_background) {
    ticket_book_t book;
    return fb && ticket_select_book(&book, reader_background) &&
        ticket_draw_book(fb, &book, reader_background, reader_background);
}

// 原创测试书《河边记事》第一章，来源见 tools/gen_book_fixtures.py。
// An original fixture page gives the reader preview a consistent backdrop even on an empty device.
void book_ticket_draw_preview_background(uint8_t *fb) {
    static const char *const lines[] = {
        "清晨的河水映着天光，小舟从石桥下面慢慢经过。",
        "我们带上纸笔，沿着岸边的小路记录今天看到的景色。",
        "树叶上的水珠落在石阶上，远处的屋顶升起一缕白烟。",
        "走到书屋门前，大家停下来读了一页书，",
        "又把心里的问题写在纸上。每一次出发都有新的发现，",
        "每一次归来都有值得保存的记忆。",
    };
    const int margin = 32, right = UI_LOCK_WIDTH - margin;
    ui_clear_page(fb);
    ui_text_fixed_ink_vc(fb, margin, 53, 25, "河边记事", EPD_DRAW_ALIGN_LEFT, 0x40);
    ui_text_fixed_ink_vc(fb, right, 53, 21, "第一章 河边清晨", EPD_DRAW_ALIGN_RIGHT, 0x60);
    ui_fill_rect_fast((EpdRect){margin, 76, right - margin, 1}, 0xc0, fb);

    int y = 101;
    for (int paragraph = 0; paragraph < 4; ++paragraph) {
        for (unsigned row = 0; row < sizeof(lines) / sizeof(*lines); ++row) {
            const int x = margin + (row ? 0 : 42);
            const char *line = lines[row];
            int px = 26;
            while (px > 12 && ui_text_fixed_context_width_px(px, line, line) > right - x) --px;
            ui_text_fixed_context_aa_vc(fb, x, y, px, line, line, EPD_DRAW_ALIGN_LEFT,
                                       0x40, UI_GRAY_WHITE);
            y += 43;
        }
        y += 9;
    }
    ui_fill_rect_fast((EpdRect){margin, 1144, right - margin, 1}, 0xc0, fb);
    ui_text_fixed_ink_vc(fb, UI_LOCK_WIDTH / 2, 1173, 21, "1", EPD_DRAW_ALIGN_CENTER, 0x60);
}

bool book_ticket_draw_preview(uint8_t *fb, bool reader_style) {
    if (!fb) return false;
    if (!reader_style) return book_ticket_draw(fb, false);
    book_ticket_draw_preview_background(fb);
    ticket_book_t book;
    if (ticket_select_book(&book, false)) return ticket_draw_book(fb, &book, true, false);
    ticket_draw_work_t *work = heap_caps_malloc(sizeof(*work), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!work) return false;

    const ticket_details_t sample = {
        .title = "河边记事", .author = "Read Pico fixtures", .chapter = "第一章 河边清晨",
        .percent = "0%", .elapsed = "—",
        .excerpt = "清晨的河水映着天光，小舟从石桥下面慢慢经过。",
    };
    ticket_paper(fb, &work->paper, true);
    book_auto_cover_draw_placeholder(fb, ticket_cover_rect(), "河边记事.epub", sample.title);
    ticket_details_draw(fb, &sample, &work->quote);
    free(work);
    return true;
}
