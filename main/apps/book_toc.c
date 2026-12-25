/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：目录只呈现章节导航，和书架列表、旧示例菜单完全分离。
 * English: The directory only navigates chapters and shares no shelf or demo-menu rendering.
 * 用户修复：书名与章名统一使用当前系统字体的标题路径；原生字号、整行字体来源和灰阶抗锯齿保持一致，不放大补充点阵。
 * User fix: book/chapter names share the active system title path with native sizes, stable whole-line font selection and gray antialiasing, without enlarged bitmap supplements.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "book_toc.h"

#include <stdio.h>
#include <string.h>
#include "book_source.h"
#include "book_chapter_label.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"
#if !KIIKO_BOARD_METALIO47
#include "ttf_font.h"
#endif

enum { TOC_LEFT = 36, TOC_RIGHT = 648, TOC_ROW_TOP = 252,
       TOC_ROW_STEP = 108, TOC_ROW_HEIGHT = 94 };
enum { TOC_VOLUME_HIT = -1000 };
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
enum { TOC_PAGE_GRAY = 0xe0, TOC_TILE_GRAY = UI_GRAY_WHITE, TOC_CURRENT_GRAY = 0xc0,
       TOC_VOLUME_OPEN_GRAY = 0xd8, TOC_POPUP_GRAY = UI_GRAY_WHITE, TOC_TARGET_GRAY = 0xe8,
       TOC_JUMP_HEIGHT = 74, TOC_VOLUME_TITLE_PX = 29 };
#else
enum { TOC_TILE_GRAY = UI_GRAY_WHITE, TOC_CURRENT_GRAY = UI_GRAY_WHITE,
       TOC_VOLUME_OPEN_GRAY = UI_GRAY_WHITE, TOC_TARGET_GRAY = UI_GRAY_WHITE,
       TOC_JUMP_HEIGHT = 58, TOC_VOLUME_TITLE_PX = 30 };
#endif
static size_t s_open_volume=SIZE_MAX;
static bool s_volume_picker;
static int s_picker_return_page;

static size_t volume_body_begin(const book_volume_t *v) {
    return v->begin+(!v->include_title && v->title==v->begin);
}
static size_t volume_body_count(size_t group) {
    book_volume_t v;
    return book_navigation_volume(group,&v)?v.end-volume_body_begin(&v):0;
}
static size_t visible_count(size_t chapters) {
    size_t groups=book_navigation_volume_count();
    return groups?groups+(s_volume_picker?0:volume_body_count(s_open_volume)):chapters;
}
// 可见行映射回原目录索引；只存一个展开卷，不复制章节或标题数组。
// Map visible rows to original indices; retain one expanded volume without copying chapter/title lists.
static int visible_target(size_t row,size_t chapters) {
    size_t groups=book_navigation_volume_count();
    if(!groups)return row<chapters?(int)row:-1;
    for(size_t i=0;i<groups;++i) {
        if(!row)return TOC_VOLUME_HIT-(int)i;
        --row;
        if(!s_volume_picker&&i==s_open_volume) {
            book_volume_t v;
            if(!book_navigation_volume(i,&v))return -1;
            size_t begin=volume_body_begin(&v),count=v.end-begin;
            if(row<count)return (int)(begin+row);
            row-=count;
        }
    }
    return -1;
}
int book_toc_open(size_t current) {
    s_volume_picker=false;
    s_open_volume=book_navigation_volume_for(current);
    book_volume_t v;
    if(!book_navigation_volume(s_open_volume,&v))return current==SIZE_MAX?0:(int)(current/BOOK_TOC_ROWS);
    size_t row=s_open_volume;
    if(current>=volume_body_begin(&v))row+=1+current-volume_body_begin(&v);
    return (int)(row/BOOK_TOC_ROWS);
}
bool book_toc_toggle(int target,int *page) {
    if(target>TOC_VOLUME_HIT||!page)return false;
    size_t group=(size_t)(-(target+1000));
    if(group>=book_navigation_volume_count())return false;
    s_open_volume=!s_volume_picker&&s_open_volume==group?SIZE_MAX:group;
    s_volume_picker=false;
    *page=(int)(group/BOOK_TOC_ROWS);
    return true;
}
bool book_toc_picker_close(int *page) {
    if(!page||!s_volume_picker)return false;
    s_volume_picker=false;
    *page=s_picker_return_page;
    return true;
}
bool book_toc_picker_toggle(int *page) {
    size_t groups=book_navigation_volume_count();
    if(!page||!groups)return false;
    if(book_toc_picker_close(page))return true;
    s_picker_return_page=*page;
    s_volume_picker=true;
    *page=s_open_volume<groups?(int)(s_open_volume/BOOK_TOC_ROWS):0;
    return true;
}

int book_toc_pages(size_t chapters) {
    chapters=visible_count(chapters);
    return chapters ? (int)(1 + (chapters - 1) / BOOK_TOC_ROWS) : 1;
}

EpdRect book_toc_row_rect(int row) {
    return (EpdRect){TOC_LEFT, TOC_ROW_TOP + row * TOC_ROW_STEP,
                     TOC_RIGHT - TOC_LEFT, TOC_ROW_HEIGHT};
}

// 把 EPUB/TXT 中的换行、制表符和控制符收敛为一个空格，防止绘制越过本行。
// Collapse line breaks, tabs and controls from EPUB/TXT to one space so glyphs stay in one row.
static void one_line(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    size_t out = 0;
    bool gap = false;
    for (const unsigned char *p = (const unsigned char *)src; *p && out + 1 < cap;) {
        unsigned char c = *p;
        if (c <= 0x20 || c == 0x7f) { gap = out != 0; ++p; continue; }
        if (gap && out + 2 < cap) dst[out++] = ' ';
        gap = false;
        int bytes = c < 0x80 ? 1 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
        if (out + (size_t)bytes >= cap) break;
        for (int i = 0; i < bytes && *p; ++i) dst[out++] = (char)*p++;
    }
    while (out && dst[out - 1] == ' ') --out;
    dst[out] = 0;
}

static void fit_line(char *text, int px, int width) {
    size_t len = strlen(text);
    bool trimmed = false;
    while (len && (ui_text_fixed_width_px(px, text) > width || len > 96)) {
        do { --len; } while (len && ((unsigned char)text[len] & 0xc0) == 0x80);
        text[len] = 0;
        trimmed = true;
    }
    if (trimmed && len > 3) {
        // Cut a little more before adding the ellipsis so its glyph cannot cross the status area.
        // 添加省略号前预留字形宽度，避免跨过右侧当前章节标记。
        while (len && ui_text_fixed_width_px(px, text) + ui_text_fixed_width_px(px, "…") > width) {
            do { --len; } while (len && ((unsigned char)text[len] & 0xc0) == 0x80);
            text[len] = 0;
        }
        if (len + sizeof("…") <= 160) strcat(text, "…");
    }
}

