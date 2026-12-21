/*
 * Stage 6's boss, type $0F (descriptor $81:D5CF). It waits on the shrine
 * until the arena's gate has closed ($D612, camera program 62), fades in
 * ($80:8159, palette $28) and leaps down; then it leaps about the arena to
 * points beside its target, kicking in the air when one is near, or follows
 * attack scripts ($83:F53B by $83:F4FB): leaps at the target (sub 4), waits
 * (6), strikes (8, 10), a high jump kick (12) and a dash that slows (14).
 * Below $9A health it also leaps back toward the shrine's steps (state 6).
 * Hits, reactions and the knock-out are the shared boss handlers, but its
 * reactions pass through $81:DF9F: knocked down at zero health after a
 * state 6 leap it falls back off the shrine, breaking wall 9.
 *
 * States (+05): 0 reactions, 2 the entrance, 4 leap about, 6 the leap
 * back, 8 attack scripts, 10 thrown off a player. +7E a timer, +97 the
 * attack script (bank +99), +9B set once it has leapt back (its attacks
 * then leave +65 at 2), +9C / +9D the dash's slowing, +0C the dash's speed.
 */
#include "shrineboss.h"
#include "ai_lib.h"
#include "engine.h"
#include "stomper.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/breakable.h"
#include "../engine/glue.h"
#include "../engine/heading.h"
#include "../engine/physics.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_ENTER 2
#define ST_LEAP 4
#define ST_BACK 6
#define ST_SCRIPT 8
#define ST_THROWN 10
#define STAND 0xBF83               /* animation records, bank $83 */
#define KICK 0xC001
#define STRIKE 0xBFDB
#define DASH 0xC050
#define RANGE 0x50

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }
static uint16_t abs16(uint16_t v) { return (v & 0x8000) ? (uint16_t)(-v) : v; }
static int done(const Enemy *e) { return (anim_record_flags(&e->an) & 0x80) != 0; }
static int in_range(Enemy *e, World *w) { return ai_in_range(e, w, RANGE); }   /* $81:83A5: carry clear */
static void set_w9d(Enemy *e, uint16_t v) { e->f9d = (uint8_t)v; e->f9e = (uint8_t)(v >> 8); }
static uint16_t w9d(const Enemy *e) { return (uint16_t)(e->f9d | (e->f9e << 8)); }

/* the target's flags (+00): bit 5 set while it can be fought */
static uint8_t target_flags(World *w, const Enemy *e)
{
    const PlayerObj *t = player_obj(w, e->target);
    return t->flags;
}

/* $80:8159: palette $28 at brightness $201F (the fade in) */
static void fade(World *w, uint8_t level)
{
    w->scratch_201f = level;
    hook(0x808159, 0x28);
}

void shrineboss_init(Enemy *e, World *w)                             /* +00 $81:D5FF */
{
    e->f2c = eng_gfx_alloc(0xE400, 0xA6, e->base);
    e->f2d = 0x48;
    e->f8e = 1;
    e->box_table = 0xC0D9;
    e->attack_table = 0xC135;
    e->reactions = 0x83F4D5u;
    w->boss = e->base;                                            /* $D73D */
    e->dmg_table = 0x82F791u;                                     /* (the same whether a player is active or not) */
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    ai_boss_health3(e, w);
    ai_choose_target(e, w);                                       /* $81:8502 */
    e->f9b = 0;
    e->state = ST_ENTER;
    e->sub = 0;
}

void shrineboss_remove(Enemy *e, World *w)                           /* +04 $81:D5F3 */
{
    w->lv.d612_lo = 0;
    eng_gfx_free(e->f2c);
}

static void go(Enemy *e, uint8_t state, uint8_t sub) { e->state = state; e->sub = sub; }

/* $81:D78E: leap about, or (below $9A health) leap back */
static void move_about(Enemy *e)
{
    if (e->health < 0x9A) go(e, ST_BACK, 0);
    else go(e, ST_LEAP, 0);
}

static void to_scripts(Enemy *e) { go(e, ST_SCRIPT, 0); }         /* $81:DACA */

