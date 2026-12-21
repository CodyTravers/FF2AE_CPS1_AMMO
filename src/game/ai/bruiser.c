/*
 * Stage 3's boss, type $0C (descriptor $81:BD39). It waits in the barn's
 * doorway, whose doors swing ($80:A340 block copies), until the scroll
 * progress reaches $600, then breaks the wall ($81:FA48, wall $0A) and walks
 * in. It circles its target at $30 px, turning toward a point beside it, or
 * backs off along a random heading, and attacks from short scripts ($83:F3F2):
 * jabs, a charge, a grab and throw, a jump and a leap at the target that
 * shakes the screen when it lands. Hits, reactions, landing and the
 * knock-out are the shared boss handlers.
 *
 * States (+05): 0 shared reactions, 2 the entrance, 4 move about, 6 attack.
 * +7E / +7F the doors' timer and table index, +97 the attack script
 * (bank +99), +9A a counter, +9B a counter (state 4) or the frame mark of
 * the throw (state 6), +9C the charge's slowing.
 */
#include "bruiser.h"
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/breakable.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../engine/scenery.h"
#include "../engine/stage.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_ENTER 2
#define ST_MOVE 4
#define ST_ATTACK 6
#define WALK 0xB789            /* animation records, bank $83 */

static inline __attribute__((always_inline)) void hook(uint32_t pc) { ENG_TRACE(pc, 0); }
static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }
static uint16_t w9c(const Enemy *e) { return (uint16_t)(e->f9c | (e->f9d << 8)); }
static void set_w9c(Enemy *e, uint16_t v) { e->f9c = (uint8_t)v; e->f9d = (uint8_t)(v >> 8); }

/* one's complement of the x speed, as FF2 turns it (0 - v with the carry clear) */
static void flip_vx(Enemy *e)
{
    uint32_t v = (uint32_t)0 - (((uint32_t)e->vx << 16) | e->vxfrac) - 1;
    e->vxfrac = (uint16_t)v; e->vx = (uint16_t)(v >> 16);
}

void bruiser_init(Enemy *e, World *w)                             /* +00 $81:BD69 */
{
    e->f2c = eng_gfx_alloc(0xFC00, 0xA3, e->base);
    e->f2d = 0x12;
    e->f8e = 1;
    w->boss = e->base;                                            /* $D73D */
    e->box_table = 0xB904;
    e->attack_table = 0xB950;
    e->reactions = 0x83F34Cu;
    e->dmg_table = 0x82F451u;                                     /* (the same whether a player is active or not) */
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    ai_boss_health3(e, w);
    w->enemies_active++;
    e->state = ST_ENTER;
    e->sub = 0;
}

void bruiser_remove(Enemy *e, World *w)                           /* +04 $81:BD5D */
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);
}

/* $81:C07E, $81:C06E: counters from the random tables */
static void walk_count(Enemy *e, World *w) { e->f9b = data8(0x83F3C2u + (ff2_random(w) & 0x1F)); }
static void circle_count(Enemy *e, World *w) { e->f9a = data8(0x83F3A2u + (ff2_random(w) & 0x1F)); }

static void to_attack(Enemy *e, uint8_t sub) { e->state = ST_ATTACK; e->sub = sub; }   /* $81:C0D6 0, $81:C0DF 2 */

/* $81:BEB2: choose a target and walk; sometimes straight to an attack */
static void move_about(Enemy *e, World *w)
{
    ai_choose_target(e, w);                                       /* $81:8502 */
    walk_count(e, w);
    anim_start(&e->an, WALK);
    e->mode = 3;
    if (e->f0a && (uint8_t)(ff2_random(w) & 0x3F) < e->aggression) { to_attack(e, 2); return; }
    e->state = ST_MOVE;
    e->sub = 0;
}

