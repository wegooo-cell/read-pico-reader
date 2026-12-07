"""Exercise Pico RAW cache code with portrait framebuffer and heap stubs."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
impl = root / 'boards/pico/src/main/ui/ui_root_raw.c'
stubs = {
    'epdiy.h': '''
        #pragma once
        typedef struct { int x,y,width,height; } EpdRect;
        unsigned epd_get_rotation(void);
        int epd_width(void); int epd_height(void);
    ''',
    'esp_heap_caps.h': '''
        #include <stddef.h>
        #include <stdint.h>
        #define MALLOC_CAP_SPIRAM 1
        #define MALLOC_CAP_8BIT 2
        void *heap_caps_malloc(size_t bytes, uint32_t caps);
        void heap_caps_free(void *p);
        size_t heap_caps_get_free_size(uint32_t caps);
    ''',
    'esp_timer.h': '#include <stdint.h>\nint64_t esp_timer_get_time(void);\n',
    'settings.h': '''
        unsigned app_settings_system_contrast(void);
        unsigned app_settings_system_font_size(void);
    ''',
    'setup_state.h': '#include <stdbool.h>\nbool app_setup_english(void);\n',
    'ttf_font.h': '',
    'ui_kit.h': '#include "epdiy.h"\nEpdRect ui_rotate_rect_to_fb(EpdRect area);\n',
    'ui_root_style.h': '#include <stdint.h>\nvoid ui_root_background(uint8_t *fb);\n',
}
source = r'''
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "ui_root_raw.h"

enum { W=1216, H=684, BYTES=W*H/2 };
static uint8_t live[BYTES], expected[BYTES];
static unsigned orientation=3, scale=100, contrast=100, font=5;
static bool english, system_font=true, reject;
static size_t used, peak, limit=4*1024*1024;
static int64_t time_us=5000000;
static unsigned drawn[6];
unsigned epd_get_rotation(void) { return orientation; }
int epd_width(void) { return W; }
int epd_height(void) { return H; }
unsigned app_settings_system_contrast(void) { return contrast; }
unsigned app_settings_system_font_size(void) { return scale; }
bool app_setup_english(void) { return english; }
bool ui_text_pico_system_font(void) { return system_font; }
unsigned ttf_pico_raster_revision(void) { return font; }
int64_t esp_timer_get_time(void) { return time_us; }
void *heap_caps_malloc(size_t size, uint32_t caps) {
    assert(caps == 3);
    if (reject || size > limit-used) return NULL;
    size_t *p = malloc(sizeof(size_t) + size);
    assert(p); *p = size; used += size;
    if (used > peak) peak = used;
    return p+1;
}
void heap_caps_free(void *ptr) {
    size_t *p=(size_t *)ptr-1; used -= *p; free(p);
}
size_t heap_caps_get_free_size(uint32_t caps) { assert(caps == 3); return limit-used; }
EpdRect ui_rotate_rect_to_fb(EpdRect r) {
    if (orientation==3) return (EpdRect){r.y,H-r.x-r.width,r.height,r.width};
    return (EpdRect){W-r.y-r.height,r.x,r.height,r.width};
}
static void fill(uint8_t *fb, EpdRect area, uint8_t ink) {
    EpdRect r=ui_rotate_rect_to_fb(area);
    for (int y=r.y; y<r.y+r.height; ++y) memset(fb+y*W/2+r.x/2,ink,r.width/2);
}
void ui_root_background(uint8_t *fb) { fill(fb,(EpdRect){0,0,H,1096},0xee); }
static void step(uint8_t *fb, unsigned id, unsigned pos) {
    ++drawn[id];
    fill(fb,(EpdRect){24+id*12,180+pos*28,240,24},(id+pos+scale+contrast+font+english+system_font)&255);
}
static void clear_with_style(uint8_t *fb, bool white) {
    memset(fb,255,BYTES);
    if (!white) ui_root_background(fb);
    // Overlay cells outside raw strip.
    fill(fb,(EpdRect){44,16,120,20},0x11);
    fill(fb,(EpdRect){44,1112,120,20},0x22);
}
static void clear(uint8_t *fb) { clear_with_style(fb, false); }
static void rerender(const ui_root_raw_art_t *art) {
    clear_with_style(expected, art->white_background);
    for (unsigned i=0; i<art->steps; ++i) step(expected,art->id,i);
    drawn[art->id] -= art->steps;
}
int main(void) {
    const ui_root_raw_art_t settings={.id=1,.area={0,160,H,838},.steps=9,.draw_step=step};
    const ui_root_raw_art_t files={.id=0,.area={0,72,H,952},.steps=9,.draw_step=step};
    const ui_root_raw_art_t next={.id=2,.area={0,160,H,838},.steps=3,.draw_step=step};
    rerender(&settings);
    clear(live); ui_root_raw_draw(live,&settings);
    assert(drawn[1]==9 && !memcmp(live,expected,BYTES));
    clear(live); ui_root_raw_draw(live,&settings);
    assert(drawn[1]==9 && !memcmp(live,expected,BYTES));
    assert(!ui_root_raw_prime(&settings));

    for (unsigned i=0; i<files.steps; ++i) {
        assert(ui_root_raw_prime(&files));
        assert(drawn[0]==i+1);
    }
    assert(!ui_root_raw_prime(&files));
    rerender(&files);
    clear(live); ui_root_raw_draw(live,&files);
    assert(drawn[0]==9 && !memcmp(live,expected,BYTES) && peak<=1024*1024);

    assert(ui_root_raw_prime(&next));
    ui_root_raw_stop();
    rerender(&next);
    clear(live); ui_root_raw_draw(live,&next);
    assert(drawn[2]==4 && !memcmp(live,expected,BYTES));

    for (int change=0; change<6; ++change) {
        switch (change) {
            case 0: scale=130; break;
            case 1: contrast=125; break;
            case 2: ++font; break;
            case 3: english=true; break;
            case 4: system_font=false; break;
            case 5: orientation=1; break;
        }
        unsigned prior=drawn[1];
        rerender(&settings);
        clear(live); ui_root_raw_draw(live,&settings);
        assert(drawn[1]==prior+9 && !memcmp(live,expected,BYTES));
        clear(live); ui_root_raw_draw(live,&settings);
        assert(drawn[1]==prior+9 && !memcmp(live,expected,BYTES));
    }

    ui_root_raw_release(); assert(used==0);
    ui_root_raw_art_t home={.id=UI_ROOT_RAW_HOME_ART,.area={0,80,H,944},.steps=4,.draw_step=step,
                            .revision=1,.white_background=true};
    for (unsigned i=0; i<home.steps; ++i) assert(ui_root_raw_prime(&home));
    rerender(&home);
    clear_with_style(live,true); ui_root_raw_draw(live,&home);
    assert(drawn[5]==4 && !memcmp(live,expected,BYTES));
    ++home.revision;
    clear_with_style(live,true); ui_root_raw_draw(live,&home);
    assert(drawn[5]==8 && !memcmp(live,expected,BYTES));
    clear_with_style(live,true); ui_root_raw_draw(live,&home);
    assert(drawn[5]==8 && !memcmp(live,expected,BYTES));
    const size_t home_bytes=used;
    clear(live); ui_root_raw_draw(live,&settings);
    assert(used>home_bytes);
    ui_root_raw_trim_for_shelf(limit-home_bytes);
    assert(used==home_bytes);
    clear_with_style(live,true); ui_root_raw_draw(live,&home);
    assert(drawn[5]==8 && !memcmp(live,expected,BYTES));
    assert(peak<=1408*1024);
    ui_root_raw_release(); assert(used==0);
    reject=true;
    const unsigned prior=drawn[1];
    assert(!ui_root_raw_prime(&settings));
    rerender(&settings);
    clear(live); ui_root_raw_draw(live,&settings);
    assert(drawn[1]==prior+9 && !memcmp(live,expected,BYTES) && used==0);
    clear(live); ui_root_raw_draw(live,&settings);
    assert(drawn[1]==prior+18 && !memcmp(live,expected,BYTES) && used==0);
    puts("PASS: packed cold/warm bytes, live overlay borders, one step per prime, invalidation, memory ceiling and allocation fallback");
}
'''
with TemporaryDirectory(prefix="pico-root-raw-") as folder:
    path = Path(folder)
    for name, text in stubs.items():
        (path / name).write_text(text)
    (path / 'test.c').write_text(source)
    binary = path / 'test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-I', folder, '-I', str(impl.parent), str(impl), str(path/'test.c'), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
