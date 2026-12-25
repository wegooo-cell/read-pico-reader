/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 用户2026-10-20修订：文件二级页常驻灰底栏，操作与分页恢复原高度，边缘返回沿用取消与目录回退。
 * User revision2026-10-20: file children retain gray navigation with original footer/control heights; edge back retains cancellation and directory backtracking.
 *
 * 中文：TF 卡文件入口、目录浏览及 USB/Wi-Fi 传输入口。
 * English: SD file entry, directory browser and USB/Wi-Fi transfer routes.
 * 用户修订：文件管理传输区提供 WiFi、热点、USB 和阅星瞳APP导入四个入口。
 * User revision: show direct WiFi, hotspot, USB and Xteink app import routes.
 * 用户授权新输入法：文件改名使用共用九宫格/全键盘及常亮光标；离页释放候选。
 * Authorized keyboard revision: rename uses shared T9/QWERTY and a steady caret; exit frees candidates.
 * 用户修订：输入只刷新变化区域，布局切换局部灰阶，避免打字累计整屏清残影。
 * User revision: input refreshes changed regions; layout switches use local grayscale, without accumulating whole-page cleanup.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ui_avatar.h"
#include "book_cover_jobs.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "app_content_open.h"
#include "app_transfer_mode.h"
#include "book_store.h"
#include "book_progress.h"
#include "book_title.h"
#include "book_added.h"
#include "book_library.h"
#include "display.h"
#include "display_main_waveform.h"
#include "file_tree.h"
#include "file_search.h"
#include "read_pico_sd.h"
#include "read_pico_search.h"
#include "settings.h"
#include "ttf_font.h"
#include "app_font_context.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_text_input.h"
#include "ui_keyboard.h"
#include "e0470_epaper_waveform.h"
#include "esp_timer.h"
#include "ui_nav.h"
#include "ui_menu.h"
#include "ui_files_layout.h"
#include "ui_root_style.h"
#include "../ui/ui_root_raw.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "nvs.h"

#define FILE_MAX 512
#define FILE_ROWS 9
typedef struct { char path[288]; off_t size; int64_t modified; bool is_dir, selected; } file_item_t;
// 文件操作始终用完整路径中的基名，显示名可截短但不能反过来重建路径。
// File operations use the full basename from the real path; never rebuild a path from a clipped label.
static const char *file_item_name(const file_item_t *item) {
    const char *name=strrchr(item->path,'/');return name?name+1:item->path;
}
// 文件列表放 PSRAM：内部 RAM 已被静态占用到约 90%，而 BLE 控制器只能用内部 RAM，
// 列表这类大数组没必要跟它抢。
// The file list lives in PSRAM. Internal RAM is already around 90% statically used and the BLE
// controller can only use internal RAM, so a list this big has no business holding any of it.
#if defined(ESP_PLATFORM) && KIIKO_BOARD_METALIO47
#include "esp_attr.h"
#define S31_FILES_EXT_BSS EXT_RAM_BSS_ATTR
#else
#define S31_FILES_EXT_BSS
#endif
static file_item_t *s_files;
static S31_FILES_EXT_BSS char s_book_action_path[288];
static bool s_book_action_move,s_book_action_active;
bool app_files_request_book_action(const char *path,bool move){
    if(!path||strncmp(path,"/sdcard/",8)||strlen(path)>=sizeof(s_book_action_path))return false;
    struct stat st;if(stat(path,&st)||!S_ISREG(st.st_mode))return false;
    strcpy(s_book_action_path,path);s_book_action_move=move;return true;
}


static bool files_alloc(void) {
    if (!s_files)
        s_files = heap_caps_calloc(FILE_MAX, sizeof(file_item_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_files != NULL;
}
static int s_count, s_folder, s_page;
static int s_requested_folder = -1;
static uint8_t s_requested_image_picker, s_image_picker;
static bool s_resume_image_folder;
static S31_FILES_EXT_BSS struct {
    int folder, page;
    uint8_t picker;
    char dir[288], query[65];
} s_image_return;

void app_files_request_image_picker(uint8_t lock_style) {
    s_requested_image_picker = lock_style;
}

void app_files_resume_image_folder(void) {
    s_resume_image_folder = true;
}

enum { FILE_COUNT_ALL = 7, FILE_COUNT_FORMAT = 1 };
typedef struct {
    uint32_t format, media, roots;
    uint32_t count[3];
    uint32_t dirty;
} file_counts_record_t;
_Static_assert(sizeof(file_counts_record_t) == 28, "file count NVS payload");
static file_counts_record_t s_saved_counts;
static uint32_t s_counts[3], s_count_scan[3];
static uint32_t s_count_media, s_count_mount, s_count_roots;
static bool s_count_attached, s_count_seen, s_count_known, s_counts_store_pending;
static unsigned s_counts_pending, s_counts_repaint;
static int64_t s_count_after_ms;
static file_search_t *s_book_count_search;
static DIR *s_root_count_dir;
static bool s_scan_pending;
static int s_pager_pressed=UI_PAGER_NONE;
static bool s_pager_paint_pending;
static int64_t s_space_poll_ms;
static bool s_space_requested, s_space_waiting;
static bool s_sd_mount_pending;
static EpdRect s_summary_dirty;
static char s_message[96];
static char s_dir[288] = "/sdcard";
static read_pico_sd_info_t s_sd;
// 卡在、挂不上、又不是超时，多半是文件系统本机不认（exFAT 之类）。这种卡仍然格得动，
// 所以卡片本身变成可点的：第一次点只是问，第二次点才真的格。
// A card is in the slot but will not mount and it is not a timeout: most likely a filesystem this
// firmware does not read, exFAT for instance. Such a card can still be formatted, so the card
// itself becomes a tap target -- the first tap asks, the second one does it.
static bool s_sd_format_confirm;
// 格式化尝试的反馈，显示在卡片的信息行上；为空时回到提示语。
// Feedback from a format attempt, shown on the card's info line; empty falls back to the hint.
static char s_sd_notice[64];
typedef enum { FILE_VIEW_LIST, FILE_VIEW_ACTIONS, FILE_VIEW_RENAME, FILE_VIEW_MOVE, FILE_VIEW_SORT, FILE_VIEW_BATCH_DELETE, FILE_VIEW_DIR_OPTIONS, FILE_VIEW_SEARCH } file_view_t;
static file_view_t s_view;
static bool s_file_grid;
static char s_file_query[65],s_query_draft[65];
static file_search_t *s_file_search;
static S31_FILES_EXT_BSS char s_search_root[288];
static unsigned s_search_matches,s_search_errors;
static int64_t s_search_painted_ms;
static bool file_storage_root(void) {
    return s_view == FILE_VIEW_LIST && s_folder == 3 && !s_image_picker && !strcmp(s_dir, "/sdcard");
}
static bool storage_space_valid(const read_pico_sd_info_t *info) {
    return info->mounted && info->space_valid && info->filesystem_bytes &&
           info->free_bytes<=info->filesystem_bytes && info->filesystem_bytes<=info->capacity_bytes;
}
static void file_capacity_on_entry(void) {
    if (!file_storage_root()) return;
    s_space_waiting = read_pico_sd_space_busy();
    if (s_space_waiting || !s_sd.mounted || storage_space_valid(&s_sd) ||
        s_sd.space_error != ESP_ERR_NOT_FINISHED || s_space_requested) return;
    // 先画出目录，空闲再触发容量统计。/ Present the folder first, then schedule capacity accounting when idle.
    s_space_requested = true;
    s_space_poll_ms = esp_timer_get_time() / 1000 + 300;
}
static EpdRect file_capacity_rect(void) { return (EpdRect){36,145,612,30}; }
static EpdRect file_capacity_action_rect(void) { return (EpdRect){505,145,143,30}; }
static int file_list_top(void) { return UI_FILES_LIST_TOP + (file_storage_root() ? 10 : 0); }
_Static_assert(UI_FILES_LIST_END + 10 < 1006, "TF capacity row leaves room above pagination");
static EpdRect file_search_rect(void){return (EpdRect){36,file_storage_root()?179:160,612,64};}
static EpdRect file_layout_rect(void){return (EpdRect){584,79,64,66};}
// 仅映射可见索引，不压缩原数组；筛选不会改变选中项的文件身份。
// Map visible indices without compacting the source array, preserving selected file identities.
static bool file_matches(int i){return s_view==FILE_VIEW_MOVE||!s_file_query[0]||read_pico_search_match(file_item_name(&s_files[i]),s_file_query);}
static int file_visible_count(void){int n=0;for(int i=0;i<s_count;++i)if(file_matches(i))++n;return n;}
static int file_visible_index(int n){for(int i=0;i<s_count;++i)if(file_matches(i)&&!n--)return i;return -1;}
static EpdRect file_entry_rect(int row){
    if(s_file_grid&&s_view!=FILE_VIEW_MOVE)return (EpdRect){36+(row%3)*210,file_list_top()+(row/3)*218,192,202};
    return (EpdRect){36,file_list_top()+row*UI_FILES_ROW_HEIGHT,612,UI_FILES_ROW_HEIGHT};
}
static int file_entry_hit(int x,int y){for(int row=0;row<(s_file_grid?9:UI_FILES_ROWS);++row)if(ui_rect_hit(file_entry_rect(row),x,y))return row;return -1;}

static S31_FILES_EXT_BSS file_item_t s_selected;
static file_item_t *s_batch;
static unsigned s_batch_count, s_batch_index, s_batch_ok, s_batch_failed;
static bool s_file_selecting, s_batch_running, s_batch_move;
static S31_FILES_EXT_BSS char s_batch_target[288];
static int s_file_sort;
static bool s_file_desc;
static unsigned file_selected_count(void) {
    unsigned count=0;for(int i=0;i<s_count;++i)if(s_files[i].selected)++count;return count;
}
static EpdRect file_select_rect(void) { return (EpdRect){560,file_storage_root()?257:244,88,46}; }
static EpdRect file_sort_button(void) { return (EpdRect){426,file_storage_root()?257:244,122,46}; }
static EpdRect file_batch_button(int i) { return ui_files_batch_rect(i+1); }
static EpdRect file_sort_rect(int i) {
    if(i<3)return (EpdRect){60,342+i*112,564,100};
    if(i<5)return (EpdRect){60+(i-3)*290,700,274,66};
    return (EpdRect){60,836,564,72};
}
static void file_selection_restore(void) {
    if(!s_file_selecting)return;
    for(int i=0;i<s_count;++i)for(unsigned j=0;j<s_batch_count;++j)
        if(s_batch[j].selected&&!strcmp(s_files[i].path,s_batch[j].path))s_files[i].selected=true;
}

static bool s_delete_confirm;
static int s_move_origin_folder, s_move_origin_page;
static S31_FILES_EXT_BSS char s_move_origin_dir[288];
static S31_FILES_EXT_BSS char s_editor[256], s_editor_ext[16], s_editor_notice[96];
static ui_text_edit_t s_editor_input;
static void scan_folder(int folder);
static void rescan_current(void);
static void file_search_start(void);
static void file_search_stop(void);
static app_redraw_t file_search_apply(void);
static void fit_name(char *name,int px,int max_width);
static bool main_page_visible(app_ctx_t *ctx);
static int file_pager_pages(void);
static app_redraw_t on_key(app_ctx_t *ctx, int key);

static bool file_page_keys_visible(void) {
    return s_view == FILE_VIEW_MOVE ||
        (s_view == FILE_VIEW_LIST && s_folder >= 0 && !s_file_selecting);
}
static bool s_render_secondary;
// 紧凑按钮按实际盒子缩字，保留大字号可读性。/ Fit compact labels within their boxes at large UI scales.
static void file_management_button(uint8_t *fb,EpdRect rect,const char *label,bool selected) {
    ui_draw_choice_round_rect(fb,rect,UI_BTN_RADIUS,selected);
    ui_text_box(fb,(EpdRect){rect.x+10,rect.y+4,rect.width-20,rect.height-8},26,label,EPD_DRAW_ALIGN_CENTER,false);
}
static void files_navigation(uint8_t *fb) {
    if ((s_view == FILE_VIEW_RENAME || s_view == FILE_VIEW_SEARCH) && ui_keyboard_visible()) return;
    if(s_file_selecting && s_view==FILE_VIEW_LIST){
        ui_fill_rect_fast((EpdRect){0,1096,684,120},UI_SURFACE_SHADE(0xe0),fb);ui_hairline(fb,1096,0,684,0xa0);
        const char *labels[]={"本页全选","移动至","删除","取消"};
        const ui_icon_t icons[]={UI_ICON_COPY,UI_ICON_FOLDER_INPUT,UI_ICON_TRASH,UI_ICON_X};
        for(int i=0;i<4;++i){EpdRect r=ui_files_batch_rect(i);int cx=r.x+r.width/2;
            if(i==0)epd_draw_circle(cx,1141,18,UI_GRAY_BLACK,fb);
            else ui_draw_icon(fb,cx,1141,44,icons[i],UI_GRAY_BLACK);
            ui_text_box(fb,(EpdRect){r.x,1170,r.width,30},17,labels[i],EPD_DRAW_ALIGN_CENTER,false);
        }
        return;
    }
    if (file_page_keys_visible()) ui_nav_draw_page_keys(fb, s_page, file_pager_pages());
    else if (s_render_secondary) ui_nav_draw_back_hint(fb);
    else ui_nav_draw(fb, 2);
}
static int files_nav_hit(uint16_t x,uint16_t y) {
    return main_page_visible(NULL) ? ui_nav_hit(x, y) : -1;
}

static const char *const names[] = {"书籍", "壁纸", "Fonts", "TF 卡根目录"};
static const char *folder_root(int folder) {
    if (folder == 0) return app_settings_books_dir();
    if (folder == 1) return "/sdcard/pictures";
    if (folder == 2) return app_settings_fonts_dir();
    return s_dir;
}
static int file_pager_top(void) {
    return 1006;
}
static EpdRect file_action_rect(int index) {
    int top=875;
    return (EpdRect){index?355:36,top,293,76};
}
static int file_message_top(void) {
    return 978;
}
static int file_sheet_offset(void) {
    return 0;
}
static int visible_rows(void) { return s_view==FILE_VIEW_MOVE?(file_action_rect(0).y-16-214)/88:s_file_grid?9:UI_FILES_ROWS; }
static int root_rows(void) { return 6; }
static void file_select_page(void){
    int rows=s_folder<0?root_rows():visible_rows(),start=s_page*rows;
    bool all=true;
    for(int n=start;n<file_visible_count()&&n<start+rows;++n)if(!s_files[file_visible_index(n)].selected)all=false;
    for(int n=start;n<file_visible_count()&&n<start+rows;++n)s_files[file_visible_index(n)].selected=!all;
    s_batch_count=0;
}
static int file_pager_pages(void) {
    int rows=s_folder<0?root_rows():visible_rows();
    int count=file_visible_count();return count?1+(count-1)/rows:1;
}
static EpdRect file_pager_area(void) { return ui_number_pager_area(342, file_pager_top()); }
static void draw_file_pager(uint8_t *fb) {
    ui_number_pager_draw(fb, file_pager_area(), s_page, file_pager_pages(), s_pager_pressed);
}
static app_redraw_t file_pager_paint(app_ctx_t *ctx) {
    ui_fill_rect_fast(file_pager_area(), UI_GRAY_WHITE, ctx->fb);
    draw_file_pager(ctx->fb);
    s_pager_paint_pending = true;
    return APP_REDRAW_AREA;
}
static bool file_pager_event(app_ctx_t *ctx, const ui_gesture_event_t *ev, app_redraw_t *redraw) {
    if ((s_view != FILE_VIEW_LIST && s_view != FILE_VIEW_MOVE) ||
        (s_view == FILE_VIEW_LIST && s_folder < 0)) return false;
    const EpdRect area = file_pager_area();
    const int pages = file_pager_pages();
    const int start = ui_number_pager_hit(area, ev->x0, ev->y0, s_page, pages);
    const int end = ui_number_pager_hit(area, ev->x, ev->y, s_page, pages);
    if (start < 0 && s_pager_pressed < 0) return false;
    *redraw = APP_REDRAW_NONE;
    if (s_scan_pending) return true;
    if (ev->type == UI_GESTURE_PRESS) {
        s_pager_pressed = start;
        if (start >= 0 && start != s_page) *redraw = file_pager_paint(ctx);
        return true;
    }
    if (ev->type == UI_GESTURE_MOVE && start == end) return true;
    const bool decorated = s_pager_pressed >= 0 && s_pager_pressed != s_page;
    s_pager_pressed = -1;
    if (ev->type == UI_GESTURE_TAP && start >= 0 && start == end && start != s_page) {
        s_page = start;
        *redraw = APP_REDRAW_PAGE;
    } else if (decorated) *redraw = file_pager_paint(ctx);
    if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R) return false;
    return true;
}
static EpdRect home_transfer_rect(int index) { return ui_files_transfer_rect(index); }

// 存储卡卡片的位置，绘制与命中测试共用一份，免得两处各写一个坐标。
// The storage card's rect, shared by drawing and hit testing so the two cannot drift apart.
static EpdRect storage_card_rect(void) { return ui_files_storage_rect(); }

// 需要格式化：卡在、没挂上、而且不是超时。超时是接触或供电问题，格式化解决不了，那种情况下
// 说"格式化可能可以解决"会把用户带偏。
// Needs formatting: the card is present, will not mount, and the failure is not a timeout. A
// timeout is a contact or power problem that formatting cannot fix, so offering it there would
// point the user at the wrong thing.
static bool sd_needs_format(void) { return s_sd.present && !s_sd.mounted && s_sd.needs_format; }

static void copy_utf8(char *dst, size_t cap, const char *src) {
#ifdef ESP_PLATFORM
    src=ui_tr(src);
#endif

    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n); dst[n] = 0;
}

