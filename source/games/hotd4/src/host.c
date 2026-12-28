/*
 * host.c - run recompiled The House of the Dead 4.
 *
 * There is very little to do here, and that is the point. The runtime maps the
 * game where it was linked and builds the stack the kernel would have; the
 * lifted code is the game. This just hands control over at the ELF's entry
 * point and gets out of the way.
 *
 * Everything the game reaches for that is not its own code - libc, OpenGL,
 * sound, the JVS I/O board - arrives as hle_call(), and the handlers live in
 * hle_*.c next to this file. A handler that is missing aborts naming itself,
 * so the way to work on this port is to run it and read what it asks for.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "xr_overlay.h"
#include "game_profile.h"
#include "high_scores.h"
#include "gameplay_options.h"
#include "nn_culling.h"
#include "lindbergh_rt.h"
extern HleHandler dispatch_lifted(uint32_t va);

#if defined(_WIN32) && !defined(LINDBERGH_OPENXR)
#include <SDL.h>
#endif

#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
#include "gl_posix.h"
/* Sofdec draws up to two movies. Only their planar textures should
 * sample the last texel instead of blending U/V with a black border.
 * The renderer sets GL_CLAMP again at draw time, after allocation. */
static HleHandler movie_create, movie_destroy, original_tex_parameter;
static struct { uint32_t display; GLuint plane[3]; } movie_slots[2];

static void forget_movie(uint32_t display)
{
    for (unsigned i = 0; i < 2; ++i)
        if (movie_slots[i].display == display) movie_slots[i].display = 0;
}

static void h_movie_create(CPU *c)
{
    uint32_t display = A32(0);
    forget_movie(display);
    push32(c, rd32(c->esp - 4));
    movie_create(c);
    /* MlSfdDisplay has U and V surfaces at +0xc/+0x10 only for YUV.
     * The next three fields hold the corresponding GL texture names. */
    if (!rd32(display + 0xc) || !rd32(display + 0x10)) return;
    for (unsigned i = 0; i < 2; ++i) {
        if (movie_slots[i].display) continue;
        movie_slots[i].display = display;
        for (unsigned j = 0; j < 3; ++j)
            movie_slots[i].plane[j] = rd32(display + 0x14 + 4*j);
        break;
    }
}

static void h_movie_destroy(CPU *c)
{
    forget_movie(A32(0));
    push32(c, rd32(c->esp - 4));
    movie_destroy(c);
}

static void h_movie_wrap(CPU *c)
{
    if ((movie_slots[0].display || movie_slots[1].display) &&
        A32(0) == GL_TEXTURE_2D && A32(2) == GL_CLAMP &&
        (A32(1) == GL_TEXTURE_WRAP_S || A32(1) == GL_TEXTURE_WRAP_T)) {
        GLint bound = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        for (unsigned i = 0; bound && i < 2; ++i) {
            if (!movie_slots[i].display) continue;
            for (unsigned j = 0; j < 3; ++j) {
                if (movie_slots[i].plane[j] != (GLuint)bound) continue;
                glTexParameteri(GL_TEXTURE_2D, A32(1), GL_CLAMP_TO_EDGE);
                return;
            }
        }
    }
    original_tex_parameter(c);
}

/* Rev A SpkSpangleCopyTexture::ServerDraw, full-screen path only.
 * A cached smaller copy leaves the top/right of the distortion texture
 * stale. Mode zero copies the viewport. Projected effects use other modes. */
static HleHandler original_copy_texture;
static void h_wave_copy(CPU *c)
{
    uint32_t self = A32(0), caller = rd32(c->esp - 4);
    int w, h;
    lindbergh_window_size(&w, &h);
    uint32_t cw = rd32(self + 0x8c), ch = rd32(self + 0x90);
    int repair = !rd32(self + 0x84) && cw == 1920 && ch == 1080 &&
                 w >= 1920 && h >= 1080 &&
                 (w > 1920 || h > 1080);
    if (repair) {
        wr32(self + 0x8c, w);
        wr32(self + 0x90, h);
    }
    push32(c, caller);
    original_copy_texture(c);
    if (repair) {
        wr32(self + 0x8c, cw);
        wr32(self + 0x90, ch);
    }
}

static void install_movie_edges(void)
{
    uint32_t create = guest_symbol("_ZN12MlSfdDisplay13CreateTextureEv");
    uint32_t destroy = guest_symbol("_ZN12MlSfdDisplay14DestroyTextureEv");
    movie_create = create ? dispatch_lifted(create) : NULL;
    movie_destroy = destroy ? dispatch_lifted(destroy) : NULL;
    original_tex_parameter = g_hle_handlers[HLE_glTexParameteri];
    if (movie_create && movie_destroy && original_tex_parameter &&
        guest_override_va("Sofdec texture creation", create, h_movie_create) &&
        guest_override_va("Sofdec texture release", destroy, h_movie_destroy))
        g_hle_handlers[HLE_glTexParameteri] = h_movie_wrap;
    else
        fprintf(stderr, "[movie] edge sampling fix unavailable\n");
}

#endif

/* Use the original emitter variants and lifecycle. The optional stronger
 * body-hit variant does not replace severed-limb, head or boss effects. */
static HleHandler lifted_blood_ctor;
static void h_blood_ctor(CPU *c)
{
    uint32_t args=c->esp,self=rd32(args),type=rd32(args+12),scale_bits=rd32(args+24);
    int enhanced=gameplay_blood_splatter() && type==1;
    if(enhanced){
        float scale;memcpy(&scale,&scale_bits,4);
        if(isfinite(scale) && scale>0 && scale<=8){
            scale*=1.25f;uint32_t bits;memcpy(&bits,&scale,4);wr32(args+24,bits);
        }
        wr32(args+12,type+1);
    }
    push32(c,rd32(args-4));lifted_blood_ctor(c);
    if(enhanced){wr32(args+12,type);wr32(args+24,scale_bits);}
    static int log=-1;
    if(log<0){const char *v=getenv("LINDBERGH_BLOOD_LOG");log=v && !strcmp(v,"1");}
    if(log){extern unsigned g_frame;fprintf(stderr,"[blood] frame %u: original %u, selected %u, active %u\n",g_frame,type,enhanced?type+1:type,rd32(self+0x78));}
}
static void install_blood_effects(void)
{
    const char *name="_ZN12CBloodEffectC9EP6MlTaskPPS_iP12KfVectorNNGLS5_f";
    lifted_blood_ctor=dispatch_lifted(guest_symbol(name));
    if(lifted_blood_ctor)guest_override(name,h_blood_ctor);
}

/* The gun, at the two functions the game's gun code reads it through. Both
 * take the board's raw words and the game's stored calibration; a mouse needs
 * neither, so they answer from the pointer directly.
 *
 * GetAdjstGunPos(&x, &y, rawx, rawy, adjust, ...) -> on screen. The position
 * is a byte each, 0..255 across the whole screen. Register arguments: eax =
 * &x, edx = &y. The pointer outside the window is off the screen. */
static uint32_t g_gun_adjust[2];   /* each player's calibration, as GetAdjstGunPos gets it */
static void h_gun_pos(CPU *c)
{
    /* the stack: raw x, raw y, adjust, player - player 2's gun (dual
     * wielding) answers from the second pointer, not the first */
    uint32_t player = rd32(c->esp + 20);
    if (player < 2) g_gun_adjust[player] = rd32(c->esp + 16);
    int mx, my, w, h;
    if ((player^host_solo_player()) == 1) { if (!host_gun2_state(&mx, &my)) mx = my = -100000; }
    else host_mouse_state(&mx, &my, NULL);
    lindbergh_window_size(&w, &h);
    int on = mx >= 0 && my >= 0 && mx < w && my < h;
    /* the nearest of the 256 gun steps, first and last on the window's edges */
    long x = ((long)mx * 255 + (w - 1) / 2) / (w > 1 ? w - 1 : 1),
         y = ((long)my * 255 + (h - 1) / 2) / (h > 1 ? h - 1 : 1);
    wr8(c->eax, (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x));
    wr8(c->edx, (uint8_t)(y < 0 ? 0 : y > 255 ? 255 : y));
    c->eax = on;
}

/* The arcade also treats loss of gun tracking as an unconditional reload.
 * Keep the position result, but let the host's trigger/reload policy decide
 * when to reload. Otherwise simply pointing off screen bypasses the option. */
static HleHandler lifted_gun_mainproc;
static void h_gun_mainproc(CPU *c)
{
    uint32_t input=c->edx,player=c->ecx&0xff;
    push32(c,rd32(c->esp-4));lifted_gun_mainproc(c);
    if(player<2)wr32(input+0x0c,(host_cabinet_buttons() & (player?CAB_P2_RELOAD:CAB_P1_RELOAD))!=0);
}
static void install_gun_reload_policy(void)
{
    const char *name="_ZN7CGunMgr8MainProcEPNS_9INPUT_SETEh";
    lifted_gun_mainproc=dispatch_lifted(guest_symbol(name));
    if(lifted_gun_mainproc)guest_override(name,h_gun_mainproc);
}

#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
/* Rev A CPlayerMgr::GetCatchType checks these three grab/struggle flags.
 * Special has a different manager layout; never reuse its offsets here. */
static int mouse_grab_shake(void)
{
    uint32_t manager = rd32(0x0a7117a8u);
    int caught = manager && (rd32(manager + 0x54) || rd32(manager + 0x74) || rd32(manager + 0x7c));
    int shake = host_mouse_shake(caught);
    return caught ? shake : -1;
}

static unsigned mouse_grab_buttons(unsigned buttons)
{
    int shake = mouse_grab_shake();
    if (shake >= 0) {
        unsigned reload=host_solo_player()?CAB_P2_RELOAD:CAB_P1_RELOAD;
        unsigned firemode=host_solo_player()?CAB_P2_FIREMODE:CAB_P1_FIREMODE;
        buttons &= ~(reload | firemode);
        if (shake) buttons |= reload;
    }
    return buttons;
}
#endif

/* The reload. A House of the Dead 4 gun has an accelerometer and the game
 * reloads when it is shaken. GetAdjstGunAccel(&a, &b, rawa, rawb, adjust)
 * gives the two axes as 0..1 past the calibrated dead zone, and anything over
 * zero is a shake. Outside grabs, the cabinet's reload input (the right
 * button or pointer leaving the window) shakes it for a quarter second.
 * During desktop mouse grabs, only actual back-and-forth motion contributes;
 * old reload pulses must not carry over into a new grab. Register arguments:
 * eax = &a, edx = &b. */
static void h_gun_accel(CPU *c)
{
    /* whose gun: its calibration sits 12 bytes past the same player's
     * position calibration (GetAdjstGunPos's, recorded above) */
    uint32_t adj = rd32(c->esp + 16);
    int pl = g_gun_adjust[1] && adj == g_gun_adjust[1] + 12;
    static unsigned left[2];
    int shake = -1;
#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
    if (pl==host_solo_player()) shake = mouse_grab_shake();
#endif
    float v;
    if (shake >= 0) {
        left[pl] = 0;
        v = shake ? 1.0f : 0.0f;
    } else {
        if (host_cabinet_buttons() & (pl ? CAB_P2_RELOAD : CAB_P1_RELOAD)) left[pl] = 15;
        v = left[pl] ? 1.0f : 0.0f;
        if (left[pl]) left[pl]--;
    }
    uint32_t bits; memcpy(&bits, &v, 4);
    wr32(c->eax, bits);
    wr32(c->edx, bits);
}

/* GetSpriteResolution(&w, &h) -> screen ratio. The game lays its 2D out for
 * two monitors only: the cabinet's 1280x768 (ratio 2) and 640x480 (every
 * other shape, positions in 640x480 pixels). It then converts those with the
 * sprite resolution, which for a 16:9 monitor is the monitor's own 1280x720,
 * so the HUD came out at half size in the top-left. In a 16:9 mode the sprite
 * resolution is 640x480, matching the layout; the runtime then draws that
 * 4:3 layout at its own shape in the 16:9 frame (host_hud_widen). */
static int movie_aspect_active, screen_four_three;
static void h_four_three_ratio(CPU*c){c->eax=1;}

static void h_sprite_res(CPU *c)
{
    /* The camera asks too, for the 3D viewport: it gets the monitor's own
     * size, or the 3D would render at 640x480. The return address is just
     * below the stack pointer once the override is entered. */
    uint32_t ret = rd32(c->esp - 4);
    int w = 640, h = 480;
    int movie = ret == 0x0807cda4 || ret == 0x0807ca19;
    if (movie && movie_aspect_active) {
        /* Stock widescreen sprite canvas: keep the original Sofdec layout
         * arithmetic in its own units, including its type-specific crop. */
        wr32(c->eax,screen_four_three?640:1280);wr32(c->edx,screen_four_three?480:768);c->eax=screen_four_three?1:2;
        return;
    }
    if ((ret >= 0x08210c14 && ret < 0x082127c4) || movie)
        lindbergh_window_size(&w, &h);
    wr32(c->eax, (uint32_t)w);
    wr32(c->edx, (uint32_t)h);
    c->eax = screen_four_three?1:5; /* native 4:3 or widescreen layout */
}

