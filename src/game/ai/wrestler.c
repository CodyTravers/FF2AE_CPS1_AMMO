/*
 * Stage 1's type $06 enemy (descriptor $81:9C33): a wrestler. It circles to a
 * point beside its target by heading (the walk shared with type $07), backs
 * off while the target closes in, and follows attack scripts ($83:F06E,
 * $83:F0EE) of whole states: a shoulder charge, two strikes, a leaping
 * stomp, a body press, a grab that punches the held player and a grab that
 * leaps and slams them down. A held player gets free by pressing directions
 * (and buttons on every eighth frame). Its frame has no hitstop check. Hits,
 * reactions and the thrown / knocked-out handlers are the thug's.
 *
 * States (+05): 0 shared reactions, 2 entrance, 4 circle, 6 script and back
 * off, 8 charge, 10 / 12 strike, 14 stomp, 16 grab and punch, 18 grab and
 * slam, 20 body press. While it holds a player, +73 is that player.
 */
#include "wrestler.h"
#include <string.h>
#include "ai_lib.h"
#include "engine.h"
#include "leaper.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../engine/stage.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_ENTER 2
#define ST_CIRCLE 4
#define ST_SCRIPT 6
#define ST_CHARGE 8
#define ST_STRIKE_A 10
#define ST_STRIKE_B 12
#define ST_STOMP 14
#define ST_PUNCH 16
#define ST_SLAM 18
#define ST_PRESS 20
#define RANGE 0x2A

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

/* $81:A77A: animation `which`, from the second set for variants other than 0 */
static void set_anim(Enemy *e, uint16_t which)
{
    anim_start(&e->an, data16(0x83F179u + (uint16_t)(which + (e->variant ? 2 : 0))));
}

static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }
static PlayerObj *held_obj(World *w, const Enemy *e) { return player_obj(w, e->held_by); }

static void go(Enemy *e, uint8_t state) { e->state = state; e->sub = 0; }
static void circle(Enemy *e) { go(e, ST_CIRCLE); }                  /* $81:9E26 */
static void next_sub(Enemy *e) { e->sub += 2; e->step = 0; }         /* $81:A71D */

/* $81:9F06: back off */
static void back_off(Enemy *e)
{
    e->state = ST_SCRIPT;
    e->sub = 6;
    e->step = 0;
}

/* $81:9F1C: the script's wait */
static void script_wait(Enemy *e)
{
    e->state = ST_SCRIPT;
    e->sub = 4;
    e->step = 0;
}

/* $81:9E72: walk to side point `far` (0 near, 1 far) */
static void walk_to(Enemy *e, World *w, uint8_t far)
{
    ai_side_point(e, w, far);
    set_anim(e, 0);
    e->speed = 0x155;
    e->state = ST_CIRCLE;
    e->sub = 2;
    e->step = 0;
}

static void walk_near(Enemy *e, World *w) { walk_to(e, w, 0); }      /* $81:9E2F */
static void walk_random(Enemy *e, World *w) { walk_to(e, w, ff2_random(w) >= 0xA0); } /* $81:9E35 */

/* the reach for a strike or a grab: type $0B reaches further */
static uint16_t reach(const Enemy *e, uint16_t far) { return e->type == 0x0B ? far : RANGE; }

static uint16_t w82(const Enemy *e) { return (uint16_t)(e->f82 | (e->f83 << 8)); }
static void set_w82(Enemy *e, uint16_t v) { e->f82 = (uint8_t)v; e->f83 = (uint8_t)(v >> 8); }

static uint8_t mark(const Enemy *e) { return (uint8_t)(anim_record_flags(&e->an) & 0xF0); }

/* 16-bit stores at +1C / +20 and an 8-bit sign at +1E / +22 (the fraction's
 * low byte left as it was) */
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

/* ---- state 2: entrance ($81:9D95) ---- */

