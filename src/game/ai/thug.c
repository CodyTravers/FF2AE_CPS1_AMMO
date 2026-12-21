/*
 * Stage 1 mohawk thug AI, rewritten from FF2 (SNES) bank $81.
 * Specification: docs/re/thug_ai.md. Each function names the FF2 routine it
 * reproduces. Arithmetic keeps FF2's 16-bit wrap-around and unsigned
 * compares so results match frame for frame.
 */
#include "thug.h"
#include "ai_lib.h"
#include "../engine/physics.h"
#include "engine.h"
#include "../engine/anim.h"
#include "../engine/glue.h"
#include "../engine/react.h"
#include "../player/player.h"

/* FF2 state encodings (2 x state number) */
#define ST_REACT 0
#define ST_OBJECT 2
#define ST_ENTER 4
#define ST_APPROACH 6
#define ST_ATTACK 8
#define ST_TAUNT 10

/* Data tables (bank $83) */
#define T_WAIT 0x83DB51u
#define T_POS_OFFSET 0x83DB81u
#define T_REPICK 0x83DBA1u
#define T_SCRIPT_POS 0x83DBADu
#define T_FIRST_POS 0x83DBB5u
#define T_POS_ORDER 0x83DBBBu
#define T_ANIM 0x83ED5Bu
#define T_SCRIPT_PICK 0x83EDA3u
#define T_SCRIPT_ADDR 0x83EE63u

#define ATTACK_RANGE 0x2A

static uint16_t abs16(uint16_t v) { return (v & 0x8000) ? (uint16_t)(-v) : v; }

/* $80:8D4D: game-wide random generator, returns the high byte. */
uint8_t ff2_random(World *w)
{
    w->seed = (uint16_t)(w->seed * 0x89 + 0x3BE1);
    return (uint8_t)(w->seed >> 8);
}

/* $81:8A69: start an animation from the variant's animation table. */
static void set_anim(Enemy *e, uint16_t which)
{
    anim_start(&e->an, data16(T_ANIM + (uint16_t)(e->variant * 2 + which)));
}

/* $81:84F0 */
void ai_face_target(Enemy *e, World *w)
{
    Player *t = player_at(w, e->target);
    e->facing = ((uint16_t)(t->x - e->x) & 0x8000) ? 1 : 0;
}

static int engaged(const Player *p) { return (p->flags & 0xA0) == 0xA0; }

static const uint16_t player_base[3] = { P1_BASE, P2_BASE, P3_BASE };

/* $81:8502 over three players (docs/re/three_players.md): the engageable
 * players are the candidates, else the active ones (none: player 1); one
 * candidate is the target, of more the nearest by |dx| + |dy|/4, a tie to
 * the lower-numbered player (FF2's d2 >= d1 keeps player 1) */
static __attribute__((noinline)) void choose_target3(Enemy *e, World *w)
{
    uint8_t cand = 0;
    uint16_t best = 0xFFFF;
    int i, pick = -1;
    for (i = 0; i < 3; i++) if (engaged(player_view(w, i))) cand |= (uint8_t)(1 << i);
    if (!cand)
        for (i = 0; i < 3; i++) if (player_view(w, i)->flags & 0x80) cand |= (uint8_t)(1 << i);
    if (!cand) { e->target = P1_BASE; return; }
    for (i = 0; i < 3; i++) {
        const Player *p = player_view(w, i);
        uint16_t d;
        if (!(cand & (1 << i))) continue;
        d = (uint16_t)(abs16((uint16_t)(p->x - e->x)) + (abs16((uint16_t)(p->y - e->y)) >> 2));
        if (pick < 0 || d < best) { best = d; pick = i; }
    }
    e->target = player_base[pick];
}

