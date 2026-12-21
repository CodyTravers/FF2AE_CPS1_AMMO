/*
 * Stage 5's boss, type $0E (descriptor $81:CB00), and the charges it drops
 * (type $1C, descriptor $81:EA6C).
 *
 * The boss (sub-type 0) brings two afterimages with it: the same type with
 * sub-types 1 and 2, linked in a ring through +9A (boss -> 2 -> 1 -> boss).
 * Every 8 frames of a walk, a leap or a dash the boss sets +9E; the
 * afterimage linked to it then takes its position, animation and facing and
 * shows for 8 frames, then passes the pose on to the next. They go when the
 * boss's health is 0.
 *
 * The boss leaps down from the balustrade (height $38) at the start, walks
 * to surround positions near its target and, when the target is away or at
 * random, runs one-step attack scripts ($83:F497; above $90 health from
 * $83:F457, else $83:F477): 8 a kick, 10 a grab and throw, 12 a leap off the
 * wall, 14 a leap onto the balustrade and a dive at the target, 16 three
 * charges thrown ahead, 18 a run along the balustrade dropping charges.
 *
 * States (+05): 0 shared reactions, 2 the entrance, 4 move about, 6 attack.
 * +7E a timer, +7F the afterimage pulse (or a counter), +80 a counter or the
 * dive's x, +97 the script (bank +99), +9A the afterimage ring, +9D the
 * afterimage's time shown, +9E the pose handed on.
 *
 * The charge (type $1C) flies at its target with a random offset, bounces,
 * wanders for 120 frames, then bursts (it hurts while the burst plays unless
 * the boss is down).
 */
#include "acrobat.h"
#include "ai_lib.h"
#include "engine.h"
#include "thug.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../player/player.h"

#define ST_REACT 0
#define ST_ENTER 2
#define ST_MOVE 4
#define ST_ATTACK 6
#define STAND 0xBD23           /* animation records, bank $83 */
#define LEAP 0xBD96
#define DIVE 0xBDA9

static inline __attribute__((always_inline)) void hook(uint32_t pc) { ENG_TRACE(pc, 0); }
static PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }
static int engaged(World *w, const Enemy *e) { return (target_obj(w, e)->flags & 0x20) != 0; }

/* d (a shifted difference) into +1C/+1D (or +20/+21), its sign into +1E (+22):
 * the fraction's low byte stays */
static void set_speed(uint16_t *frac, uint16_t *whole, uint16_t d)
{
    *frac = (uint16_t)((*frac & 0xFF) | (d << 8));
    *whole = (uint16_t)((d >> 8) | ((d & 0x8000) ? 0xFF00 : 0));
}

/* ---- init, removal ---- */

void acrobat_init(Enemy *e, World *w)                             /* +00 $81:CB30 */
{
    uint8_t k;
    e->f2c = eng_gfx_alloc(0x8600, 0xA6, e->base);
    e->f2d = e->f04 == 0 ? 0x2A : e->f04 == 1 ? 0x34 : 0x36;
    e->box_table = 0xBE2D;
    e->attack_table = 0xBE81;
    e->reactions = 0x83F435u;
    if (e->f04 == 0) w->boss = e->base;                           /* $D73D */
    e->dmg_table = 0x82F6B1u;                                     /* (the same whether a player is active or not) */
    e->health_max = e->health = e->prev_health =                  /* $81:8956 */
        data16((e->dmg_table + (uint16_t)(e->f7b * 2)) & 0xFFFFFFu);
    if (e->f04 == 0) ai_boss_health3(e, w);                       /* the boss, not its afterimages */
    w->enemies_active++;
    ai_choose_target(e, w);                                       /* $81:8502 */
    e->height = 0x38;
    if (e->f04 == 0) {
        /* the afterimages, sub-types 1 and 2, linked in a ring through +9A */
        e->f9a = (uint8_t)e->base; e->f9b = (uint8_t)(e->base >> 8);
        for (k = 1; k <= 2; k++) {
            Enemy *n;
            uint16_t was = (uint16_t)(e->f9a | (e->f9b << 8));
            e->timer = k;
            w->scratch_201f = (uint8_t)e->x; w->scratch_2020 = (uint8_t)(e->x >> 8);
            if (w->phys) w->phys->push_x = e->y;                  /* $2021 */
            w->scratch_2023 = e->height;
            w->scratch_2027 = (uint16_t)(e->type | (k << 8));
            n = obj_spawn(w, e->type, k, 0, e->x, e->y, e->height);   /* $80:F35F */
            if (!n) { glue_unported = __LINE__; return; }
            e->f9a = (uint8_t)n->base; e->f9b = (uint8_t)(n->base >> 8);
            n->f9a = (uint8_t)was; n->f9b = (uint8_t)(was >> 8);
            n->f9c = 0;
            n->f9e = 0;
            n->f9d = 0;
        }
        e->timer = 3;
    }
    e->f9e = 0;
    e->state = ST_ENTER;
    e->sub = 0;
}