/* $81:DD3D / $81:DE80: a fixed script ($83:F54B, $83:F54D): the high kick
 * or the dash */
static void fixed_script(Enemy *e, uint16_t at, uint8_t sub)
{
    e->script_bank = 0x83;
    e->script = (uint16_t)(at + 1);
    e->state = ST_SCRIPT;
    e->sub = sub;
    e->step = 0;
}

/* speed (whole.frac) toward a coordinate, 0 when already on it; the signs
 * come from $81:8725 */
static void toward(uint16_t to, uint16_t from, uint16_t frac, uint16_t whole, uint16_t *vfrac, uint16_t *v)
{
    int16_t d = (int16_t)abs16((uint16_t)(to - from));
    *vfrac = frac; *v = whole;
    if ((int16_t)(d - 1) < 0) { *vfrac = 0; *v = 0; }
}

/* ---- state 2: the entrance ($81:D6A1) ---- */

static void st_enter(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:                                                       /* $81:D6B6: the players' walk-in under way */
        if (w->cutscene & 0x01) e->sub += 2;
        return;
    case 2:                                                       /* $81:D6C1: the gate closed */
        if (w->lv.d612_lo) e->sub += 2;
        return;
    case 4:                                                       /* $81:D6CD */
        anim_start(&e->an, STAND);
        e->facing = 1;
        fade(w, 0x1F);
        e->timer = 0x3C;
        e->sub += 2;
        return;
    case 6:                                                       /* $81:D6F4 */
        if (--e->timer == 0) e->sub += 2;
        return;
    case 8:                                                       /* $81:D6FF */
        anim_start(&e->an, STAND);
        e->timer = 0x1F;
        fade(w, 0x1F);
        e->sub += 2;
        return;
    case 10:                                                      /* $81:D71E: the leap down */
        anim_advance(&e->an);
        if (!done(e)) return;
        e->vxfrac = 0; e->vx = 2;
        e->vyfrac = 0; e->vy = 1;
        e->vzfrac = 0; e->vz = 6;
        e->sub += 2;
        /* fall through */
    case 12:                                                      /* $81:D748 */
        fade(w, e->timer);
        if (!e->timer || --e->timer == 0) e->f2d = 0x28;
        obj_fall(e, w, 0xFFFF);                                   /* $80:F4CA */
        if (e->height && !(e->height & 0x8000)) return;
        e->height = 0;
        obj_land(e, w);                                           /* $80:F4F1 */
        e->sub += 2;
        return;
    default:                                                      /* $81:D78E */
        move_about(e);
        return;
    }
}

/* ---- the leaps (states 4 and 6) ---- */

/* $81:D7EE: a leap to a free point beside the target */
static void leap_to_point(Enemy *e, World *w)
{
    ai_pick_position(e, w);                                       /* $81:8604 */
    toward(e->px, e->x, 0xAAAA, 1, &e->vxfrac, &e->vx);
    toward(e->py, e->y, 0x2AAA, 1, &e->vyfrac, &e->vy);
    e->vzfrac = 0x8000; e->vz = 2;
    ai_aim(e);                                                    /* $81:8725 */
    e->mode = 3;
    anim_start(&e->an, STAND);
    e->sub += 2;
}

static void leap_choose(Enemy *e, World *w)                       /* $81:D7A9 */
{
    ai_choose_target(e, w);
    ai_face_target(e, w);
    if (e->f0a) {
        if (in_range(e, w)) { fixed_script(e, 0xF54A, 0x0C); return; }   /* $81:DD3D */
        if (e->x < 0x180 || e->x > 0x2C0) {
            if (!e->f9b) go(e, ST_BACK, 0x0A);                    /* $81:D958 */
            else fixed_script(e, 0xF54C, 0x0E);                   /* $81:DE80 */
            return;
        }
    }
    if ((uint8_t)(ff2_random(w) & 0x1F) < 3) { fixed_script(e, 0xF54C, 0x0E); return; }
    leap_to_point(e, w);
}

/* $81:D854 (also script sub 4 step 2): crouch until the animation ends */
static int crouch(Enemy *e, World *w)
{
    anim_advance(&e->an);
    if (!done(e)) return 0;
    e->height = 0x10;
    e->mode = 3;
    e->timer = 0;
    obj_overlay_stars(e, w);                                      /* $81:8325 */
    return 1;
}

