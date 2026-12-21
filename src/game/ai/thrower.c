/*
 * Type $09 (descriptor $81:AD02): the stand-off fighter's bomb thrower. It
 * takes type $08's graphics, tables and set-up (variant 2) with 16 health,
 * walks to a point across the screen, turns to its target and throws the
 * bomb it carries (type $1E, game/engine/props.c), then walks off the screen
 * the way its sub-type gives. Hit or knocked out before the throw, it drops
 * the bomb. Its removal and the end of a shared reaction are type $08's; its
 * hits and reactions the thug's.
 *
 * States (+05): 0 shared reactions, 2 the walk and throw (sub-states 0-12).
 * +97 the side it leaves by (the sub-type at the spawn, toggled at each
 * turn), +99 the bomb overlay's position table ($83:AF1D), +9B set once the
 * bomb is gone, +9C the bomb's spin frame.
 */
#include "thrower.h"
#include "ai_lib.h"
#include "engine.h"
#include "stalker.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_WALK 2

static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }
static uint16_t overlay_table(const Enemy *e) { return (uint16_t)(e->script_bank | (e->f9a << 8)); }   /* +99 */

void thrower_init(Enemy *e, World *w)                             /* +00 $81:AD95 */
{
    e->script = (uint16_t)((e->script & 0xFF00) | e->f04);        /* +97 */
    e->f04 = 2;
    e->f9b = 0;
    e->f9c = 0;
    e->script_bank = 0x1D; e->f9a = 0xAF;                         /* +99 = $AF1D */
    stalker_init(e, w);                                           /* $81:ADB9 */
    e->health_max = e->health = e->prev_health = 0x10;
}

/* $81:B32C: throw the bomb from the overlay's place, its speed by the
 * distance to the target (half of it, 8 to $7F, toward the facing) */
static void throw_bomb(Enemy *e, World *w)
{
    uint16_t d;
    uint8_t s;
    if (e->f9b) return;
    e->f9b++;
    eng_sound(0x37);
    d = (uint16_t)(target_obj(w, e)->x - e->x);
    if (d & 0x8000) d = (uint16_t)-d;
    if (d >= 0x100) d = 0xFF;
    s = (uint8_t)d;
    if (s < 0x11) s = 0x10;
    s >>= 1;
    if (e->facing) s = (uint8_t)-s;
    w->scratch_201f = (uint8_t)e->ox; w->scratch_2020 = (uint8_t)(e->ox >> 8);
    w->scratch_2023 = e->oz;
    w->scratch_2027 = (uint16_t)(0x1E | (s << 8));
    obj_spawn(w, 0x1E, s, 0, e->ox, e->oy, e->oz);               /* $80:F35F */
}

/* $81:B384: drop the bomb, `up` px above its height; sub-type -4 when the
 * last hit's direction ($AD95) has bit 7 set, else 4 (a knock-out passes no
 * hit: FF2 reads the global, whose directions are 0 and 1) */
static void drop_bomb(Enemy *e, World *w, const HitInfo *h, uint16_t up)
{
    uint8_t s = 4;
    uint16_t z;
    if (e->f9b) return;
    e->f9b++;
    if (h && (h->direction & 0x80)) s = (uint8_t)-s;              /* $AD95 */
    z = (uint16_t)(e->height + up);
    w->scratch_201f = (uint8_t)e->x; w->scratch_2020 = (uint8_t)(e->x >> 8);
    w->scratch_2023 = z;
    w->scratch_2027 = (uint16_t)(0x1E | (s << 8));
    obj_spawn(w, 0x1E, s, 0, e->x, e->y, z);
}

static void walk_speed(Enemy *e)
{
    e->vxfrac = 0x8000; e->vx = 2;
    e->vyfrac = e->vy = 0;
}