/* $81:8502: the only engageable player, else the nearer by |dx| + |dy|/4. */
void ai_choose_target(Enemy *e, World *w)
{
    Player *p1 = &w->player[0], *p2 = &w->player[1];
    uint16_t pick;
    if (w->player_count == 3) { choose_target3(e, w); return; }
    if (engaged(p2)) {
        if (!engaged(p1)) { e->target = P2_BASE; return; }
    } else if (engaged(p1)) {
        e->target = P1_BASE;
        return;
    } else if (p2->flags & 0x80) {
        if (!(p1->flags & 0x80)) { e->target = P2_BASE; return; }
    } else {
        if (!(p1->flags & 0x80)) e->target = P1_BASE;
        return;
    }
    {
        uint16_t d1 = (uint16_t)(abs16((uint16_t)(p1->x - e->x)) + (abs16((uint16_t)(p1->y - e->y)) >> 2));
        uint16_t d2 = (uint16_t)(abs16((uint16_t)(p2->x - e->x)) + (abs16((uint16_t)(p2->y - e->y)) >> 2));
        pick = d2 >= d1 ? P1_BASE : P2_BASE;
    }
    e->target = pick;
}

/* $81:86A1: take surround position p and compute the walk-to point. */
void ai_set_position(Enemy *e, World *w, uint8_t p)
{
    Player *t = player_at(w, e->target);
    uint8_t i = (uint8_t)(p * 4);
    e->pos = p;
    e->px = (uint16_t)(data16(T_POS_OFFSET + i) + t->x);
    e->py = (uint16_t)(data16(T_POS_OFFSET + 2 + i) + t->y);
}

/* $81:8604: random first choice by side, then the first free position. */
void ai_pick_position(Enemy *e, World *w)
{
    Player *t;
    uint8_t r = ff2_random(w), k = 0, idx, p = 0, tries;
    if (r >= 0x55) k++;
    if (r >= 0xAA) k++;
    t = player_at(w, e->target);
    if (e->x >= t->x) k += 3;
    idx = data8(T_FIRST_POS + k);
    for (tries = 6; tries; tries--) {
        p = data8(T_POS_ORDER + idx);
        if (t->occ[p] == 0) break;
        idx++;
    }
    ai_set_position(e, w, p);
}

/* $81:867D: move to a position next to the current one; 0 if taken. */
int ai_repick_position(Enemy *e, World *w)
{
    uint8_t r = ff2_random(w);
    uint8_t i = (uint8_t)(e->pos << 1), p;
    if (r >= 0x50) {
        i++;
        if (r >= 0xA0) return 0;
    }
    p = data8(T_REPICK + i);
    if (player_at(w, e->target)->occ[p]) return 0;
    ai_set_position(e, w, p);
    return 1;
}

/* $81:86E6: the attack script's next position; 0 if taken. */
int ai_script_position(Enemy *e, World *w)
{
    uint8_t p = data8(T_SCRIPT_POS + e->pos);
    if (player_at(w, e->target)->occ[p]) return 0;
    ai_set_position(e, w, p);
    return 1;
}

/* $81:86C2: has the target moved 16+ px since the point was chosen? */
int ai_target_moved(Enemy *e, World *w)
{
    Player *t = player_at(w, e->target);
    uint16_t d = (uint16_t)(t->x + data16(T_POS_OFFSET + (uint8_t)(e->pos * 4)) - e->px);
    return abs16(d) >= 0x10;
}

/* $81:8797: is the walk-to point still at the target's position? */
int ai_point_valid(Enemy *e, World *w)
{
    Player *t = player_at(w, e->target);
    uint8_t i = (uint8_t)(e->pos * 4);
    uint16_t dx = (uint16_t)(t->x + data16(T_POS_OFFSET + i) - e->px + 8);
    uint16_t dy = (uint16_t)(t->y + data16(T_POS_OFFSET + 2 + i) - e->py + 4);
    return dx < 0x10 && dy < 0x08;
}

/* One's complement of a 16.16 speed, as FF2 computes it ($81:8725). */
static void flip(uint16_t *frac, uint16_t *whole)
{
    *frac = (uint16_t)~*frac;
    *whole = (uint16_t)~*whole;
}