// 用完整标题固定字体来源，截短后也不因缺字判断改变粗细。/ Keep the full title as the font sample so truncation cannot change the face or weight.
static void toc_title(uint8_t *fb, EpdRect box, int preferred_px, const char *text, uint8_t background) {
    char sample[160], shown[160];
#if !KIIKO_BOARD_METALIO47 && defined(KIIKO_UI_LOCALIZATION)
    text = ui_tr(text);
#endif
    one_line(sample, sizeof(sample), text);
    memcpy(shown, sample, strlen(sample) + 1);
    int px = ui_text_effective_px(preferred_px);
    if (px > box.height - 2) px = box.height - 2;
#if !KIIKO_BOARD_METALIO47
    if (ttf_font_ready()) {
        // Keep one face and one pixel size throughout the TOC. Long titles ellipsize at that size.
        if (ttf_text_width_px(px, shown) > box.width) {
            const int available = box.width - ttf_text_width_px(px, "…");
            size_t length = strlen(shown);
            while (length && ttf_text_width_px(px, shown) > available) {
                do { --length; } while (length && ((uint8_t)shown[length] & 0xc0) == 0x80);
                shown[length] = 0;
            }
            if (length + sizeof("…") <= sizeof(shown)) memcpy(shown + length, "…", sizeof("…"));
        }
        int above, below;
        const bool prior = ttf_get_antialias();
        ttf_set_antialias(true);
        ttf_measure_line_px(px, shown, &above, &below);
        ttf_draw_text_px(fb, box.x, box.y + box.height / 2 + (above - below) / 2, px, shown,
                         EPD_DRAW_ALIGN_LEFT, background == UI_GRAY_BLACK ? 15 : 0, background >> 4);
        ttf_set_antialias(prior);
        return;
    }
#endif
#if KIIKO_S31_SINGLE_READER
    // 内建字体下保持目录各行原生有效字号一致，不再因个别行含 ui_hanzi 补充字而降到 24px；超宽按同字号省略。
    if (ui_text_title_width_px(px, shown, sample) > box.width) {
        const int available = box.width - ui_text_title_width_px(px, "…", sample);
        size_t length = strlen(shown);
        while (length && ui_text_title_width_px(px, shown, sample) > (available > 0 ? available : 0)) {
            do { --length; } while (length && ((uint8_t)shown[length] & 0xc0) == 0x80);
            shown[length] = 0;
        }
        if (length + sizeof("…") <= sizeof(shown))
            memcpy(shown + length, "…", sizeof("…"));
    }
#else
    px = ui_text_title_fit(shown, px, box.width, sample);
#endif
    if (background == UI_GRAY_BLACK)
        ui_text_fixed_context_vc(fb, box.x, box.y + box.height / 2, px, shown, sample,
                                 EPD_DRAW_ALIGN_LEFT, true);
    else
        ui_text_title_background_vc(fb, box.x, box.y + box.height / 2, px, shown, sample,
                                    EPD_DRAW_ALIGN_LEFT, background);
}

int book_toc_hit(uint16_t x, uint16_t y, int page, size_t chapters) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    if (x < 100 && y >= 76 && y < 151) return BOOK_TOC_BACK;
    if (y >= 1018 && y < 1086) {
        if (x >= 36 && x < 136) return BOOK_TOC_SKIP_PREV;
        if (x >= 146 && x < 258) return BOOK_TOC_PREV;
        if (x >= 426 && x < 538) return BOOK_TOC_NEXT;
        if (x >= 548 && x < 648) return BOOK_TOC_SKIP_NEXT;
    }
#else
    const int pages = book_toc_pages(chapters);
    const int key = ui_nav_page_key_hit(x, y);
    if (key == UI_KEY_2) return BOOK_TOC_BACK;
    const int next = ui_nav_page_key_step(key, page, pages);
    if (next != page) return next < page ? BOOK_TOC_PREV : BOOK_TOC_NEXT;
    const int target_page = ui_number_pager_hit(ui_number_pager_area(342, 1022), x, y, page, pages);
    if (target_page >= 0 && target_page != page) {
        if (target_page < page) return target_page == page - 1 ? BOOK_TOC_PREV : BOOK_TOC_PREV_TWO;
        return target_page == page + 1 ? BOOK_TOC_NEXT : BOOK_TOC_NEXT_TWO;
    }
#endif
    if (x >= 36 && x < 648 && y >= 1100 && y < 1100 + TOC_JUMP_HEIGHT) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
        if(book_navigation_volume_count()) {
            if(s_volume_picker||x<232)return BOOK_TOC_SELECT_VOLUME;
            if(x<248)return -1;
        }
        return BOOK_TOC_JUMP;
#else
        if (book_navigation_volume_count()) {
            if (s_volume_picker) return BOOK_TOC_SELECT_VOLUME;
            if (x < 192) return BOOK_TOC_SELECT_VOLUME;
            if (x < 204) return -1;
            if (x < 436) return BOOK_TOC_JUMP;
            if (x < 448) return -1;
            return BOOK_TOC_SEARCH;
        }
        if (x < 334) return BOOK_TOC_JUMP;
        if (x < 350) return -1;
        return BOOK_TOC_SEARCH;
#endif
    }
    for (int row = 0; row < BOOK_TOC_ROWS; ++row) {
        size_t index = (size_t)page * BOOK_TOC_ROWS + row;
        int target=visible_target(index,chapters);
        if(target==-1)break;
        if (ui_rect_hit(book_toc_row_rect(row), x, y)) return target;
    }
    return -1;
}

int book_toc_jump_hit(uint16_t x, uint16_t y) {
    if (x >= 75 && x < 330 && y >= 850 && y < 907) return BOOK_TOC_JUMP_CANCEL;
    if (x >= 354 && x < 609 && y >= 850 && y < 907) return BOOK_TOC_JUMP_CONFIRM;
    if (x >= 75 && x < 609 && y >= 600 && y < 711) return BOOK_TOC_JUMP_TRACK;
    return -1;
}

int book_toc_jump_percent(uint16_t x) {
    if (x <= 92) return 0;
    if (x >= 592) return 100;
    return ((int)x - 92) * 100 / 500;
}

