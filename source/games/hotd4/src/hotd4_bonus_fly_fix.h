#ifndef HOTD4_BONUS_FLY_FIX_H
#define HOTD4_BONUS_FLY_FIX_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Measured in logical 640x480 sprite coordinates (already includes Desktop 16:9
 * h_hud_sprite_draw shifts when running on Desktop 16:9). */
typedef struct {
    float cx, cy, width;
    int valid;
} BonusHudTarget;

typedef struct {
    uint32_t calc, item;
    int item_type;      /* 1 = Life bonus, 2 = Grenade bonus */
    int player;         /* 0 = 1P, 1 = 2P */
    int has_start;
    float sz;
    float elapsed;
    unsigned frame_born;
} BonusFlySlot;

static BonusHudTarget g_bonus_life_pos[2];
static BonusHudTarget g_bonus_gren_pos[2];
static BonusHudTarget g_bonus_life_cur[2];
static BonusHudTarget g_bonus_gren_cur[2];
static int g_bonus_sprite_ctx;      /* 0=none, 1=1P life, 2=2P life, 3=1P gren, 4=2P gren */
static unsigned g_bonus_frame_tick;

static int g_bonus_in_env15;
static int g_bonus_env15_valid;
static float g_bonus_env15_p0 = 1.8106602f;
static float g_bonus_env15_p5 = 2.41421356f;

#define BONUS_MAX_SLOTS 16
static BonusFlySlot g_bonus_slots[BONUS_MAX_SLOTS];

static HleHandler lifted_bonus_item_get;
static HleHandler lifted_bonus_acro_calc;
static HleHandler lifted_bonus_acro_getmat;
static HleHandler lifted_bonus_nn_persp;

static void hotd4_bonus_begin_frame(void)
{
    for (int p = 0; p < 2; ++p) {
#if defined(LINDBERGH_OPENXR)
        /* Never reuse a depleted stack or the previous player's last round. */
        g_bonus_life_pos[p] = g_bonus_life_cur[p];
        g_bonus_gren_pos[p] = g_bonus_gren_cur[p];
#else
        if (g_bonus_life_cur[p].valid) g_bonus_life_pos[p] = g_bonus_life_cur[p];
        if (g_bonus_gren_cur[p].valid) g_bonus_gren_pos[p] = g_bonus_gren_cur[p];
#endif
        g_bonus_life_cur[p].valid = 0;
        g_bonus_gren_cur[p].valid = 0;
    }
    ++g_bonus_frame_tick;
    for (int i = 0; i < BONUS_MAX_SLOTS; ++i)
        if (g_bonus_frame_tick - g_bonus_slots[i].frame_born > 240u)
            g_bonus_slots[i].calc = 0;
}

static int hotd4_bonus_sprite_enter(uint32_t caller, uint32_t eax)
{
    int prev = g_bonus_sprite_ctx;
    if (caller == 0x0816540du && eax >= 0x2bcu) {
        int p = (int)(rd8(eax - 0x2bcu + 0x34u) & 1u);
        g_bonus_sprite_ctx = 1 + p; /* 1=1P life, 2=2P life */
    } else if (caller == 0x0816541cu && eax >= 0x3a0u) {
        int p = (int)(rd8(eax - 0x3a0u + 0x34u) & 1u);
        g_bonus_sprite_ctx = 3 + p; /* 3=1P gren, 4=2P gren */
    } else {
        g_bonus_sprite_ctx = 0;
    }
    return prev;
}

static void hotd4_bonus_sprite_leave(int prev)
{
    g_bonus_sprite_ctx = prev;
}

static void hotd4_bonus_record_quad(uint32_t ptr, uint32_t count)
{
    if (g_bonus_sprite_ctx <= 0 || !ptr || count != 4u) return;
    float min_x = 1e9f, max_x = -1e9f, min_y = 1e9f, max_y = -1e9f;
    unsigned max_a = 0;
    for (unsigned j = 0; j < 4u; ++j) {
        float x = rdss(ptr + 24u * j + 0u);
        float y = rdss(ptr + 24u * j + 4u);
        unsigned a = rd32(ptr + 24u * j + 20u) >> 24;
        if (!isfinite(x) || !isfinite(y)) return;
        if (a > max_a) max_a = a;
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
    }
    if (max_a < 16u) return;
    float qw = max_x - min_x, qh = max_y - min_y;
    float cx = 0.5f * (min_x + max_x), cy = 0.5f * (min_y + max_y);
    if (qw < 4.0f || qw > 110.0f || qh < 4.0f || qh > 110.0f) return;
    if (cx < -20.0f || cx > 660.0f || cy < 150.0f || cy > 520.0f) return;

    int life = g_bonus_sprite_ctx <= 2, p = (g_bonus_sprite_ctx - 1) & 1;
    BonusHudTarget *best = life ? &g_bonus_life_cur[p] : &g_bonus_gren_cur[p];
    if (!best->valid || (life ? (p ? cx > best->cx : cx < best->cx) : cy > best->cy))
        *best = (BonusHudTarget){cx, cy, qw, 1};
}

