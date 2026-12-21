/*
 * Stage 1's type $04 enemy (descriptor $81:8FA1): a charger. It moves by a
 * heading (+0B, 256 to a turn) and a speed (+0C) instead of the thug's
 * walk-to-point, curving toward a point beside its target; it charges along a
 * heading with a dust overlay that follows its animation, and slows to a stop
 * after a charge. Its first landed charge knocks down (descriptor +08); hits,
 * reactions and the thrown / knocked-out handlers are the thug's.
 *
 * States (+05): 0 shared reactions, 2 move about, 4 attack script.
 */
#include "charger.h"
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_MOVE 2
#define ST_ATTACK 4
#define RANGE 0x20
#define WALK 0x9C76            /* animation records, bank $83 */

static void go(Enemy *e, uint8_t state) { e->state = state; e->sub = 0; }
static void move_about(Enemy *e) { go(e, ST_MOVE); }                /* $81:90A5 */
static void attack(Enemy *e) { go(e, ST_ATTACK); }                   /* $81:91C5 */

static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }
static int8_t sx8(uint8_t v) { return (int8_t)v; }

/* $81:937F: the charge heading toward the target, in six classes ($83:EED1) */
static uint8_t charge_heading(const Enemy *e, World *w)
{
    const PlayerObj *t = target_obj(w, e);
    uint8_t a = ai_heading_to(e, t->x, t->y), k;                     /* $81:88D1 */
    if (!(a & 0x80)) k = a < 0x38 ? 0 : a < 0x48 ? 1 : 2;
    else k = a < 0xB8 ? 3 : a < 0xC8 ? 4 : 5;
    return data8(0x83EED1u + k);
}

/* $81:93A8: a sound when the animation enters a new marked phase */
static void phase_sound(Enemy *e)
{
    uint8_t f = (uint8_t)(anim_record_flags(&e->an) & 0xF0);
    if (f == e->f82) return;
    e->f82 = f;
    if (f) eng_sound(0x10);
}

/* ---- state 2: move about ($81:906C) ---- */

static void walk_setup(Enemy *e, World *w, uint8_t base)          /* $81:90ED */
{
    ai_side_point(e, w, base);
    e->f9a = 0x20;
    e->speed = 0x100;
    e->state = ST_MOVE;
    e->sub = 2;
}

static void random_walk(Enemy *e, World *w)                       /* $81:90B4 */
{
    walk_setup(e, w, ff2_random(w) >= 0xA0);
}

static void aim_at_point(Enemy *e, World *w)                      /* $81:9136 */
{
    uint16_t px, py;
    ai_face_target(e, w);
    ai_point(e, w, &px, &py);
    e->heading = ai_heading_to(e, px, py);
    ai_velocity(e);
    e->timer = 0;
    e->mode = 3;
    e->fa1 = 0;
    e->sub += 2;
}

static void curve(Enemy *e, World *w)                             /* $81:9157 */
{
    if (!(++e->timer & 3)) {
        if (!(e->timer & 0x0F)) ai_face_target(e, w);
        ai_turn(e, w, 8);
        ai_velocity(e);
    }
    obj_move(e, w, 0);                                            /* $80:F058 */
    anim_advance(&e->an);
    if (--e->f9a == 0 || ai_at_point(e, w)) { e->sub += 2; return; }
    if (ai_in_range(e, w, RANGE)) { e->fa1++; e->sub += 2; }
}

static void st_move(Enemy *e, World *w)
{
    uint8_t r;
    switch (e->sub) {
    case 0: {                                                     /* $81:90C4 */
        uint16_t d;
        anim_start(&e->an, WALK);
        ai_choose_target(e, w);
        d = (uint16_t)(target_obj(w, e)->x - e->x);
        if (d & 0x8000) d = (uint16_t)-d;
        walk_setup(e, w, d >= 0x40);
        break;
    }
    case 2: aim_at_point(e, w); break;
    case 4: curve(e, w); break;
    case 6:                                                       /* $81:9104 */
        if (e->fa1) { attack(e); break; }
        e->f9a = data8(0x83EEA9u + (ff2_random(w) & 3));
        e->sub = 8;
        break;
    default:                                                      /* $81:9121 */
        if (--e->f9a == 0) random_walk(e, w);
        else if (ai_in_range(e, w, RANGE)) attack(e);
        break;
    }
    if (--e->f9d) return;                                         /* $81:9071 */
    e->f9d = 0x1E;
    r = ff2_random(w);
    if ((uint8_t)(r & 0x1F) < e->aggression && e->f9e) e->f9e--;
    if ((uint8_t)(r >> 3) < e->aggression) {
        uint8_t f = target_obj(w, e)->flags;
        if (!(f & 0x80)) move_about(e);
        else if (f & 0x20) attack(e);
    }
}