static void st_enter(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:9DA4 */
        if (w->lv.progress < 0x580) return;
        e->draw = 0x2000;
        anim_start(&e->an, 0xB4C8);
        e->f80 = 0x1F;
        obj_spawn(w, 0x2C, 1, 0, 0, 0, 0);                        /* $80:F34F */
        e->facing = 1;
        e->timer = 0;
        next_sub(e);
        /* fall through - $81:9DDA */
    case 2:
        if (e->timer == 0x40) {
            e->draw = 0x3000;
            next_sub(e);
        }
        e->timer++;
        return;
    case 4:                                                       /* $81:9DF1 */
        e->vxfrac = 0; e->vx = 1;
        e->vyfrac = 0; e->vy = 1;
        next_sub(e);
        /* fall through - $81:9E04 */
    case 6:
        anim_advance(&e->an);
        obj_move(e, w, 0xFFFF);
        if (--e->f80 == 0) next_sub(e);
        return;
    default: circle(e); return;                                   /* 8: $81:9E26 */
    }
}

/* ---- state 4: circle ($81:9E1B) ---- */

static void st_circle(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: {                                                     /* $81:9E45 */
        uint16_t d;
        ai_choose_target(e, w);
        ai_face_target(e, w);
        if (e->f0a) { go(e, ST_CHARGE); return; }                 /* $81:A028 */
        d = (uint16_t)(target_obj(w, e)->x - e->x);
        if (d & 0x8000) d = (uint16_t)-d;
        walk_to(e, w, d >= 0x40);
        return;
    }
    case 2: heading_walk(e, w); return;
    default: go(e, ST_SCRIPT); return;                            /* 4: $81:9EAE */
    }
}

/* ---- state 6: script, back off ($81:9E92) ---- */

static void st_script(Enemy *e, World *w)
{
    uint8_t b;
    if (target_obj(w, e)->pad_last.now & 0x0F00) e->f9a++;        /* $81:837C: the target moves */
    switch (e->sub) {
    case 0: {                                                     /* $81:9EB7 */
        unsigned v;
        if (e->pos & 1) { go(e, ST_CHARGE); return; }             /* at the far point */
        b = (uint8_t)(ff2_random(w) & 0x1F);
        v = (unsigned)((uint8_t)(e->variant << 5)) + b + ((e->variant >> 3) & 1);   /* ASL x5, ADC */
        b = data8(0x83F06Eu + (uint8_t)v);
        e->script = data16(0x83F0EEu + (uint8_t)(b << 1));
        e->script_bank = 0x83;
        next_sub(e);
        return;
    }
    case 2:                                                       /* $81:9EF3: the next state */
        b = data8(((uint32_t)e->script_bank << 16) | e->script);
        if (b == 0xFF) { back_off(e); return; }
        go(e, b);
        e->f9a = 0;
        e->script++;
        return;
    case 4:                                                       /* $81:9F13: wait */
        if (e->step == 0) {                                       /* $81:9F29 */
            if (ai_in_range(e, w, reach(e, 0x50)) || e->f9a) { walk_random(e, w); return; }
            set_anim(e, 0x2C);
            e->mode = 3;
            e->timer = data8(0x83DB51u + (ff2_random(w) & 0x1F));  /* $81:8389 */
            e->step += 2;
            return;
        }
        if (--e->timer == 0) { e->sub = 2; e->step = 0; }         /* $81:9F67 */
        return;
    default:                                                      /* 6: $81:9F74 */
        switch (e->step) {
        case 0:                                                   /* $81:9F81: back away */
            ai_face_target(e, w);
            e->timer = data8(0x83F11Du + (ff2_random(w) & 0x0F));
            e->f82 = e->timer == 0x24;
            set_anim(e, 4);
            e->mode = 3;
            if (!e->facing) { e->vxfrac = 0x2AAB; e->vx = 0xFFFF; }
            else { e->vxfrac = 0xD555; e->vx = 0; }
            e->f9a = 0;
            e->step += 2;
            return;
        case 2:                                                   /* $81:9FCE */
            anim_advance(&e->an);
            obj_move(e, w, 0);
            if (--e->timer) return;
            if (e->f9a) { walk_random(e, w); return; }
            if (e->f82 && ff2_random(w) < 0x50) { go(e, ST_CHARGE); return; }
            e->step += 2;
            return;
        case 4:                                                   /* $81:A000 */
            set_anim(e, 0x2C);
            e->timer = data8(0x83DB71u + (ff2_random(w) & 0x0F));  /* $81:8397 */
            e->step += 2;
            return;
        default:                                                  /* $81:A013 */
            if (--e->timer == 0) walk_near(e, w);
            return;
        }
    }
}

