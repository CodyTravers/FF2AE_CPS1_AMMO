/*
 * Type $0A enemy (descriptor $81:B47E): a heavy leaper and the area's boss
 * ($D73D). It waits off the right edge until the camera comes within $D0 px,
 * leaps in, then walks a surround position in bursts and follows attack
 * scripts ($83:F314 / $83:F334): hops toward its script position, three
 * strikes and a big leap that homes in on the target, lands with a screen
 * shake and bounces back. A script's $FF end sends it pacing around the
 * screen. Its frame has no off-screen check. Hits, reactions, the attack
 * landed and thrown handlers are the thug's; knocked out for good is the
 * boss's $81:82AC.
 *
 * States (+05): 0 shared reactions, 2 wait off screen, 4 leap in, 6 walk to
 * a surround position, 8 attack script, 10 pace. +80 holds the real height
 * while a leap is drawn no higher than 4 px under the depth line.
 */
#include "stomper.h"
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../engine/stage.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_WAIT 2
#define ST_ENTER 4
#define ST_WALK 6
#define ST_SCRIPT 8
#define ST_PACE 10
#define RANGE 0x50

#define A_STAND 0xB235
#define A_WALK 0xB1DF
#define A_CROUCH 0xB2FA
#define A_HOP 0xB327

static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }

static void go(Enemy *e, uint8_t state) { e->state = state; e->sub = 0; }
static void walk(Enemy *e) { go(e, ST_WALK); }                       /* $81:B6AA */
static void script(Enemy *e) { go(e, ST_SCRIPT); }                   /* $81:B799 */
static void next_step(Enemy *e) { e->step += 2; }
static void pause(Enemy *e) { e->sub = 6; e->step = 0; }            /* $81:B901 */

static uint16_t w80(const Enemy *e) { return (uint16_t)(e->f80 | (e->f81 << 8)); }
static void set_w80(Enemy *e, uint16_t v) { e->f80 = (uint8_t)v; e->f81 = (uint8_t)(v >> 8); }
static uint16_t w82(const Enemy *e) { return (uint16_t)(e->f82 | (e->f83 << 8)); }
static void set_w82(Enemy *e, uint16_t v) { e->f82 = (uint8_t)v; e->f83 = (uint8_t)(v >> 8); }
static uint16_t w84(const Enemy *e) { return (uint16_t)(e->f84 | (e->f85 << 8)); }
static void set_w84(Enemy *e, uint16_t v) { e->f84 = (uint8_t)v; e->f85 = (uint8_t)(v >> 8); }

/* the real height back before a fall step */
static void unclamp(Enemy *e)
{
    if (w80(e)) e->height = w80(e);
}

/* a height above (depth - 4) is drawn there; the real one waits in +80 */
static void clamp(Enemy *e)
{
    uint16_t keep = 0;
    if ((uint16_t)(e->y - e->height - 4) & 0x8000) {
        keep = e->height;
        e->height = (uint16_t)(e->y - 4);
    }
    set_w80(e, keep);
}

/* 16-bit stores at +1C / +20 and an 8-bit sign at +1E / +22 (the fraction's
 * low byte left as it was) */
static void set_vx(Enemy *e, uint16_t v)
{
    e->vxfrac = (uint16_t)((e->vxfrac & 0x00FF) | (uint16_t)(v << 8));
    e->vx = (uint16_t)((v >> 8) | ((v & 0x8000) ? 0xFF00 : 0));
}

static void set_vy(Enemy *e, uint16_t v)
{
    e->vyfrac = (uint16_t)((e->vyfrac & 0x00FF) | (uint16_t)(v << 8));
    e->vy = (uint16_t)((v >> 8) | ((v & 0x8000) ? 0xFF00 : 0));
}

/* aim the leap $28 px short of the target's x (on this side), times 4 or 8 */
static void aim_leap(Enemy *e, World *w, int shift)
{
    const PlayerObj *t = target_obj(w, e);
    uint16_t a = e->facing ? (uint16_t)-0x28 : 0x28;
    set_vx(e, (uint16_t)((uint16_t)(a + t->x - e->x) << shift));
    set_vy(e, (uint16_t)((uint16_t)(t->y - e->y) << shift));
}

/* ---- state 2: wait off screen ($81:B557) ---- */

static void st_wait(Enemy *e, World *w)
{
    if (e->sub == 0) {                                            /* $81:B560: every frame */
        anim_start(&e->an, A_STAND);
        e->facing = 1;
    }
    if ((uint16_t)(w->cam_x + 0xD0) >= e->x) go(e, ST_ENTER);     /* $81:B56F */
}

/* ---- state 4: leap in ($81:B584) ---- */