/* $81:C08E: the point $30 px beside the target, on this side */
static void side_point(Enemy *e, World *w)
{
    const PlayerObj *t = target_obj(w, e);
    e->py = t->y;
    w->scratch_2023 = t->y;
    e->px = t->x >= e->x ? (uint16_t)(t->x - 0x30) : (uint16_t)(t->x + 0x30);
    w->scratch_201f = (uint8_t)e->px; w->scratch_2020 = (uint8_t)(e->px >> 8);
}

/* ---- state 2: the entrance ($81:BDF1) ---- */

static void st_enter(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:BDFC */
        e->timer = 0;
        e->delay = 0;
        e->sub = 2;
        /* fall through */
    case 2:                                                       /* $81:BE06: the doors */
        if (e->timer == 0) {
            uint8_t x = e->delay;
            BgCopy c;
            if (x >= 0x14) { x = 0; e->delay = 0; }
            e->delay += 2;
            e->timer = data8(0x83F36Fu + x);
            if (data8(0x83F36Eu + x)) { c.src_x = 0; c.src_y = 0; }
            else { c.src_x = 0x06B0; c.src_y = 0x0338; }
            c.dst_x = 0x06B0; c.dst_y = 0x0338;
            c.width = 4; c.rows = 3;
            c.keep = 0; c.layer = 0;
            hook(0x80A340);
            eng_bg_copy(&c);
        }
        e->timer--;
        if (w->lv.progress < 0x600) return;
        obj_break_wall(w, 0x0A);                                  /* $81:FA48 */
        e->vxfrac = 0; e->vx = 0xFFFF;
        e->vyfrac = 0; e->vy = 1;
        anim_start(&e->an, 0xB7AF);
        e->facing = 1;
        e->sub += 2;
        return;
    default:                                                      /* $81:BE8D: out through the wall */
        obj_move(e, w, 0);
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) move_about(e, w);
        return;
    }
}

/* ---- state 4: move about ($81:BEA6) ---- */

/* $81:BF43: an attack, or circle toward the point beside the target */
static void attack_or_circle(Enemy *e, World *w)
{
    if (!(ff2_random(w) & 0x0A)) { to_attack(e, 2); return; }
    circle_count(e, w);
    ai_face_target(e, w);
    e->speed = 0x160;
    side_point(e, w);
    e->heading = ai_heading_to(e, e->px, e->py);                  /* $81:884B */
    ai_velocity(e);                                               /* $81:88F3 */
    e->sub = 2;
}

/* $81:BFE7: back off along a random heading, away from the target */
static void back_off(Enemy *e, World *w)
{
    uint8_t h;
    anim_start(&e->an, WALK);
    h = data8(0x83F382u + (ff2_random(w) & 0x0F));
    if (target_obj(w, e)->x >= e->x) h ^= 0x80;
    e->heading = h;
    e->f9a = data8(0x83F392u + (ff2_random(w) & 0x0F));
    e->speed = 0x180;
    ai_velocity(e);
    e->mode = 3;
    e->state = ST_MOVE;
    e->sub = 4;
}

static int near_target(Enemy *e, World *w)                        /* $81:BEFE */
{
    const PlayerObj *t = target_obj(w, e);
    return (t->flags & 0x20) && (uint16_t)((uint16_t)(t->x - e->x) + 0x48) < 0x90 &&
           (uint16_t)((uint16_t)(t->y - e->y) + 0x18) < 0x30;
}