/* ---- state 4: attack script ($81:91A8) ---- */

static uint8_t script_byte(const Enemy *e)
{
    return data8(((uint32_t)e->script_bank << 16) | e->script);
}

static void next_step(Enemy *e, World *w)                         /* $81:91EB */
{
    uint8_t b;
    if (!(target_obj(w, e)->flags & 0x20)) { move_about(e); return; }
    b = script_byte(e);
    if (b == 0xFF) { move_about(e); return; }
    e->sub = b;
    e->script++;
}

static uint16_t w9b(const Enemy *e) { return (uint16_t)(e->f9b | (e->f9c << 8)); }
static void set_w9b(Enemy *e, uint16_t v) { e->f9b = (uint8_t)v; e->f9c = (uint8_t)(v >> 8); }

static void stop(Enemy *e)                                        /* $81:932C */
{
    set_w9b(e, 0);
    e->f9a = 0;
    e->sub += 2;
}

static void rush(Enemy *e, World *w, int slowing)
{
    if (obj_move(e, w, 0) == 3 || w->phys->pushed) {
        if (slowing) e->sub = 2; else move_about(e);
        return;
    }
    eng_hit_check(e);
    anim_advance(&e->an);
    phase_sound(e);
}

static void st_attack(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: {                                                     /* $81:91CE */
        uint8_t id = data8(0x83EEADu + (ff2_random(w) & 0x0F));
        e->script = data16(0x83EEBDu + (uint8_t)(id << 1));
        e->script_bank = 0x83;
        next_step(e, w);
        return;
    }
    case 2:                                                       /* $81:920F */
        anim_start(&e->an, WALK);
        e->f9a = data8(0x83DB51u + (ff2_random(w) & 0x1F));        /* $81:8389 */
        e->mode = 3;
        e->sub = 4;
        return;
    case 4:                                                       /* $81:9227 */
        if (--e->f9a == 0) next_step(e, w);
        return;
    case 6:                                                       /* $81:922E */
        e->sub = 8;
        e->f9a = 0xC0;
        ai_side_point(e, w, 0);
        e->speed = 0x100;
        anim_start(&e->an, WALK);
        return;
    case 8: aim_at_point(e, w); return;
    case 10: curve(e, w); return;
    case 12:                                                      /* $81:924D */
        ai_face_target(e, w);
        anim_start(&e->an, 0x9D27);
        e->kind = 1;
        e->sub = 14;
        return;
    case 14:                                                      /* $81:9265 */
        eng_hit_check(e);
        if (anim_last_frame(&e->an)) { e->sub = 2; return; }
        anim_advance(&e->an);
        return;
    case 16:                                                      /* $81:9276: wind up */
        e->heading = charge_heading(e, w);
        e->facing = (uint8_t)(e->heading >> 7);                   /* $81:88E8 */
        e->speed = data16(0x83EED7u + (ff2_random(w) & 6));
        ai_velocity(e);
        anim_start(&e->an, 0x9D3E);
        e->sub = 18;
        return;
    case 18:                                                      /* $81:92A4 */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) return;
        e->sub = 20;
        e->mode = 2;
        e->kind = 0x0F;
        e->f82 = 0;
        eng_sound(3);
        return;
    case 20: {                                                    /* $81:92C7: charge */
        const PlayerObj *t = target_obj(w, e);
        int16_t d = (int16_t)(t->x - e->x);
        if (!(t->flags & 0x20)) { stop(e); return; }
        if (!(e->heading & 0x80) ? d < 0 : d >= 0) { stop(e); return; }   /* passed the target */
        if (!(e->heading & 0x10) && !((w->tick_a ^ w->tick_b) & 0x0F)) {
            uint8_t a = charge_heading(e, w);
            if ((a & 0x10) && !((a ^ e->heading) & 0x80)) { e->heading = a; ai_velocity(e); }
        }
        rush(e, w, 0);
        return;
    }
    default: {                                                    /* 22: $81:9339, slowing */
        if (!(++e->f9a & 3)) {
            uint16_t v = (uint16_t)(w9b(e) - 6), s;
            set_w9b(e, v);
            s = (uint16_t)(v + e->speed);
            if (s & 0x8000) { e->sub = 2; return; }
            e->speed = s;
            ai_velocity(e);
        }
        rush(e, w, 1);
        return;
    }
    }
}

