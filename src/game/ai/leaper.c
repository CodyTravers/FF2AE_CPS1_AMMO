/*
 * Stage 1's type $07 enemy (descriptor $81:A790): a leaper. It follows an
 * attack script ($83:F1F1) of whole states: it curves toward a point beside
 * its target by heading (like the charger), then strikes when a player is in
 * range or hops back when none is; other steps leap at the target (a jump
 * kick, a leap across to the target's other side, a long dive). Its frame has
 * no hitstop check. Hits, reactions and the thrown / knocked-out handlers are
 * the thug's.
 *
 * States (+05): 0 shared reactions, 2 attack script, 4 hop back, 6 / 8 / 10
 * walk and strike, 12 walk and jump kick, 14 walk, wait and leap across,
 * 16 dive at the target.
 */
#include "leaper.h"
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_SCRIPT 2
#define ST_HOP 4
#define ST_STRIKE_A 6
#define ST_STRIKE_B 8
#define ST_STRIKE_C 10
#define ST_KICK 12
#define ST_ACROSS 14
#define ST_DIVE 16
#define RANGE 0x2A

/* $81:ACC6: animation `which` from the variant's table */
static void set_anim(Enemy *e, uint16_t which)
{
    anim_start(&e->an, data16(0x83F21Bu + (uint16_t)(e->variant * 2 + which)));
}

static void go(Enemy *e, uint8_t state) { e->state = state; e->sub = 0; }
static void script_next(Enemy *e) { go(e, ST_SCRIPT); }              /* $81:A869 */
static void hop_back(Enemy *e) { go(e, ST_HOP); }                    /* $81:A8EE */

/* $81:A872: the script's pause, then its next step */
static void script_pause(Enemy *e)
{
    e->state = ST_SCRIPT;
    e->sub = 4;
    e->step = 0;
}

static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }

/* $81:8389 */
static uint8_t random_wait(World *w) { return data8(0x83DB51u + (ff2_random(w) & 0x1F)); }

static uint16_t w82(const Enemy *e) { return (uint16_t)(e->f82 | (e->f83 << 8)); }
static void set_w82(Enemy *e, uint16_t v) { e->f82 = (uint8_t)v; e->f83 = (uint8_t)(v >> 8); }

/* 16-bit stores at +1C / +20 and an 8-bit sign at +1E / +22: speed in 1/256 px,
 * the low byte of the fraction (+1B / +1F) left as it was */
static void set_vx(Enemy *e, uint16_t v, int neg)
{
    e->vxfrac = (uint16_t)((e->vxfrac & 0x00FF) | (uint16_t)(v << 8));
    e->vx = (uint16_t)((v >> 8) | (neg ? 0xFF00 : 0));
}

static void set_vy(Enemy *e, uint16_t v, int neg)
{
    e->vyfrac = (uint16_t)((e->vyfrac & 0x00FF) | (uint16_t)(v << 8));
    e->vy = (uint16_t)((v >> 8) | (neg ? 0xFF00 : 0));
}

/* ---- the shared walk ($81:A66A) ---- */

static void walk_done(Enemy *e)                                   /* $81:A71D */
{
    e->sub += 2;
    e->step = 0;
}

void heading_walk(Enemy *e, World *w)
{
    uint16_t px, py;
    switch (e->step) {
    case 0:                                                       /* $81:A677 */
        anim_start(&e->an, reaction_anim(e, 2));
        ai_face_target(e, w);
        ai_point(e, w, &px, &py);
        e->heading = ai_heading_to(e, px, py);
        ai_velocity(e);
        set_w82(e, 0xB4);
        e->timer = 0;
        e->mode = 3;
        e->step += 2;
        return;
    case 2:                                                       /* $81:A6A8 */
        set_w82(e, (uint16_t)(w82(e) - 1));
        if (!w82(e)) { walk_done(e); return; }
        if ((++e->timer & 3) == 3) {
            if (ai_in_range(e, w, RANGE)) { walk_done(e); return; }
            if (++e->timer == 0x10 && !(ff2_random(w) & 1)) {
                e->timer = random_wait(w);                        /* stand a while */
                e->step += 2;
                return;
            }
            ai_face_target(e, w);
            ai_turn(e, w, 8);
            ai_velocity(e);
        }
        anim_advance(&e->an);                                     /* $81:A6FA */
        obj_move(e, w, 0);
        if (w->phys->pushed == 1) e->pos ^= 2;                    /* the other side point */
        if (ai_at_point(e, w)) walk_done(e);
        return;
    default:                                                      /* $81:A726 */
        if (--e->timer == 0) e->step -= 2;
        return;
    }
}

static void walk_setup(Enemy *e, World *w)                        /* $81:A9A6 */
{
    ai_side_point(e, w, 0);
    e->speed = 0x180;
    e->sub += 2;
    e->step = 0;
}

