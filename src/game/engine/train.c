/*
 * Stage 4's area objects. Each takes an HDMA channel on the SNES; the channel
 * and the line tables it drives are the SNES's, the values they carry are
 * kept: the second layer's x ($AB45), the line offset $DC6F, the screen's
 * jolt ($AB4B / $AB4D) and the stage map's block copies ($80:A340).
 *
 * Type $2D (area 9): $DC6F = $AB45 / 2 every frame, the station's back bands
 * scrolled at half the second layer's speed.
 * Type $34 (area 9's end): its x starts at the camera's and falls by a speed
 * that grows by 1/256 px a frame to 1 px a frame, down to $100 (each frame
 * there: state + 2); a 1x18-tile column at its x is redrawn whenever x
 * crosses 8 px; +1F/+21 counts the same distance modulo $30 and picks the
 * row (+82) of the 4x2-tile blocks copied (kept) onto row $90 at the
 * $84:F3F1 columns within $20-$140 px right of x.
 * Type $20 (area 10): the roof's scenery passes at +9D.+9B px a frame (4 at
 * the start) into +A1.+9F; $DC6F (even frames) and $AB45 = +A1 / 16 follow
 * it; every $08-$27 frames the screen jolts a line for two frames ($AB4B,
 * $AB4D = 1). State 0 waits 60 frames once the progress is $500 or more and
 * no enemy is left; state 2 copies the two 4x17-tile blocks of the roof's end
 * ($100,0 to $40,0 and $140,0) as the line offset passes them; state 4 waits
 * for the controls to be taken ($D60D bit 7); state 6 slows by 3/256 px a
 * frame until it stops, then goes.
 */
#include "train.h"
#include "glue.h"
#include "scenery.h"
#include "venice.h"
#include "../ai/engine.h"
#include "../ai/thug.h"

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

void level_stream_bytes(World *w, uint8_t which, uint8_t a, uint8_t b)
{
    Level *l = &w->lv;
    w->scratch_201f = a;                                          /* byte stores */
    w->scratch_2023 = (uint16_t)((w->scratch_2023 & 0xFF00) | b);
    hook(0x80A006, which);
    if (!which) {
        l->stream[0] = (uint16_t)((l->stream[0] & 0xFF00) | a);
        l->stream[1] = (uint16_t)((l->stream[1] & 0xFF00) | b);
    } else {
        l->stream[2] = (uint16_t)((l->stream[2] & 0xFF00) | a);
        l->stream[3] = (uint16_t)((l->stream[3] & 0xFF00) | b);
    }
}

int train_obj(const Enemy *e) { return e->desc == BANDS_DESC || e->desc == DEPART_DESC || e->desc == ROOF_DESC; }

/* $81:F01C */
static void next_state(Enemy *e) { e->state += 2; e->sub = e->step = 0; }

/* $80:8026 (venice.h's eng_hdma_alloc: FF2's answer where a host compares with
 * it, else channel 4): the bit in +97, the register offset in +98 (a word);
 * none free: the slot is cleared without the removal */
static int take_channel(Enemy *e)
{
    uint16_t r = eng_hdma_alloc ? eng_hdma_alloc(e->base) : 0x0010;
    uint8_t bit = (uint8_t)r;
    uint16_t off = (uint16_t)(r >> 8);
    hook(0x808026, 0);
    e->script = (uint16_t)(bit | (off << 8));
    e->script_bank = (uint8_t)(off >> 8);
    return bit != 0;
}

static void copy(uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy, uint8_t width, uint8_t rows, uint8_t keep)
{
    BgCopy c;
    c.src_x = sx; c.src_y = sy;
    c.dst_x = dx; c.dst_y = dy;
    c.width = width; c.rows = rows;
    c.keep = keep; c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}

static uint16_t w7e(const Enemy *e) { return (uint16_t)(e->timer | (e->delay << 8)); }
static void set_w7e(Enemy *e, uint16_t v) { e->timer = (uint8_t)v; e->delay = (uint8_t)(v >> 8); }
static uint32_t speed(const Enemy *e)                             /* +9D.+9B */
{
    return ((uint32_t)(e->f9d | (e->f9e << 8)) << 16) | (uint16_t)(e->f9b | (e->f9c << 8));
}
static void set_speed(Enemy *e, uint32_t v)
{
    e->f9b = (uint8_t)v; e->f9c = (uint8_t)(v >> 8); e->f9d = (uint8_t)(v >> 16); e->f9e = (uint8_t)(v >> 24);
}

void train_init(Enemy *e, World *w)
{
    if (e->desc == BANDS_DESC) {                                  /* $81:F49C */
        if (!take_channel(e)) e->flags = 0;
        return;
    }
    if (e->desc == DEPART_DESC) {                                 /* $81:F85D */
        take_channel(e);
        water_lines.line[1] = water_lines.line[2] = w->cam_x;    /* $DC71, $DC73 */
        set_w7e(e, w->cam_x);
        e->x = w->cam_x;
        e->xfrac = 0;
        e->vxfrac = e->vx = e->vyfrac = e->vy = 0;
        return;
    }
    water_lines.line[1] = w->lv.cam_copy[1];                      /* $81:EB17: $DC71 = $2034 */
    if (!take_channel(e)) { e->flags = 0; return; }
    set_speed(e, 0x40000u);
    e->f9a = 0;
    e->state = 0; e->sub = 0;
}