/* $81:8725: point the (positive) speeds toward the walk-to point. */
/* returns the carry FF2 leaves: set when the point is not above ($95 >= $15) */
int ai_aim(Enemy *e)
{
    if (e->px < e->x) flip(&e->vxfrac, &e->vx);
    if (e->py < e->y) { flip(&e->vyfrac, &e->vy); return 0; }
    return 1;
}

int ai_set_speed(Enemy *e, uint16_t vxfrac, uint16_t vx, uint16_t vyfrac, uint16_t vy)
{
    e->vxfrac = vxfrac;
    e->vx = vx;
    e->vyfrac = vyfrac;
    e->vy = vy;
    return ai_aim(e);
}

/* $81:8752: physics step, then stop at the walk-to point.
 * Returns bit 0 = x reached, bit 1 = depth reached. */
uint8_t ai_move_to_point(Enemy *e, World *w)
{
    uint8_t reached = 0;
    w->move_result = obj_move(e, w, 0);
    /* FF2 stores the result byte over the low byte of $202B */
    w->phys->result = (uint16_t)((w->phys->result & 0xFF00) | w->move_result);
    if (e->vx & 0x8000) {
        if (e->px >= e->x) { e->x = e->px; reached |= 1; }
    } else if (e->px <= e->x) {
        e->x = e->px;
        reached |= 1;
    }
    if (e->vy & 0x8000) {
        if (e->py >= e->y) { e->y = e->py; reached |= 2; }
    } else if (e->py <= e->y) {
        e->y = e->py;
        reached |= 2;
    }
    return reached;
}

/* $81:8406 / $81:844A: can this enemy reach player base `b` within `range`? */
static const PlayerObj *target_obj(World *w, const Enemy *e) { return player_obj(w, e->target); }

/* ---- heading movement ($81:87EC-$81:8955) ---- */

/* $80:8D32: 8 steps of restoring division of a by d, quotient bits rotated
 * into q (FF2's $2023) */
static uint8_t div8(uint16_t a, uint16_t d, uint16_t q)
{
    int i;
    for (i = 0; i < 8; i++) {
        int carry = (a & 0x8000) != 0, bit = 0;
        a = (uint16_t)(a << 1);
        if (carry || a >= d) { bit = a >= d; a = (uint16_t)(a - d); }
        q = (uint16_t)((q << 1) | bit);
    }
    return (uint8_t)q;
}

/* $81:884B: the heading from this enemy to (px, py). The ratio divides the
 * smaller distance by px, the point's x ($201F), as FF2 does. */
uint8_t ai_heading_to(const Enemy *e, uint16_t px, uint16_t py)
{
    uint8_t bits, q, idx, base, off;
    uint16_t dy = (uint16_t)(py - e->y), dx = (uint16_t)(px - e->x), a;
    int c;
    c = !(dy & 0x8000); if (!c) dy = (uint16_t)-dy;
    bits = (uint8_t)c;
    dy = (uint16_t)(dy << 1);
    c = !(dx & 0x8000); if (!c) dx = (uint16_t)-dx;
    bits = (uint8_t)((bits << 1) | c);
    if (dx < dy) { a = dx; c = 0; } else { a = dy; c = 1; }
    bits = (uint8_t)((bits << 1) | c);
    q = div8(a, px, py);
    idx = (uint8_t)(((q >> 1) + 1) >> 1);
    base = data8(0x83DBE7u + bits);
    off = data8(0x83DBEFu + idx);
    return (base & 0x80) ? (uint8_t)((uint8_t)(base << 1) - off) : (uint8_t)((uint8_t)(base << 1) + off);
}

/* $81:87EC: side point `base` (+2 when the target is to the left) */
void ai_side_point(Enemy *e, World *w, uint8_t base)
{
    e->pos = (uint8_t)(base + (target_obj(w, e)->x < e->x ? 2 : 0));
}