/* CSofdecMgr::Load builds four 24-byte texture vertices at +0x98.
 * The stock wide canvas is 1280x768 (GetSpriteResolution, ratio 2).
 * Constructor constants 1280, 960, 120 mix canvas and target units when
 * handed a high-resolution framebuffer. Preserve the original calculation,
 * then map the finished quad, with its original UVs/crop, to the target. */
extern HleHandler dispatch_lifted(uint32_t va);
static HleHandler lifted_movie_load;
static void h_movie_load(CPU *c)
{
    uint32_t manager=rd32(c->esp);
    int slot=(int)rd32(c->esp+4),movie=(int)rd32(c->esp+8);
    int type=(int)rd32(c->esp+16);
    push32(c,rd32(c->esp-4));
    lifted_movie_load(c);
    if(slot<0 || slot>=2 || movie<0 || movie>=79)return;
    int width,height;lindbergh_window_size(&width,&height);
    if(width<=0 || height<=0)return;
    float sx=width/(screen_four_three?640.0f:1280.0f),sy=height/(screen_four_three?480.0f:768.0f);
    uint32_t vertices=manager+0x98+(uint32_t)slot*0xc4;
    float raw[8],mapped[8];
    for(unsigned i=0;i<4;i++){
        uint32_t vertex=vertices+i*24;
        uint32_t bx=rd32(vertex),by=rd32(vertex+4);
        float x,y;memcpy(&x,&bx,4);memcpy(&y,&by,4);
        raw[2*i]=x;raw[2*i+1]=y;
        x*=sx;y*=sy;mapped[2*i]=x;mapped[2*i+1]=y;
        memcpy(&bx,&x,4);memcpy(&by,&y,4);wr32(vertex,bx);wr32(vertex+4,by);
    }
    fprintf(stderr,"[movie-aspect] id=%d type=%d source=(%.3f,%.3f)-(%.3f,%.3f) mapped=(%.3f,%.3f)-(%.3f,%.3f) target=%dx%d\n",
        movie,type,raw[0],raw[1],raw[6],raw[7],mapped[0],mapped[1],mapped[6],mapped[7],width,height);
}
static void install_movie_aspect(void)
{
    const char *name="_ZN10CSofdecMgr4LoadEiij8eSfdType";
    lifted_movie_load=dispatch_lifted(guest_symbol(name));
    if(lifted_movie_load && guest_override(name,h_movie_load))movie_aspect_active=1;
    else {fprintf(stderr,"[movie-aspect] original layout hook unavailable\n");exit(1);}
}

/* whether the HUD keeps to the screen's edges, or stays a centred 4:3 block */
static int hud_anchored(void) { return 1; }

/* What the runtime needs to know about this game (game_profile.h). */
static const LgGameProfile k_profile = {
    .solo_characters = 1,
    .title = "The House of the Dead 4",
    /* The monitor the game draws for. 16:9 is the board's 1360x768 mode - its
     * DIP switches have no 1280x720 one - and the game renders and aims for
     * 1360x768, so the frame is that size too and the window scales it.
     * LINDBERGH_WIDTH/HEIGHT pick another mode (1280x768 is the cabinet's). */
    .width = 1360, .height = 768,
    /* The gun goes straight to the game (h_gun_pos above), so the cabinet's
     * raw gun words carry the pointer as is too: no correction. */
    .aim = { 1, 0, 1, 0 },
    .vr = {
        .gun_model = XO_GUN_TP9,    /* a B&T TP9 in the player's hand */
        .title = "The House of the Dead 4 VR",
        /* In the headset the game draws its 640x480 mode, which the
         * runtime's stereo (stereo.c) scales to each eye; the screen in front
         * of you is 4:3 and the HUD sits on it as the game lays it out. */
        .width = 640, .height = 480,
        .scale = 1,
        .depth_read = LG_DEPTH_AUTO,
        /* GL on its own thread: in play the game thread is the limit (85-100%
         * of a core, the GPU 40-60% busy), a third of it the GL calls */
        .gl_thread = 1,
        /* RionRage HOTD4 profile: 45 degree, 4:3 perspective sprite camera. */
        .hud_lens = 1.8107f,
    },
};

#if defined(_WIN32) && !defined(LINDBERGH_OPENXR)
extern HleHandler dispatch_lifted(uint32_t va);

static HleHandler lifted_practice_stage_init;
static HleHandler lifted_practice_end_frame;
static unsigned practice_chapter;
static int practice_started;
static SDL_atomic_t practice_restart;
extern unsigned g_frame;
#if defined(_WIN64) && !defined(LINDBERGH_VULKAN)
extern int host_hotd4_restart_key(int key);
extern int host_hotd4_start_binding(void);
#else
static int host_hotd4_restart_key(int key){return key==SDLK_F6;}
static int host_hotd4_start_binding(void){return SDLK_RETURN;}
#endif

enum { PRACTICE_RESTART_EXIT = 74 };

static int SDLCALL practice_key(void *unused, SDL_Event *event)
{
    (void)unused;
    if (event->type == SDL_KEYDOWN && !event->key.repeat &&
        host_hotd4_restart_key(event->key.keysym.sym))
        SDL_AtomicSet(&practice_restart, 1);
    return 1;
}

static void h_practice_end_frame(CPU *c)
{
    static int watching;
    if (!watching) {
        SDL_AddEventWatch(practice_key, NULL);
        watching = 1;
    }
    if (SDL_AtomicGet(&practice_restart)) {
        fprintf(stderr, "[practice] restart chapter %u\n", practice_chapter);
        exit(PRACTICE_RESTART_EXIT);
    }

    push32(c, rd32(c->esp - 4));
    lifted_practice_end_frame(c);

    // Use the normal Start binding until the game's first stage initializes.
    // The regular SDL input path inserts credits if needed.
    if (!practice_started && g_frame % 30 == 0) {
        SDL_Event key;
        SDL_zero(key);
        key.type = SDL_KEYDOWN;
        key.key.state = SDL_PRESSED;
        key.key.keysym.sym = host_hotd4_start_binding();
        key.key.keysym.scancode = SDL_GetScancodeFromKey(key.key.keysym.sym);
        SDL_PushEvent(&key);
        key.type = SDL_KEYUP;
        key.key.state = SDL_RELEASED;
        SDL_PushEvent(&key);
    }
}

static void h_practice_stage_init(CPU *c)
{
    uint32_t marker_offset = 0, saved_offset = 0;
    if (!practice_started) {
        uint32_t stage = practice_chapter - 1;
        uint32_t game = rd32(c->esp);
        // CEvtMgr selects scene 0 from a table of chapter pointers. Marker 2
        // normally skips the load commands because the preceding chapter
        // already ran them. For this call, start at the first real command.
        uint32_t scene = rd32(0x084c8d20 + 4 * stage);
        uint32_t markers = rd32(scene + 4);
        uint32_t count = rd32(scene + 8);
        for (uint32_t i = 0; i < count; i++) {
            if (rd32(markers + 8 * i) == 2) {
                marker_offset = markers + 8 * i + 4;
                saved_offset = rd32(marker_offset);
                wr32(marker_offset, 3);
                break;
            }
        }
        if (!marker_offset) {
            fprintf(stderr, "[practice] no chapter entry found\n");
            exit(1);
        }
        wr32(game + 0x38, stage);
        wr32(game + 0x3c, 0);
        practice_started = 1;
        fprintf(stderr, "[practice] start chapter %u\n", practice_chapter);
    }

    push32(c, rd32(c->esp - 4));
    lifted_practice_stage_init(c);

    if (marker_offset) wr32(marker_offset, saved_offset);
}

static void install_practice(void)
{
    const char *chapter = getenv("HOTD4_PRACTICE_CHAPTER");
    if (!chapter || chapter[0] < '1' || chapter[0] > '6' || chapter[1]) return;

    const char *stage_init = "_ZN8CGameMgr17GM_STAGEINIT_funcEv";
    const char *end_frame = "_ZN5MyApp8EndFrameEv";
    lifted_practice_stage_init = dispatch_lifted(guest_symbol(stage_init));
    lifted_practice_end_frame = dispatch_lifted(guest_symbol(end_frame));
    if (!lifted_practice_stage_init || !lifted_practice_end_frame) {
        fprintf(stderr, "[practice] game build does not expose the chapter entry\n");
        exit(1);
    }

    practice_chapter = (unsigned)(chapter[0] - '0');
    if (!guest_override(stage_init, h_practice_stage_init) ||
        !guest_override(end_frame, h_practice_end_frame)) {
        fprintf(stderr, "[practice] chapter entry could not be installed\n");
        exit(1);
    }
}

#if defined(_WIN64) && !defined(LINDBERGH_VULKAN)
void hotd4_lighting_apply(void);
void hotd4_install_hd_textures(void);
static HleHandler lifted_render_surface_end;

static void h_render_surface_end(CPU *c)
{
    // The main world copy has both a color and a depth surface.
    if (rd32(c->esp) && rd32(c->esp + 4) && rd32(c->esp + 8))
        hotd4_lighting_apply();
    push32(c, rd32(c->esp - 4));
    lifted_render_surface_end(c);
}

static void install_lighting(void)
{
    const char *enabled = getenv("HOTD4_EXPERIMENT_LIGHTING");
    if (!enabled || strcmp(enabled, "1") != 0) return;
    const char *name = "_Z30_hySystemEndRenderTextureFrameP16HyTextureSurfaceS0_P9HyPBuffer";
    lifted_render_surface_end = dispatch_lifted(guest_symbol(name));
    if (lifted_render_surface_end) guest_override(name, h_render_surface_end);
}

#endif

#if defined(_WIN64) && !defined(LINDBERGH_VULKAN)
#include "photo_camera.h"

enum {
    PHOTO_PLAYER_SPRITES = 15,
    PHOTO_ARCADE_TEXT = 16,
    PHOTO_STACK_SIZE = 512 * 1024
};

static HleHandler lifted_render_env, lifted_camera_matrix, lifted_fovy;
static struct {
    CPU cpu;
    uint32_t manager, stack_top;
    uint32_t begin, draw, render, end;
    unsigned scene_frame;
    int environment;
    const PhotoCamera *active;
    float view[3][4];
} photo_render = {.scene_frame = ~0u, .environment = -1};

static int photo_world_environment(void)
{
    return photo_render.environment >= 0 && photo_render.environment < PHOTO_PLAYER_SPRITES;
}

static void h_photo_camera_matrix(CPU *c)
{
    uint32_t out = A32(1);
    // HyEnv::_renderMain reads the world-to-camera matrix at this call site.
    int world = rd32(c->esp - 4) == 0x08293fc7u && photo_world_environment();
    push32(c, rd32(c->esp - 4));
    lifted_camera_matrix(c);
    if (!world) return;
    if (!photo_render.active) {
        photo_render.scene_frame = g_frame;
        return;
    }

    float original[16], moved[16];
    memcpy(original, GP(out), sizeof original);
    memcpy(moved, original, sizeof moved);
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 3; ++row) {
            const float *v = photo_render.view[row];
            moved[col * 4 + row] = v[0] * original[col * 4] + v[1] * original[col * 4 + 1] +
                                  v[2] * original[col * 4 + 2] + v[3] * original[col * 4 + 3];
        }
    }
    memcpy(GP(out), moved, sizeof moved);
}

static void h_photo_fovy(CPU *c)
{
    uint32_t caller = rd32(c->esp - 4);
    push32(c, caller);
    lifted_fovy(c);
    const PhotoCamera *camera = photo_render.active;
    // This call reads the lens for nnMakePerspectiveMatrix. Keep arcade HUD
    // projections, other uses of the getter and each camera's clip planes intact.
    if (camera && camera->zoom_stops != 0 && caller == 0x08294012u &&
        photo_world_environment() && c->eax > 0 && c->eax < 32768) {
        const float radians_per_half_angle_unit = 3.14159265f / 65536.0f;
        float half_angle = (float)c->eax * radians_per_half_angle_unit;
        float zoomed = atanf(tanf(half_angle) * exp2f(-camera->zoom_stops));
        c->eax = (uint32_t)lroundf(zoomed / radians_per_half_angle_unit);
    }
}

