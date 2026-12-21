/*
 * Stage 1's second enemy type ($05, descriptor $81:94A9). It shares the
 * thug's frame skeleton and helpers (ai_lib.h) and adds: a guard when it is
 * hit while ready (+9A bit 0) by a light attack, a backstep after the guard,
 * a wait that hops in place, two three-hit combos, and a grab that holds a
 * player and hits them until the hold time runs out or they are out.
 *
 * States (+05): 0 shared reactions, 2 approach, 4 attack script, 6 backstep.
 * While it holds a player, +73 is that player.
 */
#include "grappler.h"
#include <string.h>
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_APPROACH 2
#define ST_ATTACK 4
#define ST_BACK 6
#define RANGE 0x30

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

/* $81:9509: animation `which` from the variant's table */
static void set_anim(Enemy *e, uint16_t which)
{
    anim_start(&e->an, data16(0x83EF29u + (uint16_t)(e->variant * 2 + which)));
}

static int last_frame(const Enemy *e) { return anim_last_frame(&e->an); }

static void go(Enemy *e, uint8_t state) { e->state = state; e->sub = 0; }
static void approach(Enemy *e) { go(e, ST_APPROACH); }              /* $81:95A4 */
static void attack(Enemy *e) { go(e, ST_ATTACK); }                  /* $81:96FC */
static void pause(Enemy *e) { e->sub = 6; e->step = 0; }            /* $81:97DC */

static uint8_t script_byte(const Enemy *e)
{
    return data8(((uint32_t)e->script_bank << 16) | e->script);
}

static int target_engaged(World *w, const Enemy *e)
{
    return (player_at(w, e->target)->flags & 0x20) != 0;
}

/* ---- state 2: approach ($81:9595) ---- */

static void st_approach(Enemy *e, World *w)
{
    uint8_t r;
    switch (e->sub) {
    case 0:                                                       /* $81:95AD */
        ai_choose_target(e, w);
        ai_face_target(e, w);
        ai_pick_position(e, w);
        ai_set_speed(e, 0, 1, 0xAAAA, 0);
        e->mode = 3;
        set_anim(e, 0);
        e->timer = 0x42;
        e->delay = 6;
        e->f9a |= 1;
        e->sub = 2;
        return;
    case 2:                                                       /* $81:95EE: walk */
        anim_advance(&e->an);
        if (e->delay) e->delay--;
        else if (ai_move_to_point(e, w) == 3) { e->sub = 4; return; }
        if (ai_in_range(e, w, RANGE)) { attack(e); return; }
        if (--e->timer == 0) e->sub = 4;
        return;
    case 4:                                                       /* $81:961D: decide */
        ai_face_target(e, w);
        r = (uint8_t)(ff2_random(w) & 0x1F);
        if (r <= e->aggression) { attack(e); return; }
        if (ai_target_moved(e, w)) { e->sub = 0; return; }
        if (ai_repick_position(e, w)) {
            set_anim(e, 0);
            ai_set_speed(e, 0xCCCC, 0, 0x8888, 0);
            e->timer = 0x3C;
            e->delay = 0x0A;
            e->sub = 2;
            return;
        }
        if (ff2_random(w) & 1) {                                  /* hop in place */
            set_anim(e, 0x18);
            e->f9c = (uint8_t)((ff2_random(w) & 1) + 2);
            e->timer = 0x3C;
            e->sub = 8;
        } else {
            e->timer = 0x1E;
            e->sub = 6;
        }
        return;
    case 6:                                                       /* $81:96A1: wait */
        if (ai_in_range(e, w, RANGE)) { attack(e); return; }
        if (--e->timer == 0) e->sub = 4;
        return;
    default:                                                      /* $81:96B7: hop */
        if (ai_in_range(e, w, RANGE)) { attack(e); return; }
        if (e->f9c) {
            if (last_frame(e)) { e->f9c--; set_anim(e, 0x18); }
            anim_advance(&e->an);
        }
        if (--e->timer == 0) e->sub = 4;
        return;
    }
}

/* ---- state 4: attack script ($81:96E7) ---- */

static void take_step(Enemy *e, World *w)
{
    ai_face_target(e, w);
    e->state = ST_ATTACK;
    e->sub = script_byte(e);
    e->step = 0;
    e->script++;
}

