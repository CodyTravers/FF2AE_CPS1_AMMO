/*
 * Stage 3's area objects: the sprite with an overlay of area 7 (type $18,
 * descriptor $81:E9F8) and the hazards that hurt whoever touches them (type
 * $1B, $81:EA34, also in area 17). See props.h.
 */
#include "props.h"
#include "glue.h"
#include "anim.h"
#include "../ai/engine.h"

/* type $18: +00 $82:D9CD. Its own graphics ($A7:F000) for the body and an
 * overlay drawn 32 px to its left; it only draws after that (+02 $82:DA1D) */
void prop18_init(Enemy *e)
{
    uint8_t set = eng_gfx_alloc(0xF000, 0xA7, e->base);
    e->f2c = e->ov_pal = set;
    e->f2d = e->ov_prio = 0x22;
    e->ox = (uint16_t)(e->x - 0x20);
    e->oyfrac = e->yfrac; e->oy = e->y;
    e->ozfrac = e->hfrac; e->oz = e->height;
    anim_start(&e->an, 0xD324);
    e->ov_table = 0xD31D; e->ov_bank = 0x83;                      /* $82:E071 */
    e->ov_frame = 0;
    obj_overlay_load(e);
}

void prop18_remove(Enemy *e)                                      /* +04 $82:DA22 */
{
    eng_gfx_free(e->f2c);
}

/* $82:DA92: a hazard's tables: reactions, damage $82:F871, no health */
static void hazard_tables(Enemy *e, World *w, uint32_t reactions)
{
    e->reactions = reactions;
    e->dmg_table = 0x82F871u;
    e->health_max = e->health = e->prev_health = 0xFFFF;
    e->box_table = 0xCA37;
    e->attack_table = 0xCA8B;
    e->f2c = w->overlay_pal;
}

/* type $1B: +00 $82:DABA */
void hazard_init(Enemy *e, World *w)
{
    hazard_tables(e, w, 0x82FD40u);
    anim_start(&e->an, 0xC426);
    e->f2d = 0x32;
    e->half_depth = 2;
    e->kind = 0x43;
    e->timer = 0;
    e->state = 0;
}

/* +02 $82:DAE2: on screen, the first touch (a hit, $82:DFF8) sets it off:
 * a sound, its other animation and palette; it hurts while that plays, then
 * goes */
void hazard_update(Enemy *e, World *w)
{
    if (e->state == 0) {                                          /* $82:DAF2 */
        if (obj_off_screen(e, w, 0x20)) e->flags |= 0x40;         /* $82:D33D */
        if ((uint16_t)((uint16_t)(e->x - w->cam_x) + 4) >= 0x108) return;
        if (!obj_touch_hit(e, w)) return;
        eng_sound(0x3E);
        anim_start(&e->an, 0xC407);
        e->f2d = 0x1F;
        e->half_depth = 8;
        e->state += 2;                                            /* $82:D1DD */
        e->sub = 0;
        e->step = 0;
        return;
    }
    obj_touch_hit(e, w);                                          /* $82:DB2A */
    anim_advance(&e->an);
    if (anim_record_flags(&e->an) & 0x80) e->flags |= 0x40;
}

/* type $1F: +00 $82:DFA6. A burst that sways about its spawn x by the
 * sub-type's amplitude ($82:FDA4), hurting what it touches ($82:DFF8), until
 * its animation ends */
void burst_init(Enemy *e, World *w)
{
    hazard_tables(e, w, 0x82FD76u);
    e->f2d = 0x32;
    e->kind = 0x43;
    e->timer = (uint8_t)e->x; e->delay = (uint8_t)(e->x >> 8);   /* +7E: the spawn x */
    {
        uint16_t a = data16(0x82FDA4u + (uint8_t)(e->f04 << 1));
        e->f82 = (uint8_t)a; e->f83 = (uint8_t)(a >> 8);
    }
    anim_start(&e->an, 0xC5EA);
}

