#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Exercise PICO weather search, station selection, recent settings and retry with the shipped index."""
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib
from home_cover_cache_host_test import function

root = Path(__file__).resolve().parents[1]
pico = root / 'boards/pico/src/main'
settings = pico / 'settings.c'
widgets = pico / 'apps/dashboard_widgets.inc'
dashboard = pico / 'apps/app_dashboard.c'
cfg = settings.read_text()
view = widgets.read_text()
api = (root / 'main/settings.h').read_text()
declarations = api[api.index('typedef struct {\n    char province[48]'):api.index('const app_weather_location_t *app_settings_home_weather_location')]
settings_state = cfg[cfg.index('typedef struct {\n    app_weather_location_t active;'):cfg.index('static bool weather_location_valid(')]
search_types = view[view.index('enum { HOME_CITY_MATCH_LIMIT'):view.index('// The embedded China Weather city table')]
search_constants = view[view.index('static const char *const s_city_suffixes'):view.index('static size_t home_city_name_length')]
search_constants += 'enum { HOME_CITY_EXACT, HOME_CITY_PREFIX, HOME_CITY_PARTIAL, HOME_CITY_NO_MATCH };\n'
unit = r'''
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
typedef int esp_err_t;
typedef int nvs_handle_t;
enum { ESP_OK=0, ESP_FAIL=-1, NVS_READWRITE=1 };
#define NVS_NS "read_pico"
#define NVS_KEY_HOME_WEATHER_STATE "home_w_v2"
#define NVS_KEY_HOME_WEATHER_LOCATION "home_w_loc"
#define NVS_KEY_HOME_WEATHER_CITY "home_w_city"
''' + declarations + settings_state + search_types + search_constants + r'''
static char *table;
static char s_city_query[48],s_city_submitted[48];
static app_weather_location_t s_city_failed_choice;
static const char *s_widget_notice;
static bool busy,keyboard,table_fails;
static unsigned fetches,submissions,choices;
static char *home_city_table(void){return table_fails?NULL:strdup(table);}
static home_weather_settings_t disk, pending;
static app_weather_location_t legacy;
static bool disk_valid,legacy_valid,save_fails;
static uint8_t legacy_id;
static int nvs_open(const char *ns,int mode,int *h){assert(!strcmp(ns,NVS_NS)&&mode==NVS_READWRITE);*h=1;return ESP_OK;}
static void nvs_close(int h){assert(h==1);}
static int nvs_get_u8(int h,const char *key,uint8_t *out){
    assert(h==1&&!strcmp(key,NVS_KEY_HOME_WEATHER_CITY));
    *out=legacy_id;return legacy_id?ESP_OK:ESP_FAIL;
}
static int nvs_get_blob(int h,const char *key,void *out,size_t *n){
    assert(h==1); const bool modern=!strcmp(key,NVS_KEY_HOME_WEATHER_STATE);
    if(modern&&!disk_valid)return ESP_FAIL;
    if(!modern&&!legacy_valid)return ESP_FAIL;
    size_t size=modern?sizeof(disk):sizeof(legacy);
    if(*n<size)return ESP_FAIL;
    memcpy(out,modern?(const void*)&disk:&legacy,size);*n=size;return ESP_OK;
}
static int nvs_set_blob(int h,const char *key,const void *value,size_t n){
    assert(h==1&&!strcmp(key,NVS_KEY_HOME_WEATHER_STATE)&&n==sizeof(pending));
    memcpy(&pending,value,n);return ESP_OK;
}
static int nvs_commit(int h){assert(h==1);if(save_fails)return ESP_FAIL;disk=pending;disk_valid=true;return ESP_OK;}
typedef struct {int64_t now_ms;} app_ctx_t;
typedef int app_redraw_t;
enum { APP_REDRAW_PAGE=1 };
static bool ui_keyboard_visible(void){return keyboard;}
static bool app_home_weather_busy(void){return busy;}
static bool home_weather_tick(int64_t now,bool active,bool allow,bool force){
    assert(now==20&&active&&allow&&force);
    ++fetches;return true;
}
static app_redraw_t home_city_submit(app_ctx_t *ctx){(void)ctx;++submissions;return APP_REDRAW_PAGE;}
static app_redraw_t home_city_choose(app_ctx_t *ctx,const app_weather_location_t *place){
    (void)ctx;assert(place==&s_city_failed_choice);++choices;return APP_REDRAW_PAGE;
}
'''
for name in ('weather_location_valid','weather_location_equal','weather_settings_valid','home_weather_load',
             'app_settings_home_weather_location','app_settings_home_weather_recents',
             'app_settings_home_weather_revision','app_settings_set_home_weather_location'):
    unit += function(name, settings)+'\n'
for name in ('home_city_field','home_city_next','home_city_name_length','home_city_name_equal','home_city_same',
             'home_city_compact_query','home_city_match_name','home_city_rank','home_city_lookup','home_weather_city_code'):
    unit += function(name, widgets)+'\n'
for name in ('home_city_show_matches','home_city_can_retry','home_city_retry'):
    unit += function(name,dashboard)+'\n'
