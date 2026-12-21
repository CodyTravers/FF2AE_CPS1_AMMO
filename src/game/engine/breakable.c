/*
 * Breakable walls and doors (type $3D, descriptor $81:F9A2) and their debris
 * (type $19, descriptor $81:EA18). A wall waits for the script's pause
 * ($D60D bit 7) to hold for 4 frames, becomes hittable, and on its first hit
 * writes the broken wall into the stage map ($80:A340 with "keep") and throws
 * eight pieces of debris; each piece flies off at a random speed, falls,
 * blinks for its last 10 frames and is removed after 33. The breakable
 * obstacle (type $24, descriptor $81:EF5D) waits for its first hit; it
 * then shows its broken block, makes a 5x3 patch of collision cells flat
 * floor ($80:F211) and throws eight pieces of debris.
 */
#include "breakable.h"
#include "anim.h"
#include "glue.h"
#include "scenery.h"
#include "../ai/engine.h"
#include "../ai/thug.h"

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

static void next_state(Enemy *e)                                  /* $81:F01C */
{
    e->state += 2;
    e->sub = 0;
    e->step = 0;
}

uint8_t wall_seen;

void wall_init(Enemy *e)
{
    wall_seen = 1;
    e->reactions = 0x84F47Bu;
    e->health_max = e->health = e->prev_health = 0;
    e->height = 0;
    e->box_table = 0xCA37;
    anim_start(&e->an, 0xC3CB);
    e->half_depth = 0x1C;
    e->timer = 0;
    e->state = 0;
}

/* $81:FA48: the broken wall `k` ($84:F401, 11 bytes each) and its debris */
void obj_break_wall(World *w, uint8_t k)
{
    uint32_t t = 0x84F401u + (uint8_t)(k * 11);
    BgCopy c;
    uint8_t i, width = data8(t + 8), rows = data8(t + 9), kind = data8(t + 10);
    c.dst_x = data16(t);
    c.dst_y = data16(t + 2);
    c.src_x = data16(t + 4);
    c.src_y = data16(t + 6);
    c.width = width;
    c.rows = rows;
    c.keep = 1;
    c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
#ifndef SPAWN_GENERIC
    (void)i;
    obj_debris(w, kind, (uint16_t)(c.dst_x + width * 4), (uint16_t)(c.dst_y + rows * 8), (uint16_t)(rows * 4 + rows), 8);
#else
    for (i = 0; i < 8; i++)
        obj_spawn(w, 0x19, kind, 0,
                  (uint16_t)(c.dst_x + width * 4), (uint16_t)(c.dst_y + rows * 8), (uint16_t)(rows * 4 + rows));
#endif
    eng_sound(0x0B);
}

void wall_update(Enemy *e, World *w)
{
    switch (e->state) {
    case 0:                                                       /* $81:FA00 */
        if (!(w->cutscene & 0x80)) e->delay = 0;
        if (++e->delay >= 4) { e->mode = 2; next_state(e); }
        return;
    case 2:                                                       /* $81:FA1B */
        if (e->timer) { e->mode = 0; e->state = 4; }
        return;
    case 4:                                                       /* $81:FA2C */
        obj_break_wall(w, e->f04);
        next_state(e);
        return;
    default:                                                      /* $81:FA38 */
        e->flags |= 0x40;
        return;
    }
}

void wall_was_hit(Enemy *e)                                       /* $81:FA3F */
{
    e->mode = 0;
    e->timer++;
}

/* $80:8D07 used as (a * n) >> 8: a random index below n */
static uint8_t scaled(uint8_t a, uint8_t n)
{
    return (uint8_t)(((uint16_t)a * n) >> 8);
}

void debris_init(Enemy *e, World *w)
{
    uint8_t base, r, k;
    int32_t v;
    e->f2c = w->overlay_pal;
    e->f2d = data8(0x82FD45u + (uint8_t)(e->f04 << 1));
    base = data8(0x82FD44u + (uint8_t)(e->f04 << 1));
    e->timer = base;
    r = ff2_random(w);
    e->delay = r;
    k = scaled(r, data8(0x82FD44u + base));
    anim_start(&e->an, data16(0x82FD45u + (uint8_t)((k << 1) + base)));
    v = (int32_t)r * 8 - 0x401;                                   /* SBC with the carry clear */
    v *= 256;                                                     /* written from +1C: x speed in 1/256 px */
    e->vxfrac = (uint16_t)(((uint32_t)v & 0xFF00) | (e->vxfrac & 0x00FF));
    e->vx = (uint16_t)((uint32_t)v >> 16);
    e->vy = 0;
    e->vz = 4;
    e->timer = 0x20;
}

