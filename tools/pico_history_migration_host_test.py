#!/usr/bin/env python3
"""Exercise the real card journal and old RPHIST1 records through a simulated TF directory."""
import json
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
unit = r'''
#define _DEFAULT_SOURCE
#define KIIKO_PICO_RESCUE_LAYOUT 1
#define ESP_ERR_INVALID_CRC 4
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_err.h"
#include "nvs.h"
#include "book_card_records.h"
#define BOOK_STORE_PATH_MAX 288
#define PROGRESS_FILE_MAX 192
#define PROGRESS_ROOT_MAX 160
#define CARD_DATA 4096
#define BOOK_PROGRESS_SD_DIR TF_ROOT "/progress"
static char s_restore_dir[PROGRESS_ROOT_MAX];
static bool s_restore_active;
static bool mounted = true;
static bool had_active;
static bool progress_card_ready(void) { return mounted; }
static bool progress_active_dir(char out[PROGRESS_ROOT_MAX], uint32_t *generation) {
    if (generation) *generation = had_active ? 1 : 0;
    if (!had_active || !mounted) return false;
    strcpy(out, TF_ROOT "/active");
    return true;
}
static esp_err_t progress_card_prepare(void) {
    return !mounted ? ESP_ERR_INVALID_STATE :
        (mkdir(BOOK_PROGRESS_SD_DIR, 0700) && errno != EEXIST) ? ESP_FAIL : ESP_OK;
}
static uint32_t record_seal(const uint8_t *data, size_t len) {
    uint32_t hash = UINT32_C(2166136261);
    while (len--) hash = (hash ^ *data++) * UINT32_C(16777619);
    return hash;
}
static int restored_progress;
static esp_err_t restore_progress(const char *key, const uint8_t *data, size_t len) {
    assert(!strcmp(key, "b_12345678"));
    assert(len > 24 && !strcmp((const char *)data+24,"/flash/books/Old.epub"));
    ++restored_progress;
    return ESP_OK;
}
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h) {
    (void)ns; (void)mode; *h = 1; return ESP_OK;
}
void nvs_close(nvs_handle_t h) { (void)h; }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *out, size_t *n) {
    (void)h; (void)k; (void)out; (void)n; return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_get_str(nvs_handle_t h, const char *k, char *out, size_t *n) {
    (void)h; (void)k; (void)out; (void)n; return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_get_u8(nvs_handle_t h, const char *k, uint8_t *out) {
    (void)h; (void)k; (void)out; return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_get_u32(nvs_handle_t h, const char *k, uint32_t *out) {
    (void)h; (void)k; (void)out; return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_set_u8(nvs_handle_t h, const char *k, uint8_t v) {
    (void)h; (void)k; (void)v; return ESP_OK;
}
esp_err_t nvs_set_u32(nvs_handle_t h, const char *k, uint32_t v) {
    (void)h; (void)k; (void)v; return ESP_OK;
}
esp_err_t nvs_set_str(nvs_handle_t h, const char *k, const char *v) {
    (void)h; (void)k; (void)v; return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *k, const void *v, size_t n) {
    (void)h; (void)k; (void)v; (void)n; return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return ESP_OK; }
esp_err_t nvs_entry_find_in_handle(nvs_handle_t h, nvs_type_t t, nvs_iterator_t *it) {
    (void)h; (void)t; (void)it; return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_entry_info(nvs_iterator_t i,nvs_entry_info_t *out) {
    (void)i; (void)out; return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_entry_next(nvs_iterator_t *it) { (void)it; return ESP_ERR_NVS_NOT_FOUND; }
void nvs_release_iterator(nvs_iterator_t i) { (void)i; }
#include "book_card_records.inc"
typedef int (*book_progress_record_fn)(const char *, const uint8_t *, size_t, void *);
static void book_progress_prepare(void){}
static void book_progress_notify_changed(void){}
static esp_err_t book_progress_records(book_progress_record_fn fn, void *data) {
    (void)fn; (void)data; return ESP_OK;
}
'''
history = (root / "main/book/book_history_backup.c").read_text()
history = re.sub(r'^#include "(book_(progress|store|history_backup).h|book_history_checkpoint.inc)"\n', "", history, flags=re.M)
# Compile the production backup paths while stubbing only the progress storage and NVS.
history = history.replace("book_progress_restore_record(key, value, len)", "restore_progress(key, value, len)")
unit += history
unit += r'''
static void old_backup(FILE *file) {
    static const char old_path[] = "/flash/books/Old.epub";
    uint8_t marks[588] = {0x32,0x4d,0x50,0x52};
    memcpy(marks+12,old_path,sizeof(old_path));
    uint8_t stats[400] = {0x32,0x54,0x50,0x52};
    uint8_t progress[24+sizeof(old_path)] = {'R','P','B',2};
    progress[22] = sizeof(old_path);
    memcpy(progress+24,old_path,sizeof(old_path));
    history_writer_t writer = {.file=file,.hash=UINT32_C(2166136261)};
    assert(fwrite("RPHIST1",1,8,file)==8);
    assert(write_record(&writer,0,NVS_TYPE_BLOB,"b_12345678",progress,sizeof(progress))==ESP_OK);
    assert(write_record(&writer,0,NVS_TYPE_STR,"last",(const uint8_t *)old_path,sizeof(old_path))==ESP_OK);
    assert(write_record(&writer,1,NVS_TYPE_BLOB,"reading_ms",stats,sizeof(stats))==ESP_OK);
    assert(write_record(&writer,2,NVS_TYPE_BLOB,"m_12345678",marks,sizeof(marks))==ESP_OK);
    uint8_t tail[26] = {0xff};
    tail[20]=writer.count;
    memcpy(tail+22,&writer.hash,4);
    assert(fwrite(tail,1,sizeof(tail),file)==sizeof(tail));
    rewind(file);
}

int main(void) {
    uint8_t buf[CARD_DATA];
    size_t size=sizeof(buf);
    static const char first[]="first", second[]="second";
    assert(book_card_write(BOOK_CARD_MARKS,"m_12345678",first,sizeof(first))==ESP_OK);
    assert(book_card_write(BOOK_CARD_MARKS,"m_12345678",second,sizeof(second))==ESP_OK);
    assert(book_card_read(BOOK_CARD_MARKS,"m_12345678",buf,&size)==ESP_OK && !strcmp((char *)buf,second));
    FILE *file = fopen(BOOK_PROGRESS_SD_DIR "/m-m_12345678.1","wb");
    assert(file && fputc(1,file)==1 && fclose(file)==0);
    size=sizeof(buf);
    assert(book_card_read(BOOK_CARD_MARKS,"m_12345678",buf,&size)==ESP_OK && !strcmp((char *)buf,first));
    assert(book_card_write(BOOK_CARD_MARKS,"m_12345678",NULL,0)==ESP_OK);
    size=sizeof(buf);
    assert(book_card_read_legacy(BOOK_CARD_MARKS,"m_12345678",buf,&size)==ESP_ERR_NVS_NOT_FOUND);
    mounted=false;
    assert(book_card_write(BOOK_CARD_MARKS,"m_12345678",first,sizeof(first))==ESP_ERR_INVALID_STATE);
    mounted=true;

    file=tmpfile();
    assert(file);
    old_backup(file);
    assert(book_history_backup_validate(file));
    rewind(file);
    assert(!mkdir(TF_ROOT "/active",0700));
    strcpy(s_restore_dir,TF_ROOT "/active"); s_restore_active=true;
    assert(book_history_backup_restore(file)==ESP_OK && restored_progress==1);
    size=sizeof(buf);
    assert(book_card_read(BOOK_CARD_READER,"last",buf,&size)==ESP_ERR_NOT_FOUND);
    had_active=true; s_restore_active=false;
    size=sizeof(buf);
    assert(book_card_read(BOOK_CARD_READER,"last",buf,&size)==ESP_OK &&
           !strcmp((char *)buf,"/sdcard/books/Old.epub"));
    const char *mapped="/sdcard/books/Old.epub";
    char marks_key[16];
    snprintf(marks_key,sizeof(marks_key),"m_%08lx",(unsigned long)hash_bytes(UINT32_C(2166136261),mapped,strlen(mapped)));
    size=sizeof(buf);
    assert(book_card_read(BOOK_CARD_MARKS,marks_key,buf,&size)==ESP_OK &&
           size==588 && !strcmp((char *)buf+12,mapped));
    size=sizeof(buf);
    assert(book_card_read(BOOK_CARD_TICKET,"reading_ms",buf,&size)==ESP_OK && size==400);
    fclose(file);
    file=tmpfile();
    assert(file);
    assert(book_history_backup_write(file)==ESP_OK);
    rewind(file);
    assert(book_history_backup_validate(file));
    fclose(file);
    char dst[288];
    assert(book_card_migrate_path("/sdcard/books/Other.epub",dst,sizeof(dst)) && !strcmp(dst,"/sdcard/books/Other.epub"));
    puts("PASS: dual-copy TF journal, truncated write fallback, tombstones, missing-card refusal, old history restore staging and export");
}
'''

with tempfile.TemporaryDirectory(prefix="pico-history-") as directory:
    work = Path(directory)
    (work / "test.c").write_text(unit)
    (work / "tf").mkdir()
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-DESP_PLATFORM", "-fsanitize=address,undefined", f"-DTF_ROOT={json.dumps(str(work / 'tf'))}",
                    "-I"+str(root/"tools/settings_backup_stubs"), "-I"+str(root/"main/book"),
                    str(work/"test.c"), "-o",str(work/"test")],check=True)
    subprocess.run([str(work/"test")],check=True)
