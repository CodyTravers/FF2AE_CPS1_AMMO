/*
 * Stage 4's boss, type $0D (descriptor $81:C4F8). It waits until the scroll
 * progress reaches $800, then breaks out of the wall (wall 6) and drops onto
 * the train roof. Between attacks it walks to a position beside its target
 * ($81:8604, the thug family's positions) or stands; it attacks when a
 * player is within $50 px, when it is pushed, or on a roll against +7D.
 * Attacks come from short scripts ($82:F94B, picked by $82:F92B): each step
 * walks to the script's position beside the target and then runs 6 a wait,
 * 8 a blow, 10 a charge (5 px a frame along a heading, slowing by 1/4 px
 * every 4 frames) or 12 a grab with blows (the held player hit while the
 * grip lasts, a hit spark at its head, then knocked down and dropped).
 * Hits, reactions, landing and the knock-out are the shared boss handlers.
 *
 * States (+05): 0 shared reactions, 2 the entrance, 4 move about, 6 attack.
 * +7E a counter, +7F the grip's pose timer, +82 the target before a range
 * check, +97 the attack script (bank +99), +9A / +9B the charge's slowing.
 */
#include "roofboss.h"
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/breakable.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_ENTER 2
#define ST_MOVE 4
#define ST_ATTACK 6
#define WALK 0xBAB7            /* animation records, bank $83 */
#define STAND 0xBAB0
#define GRIP 0xBAF0

static inline __attribute__((always_inline)) void hook(uint32_t pc) { ENG_TRACE(pc, 0); }
static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }
static uint16_t w82(const Enemy *e) { return (uint16_t)(e->f82 | (e->f83 << 8)); }
static uint16_t w9b(const Enemy *e) { return (uint16_t)(e->f9b | (e->f9c << 8)); }
static void set_w9b(Enemy *e, uint16_t v) { e->f9b = (uint8_t)v; e->f9c = (uint8_t)(v >> 8); }
static uint8_t script_byte(const Enemy *e) { return data8(((uint32_t)e->script_bank << 16) | e->script); }

void roofboss_init(Enemy *e, World *w)                            /* +00 $81:C528 */
{
    e->f2c = eng_gfx_alloc(0x9800, 0xA5, e->base);
    e->f2d = 0x19;
    e->box_table = 0xBBBD;
    e->attack_table = 0xBC01;
    e->reactions = 0x82F909u;
    w->boss = e->base;                                            /* $D73D */
    e->dmg_table = 0x82F5D1u;                                     /* (the same whether a player is active or not) */
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    ai_boss_health3(e, w);
    w->enemies_active++;
    ai_choose_target(e, w);                                       /* $81:8502 */
    e->state = ST_ENTER;
    e->sub = 0;
}

void roofboss_remove(Enemy *e, World *w)                          /* +04 $81:C51C */
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);
}

static void move_about(Enemy *e) { e->state = ST_MOVE; e->sub = 0; }   /* $81:C66B */
static void to_attack(Enemy *e) { e->state = ST_ATTACK; e->sub = 0; } /* $81:C78F */
static void to_wait(Enemy *e) { e->sub = 6; e->step = 0; }            /* $81:C867 */

/* 2 px a frame across, 1 down the depth, toward the walk-to point */
static void walk_speed(Enemy *e)
{
    e->vxfrac = 0; e->vx = 2;
    e->vyfrac = 0; e->vy = 1;
    ai_aim(e);                                                    /* $81:8725 */
}

/* $81:8719: the script's position on the other side; 0 if taken */
static int script_position_other(Enemy *e, World *w)
{
    uint8_t p = (uint8_t)(data8(0x83DBADu + e->pos) ^ 1);
    if (player_at(w, e->target)->occ[p]) return 0;
    ai_set_position(e, w, p);
    return 1;
}

/* in range of a player (+82 keeps the target before the check, which can
 * change it: then a new position) */
static int in_range_repick(Enemy *e, World *w, uint16_t range)
{
    e->f82 = (uint8_t)e->target; e->f83 = (uint8_t)(e->target >> 8);
    if (!ai_in_range(e, w, range)) return 0;
    if (w82(e) != e->target) ai_pick_position(e, w);
    return 1;
}

/* ---- state 2: the entrance ($81:C5BA) ---- */

static void st_enter(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:
        e->sub = 2;
        /* fall through */
    case 2:                                                       /* $81:C5CF */
        if (w->lv.progress < 0x800) return;
        obj_break_wall(w, 6);                                     /* $81:FA48 */
        e->facing = 1;
        anim_start(&e->an, 0xBBAB);
        e->x = 0x8C8; e->y = 0x1A0; e->height = 0x40;
        e->vxfrac = 0; e->vx = 0xFFFD;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0x4000; e->vz = 2;
        e->sub = 4;
        return;
    case 4:                                                       /* $81:C61D */
        obj_fall(e, w, 0xFFFF);                                   /* $80:F4CA */
        if (!(e->height & 0x8000)) return;
        obj_land(e, w);                                           /* $80:F4F1 */
        anim_advance(&e->an);
        e->timer = 6;
        e->sub = 6;
        return;
    case 6:                                                       /* $81:C63F */
        if (--e->timer) return;
        anim_advance(&e->an);
        e->timer = 6;
        e->sub = 8;
        return;
    default:                                                      /* 8: $81:C654 */
        if (--e->timer == 0) move_about(e);
        return;
    }
}