/* ---- state 2: attack script ($81:A85C) ---- */

static void st_script(Enemy *e, World *w)
{
    uint8_t b;
    switch (e->sub) {
    case 0:                                                       /* $81:A87F */
        ai_choose_target(e, w);
        b = (uint8_t)(ff2_random(w) & 0x0E);
        e->script_bank = 0x83;
        e->script = data16(0x83F1F1u + b);
        e->sub += 2;
        return;
    case 2:                                                       /* $81:A89F: the next state */
        b = data8(((uint32_t)e->script_bank << 16) | e->script);
        go(e, b == 0xFF ? ST_HOP : b);
        e->script++;
        return;
    case 4:                                                       /* $81:A8B2 */
        set_anim(e, 0);
        e->timer = (uint8_t)(random_wait(w) << 2);
        e->mode = 3;
        if (ai_in_range(e, w, RANGE)) { script_next(e); return; }
        e->sub += 2;
        return;
    default:                                                      /* $81:A8D8 */
        if (--e->timer == 0) e->sub = 2;
        return;
    }
}

/* ---- state 4: hop back ($81:A8E3) ---- */

static void st_hop(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:A8F7 */
        ai_face_target(e, w);
        set_anim(e, 0x18);
        e->mode = 2;
        e->vxfrac = 0x8000;
        e->vx = e->facing ? 0x0001 : 0xFFFE;                      /* away from the target */
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0xC000;
        e->vz = 5;
        e->sub += 2;
        obj_overlay_stars(e, w);
        return;
    case 2:                                                       /* $81:A93E */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) { obj_overlay_follow(e); return; }
        obj_land(e, w);
        obj_overlay_off(e);
        set_anim(e, 0);
        e->timer = (uint8_t)(random_wait(w) << 2);
        e->mode = 3;
        e->sub += 2;
        return;
    default:                                                      /* $81:A975 */
        if (--e->timer == 0) script_next(e);
        return;
    }
}

/* ---- states 6, 8, 10: walk and strike ($81:A97F, $81:A98C, $81:A999) ---- */

/* $81:A9DD: strike when a player is in range, else hop back */
static void strike(Enemy *e, World *w, uint16_t anim, uint8_t kind)
{
    if (!ai_in_range(e, w, RANGE)) { hop_back(e); return; }
    e->kind = kind;
    set_anim(e, anim);
    e->sub += 2;
}

static void swing(Enemy *e)                                       /* $81:AA03 */
{
    anim_advance(&e->an);
    if ((anim_record_flags(&e->an) & 0xF0) == 0xF0) { script_pause(e); return; }
    eng_hit_check(e);
}

static void st_strike(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: walk_setup(e, w); return;
    case 2: heading_walk(e, w); return;
    case 4:
        if (e->state == ST_STRIKE_A) strike(e, w, 0x0C, 0x02);    /* $81:A9BE */
        else if (e->state == ST_STRIKE_B) strike(e, w, 0x10, 0x35); /* $81:A9C9 */
        else strike(e, w, 0x04, 0x39);                            /* $81:A9D4 */
        return;
    default: swing(e); return;
    }
}

/* ---- state 12: walk and jump kick ($81:AA1B) ---- */

static void st_kick(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: walk_setup(e, w); return;
    case 2: heading_walk(e, w); return;
    case 4:                                                       /* $81:AA42 */
        if (!ai_in_range(e, w, RANGE)) { hop_back(e); return; }
        set_anim(e, 0x1C);
        e->kind = 0x35;
        e->sub += 2;
        return;
    case 6:                                                       /* $81:AA63: take off on mark $10 */
        anim_advance(&e->an);
        if ((anim_record_flags(&e->an) & 0xF0) == 0x10) {
            e->mode = 2;
            e->vxfrac = 0;
            e->vx = e->facing ? 0x0001 : 0xFFFF;
            e->vyfrac = e->vy = 0;
            e->vzfrac = 0;
            e->vz = 7;
            e->sub += 2;
            obj_overlay_stars(e, w);
        }
        eng_hit_check(e);
        return;
    default:                                                      /* $81:AAA7 */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) {
            eng_hit_check(e);
            obj_overlay_follow(e);
            return;
        }
        obj_land(e, w);
        obj_overlay_off(e);
        script_pause(e);
        return;
    }
}

/* ---- state 14: walk, wait, leap across ($81:AACC) ---- */