static bool is_book_path(const char *path) {
    const char *ext = strrchr(path, '.');
    return ext && (!strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt") ||
                   !strcasecmp(ext, ".mobi") || !strcasecmp(ext, ".azw3") ||
                   !strcasecmp(ext, ".fb2"));
}

// 列表只取简短书名和作者，非书籍与详情继续用原基名；没有额外TF读取。
// List rows use short book titles/authors; other files and details keep the real basename, with no extra SD IO.
static void file_display_name(const file_item_t *item,char title[128],char author[128]) {
    author[0]=0;
    if(!item->is_dir&&is_book_path(item->path)&&book_name_from_path(item->path,title,128,author,128))return;
    copy_utf8(title,128,file_item_name(item));
}

static bool sibling_path(const char *name, char out[288]) {
    const char *slash = strrchr(s_selected.path, '/');
    if (!slash || strchr(name, '/') || strchr(name, '\\') || strchr(name, ':')) return false;
    size_t parent = (size_t)(slash - s_selected.path);
    if (!name[0] || name[0] == '.' || parent + 1 + strlen(name) >= 288) return false;
    memcpy(out, s_selected.path, parent);
    out[parent] = '/';
    strcpy(out + parent + 1, name);
    return true;
}

static esp_err_t s_book_move_error;
static bool migrate_book_state(const char *old_path, const char *new_path, uint32_t size) {
    if (!is_book_path(old_path)) return true;
    s_book_move_error=book_progress_copy_to(old_path,new_path,size);
    if(s_book_move_error!=ESP_OK)return false;
    char title[256];
    esp_err_t title_error=book_title_get(old_path,title,sizeof(title))?book_title_set(new_path,title):book_title_clear(new_path);
    if(title_error!=ESP_OK)return false;
    if(!app_book_copy_file_identity(old_path,new_path))return false;
    char last[BOOK_STORE_PATH_MAX]={0};
    if(book_progress_last_path(last,sizeof(last))&&!strcmp(last,old_path))
        if(book_progress_set_last_path(new_path)!=ESP_OK)return false;
    if(book_library_move(old_path,new_path)!=ESP_OK)return false;
    if(strcmp(old_path,new_path)&&book_added_migrate(old_path,new_path))book_added_forget(old_path);
    // Keep old progress as a recovery copy; its old library identity has been removed.
    return true;

}

static esp_err_t copy_selected_item(char out_name[128]) {
    const char *name = file_item_name(&s_selected);
    const char *dot = s_selected.is_dir ? NULL : strrchr(name, '.');
    size_t stem_len = dot && dot != name ? (size_t)(dot - name) : strlen(name);
    char stem[288], candidate[288], destination[288];
    memcpy(stem, name, stem_len); stem[stem_len] = 0;
    const char *ext = dot && dot != name ? dot : "";
    for (int number = 1; number < 100; ++number) {
        int used = number == 1 ? snprintf(candidate, sizeof(candidate), "%s 副本%s", stem, ext) :
            snprintf(candidate, sizeof(candidate), "%s 副本 %d%s", stem, number, ext);
        if (used < 0 || used >= (int)sizeof(candidate)) return ESP_ERR_INVALID_SIZE;
        if (!sibling_path(candidate, destination)) return ESP_ERR_INVALID_ARG;
        struct stat exists;
        if (stat(destination, &exists) != 0) {
            if (errno == ENOENT) break;
            return ESP_FAIL;
        }
        if (number == 99) return ESP_ERR_INVALID_SIZE;
    }
    read_pico_sd_get_info(&s_sd);
    if (!s_sd.mounted) return ESP_ERR_INVALID_STATE;
    app_files_counts_changed();
    esp_err_t err = file_tree_copy(s_selected.path, destination, s_sd.free_bytes);
    if (err != ESP_OK) return err;
    copy_utf8(out_name, 128, candidate);
    book_store_notify_changed();
    return ESP_OK;
}

static bool rebased_path(const char *path, const char *old_path, const char *new_path,
                         char *out, size_t cap) {
    if (!file_tree_same_or_below(path, old_path)) return false;
    int n = snprintf(out, cap, "%s%s", new_path, path + strlen(old_path));
    return n >= 0 && (size_t)n < cap;
}

static bool moved_settings_fit(const char *old_path, const char *new_path) {
    char updated[288];
    const char *paths[] = {app_settings_books_dir(),app_settings_fonts_dir(),app_settings_system_font_path(),
        app_settings_font_path(), app_settings_wallpaper_path()};
    const size_t limits[] = {96,96,160,160,288};
    for (int i = 0; i < 5; ++i) {
        if (!file_tree_same_or_below(paths[i], old_path)) continue;
        if (!rebased_path(paths[i], old_path, new_path, updated, sizeof(updated)) ||
            strlen(updated) >= limits[i]) return false;
    }
    return true;
}

static void sync_moved_settings(const char *old_path, const char *new_path) {
    char updated[288];
    if(rebased_path(app_settings_books_dir(),old_path,new_path,updated,sizeof(updated)))
        (void)app_settings_set_books_dir(updated);
    if(rebased_path(app_settings_fonts_dir(),old_path,new_path,updated,sizeof(updated))){
        (void)app_settings_set_fonts_dir(updated);ttf_font_scan();
    }
    if (rebased_path(app_settings_system_font_path(), old_path, new_path, updated, sizeof(updated))) {
        app_settings_set_system_font_path(updated);
        app_font_activate_system();
    }
    if (rebased_path(app_settings_font_path(), old_path, new_path, updated, sizeof(updated)))
        app_settings_set_font_path(updated);
    if (rebased_path(app_settings_wallpaper_path(), old_path, new_path, updated, sizeof(updated)))
        app_settings_set_wallpaper_path(updated);
}

static bool notify_moved_tree(const char *old_path, const char *new_path, unsigned depth) {
    if (depth > 8) return false;
    struct stat st;
    if (stat(new_path, &st)) return false;
    if (S_ISREG(st.st_mode)) {
        return migrate_book_state(old_path, new_path,
            st.st_size >= 0 && (uint64_t)st.st_size <= UINT32_MAX ? (uint32_t)st.st_size : 0);
    }
    if (!S_ISDIR(st.st_mode)) return false;
    DIR *dir = opendir(new_path);
    if (!dir) return false;
    char *paths = heap_caps_malloc(576, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!paths) { closedir(dir); return false; }
    char *old_child = paths, *new_child = paths + 288;
    bool complete=true;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (snprintf(old_child, 288, "%s/%s", old_path, entry->d_name) >= 288 ||
            snprintf(new_child, 288, "%s/%s", new_path, entry->d_name) >= 288){complete=false;continue;}
        if(!notify_moved_tree(old_child,new_child,depth+1))complete=false;
    }
    free(paths);
    closedir(dir);return complete;
}

static void file_deleted(const char *path, bool directory, void *ctx) {
    (void)ctx;
    if (directory) return;
    if (is_book_path(path)) { (void)book_progress_forget(path); book_added_forget(path); }
    (void)book_title_clear(path);
    if (!strcmp(app_settings_system_font_path(), path)) {
        app_settings_set_system_font_path("");
        app_font_activate_system();
    }
    if (!strcmp(app_settings_font_path(), path)) app_settings_set_font_path("");
    if (!strcmp(app_settings_book_background_path(), path)) (void)app_settings_set_book_background_path("");
    if (!strcmp(app_settings_wallpaper_path(), path)) {
        app_settings_set_wallpaper_path("");
        if (app_settings_lock_style() == APP_LOCK_WALLPAPER) app_settings_set_lock_style(APP_LOCK_TICKET);
    }
}

static void repair_deleted_directories(void) {
    struct stat st;
    if (stat(app_settings_books_dir(), &st) || !S_ISDIR(st.st_mode)) {
        (void)mkdir("/sdcard/books", 0775);
        (void)app_settings_set_books_dir("/sdcard/books");
    }
    if (stat(app_settings_fonts_dir(), &st) || !S_ISDIR(st.st_mode)) {
        (void)mkdir("/sdcard/fonts", 0775);
        (void)app_settings_set_fonts_dir("/sdcard/fonts");
        ttf_font_scan();
    }
}

static void start_move(void) {
    if(!s_file_selecting)s_batch_count=0;
    s_move_origin_folder = s_folder;
    s_move_origin_page = s_page;
    copy_utf8(s_move_origin_dir, sizeof(s_move_origin_dir), s_dir);
    copy_utf8(s_dir, sizeof(s_dir), "/sdcard");
    s_folder = 3;
    s_view = FILE_VIEW_MOVE;
    scan_folder(3);
}

static void leave_move(bool changed) {
    s_folder = s_move_origin_folder;
    copy_utf8(s_dir, sizeof(s_dir), s_move_origin_dir);
    s_view = FILE_VIEW_LIST;
    scan_folder(s_folder >= 0 ? s_folder : 3);
    if (!changed) s_page = s_move_origin_page;
}

static app_redraw_t move_selected(void) {
    read_pico_sd_get_info(&s_sd);
    if (!s_sd.mounted) {
        snprintf(s_message, sizeof(s_message), "TF 卡不可用"); return APP_REDRAW_PAGE;
    }
    char destination[288];
    int path_len=snprintf(destination,sizeof(destination),"%s/%s",s_dir,file_item_name(&s_selected));
    if (path_len<0||(size_t)path_len>=sizeof(destination)) {
        snprintf(s_message, sizeof(s_message), "目标路径过长"); return APP_REDRAW_PAGE;
    }
    if (!strcmp(destination, s_selected.path)) {
        snprintf(s_message, sizeof(s_message), "已在此文件夹"); return APP_REDRAW_PAGE;
    }
    if (!moved_settings_fit(s_selected.path, destination)) {
        snprintf(s_message, sizeof(s_message), "设置路径过长，无法移动"); return APP_REDRAW_PAGE;
    }
    char previous_last[BOOK_STORE_PATH_MAX]={0};
    bool had_last=book_progress_last_path(previous_last,sizeof(previous_last));
    app_files_counts_changed();
    esp_err_t err = file_tree_move(s_selected.path, destination);
    if (err != ESP_OK) {
        snprintf(s_message, sizeof(s_message), err == ESP_ERR_INVALID_STATE ? "目标已有同名项目" :
                 err == ESP_ERR_INVALID_ARG ? "不能移入自身文件夹" : "移动失败，请检查 TF 卡");
        return APP_REDRAW_PAGE;
    }
    if(!notify_moved_tree(s_selected.path,destination,0)){
        if(!s_selected.is_dir&&file_tree_move(destination,s_selected.path)==ESP_OK){
            if(had_last)(void)book_progress_set_last_path(previous_last);
            snprintf(s_message,sizeof(s_message),"%s",s_book_move_error==BOOK_PROGRESS_MOVE_CONFLICT?"目标有旧进度，文件已还原，请换个名称或位置":"记录保存失败，文件已还原，请重试");return APP_REDRAW_PAGE;
        }
        snprintf(s_message,sizeof(s_message),"文件已移动，部分记录未迁移，请保留原进度");return APP_REDRAW_PAGE;
    }
    sync_moved_settings(s_selected.path,destination);
    book_store_notify_changed();
    leave_move(true);
    snprintf(s_message, sizeof(s_message), "移动完成");
    return APP_REDRAW_PAGE;
}