static void st_move(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:BEE1: stand */
        if (--e->f9b == 0) {                                      /* $81:BF36 */
            if ((uint8_t)(ff2_random(w) & 0x1F) >= e->aggression) { move_about(e, w); return; }
            attack_or_circle(e, w);
            return;
        }
        if (!(w->tick_a & 1)) {
            if (ai_in_range(e, w, 0x28)) { to_attack(e, 0); return; }
        } else if (near_target(e, w)) {
            attack_or_circle(e, w);
            return;
        }
        if (!(w->tick_a & 3)) ai_face_target(e, w);
        return;
    case 2:                                                       /* $81:BF70: circle */
        if (--e->f9a == 0) { move_about(e, w); return; }
        if (!(w->tick_a & 1)) {
            if (!(w->tick_a & 2)) ai_face_target(e, w);
            else { side_point(e, w); ai_turn_to(e, e->px, e->py, 8); ai_velocity(e); }
        }
        anim_advance(&e->an);
        obj_move(e, w, 0);
        if (!(w->tick_a & 1) && ai_in_range(e, w, 0x28)) { to_attack(e, 0); return; }
        if ((target_obj(w, e)->flags & 0x20) && (uint16_t)((uint16_t)(e->x - e->px) + 8) < 0x10 &&
            (uint16_t)((uint16_t)(e->y - e->py) + 8) < 0x10) to_attack(e, 0);
        return;
    default:                                                      /* 4: $81:C038, backing off */
        if (--e->f9a == 0) { move_about(e, w); return; }
        if (!(w->tick_a & 4)) ai_face_target(e, w);
        obj_move(e, w, 0);
        if ((uint16_t)((uint16_t)(e->x - w->cam_x) + 0x10) >= 0x121) { move_about(e, w); return; }
        anim_advance(&e->an);
        return;
    }
}

/* ---- state 6: attack scripts ($81:C0E7) ---- */

static void script_start(Enemy *e, uint8_t x)                     /* $81:C114 */
{
    e->script = data16(0x83F3F2u + x);
    e->script_bank = 0x83;
    e->f9a = 1;
    e->sub = 4;
}

/* $81:C158: back to the script's next step after a short wait */
static void script_wait(Enemy *e, World *w)
{
    anim_start(&e->an, WALK);
    e->mode = 3;
    e->f9a = data8(0x83DB51u + (ff2_random(w) & 0x1F));          /* $81:8389 */
    e->sub = 4;
}

static void jab(Enemy *e, uint16_t anim, uint8_t kind)            /* $81:C17E, $81:C19D */
{
    anim_start(&e->an, anim);
    e->kind = kind;
    e->mode = 3;
    e->sub = 0x0E;
}

/* $82:BF05: the target can be grabbed (engageable, not invulnerable, +65 >= 3,
 * below 4 px) */
static int can_grab(World *w, const Enemy *e)
{
    const PlayerObj *p = target_obj(w, e);
    return (p->flags & 0x20) && !p->invuln && p->mode >= 3 && (uint8_t)p->height < 4;
}

static void st_charge(Enemy *e, World *w)                         /* 16: $81:C1C1 */
{
    switch (e->step) {
    case 0:                                                       /* $81:C1CD */
        anim_start(&e->an, 0xB884);
        e->speed = 0x280;
        e->heading = data8(0x83F417u + e->facing);
        ai_velocity(e);
        e->kind = 2;
        e->mode = 2;
        e->step += 2;
        return;
    case 2:                                                       /* $81:C1FA */
        eng_hit_check(e);
        anim_advance(&e->an);
        if (!(anim_record_flags(&e->an) & 0xF0)) { obj_move(e, w, 0); return; }
        set_w9c(e, 0);
        e->f9a = 0;
        e->step += 2;
        return;
    default: {                                                    /* 4: $81:C223, slowing */
        eng_hit_check(e);
        if (!(++e->f9a & 3)) {
            uint16_t v = (uint16_t)(w9c(e) - 6), s;               /* SBC #5 with the carry clear */
            set_w9c(e, v);
            s = (uint16_t)(v + e->speed);
            if (s & 0x8000) { script_wait(e, w); return; }
            e->speed = s;
            ai_velocity(e);
        }
        obj_move(e, w, 0);
        return;
    }
    }
}