int book_toc_page_from_percent(int percent, int pages) {
    if (pages <= 1 || percent <= 0) return 0;
    if (percent >= 100) return pages - 1;
    int page = (percent * pages + 99) / 100 - 1;
    return page < pages ? page : pages - 1;
}

static size_t toc_percent_locate(int percent, size_t chapters,
                                 size_t *ord_out, size_t *total_out, size_t *vol_out) {
    if (ord_out) *ord_out = 0;
    if (total_out) *total_out = 0;
    if (vol_out) *vol_out = SIZE_MAX;
    if (!chapters) return SIZE_MAX;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    size_t volumes = book_navigation_volume_count();
    size_t total = 0;
    if (volumes) {
        for (size_t g = 0; g < volumes; ++g) total += volume_body_count(g);
    }
    if (!volumes || !total) {
        size_t ord = (chapters <= 1 || percent <= 0) ? 0 :
            (percent >= 100) ? chapters - 1 :
            (size_t)(((uint64_t)(unsigned)percent * (chapters - 1) + 50u) / 100u);
        if (ord >= chapters) ord = chapters - 1;
        if (ord_out) *ord_out = ord;
        if (total_out) *total_out = chapters;
        if (vol_out && volumes) *vol_out = book_navigation_volume_for(ord);
        return ord;
    }
    size_t ord = (total <= 1 || percent <= 0) ? 0 :
        (percent >= 100) ? total - 1 :
        (size_t)(((uint64_t)(unsigned)percent * (total - 1) + 50u) / 100u);
    if (ord >= total) ord = total - 1;
    size_t rem = ord;
    for (size_t g = 0; g < volumes; ++g) {
        book_volume_t v;
        if (!book_navigation_volume(g, &v)) continue;
        size_t begin = volume_body_begin(&v);
        size_t count = v.end > begin ? v.end - begin : 0;
        if (rem < count) {
            if (ord_out) *ord_out = ord;
            if (total_out) *total_out = total;
            if (vol_out) *vol_out = g;
            return begin + rem;
        }
        rem -= count;
    }
    if (ord_out) *ord_out = total - 1;
    if (total_out) *total_out = total;
    if (vol_out) *vol_out = book_navigation_volume_for(chapters - 1);
    return chapters - 1;
}

size_t book_toc_target_from_percent(int percent, size_t chapters) {
    return toc_percent_locate(percent, chapters, NULL, NULL, NULL);
}

int book_toc_percent_for_page(int page, size_t chapters) {
    if (!chapters) return 0;
    if (page < 0) page = 0;
    int target = visible_target((size_t)page * BOOK_TOC_ROWS, chapters);
    size_t pos = 0;
    if (target == -1) {
        pos = chapters - 1;
    } else if (target <= TOC_VOLUME_HIT) {
        size_t group = (size_t)(-(target + 1000));
        book_volume_t v;
        if (book_navigation_volume(group, &v)) {
            size_t begin = volume_body_begin(&v);
            pos = begin < v.end ? begin : v.begin;
        }
    } else {
        pos = (size_t)target;
    }
    size_t volumes = book_navigation_volume_count();
    size_t total = 0, ord = 0;
    bool found = false;
    if (volumes) {
        for (size_t g = 0; g < volumes; ++g) {
            book_volume_t v;
            if (!book_navigation_volume(g, &v)) continue;
            size_t begin = volume_body_begin(&v);
            size_t count = v.end > begin ? v.end - begin : 0;
            if (!found && pos >= v.begin && pos < v.end) {
                size_t in_vol = pos > begin ? pos - begin : 0;
                if (count && in_vol >= count) in_vol = count - 1;
                ord = total + in_vol;
                found = true;
            }
            total += count;
        }
    }
    if (!volumes || !total || !found) {
        total = chapters;
        ord = pos < chapters ? pos : chapters - 1;
    }
    if (total <= 1) return 0;
    if (ord >= total) ord = total - 1;
    return (int)(((uint64_t)ord * 100u + (total - 1) / 2u) / (total - 1));
}

bool book_toc_jump_to_percent(size_t chapters, int percent, int *page) {
    size_t pos = book_toc_target_from_percent(percent, chapters);
    if (!page || pos == SIZE_MAX) return false;
    *page = book_toc_open(pos);
    return true;
}

// 旧版 S31 保留双线边框，新版与 Pico 共用填充式卡片。/ Legacy S31 uses double outlines; the current layout shares filled Pico cards.
static void toc_card(uint8_t *fb, EpdRect rect, int radius, uint8_t fill, bool selected) {
    ui_fill_round_rect(fb, rect, radius, fill);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    uint8_t gray = selected ? 0x38 : 0x60;
    ui_draw_round_rect(fb, rect, radius, gray);
    ui_draw_round_rect(fb, (EpdRect){rect.x + 1, rect.y + 1, rect.width - 2, rect.height - 2},
                       radius - 1, gray);
#else
    (void)selected;
#endif
}

static void toc_pill(uint8_t *fb, EpdRect rect, const char *text, int px, bool selected) {
    toc_card(fb, rect, 20, selected ? TOC_CURRENT_GRAY : TOC_TILE_GRAY, selected);
    char label[160];
    one_line(label, sizeof(label), text);
    fit_line(label, px, rect.width - 16);
    ui_text_box(fb,ui_inset_rect(rect,8),px,label,EPD_DRAW_ALIGN_CENTER,selected && TOC_CURRENT_GRAY == UI_GRAY_BLACK);
}

static void volume_chevron(uint8_t *fb,EpdRect r,bool open) {
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    for(int i=0;i<8;++i) {
        int x=r.x+24+i,y=r.y+39+i;
        ui_fill_rect_fast((EpdRect){x,y,2,2},0x30,fb);
        x=r.x+24+(open?15-i:i);y=r.y+39+(open?i:15-i);
        ui_fill_rect_fast((EpdRect){x,y,2,2},0x30,fb);
    }
#else
    ui_draw_icon(fb, r.x + 33, r.y + r.height / 2, 28,
                 open ? UI_ICON_CHEVRON_DOWN : UI_ICON_CHEVRON_RIGHT, UI_GRAY_BLACK);
#endif
}

static int s_jump_body_percent = -1;
static size_t s_jump_body_chapters;

void book_toc_set_body_jump(bool enabled, int current_percent, size_t chapters) {
    if (!enabled) {
        s_jump_body_percent = -1;
        s_jump_body_chapters = 0;
        return;
    }
    if (current_percent < 0) current_percent = 0;
    if (current_percent > 100) current_percent = 100;
    s_jump_body_percent = current_percent;
    s_jump_body_chapters = chapters;
}