/* $81:D8E3: in the air, now and then a kick when a player is near */
static void air_kick(Enemy *e, World *w)
{
    if (!e->timer) {
        if (ff2_random(w) & 0x0F) goto advance;
        if (!in_range(e, w)) goto advance;
        anim_start(&e->an, KICK);
        e->kind = 2;
        e->mode = 3;
        e->timer = 0xFF;
    }
    eng_hit_check(e);                                             /* $82:8006 */
advance:
    anim_advance(&e->an);
    obj_overlay_follow(e);                                        /* $81:834A */
}

static void stand_count(Enemy *e, World *w)                       /* $81:D8C6-$81:D8DC */
{
    anim_start(&e->an, STAND);
    e->timer = data8(0x83F4F7u + (ff2_random(w) & 3));
}

static void leap_fly(Enemy *e, World *w)                          /* $81:D878 */
{
    uint8_t r;
    uint16_t probe_y;
    air_kick(e, w);
    r = obj_fall(e, w, 0);
    probe_y = e->y;                                               /* $2023, the probe's depth ($80:F03C) */
    stomper_at_point(e);                                          /* $81:B8BF */
    if (r == 2) return;
    e->y = probe_y;                                               /* $80:F4F1: the depth back from $2023 */
    obj_land(e, w);
    eng_sound(0x05);
    obj_overlay_off(e);                                           /* $81:835F */
    e->mode = 3;
    if (in_range(e, w) || stomper_at_point(e) == 3) { to_scripts(e); return; }
    ai_face_target(e, w);
    stand_count(e, w);
    e->sub += 2;
}

static void leap_wait(Enemy *e, World *w)                         /* $81:D920 */
{
    if (--e->timer) return;
    if (in_range(e, w)) { to_scripts(e); return; }
    e->sub = 0;
}

/* $81:D98A / $81:DA0A: the leap back toward the shrine: a random point
 * ($250 + .., or x $220) at depth $B0 + .., the speed a quarter of the way
 * a frame (the distance x 4 / 256), up 9 */
static void leap_back(Enemy *e, World *w, int fixed_x)
{
    uint16_t r, v, a;
    ai_face_target(e, w);
    r = (uint16_t)(ff2_random(w) & 0x1F);
    r = (uint16_t)(r + (ff2_random(w) & 0x0F));
    if (w->phys) w->phys->push_x = r;                             /* $2021 */
    e->py = (uint16_t)(r + 0xB0);
    v = (uint16_t)((uint16_t)(e->py - e->y) << 2);                /* +20 / +21, the sign in +22 */
    e->vyfrac = (uint16_t)((e->vyfrac & 0x00FF) | (v << 8));
    e->vy = (uint16_t)((v >> 8) | ((v & 0x8000) ? 0xFF00 : 0));
    if (fixed_x) e->px = 0x220;
    else {
        a = (uint16_t)(ff2_random(w) & 0x3F);
        e->px = (uint16_t)(a + r + r + 0x250);
    }
    v = (uint16_t)((uint16_t)(e->px - e->x) << 2);                /* +1C / +1D, the sign in +1E */
    e->vxfrac = (uint16_t)((e->vxfrac & 0x00FF) | (v << 8));
    e->vx = (uint16_t)((v >> 8) | ((v & 0x8000) ? 0xFF00 : 0));
    e->vzfrac = 0; e->vz = 9;
    anim_start(&e->an, STAND);
    e->mode = 0;
    go(e, ST_LEAP, 4);
}

static void st_leap(Enemy *e, World *w)                           /* $81:D781 */
{
    switch (e->sub) {
    case 0: leap_choose(e, w); return;
    case 2: if (crouch(e, w)) e->sub += 2; return;
    case 4: leap_fly(e, w); return;
    default: leap_wait(e, w); return;
    }
}