static void hotd4_bonus_env15_set(int active);
static int is_intro_text_cutscene(void);
static int desktop_card_visible, desktop_card_visible_prev;
static GLuint desktop_card_tex[64];
static HleHandler orig_dk_comp_tex, orig_dk_comp_tex_arb, orig_dk_bind_tex, orig_dk_del_tex;
static int desktop_is_card_pixels(int w, int h, const unsigned char *src)
{
    if (!src) return 0;
    if (!((w==256 && h==256) || (w==512 && (h==128 || h==512)) ||
          (w==1024 && (h==256 || h==352)))) return 0;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (int j = 0; j < w * h; j++) hash = (hash ^ src[j]) * UINT64_C(1099511628211);
    switch (hash) {
    case UINT64_C(0x2a315260d2bcbe90): case UINT64_C(0xda67678c9a0c6330):
    case UINT64_C(0x2b488517db211427): case UINT64_C(0x54dffc6ab8356574):
    case UINT64_C(0x2e0b4a4b89e41ceb): case UINT64_C(0x7429b81b2514bea0):
    case UINT64_C(0x20f0d7fa3bee0b90):
    case UINT64_C(0x01f0aea8ae0c6e6a): case UINT64_C(0xab9db6c3cef6d43e):
    case UINT64_C(0xc3cca349d26d7825):
    case UINT64_C(0x4d58756da27f56e3): case UINT64_C(0x0776737b8fd33c86):
    case UINT64_C(0xd778fe7345318670): case UINT64_C(0x69590d94ac73b6e5):
    case UINT64_C(0xcf8451da54729ffa): case UINT64_C(0x04febb8b1a1fa873):
    case UINT64_C(0x942c82493ef70d86): case UINT64_C(0x00500cfcd8bbbe21):
    case UINT64_C(0x3449cfc35f048577): case UINT64_C(0x871029a0cb5fa444):
    case UINT64_C(0xa7d9b1033e9ac361): case UINT64_C(0xd33c8db0917e5238):
    case UINT64_C(0x18a4cf085725b3d2): case UINT64_C(0xbe8268806294f583):
    case UINT64_C(0x15370c848cc64318): case UINT64_C(0xbf7137191a1ff511):
        return 1;
    default: return 0;
    }
}
static void desktop_forget_card(GLuint id)
{
    for (int i = 0; i < 64; i++) if (desktop_card_tex[i] == id) desktop_card_tex[i] = 0;
}
static void desktop_track_card(CPU *c)
{
    if (A32(0) != GL_TEXTURE_2D || AI32(1) != 0) return;
    GLint tex = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    if (tex <= 0) return;
    desktop_forget_card((GLuint)tex);
    if (A32(2) != 0x83f3u) return;
    int w = AI32(3), h = AI32(4);
    if ((int64_t)w * h != AI32(6)) return;
    if (!desktop_is_card_pixels(w, h, (const unsigned char *)APTR(7))) return;
    for (int i = 0; i < 64; i++) if (!desktop_card_tex[i]) { desktop_card_tex[i] = (GLuint)tex; break; }
}
static void w_dk_comp_tex(CPU *c) { desktop_track_card(c); orig_dk_comp_tex(c); }
static void w_dk_comp_tex_arb(CPU *c) { desktop_track_card(c); orig_dk_comp_tex_arb(c); }
static void w_dk_bind_tex(CPU *c)
{
    if (A32(0) == GL_TEXTURE_2D && A32(1)) {
        GLuint id = (GLuint)A32(1);
        for (int i = 0; i < 64; i++) if (desktop_card_tex[i] == id) { desktop_card_visible = 1; break; }
    }
    orig_dk_bind_tex(c);
}
static void w_dk_del_tex(CPU *c)
{
    GLsizei n = AI32(0);
    const GLuint *ids = (const GLuint *)APTR(1);
    if (ids && n > 0) for (GLsizei i = 0; i < n; i++) desktop_forget_card(ids[i]);
    orig_dk_del_tex(c);
}
static void desktop_install_text_card_tracker(void)
{
    for (unsigned i = 0; i < HLE_COUNT; i++) {
        const char *n = hle_name((HleId)i);
        if (!n || !g_hle_handlers[i]) continue;
        if (!strcmp(n, "glCompressedTexImage2D") && !orig_dk_comp_tex) { orig_dk_comp_tex = g_hle_handlers[i]; g_hle_handlers[i] = w_dk_comp_tex; }
        else if (!strcmp(n, "glCompressedTexImage2DARB") && !orig_dk_comp_tex_arb) { orig_dk_comp_tex_arb = g_hle_handlers[i]; g_hle_handlers[i] = w_dk_comp_tex_arb; }
        else if (!strcmp(n, "glBindTexture") && !orig_dk_bind_tex) { orig_dk_bind_tex = g_hle_handlers[i]; g_hle_handlers[i] = w_dk_bind_tex; }
        else if (!strcmp(n, "glDeleteTextures") && !orig_dk_del_tex) { orig_dk_del_tex = g_hle_handlers[i]; g_hle_handlers[i] = w_dk_del_tex; }
    }
}

static void h_hud_render_env(CPU *c)
{
    int id = (int)c->edx;
    if (!photo_render.active && id == -1) {
        photo_render.cpu = *c;
        photo_render.manager = c->eax;
        desktop_card_visible_prev = desktop_card_visible;
        desktop_card_visible = 0;
        host_pace_override_fps((is_intro_text_cutscene() || desktop_card_visible_prev) ? 30 : 0);
    }
    if (photo_render.active && photo_render.active->hide_hud &&
        (id == PHOTO_PLAYER_SPRITES || id == PHOTO_ARCADE_TEXT))
        return;
    int earlier_id = photo_render.environment;
    photo_render.environment = id;
    if (id == PHOTO_PLAYER_SPRITES) hotd4_bonus_env15_set(1);
    int previous = hud_custom_render_env(id);
    push32(c, rd32(c->esp - 4));
    lifted_render_env(c);
    hud_custom_render_env(previous);
    if (id == PHOTO_PLAYER_SPRITES) hotd4_bonus_env15_set(0);
    photo_render.environment = earlier_id;
}

static int hotd4_photo_camera_available(void)
{
    return g_frame != 0 && photo_render.scene_frame == g_frame - 1 && photo_render.manager &&
           lifted_camera_matrix && lifted_fovy && photo_render.begin && photo_render.draw && photo_render.render && photo_render.end;
}

static int hotd4_photo_render(const PhotoCamera *camera)
{
    if (!hotd4_photo_camera_available()) return 0;
    const uint32_t tasks = rd32(0x0a7118ccu);  // HOTD4's active MlTaskSystem.
    if (!tasks) return 0;
    if (!photo_render.stack_top) {
        void *stack = guest_alloc(PHOTO_STACK_SIZE, 16);
        if (!stack) return 0;
        photo_render.stack_top = H2G(stack) + PHOTO_STACK_SIZE;
    }

    float cy = cosf(camera->yaw), sy = sinf(camera->yaw);
    float cp = cosf(camera->pitch), sp = sinf(camera->pitch);
    float axes[3][3] = {{cy, 0, sy}, {-sy * sp, cp, cy * sp}, {-sy * cp, -sp, cy * cp}};
    float cr = cosf(camera->roll), sr = sinf(camera->roll);
    for (int column = 0; column < 3; ++column) {
        float right = axes[0][column], up = axes[1][column];
        axes[0][column] = cr * right - sr * up;
        axes[1][column] = sr * right + cr * up;
    }
    for (int row = 0; row < 3; ++row) {
        memcpy(photo_render.view[row], axes[row], sizeof axes[row]);
        photo_render.view[row][3] = -(axes[row][0] * camera->position[0] +
                                      axes[row][1] * camera->position[1] +
                                      axes[row][2] * camera->position[2]);
    }

    // Rebuild just the render passes. The task system's Pre/Main/Post phases
    // and the movie and sound servers stay paused.
    CPU cpu = photo_render.cpu;
    cpu.esp = photo_render.stack_top;
    photo_render.active = camera;
    guest_call(&cpu, photo_render.begin, NULL, 0);
    guest_call(&cpu, photo_render.draw, &tasks, 1);
    cpu.eax = photo_render.manager;
    cpu.edx = (uint32_t)-1;
    guest_call(&cpu, photo_render.render, NULL, 0);
    guest_call(&cpu, photo_render.end, NULL, 0);
    photo_render.active = NULL;
    return 1;
}

static void install_hud(void)
{
    const char *name = "_ZN7CEnvMgr9RenderEnvEi";
    photo_render.render = guest_symbol(name);
    lifted_render_env = dispatch_lifted(photo_render.render);
    if (lifted_render_env) guest_override(name, h_hud_render_env);

    photo_render.begin = guest_symbol("HySystemBeginFrame");
    photo_render.draw = guest_symbol("_ZN12MlTaskSystem8ExecDrawEv");
    photo_render.end = guest_symbol("HySystemEndFrame");
    const char *camera = "_ZN8HyCamera9GetMatrixEP12KfMatrixNNGL";
    lifted_camera_matrix = dispatch_lifted(guest_symbol(camera));
    if (lifted_camera_matrix && !guest_override(camera, h_photo_camera_matrix))
        lifted_camera_matrix = NULL;
    const char *fovy = "_ZN8HyCamera9GetNNFovyEv";
    lifted_fovy = dispatch_lifted(guest_symbol(fovy));
    if (lifted_fovy && !guest_override(fovy, h_photo_fovy))
        lifted_fovy = NULL;
    hotd4_photo_register(hotd4_photo_camera_available, hotd4_photo_render);
}
#endif

#endif /* Windows desktop helpers */

#if defined(_WIN32)
static int is_intro_text_cutscene(void)
{
    const uint32_t event = rd32(0x0a71173cu);
    if (!event) return 0;
    const uint32_t op = rd32(event + 0x40u);
    return op == 0x0845d024u || op == 0x0846ae80u;
}
static HleHandler lifted_frame_rate_init;
static void sync_cutscene_swap(int cutscene)
{
#if defined(LINDBERGH_OPENXR)
    (void)cutscene; /* OpenXR presents the eyes; the desktop swap is unused. */
#else
    static int restore_interval;
    static int previous_interval;
    if (!SDL_GL_GetCurrentContext() || getenv("LINDBERGH_VSYNC")) return;
    if (cutscene && !restore_interval) {
        int interval = SDL_GL_GetSwapInterval();
        if (interval != 1 && SDL_GL_SetSwapInterval(1) == 0) {
            previous_interval = interval;
            restore_interval = 1;
        }
    } else if (!cutscene && restore_interval) {
        SDL_GL_SetSwapInterval(previous_interval);
        restore_interval = 0;
    }
#endif
}

static void h_frame_rate_init(CPU *c)
{
    uint32_t manager = rd32(c->esp);
    // Dispatch consumed the guest return address. Restore it for the lifted body.
    push32(c, rd32(c->esp - 4));
    lifted_frame_rate_init(c);

    // The software timer uses 3.333 ms ticks. Ten ticks is the 30 fps
    // cutscene mode. Keep its cadence, but wait at presentation so variable
    // rendering time after the guest's wait does not shift the displayed frame.
    int cutscene = rd32(manager) == 0 && rd32(manager + 0x20) == 1 &&
                   rd32(manager + 0x54) == 10;
    int gameplay=0;
#if defined(LINDBERGH_OPENXR)
    gameplay = rd32(manager) == 0 && rd32(manager + 0x20) == 1 &&
               rd32(manager + 0x54) == 5;
    if (cutscene || gameplay) {
        /* Unlock both cutscenes (30) and gameplay (60) to follow the VR
         * display refresh rate setting. Subdivide the 3.333 ms software tick
         * by 100x with exact rational scaling so FrameRateMgr_GetDiffByVcntf
         * (manager+0x30) stays smooth and drift-free at 72/80/90/120 Hz. */
        uint32_t old_unit = rd32(manager + 0x4c);
        uint32_t old_max  = rd32(manager + 0x58);
        float old_5c      = rdss(manager + 0x5c);
        if (old_unit >= 100u && old_5c > 0.0f) {
            uint32_t new_unit = old_unit / 100u;
            double ratio = (double)old_unit / (double)new_unit;
            wr32(manager + 0x4c, new_unit);
            wrss(manager + 0x5c, (float)((double)old_5c * ratio));
            if (old_max > 0u) wr32(manager + 0x58, (uint32_t)((double)old_max * ratio + 0.5));
        }
        wr32(manager + 0x54, 1);
    }
    sync_cutscene_swap(cutscene);
#else
#if !defined(LINDBERGH_VULKAN)
    gameplay=rd32(manager)==0 && rd32(manager+0x20)==1 && rd32(manager+0x54)==5;
    // Keep the 60 Hz simulation. Waiting on the coarse five-tick guest
    // clock caused a long frame about every 121 presentations.
    if (getenv("HOTD4_LEGACY_PACING")) gameplay=0;
#endif
    if (cutscene || gameplay) {
        uint32_t old_unit = rd32(manager + 0x4c);
        uint32_t old_max  = rd32(manager + 0x58);
        float old_5c      = rdss(manager + 0x5c);
        if (old_unit >= 100u && old_5c > 0.0f) {
            uint32_t new_unit = old_unit / 100u;
            double ratio = (double)old_unit / (double)new_unit;
            wr32(manager + 0x4c, new_unit);
            wrss(manager + 0x5c, (float)((double)old_5c * ratio));
            if (old_max > 0u) wr32(manager + 0x58, (uint32_t)((double)old_max * ratio + 0.5));
        }
        wr32(manager + 0x54, 1);
    }
    sync_cutscene_swap(cutscene);
    /* Unlock 3D cutscenes on desktop too; text-only cutscenes are paced to 30 fps via host_pace_override_fps. */
    host_pace_fps(gameplay ? 60 : 0);
#endif
}