/* CCsPlayer's first flame is at (20,440) and the lowest grenade at
 * (20,384). Use the submitted, animated quads where available. Even an
 * empty grenade stack has a well-defined first slot. */
static void hotd4_bonus_compute_target(int item_type, int player, float depth, float *out_x, float *out_y)
{
    int p = player & 1, life = item_type == 1;
    BonusHudTarget target = life ? g_bonus_life_cur[p] : g_bonus_gren_cur[p];
    if (!target.valid) target = life ? g_bonus_life_pos[p] : g_bonus_gren_pos[p];
    int wide = 0;
    float p0 = g_bonus_env15_p0, p5 = g_bonus_env15_p5;
#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
    wide = !screen_four_three;
#endif
    float side = p ? 1.0f : -1.0f;
    if (!target.valid) {
        float dx = wide ? (life ? .009f : .010f) * 640.0f / .75f : 0;
        float dy = wide ? (life ? .045f : .074f) * 480.0f : 0;
        target = (BonusHudTarget){320.0f + side * (300.0f - dx),
                 (life ? 440.0f : 384.0f) + dy, life ? 48.0f : 24.0f, 1};
    }
    float nx_raw = target.cx / 320.f - 1.f, ny_raw = 1.f - target.cy / 240.f;
#if defined(_WIN64) && !defined(LINDBERGH_OPENXR) && !defined(LINDBERGH_VULKAN)
    /* Mirror hud_widen: wide player rows have an explicit edge anchor,
     * while a native 4:3 quad is constrained by its actual half-width. */
    float shift = .25f * side;
    if (wide) nx_raw = .75f * nx_raw + shift;
    else {
        float bound = .96f - target.width / 640.f;
        shift = fminf(bound, fmaxf(-bound, nx_raw)) - nx_raw;
        nx_raw += shift;
    }
    float sc = hud_custom_scale();
    if (sc > 0.f && sc != 1.f) {
        float ax = shift < -.05f ? -.96f : shift > .05f ? .96f : 0.f;
        /* Undo the player geometry viewport scale, including its pixel rounding. */
        int w = 0, h = 0;
        lindbergh_window_size(&w, &h);
        int sw = (int)lroundf(sc*w), sh = (int)lroundf(sc*h);
        if (sw > 0 && sh > 0) {
            float vx = lroundf((w-sw)*(p ? .98f : .02f));
            float vy = lroundf((h-sh)*.03f);
            nx_raw = ((1.f + sc*nx_raw + (1.f-sc)*ax)*w - 2.f*vx)/sw - 1.f;
            ny_raw = ((1.f + sc*ny_raw - (1.f-sc)*.94f)*h - 2.f*vy)/sh - 1.f;
        }
    }
#endif
    *out_x = nx_raw * depth / p0;
    *out_y = ny_raw * depth / p5;
}

static void h_bonus_nn_make_persp(CPU *c)
{
    uint32_t out_mat = A32(0);
    push32(c, rd32(c->esp - 4));
    lifted_bonus_nn_persp(c);
    if (g_bonus_in_env15 && out_mat) {
        float p0 = rdss(out_mat + 0u);
        float p5 = rdss(out_mat + 20u);
        if (p0 > 0.2f && p0 < 10.0f && p5 > 0.2f && p5 < 10.0f) {
            if (!g_bonus_env15_valid) {
                fprintf(stderr, "[hotd4-bonus] Env15 projection captured: P0=%.5f P5=%.5f\n", p0, p5);
            }
            g_bonus_env15_p0 = p0;
            g_bonus_env15_p5 = p5;
            g_bonus_env15_valid = 1;
        }
    }
}

static void h_bonus_item_get(CPU *c)
{
    uint32_t item = A32(0);
    push32(c, rd32(c->esp - 4));
    lifted_bonus_item_get(c);
    if (!item) return;
    uint32_t item_type = rd32(item + 0x118u);
    if (item_type != 1u && item_type != 2u) return;
    uint32_t calc = rd32(item + 0x168u);
    if (!calc) return;
    int player = (int)(rd32(item + 0x16cu) & 1u);

    int idx = -1;
    for (int i = 0; i < BONUS_MAX_SLOTS; ++i) {
        if (g_bonus_slots[i].calc == calc) { idx = i; break; }
    }
    if (idx < 0) {
        for (int i = 0; i < BONUS_MAX_SLOTS; ++i) {
            if (!g_bonus_slots[i].calc || (g_bonus_frame_tick - g_bonus_slots[i].frame_born) > 240u) {
                idx = i;
                break;
            }
        }
    }
    if (idx < 0) idx = 0;
    g_bonus_slots[idx] = (BonusFlySlot){
        .calc = calc, .item = item,
        .item_type = (int)item_type,
        .player = player,
        .has_start = 0,
        .sz = 0.0f,
        .elapsed = 0.0f,
        .frame_born = g_bonus_frame_tick,
    };
}