static void st_back(Enemy *e, World *w)                           /* $81:D93B */
{
    switch (e->sub) {
    case 0: {                                                     /* $81:D963 */
        uint16_t edge = (uint16_t)(((uint16_t)(e->y - 0xB0) << 1) + 0x250);
        e->f9b = 0xFF;
        if (edge > e->x) e->sub = 8;
        else go(e, ST_LEAP, 0);
        return;
    }
    case 2: if (crouch(e, w)) e->sub += 2; return;
    case 4: leap_fly(e, w); return;
    case 6: leap_wait(e, w); return;
    case 8: e->f9b = 0xFF; leap_back(e, w, 0); return;
    default: leap_back(e, w, 1); return;
    }
}

/* ---- state 8: attack scripts ($81:DAB5) ---- */

/* $81:DC4C: the target's place, and the script's next sub-state */
static void next_part(Enemy *e, World *w)
{
    const PlayerObj *t = player_obj(w, e->target);
    e->px = t->x;
    e->py = t->y;
    ai_face_target(e, w);
    e->sub = data8(((uint32_t)e->script_bank << 16) | e->script);
    e->step = 0;
    e->script++;
}

static void pause(Enemy *e) { e->sub = 6; e->step = 0; }          /* $81:DC76 */

static void sc_read(Enemy *e, World *w)                           /* $81:DAF5 */
{
    uint8_t b = data8(((uint32_t)e->script_bank << 16) | e->script);
    if (b == 0xFF) { move_about(e); return; }
    if (b == 0x0E) { e->sub = 0x0E; e->step = 0; return; }       /* $81:DE95 */
    if (in_range(e, w)) { next_part(e, w); return; }
    if (!e->f9b) e->mode = 3;
    e->sub += 2;
    e->step = 0;
}

static void sc_leap(Enemy *e, World *w)                           /* $81:DB26: leap at the target */
{
    uint8_t r;
    switch (e->step) {
    case 0:                                                       /* $81:DB33 */
        if (e->health < 0x9A) { next_part(e, w); return; }
        ai_face_target(e, w);
        if (!ai_script_position(e, w)) { move_about(e); return; } /* $81:86E6 */
        toward(e->px, e->x, 0xAAAA, 1, &e->vxfrac, &e->vx);
        toward(e->py, e->y, 0x2AAA, 1, &e->vyfrac, &e->vy);
        e->vzfrac = 0x8000; e->vz = 2;
        ai_aim(e);
        anim_start(&e->an, STAND);
        e->step += 2;
        return;
    case 2:                                                       /* $81:DBA8 */
        anim_advance(&e->an);
        if (in_range(e, w)) { next_part(e, w); return; }
        if (!done(e)) return;
        e->height = 0x10;
        e->mode = 3;
        e->timer = 0;
        e->step += 2;
        obj_overlay_stars(e, w);
        return;
    case 4:                                                       /* $81:DBDA */
        air_kick(e, w);
        r = obj_fall(e, w, 0);
        if (r == 2) return;
        obj_land(e, w);
        eng_sound(0x05);
        obj_overlay_off(e);
        if (in_range(e, w)) { next_part(e, w); return; }
        if (stomper_at_point(e) == 3) { next_part(e, w); return; }
        stand_count(e, w);
        e->step = 6;
        return;
    default:                                                      /* $81:DC30 */
        anim_advance(&e->an);
        if (--e->timer) return;
        if (in_range(e, w)) { next_part(e, w); return; }
        e->step = 0;
        return;
    }
}

static void sc_wait(Enemy *e, World *w)                           /* $81:DC6D */
{
    if (e->step == 0) {                                           /* $81:DC7F */
        ai_face_target(e, w);
        anim_start(&e->an, STAND);
        e->timer = data8(0x83F556u + (ff2_random(w) & 7));        /* $81:DCC6 */
        e->step += 2;
        return;
    }
    anim_advance(&e->an);                                         /* $81:DC96 */
    if (--e->timer) return;
    if (!(target_flags(w, e) & 0x20)) { move_about(e); return; }
    if (ai_point_valid(e, w) || in_range(e, w)) { e->sub = 2; return; }
    move_about(e);
}

/* $81:DCEC: an attack animation; $81:DD03 until it ends */
static void strike_start(Enemy *e, uint16_t anim)
{
    anim_start(&e->an, anim);
    e->kind = 0x34;
    if (!e->f9b) e->mode = 3;
    e->step += 2;
}