static bool file_batch_prepare(void) {
    if(!file_selected_count()) { snprintf(s_message,sizeof(s_message),"请先选择文件");return false; }
    if(!s_batch)s_batch=heap_caps_calloc(FILE_MAX,sizeof(*s_batch),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!s_batch){snprintf(s_message,sizeof(s_message),"内存不足，请减少选择后重试");return false;}
    s_batch_count=s_batch_index=s_batch_ok=s_batch_failed=0;
    for(int i=0;i<s_count;++i)if(s_files[i].selected){
        bool nested=false;for(int j=0;j<s_count&&!nested;++j)if(i!=j&&s_files[j].selected&&s_files[j].is_dir&&file_tree_same_or_below(s_files[i].path,s_files[j].path))nested=true;
        if(!nested)s_batch[s_batch_count++]=s_files[i];
    }
    return true;
}
static bool file_batch_begin(bool move) {
    file_search_stop();
    read_pico_sd_get_info(&s_sd);
    if(!s_sd.mounted||!s_batch_count){snprintf(s_message,sizeof(s_message),"TF 卡不可用或未选择文件");return false;}
    if(!book_cover_jobs_quiesce(2000)||!ui_avatar_quiesce(2000)){
        snprintf(s_message,sizeof(s_message),"资源正在使用，请稍后重试");return false;
    }
    if(move){
        for(unsigned i=0;i<s_batch_count;++i)if(s_batch[i].is_dir&&file_tree_same_or_below(s_dir,s_batch[i].path)){
            snprintf(s_message,sizeof(s_message),"不能移入自身文件夹");return false;
        }
        copy_utf8(s_batch_target,sizeof(s_batch_target),s_dir);
    }
    app_files_counts_changed();
    s_batch_move=move;s_batch_index=s_batch_ok=s_batch_failed=0;s_batch_running=true;
    s_view=move?FILE_VIEW_MOVE:FILE_VIEW_LIST;
    return true;
}
static app_redraw_t file_batch_tick(void) {
    if(s_batch_index<s_batch_count){
        file_item_t *item=&s_batch[s_batch_index++];
        esp_err_t err=ESP_ERR_INVALID_STATE;read_pico_sd_get_info(&s_sd);
        if(s_sd.mounted&&file_tree_same_or_below(item->path,"/sdcard")&&strcmp(item->path,"/sdcard")){
            if(s_batch_move){
                char target[288];int n=snprintf(target,sizeof(target),"%s/%s",s_batch_target,file_item_name(item));
                if(n<0||(size_t)n>=sizeof(target))err=ESP_ERR_INVALID_SIZE;
                else if(!moved_settings_fit(item->path,target))err=ESP_ERR_INVALID_SIZE;
                else{
                    err=file_tree_move(item->path,target);
                    if(err==ESP_OK){if(notify_moved_tree(item->path,target,0))sync_moved_settings(item->path,target);else err=ESP_FAIL;}
                }
            }else err=file_tree_delete(item->path,file_deleted,NULL);
        }
        if(err==ESP_OK){item->selected=false;++s_batch_ok;}else ++s_batch_failed;
        snprintf(s_message,sizeof(s_message),"%s %u/%u",s_batch_move?"正在移动":"正在删除",s_batch_index,s_batch_count);
        if(s_batch_index<s_batch_count)return APP_REDRAW_PAGE;
    }
    s_batch_running=false;
    if(!s_batch_move&&s_sd.mounted&&s_batch_ok)repair_deleted_directories();
    book_store_notify_changed();
    s_file_selecting=s_batch_failed!=0;
    if(s_batch_move)leave_move(true);else {s_view=FILE_VIEW_LIST;rescan_current();}
    file_selection_restore();
    snprintf(s_message,sizeof(s_message),"完成 %u 项%s%u 项",s_batch_ok,s_batch_failed?" · 失败 ":" · 剩余 ",s_batch_failed);
    return APP_REDRAW_PAGE;
}
static void render_file_batch_confirmation(uint8_t *fb) {
    EpdRect panel={36,300,612,580};ui_fill_round_rect(fb,panel,26,UI_SURFACE_SHADE(0xe8));
    char title[64];snprintf(title,sizeof(title),"删除所选 %u 项？",file_selected_count());
    ui_text_vc(fb,64,352,31,title,EPD_DRAW_ALIGN_LEFT,false);
    ui_text_vc(fb,64,412,20,"文件将从存储卡删除，无法撤销",EPD_DRAW_ALIGN_LEFT,false);
    unsigned row=0;for(int i=0;i<s_count&&row<3;++i)if(s_files[i].selected){
        char name[128];copy_utf8(name,sizeof(name),file_item_name(&s_files[i]));fit_name(name,23,530);
        ui_text_vc(fb,64,478+(int)row++*62,23,name,EPD_DRAW_ALIGN_LEFT,false);
    }
    ui_draw_button(fb,(EpdRect){60,760,270,76},"取消",false);
    ui_draw_button(fb,(EpdRect){354,760,270,76},"确认删除",true);
}
static void render_file_sort(uint8_t *fb) {
    EpdRect panel={36,230,612,710};ui_fill_round_rect(fb,panel,26,UI_SURFACE_SHADE(0xe8));
    ui_text_vc(fb,64,286,31,"排列文件",EPD_DRAW_ALIGN_LEFT,false);
    const char *labels[]={"名称","文件时间","文件大小"};
    for(int i=0;i<3;++i){EpdRect r=file_sort_rect(i);ui_text_vc(fb,r.x+8,r.y+45,28,labels[i],EPD_DRAW_ALIGN_LEFT,false);
        epd_draw_circle(r.x+r.width-27,r.y+44,13,0x80,fb);if(s_file_sort==i)epd_fill_circle(r.x+r.width-27,r.y+44,7,0x30,fb);
    }
    ui_draw_button(fb,file_sort_rect(3),"↑ 升序",!s_file_desc);ui_draw_button(fb,file_sort_rect(4),"↓ 降序",s_file_desc);
    ui_text_vc(fb,342,802,19,"文件夹始终优先",EPD_DRAW_ALIGN_CENTER,false);
    ui_draw_button(fb,file_sort_rect(5),"完成",true);
}
void app_files_request_folder(int folder) {
    if (folder >= 0 && folder < 3) s_requested_folder = folder;
}

static bool is_font_extension(const char *ext) {
#if KIIKO_PICO_RESCUE_LAYOUT
    if (!strcasecmp(ext, ".mfpk")) return true;
#endif
    return !strcasecmp(ext, ".ttf") || !strcasecmp(ext, ".otf");
}

static bool supported(int folder, const char *name) {
    if (!name[0] || name[0] == '.' || !strncmp(name, "._", 2)) return false;
    const char *ext = strrchr(name, '.');
    if (!ext) return false;
    if (folder == 0) return !strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt") ||
                            !strcasecmp(ext, ".mobi") || !strcasecmp(ext, ".azw3") ||
                            !strcasecmp(ext, ".fb2");
    if (folder == 1) return !strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg") || !strcasecmp(ext, ".png") || !strcasecmp(ext, ".webp") || !strcasecmp(ext, ".xth");
    return is_font_extension(ext);
}

static int compare_files(const void *left, const void *right) {
    const file_item_t *a=left,*b=right;
    if(a->is_dir!=b->is_dir)return a->is_dir?-1:1;
    int order=0;
    if(s_file_sort==1&&a->modified!=b->modified)order=a->modified<b->modified?-1:1;
    else if(s_file_sort==2&&a->size!=b->size)order=a->size<b->size?-1:1;
    else order=read_pico_name_compare(file_item_name(a),file_item_name(b));
    if(!order)order=strcmp(a->path,b->path);
    return s_file_desc?-order:order;
}

static void scan_folder(int folder) {
    if (read_pico_sd_space_busy()) {
        if (file_storage_root()) s_space_waiting = true;
        s_count = s_page = 0;
        s_scan_pending = true;
        return;
    }
    if(s_file_query[0]&&s_view!=FILE_VIEW_MOVE){file_search_start();return;}
    file_search_stop();
    if (!files_alloc()) return;
    s_count = s_page = 0;
    s_message[0] = 0;
    read_pico_sd_get_info(&s_sd);
    file_capacity_on_entry();
    if (!s_sd.mounted) { snprintf(s_message, sizeof(s_message), "TF 卡尚未挂载"); return; }
    const char *root = folder_root(folder);
    DIR *dir = opendir(root);
    if (!dir) { snprintf(s_message, sizeof(s_message), "目录不存在：%.60s", root); return; }
    struct dirent *entry;
    while (s_count < FILE_MAX && (entry = readdir(dir))) {
        if (entry->d_name[0] == '.' || !strncmp(entry->d_name, "._", 2)) continue;
        file_item_t *item = &s_files[s_count];
        item->selected=false;item->modified=0;
        int path_n=snprintf(item->path,sizeof(item->path),"%s/%s",root,entry->d_name);
        if(path_n<0||(size_t)path_n>=sizeof(item->path))continue;
        struct stat st;
        bool is_dir = false, is_file = false;
        if (!stat(item->path, &st)) {
            is_dir = S_ISDIR(st.st_mode);
            is_file = S_ISREG(st.st_mode);
            item->size = st.st_size;
            item->modified = (int64_t)st.st_mtime;
        } else {
            DIR *probe = opendir(item->path);
            if (probe) { is_dir = true; item->size = 0; closedir(probe); }
        }
        if (!is_dir && !is_file) continue;
        if (s_view == FILE_VIEW_MOVE && !is_dir) continue;
        // 书籍分类保留子文件夹，复用目录浏览进入任意层级。/ Keep book subfolders and reuse directory navigation at any depth.
        if (s_image_picker && !is_dir && !supported(1, entry->d_name)) continue;
        if (folder != 3 && !(folder == 0 && is_dir) && (!is_file || !supported(folder, entry->d_name))) continue;
        item->is_dir = is_dir;
        ++s_count;
    }
    closedir(dir);
    qsort(s_files, s_count, sizeof(s_files[0]), compare_files);
    file_selection_restore();
}

static void file_search_stop(void){file_search_close(s_file_search);s_file_search=NULL;}
static void file_search_found(const char *path,const struct stat *info,void *ctx){
    (void)ctx;if(s_count>=FILE_MAX)return;
    if (s_image_picker && !S_ISDIR(info->st_mode)) {
        const char *name = strrchr(path, '/');
        if (!name || !supported(1, name + 1)) return;
    }
    file_item_t *item=&s_files[s_count++];memset(item,0,sizeof(*item));
    copy_utf8(item->path,sizeof(item->path),path);item->size=info->st_size;item->modified=info->st_mtime;item->is_dir=S_ISDIR(info->st_mode);
    if(s_file_selecting)for(unsigned j=0;j<s_batch_count;++j)
        if(s_batch[j].selected&&!strcmp(item->path,s_batch[j].path)){item->selected=true;break;}
}
static void file_search_notice(bool done){
    if(s_search_matches>FILE_MAX)snprintf(s_message,sizeof(s_message),"找到 %u 项，仅显示前 %u 项",s_search_matches,(unsigned)FILE_MAX);
    else if(s_search_errors)snprintf(s_message,sizeof(s_message),"部分目录未能读取，已找到 %u 项",s_search_matches);
    else if(done)snprintf(s_message,sizeof(s_message),"子文件夹搜索完成，共 %u 项",s_search_matches);
    else snprintf(s_message,sizeof(s_message),"正在搜索子文件夹，已找到 %u 项",s_search_matches);
}
static void file_search_start(void){
    file_search_stop();if(!files_alloc())return;
    if(s_file_selecting&&file_selected_count()&&!file_batch_prepare())return;
    s_scan_pending=false;
    s_count=s_page=0;s_search_matches=s_search_errors=0;
    if(!s_search_root[0])copy_utf8(s_search_root,sizeof(s_search_root),folder_root(s_folder));
    s_file_search=file_search_begin(s_search_root,s_file_query,file_search_found,NULL);
    if(!s_file_search)snprintf(s_message,sizeof(s_message),"无法搜索当前文件夹");else file_search_notice(false);
}
static app_redraw_t file_search_apply(void){
    ui_keyboard_end();s_view=FILE_VIEW_LIST;s_page=0;
    copy_utf8(s_file_query,sizeof(s_file_query),s_query_draft);
    copy_utf8(s_search_root,sizeof(s_search_root),folder_root(s_folder));
    scan_folder(s_folder);return APP_REDRAW_FULL;
}
static app_redraw_t file_search_clear(void){
    file_search_stop();s_file_query[0]=s_search_root[0]=0;scan_folder(s_folder);return APP_REDRAW_PAGE;
}
static void rescan_current(void) {
    scan_folder(s_folder >= 0 ? s_folder : 3);
}

// 机内只保存最近一张卡的计数；目录路径变化会使旧计数失效。
// Keep counters for the last card in NVS; changed category roots invalidate the snapshot.
static uint32_t file_counts_roots(void) {
    uint32_t hash = 2166136261u;
    for (int folder = 0; folder < 3; ++folder) {
        const unsigned char *path = (const unsigned char *)folder_root(folder);
        do { hash = (hash ^ *path) * 16777619u; } while (*path++);
    }
    return hash;
}