/* $81:9918 / $81:9955 / $81:9984: start a hit of a combo */
static void combo_hit(Enemy *e, World *w, uint16_t anim, uint8_t kind, int check)
{
    if (check && !target_engaged(w, e)) { pause(e); return; }
    set_anim(e, anim);
    e->kind = kind;
    e->mode = 3;                                                  /* $81:9933 */
    e->f9a &= (uint8_t)~1;
    e->f9b = 0;
    e->step += 2;
}

/* $81:9944 / $81:98F3: one frame of a hit; the last one ends the combo */
static void combo_swing(Enemy *e, int last)
{
    eng_hit_check(e);                                             /* $82:8006 */
    if (last_frame(e)) {
        if (last) pause(e);
        else e->step += 2;
        return;
    }
    anim_advance(&e->an);
}

static void combo(Enemy *e, World *w, int heavy_anim)
{
    switch (e->step) {
    case 0: case 4: combo_hit(e, w, 4, 1, 1); return;
    case 2: case 6: combo_swing(e, 0); return;
    case 8:
        if (heavy_anim == 0x0C) combo_hit(e, w, 0x0C, 0x0F, 1);
        else combo_hit(e, w, 0x08, 0x0F, 0);
        return;
    default: combo_swing(e, 1); return;
    }
}

/* $81:9A87: let the held player go, knocked down */
static void let_go(Enemy *e, World *w, PlayerObj *p)
{
    player_knock(p, 2);                                           /* $82:A78E */
    hook(0x80F660, 0);
    if (e->held_by)
        obj_place_held(w, e->x, e->y, e->height, e->facing, p->xfrac, p->hfrac, &p->x, &p->y, &p->height);
    e->held_by = 0;
    pause(e);
}

/* $81:9995: grab the target and hit it while holding */
static void grab(Enemy *e, World *w)
{
    PlayerObj *p;
    uint8_t f;
    if (e->step == 0) {                                           /* $81:99A2 */
        p = player_obj(w, e->target);
        /* $82:BF05: engageable, not invulnerable, mode >= 3, on the ground */
        if (!(p->flags & 0x20) || p->invuln || p->mode < 3 || (uint8_t)p->height >= 4) { pause(e); return; }
        if ((int8_t)((uint8_t)p->height - 4) >= 0) { approach(e); return; }
        e->held_by = e->target;
        player_grabbed(p, w, e->base);                                     /* $82:A61A, $82:A646 */
        p->xfrac = 0x14;
        p->yfrac = 0xFFFF;
        p->hfrac = 4;
        p->facing = (uint8_t)(e->facing ^ 1);                     /* $80:F53C */
        e->mode = 2;
        set_anim(e, 0x10);
        e->timer = data8(0x83EF92u + (ff2_random(w) & 0x1F));
        e->delay = 0;
        e->step = 2;
        return;
    }
    p = player_obj(w, e->held_by);
    if (e->step == 2) e->step = 4;                                /* $81:9A04 */
    else anim_advance(&e->an);                                    /* $81:9A0C */
    f = (uint8_t)(anim_record_flags(&e->an) & 0xF0);
    if (f == 0xF0) {                                              /* end of the hold animation */
        if (--e->timer) { e->step -= 2; return; }
        let_go(e, w, p);
        return;
    }
    p->xfrac = data16(0x83EFB2u + (uint8_t)(f >> 2));            /* hold offsets by frame */
    p->hfrac = data16(0x83EFB4u + (uint8_t)(f >> 2));
    if (f == e->delay) return;
    e->delay = f;
    if (f != 0x20) return;
    {                                                             /* a hit on the held player */
        HitInfo h;
        hit_clear(&h);
        h.index = 3;                                              /* $AD97 */
        h.mode = 0;                                               /* $AD98 */
        h.type = 0;                                               /* $AD96 */
        p->hit_by = e->base;
        obj_stats(w, e->base, &h.att_table, &h.att_level);        /* $82:9C13 */
        health_take(&p->health, hit_damage(p->defence, &h));
        eng_sound(data8(0x82E85Cu + p->chr));
        if (p->health == 0) let_go(e, w, p);
    }
}

