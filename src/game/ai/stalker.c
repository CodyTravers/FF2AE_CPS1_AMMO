/*
 * Stage 1's type $08 enemy (descriptor $81:ACDE): a stand-off fighter. It
 * takes one of four corner points around its target ($83:F2C6, by which side
 * of the target and of the screen it is), waits there while the target looks
 * away, sidesteps to another corner when the target turns to face it, and
 * attacks from a short script ($83:F2D6) when a player comes within $20 px.
 * Hits, reactions and the thrown / knocked-out handlers are the thug's.
 *
 * States (+05): 0 shared reactions, 2 stand off, 4 attack, 6 wait at its
 * spawn point until a player comes near.
 */
#include "stalker.h"
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_STAND 2
#define ST_ATTACK 4
#define ST_WAIT 6
#define RANGE 0x20

/* $81:AD70: animation `which` from the variant's table */
static void set_anim(Enemy *e, uint16_t which)
{
    anim_start(&e->an, data16(0x83F2AEu + (uint16_t)(e->variant * 2 + which)));
}

static void go(Enemy *e, uint8_t state) { e->state = state; e->sub = 0; }
static void stand_off(Enemy *e) { go(e, ST_STAND); }                 /* $81:AE72 */
static void attack(Enemy *e) { go(e, ST_ATTACK); }                   /* $81:B067 */

static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }

/* $81:B022: corner c of the target ($83:F2C6: x, depth offsets) */
static void set_corner(Enemy *e, World *w, uint8_t c)
{
    const PlayerObj *t = target_obj(w, e);
    uint8_t i = (uint8_t)(c << 2);
    e->pos = c;
    e->px = (uint16_t)(t->x + data16(0x83F2C6u + i));
    e->py = (uint16_t)(t->y + data16(0x83F2C8u + i));
}

/* $81:AFEA: the corner on this enemy's depth side, on the target's open side
 * of the screen (by the target's facing in the middle) */
static void pick_corner(Enemy *e, World *w)
{
    const PlayerObj *t = target_obj(w, e);
    uint8_t below = t->y < e->y, side;
    uint16_t sx = (uint16_t)(t->x - w->cam_x);
    w->scratch_201f = below;
    if (sx < 0x30) side = 1;
    else if (sx >= 0xD0) side = 0;
    else side = (uint8_t)(t->facing & 1);
    set_corner(e, w, (uint8_t)(side * 2 + below));
}

static void st_stand(Enemy *e, World *w)
{
    uint8_t r;
    PlayerObj *t;
    switch (e->sub) {
    case 0: {                                                     /* $81:AE7B */
        uint16_t d;
        pick_corner(e, w);
        d = (uint16_t)(e->x - e->px);
        if ((d & 0x8000 ? (uint16_t)-d : d) >= 8) e->facing = e->px < e->x;   /* $81:B042 */
        ai_set_speed(e, 0x8000, 2, 0xC000, 0);
        set_anim(e, 4);
        e->mode = 3;
        e->f9a = 0x40;
        e->sub = 2;
        return;
    }
    case 2:                                                       /* $81:AEBD: walk to it */
        anim_advance(&e->an);
        if (ai_move_to_point(e, w) == 3 || --e->f9a == 0) e->sub = 4;
        return;
    case 4:                                                       /* $81:AED4 */
        ai_face_target(e, w);
        e->f9a = data8(0x83F2C2u + (ff2_random(w) & 3));
        e->f9b = 0x10;
        e->sub = 6;
        return;
    case 6:                                                       /* $81:AEF1: stand off */
        if (ai_in_range(e, w, RANGE)) { attack(e); return; }
        t = target_obj(w, e);
        if (!(t->flags & 0x20)) return;
        ai_face_target(e, w);
        if (!(t->facing ^ e->facing)) {                           /* the target looks away */
            if (--e->f9b) return;
            if ((uint8_t)(ff2_random(w) & 0x1F) < e->aggression) { attack(e); return; }
            e->f9b = 0x10;
            return;
        }
        if (--e->f9a) return;
        if ((uint8_t)((uint8_t)t->y - (uint8_t)e->y + 0x10) < 0x20 || (ff2_random(w) & 1)) {
            e->sub = 8;
            set_corner(e, w, (uint8_t)(e->pos ^ 1));              /* the other depth side */
        } else {
            e->sub = 12;
            set_corner(e, w, (uint8_t)(e->pos ^ 2));              /* the other x side */
        }
        return;
    case 8:                                                       /* $81:AF5D */
        ai_set_speed(e, 0, 0, 0xC000, 0);
        e->mode = 3;
        e->f9a = 0x40;
        e->sub = 10;
        return;
    case 10:                                                      /* $81:AF7D: sidestep in depth */
        anim_advance(&e->an);
        r = ai_move_to_point(e, w);
        if (r & 2) { e->sub = 4; return; }
        if (ai_in_range(e, w, RANGE)) { attack(e); return; }
        if (--e->f9a == 0) e->sub = 4;
        return;
    case 12:                                                      /* $81:AFA2 */
        ai_set_speed(e, 0x8000, 2, 0, 0);
        e->mode = 3;
        e->f9a = 0x40;
        e->sub = 14;
        return;
    default:                                                      /* $81:AFC5: across */
        anim_advance(&e->an);
        r = ai_move_to_point(e, w);
        if (r & 1) { e->sub = 4; return; }
        if (ai_in_range(e, w, RANGE)) { attack(e); return; }
        if (--e->f9a == 0) e->sub = 4;
        return;
    }
}