void acrobat_remove(Enemy *e, World *w)                           /* +04 $81:CB24 */
{
    w->enemies_active--;
    eng_gfx_free(e->f2c);
}

/* ---- shared steps ---- */

static void to_move(Enemy *e) { e->state = ST_MOVE; e->sub = 0; }            /* $81:CD09 */
static void to_attack(Enemy *e) { e->state = ST_ATTACK; e->sub = 0; }        /* $81:CE18 */
static void to_pause(Enemy *e) { e->sub = 6; e->step = 0; }                  /* $81:CF29 */

/* every 8 frames the pose goes to the afterimages, with a sound (0: none) */
static void pulse(Enemy *e, uint8_t sound)
{
    if (--e->delay) return;
    e->f9e = 0xFF;
    e->delay = 8;
    if (sound) eng_sound(sound);
}

static void walk_speed(Enemy *e) { e->vxfrac = 0; e->vx = 4; e->vyfrac = 0; e->vy = 2; }

/* $81:D45E: a leap's frame: the pulse (sound 3), the shadow follows, the fall */
static uint8_t leap_frame(Enemy *e, World *w)
{
    anim_advance(&e->an);                                         /* $82:E067 */
    pulse(e, 0x03);
    obj_overlay_follow(e);                                        /* $81:834A */
    return obj_fall(e, w, 0);                                     /* $80:F4CA */
}

/* $81:D1B0: a dive's frame: hits, the pulse (no sound), the shadow, the fall */
static uint8_t dive_frame(Enemy *e, World *w)
{
    eng_hit_check(e);                                             /* $82:8006 */
    pulse(e, 0);
    obj_overlay_follow(e);
    return obj_fall(e, w, 0);
}

/* $81:D517: a run's frame (pulse with sound $10) */
static void run_frame(Enemy *e, World *w)
{
    anim_advance(&e->an);
    pulse(e, 0x10);
    obj_move(e, w, 0);                                            /* $80:F058 */
}

/* landed: the sound, the shadow off, move about */
static void landed(Enemy *e, World *w)
{
    obj_land(e, w);                                               /* $80:F4F1 */
    eng_sound(0x05);
    e->f34 &= (uint8_t)~0x02;
    to_move(e);
}

/* a charge (type $1C) $28 px ahead at height z, or at the boss's own x when
 * the stage pushes back there; the spawn's level byte is $2029, which the
 * stage probe leaves */