/* $81:882F: the side point's position */
void ai_point(const Enemy *e, World *w, uint16_t *px, uint16_t *py)
{
    const PlayerObj *t = target_obj(w, e);
    *px = (uint16_t)(t->x + data16(0x83DBDFu + (uint8_t)(e->pos << 1)));
    *py = t->y;
}

/* $81:87FE: within 8 px in x and 4 in depth of the side point */
int ai_at_point(const Enemy *e, World *w)
{
    uint16_t px, py;
    ai_point(e, w, &px, &py);
    return (uint16_t)(px - e->x + 8) < 0x10 && (uint16_t)(py - e->y + 4) < 8;
}

/* $81:88AA: turn toward the point ($201F, $2023) by at most `max` */
void ai_turn_to(Enemy *e, uint16_t px, uint16_t py, uint8_t max)
{
    uint8_t d = (uint8_t)(ai_heading_to(e, px, py) - e->heading);
    if (d & 0x80) {
        uint8_t m = (uint8_t)-d;
        if (m >= max) m = max;
        d = (uint8_t)-m;
    } else if (d >= max) {
        d = max;
    }
    e->heading = (uint8_t)(e->heading + d);
}

/* $81:882F then $81:88AA: turn toward the side point by at most `max` */
void ai_turn(Enemy *e, World *w, uint8_t max)
{
    uint16_t px, py;
    ai_point(e, w, &px, &py);
    ai_turn_to(e, px, py, max);
}

/* $81:88F3: speeds from heading and speed ($83:DC30 cosine / sine, the
 * SNES multiplier: speed * 2 (signed 16) times the table byte (signed 8)) */
void ai_velocity(Enemy *e)
{
    uint8_t i = (uint8_t)(((uint8_t)(e->heading + 4) & 0xF8) >> 2);
    int32_t s = (int16_t)(uint16_t)(e->speed << 1), r;
    r = s * (int8_t)(data8(0x83DC30u + i));
    e->vxfrac = (uint16_t)r; e->vx = (uint16_t)(int16_t)(int8_t)(uint8_t)(r >> 16);
    r = s * (int8_t)(data8(0x83DC31u + i));
    e->vyfrac = (uint16_t)r; e->vy = (uint16_t)(int16_t)(int8_t)(uint8_t)(r >> 16);
}

static int reach(Enemy *e, World *w, uint16_t b, uint16_t range)
{
    Player *p = player_at(w, b);
    if (!(p->flags & 0x80) || !(p->flags & 0x20)) return 0;
    if (p->height != 0) return 0;
    if (abs16((uint16_t)(p->x - e->x)) >= range) return 0;
    if (abs16((uint16_t)(p->y - e->y)) >= 0x0C) return 0;
    e->target = b;
    return 1;
}

/* $81:83A5 over three players: a target that is not engageable gives way
 * to the first engageable player after it in turn (1, 2, 3, 1, ...; none:
 * not in range); then each player in that turn from the target */
#ifndef DIV_CALLS
/* the player after player i in turn (0, 1, 2, 0, ...): (i + 1) % 3 for i in 0-2 without the 68000's __modsi3 call
 * (a % by a constant on a 32-bit int is a libgcc call: the 68000 has no 32 x 32 multiply for the reciprocal);
 * -DDIV_CALLS: the % forms */
static inline int next3(int i) { return i == 2 ? 0 : i + 1; }
static __attribute__((noinline)) int in_range3(Enemy *e, World *w, uint16_t range)
{
    int t = player_index(e->target), k, u;
    if (t < 0) t = 0;                                     /* FF2: any other target reads as player 1 */
    if (!engaged(player_view(w, t))) {
        for (k = 1, u = t; k < 3; k++) { u = next3(u); if (engaged(player_view(w, u))) break; }
        if (k == 3) return 0;
        t = u;
        e->target = player_base[t];
    }
    for (k = 0, u = t; k < 3; k++, u = next3(u)) if (reach(e, w, player_base[u], range)) return 1;
    return 0;
}
#else
static __attribute__((noinline)) int in_range3(Enemy *e, World *w, uint16_t range)
{
    int t = player_index(e->target), k;
    if (t < 0) t = 0;                                     /* FF2: any other target reads as player 1 */
    if (!engaged(player_view(w, t))) {
        for (k = 1; k < 3; k++) if (engaged(player_view(w, (t + k) % 3))) break;
        if (k == 3) return 0;
        t = (t + k) % 3;
        e->target = player_base[t];
    }
    for (k = 0; k < 3; k++) if (reach(e, w, player_base[(t + k) % 3], range)) return 1;
    return 0;
}