/* ---- state 8: shoulder charge ($81:A01D) ---- */

static void st_charge(Enemy *e, World *w)
{
    const PlayerObj *t = target_obj(w, e);
    uint16_t d;
    switch (e->sub) {
    case 0:                                                       /* $81:A031 */
        d = (uint16_t)(t->y - e->y);
        if (d & 0x8000) d = (uint16_t)-d;
        if (d >= 0x0C) { walk_near(e, w); return; }
        ai_face_target(e, w);
        if (!e->f0a || ai_in_range(e, w, RANGE)) {
            if (!(ff2_random(w) & 1)) { walk_near(e, w); return; }
        }
        set_anim(e, 8);                                           /* $81:A06A */
        e->mode = 2;
        if (!e->facing) { e->vxfrac = 0xAAAA; e->vx = 2; }
        else { e->vxfrac = 0x5556; e->vx = 0xFFFD; }
        e->vyfrac = e->vy = 0;
        set_w82(e, target_obj(w, e)->x);
        e->timer = 0;
        e->delay = 0x78;
        next_sub(e);
        return;
    case 2: {                                                     /* $81:A0AB: run */
        uint8_t f;
        anim_advance(&e->an);
        f = mark(e);
        if (f != e->timer) {                                      /* a step sound */
            e->timer = f;
            if (f) eng_sound(0x10);
        }
        obj_move(e, w, 0);
        d = (uint16_t)(w82(e) - e->x);
        if (d & 0x8000) d = (uint16_t)-d;
        if (d < 0x30) {                                           /* at the target's x: the shoulder */
            set_anim(e, 0x0C);
            e->kind = 0x0F;
            e->timer = 0x20;
            next_sub(e);
        }
        eng_hit_check(e);
        if (--e->delay == 0) walk_near(e, w);
        return;
    }
    default: {                                                    /* 4: $81:A105, slowing */
        uint32_t v = ((uint32_t)e->vx << 16) | e->vxfrac;
        v = e->facing ? v + 0x0C00u : v - 0x0C00u;
        e->vxfrac = (uint16_t)v; e->vx = (uint16_t)(v >> 16);
        obj_move(e, w, 0);
        eng_hit_check(e);
        if (--e->timer == 0) walk_near(e, w);
        return;
    }
    }
}

/* ---- states 10, 12: strike ($81:A142, $81:A14B) ---- */

static void st_strike(Enemy *e, World *w)
{
    if (e->sub == 0) {                                            /* $81:A168 */
        uint16_t anim = e->state == ST_STRIKE_A ? 0x10 : 0x14;
        uint8_t kind = e->state == ST_STRIKE_A ? 0x01 : 0x0F;
        if (!ai_in_range(e, w, reach(e, 0x50))) { back_off(e); return; }
        ai_face_target(e, w);
        e->kind = kind;
        set_anim(e, anim);
        next_sub(e);
        return;
    }
    anim_advance(&e->an);                                         /* $81:A19E */
    if (mark(e) == 0xF0) { script_wait(e); return; }
    eng_hit_check(e);
}

/* ---- state 14: stomp ($81:A29B) ---- */

