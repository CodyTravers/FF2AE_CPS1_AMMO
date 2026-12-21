/*
 * FF2's breakable containers (type $12, descriptor $81:E920): a solid object
 * (+00 bit 3) counted in $D73B, with health -1 so damage never breaks it.
 * Any hit (+7E) or a hit from a thrown body (+7F) breaks it on its next
 * frame; so does the fuse +A0 (240 frames, lit when it blocks something left
 * of the camera). Breaking drops its item (sub-type +04: below $20 the item
 * itself, else a random pick from $82:FABB) and sends its two halves flying
 * for 30 frames.
 */
#include "container.h"
#include "anim.h"
#include "glue.h"
#include "../ai/engine.h"
#include "../ai/thug.h"
#include "../player/player.h"

/* +99 is a word here (the second half's vertical speed) */
static void set_w99(Enemy *e, uint16_t v) { e->script_bank = (uint8_t)v; e->f9a = (uint8_t)(v >> 8); }
static uint16_t w99(const Enemy *e) { return (uint16_t)(e->script_bank | (e->f9a << 8)); }


void container_init(Enemy *e, World *w)
{
    e->reactions = 0x82FA8Du;                                     /* $82:DA92 */
    e->dmg_table = 0x82F871u;
    e->box_table = 0xCA37;
    e->attack_table = 0xCA8B;
    e->f2c = w->overlay_pal;
    e->ov_pal = w->overlay_pal;
    e->f2d = e->ov_prio = 0x0A;
    e->half_depth = 2;
    e->health_max = e->health = e->prev_health = 0;
    e->timer = e->delay = 0;
    anim_start(&e->an, 0xC3B6);
    w->enemies_b++;
    e->flags |= 0x08;
    e->mode = 2;
    e->fa0 = 0;
    e->state = 0;
}

/* $82:FB3B: when the attacker (+71) is pressing a direction this frame (its
 * pad record at +8D, pressed word, bits 8-11), the drop becomes $10 or $11 by
 * the frame's parity */
static void drop_override(Enemy *e, World *w)
{
    const PlayerObj *p;
    if (player_index(e->hit_by) < 0) { glue_unported = __LINE__; return; }
    p = player_obj(w, e->hit_by);
    if (p->pad_last.pressed & 0x0F00) e->f04 = (uint8_t)(0x10 + (w->tick_a & 1));
}

/* $82:D4E3 */
static void drop_item(Enemy *e, World *w)
{
    uint8_t item = e->f04;
    if (item >= 0x20) {
        uint8_t r = (uint8_t)(ff2_random(w) & 7);
        item = data8(0x82FABBu + (uint8_t)(((e->f04 & 0x0F) << 3) + r));
        if (item & 0x80) return;
    }
    obj_spawn(w, 0x15, (uint8_t)(item | 0x80), 0, e->x, e->y, e->height);
}

static void blink(Enemy *e, const World *w)
{
    e->f34 = (uint8_t)(((w->tick_a ^ w->tick_b) & 1) + 1);
}

/* $82:D323: the fuse or a hit breaks it next frame; off screen it goes */
void container_idle(Enemy *e, World *w)
{
    if (e->fa0 && --e->fa0 == 0) { e->state += 2; return; }
    if (e->timer | e->delay) { e->state += 2; return; }
    if (obj_off_screen(e, w, 0x20)) e->flags |= 0x40;              /* $80:FB0B */
}

/* $82:D36A: the halves start to fly apart */
void container_break(Enemy *e, World *w)
{
    anim_start(&e->an, 0xC3BD);
    e->ov_table = 0xC3C4; e->ov_bank = 0x83;
    e->ov_frame = 0;
    obj_overlay_load(e);
    e->oxfrac = e->xfrac; e->ox = e->x;
    e->oyfrac = e->yfrac; e->oy = e->y;
    e->ozfrac = e->hfrac; e->oz = e->height;
    e->vzfrac = 0x8000; e->vz = 4;
    e->script = 0; set_w99(e, 4);
    eng_sound(0x3C);
    e->f9b = 0x1E;
    e->state += 2;
    blink(e, w);
}