#endif

/* $81:83A5: is a player within attack range? Tries the current target first. */
int ai_in_range(Enemy *e, World *w, uint16_t range)
{
    Player *p1 = &w->player[0], *p2 = &w->player[1];
    if (w->player_count == 3) return in_range3(e, w, range);
    if (e->target == P1_BASE) {
        if (engaged(p1)) return reach(e, w, P1_BASE, range) || reach(e, w, P2_BASE, range);
        if (!engaged(p2)) return 0;
        e->target = P2_BASE;
        return reach(e, w, P2_BASE, range);
    }
    if (engaged(p2)) return reach(e, w, P2_BASE, range) || reach(e, w, P1_BASE, range);
    if (!engaged(p1)) return 0;
    e->target = P1_BASE;
    return reach(e, w, P1_BASE, range);
}

/* $81:8A07: did the last physics step meet a thrown object (type $12/$14)? */
int ai_met_object(Enemy *e, World *w)
{
    uint8_t t;
    if (e->f9a == 0 || w->move_result != 3) return 0;
    t = eng_object_type(w->hit_obj);
    return t == 0x12 || t == 0x14;
}

static void go(Enemy *e, uint8_t state)
{
    e->state = state;
    e->sub = 0;
}

static void next_sub(Enemy *e)
{
    e->sub += 2;
    e->step = 0;
}

/* $81:8B33: state 1 on the object met during the walk. */
static void go_object(Enemy *e, World *w)
{
    e->timer = (uint8_t)w->hit_obj;
    e->delay = (uint8_t)(w->hit_obj >> 8);
    e->f80 = 0;
    go(e, ST_OBJECT);
}

/* ---- State 1: walk to an object and act on it ($81:8B22) ---- */

static uint16_t object_base(const Enemy *e) { return (uint16_t)(e->timer | (e->delay << 8)); }

static void st_object(Enemy *e, World *w)
{
    uint8_t r;
    switch (e->sub) {
    case 0: {
        uint16_t ox = eng_object_x(object_base(e));
        if (ox >= e->x) { e->px = (uint16_t)(ox - 0x30); e->facing = 0; }
        else { e->px = (uint16_t)(ox + 0x30); e->facing = 1; }
        e->py = eng_object_y(object_base(e));
        e->vxfrac = 0x5555; e->vx = 1; e->vyfrac = 0; e->vy = 0;
        ai_aim(e);
        set_anim(e, 0);
        e->f81 = 0;
        next_sub(e);
        return;
    }
    case 2:
        anim_advance(&e->an);
        if (ai_move_to_point(e, w) & 1) { next_sub(e); return; }
        if (--e->f81 == 0) next_sub(e);
        return;
    case 4:
        ai_set_speed(e, 0x5555, 1, 0, 1);
        e->f81 = 0;
        next_sub(e);
        return;
    case 6:
        anim_advance(&e->an);
        r = ai_move_to_point(e, w);
        if (r == 3) { next_sub(e); return; }
        if (--e->f81 == 0) next_sub(e);
        return;
    case 8:
        set_anim(e, 0x24);
        e->kind = 1;
        next_sub(e);
        return;
    default: /* 10 */
        eng_hit_check(e);
        if (anim_last_frame(&e->an)) { go(e, ST_APPROACH); return; }
        if (e->f54) {
            uint16_t ax = (uint16_t)(e->x + 0x20);
            if (e->facing) ax = (uint16_t)(ax + 0xFFB0);
            eng_hit_area((uint8_t)(e->facing ^ 1), ax, 0x30);
            if (object_base(e)) {
                uint16_t o = object_base(e);
                if (eng_object_flags(o) & 0x80) {
                    uint8_t t = eng_object_type(o);
                    if (t == 0x12 || t == 0x14) eng_object_event(o, e->base);
                }
                e->timer = 0;
                e->delay = 0;
            }
        }
        anim_advance(&e->an);
        return;
    }
}

