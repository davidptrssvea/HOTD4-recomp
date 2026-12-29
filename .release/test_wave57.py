"""Run Rev A's full-screen wave copy hook against stub guest memory."""
from pathlib import Path
import os
import subprocess
import tempfile

host = (Path(__file__).resolve().parents[1] / "source/games/hotd4/src/host.c").read_text()
hook = host[host.index("static void h_wave_copy("):host.index("static void install_movie_edges(")]
code = r"""
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
typedef struct { uint32_t esp; } CPU;
static uint32_t memory[128], expected_w, expected_h, calls;
static int width, height;
static unsigned wave_depth;
static uint32_t rd32(uint32_t addr) { assert(addr < sizeof memory); return memory[addr/4]; }
static void wr32(uint32_t addr, uint32_t v) { memory[addr/4] = v; }
#define A32(i) rd32(c->esp+4*(i))
static void push32(CPU *c, uint32_t v) { c->esp -= 4; wr32(c->esp,v); }
static void lindbergh_window_size(int *w, int *h) { *w = width; *h = height; }
static void original_copy_texture(CPU *c) {
    assert(c->esp == 60 && rd32(60) == 42);
    assert(rd32(128+0x8c) == expected_w && rd32(128+0x90) == expected_h);
    assert(wave_depth == !rd32(128+0x84));
    calls++;
    c->esp += 4;
}
""" + hook + r"""
static void check(int w,int h,int mode,unsigned cw,unsigned ch,int repair) {
    CPU c = {64};
    width = w; height = h; calls = 0;
    wr32(60,42); wr32(64,128); wr32(128+0x84,mode);
    wr32(128+0x8c,cw); wr32(128+0x90,ch);
    expected_w = repair ? w : cw; expected_h = repair ? h : ch;
    h_wave_copy(&c);
    assert(wave_depth == 0 && calls == 1 && c.esp == 64);
    assert(rd32(128+0x8c) == cw && rd32(128+0x90) == ch);
}
int main(void) {
    check(1920,1080,0,1920,1080,0);
    check(2560,1440,0,1920,1080,1);
    check(3840,2160,0,1920,1080,1);
    check(3840,2160,0,3840,2160,0);
    check(3840,2160,1,1920,1080,0);
    check(3840,2160,0,128,128,0);
    check(1280,720,0,1920,1080,0);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "wave.c"
    path.write_text(code)
    exe = path.with_suffix(".exe")
    subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("PASS wave copy size, projection exclusions and guest state restoration")