static void throw_charge(Enemy *e, World *w, uint16_t z)
{
    uint16_t x = (uint16_t)(e->x + (e->facing ? 0xFFD8 : 0x0028));
    w->scratch_201f = (uint8_t)x; w->scratch_2020 = (uint8_t)(x >> 8);
    w->scratch_2023 = e->y;
    w->scratch_2027 = z;
    if (physics_probe(w->phys, x, e->y, z) == 1) {                /* $80:E9DE, $D72D = $FFFF */
        x = e->x;
        w->scratch_201f = (uint8_t)x; w->scratch_2020 = (uint8_t)(x >> 8);
    }
    w->phys->flags |= 0xFFF0;
    w->phys->push_x = e->y;                                       /* $2021 */
    w->scratch_2023 = z;
    w->scratch_2027 = (uint16_t)((w->scratch_2027 & 0xFF00) | 0x1C);
    obj_spawn(w, 0x1C, (uint8_t)(w->scratch_2027 >> 8), (uint8_t)w->phys->h1, x, e->y, z);   /* $80:F35F */
}

/* ---- the afterimages (sub-types 1, 2: $81:CC90) ---- */

static void afterimage(Enemy *e, World *w)
{
    Enemy *boss = world_enemy(w, w->boss), *link;
    if (!boss || !boss->health) { e->flags |= 0x40; return; }
    link = world_enemy(w, (uint16_t)(e->f9a | (e->f9b << 8)));
    if (!link) { glue_unported = __LINE__; return; }
    if (link->f9e) {
        link->f9e = 0;
        e->x = link->x; e->y = link->y; e->height = link->height;
        anim_start(&e->an, link->an.ptr);
        e->facing = link->facing;
        e->f9d = 8;
    }
    if (e->f9d) {
        if (--e->f9d) { e->f34 |= 0x01; return; }
        if (e->f04 != 2) e->f9e = 0xFF;
    }
    e->f34 &= (uint8_t)~0x01;
}

/* ---- state 2: the entrance ($81:CC35) ---- */

static void st_enter(Enemy *e, World *w)
{
    if (e->sub == 0) {                                            /* $81:CC3E (every frame) */
        anim_start(&e->an, STAND);
        e->facing = 1;
    }
    if ((uint16_t)(w->cam_x + 0xF0) < e->x) return;               /* $81:CC4D */
    e->vxfrac = e->vx = 0;
    e->vyfrac = 0x8000; e->vy = 0;
    e->vzfrac = 0x4000; e->vz = 7;
    anim_start(&e->an, LEAP);
    e->mode = 0;
    obj_overlay_stars(e, w);                                      /* $81:8325 */
    e->state = ST_ATTACK;
    e->sub = 0x12;
    e->step = 0x0C;
}

/* ---- state 4: move about ($81:CCFC) ---- */

static void walk_go(Enemy *e)
{
    e->timer = 0x3C;
    e->delay = 1;
}

static void st_move(Enemy *e, World *w)
{
    uint8_t r;
    switch (e->sub) {
    case 0:                                                       /* $81:CD12 */
        ai_choose_target(e, w);
        ai_face_target(e, w);                                     /* $81:84F0 */
        ai_pick_position(e, w);                                   /* $81:8604 */
        walk_speed(e);
        ai_aim(e);                                                /* $81:8725 */
        e->mode = 3;
        anim_start(&e->an, STAND);
        walk_go(e);
        e->sub = 2;
        return;
    case 2:                                                       /* $81:CD50 */
        anim_advance(&e->an);
        if (ai_move_to_point(e, w) == 3) { e->sub = 4; return; }  /* $81:8752 */
        if (ai_in_range(e, w, 0x50)) { to_attack(e); return; }    /* $81:83A5 */
        pulse(e, 0x10);
        if (--e->timer == 0) e->sub = 4;
        return;
    case 4:                                                       /* $81:CD89 */
        ai_face_target(e, w);
        r = (uint8_t)(ff2_random(w) & 0x1F);
        if (r <= e->aggression) { to_attack(e); return; }
        if (ai_target_moved(e, w)) { e->sub = 0; return; }        /* $81:86C2 */
        if (!ai_repick_position(e, w)) {                          /* $81:867D: taken */
            e->timer = 0x1E;
            e->sub = 6;
            return;
        }
        anim_start(&e->an, STAND);
        walk_speed(e);
        ai_aim(e);
        walk_go(e);
        e->sub = 2;
        return;
    default:                                                      /* 6: $81:CDE9 */
        if (ai_in_range(e, w, 0x50)) { to_attack(e); return; }
        if (--e->timer == 0) e->sub = 4;
        return;
    }
}