void book_toc_render(uint8_t *fb, const char *book_title, size_t chapters,
                     size_t current, int page, const char *message) {
    ui_clear_page(fb);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    const uint8_t page_gray = TOC_PAGE_GRAY;
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, page_gray, fb);
    ui_nav_status(fb);
    ui_nav_back(fb, TOC_LEFT, 79);
#else
    const uint8_t page_gray = ui_main_module_gray();
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, ui_contrast_gray(page_gray), fb);
    ui_nav_status(fb);
#endif
    ui_text_box(fb,(EpdRect){120,79,444,72},34,s_volume_picker?"选择卷":"目录",EPD_DRAW_ALIGN_CENTER,false);

    char title[160];
    one_line(title, sizeof(title), book_title ? book_title : "");
    if (!title[0]) snprintf(title,sizeof(title),"%s","当前书籍");
    toc_title(fb, (EpdRect){TOC_LEFT,160,420,48}, 23, title, page_gray);
    char total[48];
    size_t volumes=book_navigation_volume_count();
    bool epub=book_kind()==BOOK_KIND_EPUB;
    book_volume_t first_volume;
    bool front=book_navigation_volume(0,&first_volume)&&first_volume.number==0;
    if(volumes)snprintf(total,sizeof(total),"%u 卷",(unsigned)(volumes-front));
    else snprintf(total, sizeof(total), "%u 节", (unsigned)chapters);
    ui_text_box(fb,(EpdRect){482,160,166,48},23,total,EPD_DRAW_ALIGN_RIGHT,false);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    ui_fill_rect_fast((EpdRect){TOC_LEFT, 213, TOC_RIGHT - TOC_LEFT, 2}, 0x68, fb);
#endif
    if(volumes) {
        size_t group=book_navigation_volume_for(current);
        char volume[160];
        if(s_volume_picker)
            toc_title(fb,(EpdRect){TOC_LEFT,216,TOC_RIGHT-TOC_LEFT,30},20,"点选卷名，展开该卷目录",page_gray);
        else if(book_navigation_volume_title(group,volume,sizeof(volume))==ESP_OK)
            toc_title(fb,(EpdRect){TOC_LEFT,216,TOC_RIGHT-TOC_LEFT,30},20,volume,page_gray);
    }

    if (message && *message) {
        char info[160];one_line(info,sizeof(info),message);fit_line(info,ui_text_effective_px(23),540);
        ui_text_box(fb,(EpdRect){72,408,540,72},23,info,EPD_DRAW_ALIGN_CENTER,false);
    } else if (!chapters) {
        ui_text_box(fb,(EpdRect){72,408,540,72},25,"这本书没有可用目录",EPD_DRAW_ALIGN_CENTER,false);
    } else {
        for (int row = 0; row < BOOK_TOC_ROWS; ++row) {
            int target=visible_target((size_t)page*BOOK_TOC_ROWS+row,chapters);
            if(target==-1)break;
            EpdRect r = book_toc_row_rect(row);
            if(target<=TOC_VOLUME_HIT) {
                size_t group=(size_t)(-(target+1000));
                uint8_t background = group == s_open_volume ? TOC_VOLUME_OPEN_GRAY : TOC_TILE_GRAY;
                toc_card(fb, r, 20, background, false);
                volume_chevron(fb,r,group==s_open_volume);
                char title[160],count[32];
                if(book_navigation_volume_title(group,title,sizeof(title))!=ESP_OK)
                    snprintf(title,sizeof(title),"第 %u 卷",(unsigned)group+1);
                toc_title(fb,(EpdRect){r.x+54,r.y+9,416,76},TOC_VOLUME_TITLE_PX,title,background);
                snprintf(count,sizeof(count),"%u 节",(unsigned)volume_body_count(group));
                toc_title(fb,(EpdRect){r.x+478,r.y+9,112,76},21,count,background);
                continue;
            }
            size_t index=(size_t)target;
            size_t source_index = book_navigation_chapter(index);
            if (source_index == SIZE_MAX) break;
            bool selected = index == current;
            const uint8_t background = selected ? TOC_CURRENT_GRAY : TOC_TILE_GRAY;
            toc_card(fb, r, 20, background, selected);
            char raw[160] = "", label[160];
            if (book_navigation_title(index, raw, sizeof(raw)) != ESP_OK || !raw[0])
                snprintf(raw, sizeof(raw), "第 %u 节", (unsigned)index + 1);
            char spine_default[32];
            snprintf(spine_default, sizeof(spine_default), "第 %u 节", (unsigned)source_index + 1);
            if (!epub && strcmp(raw, spine_default) == 0)
                snprintf(raw, sizeof(raw), "第 %u 节", (unsigned)index + 1);
            book_volume_t volume;
            if (epub && volumes && book_navigation_volume(s_open_volume,&volume) &&
                volume.include_title && index==volume.title)
                snprintf(raw,sizeof(raw),"卷首");
            one_line(label, sizeof(label), raw);
            if (!label[0]) snprintf(label, sizeof(label), "第 %u 节", (unsigned)index + 1);
            bool show_number=volumes || !epub || !chapter_label_parse(label,true).kind;
            if (show_number) {
                char number[16];
                if (volumes) snprintf(number,sizeof(number),"·");
                else snprintf(number,sizeof(number),"%02u",(unsigned)index+1);
                ui_text_box(fb,(EpdRect){r.x+14,r.y+11,58,72},21,number,EPD_DRAW_ALIGN_LEFT,background == UI_GRAY_BLACK);
            }
            int inset=show_number?79:25;
            toc_title(fb, (EpdRect){r.x+inset,r.y+9,(selected?499:574)-inset,76}, 30, label,
                       background);
            if (selected)
                ui_text_box(fb,(EpdRect){r.x+r.width-93,r.y+11,71,72},24,"当前",EPD_DRAW_ALIGN_RIGHT,background == UI_GRAY_BLACK);
        }
    }
    const int pages = book_toc_pages(chapters);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    toc_pill(fb, (EpdRect){36, 1018, 100, 68}, "« 10页", 24, false);
    toc_pill(fb, (EpdRect){146, 1018, 112, 68}, "‹ 上页", 26, false);
    char position[32]; snprintf(position, sizeof(position), "%02d / %02d", page + 1, pages);
    toc_pill(fb, (EpdRect){268, 1018, 148, 68}, position, 25, true);
    toc_pill(fb, (EpdRect){426, 1018, 112, 68}, "下页 ›", 26, false);
    toc_pill(fb, (EpdRect){548, 1018, 100, 68}, "10页 »", 24, false);