void train_remove(Enemy *e, World *w)
{
    (void)w;
    hook(0x80804D, (uint8_t)e->script);                           /* the channel back */
}

/* ---- type $34 ($81:F8AB) ---- */

void depart_update(Enemy *e, World *w)
{
    uint32_t v = (((uint32_t)e->vx << 16) | e->vxfrac) + 0x100u, p;
    uint16_t row;
    int i;
    e->vxfrac = (uint16_t)v; e->vx = (uint16_t)(v >> 16);
    if (e->vx >= 1) { e->vxfrac = 0; e->vx = 1; }
    p = (((uint32_t)e->x << 16) | e->xfrac) - (((uint32_t)e->vx << 16) | e->vxfrac);
    e->xfrac = (uint16_t)p; e->x = (uint16_t)(p >> 16);
    if (e->x < 0x100) { e->x = 0x100; next_state(e); }
    water_lines.line[(w->tick_a & 1) ? 2 : 1] = e->x;              /* $DC71 even frames, $DC73 odd */
    if ((e->x ^ w7e(e)) & 0xFFF8) {                               /* a column at x redrawn */
        set_w7e(e, e->x);
        copy(e->x, 0x210, e->x, 0x210, 1, 0x12, 0);
    }
    p = (((uint32_t)e->vy << 16) | e->vyfrac) + (((uint32_t)e->vx << 16) | e->vxfrac);
    e->vyfrac = (uint16_t)p; e->vy = (uint16_t)(p >> 16);
    if (e->vy >= 0x30) e->vy = (uint16_t)(e->vy - 0x30);
    row = (uint16_t)(((e->vy & 0x38) << 1) | 0x200);
    e->f82 = (uint8_t)row; e->f83 = (uint8_t)(row >> 8);
    for (i = 0; i < 16; i += 2) {
        uint16_t cx = data16(0x84F3F1u + (uint16_t)i), a = (uint16_t)(cx + 0x20);
        if (a < e->x || (uint16_t)(a - e->x) >= 0x120) continue;
        copy(0, row, cx, 0x90, 4, 2, 1);
    }
}

/* ---- type $20 ($81:EB79) ---- */

static void roof_common(Enemy *e, World *w)                       /* $81:EC30 */
{
    uint8_t a = e->f9a, jolt;
    uint32_t p;
    if (!a) {
        uint16_t s = w->seed;
        unsigned carry = (uint32_t)(uint16_t)(s * 0x89) + 0x3BE1 > 0xFFFF;   /* $80:8D4D's last addition */
        a = (uint8_t)((ff2_random(w) & 0x1F) + 8 + carry);
    }
    e->f9a = --a;
    jolt = a < 2;
    w->lv.ab4b = w->lv.ab4d = jolt;
    p = ((((uint32_t)(e->fa1 | (e->fa2 << 8))) << 16) | (uint16_t)(e->f9f | (e->fa0 << 8))) + speed(e);
    e->f9f = (uint8_t)p; e->fa0 = (uint8_t)(p >> 8); e->fa1 = (uint8_t)(p >> 16); e->fa2 = (uint8_t)(p >> 24);
    if (!(w->tick_a & 1)) w->lv.wobble_y = (uint16_t)(p >> 16);  /* the two tables' offsets, by the frame */
    else water_lines.line[1] = (uint16_t)(p >> 16);              /* $DC71 */
    w->lv.cam2_x = (uint16_t)((p >> 16) >> 4);
}

void roof_update(Enemy *e, World *w)
{
    switch (e->state) {
    case 0:                                                       /* $81:EB89 */
        if (w->lv.progress < 0x500 || w->enemies_active) e->timer = 0x3C;
        if (--e->timer == 0) { next_state(e); e->timer = 3; }
        break;
    case 2: {                                                     /* $81:EBAC */
        uint16_t v = (uint16_t)(w->lv.wobble_y & 0x1F0);
        uint8_t bit;
        if (v & 0xF0) break;
        bit = (v & 0x100) ? 2 : 1;
        if (!(e->timer & bit)) break;
        e->timer &= (uint8_t)~bit;
        copy(0x100, 0, bit == 1 ? 0x140 : 0x40, 0, 4, 0x11, 0);
        if (!e->timer) next_state(e);                             /* the channel stops ($244D) */
        break;
    }
    case 4:                                                       /* $81:EC0A */
        if (!(w->cutscene & 0x80)) break;
        next_state(e);
        /* fall through */
    default: {                                                    /* 6: $81:EC16 */
        uint32_t s = speed(e) - 0x300u;
        set_speed(e, s);
        if (s & 0x80000000u) { e->flags |= 0x40; return; }
        break;
    }
    }
    roof_common(e, w);
}

void train_update(Enemy *e, World *w)
{
    if (e->desc == BANDS_DESC) w->lv.wobble_y = (uint16_t)(w->lv.cam2_x >> 1);   /* $81:F4D9 */
    else if (e->desc == DEPART_DESC) depart_update(e, w);
    else roof_update(e, w);
}