/* ---- state 4: move about ($81:C65E) ---- */

static void st_move(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:C674 */
        ai_choose_target(e, w);
        ai_face_target(e, w);
        ai_pick_position(e, w);
        walk_speed(e);
        e->mode = 3;
        anim_start(&e->an, WALK);
        e->timer = 0x3C;
        e->sub = 2;
        return;
    case 2:                                                       /* $81:C6AE */
        anim_advance(&e->an);
        if (ai_move_to_point(e, w) == 3) { e->sub = 4; return; }
        if (in_range_repick(e, w, 0x50)) { to_attack(e); return; }
        if (w->phys->pushed == 1) { to_attack(e); return; }
        if (--e->timer == 0) e->sub = 4;
        return;
    case 4:                                                       /* $81:C6EF */
        ai_face_target(e, w);
        if ((uint8_t)(ff2_random(w) & 0x1F) <= e->aggression) { to_attack(e); return; }
        if (ai_target_moved(e, w)) { e->sub = 0; return; }
        if (!ai_repick_position(e, w)) {
            anim_start(&e->an, STAND);
            e->timer = 0x1E;
            e->sub = 6;
            return;
        }
        anim_start(&e->an, WALK);
        walk_speed(e);
        e->timer = 0x3C;
        e->sub = 2;
        return;
    default:                                                      /* 6: $81:C754 */
        if (in_range_repick(e, w, 0x50)) { to_attack(e); return; }
        if (--e->timer == 0) e->sub = 4;
        return;
    }
}

/* ---- state 6: attack scripts ($81:C77C) ---- */

static void step_start(Enemy *e, World *w)                        /* $81:C838 */
{
    ai_face_target(e, w);
    e->sub = script_byte(e);
    e->step = 0;
    e->script++;
}

static void st_blow(Enemy *e, World *w)                           /* 8: $81:C8BD */
{
    if (e->step == 0) {
        if (!(target_obj(w, e)->flags & 0x20)) { to_wait(e); return; }
        anim_start(&e->an, 0xBACA);
        eng_sound(3);
        e->kind = 0x36;
        e->mode = 3;
        e->step = 2;
        return;
    }
    eng_hit_check(e);                                             /* $81:C8F0 */
    if (anim_record_flags(&e->an) & 0x80) { to_wait(e); return; }
    anim_advance(&e->an);
}

static void st_charge(Enemy *e, World *w)                         /* 10: $81:C904 */
{
    switch (e->step) {
    case 0:                                                       /* $81:C912 */
        anim_start(&e->an, 0xBADD);
        e->speed = 0x500;
        e->heading = data8(0x82F97Fu + (target_obj(w, e)->x >= e->x ? 0 : 1));
        ai_velocity(e);                                           /* $81:88F3 */
        e->kind = 2;
        e->mode = 0;
        e->timer = 0x0C;
        e->step = 2;
        return;
    case 2:                                                       /* $81:C94E */
        eng_hit_check(e);
        anim_advance(&e->an);
        if (--e->timer) { obj_move(e, w, 0); return; }
        set_w9b(e, 0);
        e->f9a = 0;
        e->step = 4;
        return;
    case 4:                                                       /* $81:C973: slowing */
        eng_hit_check(e);
        if (!(++e->f9a & 3)) {
            uint16_t v = (uint16_t)(w9b(e) - 0x40), s;
            set_w9b(e, v);
            s = (uint16_t)(v + e->speed);
            if (s & 0x8000) { e->timer = 0x10; e->step = 6; return; }
            e->speed = s;
            ai_velocity(e);
        }
        obj_move(e, w, 0);
        return;
    default:                                                      /* 6: $81:C9AB */
        anim_advance(&e->an);
        if (--e->timer == 0) move_about(e);
        return;
    }
}

/* $82:BF05: the target can be grabbed (engageable, not invulnerable, +65 >= 3,
 * below 4 px) */
static int can_grab(World *w, const Enemy *e)
{
    const PlayerObj *p = target_obj(w, e);
    return (p->flags & 0x20) && !p->invuln && p->mode >= 3 && (uint8_t)p->height < 4;
}