static void install_cutscene_pacing(void)
{
    const char *enabled = getenv("LINDBERGH_HOTD4_PACE_CUTSCENES");
    const char *unpaced = getenv("LINDBERGH_UNPACED");
    if (enabled && strcmp(enabled,"0")==0) return;
    if (unpaced && atoi(unpaced)!=0) return;

    const char *name = "_ZN13CFrameRateMgr5Init0EP19tagFRAMERATE_CONFIG";
    lifted_frame_rate_init = dispatch_lifted(guest_symbol(name));
    if (lifted_frame_rate_init && guest_override(name, h_frame_rate_init))
#if defined(LINDBERGH_OPENXR)
        fprintf(stderr,"[hotd4-xr] FPS limit follows VR display rate (30 Hz text-card pacing active)\n");
#else
        fprintf(stderr,"[hotd4] cutscenes unlocked (30 Hz text-card pacing active)\n");
#endif
}
#endif

#if defined(_WIN64) && !defined(LINDBERGH_VULKAN)
enum {
    PLAYER_INDEX = 0x34,
    PLAYER_MODE = 0x38,
    PLAYER_RELOAD_PROMPT = 0x1d4,
    PLAYER_RELOAD_VOICE_TIMER = 0x1dc,
    PLAYER_AMMO = 0x274,
    PLAYER_RELOAD_TIME = 0x284,
    SPRITE_FRAME = 0x28
};
static HleHandler lifted_player_sound;

static void h_player_sound(CPU *c)
{
    static struct { uint32_t player; int played; } state[2];
    const uint32_t player = c->eax;
    const unsigned index = rd8(player + PLAYER_INDEX);
    uint32_t original_prompt = rd32(player + PLAYER_RELOAD_PROMPT);
    int request = 0;
    if (index < 2) {
        int empty = (int32_t)rd32(player + PLAYER_AMMO) <= 0;
        if (state[index].player != player || !empty) {
            state[index].player = player;
            state[index].played = 0;
        }
        uint32_t reload_bits = rd32(player + PLAYER_RELOAD_TIME);
        float reload_time;
        memcpy(&reload_time, &reload_bits, sizeof reload_time);
        request = empty && rd32(player + PLAYER_MODE) == 3 &&
                  reload_time <= 0.0f && !state[index].played;
        // Reuse the voice branch and its original checks for grabs and scripted
        // scenes. Keep the stock prompt state outside this sound update.
        wr32(player + PLAYER_RELOAD_PROMPT, request);
        if (request) wr32(player + PLAYER_RELOAD_VOICE_TIMER, 0);
    }
    push32(c, rd32(c->esp - 4));
    lifted_player_sound(c);
    if (index < 2) {
        wr32(player + PLAYER_RELOAD_PROMPT, original_prompt);
        // The original sound branch reloads the countdown to 120.0.
        if (request && rd32(player + PLAYER_RELOAD_VOICE_TIMER) == 0x42f00000u)
            state[index].played = 1;
    }
}

static int install_reload_voice_fix(void)
{
    const char *sound = "_ZN7CPlayer7SndMainEv";
    lifted_player_sound = dispatch_lifted(guest_symbol(sound));
    if (lifted_player_sound) {
        guest_override(sound, h_player_sound);
        return 1;
    }
    return 0;
}
#endif

#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
#include "achievement_hooks.h"

extern void hud_route_mark(void);
static HleHandler lifted_sprite_next, lifted_sprite_draw, lifted_resolution;

static void h_reload_sprite_next(CPU *c)
{
    // CPlayer::SprMain advances the original red prompt through a blink loop.
    // Keep an opaque frame; its original CalcScene and Draw still run.
    if (rd32(c->esp - 4) == 0x08164e9au) {
        wr32(c->eax + SPRITE_FRAME, 0x41400000u); // 12.0
        return;
    }
    push32(c, rd32(c->esp - 4));
    lifted_sprite_next(c);
}

/* Rev A ConfigMgr_GetRankDataPtr returns config->rank record + 12 bytes.
 * Each of its ten records is score, three letter indices and two game fields. */
static int hotd4_read_high_scores(HighScoreState *out)
{
    uint32_t config=rd32(0x0a711710u);
    uint32_t record=config?rd32(config+0x14):0;
    if(!record)return 0;
    uint32_t words[HOTD4_SCORE_ROWS*HOTD4_SCORE_WORDS];
    for(unsigned i=0;i<sizeof words/sizeof *words;i++)words[i]=rd32(record+12+4*i);
    if(!high_scores_decode(out,words))return 0;
    uint32_t game=rd32(0x0a7117f8u);
    out->playing=game && rd32(game+0x34)==3;
    const char *chapter=getenv("HOTD4_PRACTICE_CHAPTER");
    out->practice=chapter && chapter[0]>='1' && chapter[0]<='6' && !chapter[1];
    /* CPlayer::GetPlayerParam(9, chapter, 0) reads +0x4c+4*chapter.
     * CalcPlayerRankingInfo sums those six counters for the final result.
     * StageParameterInit leaves them intact; GameParameterInit resets them. */
    uint32_t players=rd32(0x0a7117a8u);
    for(unsigned i=0;i<2 && players;i++){
        uint32_t player=rd32(players+0x34+4*i);
        if(!player || rd8(player+0x34)!=i || !rd32(player+0x38))continue;
        uint32_t chapters[6];
        for(unsigned j=0;j<6;j++)chapters[j]=rd32(player+0x4c+4*j);
        out->total[i]=high_scores_run_total(chapters);
        out->player_mask|=1u<<i;
    }
    return 1;
}

static HleHandler lifted_hud_begin_frame, lifted_primitive_begin, lifted_primitive_draw, lifted_boss_sprite_draw;
static unsigned hud_primitive_count;
static struct {
    uint32_t work;
    HudSpriteLayout layout;
} hud_primitives[256]; // Name entry and rankings can queue many separate glyphs.
static HudSpriteLayout queuing_layout;
static HleHandler lifted_font_clear, lifted_font_draw, lifted_font_ctor;
static uint32_t subtitle_fonts[32];
static void h_font_ctor(CPU *c)
{
    /* A font's address can be reused by unrelated UI after a scene unload. */
    uint32_t font=A32(0);
    for(unsigned i=0;i<32;i++)if(subtitle_fonts[i]==font)subtitle_fonts[i]=0;
    push32(c,rd32(c->esp-4));lifted_font_ctor(c);
}
static void h_font_clear(CPU *c)
{
    uint32_t caller=rd32(c->esp-4),font=c->eax;
    int subtitle=caller==0x080e3f5bu || caller==0x081733b9u;
    int free_slot=-1;
    for(unsigned i=0;i<32;i++) {
        if(subtitle_fonts[i]==font) {subtitle_fonts[i]=subtitle?font:0;free_slot=-2;break;}
        if(!subtitle_fonts[i])free_slot=(int)i;
    }
    if(subtitle && free_slot>=0)subtitle_fonts[free_slot]=font;
    push32(c,caller);lifted_font_clear(c);
}
static void h_font_draw(CPU *c)
{
    HudSpriteLayout previous=queuing_layout;
    uint32_t font=A32(0);
    for(unsigned i=0;i<32;i++)if(font && subtitle_fonts[i]==font){queuing_layout=HUD_LAYOUT_CENTER;break;}
    push32(c,rd32(c->esp-4));lifted_font_draw(c);
    queuing_layout=previous;
}


static void hotd4_bonus_begin_frame(void);
static void h_hud_begin_frame(CPU *c)
{
    hud_primitive_count = 0;
    hotd4_bonus_begin_frame();
    push32(c, rd32(c->esp - 4));
    lifted_hud_begin_frame(c);
}

#include "hotd4_bonus_fly_fix.h"
static void hotd4_bonus_env15_set(int active) { g_bonus_in_env15 = active; }

static void h_primitive_begin(CPU *c)
{
    push32(c, rd32(c->esp - 4));
    lifted_primitive_begin(c);
    // HyPrimitiveBegin returns success and sets the current primitive work pointer.
    if (queuing_layout != HUD_LAYOUT_DEFAULT && c->eax &&
        hud_primitive_count < sizeof hud_primitives / sizeof *hud_primitives) {
        hud_primitives[hud_primitive_count].work = rd32(0x0a73410c);
        hud_primitives[hud_primitive_count++].layout = queuing_layout;
    }
}

static void h_primitive_draw(CPU *c)
{
    HudSpriteLayout layout = HUD_LAYOUT_DEFAULT;
    if (hud_primitive_count) {
        // The renderer replays the work allocated by HyPrimitiveBegin.
        uint32_t work = rd32(rd32(A32(0) + 8));
        for (unsigned i = 0; i < hud_primitive_count; ++i) {
            if (work == hud_primitives[i].work) {
                layout = hud_primitives[i].layout;
                break;
            }
        }
    }
    HudSpriteLayout previous = hud_sprite_layout(layout);
    push32(c, rd32(c->esp - 4));
    lifted_primitive_draw(c);
    hud_sprite_layout(previous);
}

// Rev A reuses this quad for the 512px intermediate passes.
static HleHandler lifted_effect_vertices;
static int weapon_disabled_player = -1;
typedef struct {
    float source_x, source_y, target_x, target_y, scale_x, scale_y;
} IntroCaptionLayout;

static const IntroCaptionLayout *intro_caption_layout(void)
{
    static const IntroCaptionLayout later = {0.4998f, 0.6151f, 0.3734f, 0.6145f, 2.2026f, 1.5882f};
    static const IntroCaptionLayout earlier = {0.7039f, 0.3149f, 0.5625f, 0.3441f, 2.1095f, 1.6048f};
    const uint32_t event = rd32(0x0a71173cu);
    if (!event) return NULL;

    // Each address is the script's wait command for that opening card.
    switch (rd32(event + 0x40)) {
    case 0x0845d024u: return &later;
    case 0x0846ae80u: return &earlier;
    default: return NULL;
    }
}

static void hotd4_bonus_record_quad(uint32_t ptr, uint32_t count);
static int hotd4_bonus_sprite_enter(uint32_t caller, uint32_t eax);
static void hotd4_bonus_sprite_leave(int prev);

static void h_effect_vertices(CPU *c)
{
    uint32_t caller = rd32(c->esp - 4);
    if (caller == 0x0816c84eu && A32(0) && A32(1) == 4)
        hotd4_bonus_record_quad(A32(0), A32(1));
    if (!screen_four_three && A32(0) && A32(1) == 4) switch (caller) {
    case 0x0816c84eu: { // CCsPlayer sprite quad
        if (weapon_disabled_player < 0) break;
        float (*vertices)[6] = GP(A32(0));
        // The tall X shares an animation bank with the small player label.
        if (fabsf(vertices[2][1] - vertices[0][1]) < 100.0f) break;

        float saved[4][6];
        memcpy(saved, vertices, sizeof saved);
        const float x_scale = 1.33f, y_scale = 1.25f;
        const float pixels_to_hud = 640.0f / 0.75f;
        const float original_center = 0.0545f * pixels_to_hud;
        const float target_center = 0.063f * pixels_to_hud;
        const int right = weapon_disabled_player == 1;
        const float from = right ? 640.0f - original_center : original_center;
        const float to = right ? 640.0f - target_center : target_center;
        for (unsigned i = 0; i < 4; ++i) {
            vertices[i][0] = to + (vertices[i][0] - from) * x_scale;
            vertices[i][1] = 0.333f * 480.0f + (vertices[i][1] - 0.337f * 480.0f) * y_scale;
        }
        push32(c, caller);
        lifted_effect_vertices(c);
        memcpy(vertices, saved, sizeof saved);
        return;
    }
    case 0x08153c8au: // Glare's first pass samples the original scene texture.
    case 0x08161b05u: { // Draw_Blur's horizontal pass
        if (caller == 0x08153c8au && c->edi != 0) break;
        const IntroCaptionLayout *layout = intro_caption_layout();
        if (!layout) break;

        // This opening card is the only artwork in the scene texture.
        // Reframe it before the native blur and separate arcade HUD passes.
        float (*vertices)[6] = GP(A32(0));
        float original[4][2];
        const float left = vertices[0][3], top = vertices[0][4];
        const float du = vertices[1][3] - left, dv = vertices[2][4] - top;
        for (unsigned i = 0; i < 4; ++i) {
            original[i][0] = vertices[i][3];
            original[i][1] = vertices[i][4];
            vertices[i][3] = left + (layout->source_x - layout->target_x / layout->scale_x) * du
                             + (original[i][0] - left) / layout->scale_x;
            vertices[i][4] = top + (layout->source_y - layout->target_y / layout->scale_y) * dv
                             + (original[i][1] - top) / layout->scale_y;
        }
        push32(c, caller);
        lifted_effect_vertices(c);
        for (unsigned i = 0; i < 4; ++i) {
            vertices[i][3] = original[i][0];
            vertices[i][4] = original[i][1];
        }
        return;
    }
    }
    uint32_t v = A32(0);
    int w=0,h=0;
    float xy[4][2];
    if (v && rd32(c->esp+4)==4 &&
        (caller==0x08161a79u || caller==0x08161b80u || caller==0x08161c53u))
        lindbergh_window_size(&w,&h);
    if(w>0 && h>0) for(unsigned i=0;i<4;i++){
        memcpy(xy[i],GP(v+i*24),sizeof xy[i]);
        if(xy[i][0]==1280.f) wrss(v+i*24,(float)w);
        if(xy[i][1]==768.f) wrss(v+i*24+4,(float)h);
    }
    push32(c,caller);
    lifted_effect_vertices(c);
    if(w>0 && h>0) for(unsigned i=0;i<4;i++)
        memcpy(GP(v+i*24),xy[i],sizeof xy[i]);
}