/* ---- state 6: attack scripts ($81:CDFF) ---- */

static uint8_t script_byte(const Enemy *e) { return data8(((uint32_t)e->script_bank << 16) | e->script); }

static void script_next(Enemy *e, World *w)                       /* $81:CF0B */
{
    ai_face_target(e, w);
    e->state = ST_ATTACK;
    e->sub = script_byte(e);
    e->step = 0;
    e->script++;
}

static void st_pick(Enemy *e, World *w)                           /* 0: $81:CE21 */
{
    uint8_t k;
    if (e->health > 0x90) k = data8(0x83F457u + (ff2_random(w) & 0x1F));
    else k = data8(0x83F477u + (ff2_random(w) & 0x1F));
    e->script_bank = 0x83;
    e->script = data16(0x83F497u + (uint16_t)(k * 2));
    e->sub = 2;
}

static void st_step(Enemy *e, World *w)                           /* 2: $81:CE5D */
{
    uint8_t b = script_byte(e);
    if (b == 0xFF) { to_move(e); return; }
    if (b != 0x08 && b != 0x0A) { script_next(e, w); return; }
    ai_face_target(e, w);                                         /* the kick and the grab walk up first */
    if (!ai_script_position(e, w)) { to_move(e); return; }       /* $81:86E6: taken */
    walk_speed(e);
    ai_aim(e);
    anim_start(&e->an, STAND);
    e->mode = 3;
    walk_go(e);
    e->sub = 4;
}

static void st_close_in(Enemy *e, World *w)                       /* 4: $81:CEAE */
{
    if (ai_in_range(e, w, script_byte(e) == 0x0A ? 0x30 : 0x50)) { script_next(e, w); return; }
    anim_advance(&e->an);
    if (ai_move_to_point(e, w) == 3) {                            /* $81:CEF1 */
        if (!ai_point_valid(e, w)) { to_move(e); return; }        /* $81:8797 */
        ai_face_target(e, w);
        e->sub = script_byte(e);
        e->step = 0;
        e->script++;
        return;
    }
    pulse(e, 0x10);
    if (--e->timer == 0) to_move(e);
}

static void st_pause(Enemy *e, World *w)                          /* 6: $81:CF20 */
{
    if (e->step == 0) {                                           /* $81:CF32 */
        ai_face_target(e, w);
        anim_start(&e->an, STAND);
        e->timer = data8(0x83F4B5u + (ff2_random(w) & 0x1F));
        e->step = 2;
        return;
    }
    if (--e->timer) return;                                       /* $81:CF53 */
    if (!engaged(w, e)) { to_move(e); return; }
    if (!ai_point_valid(e, w) && !ai_in_range(e, w, 0x50)) { to_move(e); return; }
    e->sub = 2;
}

static void st_kick(Enemy *e, World *w)                           /* 8: $81:CF7F */
{
    if (e->step == 0) {                                           /* $81:CF88 */
        if (!engaged(w, e)) { to_pause(e); return; }
        anim_start(&e->an, 0xBD87);
        eng_sound(0x03);
        e->kind = 1;
        e->mode = 3;
        e->step = 2;
        return;
    }
    eng_hit_check(e);                                             /* $81:CFB2 */
    if (anim_record_flags(&e->an) & 0x80) { to_pause(e); return; }
    anim_advance(&e->an);
}

/* $82:BF05: the target can be grabbed (engageable, not invulnerable, +65 >= 3,
 * below 4 px) */