static void st_throw(Enemy *e, World *w)                          /* 18: $81:C252 */
{
    PlayerObj *p;
    switch (e->step) {
    case 0:                                                       /* $81:C25D */
        if (!can_grab(w, e)) { move_about(e, w); return; }
        e->held_by = e->target;
        p = player_obj(w, e->held_by);
        player_held(p, w, 0x90, e->base);                                  /* $82:A61A, $82:A63D */
        p->xfrac = 0x1E;
        p->yfrac = 0xFFFF;
        p->hfrac = 0;
        p->facing = (uint8_t)(e->facing ^ 1);                     /* $80:F53C */
        e->mode = 2;
        anim_start(&e->an, 0xB871);
        e->f9b = 0;
        e->step += 2;
        return;
    case 2: {                                                     /* $81:C2A3 */
        uint8_t f;
        HitInfo h;
        anim_advance(&e->an);
        f = (uint8_t)(anim_record_flags(&e->an) & 0xF0);
        if (f == e->f9b) return;
        e->f9b = f;
        p = player_obj(w, e->held_by);
        p->xfrac = data16(0x83F419u + (uint8_t)(f >> 2));
        p->hfrac = data16(0x83F41Bu + (uint8_t)(f >> 2));
        if (f != 0x20) return;
        hook(0x80F660);
        obj_place_held(w, e->x, e->y, e->height, e->facing, p->xfrac, p->hfrac, &p->x, &p->y, &p->height);
        e->held_by = 0;
        hit_clear(&h);                                            /* $82:9C13: damage index 7 */
        h.index = 7;
        h.mode = 0;
        p->hit_by = e->base;
        obj_stats(w, e->base, &h.att_table, &h.att_level);
        health_take(&p->health, hit_damage(p->defence, &h));
        player_knock(p, 5);                                       /* $82:A78E */
        if (p->facing) { p->vxfrac = 0x4000; p->vx = 0xFFFC; }
        else { p->vxfrac = 0xC000; p->vx = 3; }
        p->vyfrac = p->vy = 0;
        p->vzfrac = 0; p->vz = 3;
        e->step += 2;
        return;
    }
    default:                                                      /* 4: $81:C32F */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) script_wait(e, w);
        return;
    }
}

/* the landing of the jump and the leap: a sound and the screen shakes */
static void landed(Enemy *e, World *w)
{
    obj_land(e, w);
    e->step += 2;
    eng_sound(0x10);
    stage_shake_start(w);                                         /* $80:9199 */
    obj_overlay_off(e);                                           /* $81:835F */
}

static void st_jump(Enemy *e, World *w)                           /* 20: $81:C33F */
{
    switch (e->step) {
    case 0:                                                       /* $81:C34C */
        anim_start(&e->an, 0xB833);
        e->kind = 0x35;
        e->vxfrac = 0; e->vx = 2;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0x1000; e->vz = 5;
        if (e->facing) flip_vx(e);
        e->step += 2;
        return;
    case 2:                                                       /* $81:C38E */
        anim_advance(&e->an);
        if (!(anim_record_flags(&e->an) & 0xF0)) return;
        e->mode = 2;
        e->step += 2;
        obj_overlay_stars(e, w);                                  /* $81:8325 */
        return;
    case 4:                                                       /* $81:C3AA */
        anim_advance(&e->an);
        eng_hit_check(e);
        if (obj_fall(e, w, 0) == 2) { obj_overlay_follow(e); return; }   /* $81:834A */
        e->vxfrac = e->vx = e->vyfrac = e->vy = e->vzfrac = e->vz = 0;
        obj_land(e, w);
        e->step += 2;
        eng_sound(0x10);
        stage_shake_start(w);
        obj_overlay_off(e);
        return;
    default:                                                      /* 6: $81:C3EB */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) script_wait(e, w);
        return;
    }
}

/* a speed of d x 4 / 256 px a frame in the bytes from `lo` (+1C or +20) on,
 * sign-extended into the next */