static void h_sprite_draw(CPU *c)
{
    uint32_t caller = rd32(c->esp - 4);
    // The route sprites use the same logical canvas as their hit boxes.
    if (caller == 0x081800b1u) hud_route_mark();
    HudSpriteLayout previous = queuing_layout;
    // CSpriteScreen::Draw submits the boot artwork on the logical sprite canvas.
    if (caller == 0x081571f8u) queuing_layout = HUD_LAYOUT_SPLASH;
    // Result and final ranking screens use the same full-screen tiled grid.
    else if (caller == 0x08171b5fu || caller == 0x0816a24fu)
        queuing_layout = HUD_LAYOUT_WIDE;
    else if (caller == 0x0816a26au) // Player ranking title
        queuing_layout = HUD_LAYOUT_CENTER;
    else if (caller == 0x08165581u && !screen_four_three)
        queuing_layout = rd8(c->esi + PLAYER_INDEX) == 1 ? HUD_LAYOUT_SCORE_P2 : HUD_LAYOUT_SCORE_P1;
    push32(c, caller);
    if (caller==0x08078acau || caller==0x08078ae3u || caller==0x08078b13u)
        queuing_layout=c->esi==0x18 ? HUD_LAYOUT_CREDIT_P2 : HUD_LAYOUT_CREDIT_P1;
    lifted_sprite_draw(c);
    queuing_layout = previous;
}

static void h_hud_sprite_draw(CPU *c)
{
    uint32_t caller = rd32(c->esp - 4);
    HudSpriteLayout previous = queuing_layout;
    uint32_t matrix = c->edx, ox = 0, oy = 0;
    int restore = 0;
    // CPlayerSprite::Draw submits bonus banners (+0xd84: grenade, life, item)
    // and the bell multiplier (+0xd88) as separate quads. Keep each sprite on
    // one uniform player-edge offset so edge clamping cannot split its parts.
    if (caller == 0x081688d5u) {
        const uint32_t sprite = c->eax - 0x40;
        const uint32_t owner = rd32(sprite + 0x34);
        if (owner && (rd32(owner + 0xd84) == sprite || rd32(owner + 0xd88) == sprite))
            queuing_layout = rd8(owner + PLAYER_INDEX) == 1 ? HUD_LAYOUT_CREDIT_P2 : HUD_LAYOUT_CREDIT_P1;
    }
    if (caller == 0x080da291u || caller == 0x080da2a3u || caller == 0x080da2b5u ||
        caller == 0x080da2e2u || caller == 0x080da2f4u)
        queuing_layout = HUD_LAYOUT_BOSS;
    else if (!screen_four_three && matrix &&
             (caller == 0x080da483u || caller == 0x080f8319u ||
              caller == 0x0816542bu || caller == 0x0816541cu || caller == 0x0816540du)) {
        int w, h;
        lindbergh_window_size(&w, &h);
        if (w > 0 && h > 0) {
            ox = rd32(matrix + 0x30);
            oy = rd32(matrix + 0x34);
            union { uint32_t bits; float f; } x = {ox}, y = {oy};
            if (caller == 0x080da483u || caller == 0x080f8319u) {
                // Invert the centered HUD mapping only for the camera-projected anchor.
                x.f = 320.f + (x.f - .5f * w) * 640.f / (.75f * w);
                y.f *= 480.f / h;
                queuing_layout = HUD_LAYOUT_CENTER;
            } else {
                // Rev A CPlayer::Draw reuses the same matrix for all three sprites.
                int indicator = caller == 0x0816542bu, grenades = caller == 0x0816541cu;
                uint32_t player = c->eax - (indicator ? 0x484 : grenades ? 0x3a0 : 0x2bc);
                int p2 = rd8(player + 0x34) != 0;
                x.f += (p2 ? -1.f : 1.f) * (indicator ? .006f : grenades ? .010f : .009f) * 640.f / .75f;
                y.f += (indicator ? -.030f : grenades ? .074f : .045f) * 480.f;
                queuing_layout = p2 ? HUD_LAYOUT_CREDIT_P2 : HUD_LAYOUT_CREDIT_P1;
            }
            wr32(matrix + 0x30, x.bits);
            wr32(matrix + 0x34, y.bits);
            restore = 1;
        }
    }
    else if (caller == 0x0816542bu) {
        queuing_layout = rd8(c->eax - 0x484 + 0x34) ? HUD_LAYOUT_AMMO_CROSS_P2 : HUD_LAYOUT_AMMO_CROSS_P1;
    }
    // The grab gauge and shake prompt stay on the centered canvas.
    else if (caller == 0x0816bf3au || caller == 0x0816bf49u ||
             caller == 0x0816bf62u || caller == 0x0816bf71u)
        queuing_layout = HUD_LAYOUT_GRAB;
    // The SEGA panel and CAdvertise's two serial ID rows share the boot canvas.
    else if (caller == 0x08050712u || caller == 0x0805092eu)
        queuing_layout = HUD_LAYOUT_SPLASH;
    else if (caller == 0x081610e1u) // CNameEntryPlayer's native reticle.
        queuing_layout = HUD_LAYOUT_NAME_ENTRY_AIM;
    // CPlayerMgr::SprDraw submits its timed push-down warning (+0x7d8)
    // separately from the shake prompt. Keep the text and backing together.
    else if (caller == 0x0816bf8cu)
        queuing_layout = HUD_LAYOUT_WARNING;
    else if (caller == 0x08175c46u) {
        // CTelopBase gameplay messages are composite panels. Their end caps
        // must never be independently anchored to opposite screen edges.
        uint32_t id = rd32(c->eax + 0xec);
        if (id == 0u) // CreateInfoTelop: lock and door control panel
            queuing_layout = HUD_LAYOUT_CENTER;
        else if (id == 1u) {
            uint32_t advertise = rd32(0x0a711750);
            if (advertise && (int32_t)rd32(advertise + 0x38) > 0)
                queuing_layout = HUD_LAYOUT_SPLASH;
        }
    }
    push32(c, caller);
    const int previous_weapon_player = weapon_disabled_player;
    if (restore && caller == 0x0816542bu) {
        const uint32_t bank = rd32(c->eax + 8);
        if (bank == 4u || bank == 5u)
            weapon_disabled_player = rd8(c->eax - 0x484 + PLAYER_INDEX);
    }
    int prev_bonus_ctx = hotd4_bonus_sprite_enter(caller, c->eax);
    lifted_boss_sprite_draw(c);
    hotd4_bonus_sprite_leave(prev_bonus_ctx);
    weapon_disabled_player = previous_weapon_player;
    if (restore) {
        wr32(matrix + 0x30, ox);
        wr32(matrix + 0x34, oy);
    }
    queuing_layout = previous;
}

static void h_route_resolution(CPU *c)
{
    // CBRANCH00::GetSelectSide converts normalized gun aim into sprite units.
    if (rd32(c->esp - 4) == 0x0817ff72u) {
        wr32(c->eax, 640);
        wr32(c->edx, 480);
        c->eax = 480;
        return;
    }
    push32(c, rd32(c->esp - 4));
    lifted_resolution(c);
}

static void install_reload_feedback(void)
{
    const char *next = "_ZN9CCsPlayer13NextFrameSkipEf";
    install_reload_voice_fix();
    lifted_sprite_next = dispatch_lifted(guest_symbol(next));
    if (lifted_sprite_next) guest_override(next, h_reload_sprite_next);
}

static HleHandler lifted_name_entry_main;
static void h_name_entry_main(CPU *c)
{
    uint32_t player = rd32(A32(0) + 0x48);
    uint32_t gun_manager = rd32(0x0a711758u);
    uint32_t aim = gun_manager + 0x38 + 36 * player;
    uint8_t original_x = 0;
    int use_centered_aim = !screen_four_three && gun_manager && player < 2;
    if (use_centered_aim) {
        /* The name-entry grid is centered at 75% of the 16:9 viewport width.
         * Convert the cabinet's 0..255 X to that canvas before hit testing. */
        original_x = rd8(aim);
        int x = (8 * original_x - 252) / 6;
        wr8(aim, (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x));
    }
    push32(c,rd32(c->esp-4));lifted_name_entry_main(c);
    if (use_centered_aim) wr8(aim, original_x);
}

/* Center complete 640x480 panels, including their queued glyphs. Gameplay
 * HUD anchoring would otherwise shift neighboring sprites independently. */
static HleHandler centered_panel_draws[13];
static void centered_panel_draw(CPU *c, unsigned index)
{
    HudSpriteLayout previous=queuing_layout;
    queuing_layout=HUD_LAYOUT_CENTER;
    push32(c,rd32(c->esp-4));centered_panel_draws[index](c);
    queuing_layout=previous;
}
#define CENTERED_DRAW(n) static void centered_panel_##n(CPU*c){centered_panel_draw(c,n);}
CENTERED_DRAW(0) CENTERED_DRAW(1) CENTERED_DRAW(2) CENTERED_DRAW(3)
CENTERED_DRAW(4) CENTERED_DRAW(5) CENTERED_DRAW(6) CENTERED_DRAW(7)
CENTERED_DRAW(8) CENTERED_DRAW(9) CENTERED_DRAW(10) CENTERED_DRAW(11) CENTERED_DRAW(12)
#undef CENTERED_DRAW
static void install_centered_panel(void)
{
    static const char *names[]={
        "_ZN13CResultScreen4DrawEv",
        "_ZN13CResultPlayer4DrawEv",
        "_ZN12CResultMeter4DrawEv",
        "_ZN16CPlRankingScreen4DrawEv",
        "_ZN16CPlRankingPlayer4DrawEv",
        "_ZN15CPlRankingMeter4DrawEv",
        "_ZN17CPlRankingTtlRank4DrawEv",
        "_ZN16CNameEntryScreen4DrawEv",
        "_ZN16CNameEntryPlayer4DrawEv",
        "_ZN8CRanking4DrawEv",
        "_ZN8CRanking7DrawOutEv",
        "_ZN15CRankingElement4DrawEv",
        "_ZN15CRankingElement7DrawOutEv",
    };
    static const HleHandler draws[]={centered_panel_0,centered_panel_1,centered_panel_2,
        centered_panel_3,centered_panel_4,centered_panel_5,centered_panel_6,
        centered_panel_7,centered_panel_8,centered_panel_9,centered_panel_10,centered_panel_11,centered_panel_12};
    for(unsigned i=0;i<sizeof names/sizeof *names;i++){
        centered_panel_draws[i]=dispatch_lifted(guest_symbol(names[i]));
        if(centered_panel_draws[i])guest_override(names[i],draws[i]);
    }
}

static void install_wide_hud_layout(void)
{
    install_centered_panel();
    const char *vertex="_Z27HyPrimitiveSetTextureVertexPK15KfTextureVertexii";
    lifted_effect_vertices=dispatch_lifted(guest_symbol(vertex));
    if(lifted_effect_vertices) guest_override(vertex,h_effect_vertices);
    const char *entry = "_ZN16CNameEntryPlayer4MainEv";
    lifted_name_entry_main = dispatch_lifted(guest_symbol(entry));
    if (lifted_name_entry_main) guest_override(entry, h_name_entry_main);
    lifted_font_ctor=dispatch_lifted(guest_symbol("_ZN5CFontC9EP6MlTask"));
    if(lifted_font_ctor)guest_override("_ZN5CFontC9EP6MlTask",h_font_ctor);
    lifted_font_clear=dispatch_lifted(guest_symbol("_ZN5CFont5ClearEv"));
    lifted_font_draw=dispatch_lifted(guest_symbol("_ZN5CFont4DrawEv"));
    if(lifted_font_clear && lifted_font_draw) {
        guest_override("_ZN5CFont5ClearEv",h_font_clear);
        guest_override("_ZN5CFont4DrawEv",h_font_draw);
    }
    const char *draw = "_ZN9CCsPlayer12_DrawProcessEjP12KfMatrixNNGL";
    const char *resolution = "_Z13GetResolutionPjS_";
    lifted_sprite_draw = dispatch_lifted(guest_symbol(draw));
    lifted_resolution = dispatch_lifted(guest_symbol(resolution));
    if (lifted_sprite_draw && lifted_resolution) {
        guest_override(draw, h_sprite_draw);
        guest_override(resolution, h_route_resolution);
    }
    const char *boss_draw = "_ZN9CCsPlayer4DrawEP12KfMatrixNNGL";
    const char *begin_frame = "HySystemBeginFrame";
    const char *primitive_begin = "HyPrimitiveBegin";
    const char *primitive_draw = "_Z16_hyDrawPrimitiveP10HyEnvEntryP5HyEnv";
    lifted_boss_sprite_draw = dispatch_lifted(guest_symbol(boss_draw));
    lifted_hud_begin_frame = dispatch_lifted(guest_symbol(begin_frame));
    lifted_primitive_begin = dispatch_lifted(guest_symbol(primitive_begin));
    lifted_primitive_draw = dispatch_lifted(guest_symbol(primitive_draw));
    if (lifted_boss_sprite_draw && lifted_hud_begin_frame && lifted_primitive_begin && lifted_primitive_draw) {
        guest_override(boss_draw, h_hud_sprite_draw);
        guest_override(begin_frame, h_hud_begin_frame);
        guest_override(primitive_begin, h_primitive_begin);
        guest_override(primitive_draw, h_primitive_draw);
    }
}
#endif

