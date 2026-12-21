/*
 * FF2's items (type $15, descriptor $81:E99C). Sub-type +04 is the item;
 * spawned with bit 7 set (dropped from a container) it bounces twice before
 * it settles, otherwise it lies still. It glints every 6 frames (+5B) and is
 * removed once off screen. Picking it up ($82:D714) applies $82:FB6A[item]:
 * points, food (points at full health), one more life, invincibility, or a
 * weapon (the one already held is dropped as a new item). A thrown item
 * (type $16) flies off in an arc, lands, and becomes one of four items, or,
 * landing on a frame with bit 2 of the frame count ($ADC8) set and its
 * sub-type's bit 6 clear, blinks for 64 frames and goes.
 */
#include "item.h"
#include <string.h>
#include "anim.h"
#include "glue.h"
#include "../ai/engine.h"
#include "../player/player.h"

void item_init(Enemy *e, World *w)
{
    uint8_t prio;
    e->box_table = 0xCA37;
    e->health_max = e->health = e->prev_health = 0xFFFF;
    e->f2c = w->overlay_pal;
    e->state = 4;
    if (e->f04 & 0x80) {
        e->timer = 0;
        e->state = 0;
        e->f04 &= 0x1F;
    }
    prio = e->f04 < 3 ? 0x30 : 0x32;
    e->f2d = e->f82 = prio;
    e->f83 = 6;
    e->reactions = 0x820000u | (uint16_t)((e->f04 & 0x1F) * 2 + 0xFBAC);
    anim_start(&e->an, data16(0x82FB68u + (uint8_t)(e->f04 << 2)));
}

void item_update(Enemy *e, World *w)
{
    switch (e->state) {
    case 0: {                                                     /* $82:D6BF: bounce */
        uint32_t t = 0x82FD2Au + (uint8_t)(e->timer << 2);
        e->vzfrac = data16(t);
        e->vz = data16(t + 2);
        e->vxfrac = e->vx = e->vyfrac = e->vy = 0;
        e->state = 2;
        break;
    }
    case 2:                                                       /* $82:D6E3 */
        if (obj_fall(e, w, 0x20) == 2) break;
        obj_land(e, w);
        e->state = ++e->timer < 2 ? 0 : 4;
        break;
    case 4:                                                       /* $82:D709 */
        e->mode = 1;
        e->state = 6;
        break;
    default:                                                      /* $82:D33D */
        if (obj_off_screen(e, w, 0x20)) e->flags |= 0x40;
        break;
    }
    if (--e->f83 == 0) e->f5b = 0x25;                             /* glint */
    else if (e->f83 & 0x80) { e->f83 = 6; e->f5b = e->f82; }
}

void item_picked(Enemy *e, World *w)
{
    uint8_t k = (uint8_t)(e->f04 << 2), amount = data8(0x82FB6Au + k), kind = data8(0x82FB6Bu + k);
    PlayerObj *p;
    eng_sound(0x40);
    if (player_index(e->hit_by) < 0) { glue_unported = __LINE__; return; }
    p = player_obj(w, e->hit_by);
    if (kind & 0x80) {
        if (amount == 3) player_add_life(p);
        else if (amount == 4) p->invuln = 0xD2;
        else {
            uint8_t old = p->weapon;
            p->weapon = amount;
            p->f4e = 1;
            if (!(old & 0x80)) obj_spawn(w, 0x15, old, 0, p->x, p->y, 0);
        }
    } else if (kind == 0 || p->health_max == p->health) {
        obj_award(w, p->base, amount);                          /* $82:D021 */
    } else {
        player_heal(p, kind);
    }
    e->flags |= 0x40;
}

/* ---- Thrown items (type $16, descriptor $81:E9BC) ---- */

void thrown_item_init(Enemy *e, World *w)
{
    uint8_t k;
    e->f2c = w->overlay_pal;
    e->f2d = 0x30;
    e->state = 0;
    e->vxfrac = 0x8000; e->vx = 1;
    e->vzfrac = 0x1000; e->vz = 5;
    e->vyfrac = e->vy = 0;
    e->facing = 0;
    if (e->f04 & 0x80) {                                          /* to the left: one's complement, as FF2 */
        e->vxfrac = (uint16_t)~e->vxfrac;
        e->vx = (uint16_t)~e->vx;
        e->facing = 1;
    }
    k = (uint8_t)(e->f04 << 1);
    e->variant = (uint8_t)(k >> 7);                               /* sub-type bit 6: never blinks away */
    e->f04 = (uint8_t)(k & 6);
    anim_start(&e->an, data16(0x82FD32u + e->f04));
}