static void leap_speed(uint16_t *frac, uint16_t *whole, uint16_t d)
{
    uint16_t a = (uint16_t)(d << 2);
    *frac = (uint16_t)((*frac & 0xFF) | (a << 8));
    *whole = (uint16_t)((a >> 8) | ((a & 0x8000) ? 0xFF00 : 0));
}

static void st_leap(Enemy *e, World *w)                           /* 22: $81:C3FB */
{
    switch (e->step) {
    case 0: {                                                     /* $81:C408 */
        const PlayerObj *t;
        uint16_t dx, dy;
        ai_face_target(e, w);
        t = target_obj(w, e);
        dx = (uint16_t)(t->x - e->x);
        w->scratch_201f = (uint8_t)dx; w->scratch_2020 = (uint8_t)(dx >> 8);
        if ((uint16_t)(dx + 0x100) >= 0x200) { move_about(e, w); return; }
        leap_speed(&e->vxfrac, &e->vx, dx);
        dy = (uint16_t)(t->y - e->y);
        w->scratch_201f = (uint8_t)dy; w->scratch_2020 = (uint8_t)(dy >> 8);
        if ((uint16_t)(dy + 0x100) >= 0x200) { move_about(e, w); return; }
        leap_speed(&e->vyfrac, &e->vy, dy);
        e->vzfrac = 0xE000; e->vz = 7;
        anim_start(&e->an, 0xB852);
        e->f9a = data8(0x83F425u + (ff2_random(w) & 0x0F));
        e->kind = 0x35;
        e->step += 2;
        return;
    }
    case 2:                                                       /* $81:C481: crouch */
        if (--e->f9a) return;
        e->mode = 2;
        e->step += 2;
        obj_overlay_stars(e, w);
        return;
    case 4:                                                       /* $81:C494 */
        eng_hit_check(e);
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) { obj_overlay_follow(e); return; }
        e->mode = 3;
        landed(e, w);
        return;
    default:                                                      /* 6: $81:C4CB */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) move_about(e, w);
        return;
    }
}

static void st_attack(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: script_start(e, (uint8_t)(data8(0x83F3E2u + (ff2_random(w) & 0x0F)) << 1)); return;   /* $81:C105 */
    case 2: script_start(e, 0x0E); return;                        /* $81:C12B: the leap */
    case 4: {                                                     /* $81:C131 */
        uint8_t b;
        if (--e->f9a) return;
        if (!(target_obj(w, e)->flags & 0x20)) { back_off(e, w); return; }
        b = data8(((uint32_t)e->script_bank << 16) | e->script);
        if (b == 0xFF) { back_off(e, w); return; }
        e->sub = b;
        e->step = 0;
        e->script++;
        ai_face_target(e, w);
        return;
    }
    case 6: jab(e, 0xB79C, 1); return;
    case 8: jab(e, 0xB7AF, 1); return;
    case 10: jab(e, 0xB7C2, 2); return;
    case 12: jab(e, 0xB7D1, 2); return;
    case 14:                                                      /* $81:C1B0 */
        eng_hit_check(e);
        if (anim_record_flags(&e->an) & 0x80) { script_wait(e, w); return; }
        anim_advance(&e->an);
        return;
    case 16: st_charge(e, w); return;
    case 18: st_throw(e, w); return;
    case 20: st_jump(e, w); return;
    default: st_leap(e, w); return;
    }
}

void bruiser_update(Enemy *e, World *w)                           /* +02 $81:BDD8 */
{
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;
    case ST_ENTER: st_enter(e, w); return;
    case ST_MOVE: st_move(e, w); return;
    default: st_attack(e, w); return;
    }
}

void bruiser_reaction_done(Enemy *e, World *w, uint8_t which)     /* +0C $81:C4DB */
{
    if (which == 0) { move_about(e, w); return; }
    if (which == 2) {                                             /* $81:C4E6 */
        if (physics_probe_obj(w->phys, e) != 2) move_about(e, w);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