#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
/* The cabinet boot service launches hod4testM after this request. The Windows
 * launcher performs that handoff instead; no shell command is executed. */
static HleHandler original_system;
static void h_operator_request(CPU *c)
{
    if (A32(0) && !strcmp(ASTR(0), "touch /tmp/segaboot/test")) {
        fprintf(stderr, "[operator] handing off to the arcade Test Menu\n");
        exit(75);
    }
    original_system(c);
}
#endif

#if defined(_WIN64) && defined(LINDBERGH_OPENXR)
#include "stereo.h"
#include "render_queue.h"

/* HOTD4 Rev A. The game queues its sprites before CEnvMgr renders them.
 * Take the decision on the producer and send it in order with the GL calls.
 * Only the screen quad submitted by CSofdecMgr::Draw counts as a film.
 * A movie decoded for a monitor, an idle slot or a gun lock alone does not. */
static HleHandler vr_vertices, vr_sprite, vr_branch;
static unsigned vr_tick, vr_movie_quad, vr_choices, vr_sprite_va;
static uint32_t vr_shot_defer[2];
/* Tags 0/1 are shots, 2 and up identify individual bonus trunks.
 * Keep the same tag through the deferred spangle sort. */
static int vr_effect_tag = -1;
static struct { uint32_t trunk, item; } vr_bonus[H4_BONUS_MAX];
static unsigned vr_bonus_count;
static int vr_bonus_prepare(uint32_t trunk);
static void vr_signal(unsigned flags);
static void vr_effect_begin(int tag)
{
    vr_signal(tag < 2 ? H4_IMPACT | (tag ? H4_IMPACT_P2 : 0u) :
               H4_SPRITES | ((unsigned)(tag-1) << H4_BONUS_SHIFT));
}
typedef struct { uint32_t spangle; int tag; } VrEffectSpangle;
static VrEffectSpangle vr_effect_spangles[256];
static unsigned vr_effect_spangle_count;
static void vr_start_frame(void)
{
    ++vr_tick;
    vr_bonus_count = 0;
    vr_movie_quad = vr_choices = 0;
    vr_shot_defer[0] = vr_shot_defer[1] = 0;
    vr_effect_spangle_count = 0;
    vr_effect_tag = -1;
}

static void vr_pass_job(void *arg)
{
    stereo_hotd4_pass((unsigned)(uintptr_t)arg);
}

static unsigned vr_active_sprites;
static void vr_signal(unsigned flags)
{
    if (glq_active()) glq_job(vr_pass_job, (void *)(uintptr_t)flags);
    else vr_pass_job((void *)(uintptr_t)flags);
}

/* Rev A: CPlayer::AcrDraw submits the P1/P2 shot flash (+0xd94).
 * Relocate it directly to the exact 3D world impact point alongside the 3D
 * impact flash (Env 5), or suppress it if the shot missed all 3D geometry. */
static HleHandler vr_enqueue_fn, vr_server_fn;
static HleHandler vr_trunk_exec_fn, vr_trunk_isend_fn, vr_attach_spangle_fn, vr_spangle_prim_draw_fn;
static HleHandler vr_shot_fn, vr_scan_line_fn, vr_pleff_ctor_fn, vr_effpl_ctor_fn, vr_cam_mat_fn;
static HleHandler vr_peffect_calc_fn, vr_glare_calc_fn;
static uint32_t vr_marks[2];
static float vr_shot_orig[2][3];
static int vr_shot_orig_valid[2];
static struct { int valid; float w[3]; } vr_world_hit[2];
static float vr_world_view[16];
static int vr_world_view_valid;
static int vr_cur_env = -1;
static int vr_scan_player = -1;
static int vr_scan_recorded;

typedef struct { int player, valid; float orig[3], hit[3]; } VrImpactJob;
static VrImpactJob vr_impact_ring[64];
static unsigned vr_impact_ring_i;

static void vr_impact_pose_job(void *arg)
{
    const VrImpactJob *j = (const VrImpactJob *)arg;
    stereo_hotd4_impact_pose(j->player, j->orig, j->hit, j->valid);
}

static void vr_send_impact_pose(int pl, const float orig[3], const float hit[3], int valid)
{
    VrImpactJob *j = &vr_impact_ring[vr_impact_ring_i++ & 63u];
    j->player = pl;
    j->valid = valid;
    if (orig) memcpy(j->orig, orig, 12);
    if (hit) memcpy(j->hit, hit, 12);
    if (glq_active()) glq_job(vr_impact_pose_job, j);
    else stereo_hotd4_impact_pose(pl, orig, hit, valid);
}

static void vr_peffect_calc_common(CPU *c)
{
    uint32_t self = c->eax;
    push32(c, rd32(c->esp - 4));
    vr_peffect_calc_fn(c);
    if (!self) return;
    /* Match Desktop 1360x768 blur/DoF kernel proportions instead of 640x480
     * (which is 2.125x wider and 1.6x taller, making intro/chapter captions too blurry). */
    const float sx = 640.0f / 1360.0f;
    const float sy = 480.0f / 768.0f;
    const uint32_t pass_off[2] = { 0x5ccu, 0x6fcu };
    for (int i = 0; i < 2; ++i) {
        uint32_t b = self + pass_off[i];
        wrss(b + 0xb0u, rdss(b + 0xb0u) * sx);
        wrss(b + 0xb4u, rdss(b + 0xb4u) * sy);
        wrss(b + 0xb8u, rdss(b + 0xb8u) * sx);
        wrss(b + 0xbcu, rdss(b + 0xbcu) * sy);
    }
    wrss(self + 0xa0cu, rdss(self + 0xa0cu) * sx);
    wrss(self + 0xa10u, rdss(self + 0xa10u) * sy);
}

static void vr_glare_calc_common(CPU *c)
{
    uint32_t self = c->eax;
    push32(c, rd32(c->esp - 4));
    vr_glare_calc_fn(c);
    if (!self) return;
    /* Match Desktop 1360x768 horizontal glare spread (aspect 1.7708 vs 1.3333). */
    const float sx = (640.0f / 480.0f) / (1360.0f / 768.0f);
    wrss(self + 0x7cu, rdss(self + 0x7cu) * sx);
    wrss(self + 0x80u, rdss(self + 0x80u) * sx);
    const uint32_t pass_off[2] = { 0x27cu, 0x3acu };
    for (int i = 0; i < 2; ++i) {
        uint32_t b = self + pass_off[i];
        wrss(b + 0xb0u, rdss(b + 0xb0u) * sx);
        wrss(b + 0xb8u, rdss(b + 0xb8u) * sx);
    }
}

static void vr_cam_matrix(CPU *c)
{
    uint32_t caller = rd32(c->esp - 4);
    uint32_t out = A32(1);
    push32(c, caller);
    vr_cam_mat_fn(c);
    if (caller == 0x08293fc7u && out && vr_cur_env >= -1 && vr_cur_env < 15) {
        memcpy(vr_world_view, GP(out), sizeof vr_world_view);
        vr_world_view_valid = 1;
    }
}

static void vr_player_shot(CPU *c)
{
    uint32_t player = A32(0);
    push32(c, rd32(c->esp - 4));
    vr_shot_fn(c);
    uint32_t trunk = player ? rd32(player + 0xd94u) : 0u;
    if (!trunk) return;
    int pl = (int)(rd8(player + 0x34u) & 1u);
    vr_shot_orig[pl][0] = rdss(player + 0xd9cu + 0x30u);
    vr_shot_orig[pl][1] = rdss(player + 0xd9cu + 0x34u);
    vr_shot_orig[pl][2] = rdss(player + 0xd9cu + 0x38u) - 200.0f;
    vr_shot_orig_valid[pl] = 1;
    /* Defer this brand-new trunk by 1 frame so ExecPost's ScanATKTYPE_LINE
     * resolves the exact 3D hit first; both the 1-frame starburst (Branch 1)
     * and the 20-frame sparks (Branch 0) then debut together with Env 5's
     * 3D impact effect on Frame 1. */
    vr_world_hit[pl].valid = 0;
    vr_shot_defer[pl] = trunk;
}

static void vr_trunk_exec(CPU *c)
{
    uint32_t trunk = A32(0);
    if (trunk && (trunk == vr_shot_defer[0] || trunk == vr_shot_defer[1]))
        return;
    push32(c, rd32(c->esp - 4));
    vr_trunk_exec_fn(c);
}

static void vr_trunk_isend(CPU *c)
{
    uint32_t trunk = A32(0);
    if (trunk && (trunk == vr_shot_defer[0] || trunk == vr_shot_defer[1])) {
        c->eax = 0;
        return;
    }
    push32(c, rd32(c->esp - 4));
    vr_trunk_isend_fn(c);
}

static void vr_pleff_ctor(CPU *c)
{
    uint32_t pos = A32(4);
    if (vr_scan_player >= 0 && vr_scan_player < 2 && pos) {
        vr_world_hit[vr_scan_player].w[0] = rdss(pos + 0u);
        vr_world_hit[vr_scan_player].w[1] = rdss(pos + 4u);
        vr_world_hit[vr_scan_player].w[2] = rdss(pos + 8u);
        vr_world_hit[vr_scan_player].valid = 1;
        vr_scan_recorded = 1;
    }
    push32(c, rd32(c->esp - 4));
    vr_pleff_ctor_fn(c);
}

static void vr_effpl_ctor(CPU *c)
{
    uint32_t mat = A32(4);
    if (vr_scan_player >= 0 && vr_scan_player < 2 && mat && !vr_scan_recorded) {
        vr_world_hit[vr_scan_player].w[0] = rdss(mat + 0x30u);
        vr_world_hit[vr_scan_player].w[1] = rdss(mat + 0x34u);
        vr_world_hit[vr_scan_player].w[2] = rdss(mat + 0x38u);
        vr_world_hit[vr_scan_player].valid = 1;
        vr_scan_recorded = 1;
    }
    push32(c, rd32(c->esp - 4));
    vr_effpl_ctor_fn(c);
}

static void vr_scan_line(CPU *c)
{
    uint32_t req = A32(1);
    int prev_pl = vr_scan_player;
    int prev_rec = vr_scan_recorded;
    int pl = (req && rd32(req) == 0u) ? (int)(rd32(req + 4u) & 1u) : -1;
    vr_scan_player = pl;
    vr_scan_recorded = 0;
    uint32_t entry_esp = c->esp;
    push32(c, rd32(c->esp - 4));
    vr_scan_line_fn(c);
    /* Fallback for hit_type==2 (enemy/item/boss hits that didn't spawn CPlayerEffect/CEffectPlayer):
     * ScanATKTYPE_LINE stores closest hit t at [ebp-0x5c] (< 1.0 on hit) and world (x,y,z) at [ebp-0x50/-0x54/-0x58]. */
    if (pl >= 0 && pl < 2 && !vr_scan_recorded) {
        uint32_t frame_ebp = entry_esp - 8u;
        float t_hit = rdss(frame_ebp - 0x5cu);
        if (t_hit > 0.0001f && t_hit < 0.9999f) {
            float wx = rdss(frame_ebp - 0x50u);
            float wy = rdss(frame_ebp - 0x54u);
            float wz = rdss(frame_ebp - 0x58u);
            if (isfinite(wx) && isfinite(wy) && isfinite(wz)) {
                vr_world_hit[pl].w[0] = wx;
                vr_world_hit[pl].w[1] = wy;
                vr_world_hit[pl].w[2] = wz;
                vr_world_hit[pl].valid = 1;
            }
        }
    }
    vr_scan_player = prev_pl;
    vr_scan_recorded = prev_rec;
    if (pl >= 0 && pl < 2) vr_shot_defer[pl] = 0;
}

