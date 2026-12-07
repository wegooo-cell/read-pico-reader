#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Exercise real Pico interlacing and highlevel masks/commits against RC104 32-column physical bounds."""
from pathlib import Path
import subprocess
import tempfile
from home_cover_cache_host_test import function
from test_epd_difference_bounds import PREFIX
ROOT = Path(__file__).resolve().parents[1]
render = ROOT/'boards/pico/src/components/epdiy/src/render.c'
highlevel = ROOT/'components/epdiy/src/highlevel.c'
text = render.read_text()
start = text.index('__attribute__((optimize("O3"))) static inline int _interlace_line_unaligned(')
end = text.index('\nEpdRect epd_difference_image(\n', start)
unit = PREFIX + text[start:end] + r'''
#define W 1216
#define H 684
#define B (W*H/2)
#define ESP_LOGI(...) ((void)0)
#define _swap_int(a,b) do{int saved=(a);(a)=(b);(b)=saved;}while(0)
enum EpdRotation{EPD_ROT_LANDSCAPE,EPD_ROT_PORTRAIT,EPD_ROT_INVERTED_LANDSCAPE,EPD_ROT_INVERTED_PORTRAIT};
enum EpdDrawMode{MODE_DU=1,MODE_GL16=5,MODE_PACKING_1PPB_DIFFERENCE=0x100};
enum EpdDrawError{EPD_DRAW_SUCCESS,EPD_DRAW_EMPTY_LINE_QUEUE,EPD_DRAW_FAILED_ALLOC};
enum {MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2};
static void *heap_caps_aligned_alloc(size_t align,size_t size,int caps) {
 (void)align;(void)size;(void)caps;abort();
}
static void reader_white_mask(uint8_t *mask,const uint8_t *pixels,int w,int h,EpdRect area) {
 (void)mask;(void)pixels;(void)w;(void)h;(void)area;abort();
}
static void epd_lcd_set_phase_mask(const uint8_t *mask,int phase) {
 (void)mask;(void)phase;abort();
}
typedef struct{int unused;}EpdWaveform;
typedef struct{uint8_t *front_fb,*back_fb,*difference_fb;bool *dirty_lines;uint8_t *dirty_columns;const EpdWaveform *waveform;}EpdiyHighlevelState;
static _Alignas(16) uint8_t front[B],back[B],diff[W*H],cols[W/2],old[B];
static bool rows[H],full,fail,same,exact;
static int rotation,scans,checks;
static EpdRect expected;
static int epd_height(void){return H;}
static enum EpdRotation epd_get_rotation(void){return rotation;}
static EpdRect epd_full_screen(void){return(EpdRect){0,0,W,H};}
static int64_t esp_timer_get_time(void){return 0;}
static void hl_record_timing(int a,int b,int c){(void)a;(void)b;(void)c;}
static void epd_leading_skip_discard(void){}
static EpdRect epd_difference_image_cropped(const uint8_t*t,const uint8_t*f,EpdRect a,uint8_t*d,bool*r,uint8_t*c){return epd_difference_image_base(t,f,a,W,H,d,r,c);}
static unsigned pixel(const uint8_t*p,int x,int y){return(p[y*W/2+x/2]>>(4*(x&1)))&15;}
static bool inside(int x,int y){return x>=expected.x&&x<expected.x+expected.width&&y>=expected.y&&y<expected.y+expected.height;}
static enum EpdDrawError epd_draw_base(EpdRect a,const uint8_t*d,EpdRect crop,enum EpdDrawMode m,int t,const bool*r,const uint8_t*c,const EpdWaveform*w){
 (void)a;(void)crop;(void)m;(void)t;(void)w;
 assert(!memcmp(back,old,B));++scans;
 for(int y=0;y<H;++y)for(int x=0;x<W;++x){
  bool driven=r[y]&&((c[x/2]>>(4*(x&1)))&15);
  // Gray-to-gray GL16 can drive even unchanged pixels: check the mask, not only framebuffer values.
  assert(!driven||inside(x,y));
  if(full&&inside(x,y))assert(driven);
  if(driven)assert(d[y*W+x]==((pixel(front,x,y)<<4)|pixel(old,x,y)));
 }
 return fail?EPD_DRAW_EMPTY_LINE_QUEUE:EPD_DRAW_SUCCESS;
}
'''
unit += function('_inverse_rotated_area', highlevel)+'\n'+function('reader_dilate_masks', highlevel)+'\n'+function('hl_update_area', highlevel)
unit += r'''
static void check(EpdRect logical){
 // Independent rotation oracle; no use of the production transform for expected bounds.
 switch(rotation){
 case 0:expected=logical;break;
 case 1:expected=(EpdRect){W-logical.y-logical.height,logical.x,logical.height,logical.width};break;
 case 2:expected=(EpdRect){W-logical.x-logical.width,H-logical.y-logical.height,logical.width,logical.height};break;
 default:expected=(EpdRect){logical.y,H-logical.x-logical.width,logical.height,logical.width};break;
 }
 memset(back,0x99,B);memset(front,0x99,B);
 // RC104 scans and commits complete physical columns in groups of 32.
 int dirty_x=expected.x;
 int right=(expected.x+expected.width+31)/32*32;
 if(!exact){expected.x=expected.x/32*32;expected.width=(right<W?right:W)-expected.x;}
 // Pending changes outside the aligned physical crop must not be committed.
 if(!same)for(int y=0;y<H;++y)for(int x=0;x<W;x+=7)front[y*W/2+x/2]^=(uint8_t)(15u<<(4*(x&1)));
 if(!same)front[expected.y*W/2+dirty_x/2]^=(uint8_t)(7u<<(4*(dirty_x&1)));
 memcpy(old,back,B);scans=0;
 EpdiyHighlevelState h={front,back,diff,rows,cols,NULL};
 assert(hl_update_area(&h,MODE_GL16,25,logical,full,exact,0,0,-1)==(fail?EPD_DRAW_EMPTY_LINE_QUEUE:EPD_DRAW_SUCCESS));
 assert(scans==1);
 for(int y=0;y<H;++y)for(int x=0;x<W;++x){
  assert(pixel(back,x,y)==(!fail&&inside(x,y)?pixel(front,x,y):pixel(old,x,y)));
 }
 ++checks;
}
int main(void){
 for(int e=0;e<2;++e){exact=e;
 for(rotation=0;rotation<4;++rotation)for(int f=0;f<2;++f)for(int failure=0;failure<2;++failure){
  full=f;fail=failure;
  if(rotation&1){
   check((EpdRect){0,0,H,1204}); // Immersive body, including padding in its final physical column group.
   check((EpdRect){0,80,H,1088});check((EpdRect){0,176,H,872});
   check((EpdRect){0,1204,H,12}); // Footer lies in the same aligned group as the body edge.
  }
  check((EpdRect){11,13,61,35});check((EpdRect){32,32,64,64});
  for(int x=0;x<4;++x)for(int n=1;n<=3;++n)check((EpdRect){x,9,n,3});
 }
 }
 full=true;fail=false;same=true;
 for(rotation=1;rotation<4;rotation+=2)check((EpdRect){0,0,H,1204});
 // No-op/empty updates must not submit a scan or alter either framebuffer.
 EpdiyHighlevelState h={front,back,diff,rows,cols,NULL};
 rotation=0;scans=0;
 assert(hl_update_area(&h,MODE_GL16,25,(EpdRect){0,0,W,H},false,false,0,0,-1)==EPD_DRAW_SUCCESS);
 assert(hl_update_area(&h,MODE_GL16,25,(EpdRect){0,0,0,3},true,false,0,0,-1)==EPD_DRAW_SUCCESS);
 assert(!scans&&!memcmp(front,back,B));
 // Nonaligned reading body neighbors the first row of the real footer.
 // Body has one changed pixel in the same on-screen row as changed page digits.
 exact=true;rotation=3;fail=false;full=false;
 memset(front,0xff,B);memset(back,0xff,B);
 front[33*W/2+1045/2]=0x0f;
 front[33*W/2+1051/2]=0x0f;
 front[33*W/2+1057/2]=0x0f;
 memcpy(old,back,B);
 expected=(EpdRect){176,0,872,H};
 assert(hl_update_area(&h,MODE_GL16,25,(EpdRect){0,176,H,872},false,true,0,0,-1)==EPD_DRAW_SUCCESS);
 assert(pixel(back,1045,33)==0&&pixel(back,1051,33)==15&&pixel(back,1057,33)==15);
 memcpy(old,back,B);
 expected=(EpdRect){1051,33,7,1};
 assert(hl_update_area(&h,MODE_DU,25,(EpdRect){H-34,1051,1,7},false,true,0,0,-1)==EPD_DRAW_SUCCESS);
 assert(pixel(back,1051,33)==0&&pixel(back,1057,33)==0);
 puts("PASS: text and footer sharing a32-column group retain independent, exact physical history");
 puts("PASS: real Pico diff/highlevel 32-column scan masks and success-only commits; immersive/footer/standard crops,4 rotations,odd nibbles,narrow/aligned areas and failures");
}
'''
with tempfile.TemporaryDirectory(prefix='pico-reader-crop-') as temp:
    folder=Path(temp);(folder/'esp_attr.h').write_text('#define IRAM_ATTR\n')
    c=folder/'test.c';c.write_text(unit);exe=folder/'test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-Wno-unknown-attributes',
                    '-Wno-pointer-to-int-cast','-fsanitize=address,undefined','-I'+temp,str(c),
                    str(ROOT/'components/epdiy/src/riscv_pixels.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
