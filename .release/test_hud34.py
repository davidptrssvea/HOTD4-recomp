"""Exercise the actual Rev A hook with guest memory and draw calls stubbed."""
from pathlib import Path
import tempfile, subprocess

host = (Path(__file__).resolve().parents[1]/"source/games/hotd4/src/host.c").read_text()
hook = host[host.index("static void h_hud_sprite_draw("):host.index("static void h_route_resolution(")]
code = r"""
#include <stdint.h>
#include <assert.h>
#include <math.h>
typedef struct { uint32_t esp,eax,edx; } CPU;
typedef enum { HUD_LAYOUT_DEFAULT, HUD_LAYOUT_CENTER, HUD_LAYOUT_BOSS, HUD_LAYOUT_GRAB,
 HUD_LAYOUT_CREDIT_P1, HUD_LAYOUT_CREDIT_P2, HUD_LAYOUT_SPLASH, HUD_LAYOUT_WARNING,
 HUD_LAYOUT_NAME_ENTRY_AIM, HUD_LAYOUT_AMMO_CROSS_P1, HUD_LAYOUT_AMMO_CROSS_P2 } HudSpriteLayout;
static HudSpriteLayout queuing_layout, seen;
static uint32_t caller;
enum { PLAYER_INDEX = 0x34 };
static int weapon_disabled_player=-1, seen_player;
static int w,h,screen_four_three,p2;
static union {float f; uint32_t bits;} x,y;
static float sx,sy;
static uint32_t rd32(uint32_t a){
 if(a==1000+0x484+8)return 4+p2;
 if(a==2000+0x34)return 1000;
 if(a==1000+0xd88)return 2000;
 assert(a==96||a==248||a==252);return a==96?caller:a==248?x.bits:y.bits;}
static void wr32(uint32_t a,uint32_t v){assert(a==248||a==252);if(a==248)x.bits=v;else y.bits=v;}
static int rd8(uint32_t a){assert(a==1000+0x34);return p2;}
static void lindbergh_window_size(int *a,int *b){*a=w;*b=h;}
static void push32(CPU*c,uint32_t v){assert(c->esp==100&&v==caller);}
static void lifted_boss_sprite_draw(CPU*c){seen_player=weapon_disabled_player;sx=x.f;sy=y.f;seen=queuing_layout;c->edx=0;}
""" + hook + r"""
static void draw(uint32_t addr,int offset,float a,float b){
 CPU c={100,1000+offset,200};caller=addr;x.f=a;y.f=b;
 queuing_layout=HUD_LAYOUT_WARNING; h_hud_sprite_draw(&c);
 assert(weapon_disabled_player==-1);assert(queuing_layout==HUD_LAYOUT_WARNING&&x.f==a&&y.f==b);
}
int main(void){
 int widths[]={960,1280,1920,2560,3840};
 for(int i=0;i<5;i++){
  w=widths[i];h=w*9/16;
  for(int j=0;j<=100;j++)for(int k=0;k<2;k++){
   float a=w*j*.01f,b=h*(100-j)*.01f;
   draw(k?0x080da483:0x080f8319,0,a,b);
   assert(seen==HUD_LAYOUT_CENTER);
   assert(fabsf((sx-320)*w*.75f/640+w*.5f-a)<.001f&&fabsf(sy*h/480-b)<.001f);
  }
 }
 for(p2=0;p2<2;p2++){
  int sign=p2?-1:1;
  draw(0x0816542b,0x484,50,100);
  assert(seen_player==p2);
  assert(seen==(p2?HUD_LAYOUT_CREDIT_P2:HUD_LAYOUT_CREDIT_P1));
  assert(fabsf(sx-50-sign*5.12f)<.001f&&fabsf(sy-85.6f)<.001f);
  draw(0x081688d5,1000+0x40,50,100);
  assert(seen_player==-1&&seen==(p2?HUD_LAYOUT_CREDIT_P2:HUD_LAYOUT_CREDIT_P1));
  draw(0x0816541c,0x3a0,50,100);
  assert(fabsf(sx-50-sign*8.53333f)<.001f&&fabsf(sy-135.52f)<.001f);
  draw(0x0816540d,0x2bc,50,100);
  assert(fabsf(sx-50-sign*7.68f)<.001f&&fabsf(sy-121.6f)<.001f);
 }
 draw(0x080da291,0,45,56);assert(seen==HUD_LAYOUT_BOSS&&sx==45&&sy==56);
 screen_four_three=1;draw(0x080da483,0,45,56);assert(sx==45&&sy==56);
 draw(0x0816540d,0x2bc,45,56);assert(sx==45&&sy==56);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)/"hud.c"
    path.write_text(code)
    exe=path.with_suffix(".exe")
    subprocess.run(["gcc","-std=c11",str(path),"-lm","-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print("PASS projected points, player anchors, gauge, 4:3 and matrix restoration")