/* ---- State 2: entrance ($81:8C37) ---- */

static void st_enter(Enemy *e, World *w)
{
    if (e->sub == 0) {
        e->draw = 0x2000;
        set_anim(e, 0);
        e->timer = (uint8_t)((ff2_random(w) & 0x0F) + 0x3C);
        e->sub = 2;
        /* falls through to the wait in the same frame */
    }
    if (e->sub == 2) {
        if (--e->timer == 0) {
            e->sub = 4;
            e->draw = w->draw_reset;
        }
        return;
    }
    anim_advance(&e->an);
    e->y++;
    if (e->y >= 0x00B0) go(e, ST_APPROACH);
}

/* ---- State 3: approach ($81:8C84) ---- */

static void start_attack(Enemy *e) { go(e, ST_ATTACK); }

static void st_approach(Enemy *e, World *w)
{
    uint8_t r;
    switch (e->sub) {
    case 0: /* plan */
        ai_choose_target(e, w);
        ai_face_target(e, w);
        ai_pick_position(e, w);
        ai_set_speed(e, 0x5555, 1, 0, 1);
        e->mode = 3;
        set_anim(e, 0);
        e->timer = 0x46;
        e->delay = 0x0A;
        next_sub(e);
        return;
    case 2: /* walk */
        anim_advance(&e->an);
        if (e->delay) {
            e->delay--;
        } else {
            r = ai_move_to_point(e, w);
            if (r == 3) { e->sub += 2; return; }
            if (ai_met_object(e, w)) { go_object(e, w); return; }
        }
        if (ai_in_range(e, w, ATTACK_RANGE)) { start_attack(e); return; }
        if (--e->timer == 0) e->sub += 2;
        return;
    case 4: /* decide */
        ai_face_target(e, w);
        r = (uint8_t)(ff2_random(w) & 0x1F);
        if (r <= e->aggression) { start_attack(e); return; }
        if (ai_target_moved(e, w)) { e->sub = 0; return; }
        if (!ai_repick_position(e, w)) {
            e->timer = 0x1E;
            e->sub = 6;
            return;
        }
        ai_set_speed(e, 0x1110, 1, 0xCCCC, 0);
        e->timer = 0x3C;
        e->delay = 0x0A;
        e->sub = 2;
        return;
    default: /* 6: wait */
        if (ai_in_range(e, w, ATTACK_RANGE)) { start_attack(e); return; }
        if (--e->timer == 0) e->sub = 4;
        return;
    }
}

/* ---- State 4: attack script ($81:8D88) ---- */

static uint8_t script_byte(const Enemy *e)
{
    return data8(((uint32_t)e->script_bank << 16) | e->script);
}

static void take_script_step(Enemy *e, World *w)
{
    ai_face_target(e, w);
    e->sub = script_byte(e);
    e->step = 0;
    e->script++;
}

static void attack_move(Enemy *e, uint16_t anim, uint8_t kind)
{
    if (e->step == 0) {
        set_anim(e, anim);
        e->kind = kind;
        e->step = 2;
        return;
    }
    eng_hit_check(e);
    if (anim_last_frame(&e->an)) {
        e->sub = 6;
        e->step = 0;
        return;
    }
    anim_advance(&e->an);
}