static void st_stomp(Enemy *e, World *w)
{
    const PlayerObj *t;
    uint16_t dx, dy;
    switch (e->sub) {
    case 0:                                                       /* $81:A2AA */
        ai_face_target(e, w);
        set_anim(e, 0x18);
        e->kind = 0x35;
        e->timer = data8(0x83F12Du + (ff2_random(w) & 0x1F));
        next_sub(e);
        return;
    case 2:                                                       /* $81:A2CE: leap at the target */
        if (--e->timer) return;
        t = target_obj(w, e);
        dx = (uint16_t)(t->x - e->x);
        if ((uint16_t)(dx + 0x100) >= 0x200) { circle(e); return; }
        set_vx(e, (uint16_t)(dx << 2), (dx << 2) & 0x8000);
        dy = (uint16_t)(t->y - e->y);
        if ((uint16_t)(dy + 0x100) >= 0x200) { circle(e); return; }
        set_vy(e, (uint16_t)(dy << 2), (dy << 2) & 0x8000);
        e->vzfrac = 0xE000;
        e->vz = 7;
        e->mode = 2;
        e->timer = 0;
        next_sub(e);
        obj_overlay_stars(e, w);
        return;
    case 4:                                                       /* $81:A33A */
        anim_advance(&e->an);
        if (mark(e) == 0xF0) {
            e->height = (uint16_t)(e->height + 0x30);
            next_sub(e);
        }
        /* fall through - $81:A359 */
    case 6:
        if (obj_fall(e, w, 0) == 2) {
            eng_hit_check(e);
            obj_overlay_follow(e);
            return;
        }
        obj_land(e, w);
        obj_overlay_off(e);
        set_anim(e, 0x1C);
        stage_shake_start(w);                                     /* $80:9199 */
        eng_sound(0x35);
        e->timer = 0x14;
        next_sub(e);
        return;
    default:                                                      /* 8: $81:A394 */
        anim_advance(&e->an);
        if (--e->timer == 0) script_wait(e);
        return;
    }
}

/* ---- the grabs ---- */

/* $82:BF05: the target can be grabbed (engageable, not invulnerable, +65 >= 3,
 * below 4 px) */
static int can_grab(World *w, const Enemy *e)
{
    const PlayerObj *p = target_obj(w, e);
    return (p->flags & 0x20) && !p->invuln && p->mode >= 3 && (uint8_t)p->height < 4;
}

/* $81:A3EF / $81:A54B: hold the target with player animation `anim` and held
 * offsets x, depth, height */
static PlayerObj *hold(Enemy *e, World *w, uint8_t anim, uint16_t ox, uint16_t oy, uint16_t oz)
{
    PlayerObj *p;
    ai_face_target(e, w);
    e->held_by = e->target;
    p = held_obj(w, e);
    player_held(p, w, anim, e->base);                                      /* $82:A61A */
    p->xfrac = ox;
    p->yfrac = oy;
    p->hfrac = oz;
    p->facing = (uint8_t)(e->facing ^ 1);                         /* $80:F53C */
    e->mode = 2;
    return p;
}

/* $82:9C13 on the held player: damage index `index` */
static void hit_held(Enemy *e, World *w, PlayerObj *p, uint8_t index)
{
    HitInfo h;
    hit_clear(&h);
    h.index = index;                                              /* $AD97 */
    h.mode = 0;                                                   /* $AD98 */
    p->hit_by = e->base;
    obj_stats(w, e->base, &h.att_table, &h.att_level);
    health_take(&p->health, hit_damage(p->defence, &h));
}

/* knocked down ($82:A78E 2) and placed ($80:F660), then the script's wait */
static void let_go(Enemy *e, World *w, PlayerObj *p)
{
    player_knock(p, 2);
    hook(0x80F660, 0);
    if (e->held_by)
        obj_place_held(w, e->x, e->y, e->height, e->facing, p->xfrac, p->hfrac, &p->x, &p->y, &p->height);
    e->held_by = 0;
    script_wait(e);
}

/* $81:A753: the held player struggles: directions every frame, buttons too
 * on every eighth */
static void struggle(Enemy *e, World *w)
{
    uint16_t mask = ((w->tick_a ^ w->tick_b) & 7) == 1 ? 0xCFC0 : 0x0F00;
    if (target_obj(w, e)->pad_last.now & mask) e->f9a++;
}

/* hold offsets from the frame's mark ($83:F16D / $83:F16F) */
static void hold_offsets(PlayerObj *p, uint8_t f)
{
    p->xfrac = data16(0x83F16Du + (uint8_t)(f >> 2));
    p->hfrac = data16(0x83F16Fu + (uint8_t)(f >> 2));
}

/* ---- state 16: grab and punch ($81:A3A2) ---- */