static void sc_strike(Enemy *e, World *w)                         /* $81:DCD4, $81:DD17 */
{
    if (e->step == 0) {
        if (!(target_flags(w, e) & 0x20)) { pause(e); return; }
        strike_start(e, STRIKE);
        return;
    }
    eng_hit_check(e);
    if (done(e)) { pause(e); return; }
    anim_advance(&e->an);
}

static void sc_high_kick(Enemy *e, World *w)                      /* $81:DD34 */
{
    if (e->step == 0) {                                           /* $81:DD59 */
        if (!(target_flags(w, e) & 0x20)) { pause(e); return; }
        e->vxfrac = e->vx = 0;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0xC000; e->vz = 6;
        anim_start(&e->an, KICK);
        e->kind = 2;
        if (!e->f9b) e->mode = 3;
        e->step += 2;
        obj_overlay_stars(e, w);
        return;
    }
    obj_overlay_follow(e);                                        /* $81:DD98 */
    anim_advance(&e->an);
    eng_hit_check(e);
    obj_fall(e, w, 0xFFFF);
    if (!(e->height & 0x8000)) return;
    e->height = 0;
    eng_sound(0x10);
    obj_overlay_off(e);
    move_about(e);
}

/* $81:DE24 / $81:DEE1: head for the script's point beside the target ($81:8719
 * the other side when taken), along the heading from $201F / $2023 */
static void dash_move(Enemy *e, World *w)
{
    if (!ai_script_position(e, w)) {                              /* $81:86E6, carry set */
        uint8_t p = (uint8_t)(data8(0x83DBADu + e->pos) ^ 1);     /* $81:8719 */
        if (!player_at(w, e->target)->occ[p]) ai_set_position(e, w, p);
    }
}

static void dash_heading(Enemy *e, World *w)
{
    e->heading = heading_between(e->x, e->y, (uint16_t)(w->scratch_201f | (w->scratch_2020 << 8)), w->scratch_2023);   /* $81:884B */
    ai_velocity(e);                                               /* $81:88F3 */
    obj_move(e, w, 0);                                            /* $80:F058 */
}

static void sc_dash(Enemy *e, World *w)                           /* $81:DE70 */
{
    switch (e->step) {
    case 0:                                                       /* $81:DE9E */
        ai_face_target(e, w);
        e->speed = 0x02AA;
        anim_start(&e->an, STAND);
        e->kind = 2;
        e->mode = 3;
        e->timer = 0x10;
        e->step += 2;
        return;
    case 2:                                                       /* $81:DEC3 */
        anim_advance(&e->an);
        if (--e->timer) return;
        anim_start(&e->an, DASH);
        e->timer = 0x1E;
        e->step += 2;
        return;
    case 4:                                                       /* $81:DEE1 */
        eng_hit_check(e);
        anim_advance(&e->an);
        dash_move(e, w);
        dash_heading(e, w);
        if (!done(e)) return;
        anim_start(&e->an, KICK);
        set_w9d(e, 0);
        e->mode = 3;
        e->f9c = 0;
        e->step += 2;
        return;
    case 6: {                                                     /* $81:DDF7: slowing */
        eng_hit_check(e);
        anim_advance(&e->an);
        if (!(++e->f9c & 3)) {
            uint16_t s;
            set_w9d(e, (uint16_t)(w9d(e) - 0x40));
            s = (uint16_t)(w9d(e) + e->speed);
            if (s & 0x8000) { e->timer = 0x10; e->step += 2; return; }
            e->speed = s;
        }
        dash_move(e, w);
        w->scratch_201f = (uint8_t)e->px; w->scratch_2020 = (uint8_t)(e->px >> 8);
        w->scratch_2023 = e->py;
        dash_heading(e, w);
        return;
    }
    default:                                                      /* $81:DE4F */
        anim_advance(&e->an);
        if (--e->timer) return;
        move_about(e);
        return;
    }
}