static void st_attack(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: {                                                     /* $81:9705: choose a script */
        uint8_t id = data8(0x83EF45u + (ff2_random(w) & 0x1F));
        e->script_bank = 0x83;
        e->script = data16(0x83EF65u + (uint8_t)(id << 1));
        e->sub = 2;
        return;
    }
    case 2:                                                       /* $81:9727: next step */
        if (script_byte(e) == 0xFF) { attack(e); return; }
        ai_face_target(e, w);
        if (!ai_script_position(e, w)) { approach(e); return; }
        ai_set_speed(e, 0xCCCC, 0, 0x8888, 0);
        set_anim(e, 0);
        e->mode = 3;
        e->f9a |= 1;
        e->timer = 0x42;
        e->delay = 6;
        e->sub = 4;
        return;
    case 4: {                                                     /* $81:976D: close in */
        uint16_t range = script_byte(e) == 0x0E ? 0x2A : RANGE;
        if (ai_in_range(e, w, range)) { take_step(e, w); return; }
        anim_advance(&e->an);
        if (e->delay) {
            e->delay--;
        } else if (ai_move_to_point(e, w) == 3) {
            if (!ai_point_valid(e, w)) { approach(e); return; }
            take_step(e, w);
            return;
        }
        if (--e->timer == 0) approach(e);
        return;
    }
    case 6:                                                       /* $81:97D3: pause */
        if (e->step == 0) {
            ai_face_target(e, w);
            set_anim(e, 0);
            e->mode = 3;
            e->timer = data8(0x83EF72u + (ff2_random(w) & 0x1F));
            e->f9a |= 1;
            e->step = 2;
            return;
        }
        if (--e->timer) return;
        ai_choose_target(e, w);
        if (!target_engaged(w, e)) { e->sub = 8; e->step = 0; return; }
        if (ai_point_valid(e, w) || ai_in_range(e, w, RANGE)) { e->sub = 2; return; }
        approach(e);
        return;
    case 8:                                                       /* $81:983E: wait or hop */
        if (e->step == 0) {
            ai_face_target(e, w);
            if (ff2_random(w) & 1) {
                set_anim(e, 0x18);
                e->mode = 3;
                e->f9c = (uint8_t)((ff2_random(w) & 1) + 2);
                e->timer = 0x3C;
                e->step = 4;
            } else {
                set_anim(e, 0);
                e->step = 2;
                e->timer = data8(0x83EF72u + (ff2_random(w) & 0x1F));
            }
            e->f9a |= 1;
            return;
        }
        if (e->step == 2) {                                       /* as the pause's wait */
            if (--e->timer) return;
            ai_choose_target(e, w);
            if (!target_engaged(w, e)) { e->sub = 8; e->step = 0; return; }
            if (ai_point_valid(e, w) || ai_in_range(e, w, RANGE)) { e->sub = 2; return; }
            approach(e);
            return;
        }
        if (--e->timer) {                                         /* $81:98A4: hop */
            if (e->f9c) {
                if (last_frame(e)) { e->f9c--; set_anim(e, 0x18); }
                anim_advance(&e->an);
            }
            return;
        }
        ai_choose_target(e, w);
        if (!target_engaged(w, e)) { pause(e); return; }
        /* here FF2 goes back to the approach when a player is in range */
        if (ai_point_valid(e, w) || !ai_in_range(e, w, RANGE)) { e->sub = 2; return; }
        approach(e);
        return;
    case 10: combo(e, w, 0x0C); return;                           /* $81:9907 */
    case 12: combo(e, w, 0x08); return;                           /* $81:9973 */
    default: grab(e, w); return;                                  /* 14: $81:9995 */
    }
}

/* ---- state 6: backstep ($81:9A9B) ---- */