static int can_grab(World *w, const Enemy *e)
{
    const PlayerObj *p = target_obj(w, e);
    return (p->flags & 0x20) && !p->invuln && p->mode >= 3 && (uint8_t)p->height < 4;
}

static void st_throw(Enemy *e, World *w)                          /* 10: $81:CFC6 */
{
    PlayerObj *p;
    HitInfo h;
    switch (e->step) {
    case 0:                                                       /* $81:CFD3 */
        if (!can_grab(w, e)) { to_pause(e); return; }
        e->held_by = e->target;
        p = player_obj(w, e->held_by);
        player_held(p, w, 0x90, e->base);                         /* $82:A61A, $82:A63D */
        p->xfrac = 0xFFEC;
        p->yfrac = 0xFFFF;
        p->hfrac = 0x0004;
        hook(0x80F52E);
        p->facing = e->facing;                                    /* $80:F52E */
        e->mode = 2;
        anim_start(&e->an, 0xBDB4);
        e->step = 2;
        return;
    case 2:                                                       /* $81:D01A */
        anim_advance(&e->an);
        if (!(anim_record_flags(&e->an) & 0xF0)) return;
        p = player_obj(w, e->held_by);
        hit_clear(&h);                                            /* $82:9C13: damage index 1 */
        h.index = 1;
        h.mode = 0;
        p->hit_by = e->base;
        obj_stats(w, e->base, &h.att_table, &h.att_level);
        health_take(&p->health, hit_damage(p->defence, &h));
        player_knock(p, 5);                                       /* $82:A78E */
        if (p->facing) { p->vxfrac = 0x4000; p->vx = 0xFFFC; }
        else { p->vxfrac = 0xC000; p->vx = 3; }
        p->vyfrac = p->vy = 0;
        p->vzfrac = 0xC000; p->vz = 3;
        hook(0x80F660);                                           /* $80:F660: placed out from the boss */
        obj_place_held(w, e->x, e->y, e->height, e->facing, p->xfrac, p->hfrac, &p->x, &p->y, &p->height);
        e->held_by = 0;
        e->step = 4;
        return;
    default:                                                      /* 4: $81:D084 */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) to_pause(e);
        return;
    }
}

/* the leap's speed toward (x, y): (dx, dy) x 8 / 256 px a frame */
static void leap_at(Enemy *e, uint16_t x, uint16_t y, int shift)
{
    set_speed(&e->vxfrac, &e->vx, (uint16_t)((uint16_t)(x - e->x) << shift));
    set_speed(&e->vyfrac, &e->vy, (uint16_t)((uint16_t)(y - e->y) << shift));
}

static void st_wall(Enemy *e, World *w)                           /* 12: $81:D094, a leap off the wall */
{
    switch (e->step) {
    case 0: {                                                     /* $81:D0A1 */
        uint16_t a, sx;
        uint8_t face = 1;
        if (!engaged(w, e)) { to_move(e); return; }
        a = (uint16_t)(e->x - 0x1E8);
        if (!(a & 0x8000)) { a = (uint16_t)~a; face = 0; }
        if (a != 0xFFE0 && !((uint16_t)(a - 0xFFE0) & 0x8000)) { to_move(e); return; }   /* within $20 of $1E8 */
        e->facing = face;
        sx = (uint16_t)((uint16_t)(a + 0xC0) << 3);
        if (face) sx = (uint16_t)~sx;
        e->vxfrac = (uint16_t)((e->vxfrac & 0xFF) | (sx << 8));
        e->vx = (uint16_t)((sx >> 8) | (face ? 0xFF00 : 0));
        e->vyfrac &= 0x00FF; e->vy = 0;
        e->vzfrac = 0x4000; e->vz = 7;
        anim_start(&e->an, LEAP);
        e->mode = 3;
        e->delay = 1;
        e->step = 2;
        obj_overlay_stars(e, w);
        return;
    }
    case 2:                                                       /* $81:D10E */
        if (leap_frame(e, w) != 2) { obj_land(e, w); to_move(e); return; }
        if (!(e->vz & 0x8000) || w->phys->pushed != 1) return;   /* falling against the wall */
        anim_start(&e->an, DIVE);
        e->timer = 0x0A;
        e->step = 4;
        obj_overlay_stars(e, w);
        return;
    case 4: {                                                     /* $81:D145 */
        const PlayerObj *t;
        obj_overlay_follow(e);
        if (--e->timer) return;
        ai_face_target(e, w);
        t = target_obj(w, e);
        leap_at(e, t->x, t->y, 3);
        e->vzfrac = 0; e->vz = 2;
        e->kind = 2;
        e->delay = 1;
        e->step = 6;
        return;
    }
    default:                                                      /* 6: $81:D191 */
        if (dive_frame(e, w) == 2) return;
        landed(e, w);
        return;
    }
}