static void st_punch(Enemy *e, World *w)
{
    PlayerObj *p;
    uint8_t f;
    struggle(e, w);
    switch (e->sub) {
    case 0:                                                       /* $81:A3B8 */
        ai_side_point(e, w, 0);
        e->speed = 0x155;
        next_sub(e);
        return;
    case 2: heading_walk(e, w); return;
    case 4:                                                       /* $81:A3CA */
        if (!ai_in_range(e, w, reach(e, 0x30)) || !can_grab(w, e)) { circle(e); return; }
        hold(e, w, 0x90, 0x1E, 0xFFFF, 0x18);
        set_anim(e, 0x20);
        e->f9a = 0;
        next_sub(e);
        return;
    case 6:                                                       /* $81:A430 */
        anim_advance(&e->an);
        f = mark(e);
        if (f != 0xF0) { hold_offsets(held_obj(w, e), f); return; }
        e->timer = data8(0x83F14Du + (ff2_random(w) & 0x1F));
        next_sub(e);
        return;
    case 8:                                                       /* $81:A469 */
        set_anim(e, 0x24);
        next_sub(e);
        break;
    default:                                                      /* 10: $81:A476 */
        anim_advance(&e->an);
        break;
    }
    p = held_obj(w, e);                                           /* $81:A47A */
    f = mark(e);
    if (f != 0xF0) {
        hold_offsets(p, f);
        if (e->f9a < 0x10) return;
        obj_release(e, w);                                        /* broke free */
        circle(e);
        return;
    }
    hit_held(e, w, p, 4);                                         /* a punch */
    eng_sound(data8(0x82E85Cu + p->chr));
    if (p->health && --e->timer) { e->sub -= 2; return; }
    let_go(e, w, p);
}

/* ---- state 18: grab and slam ($81:A4FF) ---- */

static void st_slam(Enemy *e, World *w)
{
    PlayerObj *p;
    switch (e->sub) {
    case 0:                                                       /* $81:A514 */
        ai_side_point(e, w, 0);
        e->speed = 0x155;
        next_sub(e);
        return;
    case 2: heading_walk(e, w); return;
    case 4:                                                       /* $81:A526 */
        if (!ai_in_range(e, w, reach(e, 0x30)) || !can_grab(w, e)) { circle(e); return; }
        hold(e, w, 0x00, 0x18, 0x0001, 0);
        e->f34 |= 0x40;
        set_anim(e, 0x28);
        e->timer = 4;
        next_sub(e);
        return;
    case 6:                                                       /* $81:A58F */
        if (--e->timer == 0) { e->timer = 0x10; next_sub(e); }
        return;
    case 8:                                                       /* $81:A59D: leap */
        if (--e->timer) return;
        anim_advance(&e->an);
        anim_advance(&held_obj(w, e)->an);
        e->vxfrac = e->vx = e->vyfrac = e->vy = 0;
        e->vzfrac = 0xE000;
        e->vz = 7;
        e->timer = 0x10;
        e->f82 = 0x20;
        e->delay = 0;
        next_sub(e);
        obj_overlay_stars(e, w);
        return;
    case 10:                                                      /* $81:A5DA */
        if (obj_fall(e, w, 0) == 2) {
            if (--e->timer == 0) anim_advance(&held_obj(w, e)->an);
            if (--e->f82 == 0) {
                anim_advance(&e->an);
                e->height = (uint16_t)(e->height + 0x10);
                anim_advance(&held_obj(w, e)->an);
            }
            obj_overlay_follow(e);
            return;
        }
        obj_land(e, w);                                           /* the slam */
        eng_sound(0x35);
        stage_shake_start(w);                                     /* $80:9199 */
        e->timer = 4;
        e->f34 &= (uint8_t)~0x02;
        next_sub(e);
        return;
    default:                                                      /* 12: $81:A635 */
        if (--e->timer) return;
        p = held_obj(w, e);
        hit_held(e, w, p, 5);
        let_go(e, w, p);
        return;
    }
}

/* ---- state 20: body press ($81:A1B6) ---- */