static void st_back(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: {                                                     /* $81:9AAA: slide back */
        uint16_t v = (uint16_t)(int16_t)(int8_t)data8(0x83EFBEu + e->f9b);
        if (!e->facing) v = (uint16_t)-v;
        e->vxfrac = 0; e->vx = v;
        e->vyfrac = e->vy = 0;
        obj_move(e, w, 0);                                        /* $80:F058 */
        if (++e->f9b >= 0x1C) e->sub = 2;
        return;
    }
    case 2:                                                       /* $81:9AE9 */
        ai_pick_position(e, w);
        ai_set_speed(e, 0, 1, 0xAAAA, 0);
        e->mode = 3;
        e->timer = 0x24;
        e->delay = 6;
        e->sub = 4;
        return;
    case 4:                                                       /* $81:9B14: walk */
        anim_advance(&e->an);
        if (e->delay) e->delay--;
        else if (ai_move_to_point(e, w) == 3) goto stop;
        if (--e->timer) return;
    stop:
        set_anim(e, 0);
        e->timer = 0x1E;
        e->sub = 8;
        return;
    case 6: {                                                     /* $81:9B43: decide */
        uint8_t r;
        ai_face_target(e, w);
        r = (uint8_t)(ff2_random(w) & 0x1F);
        if (r <= e->aggression) { attack(e); return; }
        if (ai_target_moved(e, w)) { e->sub = 2; return; }
        if (!ai_repick_position(e, w)) { e->timer = 0x1E; e->sub = 8; return; }
        e->timer = 0x1E;
        e->sub = ai_set_speed(e, 0xCCCC, 0, 0x8888, 0) ? 8 : 4;   /* BCC on $81:8725's carry */
        return;
    }
    default:                                                      /* $81:9B98: wait */
        if (ai_in_range(e, w, RANGE)) { attack(e); return; }
        if (--e->timer == 0) e->sub = 6;
        return;
    }
}

/* ---- descriptor entries ---- */

void grappler_init(Enemy *e, World *w)
{
    e->variant = e->f04;                                          /* $81:94D5 */
    e->f2c = eng_gfx_alloc(0xF000, 0x9D, e->base);                /* $81:94DB: set $9D:F000 */
    e->f2d = data8(0x83EF27u + e->variant);
    e->reactions = 0x830000u | data16(0x83EEDFu + (uint8_t)(e->variant << 1));
    e->box_table = 0xA0B9;
    e->attack_table = 0xA101;
    e->dmg_table = 0x82EDB1u;
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    w->enemies_active++;
    ai_choose_target(e, w);
    e->state = ST_APPROACH;
    e->sub = 0;
    e->f9a = e->f9b = 0;
    if (w->adc6 == 0x0F) react_enter(e, w, 0x0A);                 /* $80:FAEA */
}

void grappler_remove(Enemy *e, World *w)
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);                                         /* $81:9521 */
}

void grappler_update(Enemy *e, World *w)
{
    if (obj_off_screen(e, w, 0xB0)) { e->flags |= 0x40; return; } /* $80:FB12 */
    if (e->hitstop && --e->hitstop) return;
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;
    case ST_APPROACH: st_approach(e, w); return;
    case ST_ATTACK: st_attack(e, w); return;
    default: st_back(e, w); return;
    }
}

void grappler_was_hit(Enemy *e, World *w, const HitInfo *h)
{
    e->facing = h->direction;
    if ((h->type & 0x7F) < 2 && (e->f9a & 1) && (e->state == ST_BACK || (ff2_random(w) & 1))) {
        uint8_t kind;                                             /* $81:9BE4: guard */
        obj_release(e, w);                                        /* $81:8366 */
        obj_spawn_spark(w, 1, h->spark_x, (uint16_t)(e->y + 1), h->spark_z);   /* $82:9C63 */
        if (player_index(h->attacker) >= 0) kind = player_obj(w, h->attacker)->kind;
        else { Enemy *a = world_enemy(w, h->attacker); kind = a ? a->kind : 0; }
        eng_sound(kind);
        e->state = ST_BACK;
        e->sub = 0;
        e->f9b = 0;
        set_anim(e, 0x14);
        return;
    }
    e->f9a &= (uint8_t)~1;
    thug_was_hit(e, w, h);                                        /* $81:896D */
}

void grappler_reaction_done(Enemy *e, World *w, uint8_t which)
{
    if (which == 0) { approach(e); return; }                      /* table $81:9C18 */
    if (which == 2) {                                             /* $81:9C1C: let go of by a holder */
        if (physics_probe_obj(w->phys, e) != 2) approach(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