static void vr_attach_spangle(CPU *c)
{
    /* HyAcroartsDraw sets trunk+0xd4=1, so _ackLeaf::_serverObjectiveDraw
     * defers ALL leaves of player+0xd94 (Branch 0 sparks + Branch 1 starburst
     * & halo) into SpkSpangleSortManager instead of drawing inside
     * AckTrunk::ServerDraw. Tag every attached spangle while inside vr_server
     * so SpkSpanglePrimitive::ServerDraw restores the shot or bonus tag later. */
    uint32_t spangle = A32(1);
    if (vr_effect_tag >= 0 && spangle) {
        int found = 0;
        for (unsigned i = 0; i < vr_effect_spangle_count; ++i) {
            if (vr_effect_spangles[i].spangle == spangle) {
                vr_effect_spangles[i].tag = vr_effect_tag;
                found = 1;
                break;
            }
        }
        if (!found && vr_effect_spangle_count < sizeof vr_effect_spangles / sizeof vr_effect_spangles[0]) {
            vr_effect_spangles[vr_effect_spangle_count].spangle = spangle;
            vr_effect_spangles[vr_effect_spangle_count].tag = vr_effect_tag;
            ++vr_effect_spangle_count;
        }
    }
    push32(c, rd32(c->esp - 4));
    vr_attach_spangle_fn(c);
}

static void vr_spangle_prim_draw(CPU *c)
{
    uint32_t spangle = A32(0), pc = rd32(c->esp - 4);
    int tag = -1;
    if (vr_effect_tag < 0 && spangle) {
        for (unsigned i = 0; i < vr_effect_spangle_count; ++i) {
            if (vr_effect_spangles[i].spangle == spangle) {
                tag = vr_effect_spangles[i].tag;
                break;
            }
        }
    }
    if (tag >= 0) {
        vr_effect_begin(tag);
        push32(c, pc);
        vr_spangle_prim_draw_fn(c);
        vr_signal(vr_active_sprites);
        return;
    }
    push32(c, pc);
    vr_spangle_prim_draw_fn(c);
}

static void vr_enqueue(CPU *c)
{
    uint32_t pc=rd32(c->esp-4), trunk=A32(0);
    /* CItemBoxInner::Draw submits trunk 0 in Env15 for these two
     * pickups. Do not tag idle world items or the other trunks. */
    if (pc==0x0817b326u && trunk && c->edi && !c->ebp && vr_bonus_count < H4_BONUS_MAX) {
        uint32_t type=rd32(c->edi+0x118), state=rd32(c->edi+0x6c);
        if ((type==1 || type==2) && (state==5 || state==6)) {
            vr_bonus[vr_bonus_count].trunk=trunk;
            vr_bonus[vr_bonus_count++].item=c->edi;
        }
    }
    if (pc==0x081657f5u && c->edi && trunk && rd32(c->edi+0xd94)==trunk)
        vr_marks[rd8(c->edi+0x34)&1u]=trunk;
    else
        for (unsigned i=0;i<2;i++) if (vr_marks[i]==trunk) vr_marks[i]=0;
    push32(c,pc);
    vr_enqueue_fn(c);
}
/* The queue can invoke ServerDraw through more than one caller. Resolve
 * the live shot slot again here so a recycled animation cannot match. */
static int vr_live_impact_player(uint32_t trunk)
{
    uint32_t mgr=rd32(0x0a7117a8u);
    if (!trunk || !mgr) return -1;
    for (unsigned i=0;i<2;i++) {
        uint32_t player=rd32(mgr+0x34+4*i);
        if (player && rd8(player+0x34)==i && rd32(player+0xd94)==trunk) return (int)i;
    }
    return -1;
}
static void vr_server(CPU *c)
{
    uint32_t trunk=A32(0), pc=rd32(c->esp-4);
    int tag = vr_bonus_count ? vr_bonus_prepare(trunk) : -1;
    if (tag >= 2) {
        int previous=vr_effect_tag;
        vr_effect_tag=tag;
        vr_effect_begin(tag);
        push32(c,pc);
        vr_server_fn(c);
        vr_effect_tag=previous;
        vr_signal(vr_active_sprites);
        return;
    }
    int pl = vr_live_impact_player(trunk);
    if (pl < 0 && pc==0x08290176u && trunk) {
        if (trunk==vr_marks[0]) pl = 0;
        else if (trunk==vr_marks[1]) pl = 1;
    }
    if (pl >= 0) {
        /* Retain the original animation timing. The XR renderer uses only
         * the shot direction to place both effects on the 499-unit plane. */
        if (trunk == vr_shot_defer[pl] || !vr_shot_orig_valid[pl]) return;
        const float plane[3] = {0.f, 0.f, -499.f};
        vr_send_impact_pose(pl, vr_shot_orig[pl], plane, 1);
        int prev_trunk = vr_effect_tag;
        vr_effect_tag = pl;
        vr_signal(H4_IMPACT | (pl ? H4_IMPACT_P2 : 0u));
        push32(c,pc);
        vr_server_fn(c);
        vr_effect_tag = prev_trunk;
        vr_signal(vr_active_sprites);
        return;
    }
    push32(c,pc);
    vr_server_fn(c);
}

static int vr_active_reflect_env = -1;

static int vr_reflect_mode(int env_id)
{
    uint32_t mgr = rd32(0x0a71172cu);
    if (!mgr || env_id < 0) return 0;
    for (unsigned i = 0; i < 3u; ++i) {
        uint32_t base = mgr + 0x34u + 0x48u * i;
        if (rd32(base) && rd32(base + 0x04u) && (int)rd32(base + 0x0cu) == env_id) {
            uint32_t type = rd32(base + 0x08u);
            return (type == 4u) ? 2 : 1;
        }
    }
    return 0;
}

static void vr_pass(int id, int enter)
{
    unsigned flags = 0;
    if (enter && (id == -1 || id == 0)) {
        vr_active_reflect_env = -1;
        uint32_t player = rd32(0x0a7117a8u);
        flags = H4_FRAME;
        /* Same active-game state used by high_scores. Attract sequences also
         * draw the full sprite pass, so their presence alone is insufficient. */
        uint32_t game = rd32(0x0a7117f8u);
        if (player && game && rd32(game + 0x34u) == 3 && !is_intro_text_cutscene())
            flags |= H4_PLAYING;
        if (player && rd32(player + 0x40u)) flags |= H4_HOLD;
        if (vr_movie_quad) flags |= H4_MOVIE;
        if (vr_choices) flags |= H4_BRANCH;
        if (rd32(0x0a711750u)) flags |= H4_ATTRACT;
    } else if (id == 15 || id == 16) {
        flags = enter ? H4_SPRITES : 0;
        if (!enter) { vr_effect_spangle_count = 0; vr_effect_tag = -1; }
    } else if (enter) {
        int rmode = vr_reflect_mode(id);
        if (!rmode) return;
        vr_active_reflect_env = id;
        flags = (rmode == 1) ? H4_REFLECT_MIRROR : H4_REFLECT_COPY;
    } else if (id == vr_active_reflect_env) {
        vr_active_reflect_env = -1;
        flags = 0;
    } else return;
    vr_active_sprites=flags & H4_SPRITES;
    vr_signal(flags);
}

static void vr_branch_draw(CPU *c)
{
    vr_choices = 1;
    push32(c, rd32(c->esp - 4));
    vr_branch(c);
}

/* Animated CCsPlayer notices can switch UV cells and quad counts every tick.
 * Keep a plane per active player sprite, independent of texture and frame index.
 * Filter rapid opacity changes only on consecutive frames of a notice. */
typedef struct { uint32_t owner, tick, z; } NoticePlane;
static NoticePlane vr_planes[64];

static uint32_t vr_notice_depth(uint32_t owner, uint32_t z)
{
    NoticePlane *free_slot = NULL;
    for (unsigned i = 0; i < 64; ++i) {
        NoticePlane *p = &vr_planes[i];
        if (!p->owner || vr_tick - p->tick > 1u) {
            if (!free_slot) free_slot = p;
        } else if (p->owner == owner) {
            p->tick = vr_tick;
            return p->z;
        }
    }
    if (free_slot) *free_slot = (NoticePlane){owner,vr_tick,z};
    return z;
}

#include "hotd4_bonus_fly_fix.h"

static void vr_bonus_pose_job(void *arg)
{
    stereo_hotd4_bonus_anchor((const H4BonusAnchor *)arg);
    free(arg);
}

static int vr_bonus_prepare(uint32_t trunk)
{
    for (unsigned i=0;i<vr_bonus_count;++i) {
        if (vr_bonus[i].trunk != trunk) continue;
        uint32_t item=vr_bonus[i].item, pos=rd32(item+0x7c), list=rd32(item+0x78);
        uint32_t state=rd32(item+0x6c), type=rd32(item+0x118);
        if (!pos || !list || rd32(list)!=trunk || (state!=5 && state!=6) ||
            (type!=1 && type!=2)) return -1;
        H4BonusAnchor a={i+1,rdss(pos+0x30),rdss(pos+0x34),200.f-rdss(pos+0x38)};
        if (!(a.depth>.01f) || !isfinite(a.depth)) return -1;
        /* State 6 keeps drawing after the calculator has been released.
         * Sample the icon again for the whole sparkle, including empty stacks. */
        if (state==6) a.blend=1.f;
        else for (unsigned j=0;j<BONUS_MAX_SLOTS;++j) {
            BonusFlySlot *slot=&g_bonus_slots[j];
            if (slot->item==item && slot->calc && slot->calc==rd32(item+0x168)) {
                a.blend=hotd4_bonus_settle(slot->elapsed);
                break;
            }
        }
        float x,y;
        hotd4_bonus_compute_target(type,rd32(item+0x16c)&1u,1.f,&x,&y);
        a.nx=x*g_bonus_env15_p0;
        a.ny=y*g_bonus_env15_p5;
        if (glq_active()) {
            H4BonusAnchor *copy=malloc(sizeof *copy);
            if (!copy) return -1;
            *copy=a;
            glq_job(vr_bonus_pose_job,copy);
        } else stereo_hotd4_bonus_anchor(&a);
        return (int)i+2;
    }
    return -1;
}

static unsigned vr_part;
typedef struct { uint32_t owner,tick,alpha[4]; } NoticeFade;
static NoticeFade fades[512];
static void vr_sprite_draw(CPU *c)
{
    unsigned prior_part=vr_part;
    vr_part=0;
    const uint32_t caller = rd32(c->esp - 4);
    const unsigned owner = vr_sprite_va;
    vr_sprite_va = 0;
    switch (caller) {
    case 0x0816bf3a: case 0x0816bf49: case 0x0816bf62: case 0x0816bf71:
    case 0x0816bf8c: /* grab, shake, pushed down */
    case 0x081653e1: case 0x081688d5: /* player feedback and banners */
        vr_sprite_va = c->eax;
        break;
    case 0x08175c46: /* Info telop only, never the attract screen */
        if (c->eax && rd32(c->eax + 0xec) == 0) vr_sprite_va = c->eax;
        break;
    }
    push32(c, caller);
    int prev_bonus_ctx = hotd4_bonus_sprite_enter(caller, c->eax);
    vr_sprite(c);
    hotd4_bonus_sprite_leave(prev_bonus_ctx);
    vr_sprite_va = owner;
    vr_part=prior_part;
}

/* Sofdec may submit an offset or overscanned movie, even when the XR
 * panel already matches the aim border. Fit only the screen movie to the
 * VR profile's 640x480 canvas; do not touch UVs, Z, matte or subtitles. */
static int vr_movie_bounds(uint32_t ptr, float xy[8])
{
    float lo[2] = {1e9f,1e9f}, hi[2] = {-1e9f,-1e9f};
    const float extent[2] = {640.f,480.f};
    for (int j=0; j<4; ++j) for (int a=0; a<2; ++a) {
        float v = rdss(ptr + j*24 + a*4);
        if (!isfinite(v)) return 0;
        xy[2*j+a] = v;
        lo[a] = fminf(lo[a],v);
        hi[a] = fmaxf(hi[a],v);
    }
    if (hi[0]-lo[0] < 1.f || hi[1]-lo[1] < 1.f) return 0;
    for (int a=0; a<2; ++a) {
        float size = hi[a]-lo[a], center = (lo[a]+hi[a])*.5f;
        float scale = fabsf(size-extent[a]) < .001f ? 1.f : extent[a]/size;
        for (int j=0; j<4; ++j)
            wrss(ptr + j*24 + a*4, extent[a]*.5f + (xy[j*2+a]-center)*scale);
    }
    return 1;
}