/* steps 0 and 2 of scripts 14 and 18: a leap onto the balustrade's middle */
static int balustrade(Enemy *e, World *w)
{
    if (e->step == 0) {                                           /* $81:D3AE */
        uint16_t tx = e->x;
        if (!engaged(w, e)) { to_move(e); return 1; }
        if (tx < 0x190) tx = 0x190;
        else if (tx > 0x230) tx = 0x230;
        leap_at(e, tx, 0xA0, 3);
        e->vzfrac = 0; e->vz = 7;
        anim_start(&e->an, LEAP);
        e->mode = 3;
        e->delay = 1;
        e->step = 2;
        obj_overlay_stars(e, w);
        return 1;
    }
    if (e->step == 2) {                                           /* $81:D417 */
        leap_frame(e, w);
        if (!(e->vz & 0x8000)) return 1;
        e->mode = 0;
        if (e->height != 0x38 && !((uint16_t)(e->height - 0x38) & 0x8000)) return 1;
        e->height = 0x38;
        ai_face_target(e, w);
        anim_start(&e->an, STAND);
        eng_sound(0x05);
        e->mode = 0;
        e->timer = 0x0A;
        e->f34 &= (uint8_t)~0x02;
        e->step = 4;
        return 1;
    }
    return 0;
}

static void run_speed(Enemy *e)
{
    e->vxfrac = 0; e->vx = e->facing ? 0xFFFC : 4;
    e->vyfrac = 0; e->vy = 0;
}

static void st_dive(Enemy *e, World *w)                           /* 14: $81:D1D0, the dive from the balustrade */
{
    if (balustrade(e, w)) return;
    switch (e->step) {
    case 4: {                                                     /* $81:D1E1 */
        uint16_t tx;
        if (--e->timer) return;
        ai_face_target(e, w);
        tx = target_obj(w, e)->x;
        e->f80 = (uint8_t)tx; e->f81 = (uint8_t)(tx >> 8);
        run_speed(e);
        e->delay = 1;
        e->step = 6;
        return;
    }
    case 6: {                                                     /* $81:D216: run until above the target */
        const PlayerObj *t;
        run_frame(e, w);
        if (w->phys->pushed != 1) {
            uint16_t d = (uint16_t)(e->x - (uint16_t)(e->f80 | (e->f81 << 8)));
            if (d & 0x8000) d = (uint16_t)~d;
            if (d != 8 && !((uint16_t)(d - 8) & 0x8000)) return;
        }
        t = target_obj(w, e);
        leap_at(e, t->x, t->y, 2);
        e->vzfrac = 0x4000; e->vz = 7;
        anim_start(&e->an, LEAP);
        e->step = 8;
        obj_overlay_stars(e, w);
        return;
    }
    case 8:                                                       /* $81:D279 */
        leap_frame(e, w);
        if (!(e->vz & 0x8000)) return;
        anim_start(&e->an, DIVE);
        e->kind = 2;
        e->mode = 3;
        e->step = 10;
        obj_overlay_stars(e, w);
        return;
    default:                                                      /* 10: $81:D29C */
        if (dive_frame(e, w) == 2) return;
        landed(e, w);
        return;
    }
}