unit += r'''
static app_weather_location_t exact(const char *query,unsigned station){
    home_city_matches_t matches;
    assert(home_city_lookup(query,&matches)&&matches.exact_count==1&&matches.count);
    assert(home_weather_city_code(&matches.places[0])==station);
    return matches.places[0];
}
int main(int argc,char **argv){
    assert(argc==2);
    FILE *f=fopen(argv[1],"rb");assert(f);
    fseek(f,0,SEEK_END);const long n=ftell(f);rewind(f);
    table=malloc(n);assert(table&&fread(table,1,n,f)==(size_t)n&&!table[n-1]);fclose(f);
    const app_weather_location_t city=exact("广州",101280101);
    assert(!city.county[0]);
    const app_weather_location_t panyu=exact("广东省 广州市 · 番禺区",101280102);
    const app_weather_location_t tianhe=exact("广州天河",101280109);
    const app_weather_location_t haidian=exact("北京 / 海淀区",101010200);
    const app_weather_location_t chaoyang=exact("北京朝阳",101010300);
    const app_weather_location_t pudong=exact("上海 浦东新区",101020600);
    exact("Pu Dong Xin Qu",101020600);
    home_city_matches_t matches;
    assert(home_city_lookup("广州 天",&matches)&&!matches.exact_count&&matches.count);
    assert(home_weather_city_code(&matches.places[0])==101280109);
    assert(home_city_lookup("Pany",&matches)&&matches.count&&!matches.exact_count);
    assert(home_weather_city_code(&matches.places[0])==101280102);
    assert(home_city_lookup("朝阳区",&matches)&&matches.exact_count>1);
    assert(home_city_lookup(" -- ",&matches)&&!matches.count);
    table_fails=true;assert(!home_city_lookup("广州",&matches));table_fails=false;
    puts("PASS: real city data supports city-only, qualified districts, Chinese/pinyin fragments, exact option priority and same-name disambiguation.");

    legacy=city;legacy_valid=true;home_weather_load(1);
    unsigned count;
    const app_weather_location_t *recent=app_settings_home_weather_recents(&count);
    assert(count==1&&home_city_same(&recent[0],&city));
    assert(app_settings_set_home_weather_location(&panyu));
    assert(app_settings_set_home_weather_location(&tianhe));
    assert(app_settings_set_home_weather_location(&haidian));
    assert(app_settings_set_home_weather_location(&chaoyang));
    assert(app_settings_set_home_weather_location(&pudong));
    assert(app_settings_home_weather_recents(&count)==recent&&count==5);
    assert(home_city_same(&recent[0],&pudong)&&home_city_same(&recent[4],&panyu));
    assert(app_settings_set_home_weather_location(&recent[4]));
    assert(home_city_same(&recent[0],&panyu)&&home_city_same(&recent[1],&pudong));
    save_fails=true;assert(!app_settings_set_home_weather_location(&city));
    assert(home_city_same(app_settings_home_weather_location(),&panyu));
    save_fails=false;home_weather_load(1);
    assert(home_city_same(app_settings_home_weather_location(),&panyu)&&home_city_same(&recent[0],&panyu));
    const app_weather_location_t unresolved={.city="等待识别"};
    assert(app_settings_set_home_weather_location(&unresolved));
    home_weather_load(1);app_settings_home_weather_recents(&count);
    assert(count==5&&!app_settings_home_weather_location()->province[0]&&home_city_same(&recent[0],&panyu));
    assert(app_settings_set_home_weather_location(&city));

    app_ctx_t ctx={.now_ms=20};
    assert(home_city_can_retry()&&home_city_retry(&ctx)==APP_REDRAW_PAGE&&fetches==1);
    busy=true;assert(!home_city_can_retry());
    strcpy(s_city_submitted,"朝阳");strcpy(s_city_query,"朝阳");
    assert(home_city_can_retry()&&home_city_retry(&ctx)==APP_REDRAW_PAGE&&submissions==1&&fetches==1);
    keyboard=true;assert(!home_city_can_retry());keyboard=false;
    s_city_failed_choice=tianhe;assert(home_city_retry(&ctx)==APP_REDRAW_PAGE&&choices==1);
    puts("PASS: five confirmed locations survive reload, no duplicate or failed-search entries, city still selectable, and retry selects the appropriate search/save/weather action.");
    free(table);
}
'''
raw = (pico / 'assets/weather_city_codes_packed.bin').read_bytes()
length, offset, size = struct.unpack_from('<III', raw)
city_table = zlib.decompress(raw[12+offset:12+offset+size])
assert len(city_table) == length and city_table.endswith(b'\0')
with tempfile.TemporaryDirectory(prefix='pico-weather-search-') as name:
    tmp = Path(name)
    (tmp/'city.tsv').write_bytes(city_table)
    (tmp/'test.c').write_text(unit)
    subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    str(tmp/'test.c'),'-o',str(tmp/'test')],check=True)
    subprocess.run([str(tmp/'test'),str(tmp/'city.tsv')],check=True)