static void vr_texture_vertices(CPU *c)
{
    float movie_xy[8];
    int restore_movie = 0;
    uint32_t caller = rd32(c->esp - 4), ptr = A32(0), saved[4], rgba[4];
    int restore = 0;
    if (ptr && A32(1) == 4 && caller == 0x0816c84eu)
        hotd4_bonus_record_quad(ptr, A32(1));
    if (ptr && A32(1) == 4 && A32(2) == 4) {
        if (caller == 0x08172ae5u) {
            vr_movie_quad = 1;
            restore_movie = vr_movie_bounds(ptr, movie_xy);
        }
        if (caller == 0x0816c84eu && vr_sprite_va) {
            unsigned part=vr_part++;
            NoticeFade *f=&fades[(((vr_sprite_va>>2)*37u)+part)&511u];
            int smooth=f->owner==vr_sprite_va && vr_tick-f->tick==1;
            f->owner=vr_sprite_va; f->tick=vr_tick;
            uint32_t z = vr_notice_depth(vr_sprite_va, rd32(ptr + 8));
            for (unsigned j = 0; j < 4; ++j) {
                uint32_t addr = ptr + 24*j + 8;
                saved[j] = rd32(addr);
                wr32(addr, z);
                rgba[j]=rd32(addr+12);
                unsigned a=rgba[j]>>24;
                f->alpha[j]=smooth ? (3*f->alpha[j]+a+2)/4 : a;
                wr32(addr+12,(rgba[j]&0xffffffu)|(f->alpha[j]<<24));
            }
            restore = 1;
        }
    }
    push32(c, caller);
    vr_vertices(c);
    if (restore_movie)
        for (int j=0; j<4; ++j) {
            wrss(ptr + j*24, movie_xy[2*j]);
            wrss(ptr + j*24 + 4, movie_xy[2*j+1]);
        }
    if (restore)
        for (unsigned j = 0; j < 4; j++) {
            wr32(ptr + 24*j + 8, saved[j]);
            wr32(ptr + 24*j + 20, rgba[j]);
        }
}

static void vr_install_feedback(void)
{
    const char *quad = "_Z27HyPrimitiveSetTextureVertexPK15KfTextureVertexii";
    const char *sprite = "_ZN9CCsPlayer4DrawEP12KfMatrixNNGL";
    const char *branch = "_ZN9CBRANCH004DrawEv";
    const char *enqueue="_Z14HyAcroartsDrawP8AckTrunkPK12KfMatrixNNGLj";
    const char *server="_ZN8AckTrunk10ServerDrawEv";
    vr_enqueue_fn=dispatch_lifted(guest_symbol(enqueue));
    vr_server_fn=dispatch_lifted(guest_symbol(server));
    if (vr_enqueue_fn && vr_server_fn) {
        guest_override(enqueue,vr_enqueue);
        guest_override(server,vr_server);
    }
    fprintf(stderr,"[hotd4-xr] HUD lens 1.8107, separate impact hooks=%d\n",!!vr_enqueue_fn && !!vr_server_fn);
    vr_vertices = dispatch_lifted(guest_symbol(quad));
    vr_sprite = dispatch_lifted(guest_symbol(sprite));
    vr_branch = dispatch_lifted(guest_symbol(branch));
    if (vr_vertices) guest_override(quad, vr_texture_vertices);
    if (vr_sprite) guest_override(sprite, vr_sprite_draw);
    if (vr_branch) guest_override(branch, vr_branch_draw);
    fprintf(stderr, "[hotd4-xr] film quad / stereo bars / stable notices / branch HUD (%d %d %d)\n",
            !!vr_vertices, !!vr_sprite, !!vr_branch);
}
#endif

#if defined(_WIN64) && defined(LINDBERGH_OPENXR)
static HleHandler vr_begin_fn, vr_env_fn;
static void vr_begin(CPU *c)
{
    vr_start_frame();
    hotd4_bonus_begin_frame();
    host_pace_override_fps((is_intro_text_cutscene() || stereo_h4_card_visible()) ? 30 : 0);
    push32(c, rd32(c->esp - 4));
    vr_begin_fn(c);
}

static void vr_env(CPU *c)
{
    int id = (int)c->edx;
    int prev_env = vr_cur_env;
    vr_cur_env = id;
    if (id == 15) g_bonus_in_env15 = 1;
    vr_pass(id, 1);
    push32(c, rd32(c->esp - 4));
    vr_env_fn(c);
    vr_pass(id, 0);
    if (id == 15) g_bonus_in_env15 = 0;
    vr_cur_env = prev_env;
}

static void hotd4_vr_install(void)
{
    const char *env = "_ZN7CEnvMgr9RenderEnvEi";
    vr_begin_fn = dispatch_lifted(guest_symbol("HySystemBeginFrame"));
    vr_env_fn = dispatch_lifted(guest_symbol(env));
    if (vr_begin_fn) guest_override("HySystemBeginFrame", vr_begin);
    if (vr_env_fn) guest_override(env, vr_env);
    vr_install_feedback();
    hotd4_bonus_fly_install();
    fprintf(stderr, "[hotd4-xr] reload voice fix (empty-only) installed=%d\n", install_reload_voice_fix());

    const char *s_peff_calc = "_ZN11CPEffectMgr15CalcCommonParamEv";
    const char *s_glare_calc = "_ZN9CGlareMgr15CalcCommonParamEv";
    vr_peffect_calc_fn = dispatch_lifted(guest_symbol(s_peff_calc));
    vr_glare_calc_fn = dispatch_lifted(guest_symbol(s_glare_calc));
    if (vr_peffect_calc_fn) guest_override(s_peff_calc, vr_peffect_calc_common);
    if (vr_glare_calc_fn) guest_override(s_glare_calc, vr_glare_calc_common);

    const char *s_shot = "_ZN7CPlayer4ShotEv";
    const char *s_texec = "_ZN8AckTrunk10ServerExecEf";
    const char *s_tisend = "_ZN8AckTrunk5IsEndEv";
    const char *s_attach = "_ZN21SpkSpangleSortManager13AttachSpangleEP14SpkSpangleBase";
    const char *s_spprim = "_ZN19SpkSpanglePrimitive10ServerDrawEh";
    const char *s_scan = "_ZN15CAttackColliMgr16ScanATKTYPE_LINEEN9__gnu_cxx17__normal_iteratorIP14CAttackRequestSt6vectorIS2_SaIS2_EEEE";
    const char *s_pleff = "_ZN13CPlayerEffectC9EP6MlTaskPPS_iP12KfVectorNNGLS5_";
    const char *s_effpl = "_ZN13CEffectPlayerC9EP6MlTaskiiP12KfMatrixNNGLi";
    const char *s_cam = "_ZN8HyCamera9GetMatrixEP12KfMatrixNNGL";
    vr_shot_fn = dispatch_lifted(guest_symbol(s_shot));
    vr_trunk_exec_fn = dispatch_lifted(guest_symbol(s_texec));
    vr_trunk_isend_fn = dispatch_lifted(guest_symbol(s_tisend));
    vr_attach_spangle_fn = dispatch_lifted(guest_symbol(s_attach));
    vr_spangle_prim_draw_fn = dispatch_lifted(guest_symbol(s_spprim));
    vr_scan_line_fn = dispatch_lifted(guest_symbol(s_scan));
    vr_pleff_ctor_fn = dispatch_lifted(guest_symbol(s_pleff));
    vr_effpl_ctor_fn = dispatch_lifted(guest_symbol(s_effpl));
    vr_cam_mat_fn = dispatch_lifted(guest_symbol(s_cam));
    if (vr_shot_fn) guest_override(s_shot, vr_player_shot);
    if (vr_trunk_exec_fn) guest_override(s_texec, vr_trunk_exec);
    if (vr_trunk_isend_fn) guest_override(s_tisend, vr_trunk_isend);
    if (vr_attach_spangle_fn) guest_override(s_attach, vr_attach_spangle);
    if (vr_spangle_prim_draw_fn) guest_override(s_spprim, vr_spangle_prim_draw);
    if (vr_scan_line_fn) guest_override(s_scan, vr_scan_line);
    if (vr_pleff_ctor_fn) guest_override(s_pleff, vr_pleff_ctor);
    if (vr_effpl_ctor_fn) guest_override(s_effpl, vr_effpl_ctor);
    if (vr_cam_mat_fn) guest_override(s_cam, vr_cam_matrix);
    fprintf(stderr, "[hotd4-xr] desktop-matched blur/glare (%d %d), per-player hit-depth layer (%d %d %d %d %d) deferred-spangle (%d %d %d %d)\n",
            !!vr_peffect_calc_fn, !!vr_glare_calc_fn,
            !!vr_shot_fn, !!vr_scan_line_fn, !!vr_pleff_ctor_fn, !!vr_effpl_ctor_fn, !!vr_cam_mat_fn,
            !!vr_trunk_exec_fn, !!vr_trunk_isend_fn, !!vr_attach_spangle_fn, !!vr_spangle_prim_draw_fn);
}
#endif

void sega_credit_options(uint32_t init, uint32_t config, uint32_t sound, uint32_t free_play_flag,
                         uint32_t text, uint32_t first, uint32_t last);

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr,
            "usage: %s <hod4M.elf> [game args...]\n"
            "\n"
            "  hod4M.elf is The House of the Dead 4's executable, from a game tree you\n"
            "  can already read. None of it ships here - see the README.\n",
            argv[0]);
        return 2;
    }

    /* Before anything guest-shaped runs, so a fault in lifted code reports
     * the simulated machine rather than a C function name in a generated file. */
    guest_install_crash_handler();

    if (guest_load(argv[1], argc - 1, argv + 1) != 0)
        return 1;

    game_profile_apply(&k_profile);

    /* Give the imports bodies. Everything the toolkit ships is bound here;
     * anything this game needs beyond that gets bound on top, and whatever is
     * still missing aborts naming itself on first call. */
    gameplay_options_load();
    hle_register_all();
    sega_credit_options(0x0831cad4u, 0x0831dc05u, 0x0831d895u, 0x0a737cc7u,
                        0x0831dac2u, 0x080546c9u, 0x08054731u);
    install_blood_effects();
    install_gun_reload_policy();
#if defined(_WIN32) && defined(LINDBERGH_OPENXR)
    install_cutscene_pacing();
#if defined(_WIN64)
    hotd4_vr_install();
#endif
#endif
#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
    install_movie_edges();
    const char *wave = "_ZN21SpkSpangleCopyTexture10ServerDrawEh";
    uint32_t wave_va = guest_symbol(wave);
    original_copy_texture = wave_va ? dispatch_lifted(wave_va) : NULL;
    if (original_copy_texture) guest_override(wave, h_wave_copy);
    original_system=g_hle_handlers[HLE_system];
    hle_bind("system",h_operator_request);
    host_cabinet_button_filter(mouse_grab_buttons);
    fprintf(stderr, "[hotd4] mouse grabs: shake the mouse back and forth to escape\n");
#endif
#if defined(_WIN32) && !defined(LINDBERGH_OPENXR)
    install_cutscene_pacing();
    install_practice();
#if defined(_WIN64) && !defined(LINDBERGH_VULKAN)
    host_high_scores_register(hotd4_read_high_scores);
    install_achievements();
    install_reload_feedback();
#endif
#if defined(_WIN64) && !defined(LINDBERGH_VULKAN)
    install_lighting();
    hotd4_install_hd_textures();
    desktop_install_text_card_tracker();
    glx_install_desktop_pbuffer_scale();
    install_hud();
#endif
#endif
    {
        int w, h;
        lindbergh_window_size(&w, &h);
        float aspect = (h > 0) ? ((float)w / (float)h) : 0.0f;
#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
        screen_four_three=fabsf(aspect-4.0f/3.0f)<0.01f;
        if(screen_four_three){
            guest_override("_Z24ConfigMgr_GetScreenRatiov",h_four_three_ratio);
            guest_override("_ZN10CConfigMgr14GetScreenRatioEv",h_four_three_ratio);
        }
#endif
        if ((screen_four_three || fabsf(aspect - (16.0f / 9.0f)) < 0.05f) && guest_override("_Z19GetSpriteResolutionPjS_", h_sprite_res)) {
            install_movie_aspect();
            fprintf(stderr, "[hotd4] %s layout active (%dx%d)\n", screen_four_three?"4:3":"16:9",w,h);
#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
            install_wide_hud_layout();
#endif
            hud_widen_enable(screen_four_three?1.0f:0.75f,hud_anchored);
            /* the 2D is laid out in 640x480 pixels from the top left, and
             * drawn into the camera's w x h frame */
            hud_widen_layout(w / 640.0f, w / 640.0f - 1.0f, h / 480.0f, 1.0f - h / 480.0f, w - 8);
        }
    }
    if (guest_override("_Z14GetAdjstGunPosPhS_ttP18GunAdjustValueTypei", h_gun_pos))
        fprintf(stderr, "[hotd4] aim: the gun is where the pointer is\n");
#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
    hotd4_bonus_fly_install();
#endif
    if (guest_override("_Z16GetAdjstGunAccelPfS_ttP23GunAccelAdjustValueType", h_gun_accel))
        fprintf(stderr, "[hotd4] reload: the reload input shakes the gun\n");
    nn_culling_install("nnSetClipPlane",guest_symbol("nnSetClipPlane"),0x0a767c80u,0x0a767c94u,nn_culling_default_widen());

    CPU cpu;
    guest_init_cpu(&cpu);

    /* The guest never returns here: its exit path is the exit_group syscall,
     * which the runtime turns into the host's exit(). Reaching the line below
     * means the entry point returned, which a Linux _start does not do. */
    dispatch(&cpu, guest_entry());

    fprintf(stderr, "[host] the entry point returned - _start should not.\n");
    return 1;
}