static bool file_counts_read(file_counts_record_t *record) {
    nvs_handle_t handle;
    if (nvs_open("rp_filecounts", NVS_READONLY, &handle) != ESP_OK) return false;
    size_t size = sizeof(*record);
    esp_err_t err = nvs_get_blob(handle, "summary", record, &size);
    nvs_close(handle);
    return err == ESP_OK && size == sizeof(*record) && record->format == FILE_COUNT_FORMAT &&
        record->dirty <= 1;
}

static bool file_counts_write(const file_counts_record_t *record) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open("rp_filecounts", NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, "summary", record, sizeof(*record));
        if (err == ESP_OK) err = nvs_commit(handle);
        nvs_close(handle);
    }
    if (err != ESP_OK) {
        ESP_LOGW("files", "save card counts: %s", esp_err_to_name(err));
        return false;
    }
    s_saved_counts = *record;
    return true;
}

void app_files_counts_pause(void) {
    if (s_book_count_search) {
        file_search_close(s_book_count_search);
        s_book_count_search = NULL;
        s_count_scan[0] = 0;
    }
    if (s_root_count_dir) {
        closedir(s_root_count_dir);
        s_root_count_dir = NULL;
        s_count_scan[(s_counts_pending & (1u << 1)) ? 1 : 2] = 0;
    }
}

static void file_counts_restart(void) {
    app_files_counts_pause();
    memset(s_count_scan, 0, sizeof(s_count_scan));
    s_counts_pending = FILE_COUNT_ALL;
    s_counts_store_pending = false;
    s_count_after_ms = 0;
}

static void file_counts_mark_dirty(void) {
    if (s_saved_counts.format == FILE_COUNT_FORMAT && s_saved_counts.media == s_count_media &&
        !s_saved_counts.dirty) {
        file_counts_record_t record = s_saved_counts;
        record.dirty = 1;
        (void)file_counts_write(&record);
    }
    file_counts_restart();
}

static bool file_counts_prepare(void) {
    uint32_t media, mount;
    if (!read_pico_sd_cover_identity(&media, &mount)) {
        if (s_count_attached) {
            app_files_counts_pause();
            s_count_attached = s_count_known = false;
            s_counts_pending = 0;
            s_counts_repaint = FILE_COUNT_ALL;
        }
        return false;
    }
    const uint32_t roots = file_counts_roots();
    if (s_count_attached && media == s_count_media && mount == s_count_mount && roots == s_count_roots)
        return true;

    const bool remounted = s_count_seen && media == s_count_media && mount != s_count_mount;
    app_files_counts_pause();
    s_count_attached = s_count_seen = true;
    s_count_media = media;
    s_count_mount = mount;
    s_count_roots = roots;
    s_counts_pending = 0;
    s_counts_store_pending = false;
    s_counts_repaint = FILE_COUNT_ALL;
    if (!file_counts_read(&s_saved_counts)) s_saved_counts = (file_counts_record_t){0};
    s_count_known = s_saved_counts.format == FILE_COUNT_FORMAT &&
        s_saved_counts.media == media && s_saved_counts.roots == roots;
    if (s_count_known) memcpy(s_counts, s_saved_counts.count, sizeof(s_counts));
    if (remounted) file_counts_mark_dirty();
    else if (!s_count_known || s_saved_counts.dirty) file_counts_restart();
    return true;
}

void app_files_counts_changed(void) {
    if (file_counts_prepare()) file_counts_mark_dirty();
}

static void file_book_count_visit(const char *path, const struct stat *info, void *ctx) {
    (void)ctx;
    if (!S_ISREG(info->st_mode)) return;
    const char *relative = path + strlen(folder_root(0));
    for (const char *p = relative; *p; ++p) if (*p == '/' && p[1] == '.') return;
    const char *name = strrchr(path, '/');
    if (supported(0, name ? name + 1 : path)) ++s_count_scan[0];
}

typedef enum { COUNT_MORE, COUNT_DONE, COUNT_ERROR } count_step_t;
static count_step_t file_book_count_step(void) {
    if (!s_book_count_search) {
        errno = 0;
        s_book_count_search = file_search_begin_all(folder_root(0), file_book_count_visit, NULL);
        if (!s_book_count_search) return errno == ENOENT ? COUNT_DONE : COUNT_ERROR;
    }
    file_search_step(s_book_count_search, 24);
    const file_search_stats_t stats = file_search_stats(s_book_count_search);
    if (!stats.done) return COUNT_MORE;
    file_search_close(s_book_count_search);
    s_book_count_search = NULL;
    return stats.errors ? COUNT_ERROR : COUNT_DONE;
}

static count_step_t file_root_count_step(int folder) {
    if (!s_root_count_dir) {
        s_root_count_dir = opendir(folder_root(folder));
        if (!s_root_count_dir) return errno == ENOENT ? COUNT_DONE : COUNT_ERROR;
    }
    const int64_t start = esp_timer_get_time();
    for (int read = 0; read < 16; ++read) {
        errno = 0;
        const struct dirent *entry = readdir(s_root_count_dir);
        if (!entry) {
            const int error = errno;
            closedir(s_root_count_dir);
            s_root_count_dir = NULL;
            return error ? COUNT_ERROR : COUNT_DONE;
        }
        if (entry->d_type == DT_REG && supported(folder, entry->d_name)) ++s_count_scan[folder];
        if (esp_timer_get_time() - start >= 6000) break;
    }
    return COUNT_MORE;
}

void app_files_counts_poll(app_ctx_t *ctx) {
    if (ctx->consumed || ctx->request_app || ctx->request_return || ctx->request_menu ||
        read_pico_sd_space_busy() || !file_counts_prepare() ||
        (!s_counts_pending && !s_counts_store_pending) || ctx->now_ms < s_count_after_ms ||
        app_touch_input_pending(ctx)) return;

    // 仅在空闲时分片读目录，三类都成功后再提交。/ Slice directory reads while idle and commit only a complete result.
    if (s_counts_pending) {
        const int folder = (s_counts_pending & (1u << 1)) ? 1 : (s_counts_pending & (1u << 2)) ? 2 : 0;
        const count_step_t result = folder ? file_root_count_step(folder) : file_book_count_step();
        if (result == COUNT_MORE) return;
        if (result == COUNT_ERROR) {
            file_counts_restart();
            s_count_after_ms = ctx->now_ms + 30000;
            return;
        }
        s_counts_pending &= ~(1u << folder);
        if (s_counts_pending) return;

        const uint32_t media = s_count_media, mount = s_count_mount;
        if (!file_counts_prepare() || media != s_count_media || mount != s_count_mount || s_counts_pending) return;
        for (unsigned i = 0; i < 3; ++i)
            if (!s_count_known || s_counts[i] != s_count_scan[i]) s_counts_repaint |= 1u << i;
        memcpy(s_counts, s_count_scan, sizeof(s_counts));
        s_count_known = s_counts_store_pending = true;
    }
    if (s_counts_store_pending) {
        file_counts_record_t record = {.format = FILE_COUNT_FORMAT, .media = s_count_media, .roots = s_count_roots};
        memcpy(record.count, s_counts, sizeof(record.count));
        if (!memcmp(&record, &s_saved_counts, sizeof(record)) || file_counts_write(&record))
            s_counts_store_pending = false;
        else s_count_after_ms = ctx->now_ms + 30000;
    }
}

static void file_count_label(int folder, char *out, size_t size) {
    if (!s_count_known) snprintf(out, size, s_count_attached ? "统计中" : "—");
    else snprintf(out, size, "%lu %s", (unsigned long)s_counts[folder],
                  folder == 0 ? "本" : folder == 1 ? "张" : "款");
}

// 列表行的文件夹 / 文档图标，来自 Lucide；盒子 46 像素，中心对到原来的图形中心。
// Lucide folder / file marks for list rows; a 46 px box centred on the old artwork.
#define FILE_ICON_PX 46

// 图标来自既有Lucide资源；类型判断不改变打开文件的支持范围。/ Use existing Lucide assets without expanding file-open capabilities.
static ui_icon_t file_item_icon(const file_item_t *item){
    if(item->is_dir)return UI_ICON_FOLDER;
    const char *ext=strrchr(file_item_name(item),'.');if(!ext)return UI_ICON_FILE;
    if(!strcasecmp(ext,".epub")||!strcasecmp(ext,".txt")||!strcasecmp(ext,".pdf")||!strcasecmp(ext,".mobi")||!strcasecmp(ext,".azw3")||!strcasecmp(ext,".fb2"))return UI_ICON_BOOK_OPEN;
    if(is_font_extension(ext)||!strcasecmp(ext,".ttc")||!strcasecmp(ext,".woff")||!strcasecmp(ext,".woff2"))return UI_ICON_TYPE;
    if(!strcasecmp(ext,".png")||!strcasecmp(ext,".jpg")||!strcasecmp(ext,".jpeg")||!strcasecmp(ext,".gif")||!strcasecmp(ext,".bmp")||!strcasecmp(ext,".webp")||!strcasecmp(ext,".xth")||!strcasecmp(ext,".svg"))return UI_ICON_FILE_IMAGE;
    return UI_ICON_FILE;
}
static void file_icon(uint8_t *fb,int x,int y,const file_item_t *item){ui_draw_icon(fb,x+21,y+21,FILE_ICON_PX,file_item_icon(item),UI_GRAY_BLACK);}

static void file_detail(char *dst, size_t cap, const file_item_t *item) {
    if (item->is_dir) snprintf(dst, cap, "文件夹");
    else if (item->size >= 1024 * 1024) snprintf(dst, cap, "%.1f MB", item->size / 1048576.0);
    else if (item->size >= 1024) snprintf(dst, cap, "%.1f KB", item->size / 1024.0);
    else snprintf(dst, cap, "%lld B", (long long)item->size);
}

// 文件列表的分隔线保持两像素，墨水屏上比浅色发丝线更容易辨认。
static void fit_name(char *name, int px, int width) {
    while (*name && ttf_text_width_px(ui_text_effective_px(px), name) > width) {
        size_t n = strlen(name) - 1;
        while (n && ((unsigned char)name[n] & 0xc0) == 0x80) --n;
        name[n] = 0;
    }
}



static void editor_start(void) {
    if (strlen(file_item_name(&s_selected)) >= sizeof(s_editor)) {
        snprintf(s_message, sizeof(s_message), "名称过长，无法在设备上编辑");
        return;
    }
    copy_utf8(s_editor, sizeof(s_editor), file_item_name(&s_selected));
    s_editor_ext[0] = 0;
    char *dot = strrchr(s_editor, '.');
    if (!s_selected.is_dir && dot && dot != s_editor) {
        copy_utf8(s_editor_ext, sizeof(s_editor_ext), dot);
        *dot = 0;
    }
    ui_text_edit_init(&s_editor_input, s_editor, sizeof(s_editor));
    s_editor_notice[0] = 0;
    ui_keyboard_begin(&s_editor_input, false);
    s_view = FILE_VIEW_RENAME;
}