#else
    ui_number_pager_draw_with_fill(fb, ui_number_pager_area(342, 1022), page, pages, UI_GRAY_WHITE);
    ui_nav_draw_page_keys(fb, page, pages);
#endif
    EpdRect jump = {36, 1100, 612, TOC_JUMP_HEIGHT};
    const int shown_percent = s_jump_body_percent >= 0 ? s_jump_body_percent : book_toc_percent_for_page(page, chapters);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    if(volumes) {
        if(s_volume_picker) {
            toc_pill(fb,jump,"返回章节",28,false);
            return;
        }
        toc_pill(fb,(EpdRect){36,1100,196,TOC_JUMP_HEIGHT},"选择卷",28,false);
        jump=(EpdRect){248,1100,400,TOC_JUMP_HEIGHT};
        toc_card(fb, jump, 21, TOC_TILE_GRAY, false);
        toc_title(fb,(EpdRect){266,1100+(TOC_JUMP_HEIGHT-56)/2,246,56},28,"百分比跳转",TOC_TILE_GRAY);
        char percent[24];snprintf(percent,sizeof(percent),"%d%% ›",shown_percent);
        toc_title(fb,(EpdRect){526,1100+(TOC_JUMP_HEIGHT-56)/2,104,56},24,percent,TOC_TILE_GRAY);
        return;
    }
    toc_card(fb, jump, 21, TOC_TILE_GRAY, false);
    ui_text_box(fb,(EpdRect){58,1100+(TOC_JUMP_HEIGHT-56)/2,388,56},28,"按百分比跳转",EPD_DRAW_ALIGN_LEFT,false);
    char percent[24];
    snprintf(percent, sizeof(percent), "%d%%  ›", shown_percent);
    ui_text_box(fb,(EpdRect){468,1100+(TOC_JUMP_HEIGHT-56)/2,158,56},28,percent,EPD_DRAW_ALIGN_RIGHT,false);
#else
    if (volumes) {
        if (s_volume_picker) {
            toc_pill(fb, jump, "返回章节", 28, false);
            return;
        }
        toc_pill(fb, (EpdRect){36, 1100, 156, TOC_JUMP_HEIGHT}, "选择卷", 26, false);
        EpdRect pct_btn = {204, 1100, 232, TOC_JUMP_HEIGHT};
        toc_card(fb, pct_btn, 21, TOC_TILE_GRAY, false);
        ui_text_box(fb, (EpdRect){220, 1100 + (TOC_JUMP_HEIGHT - 48) / 2, 112, 48}, 25, "百分比", EPD_DRAW_ALIGN_LEFT, false);
        char percent[24];
        snprintf(percent, sizeof(percent), "%d%% ›", shown_percent);
        ui_text_box(fb, (EpdRect){334, 1100 + (TOC_JUMP_HEIGHT - 48) / 2, 86, 48}, 23, percent, EPD_DRAW_ALIGN_RIGHT, false);
        EpdRect search_btn = {448, 1100, 200, TOC_JUMP_HEIGHT};
        toc_card(fb, search_btn, 21, TOC_TILE_GRAY, false);
        ui_draw_icon(fb, 448 + 60, 1100 + TOC_JUMP_HEIGHT / 2, 28, UI_ICON_SEARCH, UI_GRAY_BLACK);
        ui_text_box(fb, (EpdRect){448 + 82, 1100 + (TOC_JUMP_HEIGHT - 48) / 2, 102, 48}, 26, "搜索", EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    EpdRect pct_btn = {36, 1100, 298, TOC_JUMP_HEIGHT};
    toc_card(fb, pct_btn, 21, TOC_TILE_GRAY, false);
    ui_text_box(fb, (EpdRect){54, 1100 + (TOC_JUMP_HEIGHT - 48) / 2, 168, 48}, 26, "百分比跳转", EPD_DRAW_ALIGN_LEFT, false);
    char percent[24];
    snprintf(percent, sizeof(percent), "%d%% ›", shown_percent);
    ui_text_box(fb, (EpdRect){226, 1100 + (TOC_JUMP_HEIGHT - 48) / 2, 92, 48}, 24, percent, EPD_DRAW_ALIGN_RIGHT, false);

    EpdRect search_btn = {350, 1100, 298, TOC_JUMP_HEIGHT};
    toc_card(fb, search_btn, 21, TOC_TILE_GRAY, false);
    ui_draw_icon(fb, 350 + 84, 1100 + TOC_JUMP_HEIGHT / 2, 28, UI_ICON_SEARCH, UI_GRAY_BLACK);
    ui_text_box(fb, (EpdRect){350 + 108, 1100 + (TOC_JUMP_HEIGHT - 48) / 2, 168, 48}, 26, "全书搜索", EPD_DRAW_ALIGN_LEFT, false);
#endif
}

void book_toc_render_jump(uint8_t *fb, size_t chapters, int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    const bool body_jump = s_jump_body_percent >= 0;
    EpdRect card = {44, 356, 596, 572};
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    toc_card(fb, card, 30, TOC_POPUP_GRAY, true);
#else
    toc_card(fb, card, 30, ui_main_module_gray(), true);
#endif
    ui_text_box(fb,(EpdRect){(342)-250,393,500,44},32,body_jump ? "跳到阅读进度" : "跳到目录位置",EPD_DRAW_ALIGN_CENTER,false);
    ui_text_box(fb,(EpdRect){(342)-250,450,500,44},24,body_jump ? "拖动滑块选择进度，点确定跳入正文" : "拖动滑块切换目录页，点确定留在该页",
                  EPD_DRAW_ALIGN_CENTER, false);
    char value[24]; snprintf(value, sizeof(value), "%d%%", percent);
    ui_text_fixed(fb, 342, 515, 55, value,EPD_DRAW_ALIGN_CENTER,false);
    ui_fill_round_rect(fb, (EpdRect){92, 637, 500, 8}, 4, 0x80);
    int width = 500 * percent / 100;
    if (width) ui_fill_round_rect(fb, (EpdRect){92, 637, width, 8}, 4, 0x40);
    int knob = 92 + width;
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    epd_fill_circle(knob, 641, 25, UI_GRAY_WHITE, fb);
    epd_draw_circle(knob, 641, 25, 0x40, fb);
#else
    epd_fill_circle(knob, 641, 25, UI_GRAY_BLACK, fb);
#endif
    static const char *ticks[] = {"0", "25", "50", "75", "100%"};
    for (int i = 0; i < 5; ++i)
        ui_text_box(fb,(EpdRect){(92 + i * 125)-250,678,500,44},24,ticks[i],EPD_DRAW_ALIGN_CENTER,false);
    EpdRect target_card = {75, 740, 534, 84};
    toc_card(fb, target_card, 19, TOC_TARGET_GRAY, false);
    if (body_jump) {
        ui_text_box(fb,(EpdRect){99,747,486,30},23,"目标位置",EPD_DRAW_ALIGN_LEFT,false);
        char summary[160];
        if (percent <= 0) snprintf(summary, sizeof(summary), "全书开头（第 1 页）");
        else if (percent >= 100) snprintf(summary, sizeof(summary), "全书末尾");
        else if (s_jump_body_chapters > 1)
            snprintf(summary, sizeof(summary), "约全书 %d%% 位置（共 %u 段）",
                     percent, (unsigned)s_jump_body_chapters);
        else snprintf(summary, sizeof(summary), "约全书 %d%% 位置（直接定位正文）", percent);
        fit_line(summary, 25, 486);
        ui_text_box(fb,(EpdRect){99,783,486,34},25,summary,EPD_DRAW_ALIGN_LEFT,false);
    } else if (chapters) {
        size_t ord = 0, total = 0, vol_group = SIZE_MAX;
        size_t pos = toc_percent_locate(percent, chapters, &ord, &total, &vol_group);
        char header[160] = "";
        if (vol_group != SIZE_MAX) {
            char vraw[160] = "", vclean[160] = "";
            if (book_navigation_volume_title(vol_group, vraw, sizeof(vraw)) != ESP_OK || !vraw[0])
                snprintf(vraw, sizeof(vraw), "第 %u 卷", (unsigned)vol_group + 1);
            one_line(vclean, sizeof(vclean), vraw);
            snprintf(header, sizeof(header), "第 %u / %u 节 · %s",
                     (unsigned)ord + 1, (unsigned)total, vclean);
        } else {
            int pages = book_toc_pages(chapters);
            int target_page = (int)(ord / BOOK_TOC_ROWS);
            if (target_page >= pages) target_page = pages - 1;
            snprintf(header, sizeof(header), "第 %u / %u 节 · 第 %d / %d 页",
                     (unsigned)ord + 1, (unsigned)total, target_page + 1, pages);
        }
        toc_title(fb, (EpdRect){99, 747, 486, 30}, 22, header, TOC_TARGET_GRAY);

        char raw[160] = "", label[160] = "", summary[192] = "";
        size_t source_index = book_navigation_chapter(pos);
        book_volume_t volume;
        if (book_kind() == BOOK_KIND_EPUB && vol_group != SIZE_MAX &&
            book_navigation_volume(vol_group, &volume) &&
            volume.include_title && pos == volume.title) {
            snprintf(raw, sizeof(raw), "卷首");
        } else if (book_navigation_title(pos, raw, sizeof(raw)) != ESP_OK || !raw[0])
            snprintf(raw, sizeof(raw), "第 %u 节", (unsigned)ord + 1);
        else if (book_kind() != BOOK_KIND_EPUB && source_index != SIZE_MAX) {
            char spine_default[32];
            snprintf(spine_default, sizeof(spine_default), "第 %u 节", (unsigned)source_index + 1);
            if (strcmp(raw, spine_default) == 0)
                snprintf(raw, sizeof(raw), "第 %u 节", (unsigned)ord + 1);
        }
        one_line(label, sizeof(label), raw);
        if (!label[0]) snprintf(label, sizeof(label), "第 %u 节", (unsigned)ord + 1);
        if (chapter_label_parse(label, true).kind)
            snprintf(summary, sizeof(summary), "%s", label);
        else
            snprintf(summary, sizeof(summary), "%02u %s", (unsigned)ord + 1, label);
        toc_title(fb, (EpdRect){99, 783, 486, 34}, 25, summary, TOC_TARGET_GRAY);
    } else {
        ui_text_box(fb,(EpdRect){99,747,486,30},23,"目标位置",EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){99,783,486,34},25,"这本书没有可用目录",EPD_DRAW_ALIGN_LEFT,false);
    }
    toc_pill(fb, (EpdRect){75, 850, 255, 57}, "返回", 26, false);
    ui_fill_round_rect(fb, (EpdRect){354, 850, 255, 57}, 20, 0x40);
    ui_text_box(fb,(EpdRect){362,858,239,41},26,"确定",EPD_DRAW_ALIGN_CENTER,true);
#if KIIKO_S31_SINGLE_READER
    ui_nav_draw_page_keys(fb, percent, 101);
#endif
}