static void st_grip(Enemy *e, World *w)                           /* 12: $81:C9B9 */
{
    PlayerObj *p;
    switch (e->step) {
    case 0:                                                       /* $81:C9C6 */
        if (!can_grab(w, e)) { to_wait(e); return; }
        e->held_by = e->target;
        p = player_obj(w, e->held_by);
        player_grabbed(p, w, e->base);                            /* $82:A61A, $82:A646 */
        p->xfrac = 0x14;
        p->yfrac = 0xFFFF;
        p->hfrac = 4;
        p->facing = (uint8_t)(e->facing ^ 1);                     /* $80:F53C */
        e->mode = 2;
        anim_start(&e->an, GRIP);
        e->timer = 4;
        e->delay = 4;
        e->step = 2;
        return;
    case 2:                                                       /* $81:CA15 */
        p = player_obj(w, e->held_by);
        anim_advance(&e->an);
        if ((anim_record_flags(&e->an) & 0xF0) == 0xF0) {         /* a blow to the held player */
            HitInfo h;
            uint16_t x = (uint16_t)(e->x + (e->facing ? 0xFFE8 : 0x18));
            hit_clear(&h);                                        /* $82:9C13: damage index 2 */
            h.index = 2;
            h.mode = 0;
            p->hit_by = e->base;
            obj_stats(w, e->base, &h.att_table, &h.att_level);
            health_take(&p->health, hit_damage(p->defence, &h));
            player_anim(p, 0x90);                                 /* $82:A63D */
            w->scratch_201f = (uint8_t)x; w->scratch_2020 = (uint8_t)(x >> 8);
            if (w->phys) w->phys->push_x = (uint16_t)(e->y + 2);  /* $2021 */
            w->scratch_2023 = (uint16_t)(e->height + 0x40);
            w->scratch_2027 = 0x11;
            obj_spawn_spark(w, 0, x, (uint16_t)(e->y + 2), (uint16_t)(e->height + 0x40));   /* $80:F35F */
            eng_sound(1);
            e->step = 4;
            e->delay = 0;
        }
        if (e->delay && --e->delay == 0) player_anim(p, 0x66);    /* $82:A646 */
        return;
    default:                                                      /* 4: $81:CAA3 */
        p = player_obj(w, e->held_by);
        if (p->health && --e->timer) {
            anim_start(&e->an, GRIP);
            e->delay = 4;
            e->step = 2;
            return;
        }
        player_knock(p, 2);                                       /* $82:A78E */
        hook(0x80F660);
        obj_place_held(w, e->x, e->y, e->height, e->facing, p->xfrac, p->hfrac, &p->x, &p->y, &p->height);
        e->held_by = 0;
        to_wait(e);
        return;
    }
}

static void st_attack(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: {                                                     /* $81:C798 */
        uint8_t x = (uint8_t)(data8(0x82F92Bu + (ff2_random(w) & 0x1F)) << 1);
        e->script_bank = 0x82;
        e->script = data16(0x82F94Bu + x);
        e->sub = 2;
        return;
    }
    case 2:                                                       /* $81:C7BA: to the step's position */
        if (script_byte(e) == 0xFF) { move_about(e); return; }
        ai_face_target(e, w);
        if (!ai_script_position(e, w) && !script_position_other(e, w)) { move_about(e); return; }
        walk_speed(e);
        anim_start(&e->an, WALK);
        e->mode = 3;
        e->timer = 0x3C;
        e->sub = 4;
        return;
    case 4: {                                                     /* $81:C802 */
        uint8_t b = script_byte(e);
        if (ai_in_range(e, w, b == 0x0C ? 0x30 : 0x50)) { step_start(e, w); return; }
        anim_advance(&e->an);
        if (ai_move_to_point(e, w) == 3) {
            if (!ai_point_valid(e, w)) { move_about(e); return; }
            step_start(e, w);
            return;
        }
        if (--e->timer == 0) move_about(e);
        return;
    }
    case 6:                                                       /* $81:C85E: a wait */
        if (e->step == 0) {
            ai_face_target(e, w);
            anim_start(&e->an, STAND);
            e->timer = data8(0x82F95Fu + (ff2_random(w) & 0x1F));
            e->step = 2;
            return;
        }
        if (--e->timer) return;
        if (!(target_obj(w, e)->flags & 0x20)) { move_about(e); return; }
        if (ai_point_valid(e, w) || ai_in_range(e, w, 0x50)) { e->sub = 2; return; }
        move_about(e);
        return;
    case 8: st_blow(e, w); return;
    case 10: st_charge(e, w); return;
    default: st_grip(e, w); return;
    }
}

void roofboss_update(Enemy *e, World *w)                          /* +02 $81:C599 */
{
    if (e->hitstop && --e->hitstop) return;
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;                    /* $80:F79A */
    case ST_ENTER: st_enter(e, w); return;
    case ST_MOVE: st_move(e, w); return;
    default: st_attack(e, w); return;
    }
}

void roofboss_reaction_done(Enemy *e, World *w, uint8_t which)    /* +0C $81:CAE3 */
{
    if (which == 0) { move_about(e); return; }
    if (which == 2) {                                             /* $81:CAEE */
        if (physics_probe_obj(w->phys, e) != 2) move_about(e);   /* $80:F03C */
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