static void render_actions(uint8_t *fb) {
    const int offset=file_sheet_offset();
    // S03：保留当前目录作背景，只叠加文件操作底部面板。/ S03: keep the directory visible and overlay a file-action sheet.
    EpdRect sheet = {20, 430+offset, 644, 626};
    ui_fill_round_rect(fb, sheet, 28, UI_GRAY_WHITE);
    ui_fill_round_rect(fb, (EpdRect){604, 454+offset, 38, 38}, 19, UI_SURFACE_SHADE(0xe0));
    ui_text_vc(fb, 623, 473+offset, 24, "×", EPD_DRAW_ALIGN_CENTER, false);
    char name[128]; copy_utf8(name, sizeof(name), file_item_name(&s_selected)); fit_name(name, 28, 540);
    file_icon(fb, 48, 467+offset, &s_selected);
    ui_text(fb, 102, 462+offset, 28, name, EPD_DRAW_ALIGN_LEFT, false);
    char detail[48]; file_detail(detail, sizeof(detail), &s_selected);
    ui_text(fb, 102, 507+offset, 20, detail, EPD_DRAW_ALIGN_LEFT, false);
    char path[128]; copy_utf8(path, sizeof(path), s_selected.path); fit_name(path, 19, 585);
    ui_text(fb, 50, 552+offset, 19, path, EPD_DRAW_ALIGN_LEFT, false);
    if (s_message[0]) ui_text(fb, 50, 608+offset, 20, s_message, EPD_DRAW_ALIGN_LEFT, false);
    if (s_delete_confirm) {
        ui_text_vc(fb, 342, 712+offset, s_selected.is_dir ? 23 : 28,
                   s_selected.is_dir ? "将删除文件夹内所有内容，无法恢复" : "删除后无法恢复，是否继续？",
                   EPD_DRAW_ALIGN_CENTER, false);
        ui_draw_button(fb, (EpdRect){50, 788+offset, 278, 76}, "取消", false);
        ui_draw_button(fb, (EpdRect){356, 788+offset, 278, 76}, "确认删除", true);
    } else {
        static const char *labels[] = {"重命名", "复制", "移动", "删除"};
        for (int i = 0; i < 4; ++i) {
            EpdRect button = {40 + (i % 2) * 312, 648 + (i / 2) * 122, 292, 100};
            ui_fill_round_rect(fb, button, 20, UI_SURFACE_SHADE(0xe8));
            ui_draw_control_frame(fb, button, 20, 0x60);
            ui_text_vc(fb, button.x + button.width / 2, button.y + 50, 25,
                       labels[i], EPD_DRAW_ALIGN_CENTER, false);
        }
        ui_fill_round_rect(fb, (EpdRect){40, 930+offset, 604, 76}, 26, UI_SURFACE_SHADE(0xe0));
        ui_text_vc(fb, 342, 968+offset, 23, "取消", EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void render_rename(uint8_t *fb) {
    ui_nav_back(fb, 36, 79);
    ui_text_vc(fb, 342, 107, 34, "重命名", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_vc(fb, 646, 107, 25, "完成", EPD_DRAW_ALIGN_RIGHT, false);
    ui_text(fb, 36, 202, 22, "文件名", EPD_DRAW_ALIGN_LEFT, false);
    EpdRect field = {36, 242, 612, 82};
    ui_keyboard_draw_field(fb, &s_editor_input, field, 29, false, s_editor_ext);
    if (s_editor_notice[0]) ui_text_fixed_vc(fb, 36, 510, 22, s_editor_notice, EPD_DRAW_ALIGN_LEFT, false);
    ui_keyboard_draw(fb, UI_SYSTEM_KEYBOARD_TOP);
}

static void storage_amount(char *text,size_t size,uint64_t bytes) {
    if (bytes>=1073741824ULL) snprintf(text,size,"%.2f GB",bytes/1073741824.0);
    else if (bytes>=1048576ULL) snprintf(text,size,"%.1f MB",bytes/1048576.0);
    else if (bytes) snprintf(text,size,"%.1f KB",bytes/1024.0);
    else snprintf(text,size,"0 MB");
}
static void draw_storage_summary(uint8_t *fb) {
    const EpdRect card = storage_card_rect();
    const int left = card.x + 22, right = card.x + card.width - 22;
    const int title_y = card.y + 16;
    ui_fill_round_rect(fb, card, 24, ui_main_module_gray());
    ui_draw_icon(fb, left + 14, title_y + 21, 28, UI_ICON_HARD_DRIVE, 0x30);
    ui_text_box(fb, (EpdRect){left + 38, title_y, 190, 42}, 27,
                "存储卡", EPD_DRAW_ALIGN_LEFT, false);
    if (s_sd.mounted) {
        ui_text_box(fb, (EpdRect){right - 225, title_y, 196, 42}, 21,
                    "查看卡内文件夹", EPD_DRAW_ALIGN_RIGHT, false);
        ui_draw_icon(fb, right - 9, title_y + 21, 22, UI_ICON_CHEVRON_RIGHT, 0x30);
    } else if (s_sd_mount_pending) {
        ui_text_box(fb, (EpdRect){right - 204, title_y, 204, 42}, 21,
                    "正在挂载", EPD_DRAW_ALIGN_RIGHT, false);
        return;
    } else {
        ui_text_box(fb, (EpdRect){right - 204, title_y, 204, 42}, 21,
                    sd_needs_format() ? "需要格式化" : s_sd.present ? "未挂载" : "未插卡",
                    EPD_DRAW_ALIGN_RIGHT, false);
        const char *notice = s_sd_notice[0] ? s_sd_notice :
            s_sd_format_confirm ? "将清空卡内全部数据，再点确认" : "请检查 TF 卡";
        ui_text_box(fb, (EpdRect){left, card.y + 71, right - left, 38}, 20,
                    notice, EPD_DRAW_ALIGN_LEFT, false);
        return;
    }

    char amount[32], label[60];
    storage_amount(amount, sizeof(amount), s_sd.capacity_bytes);
    snprintf(label, sizeof(label), "总容量 %s", amount);
    ui_text_box(fb, (EpdRect){left, card.y + 63, right - left, 34}, 20, label, EPD_DRAW_ALIGN_LEFT, false);
}

static void draw_file_capacity(uint8_t *fb) {
    const EpdRect area = file_capacity_rect();
    const EpdRect action = file_capacity_action_rect();
    ui_clear_rect_fast(fb, area);
    const bool busy = s_space_requested || s_space_waiting;
    const bool known = storage_space_valid(&s_sd);
    char amount[32], label[64];
    const char *text = "剩余容量  —";
    if (busy) text = "正在统计剩余容量…";
    else if (known) {
        storage_amount(amount, sizeof(amount), s_sd.free_bytes);
        snprintf(label, sizeof(label), "剩余容量 %s", amount);
        text = label;
    } else if (s_sd.space_error != ESP_OK && s_sd.space_error != ESP_ERR_NOT_FINISHED) {
        text = "空间统计失败";
    }
    ui_text_box(fb, (EpdRect){area.x, area.y, action.x - area.x, area.height},
                20, text, EPD_DRAW_ALIGN_LEFT, false);
    if (!busy && s_sd.mounted)
        ui_text_box(fb, action, 18, known ? "重新统计" : "统计", EPD_DRAW_ALIGN_RIGHT, false);
}

static EpdRect file_category_count_rect(int index) {
    const EpdRect card = ui_files_category_rect(index);
    return (EpdRect){card.x + 10, card.y + 125, card.width - 20, 28};
}

static void render_category_count(uint8_t *fb, int index, int folder) {
    char count[32];
    file_count_label(folder, count, sizeof(count));
    ui_text_box(fb, file_category_count_rect(index), 18, count, EPD_DRAW_ALIGN_CENTER, false);
}

static const int s_category_folder[] = {0, 2, 1};

static void draw_files_art(uint8_t *fb, unsigned id, unsigned step) {
    (void)id;
    if (step == 0) {
        ui_text_box(fb, (EpdRect){36,80,612,76}, 52, "文件管理", EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    if (step <= 3) {
        static const char *const labels[] = {"书籍", "字体", "壁纸"};
        static const ui_icon_t icons[] = {UI_ICON_BOOK_OPEN, UI_ICON_TYPE, UI_ICON_FILE_IMAGE};
        const unsigned i = step - 1;
        const EpdRect r = ui_files_category_rect(i);
        ui_fill_round_rect(fb, r, 22, ui_main_module_gray());
        ui_draw_icon(fb, r.x + r.width / 2, r.y + 43, 42, icons[i], 0x20);
        ui_text_box(fb, (EpdRect){r.x+10,r.y+81,r.width-20,40}, 28, labels[i], EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    if (step == 4) {
        ui_text_box(fb, (EpdRect){36,UI_FILES_TRANSFER_TOP-55,612,38}, 26, "传输", EPD_DRAW_ALIGN_LEFT, false);
        ui_fill_round_rect(fb, (EpdRect){36,UI_FILES_TRANSFER_TOP,612,408}, 24, ui_main_module_gray());
        return;
    }
    static const char *const methods[] = {"Wi-Fi 传输", "热点传输", "U 盘模式", "阅星瞳APP导入"};
    static const ui_icon_t method_icons[] = {UI_ICON_WIFI, UI_ICON_RADIO_TOWER, UI_ICON_USB, UI_ICON_DOWNLOAD};
    const unsigned i = step - 5;
    const EpdRect r = home_transfer_rect(i);
    if (i > 0) ui_fill_rect_fast((EpdRect){r.x+24,r.y-1,r.width-48,2}, 0xc0, fb);
    ui_draw_icon(fb, 87, r.y + 51, 33, method_icons[i], 0x20);
    ui_text_box(fb, (EpdRect){134,r.y+29,450,44}, 27, methods[i], EPD_DRAW_ALIGN_LEFT, false);
    ui_draw_icon(fb, 612, r.y + 51, 24, UI_ICON_CHEVRON_RIGHT, 0x30);
}

static const ui_root_raw_art_t s_files_art = {
    .id = 0, .area = {0, 72, UI_LOCK_WIDTH, 952}, .steps = 9, .draw_step = draw_files_art,
};

bool app_files_prime_root(void) {
    return ui_root_raw_prime(&s_files_art);
}

static void render(app_ctx_t *ctx,uint8_t *fb);
static void render_content(app_ctx_t *ctx, uint8_t *fb) {
    if(s_view==FILE_VIEW_SORT||s_view==FILE_VIEW_BATCH_DELETE){
        file_view_t previous=s_view;s_view=FILE_VIEW_LIST;render(ctx,fb);s_view=previous;
        if(previous==FILE_VIEW_SORT)render_file_sort(fb);else render_file_batch_confirmation(fb);return;
    }

    if (s_view == FILE_VIEW_ACTIONS) {
        file_view_t restore = s_view;
        s_view = FILE_VIEW_LIST;
        render(ctx, fb);
        s_view = restore;
        render_actions(fb);
        return;
    }
    (void)ctx;
    ui_clear_page(fb);
    if(main_page_visible(ctx))ui_root_background(fb);
    ui_nav_status(fb);
    if (s_view == FILE_VIEW_RENAME || s_view == FILE_VIEW_SEARCH) {
        if(s_view==FILE_VIEW_SEARCH){
            ui_nav_back(fb,36,79);ui_text_box(fb,(EpdRect){120,79,380,66},34,"搜索文件",EPD_DRAW_ALIGN_CENTER,false);
            ui_text_box(fb,(EpdRect){530,79,118,66},26,"应用",EPD_DRAW_ALIGN_CENTER,false);
            ui_keyboard_draw_field(fb,&s_editor_input,(EpdRect){36,242,612,82},29,false,NULL);
            ui_text_box(fb,(EpdRect){36,352,612,84},22,"可输入中文、完整拼音、首字母或英文",EPD_DRAW_ALIGN_LEFT,false);
            ui_draw_button(fb,(EpdRect){36,458,180,66},"清空",false);ui_keyboard_draw(fb,UI_SYSTEM_KEYBOARD_TOP);
        }else render_rename(fb);
        files_navigation(fb);
        return;
    }
    if(s_view==FILE_VIEW_DIR_OPTIONS){
        s_view=FILE_VIEW_LIST;render(ctx,fb);s_view=FILE_VIEW_DIR_OPTIONS;
        EpdRect panel={36,370,612,440};ui_fill_round_rect(fb,panel,26,UI_SURFACE_SHADE(0xe8));
        ui_text_box(fb,(EpdRect){60,392,564,70},29,"当前文件夹用途",EPD_DRAW_ALIGN_CENTER,false);
        const char *options[]={"设为书籍目录","设为字体目录","取消"};
        for(int i=0;i<3;++i)file_management_button(fb,(EpdRect){60,490+i*100,564,76},options[i],false);
        return;
    }
    if (s_folder >= 0) {
        if (!file_page_keys_visible()) ui_nav_back(fb,36,79);
        const char *title=s_folder==3?(!strcmp(s_dir,"/sdcard")?"TF 卡根目录":strrchr(s_dir,'/')+1):names[s_folder];
        if(!strcmp(title,"fonts"))title="Fonts";
        ui_text_box(fb,(EpdRect){112,79,s_view==FILE_VIEW_MOVE?450:456,66},34,s_view==FILE_VIEW_MOVE?"选择目标文件夹":s_image_picker && !strcmp(s_dir,"/sdcard") ? "选择图片" : title,EPD_DRAW_ALIGN_CENTER,false);
        char count[64];snprintf(count,sizeof(count),s_file_selecting?"已选 %u 项":"共 %u 项",s_file_selecting?file_selected_count():(unsigned)file_visible_count());
        ui_text_box(fb,(EpdRect){36,s_view==FILE_VIEW_MOVE?171:file_sort_button().y,370,s_view==FILE_VIEW_MOVE?38:46},21,count,EPD_DRAW_ALIGN_LEFT,false);
        for(int row=0;row<visible_rows();++row){
            int index=file_visible_index(s_page*visible_rows()+row);if(index<0)break;
            file_item_t *item=&s_files[index];EpdRect r=s_view==FILE_VIEW_MOVE?(EpdRect){36,214+row*88,612,88}:file_entry_rect(row);
            bool grid=s_file_grid&&s_view!=FILE_VIEW_MOVE;
            EpdRect tile = r;
            tile.y += 4;
            tile.height -= 8;
            ui_fill_round_rect(fb, tile, 18, item->selected ? UI_SURFACE_SHADE(0xd0) : 0xf0);
            if(grid)ui_draw_icon(fb,r.x+r.width/2,r.y+53,58,file_item_icon(item),0x30);
            else file_icon(fb,48,r.y+25,item);
            char name[128],author[128],detail[192],size[32];file_display_name(item,name,author);
            int width=grid?r.width-20:472;fit_name(name,grid?23:26,width);
            ui_text_box(fb,(EpdRect){grid?r.x+10:112,r.y+(grid?96:12),width,grid?54:42},grid?23:26,name,grid?EPD_DRAW_ALIGN_CENTER:EPD_DRAW_ALIGN_LEFT,false);
            file_detail(size,sizeof(size),item);
            if(s_file_query[0]){char parent[288];copy_utf8(parent,sizeof(parent),item->path);char *slash=strrchr(parent,'/');if(slash)*slash=0;
                const char *relative=parent;if(!strncmp(parent,s_search_root,strlen(s_search_root))){relative=parent+strlen(s_search_root);if(*relative=='/')++relative;}
                int used=snprintf(detail,sizeof(detail),"%s · ",size);
                if(used>=0&&(size_t)used<sizeof(detail))copy_utf8(detail+used,sizeof(detail)-(size_t)used,*relative?relative:"当前文件夹");
            }else if(author[0]&&!grid)snprintf(detail,sizeof(detail),"%s · %s",author,size);else copy_utf8(detail,sizeof(detail),size);
            fit_name(detail,18,width);ui_text_box(fb,(EpdRect){grid?r.x+10:112,r.y+(grid?163:57),width,28},18,detail,grid?EPD_DRAW_ALIGN_CENTER:EPD_DRAW_ALIGN_LEFT,false);
            int mx=grid?r.x+r.width-22:628,my=r.y+(grid?22:r.height/2);
            if(s_file_selecting){epd_draw_circle(mx,my,15,0x60,fb);if(item->selected)epd_fill_circle(mx,my,4,UI_GRAY_BLACK,fb);}
            else if(!grid)ui_draw_icon(fb,mx,my,23,UI_ICON_CHEVRON_RIGHT,0x30);
        }
        if(!file_visible_count())ui_text_box(fb,(EpdRect){52,450,580,100},26,s_message[0]?s_message:"此目录还没有文件",EPD_DRAW_ALIGN_CENTER,false);
        if(s_view==FILE_VIEW_MOVE){
            file_management_button(fb,file_action_rect(0),"取消移动",false);file_management_button(fb,file_action_rect(1),"移动到此处",false);
            if(s_message[0])ui_text_box(fb,(EpdRect){36,960,612,32},20,s_message,EPD_DRAW_ALIGN_CENTER,false);
        }
    } else {
        if (main_page_visible(ctx)) {
            ui_root_raw_draw(fb, &s_files_art);
        } else {
            for (unsigned step = 0; step < s_files_art.steps; ++step) draw_files_art(fb, 0, step);
        }
        draw_storage_summary(fb);
        for (int i = 0; i < 3; ++i) render_category_count(fb, i, s_category_folder[i]);
        s_counts_repaint = 0;
    }
    if(s_view==FILE_VIEW_LIST&&s_folder>=0){
        if (file_storage_root()) draw_file_capacity(fb);
        ui_draw_icon(fb,616,112,36,s_file_grid?UI_ICON_LIST:UI_ICON_LAYOUT_GRID,0x30);
        EpdRect search=file_search_rect();ui_fill_round_rect(fb,search,18,UI_SURFACE_SHADE(0xe8));
        ui_draw_icon(fb,66,search.y+32,28,UI_ICON_SEARCH,0x60);
        ui_text_box(fb,(EpdRect){96,search.y+8,492,48},24,s_file_query[0]?s_file_query:s_image_picker?"搜索图片":"搜索文件",EPD_DRAW_ALIGN_LEFT,false);
        if(s_file_query[0])ui_draw_icon(fb,620,search.y+32,24,UI_ICON_X,0x60);
        char label[48];snprintf(label,sizeof(label),"%s %s",s_file_sort==0?"名称":s_file_sort==1?"时间":"大小",s_file_desc?"↓":"↑");
        file_management_button(fb,file_sort_button(),label,false);
        if (!s_image_picker) file_management_button(fb,file_select_rect(),s_file_selecting?"取消":"选择",false);
        if(s_message[0])ui_text_box(fb,(EpdRect){36,984,612,22},17,s_message,EPD_DRAW_ALIGN_CENTER,false);
    }
    if(s_folder>=0)draw_file_pager(fb);
    files_navigation(fb);
}

static void render(app_ctx_t *ctx,uint8_t *fb) {
    bool previous=s_render_secondary;
    s_render_secondary=previous || !main_page_visible(ctx);
    render_content(ctx,fb);
    s_render_secondary=previous;
}

static int s_presented_file_view;
static bool s_presented_file_confirm;

static void refresh_entry_listing(void) {
    (void)file_counts_prepare();
    if (s_folder >= 0) scan_folder(s_folder);
    else {
        s_count = 0;
        s_page = 0;
        s_message[0] = 0;
    }
}

static void on_enter(app_ctx_t *ctx) {
    const bool resume_image = s_resume_image_folder;
    s_resume_image_folder = false;
    s_image_picker = resume_image ? s_image_return.picker : s_requested_image_picker;
    s_requested_image_picker = 0;
    s_presented_file_view = -1;
    s_presented_file_confirm = false;
    file_search_stop();s_file_query[0]=s_search_root[0]=0;
    s_file_selecting=s_batch_running=false;s_batch_count=0;
    (void)ctx;
    s_pager_pressed=UI_PAGER_NONE;s_pager_paint_pending=false;
    s_folder = resume_image ? s_image_return.folder : s_image_picker ? 3 : s_requested_folder;
    s_requested_folder = -1;
    s_view = FILE_VIEW_LIST;
    s_delete_confirm = false;
    copy_utf8(s_dir, sizeof(s_dir), resume_image ? s_image_return.dir :
              s_image_picker ? folder_root(1) : "/sdcard");
    if (resume_image) copy_utf8(s_file_query, sizeof(s_file_query), s_image_return.query);
    s_page = 0; s_scan_pending = true;
    const esp_err_t info_status=read_pico_sd_get_info(&s_sd);
    s_sd_mount_pending=info_status==ESP_ERR_NOT_FINISHED;
    s_summary_dirty = (EpdRect){0};
    s_space_poll_ms=ctx->now_ms;
    s_space_requested = s_space_waiting = false;
    s_sd_format_confirm = false;
    s_sd_notice[0] = 0;
    refresh_entry_listing();
    if (resume_image && !s_file_query[0] && s_image_return.page < file_pager_pages())
        s_page = s_image_return.page;
    // 已完成首帧目录扫描时不在下一拍重复统计并推整页；挂载/分配未完成仍沿原重试路径。
    // Do not repeat a completed first-frame scan and whole-page present on the next tick; retain mount/allocation retries.
    if(info_status!=ESP_ERR_NOT_FINISHED&&(s_folder<0||(s_files&&!read_pico_sd_space_busy())))s_scan_pending=false;
    s_book_action_active=s_book_action_path[0]!=0;
    if(s_book_action_active){
        struct stat st;memset(&s_selected,0,sizeof(s_selected));copy_utf8(s_selected.path,sizeof(s_selected.path),s_book_action_path);s_book_action_path[0]=0;
        if(stat(s_selected.path,&st)||!S_ISREG(st.st_mode)){s_book_action_active=false;return;}
        s_selected.size=st.st_size;s_selected.modified=st.st_mtime;s_folder=3;
        copy_utf8(s_dir,sizeof(s_dir),s_selected.path);char *slash=strrchr(s_dir,'/');if(slash)*slash=0;
        if(s_book_action_move)start_move();else editor_start();s_scan_pending=false;
    }

}
static void on_media_lost(app_ctx_t *ctx) {
    file_search_stop();s_file_query[0]=s_search_root[0]=0;
    s_batch_running=false;
    s_pager_pressed=UI_PAGER_NONE;s_pager_paint_pending=false;
    (void)ctx; ui_keyboard_end(); s_folder = s_image_picker ? 3 : -1; s_count = 0; s_scan_pending = false;
    if (s_image_picker) copy_utf8(s_dir, sizeof(s_dir), folder_root(1));
    s_view = FILE_VIEW_LIST; s_delete_confirm = false;
    (void)file_counts_prepare();
    read_pico_sd_get_info(&s_sd);
    s_sd_mount_pending = false;
    s_space_requested = s_space_waiting = false;
    s_summary_dirty = (EpdRect){0};
}
static void on_media_ready(app_ctx_t *ctx) {
    (void)ctx;
    s_scan_pending = true;
}
static app_redraw_t rename_paint(app_ctx_t *ctx, bool field);
static app_redraw_t file_capacity_tick(app_ctx_t *ctx) {
    if ((!s_space_requested && !s_space_waiting) || ctx->consumed || ctx->request_app ||
        ctx->request_return || ctx->now_ms < s_space_poll_ms || app_touch_input_pending(ctx))
        return APP_REDRAW_NONE;
    s_space_poll_ms = ctx->now_ms + 300;
    if (read_pico_sd_space_busy()) return APP_REDRAW_NONE;
    if (s_space_requested) {
        app_files_counts_pause();
        const bool covers = book_cover_jobs_quiesce(0);
        const bool avatar = ui_avatar_quiesce(0);
        if (!covers || !avatar) return APP_REDRAW_NONE;
        esp_err_t err = ESP_OK;
        // 流式 TF 字体先换到内建，FAT 扫描期间仍能绘制其他页面。
        // Release a streamed TF face before the capacity worker takes the FAT lock.
        if (!strncmp(ttf_font_path(), "/sdcard/", 8)) err = ttf_font_open_builtin();
        if (err == ESP_OK) err = read_pico_sd_start_space_refresh();
        s_space_waiting = read_pico_sd_space_busy();
        if (!s_space_waiting) {
            read_pico_sd_get_info(&s_sd);
            if (err == ESP_ERR_NOT_FINISHED && !storage_space_valid(&s_sd) &&
                s_sd.space_error == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
            if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) s_sd.space_error = err;
        }
        s_space_requested = false;
        if (s_space_waiting) return APP_REDRAW_NONE;
    } else {
        s_space_waiting = false;
        read_pico_sd_get_info(&s_sd);
    }
    draw_file_capacity(ctx->fb);
    s_summary_dirty = file_capacity_rect();
    return APP_REDRAW_AREA;
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (file_storage_root()) {
        const app_redraw_t redraw = file_capacity_tick(ctx);
        if (redraw != APP_REDRAW_NONE) return redraw;
    } else s_space_requested = false;
    if (read_pico_sd_space_busy()) return APP_REDRAW_NONE;
    if(s_book_action_active&&(s_view==FILE_VIEW_LIST||s_view==FILE_VIEW_ACTIONS)){
        extern const app_desc_t app_book;s_book_action_active=false;ctx->request_app=&app_book;return APP_REDRAW_NONE;
    }

    if(s_batch_running)return file_batch_tick();
    if (s_view == FILE_VIEW_RENAME || s_view == FILE_VIEW_SEARCH) {
        if (ctx->consumed) return APP_REDRAW_NONE;
        bool held = !ctx->released && ctx->touch && ctx->touch->touched && ctx->touch->count == 1;
        if (ui_keyboard_hold_tick(held, ctx->touch ? ctx->touch->x : 0,
            ctx->touch ? ctx->touch->y : 0, ctx->now_ms) == UI_KEYBOARD_CHANGED) return rename_paint(ctx, false);
        return ui_keyboard_idle_tick(ctx->touch && ctx->touch->touched, ctx->now_ms) == UI_KEYBOARD_CHANGED
            ? rename_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if(s_file_search&&s_view==FILE_VIEW_LIST&&!ctx->consumed&&!(ctx->touch&&ctx->touch->touched)){
        file_search_step(s_file_search,24);file_search_stats_t stats=file_search_stats(s_file_search);
        s_search_matches=s_image_picker?(unsigned)s_count:stats.matched;
        s_search_errors=stats.errors;file_search_notice(stats.done);
        if(stats.done){file_search_stop();qsort(s_files,s_count,sizeof(*s_files),compare_files);}
        if(stats.done||ctx->now_ms-s_search_painted_ms>=500){s_search_painted_ms=ctx->now_ms;return APP_REDRAW_PAGE;}
        return APP_REDRAW_NONE;
    }
    if (!s_scan_pending) {
        if (s_view == FILE_VIEW_LIST && !s_file_selecting && !ctx->consumed) {
            app_files_counts_poll(ctx);
            if (s_folder < 0 && s_counts_repaint && !app_touch_input_pending(ctx)) {
                int folder = (s_counts_repaint & 1u) ? 0 : (s_counts_repaint & 2u) ? 1 : 2;
                s_counts_repaint &= ~(1u << folder);
                const int index = folder ? 3 - folder : 0;
                s_summary_dirty = file_category_count_rect(index);
                ui_fill_rect_fast(s_summary_dirty, ui_contrast_gray(ui_main_module_gray()), ctx->fb);
                render_category_count(ctx->fb, index, folder);
                return APP_REDRAW_AREA;
            }
        }
        return APP_REDRAW_NONE;
    }
    if (ctx->consumed || ctx->request_app || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    s_sd_mount_pending = read_pico_sd_get_info(&s_sd) == ESP_ERR_NOT_FINISHED;
    if (s_sd_mount_pending) return APP_REDRAW_NONE;
    s_scan_pending = false;
    s_space_poll_ms=ctx->now_ms;
    refresh_entry_listing();
    if (s_view == FILE_VIEW_LIST && s_folder < 0) {
        draw_storage_summary(ctx->fb);
        s_summary_dirty = storage_card_rect();
        return APP_REDRAW_AREA;
    }
    return APP_REDRAW_PAGE;
}

static const char *file_gallery_path(size_t index) {
    if (index >= (size_t)s_count || s_files[index].is_dir || !file_matches((int)index) ||
        !supported(1, file_item_name(&s_files[index]))) return NULL;
    return s_files[index].path;
}

static app_redraw_t open_selected(app_ctx_t *ctx) {
    const char *ext = strrchr(file_item_name(&s_selected), '.');
    if (!ext) { snprintf(s_message, sizeof(s_message), "没有可用的打开方式"); return APP_REDRAW_PAGE; }
    if (supported(1, file_item_name(&s_selected))) {
        extern const app_desc_t app_image;
        if (app_image_request_gallery(s_selected.path, s_image_picker, (size_t)s_count, file_gallery_path)) {
            s_image_return.folder = s_folder;
            s_image_return.page = s_page;
            s_image_return.picker = s_image_picker;
            copy_utf8(s_image_return.dir, sizeof(s_image_return.dir), s_dir);
            copy_utf8(s_image_return.query, sizeof(s_image_return.query), s_file_query);
            ctx->request_app = &app_image;
        } else snprintf(s_message, sizeof(s_message), "无法打开图片，请重试");
    } else if (s_image_picker) {
        snprintf(s_message, sizeof(s_message), "请选择图片");
    } else if (!strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt") ||
               !strcasecmp(ext, ".mobi") || !strcasecmp(ext, ".azw3") ||
               !strcasecmp(ext, ".fb2")) {
        extern const app_desc_t app_book;
        if (app_book_request_open(s_selected.path)) ctx->request_app = &app_book;
    } else if (is_font_extension(ext)) {
        const esp_err_t status = app_font_select_system(s_selected.path, ctx->hl);
        snprintf(s_message, sizeof(s_message), "%s",
                 status == ESP_OK ? "已保存到机身并设为系统字体" : app_font_import_error(status));
        return APP_REDRAW_FULL;
    } else snprintf(s_message, sizeof(s_message), "没有可用的打开方式");
    return ctx->request_app ? APP_REDRAW_NONE : APP_REDRAW_PAGE;
}

static void delete_selected(void) {
    file_search_stop();
    char old_path[288]; copy_utf8(old_path, sizeof(old_path), s_selected.path);
    app_files_counts_changed();
    esp_err_t err = file_tree_delete(old_path, file_deleted, NULL);
    if (err != ESP_OK) {
        s_delete_confirm = false;
        repair_deleted_directories();
        book_store_notify_changed();
        rescan_current();
        snprintf(s_message, sizeof(s_message), "删除未完成，请检查 TF 卡");
        return;
    }
    repair_deleted_directories();
    book_store_notify_changed();
    s_view = FILE_VIEW_LIST; s_delete_confirm = false;
    rescan_current();
    snprintf(s_message, sizeof(s_message), s_selected.is_dir ? "文件夹已删除" : "文件已删除");
}

static app_redraw_t save_rename(void) {
    if (ui_keyboard_pending()) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "请先选择候选字");
        return APP_REDRAW_PAGE;
    }
    char *start = s_editor;
    while (*start == ' ') ++start;
    if (start != s_editor) memmove(s_editor, start, strlen(start) + 1);
    size_t len = strlen(s_editor);
    while (len && (s_editor[len - 1] == ' ' || s_editor[len - 1] == '.')) s_editor[--len] = 0;
    if (!len || strchr(s_editor, '/') || strchr(s_editor, '\\') || strchr(s_editor, ':')) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "请输入有效文件名");
        return APP_REDRAW_PAGE;
    }
    char name[288], destination[288];
    if (snprintf(name, sizeof(name), "%s%s", s_editor, s_editor_ext) >= sizeof(name) ||
        !sibling_path(name, destination)) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "文件名过长");
        return APP_REDRAW_PAGE;
    }
    if (!strcmp(destination, s_selected.path)) { s_view = FILE_VIEW_ACTIONS; return APP_REDRAW_PAGE; }
    struct stat existing;
    if (stat(destination, &existing) == 0) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "同名文件已经存在");
        return APP_REDRAW_PAGE;
    }
    char old_path[288]; copy_utf8(old_path, sizeof(old_path), s_selected.path);
    if (!moved_settings_fit(old_path, destination)) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "设置路径过长");
        return APP_REDRAW_PAGE;
    }
    file_search_stop();
    char previous_last[BOOK_STORE_PATH_MAX]={0};
    bool had_last=book_progress_last_path(previous_last,sizeof(previous_last));
    app_files_counts_changed();
    if (file_tree_move(old_path, destination) != ESP_OK) {
        snprintf(s_editor_notice, sizeof(s_editor_notice), "重命名失败，请检查 TF 卡");
        return APP_REDRAW_PAGE;
    }
    if(!notify_moved_tree(old_path,destination,0)){
        if(!s_selected.is_dir&&file_tree_move(destination,old_path)==ESP_OK){
            if(had_last)(void)book_progress_set_last_path(previous_last);
            snprintf(s_editor_notice,sizeof(s_editor_notice),"%s",s_book_move_error==BOOK_PROGRESS_MOVE_CONFLICT?"目标有旧进度，文件已还原，请换个名称":"记录保存失败，文件已还原，请重试");return APP_REDRAW_PAGE;
        }
        snprintf(s_editor_notice,sizeof(s_editor_notice),"文件已改名，记录迁移失败，请保留原进度");return APP_REDRAW_PAGE;
    }
    sync_moved_settings(old_path,destination);
    book_store_notify_changed();
    copy_utf8(s_selected.path, sizeof(s_selected.path), destination);
    s_view = FILE_VIEW_ACTIONS;
    ui_keyboard_end();
    snprintf(s_message, sizeof(s_message), "重命名完成");
    return APP_REDRAW_PAGE;
}