static EpdRect search_row_rect(int row) {
    return (EpdRect){TOC_LEFT, 220 + row * 156, TOC_RIGHT - TOC_LEFT, 144};
}

static int search_measure_px(int px, const char *text) {
#if !KIIKO_BOARD_METALIO47
    if (ttf_font_ready()) return ttf_text_width_px(px, text);
#endif
    return ui_text_fixed_width_px(px, text);
}

static void search_draw_segment(uint8_t *fb, int x, int cy, int px, const char *text, bool highlight) {
    if (!text || !*text) return;
#if !KIIKO_BOARD_METALIO47
    if (ttf_font_ready()) {
        int above = 0, below = 0;
        const bool prior = ttf_get_antialias();
        ttf_set_antialias(true);
        ttf_measure_line_px(px, text, &above, &below);
        ttf_draw_text_px(fb, x, cy + (above - below) / 2, px, text,
                         EPD_DRAW_ALIGN_LEFT, highlight ? 15 : 0, highlight ? 2 : 15);
        ttf_set_antialias(prior);
        return;
    }
#endif
    ui_text_fixed_vc(fb, x, cy, px, text, EPD_DRAW_ALIGN_LEFT, highlight);
}

static size_t search_fit_prefix(const char *s, size_t max_bytes, int px, int max_w) {
    char buf[BOOK_SEARCH_SNIPPET_CAP + 4];
    size_t pos = 0;
    while (pos < max_bytes && s[pos]) {
        uint8_t c = (uint8_t)s[pos];
        size_t n = c < 0x80u ? 1u : ((c & 0xe0u) == 0xc0u ? 2u : ((c & 0xf0u) == 0xe0u ? 3u : 4u));
        if (pos + n > max_bytes) break;
        if (pos + n >= sizeof(buf)) break;
        memcpy(buf, s, pos + n);
        buf[pos + n] = 0;
        if (search_measure_px(px, buf) > max_w) {
            if (!pos) pos = n;
            break;
        }
        pos += n;
    }
    return pos;
}