void debris_update(Enemy *e, World *w)
{
    obj_fall(e, w, 0xFFFF);                                       /* $80:F4CA */
    if (e->timer < 10) {
        if (data8(0x82FD6Eu + e->timer)) e->f34 |= 1;
        else e->f34 &= (uint8_t)~1;
    }
    if (--e->timer & 0x80) e->flags |= 0x40;
}

/* Type $1A ($81:EA50): the bonus stage's flying parts; the per-frame routine
 * is the debris'. Sub-type groups set the throw ($82:DB77) and the animation
 * ($82:DB8D); bit 7 throws to the left. */
void parts_init(Enemy *e, World *w)
{
    static const uint16_t anims[] = { 0xC3D2, 0xC3D9, 0xC3D9, 0xC3E0, 0xC3E7, 0xC3E0, 0xC3E7, 0xC3EE,
                                      0xC3D2, 0xC3D9, 0xC3E0 };
    uint8_t k = (uint8_t)(e->f04 << 1), g = (uint8_t)(k >> 1);
    e->f2c = w->overlay_pal;
    e->f2d = 0x11;
    e->vxfrac = 0;
    if (g < 2)      { e->vx = 1; e->vzfrac = 0x8800; e->vz = 2; e->timer = 0x14; }
    else if (g < 5) { e->vx = 0; e->vzfrac = 0x8800; e->vz = 2; e->timer = 0x14; }
    else if (g < 8) { e->vx = 3; e->vzfrac = 0xF000; e->vz = 3; e->timer = 0x20; }
    else            { e->vx = 2; e->vzfrac = 0x1000; e->vz = 5; e->timer = 0x20; }
    e->vyfrac = e->vy = 0;
    if (e->f04 & 0x80) {                                          /* one's complement, as FF2 */
        e->vxfrac = (uint16_t)~e->vxfrac;
        e->vx = (uint16_t)~e->vx;
    }
    anim_start(&e->an, g < 11 ? anims[g] : anims[0]);
}

/* ---- The breakable obstacle (type $24, descriptor $81:EF5D) ---- */

void stage_cells_floor(World *w, uint16_t x, uint16_t y, uint8_t cols, uint8_t rows)
{
    uint16_t index = (uint16_t)((((y & 0xFF00) >> 4) | (x >> 8)) << 1), at;
    uint8_t blk = w->phys->block(index), c;
    if (blk == 0xFF) return;
    at = (uint16_t)(((uint16_t)blk << 9) + (((y & 0xF0) << 1) | ((x & 0xF0) >> 3)));
    do {
        uint16_t o = at;
        c = cols;
        do {
            if (w->phys->cell_set) w->phys->cell_set(o, 1);
            o = (uint16_t)(o + 2);
        } while (--c);
        at = (uint16_t)(at + 0x20);
    } while (--rows);
    physics_cells_changed(w->phys);                     /* (not FF2) cells set: no cached square */
}

void obstacle_init(Enemy *e)
{
    wall_seen = 1;
    e->reactions = 0x84F28Cu;
    e->health_max = e->health = e->prev_health = 0;
    e->height = 0;
    e->box_table = 0xCA37;
    anim_start(&e->an, 0xC3CB);
    e->half_depth = 0x1C;
    e->mode = 2;
    e->state = 0;
}

void obstacle_update(Enemy *e, World *w)
{
    BgCopy c;
    uint8_t i, k;
    switch (e->state) {
    case 0: return;                                               /* $81:EFBB: wait for a hit */
    case 2:                                                       /* $81:EFBC: broken */
        k = (uint8_t)(e->f04 << 2);
        c.src_x = data16(0x84F2AEu + k);
        c.src_y = data16(0x84F2B0u + k);
        c.dst_x = (uint16_t)(e->x - 0x18);
        c.dst_y = (uint16_t)(e->y - 0xB0);
        c.width = 6;
        c.rows = 0x1A;
        c.keep = 0;
        c.layer = 0;
        hook(0x80A340, 0);
        eng_bg_copy(&c);
        hook(0x80F211, 0);
        stage_cells_floor(w, (uint16_t)(e->x - 0x28), (uint16_t)(e->y - 0x10), 5, 3);
        eng_sound(0x0B);
        next_state(e);
        return;
    default:                                                      /* $81:F027: debris, removed */
        k = e->f04 == 3;
#ifndef SPAWN_GENERIC
        (void)i;
        obj_debris(w, k, e->x, e->y, 0x50, 8);         /* eight type $19 spawns, as obj_spawn's */
#else
        for (i = 0; i < 8; i++) obj_spawn(w, 0x19, k, 0, e->x, e->y, 0x50);
#endif
        e->flags |= 0x40;
        return;
    }
}

void obstacle_was_hit(Enemy *e)                                   /* $81:F063 */
{
    e->mode = 0;
    e->state = 2;
}