static void st_charges(Enemy *e, World *w)                        /* 16: $81:D2BB, three charges thrown */
{
    switch (e->step) {
    case 0:                                                       /* $81:D2C8 */
        if (!engaged(w, e)) { to_pause(e); return; }
        anim_start(&e->an, STAND);
        e->mode = 3;
        e->timer = 4;
        e->delay = 8;
        e->step = 2;
        return;
    case 2:                                                       /* $81:D2F1 */
        if (--e->delay) return;
        if (ai_in_range(e, w, 0x50)) { e->sub = 0x12; e->step = 0; return; }    /* $81:D3A5: too close */
        anim_start(&e->an, 0xBD7C);
        throw_charge(e, w, 0x36);
        e->delay = 8;
        e->step = 4;
        return;
    case 4:                                                       /* $81:D367 */
        if (--e->delay == 0) e->step = 6;
        return;
    default:                                                      /* 6: $81:D372 */
        if (--e->timer == 0) { to_move(e); return; }
        anim_start(&e->an, STAND);
        e->delay = 8;
        e->step = 2;
        return;
    }
}

static void st_run(Enemy *e, World *w)                            /* 18: $81:D392, charges dropped along the balustrade */
{
    if (balustrade(e, w)) return;
    switch (e->step) {
    case 4:                                                       /* $81:D484 */
        if (--e->timer) return;
        run_speed(e);
        e->timer = 4;
        e->f80 = 1;
        e->delay = 1;
        e->step = 6;
        return;
    case 6:                                                       /* $81:D4B5 */
        run_frame(e, w);
        if (--e->f80) return;
        throw_charge(e, w, 0x6E);
        e->f80 = 8;
        e->step = 8;
        return;
    case 8:                                                       /* $81:D539 */
        run_frame(e, w);
        if (--e->f80 == 0) e->step = 10;
        return;
    case 10:                                                      /* $81:D547 */
        run_frame(e, w);
        if (--e->timer) { e->f80 = 8; e->step = 6; return; }
        e->vxfrac = e->vx = 0;
        e->vyfrac = 0x8000; e->vy = 0;
        e->vzfrac = 0x4000; e->vz = 7;
        anim_start(&e->an, LEAP);
        e->step = 12;
        obj_overlay_stars(e, w);
        return;
    default:                                                      /* 12: $81:D587, down (also the entrance) */
        if (e->vz & 0x8000) e->mode = 3;
        if (leap_frame(e, w) == 2) return;
        landed(e, w);
        return;
    }
}