static void st_press(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:A1C3 */
        if (!ai_in_range(e, w, reach(e, 0x50))) { back_off(e); return; }
        ai_face_target(e, w);
        e->kind = 2;
        anim_start(&e->an, 0xB60B);
        e->vxfrac = 0x8000;
        e->vx = e->facing ? 0xFFFD : 0x0002;
        e->vyfrac = e->vy = 0;
        e->timer = 0x0C;
        next_sub(e);
        obj_overlay_stars(e, w);
        return;
    case 2: {                                                     /* $81:A222: rise */
        uint32_t h;
        if (anim_record_flags(&e->an) < 0x10) anim_advance(&e->an);
        h = (((uint32_t)e->height << 16) | e->hfrac) + 0x48000u;
        e->hfrac = (uint16_t)h; e->height = (uint16_t)(h >> 16);
        obj_move(e, w, 0);
        e->vzfrac = 0x4000;
        e->vz = 2;
        if (--e->timer == 0) next_sub(e);
        obj_overlay_follow(e);
        eng_hit_check(e);
        return;
    }
    case 4:                                                       /* $81:A266: fall */
        if (obj_fall(e, w, 0) == 2) {
            obj_overlay_follow(e);
            eng_hit_check(e);
            return;
        }
        obj_land(e, w);
        anim_advance(&e->an);
        obj_overlay_off(e);
        next_sub(e);
        return;
    default:                                                      /* 6: $81:A28B */
        if (anim_last_frame(&e->an)) { script_wait(e); return; }
        anim_advance(&e->an);
        return;
    }
}

/* ---- descriptor entries ---- */

/* $81:9CE2: the rest of both inits */
static void init_common(Enemy *e, World *w, uint8_t variant)
{
    e->variant = variant;
    e->f2d = data8(0x83F06Au + e->variant);
    ai_choose_target(e, w);
    e->reactions = 0x830000u | data16(0x83EFDAu + (uint8_t)(e->variant << 1));
    e->dmg_table = e->variant ? 0x82EEB1u : 0x82F2F1u;
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    w->enemies_active++;
    if (!e->variant) { go(e, ST_ENTER); return; }
    if (w->adc6 == 0x0F) { react_enter(e, w, 0x0A); return; }    /* $80:FAEA */
    circle(e);
}

void wrestler_init(Enemy *e, World *w)
{
    e->f2c = eng_gfx_alloc(0xD200, 0x9E, e->base);                /* $81:9C8B: set $9E:D200 */
    e->box_table = 0xA48C;
    e->attack_table = 0xA4D0;
    init_common(e, w, (uint8_t)(e->f04 + 1));
}

void wrestler_boss_init(Enemy *e, World *w)
{
    e->f2c = eng_gfx_alloc(0xEE00, 0xA2, e->base);                /* $81:9CB5: set $A2:EE00 */
    e->f8e = 1;
    e->box_table = 0xB621;
    e->attack_table = 0xB66D;
    w->boss = e->base;
    init_common(e, w, 0);                                         /* the entrance */
    ai_boss_health3(e, w);
}

void wrestler_remove(Enemy *e, World *w)
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);                                         /* $81:9C7F */
}

void wrestler_update(Enemy *e, World *w)
{
    if (obj_off_screen(e, w, 0xB0)) { e->flags |= 0x40; return; } /* $80:FB12 */
    wrestler_boss_update(e, w);
}

void wrestler_boss_update(Enemy *e, World *w)
{
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;
    case ST_ENTER: st_enter(e, w); return;
    case ST_CIRCLE: st_circle(e, w); return;
    case ST_SCRIPT: st_script(e, w); return;
    case ST_CHARGE: st_charge(e, w); return;
    case ST_STRIKE_A: case ST_STRIKE_B: st_strike(e, w); return;
    case ST_STOMP: st_stomp(e, w); return;
    case ST_PUNCH: st_punch(e, w); return;
    case ST_SLAM: st_slam(e, w); return;
    case ST_PRESS: st_press(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

void wrestler_reaction_done(Enemy *e, World *w, uint8_t which)
{
    if (which == 0) { circle(e); return; }                        /* table $81:A738 */
    if (which == 2) {                                             /* $81:A73C */
        if (physics_probe_obj(w->phys, e) != 2) circle(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
