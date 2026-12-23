#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""S31 cold-start ring and caption share Pico geometry and use the embedded face."""
from pathlib import Path
import argparse, subprocess, tempfile, struct, zlib
from home_cover_cache_host_test import function
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--output',type=Path);args=p.parse_args()
BOOT=ROOT/'boards/metalio47/src/main/app_main.c'
if not BOOT.exists():BOOT=ROOT/'main/app_main.c'
PICO=ROOT/'boards/pico/src/main/app_main.c'
SHARED=ROOT/'main/ui/ui_boot_progress.c'
for entry in (BOOT, PICO):
    startup=function('prepare_startup_frame',entry)
    assert 'ui_boot_progress_show(hl, animate, label)' in startup
    assert '"Starting up" : "正在启动"' in startup and 'ttf_font_open_builtin()' in startup

with tempfile.TemporaryDirectory() as folder:
 work=Path(folder)
 (work/'esp_heap_caps.h').write_text('''#pragma once
#include <stddef.h>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
void *heap_caps_malloc(size_t n,int caps);
void *heap_caps_calloc(size_t n,size_t bytes,int caps);
void heap_caps_free(void *p);
''')
 (work/'miniz.h').write_text('''#pragma once
#include <stddef.h>
#include <zlib.h>
typedef struct {int state;}tinfl_decompressor;typedef int tinfl_status;
#define TINFL_STATUS_DONE 0
#define TINFL_FLAG_PARSE_ZLIB_HEADER 1
#define TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF 4
#define tinfl_init(s) ((s)->state=0)
static inline int tinfl_decompress(tinfl_decompressor *s,const unsigned char *in,size_t *n,unsigned char *base,unsigned char *out,size_t *m,int flags){(void)s;(void)base;(void)flags;uLongf len=*m;int result=uncompress(out,&len,in,*n);*m=len;return result==Z_OK?0:-1;}
''')
 assets='#include <stdint.h>\n'
 for name,symbol in [('builtin.ttf','_binary_builtin_ttf'),('ui-hanzi.bin','_binary_ui_hanzi_bin')]:
  raw=(ROOT/'main/assets'/name).read_bytes();var=name.replace('.','_').replace('-','_')
  assets+=f'const uint8_t {var}[] asm("{symbol}_start")={{'+','.join(map(str,raw))+'};\n'
  assets+=f'asm(".globl {symbol}_end\\n.set {symbol}_end, {symbol}_start + {len(raw)}");\n'
 (work/'assets.c').write_text(assets)
 unit=r'''
#include "ui_font.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
enum { WIDTH=684, HEIGHT=1216, RING_RADIUS=32, RING_STEPS=72, RING_SUBSTEPS=5, RING_ARC_STEPS=360 };
enum { UI_GRAY_WHITE=255, UI_GRAY_BLACK=0, UI_MAIN_SURFACE_GRAY=221 };
typedef struct { int x,y; } arc_vector_t;
typedef struct { uint8_t *front_fb; } EpdiyHighlevelState;
static uint8_t pixels[WIDTH*HEIGHT], first[WIDTH*HEIGHT];
static size_t allocated;
void *heap_caps_malloc(size_t n,int caps){assert(caps==3);allocated+=n;return malloc(n);}
void *heap_caps_calloc(size_t n,size_t bytes,int caps){assert(caps==3);allocated+=n*bytes;return calloc(n,bytes);}
void heap_caps_free(void *p){free(p);}
int epd_rotated_display_width(void){return WIDTH;}
int epd_rotated_display_height(void){return HEIGHT;}
static void ui_clear_page(uint8_t *fb){memset(fb,255,sizeof(pixels));}
void epd_draw_pixel(int x,int y,uint8_t gray,uint8_t *fb){
    assert(x>=0&&x<WIDTH&&y>=0&&y<HEIGHT); fb[y*WIDTH+x]=(gray>>4)*17u;
}
static uint8_t ui_main_module_gray(void){return 170;}
static void ui_fill_round_rect(uint8_t *fb,EpdRect r,int radius,uint8_t gray){
    for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x)
        if(x*x+y*y<=radius*radius)epd_draw_pixel(r.x+radius+x,r.y+radius+y,gray,fb);
}
static void ui_text_fixed_vc(uint8_t *fb,int x,int cy,int px,const char *label,enum EpdFontFlags align,bool invert){
    assert(!invert && px==23 && cy==HEIGHT/2-RING_RADIUS-35);
    int above=0,below=0;
    ui_font_measure_line_px(px,label,&above,&below);
    ui_font_draw_text_px(fb,x,cy+(above-below)/2,px,label,align,0,15,false);
}
static EpdRect continuous_du_rect_from_logical(EpdRect r){return r;}
static void continuous_du_mark_rect(EpdRect rect,int phases){(void)rect;(void)phases;assert(false);}
'''+'\n'.join(function(name,SHARED) for name in (
 'ring_bounds','arc_vector','ui_loading_ring_rect','ring_hole_radius','draw_ring_sector',
 'ui_loading_ring_draw','draw_ring_track','draw_centered_track',
))+r'''
int main(int argc,char **argv){
    assert(argc==2);
    const EpdRect ring=ring_bounds();
    EpdiyHighlevelState state={pixels};
    for(int language=0;language<2;++language) {
        const char *label=language?"正在启动":"Starting up";
        assert(ui_font_has_text(label));
        draw_centered_track(&state,ring,label);
        unsigned label_ink=0,ring_ink=0;
        for(int y=0;y<HEIGHT;++y) for(int x=0;x<WIDTH;++x) {
            if(pixels[y*WIDTH+x]==255)continue;
            if (y<ring.y) {
                assert(x>WIDTH/2-100&&x<WIDTH/2+100&&y>ring.y-60);
                ++label_ink;
            } else {
                assert(x>=ring.x&&x<ring.x+ring.width&&y<ring.y+ring.height);
                ++ring_ink;
            }
        }
        assert(label_ink>80&&ring_ink>1000);
        assert(pixels[(HEIGHT/2)*WIDTH+WIDTH/2]==255);
    }
    memcpy(first,pixels,sizeof(first));
    size_t warm=allocated;
    draw_centered_track(&state,ring,"正在启动");
    assert(warm==allocated&&!memcmp(first,pixels,sizeof(first)));
    FILE *file=fopen(argv[1],"wb");
    assert(file&&fwrite(pixels,1,sizeof(pixels),file)==sizeof(pixels));fclose(file);
    puts("PASS: Pico and S31 share the startup track; embedded Chinese and English captions sit above a centered, hollow ring.");
}
'''
 (work/'test.c').write_text(unit)
 subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-function','-fsanitize=address,undefined','-I'+str(work),'-I'+str(ROOT/'main/font'),'-I'+str(ROOT/'tools/ui_gesture_stubs'),str(work/'test.c'),str(work/'assets.c'),str(ROOT/'main/font/ui_font.c'),str(ROOT/'main/font/ui_hanzi.c'),'-lz','-lm','-o',str(work/'test')],check=True)
 subprocess.run([str(work/'test'),str(work/'preview.raw')],check=True)
 if args.output:
  raw=(work/'preview.raw').read_bytes();assert len(raw)==684*1216
  def chunk(kind,data):return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
  rows=b''.join(b'\0'+raw[y*684:(y+1)*684] for y in range(1216))
  png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',684,1216,8,0,0,0,0))+chunk(b'IDAT',zlib.compress(rows,9))+chunk(b'IEND',b'')
  args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_bytes(png)
  print('Native firmware preview:',args.output.resolve(),'PNG bytes:',len(png))