static void st_attack(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0: st_pick(e, w); return;
    case 2: st_step(e, w); return;
    case 4: st_close_in(e, w); return;
    case 6: st_pause(e, w); return;
    case 8: st_kick(e, w); return;
    case 10: st_throw(e, w); return;
    case 12: st_wall(e, w); return;
    case 14: st_dive(e, w); return;
    case 16: st_charges(e, w); return;
    case 18: st_run(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

void acrobat_update(Enemy *e, World *w)                           /* +02 $81:CC0D */
{
    if (e->f04) { afterimage(e, w); return; }
    if (e->hitstop && --e->hitstop) return;
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;                    /* $80:F79A */
    case ST_ENTER: st_enter(e, w); return;
    case ST_MOVE: st_move(e, w); return;
    case ST_ATTACK: st_attack(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

void acrobat_reaction_done(Enemy *e, World *w, uint8_t which)     /* +0C $81:D5B2 */
{
    if (which == 0) { to_move(e); return; }
    if (which == 2) {                                             /* $81:D5BD */
        if (physics_probe_obj(w->phys, e) != 2) to_move(e);
        else react_enter(e, w, 0x0C);
        return;
    }
    glue_unported = __LINE__;
}

/* ---- type $1C: the charge ---- */

void blast_init(Enemy *e, World *w)                               /* +00 $82:DC32 */
{
    e->reactions = 0x82FD58u;                                     /* $82:DA92 */
    e->dmg_table = 0x82F871u;
    e->health_max = e->health = e->prev_health = 0xFFFF;
    e->box_table = 0xCA37;
    e->attack_table = 0xCA8B;
    e->f2c = w->overlay_pal;
    e->f2d = 0x2A;
    ai_choose_target(e, w);                                       /* $81:8502 */
    e->script &= 0xFF00;                                          /* +97 */
    e->state = 0;
    e->sub = 0;
}

/* a random offset of -16..12 px ((random & $1C) - $10) */
static uint16_t offset16(World *w) { return (uint16_t)((ff2_random(w) & 0x1C) - 0x10); }

void blast_update(Enemy *e, World *w)                             /* +02 $82:DC51 */
{
    switch (e->state) {
    case 0:
        switch (e->sub) {
        case 0: {                                                 /* $82:DC6E: at the target, off by a little */
            const PlayerObj *t;
            uint16_t ox = offset16(w), oy = offset16(w);
            e->timer = (uint8_t)ox; e->delay = (uint8_t)(ox >> 8);
            e->f80 = (uint8_t)oy; e->f81 = (uint8_t)(oy >> 8);
            t = target_obj(w, e);
            set_speed(&e->vxfrac, &e->vx, (uint16_t)((uint16_t)(t->x - e->x + ox) << 3));
            set_speed(&e->vyfrac, &e->vy, (uint16_t)((uint16_t)(t->y - e->y + oy) << 2));
            e->vzfrac = 0; e->vz = 4;
            anim_start(&e->an, 0xC58B);
            e->sub = 2;
            return;
        }
        case 2:                                                   /* $82:DCCE: the first landing bounces */
            anim_advance(&e->an);
            if (obj_fall(e, w, 0) == 2) return;
            obj_land(e, w);
            e->vzfrac = 0; e->vz = 2;
            e->sub = 4;
            return;
        default:                                                  /* 4: $82:DCF3 */
            anim_advance(&e->an);
            if (obj_fall(e, w, 0) == 2) return;
            obj_land(e, w);
            e->state = 2;
            e->sub = 0;
            return;
        }
    case 2:
        if (e->sub == 0) {                                        /* $82:DD22: wander */
            e->speed = data16(0x82DD1Au + (ff2_random(w) & 0x06));
            e->heading = ff2_random(w);
            ai_velocity(e);                                       /* $81:88F3 */
            e->vzfrac = e->vz = 0;
            e->hfrac = 0;
            anim_start(&e->an, 0xC59E);
            e->timer = 0x78;
            e->sub = 2;
            return;
        }
        anim_advance(&e->an);                                     /* $82:DD58 */
        obj_move(e, w, 0);
        if (w->phys->pushed == 1) {                               /* turned back off a wall, by up to 32 */
            e->heading ^= 0xFF;
            e->heading = (uint8_t)(e->heading + (uint8_t)((ff2_random(w) & 0x3F) - 0x20));
            ai_velocity(e);
        }
        if (--e->timer == 0) { e->state = 4; e->sub = 0; }
        return;
    default:
        if (e->sub == 0) {                                        /* $82:DD9A: the burst */
            anim_start(&e->an, 0xC407);
            eng_sound(0x3E);
            e->kind = 0x43;
            e->f2d = 0x1F;
            e->sub = 2;
            return;
        }
        if (!(uint8_t)e->script) eng_hit_check(e);                /* $82:DDBA: harmless once the boss is down */
        anim_advance(&e->an);
        if (anim_record_flags(&e->an) & 0x80) e->flags |= 0x40;
        return;
    }
}

void blast_ko(Enemy *e)                                           /* +12 $82:DDD5 */
{
    e->script |= 0x00FF;
    e->state = 4;
    e->sub = 0;
}