static void st_walk(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: {                                                     /* $81:B20C */
        uint8_t r;
        e->mode = 3;
        if (e->f9b) { e->sub = 10; return; }
        e->sub += 2;
        r = (uint8_t)(ff2_random(w) & 0x0E);
        e->pos = r;
        e->px = (uint16_t)(data16(0x83F2E2u + r) + w->cam_x);
        walk_speed(e);
        ai_aim(e);                                                /* $81:8725 */
        e->facing = e->px < e->x ? 1 : 0;                         /* $81:B042 */
        anim_start(&e->an, 0xAE43);
        return;
    }
    case 2: {                                                     /* $81:B254 */
        anim_advance(&e->an);
        if (obj_move(e, w, 0) == 3 || w->phys->pushed) { e->sub += 2; return; }
        if ((uint16_t)((uint16_t)(e->x - e->px) + 8) < 0x10) e->sub += 2;
        return;
    }
    case 4:                                                       /* $81:B281 */
        ai_face_target(e, w);
        anim_start(&e->an, 0xAE56);
        e->sub += 2;
        return;
    case 6:                                                       /* $81:B295 */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0xF0) { e->sub += 2; throw_bomb(e, w); }
        return;
    case 8:                                                       /* $81:B2AB */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) e->sub += 2;
        return;
    case 10: {                                                    /* $81:B2BE: turn to the side to leave by */
        uint8_t side = (uint8_t)e->script;
        e->facing = side;
        e->script = (uint16_t)((e->script & 0xFF00) | (uint8_t)(side ^ 1));
        walk_speed(e);
        if (e->facing) {                                          /* one's complement, as FF2 */
            uint32_t v = (uint32_t)0 - (((uint32_t)e->vx << 16) | e->vxfrac) - 1;
            e->vxfrac = (uint16_t)v; e->vx = (uint16_t)(v >> 16);
        }
        anim_start(&e->an, 0xAE43);
        e->sub += 2;
        return;
    }
    default:                                                      /* 12: $81:B2F9, walk off */
        if (obj_move(e, w, 0) == 3 || w->phys->pushed) { e->sub -= 2; return; }
        if ((uint16_t)((uint16_t)(e->x - w->cam_x) + 0x14) >= 0x128) e->flags |= 0x40;
        anim_advance(&e->an);
        return;
    }
}

/* $81:B3BA: the bomb it carries, an overlay placed by the body's frame */
static void bomb_overlay(Enemy *e, World *w)
{
    uint8_t b;
    uint16_t x;
    if (e->f4e & 0x80) return;
    if (e->f4e) {
        e->f4e = 0;
        e->ov_pal = w->overlay_pal;
        e->ov_prio = 0x32;
        e->ov_table = 0xCA03; e->ov_bank = 0x83;                  /* $82:E071 */
    }
    if (e->f9b) { e->f34 &= (uint8_t)~0x02; return; }
    if (!(w->tick_a & 3) && ++e->f9c >= 3) e->f9c = 0;
    b = (uint8_t)(data8(((uint32_t)e->an.frame_bank << 16) | e->an.frame) & 0x3F);
    if (!b) { e->f34 &= (uint8_t)~0x02; return; }
    w->scratch_201f = b;
    x = (uint16_t)(overlay_table(e) + (uint8_t)(b * 3));
    {
        /* facing left: the facing byte minus the table's x (SBC with the
         * carry set), as the charger's dust */
        uint8_t v = data8(0x830000u + x), f;
        if (e->facing) v = (uint8_t)(e->facing - v);
        e->ox = (uint16_t)(e->x + (int8_t)v);
        e->oz = (uint16_t)(e->height + (int8_t)data8(0x830001u + x));
        e->oy = e->y;
        f = data8(0x830002u + x);
        e->ov_frame = f ? f : e->f9c;
    }
    obj_overlay_load(e);
    e->f34 |= 0x02;
}

void thrower_update(Enemy *e, World *w)                           /* +02 $81:B1CC */
{
    if (obj_off_screen(e, w, 0xB0)) { e->flags |= 0x40; return; } /* $80:FB12 */
    if (!e->hitstop || !--e->hitstop) {
        if (e->state == ST_REACT) react_update(e, w);
        else st_walk(e, w);
    }
    bomb_overlay(e, w);
}

void thrower_was_hit(Enemy *e, World *w, const HitInfo *h)        /* +06 $81:B45E */
{
    thug_was_hit(e, w, h);                                        /* $81:896D */
    drop_bomb(e, w, h, 0x38);
}

void thrower_ko(Enemy *e, World *w)                               /* +10 $81:B46E */
{
    react_enter(e, w, 0x18);                                      /* $81:82A3 */
    drop_bomb(e, w, 0, 8);
}