static uint8_t script_byte(const Enemy *e)
{
    return data8(((uint32_t)e->script_bank << 16) | e->script);
}

/* $81:B0EF: close enough for the next script step? */
static void next_step(Enemy *e, World *w)
{
    PlayerObj *t = target_obj(w, e);
    uint8_t b;
    if (!(t->flags & 0x20)) { stand_off(e); return; }
    if ((uint16_t)(t->x - e->x + 0x28) >= 0x50) { stand_off(e); return; }
    if ((uint16_t)(t->y - e->y + 0x0C) >= 0x18) { stand_off(e); return; }
    b = script_byte(e);
    if (b == 0xFF) { stand_off(e); return; }
    e->sub = b;
    e->script++;
    ai_face_target(e, w);
}

static void swing(Enemy *e)                                       /* $81:B176, $81:B19E */
{
    eng_hit_check(e);
    if (anim_last_frame(&e->an)) { e->sub = 4; return; }
    anim_advance(&e->an);
}

static void st_attack(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:B070 */
        e->script = data16(0x83F2D6u + (ff2_random(w) & 2));
        e->script_bank = 0x83;
        e->mode = 3;
        e->pos = target_obj(w, e)->x >= e->x ? 6 : 7;
        if (!ai_script_position(e, w)) { next_step(e, w); return; }
        ai_set_speed(e, 0x8000, 1, 0, 1);
        e->f9a = 0x40;
        e->sub = 2;
        return;
    case 2:                                                       /* $81:B0C2: close in */
        anim_advance(&e->an);
        if (ai_move_to_point(e, w) == 3 || --e->f9a == 0) { next_step(e, w); return; }
        if (!(e->f9a & 3)) {
            if (!ai_point_valid(e, w)) stand_off(e);
            return;
        }
        if (ai_in_range(e, w, RANGE)) next_step(e, w);
        return;
    case 4:                                                       /* $81:B141: pause */
        set_anim(e, 4);
        e->f9a = data8(0x83DB51u + (ff2_random(w) & 0x1F));        /* $81:8389 */
        e->mode = 3;
        e->sub = 6;
        return;
    case 6:                                                       /* $81:B158 */
        if (--e->f9a == 0) next_step(e, w);
        return;
    case 8:                                                       /* $81:B15F */
        set_anim(e, 8);
        e->kind = 0x36;
        e->mode = 3;
        e->sub = 10;
        return;
    case 10: swing(e); return;
    case 12:                                                      /* $81:B187 */
        set_anim(e, 0x0C);
        e->kind = 2;
        e->mode = 3;
        e->sub = 14;
        return;
    default: swing(e); return;
    }
}

static void st_wait(Enemy *e, World *w)                           /* $81:AE2B */
{
    if (e->sub == 0) {
        set_anim(e, 0x10);
        e->mode = 3;
        e->timer = 0xF0;
        e->sub = 2;
        return;
    }
    if (--e->timer == 0) { stand_off(e); return; }
    if (ai_player_near(e, w, 0x40)) stand_off(e);
}

void stalker_init(Enemy *e, World *w)
{
    e->f2c = eng_gfx_alloc(0xBE00, 0xA0, e->base);                /* $81:AD32: set $A0:BE00 */
    e->variant = (uint8_t)(e->f04 & 0x0F);
    e->f2d = data8(0x83F2ABu + e->variant);
    e->reactions = 0x830000u | data16(0x83F23Fu + (uint8_t)(e->variant << 1));
    e->box_table = 0xAF2F;
    e->attack_table = 0xAF5F;
    ai_choose_target(e, w);
    w->enemies_active++;
    e->dmg_table = 0x82F111u;
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    if (w->adc6 == 0x0F) { react_enter(e, w, 0x0A); return; }    /* $80:FAEA */
    switch (e->f04 & 0xF0) {
    case 0: e->state = ST_STAND; break;
    case 0x10: e->state = ST_WAIT; break;
    default: e->state = ST_WAIT; e->facing++; break;
    }
    e->sub = 0;
}

void stalker_remove(Enemy *e, World *w)
{
    eng_gfx_free(e->f2c);                                         /* $81:AD67 */
    w->enemies_active--;
}

void stalker_update(Enemy *e, World *w)
{
    if (obj_off_screen(e, w, 0xB0)) { e->flags |= 0x40; return; } /* $80:FB12 */
    if (e->hitstop && --e->hitstop) return;
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;
    case ST_STAND: st_stand(e, w); return;
    case ST_ATTACK: st_attack(e, w); return;
    default: st_wait(e, w); return;
    }
}

void stalker_reaction_done(Enemy *e, World *w, uint8_t which)
{
    if (which == 0) { stand_off(e); return; }                     /* table $81:B1B6 */
    if (which == 2) {                                             /* $81:B1BA: let go of by a holder */
        if (physics_probe_obj(w->phys, e) != 2) stand_off(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}