static void search_draw_snippet_line(uint8_t *fb, int x, int cy, int px, int max_w,
                                     const char *text, size_t line_start, size_t line_len,
                                     size_t match_start, size_t match_end, bool add_ellipsis) {
    char seg[BOOK_SEARCH_SNIPPET_CAP + 8];
    const int pill_pad = 4;
    size_t line_end = line_start + line_len;
    size_t hl_s = match_start > line_start ? match_start : line_start;
    size_t hl_e = match_end < line_end ? match_end : line_end;
    int cur_x = x;

    if (hl_s < hl_e) {
        if (hl_s > line_start) {
            size_t n = hl_s - line_start;
            if (n >= sizeof(seg)) n = sizeof(seg) - 1;
            memcpy(seg, text + line_start, n);
            seg[n] = 0;
            search_draw_segment(fb, cur_x, cy, px, seg, false);
            cur_x += search_measure_px(px, seg);
        }
        size_t hn = hl_e - hl_s;
        if (hn >= sizeof(seg)) hn = sizeof(seg) - 1;
        memcpy(seg, text + hl_s, hn);
        seg[hn] = 0;
        int hw = search_measure_px(px, seg);
        EpdRect pill = {cur_x, cy - px / 2 - 3, hw + pill_pad * 2, px + 6};
        if (pill.x + pill.width > x + max_w) pill.width = x + max_w - pill.x;
        if (pill.width > 0) {
            ui_fill_round_rect(fb, pill, 6, KIIKO_BOARD_METALIO47 ? UI_GRAY_BLACK : 0x20);
            search_draw_segment(fb, cur_x + pill_pad, cy, px, seg, true);
            cur_x += pill.width + 2;
        }
        if (hl_e < line_end || add_ellipsis) {
            size_t tn = line_end > hl_e ? line_end - hl_e : 0;
            if (tn + 4 >= sizeof(seg)) tn = sizeof(seg) - 5;
            memcpy(seg, text + hl_e, tn);
            seg[tn] = 0;
            if (add_ellipsis) strcat(seg, "…");
            while (tn && cur_x + search_measure_px(px, seg) > x + max_w) {
                do { --tn; } while (tn && ((uint8_t)seg[tn] & 0xc0u) == 0x80u);
                seg[tn] = 0;
                if (add_ellipsis) strcat(seg, "…");
            }
            if (seg[0] && cur_x < x + max_w) search_draw_segment(fb, cur_x, cy, px, seg, false);
        }
        return;
    }

    size_t n = line_len;
    if (n + 4 >= sizeof(seg)) n = sizeof(seg) - 5;
    memcpy(seg, text + line_start, n);
    seg[n] = 0;
    if (add_ellipsis) strcat(seg, "…");
    while (n && search_measure_px(px, seg) > max_w) {
        do { --n; } while (n && ((uint8_t)seg[n] & 0xc0u) == 0x80u);
        seg[n] = 0;
        if (add_ellipsis) strcat(seg, "…");
    }
    search_draw_segment(fb, cur_x, cy, px, seg, false);
}

int book_toc_search_hit(uint16_t x, uint16_t y, int page, const book_search_t *search) {
    if (!search) return -1;
    if (x < 120 && y >= 64 && y < 156) return BOOK_TOC_SEARCH_BACK;
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    const int pages = search->running ? 1 : book_search_pages(search, BOOK_TOC_SEARCH_ROWS);
    const int key = ui_nav_page_key_hit(x, y);
    if (key == UI_KEY_2) return BOOK_TOC_SEARCH_BACK;
    if (!search->running && search->count) {
        const int next = ui_nav_page_key_step(key, page, pages);
        if (next != page) return next < page ? BOOK_TOC_SEARCH_PREV : BOOK_TOC_SEARCH_NEXT;
    }
#endif
    if (search->running) {
        if (ui_rect_hit((EpdRect){132, 624, 420, 64}, x, y)) return BOOK_TOC_SEARCH_STOP;
        return -1;
    }
    if (ui_rect_hit((EpdRect){536, 82, 112, 62}, x, y)) return BOOK_TOC_SEARCH_REINPUT;
    if (!search->count) {
        if (ui_rect_hit((EpdRect){76, 616, 250, 64}, x, y)) return BOOK_TOC_SEARCH_BACK;
        if (ui_rect_hit((EpdRect){358, 616, 250, 64}, x, y)) return BOOK_TOC_SEARCH_REINPUT;
        return -1;
    }
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    const int target_page = ui_number_pager_hit(ui_number_pager_area(342, 1022), x, y, page, pages);
    if (target_page >= 0 && target_page != page) {
        if (target_page < page) return target_page == page - 1 ? BOOK_TOC_SEARCH_PREV : BOOK_TOC_SEARCH_PREV_TWO;
        return target_page == page + 1 ? BOOK_TOC_SEARCH_NEXT : BOOK_TOC_SEARCH_NEXT_TWO;
    }
#endif
    if (y >= 1100 && y < 1100 + TOC_JUMP_HEIGHT) {
        if (x >= 36 && x < 334) return BOOK_TOC_SEARCH_BACK;
        if (x >= 350 && x < 648) return BOOK_TOC_SEARCH_REINPUT;
        return -1;
    }
    for (int row = 0; row < BOOK_TOC_SEARCH_ROWS; ++row) {
        size_t idx = (size_t)page * BOOK_TOC_SEARCH_ROWS + (size_t)row;
        if (idx >= search->count) break;
        if (ui_rect_hit(search_row_rect(row), x, y)) return (int)idx;
    }
    return -1;
}