static void st_enter(Enemy *e, World *w)
{
    uint8_t r;
    switch (e->sub) {
    case 0:                                                       /* $81:B595 */
        anim_start(&e->an, A_CROUCH);
        e->mode = 0;
        e->timer = 0x14;
        e->sub = 2;
        return;
    case 2:                                                       /* $81:B5AF */
        if (--e->timer == 0) { e->timer = 0x0A; e->sub = 4; }
        return;
    case 4:                                                       /* $81:B5BE */
        anim_advance(&e->an);
        if (--e->timer) return;
        e->vxfrac = 0x8000; e->vx = 0xFFFD;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0xB000; e->vz = 0x000A;
        e->height = (uint16_t)(e->height + 8);
        eng_sound(3);
        e->sub = 6;
        set_w80(e, 0);
        return;
    case 6:                                                       /* $81:B5FF */
        anim_advance(&e->an);
        unclamp(e);
        obj_fall(e, w, 0xFFFF);
        if (e->vz & 0x8000) {
            obj_overlay_stars(e, w);                              /* $81:8325 */
            e->sub = 8;
        }
        clamp(e);
        return;
    case 8:                                                       /* $81:B63C */
        obj_overlay_follow(e);                                    /* $81:834A */
        unclamp(e);
        r = obj_fall(e, w, 0xFFFF);
        clamp(e);
        if (r == 2) return;
        obj_land(e, w);
        e->f34 &= (uint8_t)~0x02;
        eng_sound(0x35);
        anim_start(&e->an, A_CROUCH);
        e->timer = 0x14;
        e->sub = 10;
        return;
    default:                                                      /* 10: $81:B696 */
        if (--e->timer == 0) walk(e);
        return;
    }
}

/* ---- state 6: walk to a surround position ($81:B69D) ---- */

static void st_walk(Enemy *e, World *w)
{
    uint8_t t;
    switch (e->sub) {
    case 0:                                                       /* $81:B6B3 */
        ai_choose_target(e, w);
        ai_face_target(e, w);
        if (e->f0a && !(ff2_random(w) & 3)) {                     /* $81:BA0C: straight into the leap */
            e->state = ST_SCRIPT;
            e->script_bank = 0x83;
            e->script = 0xF344;
            e->sub = 0x0E;
            e->step = 0;
            return;
        }
        ai_pick_position(e, w);
        ai_set_speed(e, 0x5555, 1, 0xAAAA, 0);
        e->mode = 3;
        anim_start(&e->an, A_WALK);
        e->timer = 0;
        e->sub = 2;
        return;
    case 2:                                                       /* $81:B6FF: in bursts */
        anim_advance(&e->an);
        t = (uint8_t)(++e->timer & 0x3F);
        if ((t >= 0x10 && t < 0x18) || t >= 0x38) {
            if (ai_move_to_point(e, w) == 3) { e->sub = 4; return; }
            if (w->phys->pushed == 1) { script(e); return; }
        }
        if (ai_in_range(e, w, RANGE)) script(e);
        return;
    case 4:                                                       /* $81:B73C */
        ai_face_target(e, w);
        if ((uint8_t)(ff2_random(w) & 0x1F) <= e->aggression) { script(e); return; }
        if (ai_target_moved(e, w)) { e->sub = 0; return; }
        anim_start(&e->an, A_STAND);
        e->timer = 0x1E;
        e->sub = 6;
        return;
    default:                                                      /* 6: $81:B76E */
        if (ai_in_range(e, w, RANGE)) { script(e); return; }
        if (--e->timer == 0) e->sub = 4;
        return;
    }
}

/* ---- state 8: attack script ($81:B784) ---- */

static uint8_t script_byte(const Enemy *e)
{
    return data8(((uint32_t)e->script_bank << 16) | e->script);
}

/* $81:B8AE: face the target and take the script's next step */
static void take_step(Enemy *e, World *w)
{
    ai_face_target(e, w);
    e->sub = script_byte(e);
    e->step = 0;
    e->script++;
}

/* $81:B8BF: past the point? bit 0 x (snapped), bit 1 depth (snapped) */
uint8_t stomper_at_point(Enemy *e)
{
    uint8_t r = 0;
    if (!(e->vx & 0x8000)) {
        if (e->px <= e->x) { e->x = e->px; r |= 1; }
    } else if (e->px >= e->x) {
        e->x = e->px;
        r |= 1;
    }
    if (!(e->vy & 0x8000)) {
        if (e->py <= e->y) { e->y = e->py; r |= 2; }
    } else if (e->py >= e->y) {
        e->y = e->py;
        r |= 2;
    }
    return r;
}