/* $81:93C1: the dust overlay, every frame */
static void dust(Enemy *e, World *w)
{
    uint8_t b;
    uint16_t x;
    if (e->f4e & 0x80) return;
    if (e->f4e) {
        e->f4e = 0;
        e->ov_pal = w->overlay_pal;
        e->ov_prio = 0x32;
        e->ov_frame = 0;
        e->fa2 = w->tick_a;
        e->ov_table = 0xCA1E; e->ov_bank = 0x83;                  /* $82:E071 */
        obj_overlay_load(e);
    }
    if (e->f9e) { e->f34 &= (uint8_t)~0x02; return; }
    b = (uint8_t)(data8(((uint32_t)e->an.frame_bank << 16) | e->an.frame) & 0x3F);
    if (!b) { e->f34 &= (uint8_t)~0x02; return; }
    x = (uint16_t)((e->f9f | (e->fa0 << 8)) + b * 4);
    if (w->tick_a & 1) x += 2;
    {
        /* facing left FF2 subtracts the table's x from the facing byte it
         * has just tested (SBC with the carry set, A = +0E): 1 - v, so the
         * dust sits one pixel right of the mirror image */
        uint8_t v = data8(0x830000u + x);
        if (e->facing) v = (uint8_t)(e->facing - v);
        e->ox = (uint16_t)(e->x + sx8(v));
        e->oz = (uint16_t)(e->height + sx8(data8(0x830001u + x)));
        e->oy = e->y;
    }
    if (!((w->tick_a ^ e->fa2) & 3)) {
        if (++e->ov_frame >= 4) e->ov_frame = 0;
        obj_overlay_load(e);
    }
    e->f34 |= 0x02;
}

/* ---- descriptor entries ---- */

void charger_init(Enemy *e, World *w)
{
    e->f2c = eng_gfx_alloc(0xB800, 0x9D, e->base);                /* $81:8FD5: set $9D:B800 */
    e->f2d = 7;
    e->f9f = 0x00; e->fa0 = 0x80;                                 /* +9F word $8000 */
    e->box_table = 0x9D58;
    e->attack_table = 0x9D80;
    e->reactions = 0x83EE87u;
    e->dmg_table = 0x82ECD1u;
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    w->enemies_active++;
    e->f9d = 0x1E;
    e->f9e = 1;
    if (w->adc6 == 0x0F) { react_enter(e, w, 0x0A); return; }    /* $80:FAEA */
    move_about(e);
}

void charger_remove(Enemy *e, World *w)
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);                                         /* $81:8FC9 */
}

void charger_update(Enemy *e, World *w)
{
    if (obj_off_screen(e, w, 0xB0)) { e->flags |= 0x40; return; } /* $80:FB12 */
    if (!e->hitstop || !--e->hitstop) {
        switch (e->state) {
        case ST_REACT: react_update(e, w); break;
        case ST_MOVE: st_move(e, w); break;
        default: st_attack(e, w); break;
        }
    }
    dust(e, w);
}

void charger_landed(Enemy *e, uint8_t *hit_type, uint8_t *hit_index)
{
    e->hitstop = 6;
    if (e->f9e) return;
    *hit_type = 3;                                                /* $AD96: knocked down */
    *hit_index = 2;                                               /* $AD97 */
    e->f9e = 8;
}

void charger_reaction_done(Enemy *e, World *w, uint8_t which)
{
    if (which == 0) { move_about(e); return; }                   /* table $81:9493 */
    if (which == 2) {                                             /* $81:9497 */
        if (physics_probe_obj(w->phys, e) != 2) move_about(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
