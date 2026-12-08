#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""中文：阅读百分比、退出保存和首页实际读取一致，读错不回零。
English: Exercise the real reader percentage/save and Home reload across forward/backward progress and read failures.
"""
from pathlib import Path
import subprocess
import tempfile
from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
reader = ROOT/'boards/pico/src/main/apps/app_book.c'
home = ROOT/'boards/pico/src/main/apps/app_dashboard.c'
unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include "book_policy.h"
typedef int esp_err_t;
enum {ESP_OK,ESP_ERR_NVS_NOT_FOUND,ESP_FAIL};
typedef struct {uint32_t file_size;uint16_t chapter;uint32_t byte_off;uint8_t px,pct;uint32_t last_open_s;} book_progress_t;
typedef struct pending_progress {char path[288];book_progress_t value;bool dirty,progress_saved,internally_saved;struct pending_progress *next;}pending_progress_t;
static pending_progress_t pending,*s_pending=&pending;
static const char *s_text="body",*s_path="/book.txt";
static const char *const older[]={"/second.txt","/third.txt","/fourth.txt","/fifth.txt","/sixth.txt"};
static size_t s_page,s_chapter,s_text_len=1000,s_part_base,s_part_begin,s_part_end;
static size_t s_jump_offset=SIZE_MAX,s_jump_page;
static bool s_part_more,s_save_failed,s_chapter_display_pending;
static int s_px=48;
static unsigned s_unsaved;
static bool s_save_due;static uint8_t s_save_due_turns;
static int64_t s_size_save_after_ms;
static uint32_t s_file_size=1000;
static book_progress_t stored;
static int load_error,stat_error;
static unsigned loads;
static size_t book_layout_page_start_offset(size_t page){return page*10;}
static size_t book_layout_page_count(void){return 100;}
static size_t book_chapter_count(void){return 1;}
static uint32_t book_total_bytes(void){return 1000;}
static uint32_t book_chapter_byte_offset(size_t chapter){(void)chapter;return 0;}
static void reader_current_chapter(char *out,size_t cap){snprintf(out,cap,"Chapter");}
static void book_ticket_note_position(const char *path,const book_progress_t *p,const char *chapter,bool saved){(void)path;(void)chapter;assert(saved&&p->pct==stored.pct);}
static bool pending_flush(pending_progress_t *p){stored=p->value;p->dirty=false;p->progress_saved=true;return true;}
static bool pending_stage(pending_progress_t *p){(void)p;return false;}
static void invalidate_prep(void){}
#define HOME_BOOK_LIMIT 5
#define BOOK_STORE_PATH_MAX 288
enum { ESP_ERR_NOT_FINISHED = 4 };
typedef struct {char path[288];book_progress_t progress;} home_book_t;
static home_book_t s_books[HOME_BOOK_LIMIT], s_incoming[HOME_BOOK_LIMIT];
static unsigned s_book_count, s_home_art_revision, s_cover_generation, s_cover_failed, s_cover_changed, s_progress_revision, s_store_revision;
static uint32_t s_history_media,s_history_mount,media=3,mount=4;
static bool s_history_media_valid,s_history_library_pending;
static bool capacity_busy, pending_library, waiting_card, s_refresh_pending;
static bool extra_history, shelf_prepared;
static const char *removed_path, *legacy_hidden_path;
static esp_err_t shelf_error;
static char s_opened_path[BOOK_STORE_PATH_MAX];
static book_progress_t s_opened_progress;
typedef struct {bool present;} read_pico_sd_info_t;
static bool book_file_path_supported(const char *path){
 if(!strcmp(path,s_path))return true;
 for(unsigned i=0;i<sizeof(older)/sizeof(older[0]);++i)if(!strcmp(path,older[i]))return true;
 return false;
}
static bool app_setup_library_pending(void){return pending_library;}
static esp_err_t book_library_prepare(void *callback,void *context){
 assert(!callback&&!context);shelf_prepared=shelf_error==ESP_OK;return shelf_error;
}
static bool book_library_contains_prepared(const char *path){
 assert(shelf_prepared);
 return book_file_path_supported(path)&&(!removed_path||strcmp(path,removed_path));
}
static bool shelf_hidden_load(const char *path){return legacy_hidden_path&&!strcmp(path,legacy_hidden_path);}
static esp_err_t read_pico_sd_get_info(read_pico_sd_info_t *info){
 (void)info;return waiting_card?ESP_ERR_NOT_FINISHED:ESP_OK;
}
static bool book_progress_last_path(char *out,size_t cap){snprintf(out,cap,"%s",s_path);return true;}
static bool read_pico_sd_space_busy(void){return capacity_busy;}
static bool read_pico_sd_io_ready(void){return !waiting_card;}
static bool read_pico_sd_cover_identity(uint32_t *media_out,uint32_t *mount_out){
 if(waiting_card)return false;
 *media_out=media;*mount_out=mount;return true;
}
static bool book_progress_load(const char *path,uint32_t size,book_progress_t *out){
 assert(!strcmp(path,s_path)&&size==s_file_size);
 if(load_error)return false;
 *out=stored;return true;
}
static int test_stat(const char *path,struct stat *out){assert(book_file_path_supported(path));if(stat_error){errno=stat_error;return -1;}memset(out,0,sizeof(*out));out->st_mode=S_IFREG;out->st_size=1000;return 0;}
#define stat(path,out) test_stat(path,out)
static esp_err_t book_progress_list(bool (*visit)(const char *,const book_progress_t *,void *),void *context){
 ++loads;if(load_error==ESP_ERR_NVS_NOT_FOUND)return ESP_OK;if(load_error)return load_error;
 visit(s_path,&stored,context);
 if(extra_history)for(unsigned i=0;i<sizeof(older)/sizeof(older[0]);++i){
  const book_progress_t history={.file_size=1000,.pct=17,.last_open_s=50-i};
  visit(older[i],&history,context);
 }
 return ESP_OK;
}
static void identify_book(home_book_t *book){assert(book_file_path_supported(book->path));}
static void restore_cover_cache(void){}
static void book_cover_jobs_cancel(unsigned generation){(void)generation;}
static unsigned book_cover_jobs_begin(void){return 1;}
static uint32_t book_progress_revision(void){return 2;}
static uint32_t book_store_revision(void){return 3;}
'''
for name in ['chapter_end','reader_page_offset','reader_saved_offset','percent','pending_find','reader_progress','save_progress','reader_footer_progress','app_book_shelf_contains_prepared']:
    unit += function(name,reader)+'\n'
source = home.read_text()
scan = source.index("typedef struct {\n    char last_path[BOOK_STORE_PATH_MAX];")
unit += source[scan:source.index("static bool collect_recent", scan)]
for name in ('collect_recent', 'collect_featured', 'reload_books', 'home_history_current'):
    unit += function(name, home) + '\n'
unit += r'''
int main(void){
 snprintf(pending.path,sizeof(pending.path),"%s",s_path);
 const unsigned pages[]={42,82,17,99,0};
 for(unsigned i=0;i<sizeof(pages)/sizeof(pages[0]);++i){
  s_save_due=true;s_save_due_turns=3;
  s_page=pages[i];save_progress();assert(!s_save_failed&&!pending.dirty&&stored.pct==percent(s_page));
  assert(!s_save_due&&!s_save_due_turns);
  assert(reload_books()&&s_book_count==1&&s_books[0].progress.pct==percent(s_page));
  char footer[80],expected[80];reader_footer_progress(footer,sizeof(footer),s_page);
  snprintf(expected,sizeof(expected),"%u/100  %u%%",pages[i]+1,s_books[0].progress.pct);assert(!strcmp(footer,expected));
 }
 stored.pct=82;assert(reload_books()&&s_books[0].progress.pct==82);
 load_error=ESP_FAIL;assert(!reload_books()&&s_book_count==1&&s_books[0].progress.pct==82);
 stored.pct=83;load_error=0;assert(reload_books()&&s_books[0].progress.pct==83);
 load_error=ESP_ERR_NVS_NOT_FOUND;assert(reload_books()&&!s_book_count&&!s_books[0].path[0]);
 load_error=0;assert(reload_books());stat_error=EIO;
 assert(!reload_books()&&s_book_count==1&&s_books[0].progress.pct==83);
 waiting_card=true;assert(!reload_books()&&s_book_count==1);waiting_card=false;
 stat_error=ENOENT;assert(reload_books()&&!s_book_count&&!s_books[0].path[0]);stat_error=0;
 assert(reload_books()&&s_book_count==1);
 unsigned previous_loads=loads;pending_library=true;
 assert(reload_books()&&!s_book_count&&loads==previous_loads);
 pending_library=false;assert(reload_books()&&s_book_count==1&&s_books[0].progress.pct==83);
 assert(home_history_current());++mount;assert(!home_history_current());--mount;
 assert(home_history_current());--s_progress_revision;assert(!home_history_current());++s_progress_revision;
 --s_store_revision;assert(!home_history_current());++s_store_revision;
 ++media;assert(!home_history_current());--media;
 pending_library=true;assert(!home_history_current());pending_library=false;
 s_refresh_pending=true;assert(!home_history_current());s_refresh_pending=false;
 snprintf(s_opened_path,sizeof(s_opened_path),"%s",s_path);assert(!home_history_current());
 puts("PASS: Pico saved checkpoint and Home progress agree; read errors retain the prior value, and pending enrollment leaves history intact.");
 s_opened_path[0]=0;extra_history=true;
 assert(reload_books()&&s_book_count==5&&!strcmp(s_books[1].path,older[0])&&!strcmp(s_books[4].path,older[3]));
 removed_path=older[0];load_error=ESP_FAIL;
 assert(reload_books()&&s_refresh_pending&&s_book_count==4&&!strcmp(s_books[0].path,s_path)&&!strcmp(s_books[1].path,older[1]));
 load_error=ESP_OK;
 assert(reload_books()&&!s_refresh_pending&&s_book_count==5&&!strcmp(s_books[4].path,older[4]));
 removed_path=s_path;legacy_hidden_path=older[0];
 snprintf(s_opened_path,sizeof(s_opened_path),"%s",s_path);s_opened_progress=stored;
 assert(reload_books()&&!s_opened_path[0]&&s_book_count==4&&!strcmp(s_books[0].path,older[1]));
 s_book_count=0;memset(s_books,0,sizeof(s_books));shelf_prepared=false;
 assert(reload_books()&&s_book_count==4&&!strcmp(s_books[0].path,older[1]));
 struct stat live;book_progress_t kept;
 assert(stat(s_path,&live)==0&&book_progress_load(s_path,1000,&kept)&&kept.pct==stored.pct);
 shelf_error=ESP_FAIL;assert(!reload_books()&&s_refresh_pending&&s_book_count==4);
 shelf_error=ESP_OK;removed_path=NULL;
 assert(reload_books()&&s_book_count==5&&!strcmp(s_books[0].path,s_path)&&s_books[0].progress.pct==kept.pct);
 puts("PASS: shelf removals also leave Home recents and the featured cover; older entries fill the gap, partial reads and cold reload respect membership, and reenrollment restores existing progress.");
}
'''
with tempfile.TemporaryDirectory(prefix='kiiko-home-progress-') as directory:
    temp=Path(directory);(temp/'test.c').write_text(unit)
    subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    '-I'+str(ROOT/'main/book'),str(temp/'test.c'),'-o',str(temp/'test')],check=True)
    subprocess.run([str(temp/'test')],check=True)