static void st_script(Enemy *e, World *w)                         /* $81:DAB5 */
{
    switch (e->sub) {
    case 0:                                                       /* $81:DAD3 */
        e->script_bank = 0x83;
        e->script = data16(0x83F53Bu + (uint8_t)(data8(0x83F4FBu + (ff2_random(w) & 0x1F)) << 1));
        e->sub += 2;
        return;
    case 2: sc_read(e, w); return;
    case 4: sc_leap(e, w); return;
    case 6: sc_wait(e, w); return;
    case 8: case 10: sc_strike(e, w); return;
    case 12: sc_high_kick(e, w); return;
    default: sc_dash(e, w); return;
    }
}

/* ---- state 10: thrown off a player ($81:DF28) ---- */

static void st_thrown(Enemy *e, World *w)
{
    if (e->sub == 0) {                                            /* $81:DF31 */
        anim_start(&e->an, STAND);
        e->vxfrac = 0x8000;
        e->vx = e->facing ? 2 : 0xFFFD;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0xC000; e->vz = 4;
        obj_overlay_stars(e, w);
        e->sub += 2;
        return;
    }
    anim_advance(&e->an);                                         /* $81:DF71 */
    if (obj_fall(e, w, 0) == 2) { obj_overlay_follow(e); return; }
    obj_land(e, w);
    eng_sound(0x05);
    obj_overlay_off(e);
    move_about(e);
}

/* ---- the reactions ---- */

void shrineboss_reaction(Enemy *e, World *w)                         /* $81:DF9F */
{
    hook(0x81DF9F, 0);
    if (!e->f9b || e->sub != 0x12 || e->health) { react_update(e, w); return; }   /* $80:F79A */
    switch (e->step) {
    case 0:                                                       /* $81:DFC5: knocked off the shrine */
        e->facing = 1;
        anim_start(&e->an, reaction_anim(e, 0x18));
        e->mode = 0;
        e->f34 &= (uint8_t)~0x02;
        e->vxfrac = 0x8000; e->vx = 5;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0; e->vz = 9;
        if (!e->health) eng_sound(reaction_byte(e, 0x1F));        /* $82:B03C */
        w->lv.d612_lo = 0;
        e->timer = 0;
        e->step += 2;
        return;
    case 2: {                                                     /* $81:E007 */
        uint16_t edge = (uint16_t)(((uint16_t)(e->y - 0xB0) << 1) + 0x280);
        if (edge < e->x && !e->timer) {
            e->timer = 0xFF;
            obj_break_wall(w, 0x09);                              /* $81:FA48 */
        }
        anim_advance(&e->an);
        obj_fall(e, w, 0xFFFF);
        if (e->height & 0x8000) e->step += 2;
        return;
    }
    default:                                                      /* $81:E042 */
        e->flags |= 0x40;
        obj_boss_down(e, w);                                      /* $81:82AC */
        obj_award_hit(e, w);                                      /* $80:FABF */
        return;
    }
}

void shrineboss_update(Enemy *e, World *w)                           /* +02 $81:D671 */
{
    if (e->hitstop && --e->hitstop) return;
    switch (e->state) {
    case ST_REACT: shrineboss_reaction(e, w); break;
    case ST_ENTER: st_enter(e, w); break;
    case ST_LEAP: st_leap(e, w); break;
    case ST_BACK: st_back(e, w); break;
    case ST_SCRIPT: st_script(e, w); break;
    default: st_thrown(e, w); break;
    }
    if (e->f9b && e->mode >= 3) e->mode = 2;
}

void shrineboss_reaction_done(Enemy *e, World *w, uint8_t which)     /* +0C $81:E070 */
{
    if (which == 0) { move_about(e); return; }
    if (which == 2) {                                             /* $81:E07B */
        if (physics_probe_obj(w->phys, e) != 2) move_about(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}

void shrineboss_released(Enemy *e)                                   /* $81:E05F */
{
    if (e->height & 0x8000) e->height = 0;
    e->state = ST_THROWN;
    e->sub = 0;
}

uint8_t shrineboss_hold_time(World *w)                               /* $81:E051 */
{
    hook(0x81E051, 0);
    return data8(0x83F55Eu + (ff2_random(w) & 1));
}