static app_redraw_t action_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    const int y=(int)ev->y0-file_sheet_offset();
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (y < 430 || (ev->x0 >= 596 && y < 510) || y >= 918) {
        s_view = FILE_VIEW_LIST; s_delete_confirm = false; rescan_current(); return APP_REDRAW_PAGE;
    }
    if (s_delete_confirm) {
        if (y >= 788 && y < 864) {
            if (ev->x0 < 342) s_delete_confirm = false;
            else delete_selected();
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (y >= 648 && y < 870) {
        int action = (y >= 770 ? 2 : 0) + (ev->x0 >= 352 ? 1 : 0);
        if (action == 0) editor_start();
        else if (action == 1) {
            char copied[128] = {0};
            esp_err_t err = copy_selected_item(copied);
            if (err == ESP_OK) snprintf(s_message, sizeof(s_message), "已复制：%.74s", copied);
            else snprintf(s_message, sizeof(s_message), err == ESP_ERR_NO_MEM ? "内存不足，复制失败" : "复制失败，请检查空间");
        } else if (action == 2) start_move();
        else { s_delete_confirm = true; s_message[0] = 0; }
        return ctx->request_app ? APP_REDRAW_NONE : APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static ui_keyboard_update_t s_input_update;
static app_redraw_t rename_paint(app_ctx_t *ctx, bool field) {
    ui_keyboard_update_t update = ui_keyboard_update(ctx->fb, UI_SYSTEM_KEYBOARD_TOP, (EpdRect){36, 242, 612, 82}, 29, false, s_view == FILE_VIEW_RENAME ? s_editor_ext : NULL, field);
    s_input_update = update;
    return ui_keyboard_update_pending(&update) ? APP_REDRAW_AREA : APP_REDRAW_NONE;
}
static bool files_present(app_ctx_t *ctx, app_redraw_t redraw) {
#if KIIKO_S31_SINGLE_READER
    if (redraw == APP_REDRAW_PAGE && display_main_root_switch_active()) {
        const EpdRect modules = {0, 174, UI_LOCK_WIDTH, UI_FILES_TRANSFER_TOP + 408 - 174};
        display_main_transition_gray_bands(&modules, 1);
    }
#endif
    if (s_summary_dirty.width) {
        const EpdRect area = s_summary_dirty;
        s_summary_dirty = (EpdRect){0};
        if (redraw == APP_REDRAW_AREA && (s_folder < 0 || file_storage_root()) &&
            s_view == FILE_VIEW_LIST && !ctx->request_app) {
            const enum EpdDrawError result = area.y == storage_card_rect().y
                ? update_display_ui_control(ctx->hl, area)
                : update_display_ui_surface(ctx->hl, area);
            guard_draw_result(ctx->hl, result);
            return true;
        }
    }
    if ((redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL) && !ctx->request_app) {
        const bool had_keyboard = s_presented_file_view == FILE_VIEW_RENAME || s_presented_file_view == FILE_VIEW_SEARCH;
        const bool keyboard = s_view == FILE_VIEW_RENAME || s_view == FILE_VIEW_SEARCH;
        const bool had_sort = s_presented_file_view == FILE_VIEW_SORT;
        const bool had_menu = had_sort || s_presented_file_view == FILE_VIEW_ACTIONS;
        const bool menu = s_view == FILE_VIEW_SORT || s_view == FILE_VIEW_ACTIONS;
        const bool confirm = (s_view == FILE_VIEW_ACTIONS && s_delete_confirm) || s_view == FILE_VIEW_BATCH_DELETE;
        const bool known = s_presented_file_view >= 0;
        const bool keyboard_changed = had_keyboard != keyboard;
        const bool confirmation_changed = s_presented_file_confirm != confirm;
        const bool animate = known && (keyboard_changed ||
            (redraw == APP_REDRAW_PAGE && (had_menu != menu || confirmation_changed)));
        s_presented_file_view = s_view;
        s_presented_file_confirm = confirm;
        if (animate && !display_main_root_switch_active()) {
            display_main_transition_cancel();
            render(ctx, ctx->fb);
            const bool opening = keyboard_changed ? keyboard : confirmation_changed ? confirm : menu;
            const EpdRect area = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
            const e0470_turn_dir_t from_bottom = opening ? E0470_TURN_BTT : E0470_TURN_TTB;
            const e0470_turn_dir_t from_top = opening ? E0470_TURN_TTB : E0470_TURN_BTT;
            const bool sort = !keyboard_changed && (s_view == FILE_VIEW_SORT || had_sort);
            guard_draw_result(ctx->hl, update_display_main_turn(ctx->hl, area, sort ? from_top : from_bottom));
            return true;
        }
    }
    bool pager=s_pager_paint_pending;s_pager_paint_pending=false;
    if(pager&&redraw==APP_REDRAW_AREA&&!ctx->request_app&&
        (s_view==FILE_VIEW_LIST||s_view==FILE_VIEW_MOVE)){
        guard_draw_result(ctx->hl, update_display_ui_control(ctx->hl, file_pager_area()));
        return true;
    }
    if (redraw != APP_REDRAW_AREA || (s_view != FILE_VIEW_RENAME && s_view != FILE_VIEW_SEARCH)) return false;
    if (!ui_keyboard_update_pending(&s_input_update)) return false;
    ui_keyboard_present(ctx->hl, &s_input_update);
    return true;
}
static app_redraw_t rename_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type == UI_GESTURE_PRESS)
        return ui_keyboard_press(ev->x0, ev->y0, UI_SYSTEM_KEYBOARD_TOP, ctx->now_ms) ? rename_paint(ctx, false) : APP_REDRAW_NONE;
    bool feedback = ev->type != UI_GESTURE_LONG_PRESS && ui_keyboard_release();
    if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R) {
        bool page = ui_keyboard_page(ev->type == UI_GESTURE_SWIPE_L ? 1 : -1);
        return (page || feedback) ? rename_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if (ev->type != UI_GESTURE_TAP) return feedback ? rename_paint(ctx, false) : APP_REDRAW_NONE;
    int x = ev->x0, y = ev->y0;
    if (y < 160 && x < 160) { ui_keyboard_end(); s_view = FILE_VIEW_ACTIONS; return APP_REDRAW_PAGE; }
    if (y < 160 && x > 510) return save_rename();
    if (ui_keyboard_field_tap(&s_editor_input, (EpdRect){36, 242, 612, 82}, 29,
                          false, s_editor_ext, x, y)) return rename_paint(ctx, true);
    ui_keyboard_result_t result = ui_keyboard_tap(x, y, UI_SYSTEM_KEYBOARD_TOP, esp_timer_get_time() / 1000);
    if (result == UI_KEYBOARD_DONE) return save_rename();
    return result == UI_KEYBOARD_CHANGED ? rename_paint(ctx, false) : APP_REDRAW_NONE;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if(s_batch_running)return APP_REDRAW_NONE;
    if (file_storage_root() && ui_rect_hit(file_capacity_rect(), ev->x0, ev->y0)) {
        if (ev->type != UI_GESTURE_TAP || !s_sd.mounted || s_space_requested || s_space_waiting ||
            read_pico_sd_space_busy() || !ui_rect_hit(file_capacity_rect(), ev->x, ev->y)) return APP_REDRAW_NONE;
        app_files_counts_changed();
        read_pico_sd_invalidate_space();
        s_space_requested = true;
        s_space_poll_ms = ctx->now_ms;
        draw_file_capacity(ctx->fb);
        s_summary_dirty = file_capacity_rect();
        return APP_REDRAW_AREA;
    }
    if (file_page_keys_visible() && ev->type == UI_GESTURE_TAP) {
        const int key = ui_nav_page_key_hit(ev->x0, ev->y0);
        if (key >= 0 && key == ui_nav_page_key_hit(ev->x, ev->y)) return on_key(ctx, key);
    }
    if(s_view==FILE_VIEW_SEARCH){
        if(ev->type==UI_GESTURE_TAP&&ev->y0<160){
            if(ev->x0>510)return file_search_apply();
            ui_keyboard_end();s_view=FILE_VIEW_LIST;return APP_REDRAW_FULL;
        }
        if(ev->type==UI_GESTURE_TAP&&ui_rect_hit((EpdRect){36,458,180,66},ev->x0,ev->y0)){
            ui_keyboard_clear();return rename_paint(ctx,true);
        }
        if(ev->type==UI_GESTURE_TAP&&ev->y0>=160&&ev->y0<UI_SYSTEM_KEYBOARD_TOP){
            if(ui_keyboard_field_tap(&s_editor_input,(EpdRect){36,242,612,82},29,false,NULL,ev->x0,ev->y0))return rename_paint(ctx,true);
            return APP_REDRAW_NONE;
        }
        if(ev->type==UI_GESTURE_TAP){
            bool feedback=ui_keyboard_release();ui_keyboard_result_t result=ui_keyboard_tap(ev->x0,ev->y0,UI_SYSTEM_KEYBOARD_TOP,ctx->now_ms);
            if(result==UI_KEYBOARD_DONE)return file_search_apply();
            return result==UI_KEYBOARD_CHANGED||feedback?rename_paint(ctx,false):APP_REDRAW_NONE;
        }
        return rename_gesture(ctx,ev);
    }
    if(s_view==FILE_VIEW_DIR_OPTIONS){
        if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
        for(int i=0;i<3;++i)if(ui_rect_hit((EpdRect){60,490+i*100,564,76},ev->x0,ev->y0)){
            if(i<2){
                if(!strcmp(s_dir,"/sdcard"))snprintf(s_message,sizeof(s_message),"请先进入 TF 卡内的文件夹");
                else if(i==0){if(app_settings_set_books_dir(s_dir)){book_store_notify_changed();snprintf(s_message,sizeof(s_message),"已设为书籍目录");}else snprintf(s_message,sizeof(s_message),"保存失败，请重试");}
                else {if(app_settings_set_fonts_dir(s_dir)){ttf_font_scan();snprintf(s_message,sizeof(s_message),"已设为字体目录");}else snprintf(s_message,sizeof(s_message),"保存失败，请重试");}
                (void)file_counts_prepare();
            }
            s_view=FILE_VIEW_LIST;return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if(s_view==FILE_VIEW_SORT){
        if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
        if(!ui_rect_hit((EpdRect){36,230,612,710},ev->x0,ev->y0)||ui_rect_hit(file_sort_rect(5),ev->x0,ev->y0))s_view=FILE_VIEW_LIST;
        else for(int i=0;i<5;++i)if(ui_rect_hit(file_sort_rect(i),ev->x0,ev->y0)){
            if(i<3)s_file_sort=i;else s_file_desc=i==4;
            qsort(s_files,s_count,sizeof(*s_files),compare_files);s_page=0;break;
        }
        return APP_REDRAW_PAGE;
    }
    if(s_view==FILE_VIEW_BATCH_DELETE){
        if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
        if(ui_rect_hit((EpdRect){354,760,270,76},ev->x0,ev->y0)){
            if(file_batch_prepare())(void)file_batch_begin(false);
            if(!s_batch_running)s_view=FILE_VIEW_LIST;
        }else s_view=FILE_VIEW_LIST;
        return APP_REDRAW_PAGE;
    }
    if(s_view==FILE_VIEW_LIST&&s_folder>=0&&ev->type==UI_GESTURE_TAP){
        if(ui_rect_hit(file_layout_rect(),ev->x0,ev->y0)){s_file_grid=!s_file_grid;s_page=0;return APP_REDRAW_FULL;}
        if(ui_rect_hit(file_search_rect(),ev->x0,ev->y0)){
            if(s_file_query[0]&&ev->x0>=592)return file_search_clear();
            copy_utf8(s_query_draft,sizeof(s_query_draft),s_file_query);s_editor_ext[0]=0;
            ui_text_edit_init(&s_editor_input,s_query_draft,sizeof(s_query_draft));ui_keyboard_begin(&s_editor_input,false);
            s_view=FILE_VIEW_SEARCH;return APP_REDRAW_FULL;
        }
        if(!s_image_picker && ui_rect_hit(file_select_rect(),ev->x0,ev->y0)){
            s_file_selecting=!s_file_selecting;s_batch_count=0;
            for(int i=0;i<s_count;++i)s_files[i].selected=false;
            return APP_REDRAW_FULL;
        }
        if(ui_rect_hit(file_sort_button(),ev->x0,ev->y0)){s_view=FILE_VIEW_SORT;return APP_REDRAW_PAGE;}
        if(s_file_selecting&&ev->y0>=1096){
            if(ui_rect_hit(ui_files_batch_rect(3),ev->x0,ev->y0)){s_file_selecting=false;s_batch_count=0;for(int i=0;i<s_count;++i)s_files[i].selected=false;return APP_REDRAW_FULL;}
            if(ui_rect_hit(ui_files_batch_rect(0),ev->x0,ev->y0)){
                file_select_page();return APP_REDRAW_PAGE;
            }

            if(ui_rect_hit(file_batch_button(0),ev->x0,ev->y0)&&file_batch_prepare()){
                s_batch_move=true;start_move();
            }else if(ui_rect_hit(file_batch_button(1),ev->x0,ev->y0)&&file_selected_count())s_view=FILE_VIEW_BATCH_DELETE;
            return APP_REDRAW_PAGE;
        }
    }

    app_redraw_t pager;
    if(file_pager_event(ctx,ev,&pager))return pager;
    if (s_view == FILE_VIEW_ACTIONS) return action_gesture(ctx, ev);
    if (s_view == FILE_VIEW_RENAME) return rename_gesture(ctx, ev);
    if (s_view == FILE_VIEW_MOVE) {
        if (ev->type == UI_GESTURE_SWIPE_L && (s_page + 1) * visible_rows() < file_visible_count()) {
            ++s_page; return APP_REDRAW_PAGE;
        }
        if (ev->type == UI_GESTURE_SWIPE_R && s_page > 0) { --s_page; return APP_REDRAW_PAGE; }
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        if (ev->y0 < 185) {
            if (strcmp(s_dir, "/sdcard")) {
                char *slash = strrchr(s_dir, '/'); if (slash) *slash = 0;
                scan_folder(3);
            } else leave_move(false);
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit(file_action_rect(0),ev->x0,ev->y0) || ui_rect_hit(file_action_rect(1),ev->x0,ev->y0)) {
            if (ev->x0 < 342) leave_move(false);
            else if(s_batch_count&&s_batch_move){(void)file_batch_begin(true);return APP_REDRAW_PAGE;}
            else return move_selected();
            return APP_REDRAW_PAGE;
        }
        int row = (ev->y0 - 214) / 88;
        int index = s_page * visible_rows() + row;
        if (ev->y0 >= 214 && row >= 0 && row < visible_rows() && index >= 0 && index < s_count) {
            copy_utf8(s_dir, sizeof(s_dir), s_files[index].path);
            scan_folder(3);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_SWIPE_L && s_folder >= 0 && (s_page + 1) * visible_rows() < file_visible_count()) { ++s_page; return APP_REDRAW_PAGE; }
    if (ev->type == UI_GESTURE_SWIPE_R && s_folder >= 0 && s_page > 0) { --s_page; return APP_REDRAW_PAGE; }
    if (ev->type != UI_GESTURE_TAP && ev->type != UI_GESTURE_LONG_PRESS) return APP_REDRAW_NONE;
    bool long_press = ev->type == UI_GESTURE_LONG_PRESS;
    if (s_image_picker && long_press) return APP_REDRAW_NONE;
    if(long_press&&s_folder==3&&ev->y0>=79&&ev->y0<145){s_view=FILE_VIEW_DIR_OPTIONS;return APP_REDRAW_PAGE;}
    if (long_press && ev->y0 < (s_folder >= 0 ? file_list_top() : UI_LOCK_HEIGHT)) return APP_REDRAW_NONE;
    int tab = s_file_selecting ? -1 : files_nav_hit(ev->x0, ev->y0);
    if (!long_press && tab >= 0) { ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
    if (s_folder >= 0) {
        if (!long_press && ev->y0 < 185) {
            if (s_image_picker) return on_key(ctx, UI_KEY_2);
            if(s_file_query[0]&&!s_file_selecting)return file_search_clear();
            if(s_file_selecting){s_file_selecting=false;s_batch_count=0;for(int i=0;i<s_count;++i)s_files[i].selected=false;return APP_REDRAW_FULL;}
            if (s_folder == 3 && strcmp(s_dir, "/sdcard")) {
                char *slash = strrchr(s_dir, '/'); if (slash) *slash = 0;
                scan_folder(3);
            } else s_folder = -1;
            return APP_REDRAW_PAGE;
        }
        int row = file_entry_hit(ev->x0,ev->y0);
        int index = row<0?-1:file_visible_index(s_page * visible_rows() + row);
        if (ev->y0 >= file_list_top() && row >= 0 && row < visible_rows() && index >= 0 && index < s_count) {
            if(long_press){
                if(s_file_selecting&&s_files[index].selected&&file_selected_count()==1){s_selected=s_files[index];s_view=FILE_VIEW_ACTIONS;s_delete_confirm=false;s_message[0]=0;return APP_REDRAW_PAGE;}
                s_file_selecting=true;s_batch_count=0;s_files[index].selected=true;return APP_REDRAW_FULL;
            }
            if(s_file_selecting){s_files[index].selected=!s_files[index].selected;s_batch_count=0;return APP_REDRAW_PAGE;}
            if (s_files[index].is_dir) {
                file_search_stop();s_file_query[0]=s_search_root[0]=0;s_folder=3;
                if (strlen(s_files[index].path) >= sizeof(s_dir)) {
                    snprintf(s_message, sizeof(s_message), "目录路径过长"); return APP_REDRAW_PAGE;
                }
                snprintf(s_dir, sizeof(s_dir), "%s", s_files[index].path);
                scan_folder(3);
                return APP_REDRAW_PAGE;
            }
            s_selected = s_files[index];
            return open_selected(ctx);
        }
        return APP_REDRAW_NONE;
    }
    // 存储卡卡片：只有"卡在但读不了"时响应，点第一次问、点第二次格。
    // The storage card answers only when the card is present but unreadable: the first tap asks,
    // the second one formats.
    if (!long_press && sd_needs_format() && ui_rect_hit(storage_card_rect(), ev->x0, ev->y0)) {
        if (!s_sd_format_confirm) {
            s_sd_format_confirm = true;
            s_sd_notice[0] = 0;
        } else {
            s_sd_format_confirm = false;
            snprintf(s_sd_notice, sizeof(s_sd_notice), "正在格式化…");
            esp_err_t err = (book_cover_jobs_quiesce(2000) && ui_avatar_quiesce(2000)) ? read_pico_sd_format() : ESP_ERR_NOT_FINISHED;
            read_pico_sd_get_info(&s_sd);
            if (err == ESP_OK) {
                app_files_counts_changed();
                s_sd_notice[0] = 0;
                s_scan_pending = true;
            } else {
                snprintf(s_sd_notice, sizeof(s_sd_notice), "格式化失败：%s", esp_err_to_name(err));
            }
        }
        return APP_REDRAW_PAGE;
    }
    // 点别处就撤销确认，免得提示一直停在"再点一次"。
    // A tap elsewhere cancels the confirmation, so the prompt does not stay armed.
    bool format_cancelled = !long_press && s_sd_format_confirm;
    if (format_cancelled) {
        s_sd_format_confirm = false;
        s_sd_notice[0] = 0;
    }
    for (int i = 0; !long_press && i < 4; ++i) if (ui_rect_hit(home_transfer_rect(i), ev->x0, ev->y0)) {
        if(i==3){
            extern const app_desc_t app_cloud_sync;
            ctx->request_app=&app_cloud_sync;return APP_REDRAW_NONE;
        }
        extern const app_desc_t app_transfer;
        if (i == 0) app_transfer_request_wifi_upload();
        else if (i == 1) app_transfer_request_hotspot_start();
        else app_transfer_request_usb_start();
        ctx->request_app = &app_transfer;
        return APP_REDRAW_NONE;
    }
    if (!long_press && s_sd.mounted && ui_rect_hit(storage_card_rect(), ev->x0, ev->y0)) {
        s_folder = 3;
        copy_utf8(s_dir, sizeof(s_dir), "/sdcard");
        scan_folder(s_folder);
        return APP_REDRAW_PAGE;
    }
    for(int i=0;!long_press&&i<3;++i)if(ui_rect_hit(ui_files_category_rect(i),ev->x0,ev->y0)){
        const int folders[]={0,2,1};s_folder=folders[i];s_file_selecting=false;s_batch_count=0;scan_folder(s_folder);return APP_REDRAW_PAGE;
    }
    return format_cancelled ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if(s_batch_running)return APP_REDRAW_NONE;
    const bool paged = s_view == FILE_VIEW_MOVE || (s_view == FILE_VIEW_LIST && s_folder >= 0);
    if (paged && (key == UI_KEY_1 || key == UI_KEY_3)) {
        if (s_scan_pending) return APP_REDRAW_NONE;
        const int next = ui_nav_page_key_step(key, s_page, file_pager_pages());
        if (next == s_page) return APP_REDRAW_NONE;
        s_page = next;
        return APP_REDRAW_PAGE;
    }
    if(s_view==FILE_VIEW_SEARCH){ui_keyboard_end();s_view=FILE_VIEW_LIST;return APP_REDRAW_FULL;}
    if(s_view==FILE_VIEW_SORT||s_view==FILE_VIEW_BATCH_DELETE){s_view=FILE_VIEW_LIST;return APP_REDRAW_PAGE;}
    if(s_file_selecting&&s_view==FILE_VIEW_LIST){s_file_selecting=false;s_batch_count=0;for(int i=0;i<s_count;++i)s_files[i].selected=false;return APP_REDRAW_FULL;}

    s_sd_format_confirm=false;
    if (s_view == FILE_VIEW_MOVE) {
        if (strcmp(s_dir, "/sdcard")) {
            char *slash = strrchr(s_dir, '/');
            if (slash) *slash = 0;
            scan_folder(3);
        } else leave_move(false);
        return APP_REDRAW_PAGE;
    }
    if (!paged && key == UI_KEY_2) { ui_nav_request(ctx, 0); return APP_REDRAW_NONE; }
    if (s_view == FILE_VIEW_RENAME || s_view == FILE_VIEW_SEARCH) { ui_keyboard_end(); s_view = FILE_VIEW_ACTIONS; return APP_REDRAW_PAGE; }
    if (s_view == FILE_VIEW_ACTIONS) {
        s_view = FILE_VIEW_LIST; s_delete_confirm = false; rescan_current(); return APP_REDRAW_PAGE;
    }
    if (s_folder >= 0) {
        if(s_file_query[0])return file_search_clear();
        if (s_image_picker && !strcmp(s_dir, "/sdcard")) {
            extern const app_desc_t app_device_settings;
            app_device_settings_resume_lock_style();
            ctx->request_app = &app_device_settings;
            return APP_REDRAW_NONE;
        }
        if (s_folder == 3 && strcmp(s_dir, "/sdcard")) {
            char *slash = strrchr(s_dir, '/'); if (slash) *slash = 0;
            scan_folder(3);
        } else s_folder = -1;
        return APP_REDRAW_PAGE;
    }
    ui_nav_request(ctx, 0);
    return APP_REDRAW_NONE;
}
static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }
static bool files_navigation_visible(app_ctx_t *ctx){return !ui_keyboard_visible() && main_page_visible(ctx);}
#if KIIKO_BOARD_METALIO47
// 自有操作栏保留与主底栏相同的灰底，但刷新不再裁掉这块区域。/ Preserve gray action-bar fill while allowing the whole bottom to refresh.
static bool files_custom_footer_gray(app_ctx_t *ctx){(void)ctx;return main_page_visible(ctx)||s_file_grid||(s_file_selecting&&s_view==FILE_VIEW_LIST);}
#endif
static bool files_navigation_enabled(app_ctx_t *ctx){(void)ctx;return !s_file_selecting&&!s_batch_running&&s_view==FILE_VIEW_LIST;}
static bool main_page_visible(app_ctx_t *ctx) {
    (void)ctx;
    return !s_file_selecting && s_view == FILE_VIEW_LIST && s_folder < 0 && !strcmp(s_dir, "/sdcard") && !s_delete_confirm;
}
static void files_before_lock(app_ctx_t *ctx) {
    if(s_file_search){file_search_stop();s_scan_pending=true;}
    app_files_counts_pause();
    (void)ctx;s_pager_pressed=UI_PAGER_NONE;s_pager_paint_pending=false;
    if(s_batch_running){
        s_batch_running=false;
        if(s_batch_move){s_folder=s_move_origin_folder;copy_utf8(s_dir,sizeof(s_dir),s_move_origin_dir);}
        s_view=FILE_VIEW_LIST;s_file_selecting=true;s_scan_pending=true;
    }
}
static void files_exit(app_ctx_t *ctx) { files_before_lock(ctx);file_search_stop(); ui_keyboard_end();s_batch_running=s_file_selecting=false;s_batch_count=0;free(s_batch);s_batch=NULL;free(s_files);s_files=NULL; }

const app_desc_t app_files = {
    .binary_ui = false,
    .title = "文件管理 Files", .detail = "TF 卡文件与传输", .enter_full = false,
    .owns_keys = true, .menu_handle_enabled = no_menu_handle,
    .main_page_visible = main_page_visible,
    .persistent_navigation=true,.white_child_transition=true,.navigation_enabled=files_navigation_enabled,.navigation_visible=files_navigation_visible,
    .on_enter = on_enter, .on_media_lost = on_media_lost, .on_media_ready = on_media_ready,
    .on_exit = files_exit, .on_before_lock=files_before_lock, .render = render, .on_tick = on_tick,
    .on_gesture = on_gesture, .on_key = on_key, .present = files_present,
};
