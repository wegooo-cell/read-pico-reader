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
        if(book_navigation_volume_count()) {
            if(s_volume_picker||x<232)return BOOK_TOC_SELECT_VOLUME;
            if(x<248)return -1;
        }
        return BOOK_TOC_JUMP;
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
    if(volumes) {
        if(s_volume_picker) {
            toc_pill(fb,jump,"返回章节",28,false);
            return;
        }
        toc_pill(fb,(EpdRect){36,1100,196,TOC_JUMP_HEIGHT},"选择卷",28,false);
        jump=(EpdRect){248,1100,400,TOC_JUMP_HEIGHT};
        toc_card(fb, jump, 21, TOC_TILE_GRAY, false);
        toc_title(fb,(EpdRect){266,1100+(TOC_JUMP_HEIGHT-56)/2,246,56},28,"百分比跳转",TOC_TILE_GRAY);
        char percent[24];snprintf(percent,sizeof(percent),"%d%% ›",(page+1)*100/pages);
        toc_title(fb,(EpdRect){526,1100+(TOC_JUMP_HEIGHT-56)/2,104,56},24,percent,TOC_TILE_GRAY);
        return;
    }
    toc_card(fb, jump, 21, TOC_TILE_GRAY, false);
    ui_text_box(fb,(EpdRect){58,1100+(TOC_JUMP_HEIGHT-56)/2,388,56},28,"按百分比跳转",EPD_DRAW_ALIGN_LEFT,false);
    char percent[24];
    const int shown_percent = s_jump_body_percent >= 0 ? s_jump_body_percent : (page + 1) * 100 / pages;
    snprintf(percent, sizeof(percent), "%d%%  ›", shown_percent);
    ui_text_box(fb,(EpdRect){468,1100+(TOC_JUMP_HEIGHT-56)/2,158,56},28,percent,EPD_DRAW_ALIGN_RIGHT,false);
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
    ui_text_box(fb,(EpdRect){(342)-250,450,500,44},24,body_jump ? "拖动滑块，按全书进度直接跳入正文" : "选择百分比，先预览目标位置",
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
    ui_text_box(fb,(EpdRect){99,747,486,30},23,"目标位置",EPD_DRAW_ALIGN_LEFT,false);
    int pages = book_toc_pages(chapters);
    int target = book_toc_page_from_percent(percent, pages);
    size_t first = (size_t)target * BOOK_TOC_ROWS + 1;
    size_t last = first + BOOK_TOC_ROWS - 1;
    if (last > visible_count(chapters)) last = visible_count(chapters);
    char summary[160];
    if (body_jump) {
        if (percent <= 0) snprintf(summary, sizeof(summary), "全书开头（第 1 页）");
        else if (percent >= 100) snprintf(summary, sizeof(summary), "全书末尾");
        else if (s_jump_body_chapters > 1)
            snprintf(summary, sizeof(summary), "约全书 %d%% 位置（共 %u 段）",
                     percent, (unsigned)s_jump_body_chapters);
        else snprintf(summary, sizeof(summary), "约全书 %d%% 位置（直接定位正文）", percent);
    } else if (chapters)
        snprintf(summary, sizeof(summary), book_navigation_volume_count()?"约第 %d / %d 页 · 第 %u～%u 行":"约第 %d / %d 页 · 第 %u～%u 节",
                 target + 1, pages, (unsigned)first, (unsigned)last);
    else snprintf(summary, sizeof(summary), "这本书没有可用目录");
    fit_line(summary, 25, 486);
    ui_text_box(fb,(EpdRect){99,783,486,34},25,summary,EPD_DRAW_ALIGN_LEFT,false);
    toc_pill(fb, (EpdRect){75, 850, 255, 57}, "取消", 26, false);
    ui_fill_round_rect(fb, (EpdRect){354, 850, 255, 57}, 20, 0x40);
    ui_text_box(fb,(EpdRect){362,858,239,41},26,"跳转",EPD_DRAW_ALIGN_CENTER,true);
#if KIIKO_S31_SINGLE_READER
    ui_nav_draw_page_keys(fb, percent, 101);
#endif
}