static void leap_across(Enemy *e, World *w)                       /* $81:AB0D */
{
    const PlayerObj *t;
    uint16_t dx, dy, adx, ady;
    ai_face_target(e, w);
    set_anim(e, 0x14);
    t = target_obj(w, e);
    dx = (uint16_t)(t->x - e->x);
    adx = (dx & 0x8000) ? (uint16_t)-dx : dx;
    set_vx(e, (uint16_t)(dx * 12), dx & 0x8000);
    dy = (uint16_t)(t->y - e->y);
    ady = (dy & 0x8000) ? (uint16_t)-dy : dy;
    if ((uint16_t)(ady + adx) < 0x50) {
        set_vy(e, (uint16_t)(dy * 12), dy & 0x8000);              /* to the target in 1/12 s */
    } else {                                                      /* $81:AB8E: to side point 0 */
        ai_side_point(e, w, 0);
        dx = (uint16_t)(t->x + data16(0x83DBDFu) - e->x);
        set_vx(e, (uint16_t)(dx * 6), dx & 0x8000);
        dy = (uint16_t)(t->y - e->y);
        set_vy(e, (uint16_t)(dy * 6), dy & 0x8000);
    }
    e->vzfrac = 0xE000;                                           /* $81:AB75 */
    e->vz = 7;
    e->mode = 2;
    e->sub += 2;
    obj_overlay_stars(e, w);
}

static void st_across(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: walk_setup(e, w); return;
    case 2: heading_walk(e, w); return;
    case 4:                                                       /* $81:AAF5 */
        e->timer = (uint8_t)(random_wait(w) << 2);
        e->sub += 2;
        return;
    case 6:                                                       /* $81:AB02 */
        if (--e->timer == 0) e->sub += 2;
        return;
    case 8: leap_across(e, w); return;
    default:                                                      /* $81:ABD7 */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) { obj_overlay_follow(e); return; }
        obj_land(e, w);
        obj_overlay_off(e);
        e->facing ^= 1;
        set_anim(e, 0);
        script_pause(e);
        return;
    }
}

/* ---- state 16: dive at the target ($81:AC08) ---- */

static void st_dive(Enemy *e, World *w)
{
    const PlayerObj *t;
    uint16_t dx, dy;
    if (e->sub == 0) {                                            /* $81:AC11 */
        set_anim(e, 0x20);
        t = target_obj(w, e);
        dx = (uint16_t)(t->x - e->x);
        if ((uint16_t)(dx + 0x100) >= 0x200) { script_next(e); return; }
        set_vx(e, (uint16_t)(dx * 6), dx & 0x8000);
        dy = (uint16_t)(t->y - e->y);
        set_vy(e, (uint16_t)(dy * 6), dy & 0x8000);
        e->vzfrac = 0x5000;
        e->vz = 7;
        e->kind = 0x35;
        e->mode = 2;
        e->sub += 2;
        obj_overlay_stars(e, w);
        return;
    }
    anim_advance(&e->an);                                         /* $81:AC7E */
    if (obj_fall(e, w, 0) != 2) {
        obj_land(e, w);
        obj_overlay_off(e);
        script_pause(e);
        return;
    }
    if (e->vz & 0x8000) eng_hit_check(e);                         /* falling */
    obj_overlay_follow(e);
}

/* ---- descriptor entries ---- */

void leaper_init(Enemy *e, World *w)
{
    e->variant = e->f04;
    e->f2c = eng_gfx_alloc(0xBE00, 0x9F, e->base);                /* $81:A7C6: set $9F:BE00 */
    e->f2d = data8(0x83F219u + e->variant);
    ai_choose_target(e, w);
    e->box_table = 0xA8C9;
    e->attack_table = 0xA951;
    e->reactions = 0x830000u | data16(0x83F1A9u + (uint8_t)(e->variant << 1));
    e->dmg_table = 0x82EFF1u;
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    w->enemies_active++;
    if (w->adc6 == 0x0F) { react_enter(e, w, 0x0A); return; }    /* $80:FAEA */
    go(e, ST_SCRIPT);
}

void leaper_remove(Enemy *e, World *w)
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);                                         /* $81:A7B4 */
}

void leaper_update(Enemy *e, World *w)
{
    if (obj_off_screen(e, w, 0xB0)) { e->flags |= 0x40; return; } /* $80:FB12 */
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;
    case ST_SCRIPT: st_script(e, w); return;
    case ST_HOP: st_hop(e, w); return;
    case ST_STRIKE_A: case ST_STRIKE_B: case ST_STRIKE_C: st_strike(e, w); return;
    case ST_KICK: st_kick(e, w); return;
    case ST_ACROSS: st_across(e, w); return;
    case ST_DIVE: st_dive(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

void leaper_reaction_done(Enemy *e, World *w, uint8_t which)
{
    if (which == 0) { script_next(e); return; }                   /* table $81:ACB0 */
    if (which == 2) {                                             /* $81:ACB4 */
        if (physics_probe_obj(w->phys, e) != 2) script_next(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