void burst_update(Enemy *e, World *w)                             /* +02 $82:DFD2 */
{
    uint16_t a = (uint16_t)-(uint16_t)(e->f82 | (e->f83 << 8));
    e->f82 = (uint8_t)a; e->f83 = (uint8_t)(a >> 8);
    e->x = (uint16_t)(a + (uint16_t)(e->timer | (e->delay << 8)));
    obj_touch_hit(e, w);
    anim_advance(&e->an);
    if (anim_record_flags(&e->an) & 0x80) e->flags |= 0x40;
}

/* type $1E: +00 $82:DE4E. Thrown by type $09: flies by its sub-type's speed
 * (sub-type x 8 / 256 px a frame, the sign its facing), falls, lands, blinks
 * and lets out four bursts (type $1F, sub-types 0-3) 18 frames apart, then
 * goes; a hit knocks it away and it lets none out. */
void bomb_init(Enemy *e, World *w)
{
    uint16_t v = (uint16_t)((uint16_t)(int16_t)(int8_t)e->f04 << 3);
    e->state = 0;
    e->f2c = w->overlay_pal;
    e->f2d = 0x32;
    e->mode = 0;
    e->timer = 0x20;
    e->reactions = 0x82FD68u;
    e->box_table = 0xCA37;
    e->health_max = e->health = e->prev_health = 0xFFFF;
    anim_start(&e->an, 0xC9D5);
    e->vxfrac = (uint16_t)((e->vxfrac & 0xFF) | (v << 8));        /* +1C-+1E: the speed as 8.8, sign-extended */
    e->vx = (uint16_t)((v >> 8) | ((v & 0x8000) ? 0xFF00 : 0));
    e->facing = (v & 0x8000) ? 1 : 0;
    e->vyfrac = e->vy = 0;
    e->vzfrac = 0xA000; e->vz = 5;
}

void bomb_update(Enemy *e, World *w)                              /* +02 $82:DEB3 */
{
    if (e->state == 0 && (int8_t)--e->timer < 0) {                /* $82:DEC5 */
        e->mode = 2;
        e->state += 2;
    }
    if (e->state < 4) {                                           /* $82:DED3 */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        anim_start(&e->an, 0xC9F8);
        e->state += 2;
        e->timer = 0;
        e->delay = 0;
        e->f82 = 0x10;
        if (e->health) eng_sound(0x0C);
        return;
    }
    if ((int8_t)--e->timer < 0) {                                 /* $82:DF0E */
        uint8_t n = e->delay++;
        e->timer = 0x11;
        if (n == 3) e->flags |= 0x40;
        if ((uint8_t)e->health) {                                 /* its low byte */
            w->scratch_201f = (uint8_t)e->x; w->scratch_2020 = (uint8_t)(e->x >> 8);
            w->scratch_2023 = 0;
            w->scratch_2027 = (uint16_t)(0x1F | (n << 8));
            obj_spawn(w, 0x1F, n, 0, e->x, e->y, 0);              /* $80:F35F */
        }
    }
    if (e->f82) {                                                 /* $82:DF46: blink */
        if (--e->f82 & 1) e->f34 |= 0x01;
        else e->f34 &= (uint8_t)~0x01;
    }
}

void bomb_was_hit(Enemy *e, World *w, const HitInfo *h)           /* +06 $82:DF5D */
{
    eng_sound(h->att_kind);                                       /* the attacker's +64 */
    e->health = 0;
    e->vxfrac = 0x8000; e->vx = 1;
    e->vzfrac = 0xF000; e->vz = 3;
    e->vyfrac = e->vy = 0;
    if (h->direction & 0x80) {                                    /* one's complement, as FF2 */
        uint32_t v = (uint32_t)0 - (((uint32_t)e->vx << 16) | e->vxfrac) - 1;
        e->vxfrac = (uint16_t)v; e->vx = (uint16_t)(v >> 16);
    }
    anim_start(&e->an, 0xC9F8);
    obj_spark(w, 1, h->spark_x, (uint16_t)(e->y + 1), h->spark_z);   /* $82:9C63 */
}