static void st_attack(Enemy *e, World *w)
{
    uint8_t r;
    switch (e->sub) {
    case 0: { /* choose a script */
        uint8_t a = e->variant, c = 0, i, id;
        r = (uint8_t)(ff2_random(w) & 0x1F);
        for (i = 0; i < 5; i++) { c = (uint8_t)(a >> 7); a = (uint8_t)(a << 1); }
        id = data8(T_SCRIPT_PICK + (uint8_t)(a + r + c));
        e->script = data16(T_SCRIPT_ADDR + (uint8_t)(id << 1));
        e->script_bank = 0x83;
        e->sub = 2;
        return;
    }
    case 2: /* next step */
        if (script_byte(e) == 0xFF) { go(e, ST_ATTACK); return; }
        ai_face_target(e, w);
        if (!ai_script_position(e, w)) { go(e, ST_APPROACH); return; }
        ai_set_speed(e, 0x1110, 1, 0xCCCC, 0);
        set_anim(e, 0);
        e->mode = 3;
        e->timer = 0x46;
        e->delay = 0x0A;
        e->sub = 4;
        return;
    case 4: /* close in */
        if (ai_in_range(e, w, ATTACK_RANGE)) {
            ai_face_target(e, w);
            e->state = ST_ATTACK;
            e->sub = script_byte(e);
            e->step = 0;
            e->script++;
            return;
        }
        anim_advance(&e->an);
        if (e->delay) {
            e->delay--;
        } else {
            r = ai_move_to_point(e, w);
            if (r == 3) {
                if (!ai_point_valid(e, w)) { go(e, ST_APPROACH); return; }
                take_script_step(e, w);
                return;
            }
            if (ai_met_object(e, w)) { go_object(e, w); return; }
        }
        if (--e->timer == 0) go(e, ST_APPROACH);
        return;
    case 6: /* pause */
        if (e->step == 0) {
            set_anim(e, 0);
            e->timer = data8(T_WAIT + (ff2_random(w) & 0x1F));
            e->step = 2;
            return;
        }
        if (--e->timer) return;
        if (!(player_at(w, e->target)->flags & 0x20)) { go(e, ST_APPROACH); return; }
        if (ai_point_valid(e, w) || ai_in_range(e, w, ATTACK_RANGE)) { e->sub = 2; return; }
        go(e, ST_APPROACH);
        return;
    case 8: attack_move(e, 0x24, 1); return;
    case 10: attack_move(e, 0x0C, 2); return;
    case 12: attack_move(e, 0x30, 1); return;
    default: attack_move(e, 0x18, 2); return; /* 14 */
    }
}

/* ---- State 5: taunt ($81:8F4C) ---- */

/* $81:84B3: on one frame in 16, is a player within `range` px (x only)? */
int ai_player_near(Enemy *e, World *w, uint16_t range)
{
    uint8_t r = (uint8_t)(w->tick_a ^ w->tick_b);
    Player *t;
    if (r & 0x0F) return 0;
    if (w->player_count == 3) {                   /* three players: each in turn, (r >> 4) % 3 first; the first active one */
#ifndef DIV_CALLS
        static const uint8_t mod3[16] = { 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0 };   /* (r >> 4) % 3 */
        int s = mod3[r >> 4], k;
        for (k = 0; k < 3; k++, s = next3(s)) if (player_view(w, s)->flags & 0x80) break;
        e->target = k == 3 ? P1_BASE : player_base[s];
#else
        int s = (r >> 4) % 3, k;
        for (k = 0; k < 3; k++) if (player_view(w, (s + k) % 3)->flags & 0x80) break;
        e->target = k == 3 ? P1_BASE : player_base[(s + k) % 3];
#endif
    } else if (!(r & 0x10) && (w->player[0].flags & 0x80)) e->target = P1_BASE;
    else if (w->player[1].flags & 0x80) e->target = P2_BASE;
    else e->target = P1_BASE;
    t = player_at(w, e->target);
    return range >= abs16((uint16_t)(t->x - e->x));
}

