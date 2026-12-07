#!/usr/bin/env python3
"""Fault-inject the actual recovery write ordering without connecting a device."""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function

source = Path(__file__).resolve().parents[1] / "boards/pico/maintenance/main/maintenance.c"
unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int esp_err_t;
typedef int esp_ota_handle_t;
typedef int psa_hash_operation_t;
typedef int (*update_read_t)(void *, uint8_t *, size_t);
typedef struct {size_t size;} esp_partition_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_SIZE 2
#define ESP_ERR_INVALID_RESPONSE 3
#define ESP_ERR_INVALID_CRC 4
#define PSA_HASH_OPERATION_INIT 0
#define PSA_ALG_SHA_256 9
#define PSA_SUCCESS 0
#define DIGEST_BYTES 32
static uint8_t s_buffer[8192], s_image_header[8192];
static uint8_t image[20000];
static esp_partition_t target={.size=sizeof(image)}, rescue={.size=2048};
static bool bad_identity,bad_hash,bad_end,interrupted;
static unsigned phase, first_writes, body_writes, canceled, erases, chosen;

static void update_progress(size_t offset,size_t total){assert(offset<=total);}
static const esp_partition_t *main_partition(void){return &target;}
static const esp_partition_t *esp_ota_get_running_partition(void){return &rescue;}
static bool image_matches(const uint8_t *data,size_t len){return !bad_identity&&len>=512&&data[0]==0xe9;}
static int psa_hash_setup(int *h,int alg){assert(alg==PSA_ALG_SHA_256);*h=1;return 0;}
static int psa_hash_update(int *h,const uint8_t *p,size_t n){assert(*h&&p&&n);return 0;}
static int psa_hash_finish(int *h,uint8_t *out,size_t capacity,size_t *len){
    assert(*h&&capacity==DIGEST_BYTES);
    memset(out,bad_hash?1:0,DIGEST_BYTES);*len=DIGEST_BYTES;
    if(phase==2) phase=3;
    return 0;
}
static int psa_hash_abort(int *h){*h=0;return 0;}
static int esp_ota_set_boot_partition(const esp_partition_t *p){
    if(p==&rescue){assert(phase==0);phase=1;}
    else{assert(p==&target&&phase==5);chosen++;}
    return 0;
}
static int esp_ota_begin(const esp_partition_t *p,size_t size,int *handle) {
    assert(p==&target&&size==sizeof(image)&&phase==1);phase=2;*handle=31;return 0;
}
static int esp_ota_write_with_offset(int handle,const void *p,size_t size,uint32_t offset){
    assert(handle==31&&size&&p);
    if(offset){assert(phase==2&&offset>=sizeof(s_image_header));body_writes++;}
    else{assert(phase==3&&size==sizeof(s_image_header)&&*(const uint8_t *)p==0xe9);phase=4;first_writes++;}
    return 0;
}
static int esp_ota_abort(int handle){assert(handle==31);canceled++;return 0;}
static int esp_ota_end(int handle){assert(handle==31&&phase==4);phase=5;return bad_end?-1:0;}
static int esp_partition_erase_range(const esp_partition_t *p,size_t offset,size_t size){
    assert(p==&target&&offset==0&&size==4096);erases++;return 0;
}
static int read_image(void *source,uint8_t *p,size_t n){
    size_t *pos=source;
    if(interrupted&&*pos>=sizeof(s_image_header))return 0;
    if(n>sizeof(image)-*pos)n=sizeof(image)-*pos;
    memcpy(p,image+*pos,n);*pos+=n;return (int)n;
}
'''
unit += "\n" + function("read_exact", source) + "\n" + function("stream_image", source) + "\n"
unit += r'''
static void reset(void) {
    phase=first_writes=body_writes=canceled=erases=chosen=0;
    bad_identity=bad_hash=bad_end=interrupted=false;
    image[0]=0xe9;
}
static int install(bool write){
    uint8_t expected[DIGEST_BYTES]={0};size_t pos=0;
    return stream_image(read_image,&pos,sizeof(image),expected,write);
}
int main(void) {
    reset();assert(install(false)==ESP_OK && phase==0 && !body_writes);
    reset();bad_identity=true;assert(install(true)==ESP_ERR_INVALID_RESPONSE && phase==0 && !first_writes);
    reset();bad_hash=true;assert(install(false)==ESP_ERR_INVALID_CRC && phase==0 && !erases);
    reset();bad_hash=true;assert(install(true)==ESP_ERR_INVALID_CRC && !first_writes && body_writes && canceled && erases && !chosen);
    reset();interrupted=true;assert(install(true)==ESP_ERR_INVALID_SIZE && !first_writes && canceled && !chosen);
    reset();bad_end=true;assert(install(true)==-1 && first_writes && erases && !chosen);
    reset();assert(install(true)==ESP_OK && first_writes==1 && body_writes==2 && chosen==1 && !erases);
    puts("PASS: preflight never erases, bad identity rejected, truncated and wrong-hash streams withhold the boot header, activation follows final verification");
}
'''
with tempfile.TemporaryDirectory(prefix="pico-maintenance-") as directory:
    work = Path(directory)
    (work / "test.c").write_text(unit)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(work/"test.c"), "-o", str(work/"test")], check=True)
    subprocess.run([str(work/"test")], check=True)