/* sub 4: hop toward the script position */
static void sc_hop(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:                                                       /* $81:B7FC */
        ai_face_target(e, w);
        if (!ai_script_position(e, w)) { walk(e); return; }
        e->vxfrac = 0x4000; e->vx = 1;
        if (e->px == e->x) e->vxfrac = e->vx = 0;
        e->vyfrac = 0xAAAA; e->vy = 0;
        if (e->py == e->y) e->vyfrac = e->vy = 0;
        e->vzfrac = 0; e->vz = 2;
        ai_aim(e);
        anim_start(&e->an, A_HOP);
        next_step(e);
        return;
    case 2:                                                       /* $81:B85F */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        if (ai_in_range(e, w, RANGE) || stomper_at_point(e) == 3) { take_step(e, w); return; }
        anim_start(&e->an, A_STAND);
        e->timer = 6;
        next_step(e);
        return;
    default:                                                      /* 4: $81:B89F */
        anim_advance(&e->an);
        if (--e->timer == 0) e->step = 0;
        return;
    }
}

/* sub 6: pause */
static void sc_pause(Enemy *e, World *w)
{
    if (e->step == 0) {                                           /* $81:B90A */
        ai_face_target(e, w);
        anim_start(&e->an, A_STAND);
        e->timer = data8(0x83DB51u + (ff2_random(w) & 0x1F));     /* $81:8389 */
        next_step(e);
        return;
    }
    anim_advance(&e->an);                                         /* $81:B922 */
    if (--e->timer) return;
    if (!(target_obj(w, e)->flags & 0x20)) { walk(e); return; }
    if (!ai_point_valid(e, w) && !ai_in_range(e, w, RANGE)) { walk(e); return; }
    e->sub = 2;
}

/* subs 8, 10, 12: strikes */
static void sc_strike(Enemy *e, World *w)
{
    if (e->step == 0) {                                           /* $81:B95B, $81:B996, $81:B9C0 */
        if (!(target_obj(w, e)->flags & 0x20)) { pause(e); return; }
        if (e->sub == 8) { anim_start(&e->an, 0xB2CC); e->kind = 0x0F; }
        else if (e->sub == 10) { anim_start(&e->an, 0xB2B9); e->kind = 0x39; }
        else { anim_start(&e->an, 0xB2A6); e->kind = 0x39; }
        next_step(e);
        return;
    }
    eng_hit_check(e);                                             /* $81:B979, $81:B9E1 */
    if (anim_last_frame(&e->an)) {
        if (e->sub == 12) e->sub = 2;
        else pause(e);
        return;
    }
    anim_advance(&e->an);
}

/* sub 14: the big leap */
static void sc_leap(Enemy *e, World *w)
{
    const PlayerObj *t = target_obj(w, e);
    uint8_t r;
    switch (e->step) {
    case 0:                                                       /* $81:BA2A */
        anim_start(&e->an, A_CROUCH);
        e->timer = 0x14;
        next_step(e);
        return;
    case 2:                                                       /* $81:BA3E */
        if (--e->timer == 0) { e->timer = 0x0A; next_step(e); }
        return;
    case 4:                                                       /* $81:BA4D: take off */
        anim_advance(&e->an);
        if (--e->timer) return;
        aim_leap(e, w, 2);
        set_w82(e, t->x);
        set_w84(e, t->y);
        e->vzfrac = 0xB000; e->vz = 0x000A;
        e->height = (uint16_t)(e->height + 8);
        eng_sound(3);
        e->kind = 0x34;
        next_step(e);
        e->timer = 0;
        set_w80(e, e->height);
        obj_overlay_stars(e, w);                                  /* $81:8325 */
        return;
    case 6:                                                       /* $81:BAC8: rise */
        anim_advance(&e->an);
        unclamp(e);
        obj_fall(e, w, 0);
        if (e->vz & 0x8000) {                                     /* the top: home in again */
            set_w82(e, (uint16_t)(t->x - w82(e)));
            set_w84(e, (uint16_t)(t->y - w84(e)));
            aim_leap(e, w, 3);
            anim_start(&e->an, 0xB309);
            next_step(e);
        }
        clamp(e);
        obj_overlay_follow(e);                                    /* $81:834A */
        return;
    case 8:                                                       /* $81:BB54: come down */
        unclamp(e);
        r = obj_fall(e, w, 0);
        clamp(e);
        if (e->height < 0x50) anim_advance(&e->an);
        if (r == 2) {
            eng_hit_check(e);
            obj_overlay_follow(e);
            return;
        }
        obj_land(e, w);
        stage_shake_start(w);                                     /* $80:9199 */
        e->f34 &= (uint8_t)~0x02;
        eng_sound(0x35);
        e->vxfrac = 0x8000;
        e->vx = e->facing ? 0x0003 : 0xFFFC;
        e->vzfrac = 0x8000; e->vz = 3;
        anim_start(&e->an, 0xB318);
        next_step(e);
        return;
    case 10:                                                      /* $81:BBE4: bounce */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        anim_start(&e->an, A_CROUCH);
        e->timer = 0x14;
        next_step(e);
        return;
    default:                                                      /* 12: $81:BC0D */
        if (--e->timer == 0) pause(e);
        return;
    }
}

