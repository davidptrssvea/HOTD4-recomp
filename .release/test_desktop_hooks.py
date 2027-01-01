"""Compile the movie and absolute gun hooks with synthetic guest/input data."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / "source"
host = (root / "games/hotd4/src/host.c").read_text()
raw = (root / "lindberghrecomp/src/runtime/input_options.h").read_text()
movie = host[host.index("static void h_movie_load("):host.index("static void install_movie_aspect(")]
shake = raw[raw.index("static int raw_suspended;"):raw.index("static float input_mouse_speed;")]
accel = host[host.index("static void h_gun_accel("):host.index("/* GetSpriteResolution(")]
code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
typedef struct { uint32_t esp,eax,edx; } CPU;
static int width, height, screen_four_three, input_active_mode;
static uint32_t mem[512], ticks;
static uint32_t rd32(uint32_t addr) { return mem[addr/4]; }
static void wr32(uint32_t addr,uint32_t v) { mem[addr/4]=v; }
static void push32(CPU *c,uint32_t v) { c->esp-=4; wr32(c->esp,v); }
static void lifted_movie_load(CPU *c) { c->esp+=4; }
static void lindbergh_window_size(int *w,int *h) { *w=width; *h=height; }
enum {CAB_P1_RELOAD=1,CAB_P2_RELOAD=2};
static uint32_t SDL_GetTicks(void) { return ticks; }
""" + movie + shake + r"""
static uint32_t g_gun_adjust[2]={100,200};
static unsigned host_cabinet_buttons(void) { return gun_shake_buttons(); }
#ifdef _WIN64
static int host_solo_player(void) { return 0; }
static int caught;
static int hotd4_grab_active(void) { return caught; }
static int host_hotd4_raw_shake(void) { return gun_shake_enabled && input_active_mode==2; }
static int mouse_grab_shake(void) { return -1; } /* raw input */
#endif
""" + accel + r"""
static void check_movie(int w,int h,int four,int inset,int guard) {
    CPU c={64,0,0};
    width=w; height=h; screen_four_three=four;
    wr32(64,128); wr32(68,1);
    uint32_t base=128+0x98+0xc4;
    for(int i=0;i<4;i++){
        float x=(i&1)?(four?640:1280)-inset:inset;
        float y=i<2?0:(four?480:768);
        memcpy(&mem[(base+i*24)/4],&x,4);
        memcpy(&mem[(base+i*24+4)/4],&y,4);
        wr32(base+i*24+16,1234);
    }
    h_movie_load(&c);
    assert(c.esp==64);
    for(int i=0;i<4;i++){
        float x,y;
        memcpy(&x,&mem[(base+i*24)/4],4);
        memcpy(&y,&mem[(base+i*24+4)/4],4);
        float edge=inset*w/(four?640.f:1280.f)-guard;
        assert(x==((i&1)?w-edge:edge) && y==(i<2?0:h));
        assert(rd32(base+i*24+16)==1234);
        if(guard){
            float sample=(0.5f-edge)*w/(w-2*edge);
            assert(sample>1.5f);
        }
    }
}
int main(void) {
    check_movie(1280,720,0,0,2);
    check_movie(1920,1080,0,0,2);
    check_movie(2560,1440,0,0,3);
    check_movie(3840,2160,0,0,4);
    check_movie(1920,1080,0,64,0);
    check_movie(1280,960,1,0,0);
    input_active_mode=2;
    gun_shake_enabled=1;
    assert(!hide_movie_reticle && !hide_grab_reticle && !reticle_grab_active && movie_reticle_frame==~0u);
    for(int threshold=6;threshold<=12;threshold+=3) {
        gun_shake_percent=threshold;
        for(int p=0;p<2;++p) {
            for(int dist=threshold*10-1;dist<=threshold*10;++dist) {
                memset(gun_shake,0,sizeof gun_shake);
                for(int i=0;i<4;i++)gun_shake_report(p,1,1,400,400+(i%2)*dist,1600,1000,ticks+=80);
                assert(gun_shake_buttons()==(dist==threshold*10 ? (1u<<p) : 0));
            }
#ifdef _WIN64
            CPU c={64,300,304};
            wr32(c.esp+16,g_gun_adjust[p]+12);
            caught=0;
            h_gun_accel(&c);
            assert(rd32(c.eax));
            caught=1;
            h_gun_accel(&c);
            assert(rd32(c.eax));
            ticks+=60;
            h_gun_accel(&c);
            assert(!rd32(c.eax) && !rd32(c.edx));
            caught=0;
#endif
        }
    }
    gun_shake_percent=6;
    memset(gun_shake,0,sizeof gun_shake);
    for(int p=0;p<2;p++){
        for(int i=0;i<4;i++){
            gun_shake_report(p,1,1,400,400+(i%2)*65,1920,1080,ticks+=90);
            gun_shake_report(p,0,0,0,0,1920,1080,ticks+=1);
            if(i<3)assert(!gun_shake_buttons());
        }
        gun_shake_report(p,1,1,0,0,1920,1080,ticks+=1);
        assert(gun_shake_buttons()==(1u<<p));
        ticks+=60;assert(!gun_shake_buttons());
        for(int i=0;i<8;i++){
            gun_shake_report(p,1,1,400,400+(i%2)*50,1920,1080,ticks+=72);
            assert(!gun_shake_buttons());
        }
        for(int i=0;i<4;i++){
            gun_shake_report(p,0,1,400,400+(i%2)*120,1920,1080,ticks+=80);
            assert(!gun_shake_buttons());
        }
    }
    memset(gun_shake,0,sizeof gun_shake);
    for(int p=0;p<2;p++){
        int h=p?2160:720;
        GunShake *s=&gun_shake[p];
        ticks=UINT32_MAX-220;
        gun_shake_enabled=1;
        for(int i=0;i<20;i++)gun_shake_sample(s,h/2+i%2,h,ticks++);
        assert(!gun_shake_buttons());
        for(int i=0;i<3;i++){
            ticks+=90;
            gun_shake_sample(s,h/2+(i%2?0:h/8),h,ticks);
            if(i<2)assert(!gun_shake_buttons());
        }
        gun_shake_enabled=0; assert(!gun_shake_buttons());
        gun_shake_enabled=1; input_active_mode=3; assert(!gun_shake_buttons());
        input_active_mode=2; raw_suspended=1; assert(!gun_shake_buttons());
        raw_suspended=0; ticks+=59; assert(gun_shake_buttons()==(1u<<p));
        CPU c={64,300,304};
        wr32(c.esp+16,g_gun_adjust[p]+12);
        h_gun_accel(&c);
        assert(rd32(c.eax)==0x3f800000 && rd32(c.edx)==0x3f800000);
        ticks++; assert(!gun_shake_buttons());
        for(int i=0;i<15;i++)h_gun_accel(&c);
        assert(!rd32(c.eax) && !rd32(c.edx));
        for(int i=0;i<8;i++){
            ticks+=400;
            gun_shake_sample(s,h/2+(i%2?0:h/6),h,ticks);
            assert(!gun_shake_buttons());
        }
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "desktop.c"
    path.write_text(code)
    exe = path.with_suffix(".exe")
    flags = [] if os.name == "nt" else ["-lm"]
    subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", "-Wall", "-Wextra",
                    "-Werror", str(path), "-o", str(exe), *flags], check=True)
    subprocess.run([str(exe)], check=True)
print("PASS movie edge coverage and per-player vertical shake")
