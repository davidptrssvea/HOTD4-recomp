"""Exercise the actual desktop copy dispatcher against a stub OpenGL context."""
from pathlib import Path
import tempfile,subprocess
src=(Path(__file__).resolve().parents[1]/'source/games/hotd4/src/host.c').read_text()
fn=src[src.index('static void wave_gl_copy('):src.index('/* Rev A SpkSpangle')]
test=r'''
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
typedef int GLint;
typedef unsigned GLuint;
typedef struct { unsigned a[8]; } CPU;
#define A32(i) c->a[i]
enum {GL_TEXTURE_2D=1, GL_VIEWPORT, GL_TEXTURE_BINDING_2D, GL_READ_FRAMEBUFFER_BINDING,
 GL_DRAW_FRAMEBUFFER_BINDING, GL_TEXTURE_WIDTH, GL_TEXTURE_HEIGHT};
static int wave_depth=1, GLEW_VERSION_3_0=1, vpw=1920, vph=1080, texture=3, readfb,drawfb;
static int width=3840,height=2160, fallback,blits,success=1;
static void lindbergh_window_size(int*w,int*h){*w=3840;*h=2160;}
static void glGetIntegerv(int id,int *v){
 if(id==GL_VIEWPORT){v[2]=vpw;v[3]=vph;}
 else *v=id==GL_TEXTURE_BINDING_2D?texture:id==GL_READ_FRAMEBUFFER_BINDING?readfb:drawfb;
}
#define glGetTexLevelParameteriv(target,level,id,val) (*(val)=(id)==GL_TEXTURE_WIDTH?width:height)
static int wave_blit(GLuint t,const GLint*vp,int w,int h){
 assert(t==3 && vp[2]==vpw && vp[3]==vph && w==3840 && h==2160);
 blits++;return success;
}
static void wave_original_gl_copy(CPU*c){(void)c;fallback++;}
'''+fn+r'''
static CPU cpu={{1,0,0,0,0,0,3840,2160}};
static void check(int expect,int pass){
 fallback=blits=0;wave_gl_copy(&cpu); assert(blits==expect && fallback==pass);
}
int main(void){
 check(1,0); success=0;check(1,1);success=1;
 vpw=3840;vph=2160;check(0,1);vpw=2560;vph=1440;check(1,0);
 vpw=0;check(0,1);vpw=1920;
 readfb=1;check(0,1);readfb=0;drawfb=1;check(0,1);drawfb=0;
 wave_depth=0;check(0,1);wave_depth=1;
 texture=0;check(0,1);texture=3;width=1920;check(0,1);width=3840;
 GLEW_VERSION_3_0=0;check(0,1);GLEW_VERSION_3_0=1;
 for(int i=0;i<8;i++){if(i==4||i==5)continue;cpu.a[i]++;check(0,1);cpu.a[i]--;}
 return 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'check.c'
    p.write_text(test)
    exe=p.with_suffix('.exe')
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror',str(p),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS scaling, native copy, subregions and fallback')