void book_toc_render_search(uint8_t *fb, const book_search_t *search, int page) {
    ui_clear_page(fb);
#if KIIKO_BOARD_METALIO47 && !KIIKO_S31_SINGLE_READER
    const uint8_t page_gray = TOC_PAGE_GRAY;
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, page_gray, fb);
#else
    const uint8_t page_gray = ui_main_module_gray();
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, ui_contrast_gray(page_gray), fb);
#endif
    ui_nav_status(fb);
    ui_nav_back(fb, TOC_LEFT, 79);
    const bool running = search && search->running;
    ui_text_box(fb, (EpdRect){120, 79, 444, 72}, 34, running ? "全书搜索" : "搜索结果", EPD_DRAW_ALIGN_CENTER, false);

    if (!running) {
        toc_pill(fb, (EpdRect){544, 88, 104, 52}, "重搜", 24, false);
    }

    if (running) {
        EpdRect card = {36, 360, 612, 376};
        toc_card(fb, card, 24, TOC_TILE_GRAY, false);
        char heading[160];
        snprintf(heading, sizeof(heading), "正在搜索「%s」", search->query);
        toc_title(fb, (EpdRect){64, 404, 556, 44}, 27, heading, TOC_TILE_GRAY);

        char progress[96];
        int pct = book_search_progress_percent(search);
        if (search->total_chapters > 1) {
            snprintf(progress, sizeof(progress), "已扫描 %u / %u 章 · 找到 %u 处匹配",
                     (unsigned)search->scanned_chapters, (unsigned)search->total_chapters,
                     (unsigned)search->count);
        } else {
            snprintf(progress, sizeof(progress), "已扫描 %d%% · 找到 %u 处匹配",
                     pct, (unsigned)search->count);
        }
        ui_text_box(fb, (EpdRect){64, 466, 556, 36}, 22, progress, EPD_DRAW_ALIGN_CENTER, false);

        EpdRect track = {84, 526, 516, 14};
        ui_fill_round_rect(fb, track, 7, 0xd0);
        int fill_w = 516 * pct / 100;
        if (fill_w > 0) ui_fill_round_rect(fb, (EpdRect){84, 526, fill_w, 14}, 7, 0x30);

        ui_text_box(fb, (EpdRect){64, 562, 556, 34}, 19, "流式检索中，随时可停止查看已命中项", EPD_DRAW_ALIGN_CENTER, false);

        EpdRect stop_btn = {132, 624, 420, 64};
        ui_fill_round_rect(fb, stop_btn, 20, 0x40);
        char stop_label[64];
        if (search->count) snprintf(stop_label, sizeof(stop_label), "停止并查看已找到的 %u 处", (unsigned)search->count);
        else snprintf(stop_label, sizeof(stop_label), "停止搜索");
        ui_text_box(fb, ui_inset_rect(stop_btn, 8), 23, stop_label, EPD_DRAW_ALIGN_CENTER, true);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
        ui_nav_draw_page_keys(fb, 0, 1);
#endif
        return;
    }

    if (!search || !search->count) {
        EpdRect card = {36, 348, 612, 384};
        toc_card(fb, card, 24, TOC_TILE_GRAY, false);
        ui_draw_icon(fb, 342, 420, 28, UI_ICON_SEARCH, UI_GRAY_BLACK);
        char heading[160];
        snprintf(heading, sizeof(heading), "未找到「%s」", search ? search->query : "");
        toc_title(fb, (EpdRect){64, 464, 556, 44}, 27, heading, TOC_TILE_GRAY);
        char note[128];
        if (search && search->error == ESP_ERR_NO_MEM) {
            snprintf(note, sizeof(note), "内存不足，请稍后重试或缩短关键词");
        } else {
            snprintf(note, sizeof(note), "全书 %u 章中未匹配到该关键词，可更换关键词重试",
                     search ? (unsigned)search->total_chapters : 0u);
        }
        ui_text_box(fb, (EpdRect){64, 526, 556, 44}, 21, note, EPD_DRAW_ALIGN_CENTER, false);
        toc_pill(fb, (EpdRect){76, 616, 250, 64}, "返回目录", 25, false);
        ui_fill_round_rect(fb, (EpdRect){358, 616, 250, 64}, 20, 0x40);
        ui_text_box(fb, (EpdRect){366, 624, 234, 48}, 25, "重新输入", EPD_DRAW_ALIGN_CENTER, true);
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
        ui_nav_draw_page_keys(fb, 0, 1);
#endif
        return;
    }

    char summary[160];
    const char *suffix = search->truncated ? "（已达上限）" : (search->stopped ? "（已停止）" : "");
    snprintf(summary, sizeof(summary), "「%s」· 共 %u 处%s", search->query, (unsigned)search->count, suffix);
    toc_title(fb, (EpdRect){TOC_LEFT, 162, 468, 42}, 22, summary, page_gray);
    ui_text_box(fb, (EpdRect){508, 162, 140, 42}, 20, "点选预览", EPD_DRAW_ALIGN_RIGHT, false);

    const int pages = book_search_pages(search, BOOK_TOC_SEARCH_ROWS);
    if (page < 0) page = 0;
    if (page >= pages) page = pages - 1;

    for (int row = 0; row < BOOK_TOC_SEARCH_ROWS; ++row) {
        size_t idx = (size_t)page * BOOK_TOC_SEARCH_ROWS + (size_t)row;
        const book_search_hit_t *hit = book_search_hit(search, idx);
        if (!hit) break;
        EpdRect r = search_row_rect(row);
        toc_card(fb, r, 20, TOC_TILE_GRAY, false);
        toc_title(fb, (EpdRect){r.x + 20, r.y + 12, 408, 38}, 24, hit->title, TOC_TILE_GRAY);

        char meta[48];
        if (hit->chapter_occ == 0) snprintf(meta, sizeof(meta), "章节标题 · %u%%", (unsigned)hit->percent);
        else snprintf(meta, sizeof(meta), "第 %u 处 · %u%%", (unsigned)hit->chapter_occ, (unsigned)hit->percent);
        ui_text_box(fb, (EpdRect){r.x + 432, r.y + 12, 160, 38}, 19, meta, EPD_DRAW_ALIGN_RIGHT, false);

        const int sn_px = 21;
        const int sn_w = r.width - 40;
        const size_t sn_len = strlen(hit->snippet);
        const size_t ms = hit->match_start;
        const size_t me = ms + hit->match_len <= sn_len ? ms + hit->match_len : sn_len;
        const int max_l1_w = sn_w - 10;
        size_t l1 = search_fit_prefix(hit->snippet, sn_len, sn_px, max_l1_w);
        search_draw_snippet_line(fb, r.x + 20, r.y + 72, sn_px, sn_w, hit->snippet, 0, l1, ms, me, false);
        if (l1 < sn_len) {
            size_t l2_start = l1;
            while (l2_start < sn_len && hit->snippet[l2_start] == ' ') ++l2_start;
            if (l2_start < sn_len) {
                size_t l2 = search_fit_prefix(hit->snippet + l2_start, sn_len - l2_start, sn_px, max_l1_w);
                bool more = l2_start + l2 < sn_len;
                search_draw_snippet_line(fb, r.x + 20, r.y + 110, sn_px, sn_w,
                                         hit->snippet, l2_start, l2, ms, me, more);
            }
        }
    }

#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    ui_number_pager_draw_with_fill(fb, ui_number_pager_area(342, 1022), page, pages, UI_GRAY_WHITE);
    ui_nav_draw_page_keys(fb, page, pages);
#endif
    toc_pill(fb, (EpdRect){36, 1100, 298, TOC_JUMP_HEIGHT}, "返回目录", 26, false);
    toc_pill(fb, (EpdRect){350, 1100, 298, TOC_JUMP_HEIGHT}, "更换关键词", 26, false);
}