void thrown_item_update(Enemy *e, World *w)
{
    if (e->state == 0) {                                          /* $82:D815 */
        if (obj_fall(e, w, 0) == 2) { anim_advance(&e->an); return; }
        obj_land(e, w);
        if (w->no_effects && (uint16_t)(e->x - 0x140) < 0x60 && e->y < 0xD8) e->y = 0xD8;
        anim_start(&e->an, data16(0x82FD38u + e->f04));
        if (!e->variant && (w->tick_a & 4)) {                     /* blinks away */
            e->timer = 0;
            e->state = 2;
            return;
        }
        e->flags |= 0x40;
        obj_spawn(w, 0x15, (uint8_t)(e->f04 >> 1), 0, e->x, e->y, 0);
        return;
    }
    if (++e->timer >= 0x40) { e->flags |= 0x40; return; }       /* $82:D893 */
    if (e->timer & 1) e->f34 &= (uint8_t)~1;
    else e->f34 |= 1;
}

/* ---- The thrown knife (type $17, descriptor $81:E9D8) ---- */

void knife_init(Enemy *e, World *w)
{
    e->reactions = 0x82FBACu;                                     /* $82:DA92 */
    e->dmg_table = 0x82F871u;
    e->health_max = e->health = e->prev_health = 0xFFFF;
    e->box_table = 0xCA37;
    e->attack_table = 0xCA8B;
    e->f2c = w->overlay_pal;
    e->f2d = 0x30;
    e->kind = 0x39;
    e->mode = 2;
    e->state = 0;
    e->vxfrac = 0x8000; e->vx = 3;
    e->vyfrac = e->vy = 0;
    e->facing = 0;
    if (e->f04 & 0x80) {                                          /* to the left: one's complement, as FF2 */
        e->vxfrac = (uint16_t)~e->vxfrac;
        e->vx = (uint16_t)~e->vx;
        e->facing = 1;
    }
    e->f04 &= 0x7F;
    anim_start(&e->an, data16(0x82FD3Eu + (uint8_t)(e->f04 * 2)));
}

/* $82:D98E: the knife falls as a thrown item, flying back the other way */
static void knife_drop(Enemy *e, World *w)
{
    obj_spawn(w, 0x16, (uint8_t)(e->f04 | (e->facing ? 0 : 0x80)), 0, e->x, e->y, e->height);
    e->flags |= 0x40;
    eng_sound(0x38);
}

static uint8_t obj_type(World *w, uint16_t base)
{
    Enemy *o;
    if (player_index(base) >= 0) return player_obj(w, base)->chr;
    o = world_enemy(w, base);
    return o ? o->type : 0xFF;
}

void knife_update(Enemy *e, World *w)
{
    Body me;
    uint16_t other, hx = 0, hz = 0;
    HitInfo h;
    uint8_t t;
    if (obj_off_screen_sides(e, w, 0x20, 0x0F)) { e->flags |= 0x40; return; }   /* $80:FAFD */
    if (obj_move(e, w, 0) == 3 || w->phys->pushed) { knife_drop(e, w); return; }
    enemy_body(e, &me);
    other = obj_first_hit(w, &me, 2, &hx, &hz);                  /* $82:84A2 */
    if (!other) return;
    t = obj_type(w, other);
    if (t >= 0x10) { knife_drop(e, w); return; }                  /* not a fighter */
    hit_clear(&h);
    h.attacker = e->base;
    h.att_kind = e->kind;
    obj_stats(w, e->hit_by, &h.att_table, &h.att_level);
    h.direction = (uint8_t)(e->facing ^ 1);
    h.type = 0x82; h.index = 1; h.mode = 2;
    h.spark_x = hx; h.spark_z = hz;
    h.no_effects = w->no_effects;
    if (player_index(other) >= 0) player_obj(w, other)->hit_by = e->hit_by;
    else world_enemy(w, other)->hit_by = e->hit_by;
    obj_was_hit(w, other, &h);                                    /* $81:8259 */
    if (t < 3) obj_health_bar(w, other, e->base);                 /* $82:CDF3, D = the player hit, A = the knife */
    obj_health_bar(w, e->hit_by, other);                          /* $82:CDF3 */
    obj_award(w, e->hit_by, data8(0x83D500u + (uint8_t)(data8(0x83D500u + obj_type(w, e->hit_by)) + h.index)));   /* $82:8671 */
    e->flags |= 0x40;
}

void knife_was_hit(Enemy *e, World *w, const HitInfo *h)
{
    knife_drop(e, w);
    obj_spark(w, 1, h->spark_x, (uint16_t)(e->y + 1), h->spark_z);   /* $82:9C63 */
}
