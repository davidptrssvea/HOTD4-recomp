"""Check the real Rev. A ItemGet hook and its guest call convention."""
from pathlib import Path
import os, subprocess, tempfile
hooks=(Path(__file__).resolve().parents[1]/'source/games/hotd4/src/achievement_hooks.h').read_text()
assert '"_ZN13CItemBoxInner7ItemGetEv",achievement_item_get,&ach_item' in hooks
def function(name):
    start=hooks.index(name)
    return hooks[start:hooks.index('\n}',start)+2]
code=r"""
#include <assert.h>
#include <stdint.h>
typedef struct { uint32_t esp,eax; } CPU;
typedef void (*HleHandler)(CPU *);
static unsigned count, calls, playing, item, kind;
static uint32_t rd32(uint32_t a) {
    if (a==0x0a7117f8) return 3000;
    if (a==3000+0x34) return playing;
    if (a==100) return item;
    if (a==96) return 123;
    assert(a==2000+0x118 && item==2000);
    return kind;
}
static void push32(CPU *c,uint32_t v){assert(v==123);c->esp-=4;}
static void original(CPU *c){assert(c->esp==96);c->esp+=4;++calls;kind=0;}
static HleHandler ach_item=original;
static void host_achievement_unlock(int id){assert(id==9 && kind==0);++count;}
""" + function("static int achievement_playing(") + function("static void achievement_call(") + function("static void achievement_item_get(") + r"""
int main(void) {
    CPU c={100,0xdead};
    for(unsigned mode=0;mode<5;mode++)
        for(unsigned obj=0;obj<2;obj++)
            for(unsigned id=0;id<14;id++){
                unsigned before=count;
                item=obj?2000:0;kind=id;playing=mode;
                achievement_item_get(&c);
                assert(count==before+(mode==3 && obj && id==10));
                assert(c.esp==100);
            }
    assert(count==1 && calls==140);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)/'bus46.c'
    path.write_text(code)
    exe=path.with_suffix('.exe')
    subprocess.run([os.environ.get('CC','gcc'),'-Wall','-Werror',str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS bus event, item type, play state, null item, stack and original call')