/* $82:D3D3: the halves fly apart for 30 frames */
void container_halves(Enemy *e, World *w)
{
    uint32_t v;
    if (--e->f9b == 0) { e->flags |= 0x40; return; }
    if (e->facing) {
        v = (((uint32_t)e->x << 16) | e->xfrac) + 0x18000u; e->x = (uint16_t)(v >> 16); e->xfrac = (uint16_t)v;
        v = (((uint32_t)e->ox << 16) | e->oxfrac) + 0x18000u; e->ox = (uint16_t)(v >> 16); e->oxfrac = (uint16_t)v;
    } else {
        v = (((uint32_t)e->x << 16) | e->xfrac) - 0x18000u; e->x = (uint16_t)(v >> 16); e->xfrac = (uint16_t)v;
        v = (((uint32_t)e->ox << 16) | e->oxfrac) - 0x18000u; e->ox = (uint16_t)(v >> 16); e->oxfrac = (uint16_t)v;
    }
    v = (((uint32_t)e->vz << 16) | e->vzfrac) - 0x4800u; e->vz = (uint16_t)(v >> 16); e->vzfrac = (uint16_t)v;
    v = (((uint32_t)e->height << 16) | e->hfrac) + (((uint32_t)e->vz << 16) | e->vzfrac);
    e->height = (uint16_t)(v >> 16); e->hfrac = (uint16_t)v;
    v = (((uint32_t)w99(e) << 16) | e->script) - 0x4800u; set_w99(e, (uint16_t)(v >> 16)); e->script = (uint16_t)v;
    v = (((uint32_t)e->oz << 16) | e->ozfrac) + (((uint32_t)w99(e) << 16) | e->script);
    e->oz = (uint16_t)(v >> 16); e->ozfrac = (uint16_t)v;
    blink(e, w);
}

void container_update(Enemy *e, World *w)
{
    switch (e->state) {
    case 0: container_idle(e, w); return;
    case 2:                                                       /* $82:D34A: break */
        if (e->timer) { drop_override(e, w); drop_item(e, w); }
        container_break(e, w);
        return;
    default: container_halves(e, w); return;
    }
}

void container_remove(World *w)
{
    w->enemies_b--;
}

void container_was_hit(Enemy *e, World *w, const HitInfo *h, int thrown)
{
    if (thrown) e->delay++; else e->timer++;
    obj_hit_spark(w, h->spark_x, (uint16_t)(e->y + 1), h->spark_z);   /* $82:9C3B */
    e->mode = 0;
    e->facing = h->direction;
}

void container_blocked(Enemy *e)
{
    if (!e->fa0) e->fa0 = 0xF0;
}

/* ---- Crates (type $14, descriptor $81:E970) ---- */

/* +97 (low byte) is the crate's fuse */
static uint8_t fuse97(const Enemy *e) { return (uint8_t)e->script; }
static void set_fuse97(Enemy *e, uint8_t v) { e->script = (uint16_t)((e->script & 0xFF00) | v); }

void crate_init(Enemy *e, World *w)                               /* $82:D52B */
{
    e->f2c = e->ov_pal = w->overlay_pal;
    e->f2d = e->ov_prio = 0x38;
    e->box_table = 0xCA37;
    e->attack_table = 0xCA8B;
    e->reactions = 0x82FB3Au;
    e->half_depth = 2;
    e->health_max = e->health = e->prev_health = 0;
    e->timer = e->delay = 0;
    w->enemies_b++;
    e->flags |= 0x08;
    set_fuse97(e, 0);
    e->state = 0;
}

static void shatter(Enemy *e, World *w)                           /* $82:D5A9 */
{
    uint8_t i;
    anim_start(&e->an, 0xC584);
#ifndef SPAWN_GENERIC
    (void)i;
    obj_debris(w, 2, e->x, e->y, (uint16_t)(e->height + 0x20), 5);   /* five type $19 spawns, as obj_spawn's */
#else
    for (i = 1; i < 6; i++) obj_spawn(w, 0x19, 2, 0, e->x, e->y, (uint16_t)(e->height + 0x20));
#endif
    eng_sound(0x0B);
    e->timer = 0x3C;
    e->state = 4;
}

void crate_update(Enemy *e, World *w)                             /* $82:D569 */
{
    switch (e->state) {
    case 0:                                                       /* $82:D577 */
        anim_start(&e->an, 0xC57D);
        e->mode = 2;
        e->state = 2;
        return;
    case 2:                                                       /* $82:D58F */
        if (e->timer) { drop_override(e, w); drop_item(e, w); shatter(e, w); }
        else if (e->delay) shatter(e, w);
        else if (fuse97(e)) { set_fuse97(e, (uint8_t)(fuse97(e) - 1)); if (!fuse97(e)) shatter(e, w); }
        if (obj_off_screen(e, w, 0x20)) e->flags |= 0x40;          /* $80:FB0B */
        return;
    default:                                                      /* $82:D5FC: flicker out */
        e->f34 ^= 0x80;
        if (--e->timer == 0) e->flags |= 0x40;
        return;
    }
}

void crate_blocked(Enemy *e)                                      /* $82:D631 */
{
    if (!fuse97(e)) set_fuse97(e, 0xF0);
}