static void st_taunt(Enemy *e, World *w)
{
    if (e->sub == 0) {
        set_anim(e, 0x3C);
        e->mode = 3;
        e->timer = 0xF0;
        e->sub = 2;
        return;
    }
    if (--e->timer == 0) { go(e, ST_APPROACH); return; }
    if (ai_player_near(e, w, 0x40)) go(e, ST_APPROACH);
}

/* ---- Per-frame entry ($81:8AF0, up to the animation step) ---- */

void thug_init(Enemy *e, World *w)
{
    uint16_t hp;
    e->variant = (uint8_t)(e->f04 & 0x0F);                   /* $81:8A2A */
    e->f2c = eng_gfx_alloc(0xC800, 0x9B, e->base);                /* $81:8A32: set $9B:C800 */
    e->f2d = data8(0x83ED55u + e->variant);
    e->reactions = 0x830000u | data16(0x83EC7Du + (uint16_t)(e->variant * 2));
    e->dmg_table = 0x82EBD1u;
    hp = data16(0x82EBD1u + (uint16_t)(e->f7b * 2));          /* $81:8956 */
    e->health_max = e->health = e->prev_health = hp;
    w->enemies_active++;
    e->box_table = 0x9690;
    e->attack_table = 0x96E4;
    ai_choose_target(e, w);
    if (w->adc6 == 0x0F) { react_enter(e, w, 0x0A); return; }   /* $80:FAEA */
    e->f9a = 0;
    switch ((e->f04 & 0x70) >> 4) {
    case 1: go(e, ST_TAUNT); e->facing = 0; break;
    case 2: go(e, ST_TAUNT); e->facing = 1; break;
    case 3: go(e, ST_ENTER); e->facing = 0; break;
    case 4: e->f9a++; go(e, ST_APPROACH); e->facing = 0; break;
    default: go(e, ST_APPROACH); e->facing = 0; break;
    }
    e->step = 0;
}

void thug_remove(Enemy *e, World *w)
{
    eng_gfx_free(e->f2c);                                         /* $81:8A60 */
    w->enemies_active--;
}

void thug_update(Enemy *e, World *w)
{
    if (obj_off_screen(e, w, 0xB0)) {                       /* $80:FB12 */
        e->flags |= 0x40;
        return;
    }
    if (e->hitstop && --e->hitstop) return;
    switch (e->state) {
    case ST_REACT: react_update(e, w); return;
    case ST_OBJECT: st_object(e, w); return;
    case ST_ENTER: st_enter(e, w); return;
    case ST_APPROACH: st_approach(e, w); return;
    case ST_ATTACK: st_attack(e, w); return;
    default: st_taunt(e, w); return;
    }
}

/* Type descriptor +0C ($81:8F84): a reaction finished; A selects what next.
 * Entry 0 is the only one: back to the approach state. */
/* $81:896D: type descriptor +06, the thug was hit */
void thug_was_hit(Enemy *e, World *w, const HitInfo *h)
{
    uint8_t t, r, out;
    eng_sound(h->att_kind);
    obj_release(e, w);
    obj_hit_spark(w, h->spark_x, (uint16_t)(e->y + 1), h->spark_z);   /* $82:9C6F */
    e->facing = h->direction;
    e->an.flags33 &= (uint8_t)~0x04;
    e->an.flags &= (uint8_t)~0x04;
    out = obj_take_damage(e, obj_damage(e, h));
    t = h->type & 0x7F;
    if (t == 4) r = 0x14;
    else if (out) r = 0x12;
    else if (e->height != 0 && !(e->height & 0x8000)) r = 0x12;
    else if (t == 0) r = 0x0E;
    else if (t == 1) r = 0x10;
    else r = 0x12;
    react_enter(e, w, r);
}

void thug_reaction_done(Enemy *e, World *w, uint8_t which)
{
    /* $81:8F84: 2 = let go of by a holder: still in the air -> stunned fall */
    if (which == 2 && physics_probe_obj(w->phys, e) == 2) {
        react_enter(e, w, 0x0C);
        return;
    }
    go(e, ST_APPROACH);
}