static void h_bonus_acro_calc(CPU *c)
{
    uint32_t calc = c->eax;
    uint32_t dt_bits = A32(1);
    float dt = 1.0f;
    memcpy(&dt, &dt_bits, 4);
    if (!(dt >= 0.0f && dt < 10.0f)) dt = 1.0f;
    for (int i = 0; i < BONUS_MAX_SLOTS; ++i) {
        if (g_bonus_slots[i].calc == calc) {
            g_bonus_slots[i].elapsed += dt;
            break;
        }
    }
    push32(c, rd32(c->esp - 4));
    lifted_bonus_acro_calc(c);
}

static float hotd4_bonus_settle(float elapsed)
{
    float t = fminf(1.f, fmaxf(0.f, (elapsed-24.f)/5.5f));
    return t*t*(3.f-2.f*t);
}

static void h_bonus_acro_getmat(CPU *c)
{
    uint32_t calc = c->eax;
    uint32_t out_mat = c->edx;
    push32(c, rd32(c->esp - 4));
    lifted_bonus_acro_getmat(c);
    if (!calc || !out_mat) return;

    BonusFlySlot *slot = NULL;
    for (int i = 0; i < BONUS_MAX_SLOTS; ++i) {
        if (g_bonus_slots[i].calc == calc) {
            slot = &g_bonus_slots[i];
            break;
        }
    }
    if (!slot) return;
    if (rd32(slot->item + 0x168u) != calc || rd32(slot->item + 0x6cu) != 5u) {
        slot->calc = 0;
        return;
    }

    float orig_x = rdss(out_mat + 0x30u);
    float orig_y = rdss(out_mat + 0x34u);
    float orig_z = rdss(out_mat + 0x38u);
    if (!slot->has_start) {
        slot->sz = orig_z;
        slot->has_start = 1;
    }

    /* GetMatrix returns zero on the final call, copying its cached raw
     * matrix. Main then uses THIS output as the sparkle trunk transform.
     * Never feed the correction back into the calculator's cache. */
    int ended = c->eax == 0;
    float depth = 200.f - orig_z; /* GetBaseCameraMatrix translates by +200. */
    if (!(depth > 0.01f) || !isfinite(depth)) return;
    float tx, ty;
    hotd4_bonus_compute_target(slot->item_type, slot->player, depth, &tx, &ty);
    if (!ended && slot->elapsed < 29.5f) {
        float dz = 150.f - slot->sz;
        float progress = fabsf(dz) > 2.f ? (orig_z-slot->sz)/dz : slot->elapsed/30.f;
        progress = fminf(1.f, fmaxf(0.f, progress));
        /* Retain the authored flight arc, then converge on the projected
         * center even if the last live sample precedes the final key. */
        float end_x = slot->player ? 25.f : -25.f;
        float end_y = slot->item_type == 1 ? -15.f : -12.3f;
        float x = orig_x + progress * (tx * (50.f/depth) - end_x);
        float y = orig_y + progress * (ty * (50.f/depth) - end_y);
        float blend = hotd4_bonus_settle(slot->elapsed);
        tx = x + (tx-x)*blend;
        ty = y + (ty-y)*blend;
    }
    wrss(out_mat + 0x30u, tx);
    wrss(out_mat + 0x34u, ty);
    if (ended) slot->calc = 0;
}

static void hotd4_bonus_fly_install(void)
{
    const char *s_get = "_ZN13CItemBoxInner7ItemGetEv";
    const char *s_calc = "_ZN25CAcrobataMatrixCalculator4CalcEf";
    const char *s_mat = "_ZN25CAcrobataMatrixCalculator9GetMatrixEP12KfMatrixNNGL";
    const char *s_persp = "nnMakePerspectiveMatrix";
    lifted_bonus_item_get = dispatch_lifted(guest_symbol(s_get));
    lifted_bonus_acro_calc = dispatch_lifted(guest_symbol(s_calc));
    lifted_bonus_acro_getmat = dispatch_lifted(guest_symbol(s_mat));
    lifted_bonus_nn_persp = dispatch_lifted(guest_symbol(s_persp));
    int ok = 0;
    if (lifted_bonus_item_get && lifted_bonus_acro_calc && lifted_bonus_acro_getmat) {
        guest_override(s_get, h_bonus_item_get);
        guest_override(s_calc, h_bonus_acro_calc);
        guest_override(s_mat, h_bonus_acro_getmat);
        ok = 1;
    }
    if (lifted_bonus_nn_persp)
        guest_override(s_persp, h_bonus_nn_make_persp);
    fprintf(stderr, "[hotd4-bonus] Life/Grenade bonus fly target fix installed (hooks=%d, persp=%d)\n",
            ok, !!lifted_bonus_nn_persp);
}

#endif /* HOTD4_BONUS_FLY_FIX_H */