static void st_script(Enemy *e, World *w)
{
    uint8_t b;
    switch (e->sub) {
    case 0:                                                       /* $81:B7A2 */
        b = data8(0x83F314u + (ff2_random(w) & 0x1F));
        e->script_bank = 0x83;
        e->script = data16(0x83F334u + (uint8_t)(b << 1));
        e->sub = 2;
        return;
    case 2:                                                       /* $81:B7C4: the next step */
        e->mode = 3;
        b = script_byte(e);
        if (b == 0xFF) { go(e, ST_PACE); return; }
        if (b == 0x0E) {                                          /* $81:BA1D */
            e->script++;
            e->sub = 0x0E;
            e->step = 0;
            return;
        }
        if (ai_in_range(e, w, RANGE)) { take_step(e, w); return; }
        e->sub = 4;
        e->step = 0;
        return;
    case 4: sc_hop(e, w); return;
    case 6: sc_pause(e, w); return;
    case 8: case 10: case 12: sc_strike(e, w); return;
    case 14: sc_leap(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

/* ---- state 10: pace ($81:BC17) ---- */

/* $81:BCD0: x within the screen, depth within $60-$D7 below its top */
static void keep_on_screen(Enemy *e, World *w)
{
    uint16_t d = (uint16_t)(e->x - w->cam_x);
    if (d & 0x8000) e->x = w->cam_x;
    else if (!((uint16_t)(d - 0x100) & 0x8000)) e->x = (uint16_t)(w->cam_x + 0xFF);
    d = (uint16_t)(e->y - w->cam_y);
    if ((d & 0x8000) || ((uint16_t)(d - 0x60) & 0x8000)) e->y = (uint16_t)(w->cam_y + 0x60);
    else if (d != 0xD7 && !((uint16_t)(d - 0xD7) & 0x8000)) e->y = (uint16_t)(w->cam_y + 0xD7);
}

static void st_pace(Enemy *e, World *w)
{
    uint8_t t;
    switch (e->sub) {
    case 0:                                                       /* $81:BC2D */
        anim_start(&e->an, A_WALK);
        e->mode = 3;
        if (!e->facing) { e->vxfrac = 0xAAAB; e->vx = 0xFFFE; }
        else { e->vxfrac = 0x5555; e->vx = 1; }
        e->vyfrac = 0xAAAA; e->vy = 0;
        e->timer = 0;
        e->f9a = 0;
        e->sub = 2;
        return;
    case 2:                                                       /* $81:BC6A */
        anim_advance(&e->an);
        if (++e->timer == 0x80) {
            if (e->f9a) { walk(e); return; }
            anim_start(&e->an, A_STAND);
            e->sub = 4;
            return;
        }
        t = (uint8_t)(e->timer & 0x3F);
        if ((t >= 0x10 && t < 0x18) || t >= 0x38) {
            obj_move(e, w, 0);
            keep_on_screen(e, w);
        }
        return;
    case 4:                                                       /* $81:BCAD */
        e->timer = data8(0x83DB71u + (ff2_random(w) & 0x0F));     /* $81:8397 */
        e->sub = 6;
        return;
    default:                                                      /* 6: $81:BCB8 */
        if (ai_in_range(e, w, RANGE)) { script(e); return; }
        if (--e->timer == 0) walk(e);
        return;
    }
}

/* ---- descriptor entries ---- */

void stomper_init(Enemy *e, World *w)
{
    e->f2c = eng_gfx_alloc(0xB000, 0xA1, e->base);                /* $81:B4AE: set $A1:B000 */
    e->f2d = 0x10;
    e->f8e = 1;
    e->box_table = 0xB331;
    e->attack_table = 0xB385;
    e->reactions = 0x83F2F2u;
    w->boss = e->base;
    e->dmg_table = 0x82F1D1u;
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    ai_boss_health3(e, w);
    w->enemies_active++;
    ai_choose_target(e, w);
    e->height = 0x64;
    go(e, ST_WAIT);
}

void stomper_remove(Enemy *e, World *w)
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);                                         /* $81:B4A2 */
}

void stomper_update(Enemy *e, World *w)
{
    if (e->hitstop && --e->hitstop) return;
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;
    case ST_WAIT: st_wait(e, w); return;
    case ST_ENTER: st_enter(e, w); return;
    case ST_WALK: st_walk(e, w); return;
    case ST_SCRIPT: st_script(e, w); return;
    case ST_PACE: st_pace(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

void stomper_reaction_done(Enemy *e, World *w, uint8_t which)
{
    if (which == 0) { walk(e); return; }                          /* table $81:BD23 */
    if (which == 2) {                                             /* $81:BD27 */
        if (physics_probe_obj(w->phys, e) != 2) walk(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
