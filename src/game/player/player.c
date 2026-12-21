/*
 * FF2 player characters, rewritten from bank $82 ($82:A2B2 and the code it
 * calls; docs/re/player.md). Ported so far: the per-frame wrapper, idle
 * (state 3), falls (4-6), hurt (7, without the star reactions), getting
 * up (8), walking (9), stopping (10), jump (11), landing (12), the attack
 * state (13: punches, kicks, specials, throws, pickups, weapon swings and the
 * knife throw), holding (14), death and respawn (15), standing on solid
 * objects, the button decode and weapon drops. Paths not ported yet (the jump
 * slam, the star reactions, game over, ...) set player_unported.
 */
#include "player.h"
#include "../ai/engine.h"
#include "../engine/glue.h"
#include "../engine/physics.h"
#include "../engine/stage.h"
#include "../engine/react.h"
#include "../engine/boxes.h"
#include "../engine/item.h"
#include "../engine/heading.h"
#include "../engine/area.h"
#include "../ai/shrineboss.h"
#include <string.h>

int player_unported;

#define ST_DROP   0x08
#define ST_IDLE   0x06
#define ST_FALL   0x0C
#define ST_HURT   0x0E
#define ST_GETUP  0x10
#define ST_DEAD   0x1E
#define ST_BLOCKED 0x0A
#define ST_WALK   0x12
#define ST_STOP   0x14
#define ST_JUMP   0x16
#define ST_LAND   0x18
#define ST_ATTACK 0x1A
#define ST_HOLD   0x1C

static inline __attribute__((always_inline)) void trace(uint32_t pc, uint16_t a) { ENG_TRACE(pc, a); }

/* ---- small helpers ---- */

/* 1 when a nibble of v is over 9 (bit 3 and bit 2 or 1) */
static inline uint16_t bcd_bad(uint16_t v)
{
    return (uint16_t)((v >> 3) & ((v >> 2) | (v >> 1)) & 0x1111);
}

uint16_t bcd_add16c(uint16_t a, uint16_t b, unsigned *carry_io)
{
#if defined(__m68k__) && !defined(BCD_C)
    /* two abcd (the low bytes, then the high ones, X carrying between them) when every digit is 0-9 and the carry 0 or
     * 1: then the same digits and carry as the loop below, which runs for any other input. -DBCD_C: the loop */
    if (*carry_io <= 1 && !bcd_bad(a) && !bcd_bad(b)) {
        uint16_t r = a, t = b;
        unsigned c = *carry_io;
        __asm__("   lsr.w   #1,%[c]\n"          /* X = the carry in */
                "   abcd    %[t],%[r]\n"
                "   ror.w   #8,%[r]\n"           /* (ror leaves X) */
                "   ror.w   #8,%[t]\n"
                "   abcd    %[t],%[r]\n"
                "   scs     %[c]\n"              /* C = X = the carry out */
                "   ror.w   #8,%[r]\n"
                : [r] "+d"(r), [t] "+d"(t), [c] "+d"(c)
                :
                : "cc");
        *carry_io = c & 1;
        return r;
    }
#endif
    {
    uint16_t r = 0;
    unsigned carry = *carry_io, i;
    for (i = 0; i < 16; i += 4) {
        unsigned d = ((a >> i) & 15) + ((b >> i) & 15) + carry;
        carry = d > 9;
        if (carry) d -= 10;
        r |= (uint16_t)(d << i);
    }
    *carry_io = carry;
    return r;
    }
}

static uint16_t bcd_add16(uint16_t a, uint16_t b)
{
    unsigned c = 0;
    return bcd_add16c(a, b, &c);
}

void player_award(PlayerObj *p, uint8_t index)
{
    unsigned c = 0;
    p->fa3 |= 1;
    p->score_lo = bcd_add16c(p->score_lo, data16(0x82F873u + index), &c);
    p->score = bcd_add16c(p->score, data16(0x82F875u + index), &c);
    if (p->score >= 0x1000) { p->score = 0x0999; p->score_lo = 0x9999; }
}

/* $82:9CA5: the character's animation `id` */
static void set_anim(PlayerObj *p, uint8_t id)
{
    anim_start(&p->an, data16(0x82E660u + (uint16_t)(p->chr * 2 + id)));
}

static void go(PlayerObj *p, uint8_t state)
{
    p->state = state;
    p->sub = 0;
}

/* ---- physics ---- */

static void to_body(const PlayerObj *p, Body *b)
{
    b->base = p->base; b->flags = p->flags; b->f0a = p->invuln; b->facing = p->facing;
    b->xfrac = p->xfrac; b->x = p->x; b->yfrac = p->yfrac; b->y = p->y; b->height = p->height;
    b->vxfrac = p->vxfrac; b->vx = p->vx; b->vyfrac = p->vyfrac; b->vy = p->vy;
    b->anim_flags = p->an.flags33; b->box = p->box; b->mode = p->mode; b->box_table = p->box_table;
    b->half_depth = p->half_depth;
}

static uint8_t move(PlayerObj *p, World *w, uint16_t mode)   /* $80:F058 */
{
    Body b;
    uint8_t r;
#ifndef STEP_BODY_FULL
    b.xfrac = p->xfrac; b.x = p->x; b.yfrac = p->yfrac; b.y = p->y; b.height = p->height;   /* all the step reads ... */
    b.vxfrac = p->vxfrac; b.vx = p->vx; b.vyfrac = p->vyfrac; b.vy = p->vy;
    if (step_reads_body(w->phys)) {                             /* ... unless it may call physics_blocker */
        b.base = p->base; b.facing = p->facing; b.anim_flags = p->an.flags33; b.box = p->box;
        b.box_table = p->box_table; b.half_depth = p->half_depth;
        if (blocker_reads_all(w->phys)) { b.flags = p->flags; b.f0a = p->invuln; b.mode = p->mode; }
    }
#else
    to_body(p, &b);
#endif
    r = physics_step(&b, w->phys, mode);
    p->xfrac = b.xfrac; p->x = b.x; p->yfrac = b.yfrac; p->y = b.y; p->height = b.height;
    w->hit_obj = w->phys->blocker;
    return r;
}

uint16_t player_grab_target(const PlayerObj *p, const World *w, uint16_t reach)
{
    uint16_t best = (uint16_t)(reach + 8), found = 0, fx;
    int i;
    trace(0x80F54D, reach);
    fx = p->facing ? (uint16_t)(p->x + 8) : (uint16_t)(p->x - 8);
    if (eng_bodies_live) {                                   /* the enemies equal their Bodies (game_frame) */
#ifndef GRAB_SCAN
        uint16_t m = eng_grab;                               /* only those that pass the first tests */
        for (i = 0; m; i++, m >>= 1) {
            const Enemy *b = w->enemies[i];
            uint16_t dx, dy, v;
            if (!(m & 1)) continue;
#else
        for (i = 0; i < w->phys->body_count; i++) {
            const Enemy *b = w->enemies[i];
            uint16_t dx, dy, v;
            if (!(b->flags & 0x80) || b->f0a || b->mode < 3 || b->height >= 4) continue;
#endif
            dx = p->facing ? (uint16_t)(fx - b->x) : (uint16_t)(b->x - fx);
            if (dx & 0x8000) continue;
            dy = (uint16_t)(b->y - p->y);
            if (dy & 0x8000) dy = (uint16_t)-dy;
            if (dy >= 12) continue;
            v = (uint16_t)(dy * 2 + dx);
            if (v >= best) continue;
            best = v;
            found = b->base;
        }
        return found;
    }
#ifndef SNAPSHOT_FULL
    if (eng_grab_kept) {                                     /* the enemies as they were live (eng_bodies_snapshot) */
        uint16_t m = eng_grab;
        for (i = 0; m; i++, m >>= 1) {
            uint16_t dx, dy, v, bx;
            if (!(m & 1)) continue;
            bx = eng_grab_x[i];
            dx = p->facing ? (uint16_t)(fx - bx) : (uint16_t)(bx - fx);
            if (dx & 0x8000) continue;
            dy = (uint16_t)(eng_grab_y[i] - p->y);
            if (dy & 0x8000) dy = (uint16_t)-dy;
            if (dy >= 12) continue;
            v = (uint16_t)(dy * 2 + dx);
            if (v >= best) continue;
            best = v;
            found = w->enemies[i]->base;
        }
#ifdef BODY_CHECK
        {   /* a check: the scan below on the full copy the snapshot made before */
            extern Body eng_snap_check[14];
            extern unsigned long body_check_n, body_check_bad;
            uint16_t b2 = (uint16_t)(reach + 8), f2 = 0;
            for (i = 0; i < w->phys->body_count; i++) {
                const Body *b = &eng_snap_check[i];
                uint16_t dx, dy, v;
                if (!(b->flags & 0x80) || b->f0a || b->mode < 3 || b->height >= 4) continue;
                dx = p->facing ? (uint16_t)(fx - b->x) : (uint16_t)(b->x - fx);
                if (dx & 0x8000) continue;
                dy = (uint16_t)(b->y - p->y);
                if (dy & 0x8000) dy = (uint16_t)-dy;
                if (dy >= 12) continue;
                v = (uint16_t)(dy * 2 + dx);
                if (v >= b2) continue;
                b2 = v;
                f2 = b->base;
            }
            body_check_n++;
            if (f2 != found) body_check_bad++;
        }
#endif
        return found;
    }
#endif
    for (i = 0; i < w->phys->body_count; i++) {
        const Body *b = &w->phys->bodies[i];
        uint16_t dx, dy, v;
        if (!(b->flags & 0x80)) continue;
        BODY_READ(w->phys->bodies, b);
        if (b->f0a || b->mode < 3 || b->height >= 4) continue;
        dx = p->facing ? (uint16_t)(fx - b->x) : (uint16_t)(b->x - fx);
        if (dx & 0x8000) continue;
        dy = (uint16_t)(b->y - p->y);
        if (dy & 0x8000) dy = (uint16_t)-dy;
        if (dy >= 12) continue;
        v = (uint16_t)(dy * 2 + dx);
        if (v >= best) continue;
        best = v;
        found = b->base;
    }
    return found;
}

/* $80:F4CA: move, gravity, probe the ground; 2 = in the air */
static uint8_t fall(PlayerObj *p, World *w, uint16_t mode)
{
    uint32_t v, h;
    move(p, w, mode);
    v = (((uint32_t)p->vz << 16) | p->vzfrac) - 0x4800u;
    p->vz = (uint16_t)(v >> 16); p->vzfrac = (uint16_t)v;
    h = (((uint32_t)p->height << 16) | p->hfrac) + v;
    p->height = (uint16_t)(h >> 16); p->hfrac = (uint16_t)h;
    return physics_probe_obj(w->phys, p);
}

/* $80:F4F1: land on the probed ground (the probe leaves the depth unchanged) */
static void land(PlayerObj *p, World *w)
{
    p->height = w->phys->result;
}

static uint16_t sx8(uint8_t v) { return (v & 0x80) ? (uint16_t)(0xFF00 | v) : v; }

/* ---- solid objects (crates, barrels) ---- */

void player_body(const PlayerObj *p, Body *b)
{
    to_body(p, b);
}

/* $82:852A: stand on a solid object whose box meets the player's (touching
 * counts); the player's height becomes the top of that box */
static int stand_on(PlayerObj *p, World *w)
{
    Box a;
    Body me;
    int i;
    to_body(p, &me);
    if (!box_of(&me, &a)) return 0;
    for (i = 0; i < w->phys->body_count; i++) {
        const Body *b = &w->phys->bodies[i];
        uint16_t hx, hz;
        if (!(b->flags & 0x08)) continue;
        BODY_READ(w->phys->bodies, b);
        if (!box_touch(&a, b, 1, &hx, &hz)) continue;
        p->height = (uint16_t)(hz + data8(0x830003u + (uint16_t)(b->box * 4 + b->box_table)));
        return 1;
    }
    return 0;
}

/* $82:858A: the first object of `type` (from $1170 on) whose box overlaps
 * the player's */
static Enemy *touching(PlayerObj *p, World *w, uint8_t type)
{
    Box a;
    Body me;
    int i;
    to_body(p, &me);
    if (!box_of(&me, &a)) return 0;
    for (i = 0; i < 14; i++) {
        Enemy *e = w->enemies[i];
        Body b;
        uint16_t hx, hz;
        if (e->type != type) continue;
        enemy_body(e, &b);
        if (box_touch(&a, &b, 1, &hx, &hz) == 1) { eng_touch(w); return e; }
    }
    return 0;
}

/* $82:A00B: a weapon just taken goes on the overlay */
static void weapon_overlay(PlayerObj *p, const World *w)
{
    if ((p->weapon & 0x80) || !p->f4e) return;
    p->f4e = 0;
    p->ov_frame = 0xFF;
    p->an.flags &= (uint8_t)~0x02;
    p->f34 &= (uint8_t)~0x02;
    p->ov_pal = w->overlay_pal;
    p->ov_prio = 0x30;
    p->ov_table = data16(0x82E820u + (uint8_t)((p->chr * 3 + p->weapon) * 2));   /* $82:E071 */
    p->ov_bank = 0x83;
}

/* $82:A0B7: the held weapon's place from the body frame's first byte (low 6
 * bits: an entry of the character's table at $83:0000 + fad, 3 bytes: x and y
 * offsets, the overlay frame); 0 (FF2's carry) for none or an overlay frame
 * marked hidden. Facing left, the x offset is facing - x (1 - x), not -x. */
static int weapon_offset(const PlayerObj *p, uint16_t *dx, uint16_t *dy, uint8_t *frame)
{
    uint32_t t;
    uint8_t k = (uint8_t)(data8(((uint32_t)p->an.frame_bank << 16) | p->an.frame) & 0x3F), c;
    if (!k) return 0;
    t = 0x830000u + (uint16_t)(k * 3 + p->fad);
    *dx = (uint16_t)(int8_t)(p->facing ? (uint8_t)(p->facing - data8(t)) : data8(t));   /* SBC from the facing byte left in A */
    *dy = (uint16_t)(int8_t)data8(t + 1);
    c = data8(t + 2);
    *frame = c;
    return !(data8(((uint32_t)p->ov_bank << 16) | (uint16_t)(p->ov_table + (uint8_t)(c * 4 + 3))) & 0x80);   /* 8-bit Y */
}

/* $82:A072: the held weapon's overlay at its place */
static int weapon_place(PlayerObj *p)
{
    uint16_t dx, dy;
    uint8_t c;
    if (!weapon_offset(p, &dx, &dy, &c)) return 0;
    p->ox = (uint16_t)(dx + p->x);
    p->oy = p->y;
    p->oz = (uint16_t)(dy + p->height);
    if (c != p->ov_frame) {                                       /* $82:E07A */
        p->ov_frame = c;
        p->ov_entry = data16(((uint32_t)p->ov_bank << 16) | (uint16_t)(p->ov_table + (uint16_t)(c * 4)));
        p->ov_entry_bank = p->ov_bank;
        p->an.flags |= 0x02;
    }
    return 1;
}

/* $82:A119: spawn object `type` with sub-type `sub` at the weapon's place
 * (none: 0 across, $28 up), moved out from the player as a released hold is
 * ($80:F6A3: x in steps of at most 8 with a stage probe after each, the height
 * offset added only when not negative) */
static Enemy *weapon_spawn(PlayerObj *p, World *w, uint8_t type, uint8_t sub)
{
    uint16_t dx, dy, x, y, z;
    uint8_t c;
    if (!weapon_offset(p, &dx, &dy, &c)) { dx = 0; dy = 0x28; }
    obj_place_held(w, p->x, p->y, p->height, 0, dx, dy, &x, &y, &z);
    w->phys->push_x = y;                                          /* $2021 = the depth */
    return obj_spawn(w, type, sub, 0, x, y, z);
}

/* $82:A040: drop the held weapon: a thrown item (type $16) flying backwards
 * (sub-type bit 7 when facing right), bit 6 (it never blinks away) during
 * $D60D bit 5 or $ADCB */
void player_drop_weapon(PlayerObj *p, World *w)
{
    uint8_t sub = p->weapon;
    if (sub & 0x80) return;
    if (p->facing != 1) sub |= 0x80;
    if ((w->cutscene & 0x20) || w->no_effects) sub |= 0x40;
    weapon_spawn(p, w, 0x16, sub);
    p->weapon = 0xFF;
}

/* $80:F5E9: any active object (the other player included) less than 12
 * deep from the player and 0 to $5F px in front of it; character 2 swings
 * the knife then instead of throwing it */
static int someone_in_front(const PlayerObj *p, World *w)
{
    int i, np = world_players(w);
    ENG_TRACE(0x80F5E9, 0);
    w->phys->push_x = p->y;                                       /* $2021 */
    for (i = 0; i < np + 14; i++) {
        uint8_t flags;
        uint16_t x, y, d;
        if (i < np) {
            const PlayerObj *o = w->players[i];
            if (o == p) continue;
            flags = o->flags; x = o->x; y = o->y;
        } else {
            const Enemy *o = w->enemies[i - np];
            flags = o->flags; x = o->x; y = o->y;
        }
        if (!(flags & 0x80)) continue;
        d = (uint16_t)(y - p->y);
        if (d & 0x8000) d = (uint16_t)-d;
        if (d >= 0x0C) continue;
        d = p->facing ? (uint16_t)(p->x - x) : (uint16_t)(x - p->x);
        if (d & 0x8000) continue;
        if (d < 0x60) return 1;
    }
    return 0;
}

/* $82:B562: pick up `it` */
static void pick_up(PlayerObj *p, World *w, Enemy *it)
{
    /* $82:CDF3 (unless $ADCB): the HUD shows the item; the CPS-1 HUD draws its own */
    it->hit_by = p->base;
    item_picked(it, w);                                         /* its descriptor +06 */
    set_anim(p, 0x8A);
    weapon_overlay(p, w);
    p->mode = 2;
    p->state = ST_ATTACK;
    p->sub = 0x1C;
    p->step = 0;
}

/* $82:BF4F: fall; 1 while in the air */
static int airborne(PlayerObj *p, World *w)
{
    uint8_t r = fall(p, w, 0x50);
    p->on_object = 0;
    if (r != 2) { land(p, w); return 0; }
    if ((p->vz & 0x8000) && stand_on(p, w)) { p->on_object = 1; return 0; }
    return 1;
}

/* ---- input ---- */

/* $82:9CBD: direction held; returns 0 when none */
static int dir_input(PlayerObj *p, const World *w, const Pad *pad)
{
    if (w->cutscene) return 0;
    p->dir = data8(0x82E6F6u + ((pad->held >> 8) & 0x0F));
    return p->dir != 8;
}

static void face_dir(PlayerObj *p)                          /* $82:9CDE */
{
    uint8_t f = data8(0x82E706u + p->dir);
    if (!(f & 0x80)) p->facing = f;
}

/* $82:9DA8: 0 nothing, 2 jump, 4 attack, 6 special */
static uint8_t decode_buttons(PlayerObj *p, const Pad *pad)
{
    uint16_t now, both = (uint16_t)(p->btn_attack | p->btn_jump);
    if (!(pad->pressed & (both | p->btn_third))) return 0;
    now = (uint16_t)(pad->pressed | pad->now);
    if ((p->btn_third && (now & p->btn_third) == p->btn_third) || (now & both) == both) {
        if (p->health < 3) return 4;
        p->special = 1;
        return 6;
    }
    if (now & p->btn_attack) return 4;
    if (now & p->btn_jump) return 2;
    return 0;
}

/* ---- walking ---- */

/* $82:E098: the walk animation runs by distance covered */
static void walk_clock(PlayerObj *p)
{
    uint16_t step = data16(0x82FDACu + (uint16_t)(p->chr * 2));
    if (p->walk_clock >= step) {
        p->walk_clock = (uint16_t)(p->walk_clock - step);
        anim_next(&p->an);
    }
}

static uint8_t walk(PlayerObj *p, World *w)                 /* $82:9D45 */
{
    uint16_t x = (uint16_t)(p->dir * 8 + data16(0x82E70Fu + (uint16_t)(p->chr * 2)));
    uint16_t speed;
    uint8_t r;
#ifdef FF2_FLAT_DATA
    {   /* the four words from one address (x is at most $90 + 8 * 8: one bank) */
        const uint8_t *q = data_at(0x82E715u + x);
        p->vxfrac = (uint16_t)(q[0] | (q[1] << 8));
        p->vx = (uint16_t)(q[2] | (q[3] << 8));
        p->vyfrac = (uint16_t)(q[4] | (q[5] << 8));
        p->vy = (uint16_t)(q[6] | (q[7] << 8));
    }
#else
    p->vxfrac = data16(0x82E715u + x);
    p->vx = data16(0x82E717u + x);
    p->vyfrac = data16(0x82E719u + x);
    p->vy = data16(0x82E71Bu + x);
#endif
    speed = (uint16_t)((p->vxfrac >> 8) | (p->vx << 8));
    if (!speed) speed = (uint16_t)((p->vyfrac >> 8) | (p->vy << 8));
    if (speed & 0x8000) speed = (uint16_t)-speed;
    p->walk_clock = (uint16_t)(p->walk_clock + speed);
    walk_clock(p);
    r = move(p, w, 0x10);
    if (r == 2 && p->on_object) {
        if (stand_on(p, w)) return 0;
        p->on_object = 0;
    }
    return r;
}

/* $82:BF78: step off a solid object; 1 when the player starts falling */
static int off_object(PlayerObj *p, World *w)
{
    if (!p->on_object || stand_on(p, w)) return 0;
    p->on_object = 0;
    if (physics_probe_obj(w->phys, p) == 2) { go(p, ST_BLOCKED); return 1; }
    return 0;
}

/* ---- buttons while idle, walking or stopping ($82:9E01) ---- */

static void grab(PlayerObj *p, World *w, uint16_t enemy);
static void turn_to_held(PlayerObj *p, const World *w, const Pad *pad);

static void start_move(PlayerObj *p, World *w, const Pad *pad, uint8_t move_id, uint8_t combo)
{
    p->combo = combo;
    if (move_id == 0x12 || move_id == 0x24 || move_id == 0x16) {
        uint16_t back = p->facing ? 0x0D00 : 0x0E00;
        uint16_t t;
        if ((pad->held & back) && (t = player_grab_target(p, w, 0x40)) != 0) {
            grab(p, w, t);                                    /* back-throw grab */
            move_id = data8(0x82E802u + p->chr);
        }
    }
    p->sub = move_id;
    p->combo_window = 0;
    p->combo_landed = 0;
    p->state = ST_ATTACK;
    p->step = 0;
}

static void buttons(PlayerObj *p, World *w, const Pad *pad)
{
    uint8_t base, m;
    if (w->cutscene) return;
    if (off_object(p, w)) return;
    switch (decode_buttons(p, pad)) {
    case 2:
        go(p, ST_JUMP);
        return;
    case 4:
        {
            Enemy *it = touching(p, w, 0x15);                    /* items */
            if (it) { pick_up(p, w, it); return; }
        }
        if (p->weapon < 0x80) {                                   /* $82:9E43: a held weapon */
            /* swing; the knife is thrown, except by character 2 next to someone */
            p->sub = (p->weapon || (p->chr == 2 && someone_in_front(p, w))) ? 0x18 : 0x1A;
            p->state = ST_ATTACK;
            p->step = 0;
            return;
        }
        base = data8(0x82E7EDu + p->chr);
        if (p->combo_window && p->combo_landed) {
            uint8_t n = (uint8_t)(p->combo + 1);
            m = data8(0x82E7EDu + (uint8_t)(n + base));
            if (m != 0xFF) { start_move(p, w, pad, m, n); return; }
        }
        start_move(p, w, pad, data8(0x82E7EDu + base), 0);
        return;
    case 6:
        if (p->special_wait) return;
        start_move(p, w, pad, data8(0x82E7FFu + p->chr), 0);
        return;
    default:
        return;
    }
}

/* ---- states ---- */

static void st_idle(PlayerObj *p, World *w, const Pad *pad)  /* 3: $82:A673 */
{
    if (p->sub == 0) {
        set_anim(p, 0x06);
        p->flags |= 0x20;
        p->mode = 3;
        if ((p->special & 0x80) && (p->special & 0x7F) == 1)
            p->health = p->health > 9 ? (uint16_t)(p->health - 9) : 1;
        p->special = 0;
        p->half_depth = 6;
        p->sub = 2;
    } else if (dir_input(p, w, pad)) {
        go(p, ST_WALK);
    }
    buttons(p, w, pad);
}

static void st_walk(PlayerObj *p, World *w, const Pad *pad)  /* 9: $82:AAFC */
{
    uint16_t t;
    if (p->sub == 0) {
        set_anim(p, 0x0C);
        p->flags |= 0x20;
        p->mode = 3;
        p->sub = 2;
        return;
    }
    if (!dir_input(p, w, pad)) { go(p, ST_STOP); return; }
    face_dir(p);
    if (walk(p, w) == 2) { go(p, ST_BLOCKED); return; }
    if (!p->on_object && (t = player_grab_target(p, w, 0x20)) != 0) {
        grab(p, w, t);                                        /* $82:B6E8 */
        go(p, ST_HOLD);
        return;
    }
    buttons(p, w, pad);
}

static void st_stop(PlayerObj *p, World *w, const Pad *pad)  /* 10: $82:AB53 */
{
    if (p->sub == 0) {
        p->flags |= 0x20;
        p->mode = 3;
        p->sub = 2;
        p->f08 = 6;
    } else if (dir_input(p, w, pad)) {
        go(p, ST_WALK);
    } else if (--p->f08 == 0) {
        go(p, ST_IDLE);
    }
    buttons(p, w, pad);
}

/* $82:9EEA: one air attack per jump */
static void air_attack(PlayerObj *p, World *w, const Pad *pad)
{
    uint8_t s;
    if (w->cutscene || !(pad->now & p->btn_attack)) return;
    if (pad->held & 0x0400) {
        if (p->air_kick) return;
        p->air_kick = 0xFF;
        set_anim(p, 0x36);
        p->kind = data8(0x82E805u + p->chr);
    } else {
        if (p->vx == 0) {
            if (p->air_attack) return;
            p->air_attack = 0xFF;
            set_anim(p, 0x42);
        } else {
            if ((p->vx & 0x8000) ? !p->facing : p->facing) return;
            if (p->air_attack) return;
            p->air_attack = 0xFF;
            set_anim(p, 0x3C);
        }
        p->kind = 0x35;
        s = data8(0x82E808u + p->chr);
        if (!(s & 0x80)) { eng_sound(s); eng_sound(3); }
    }
    p->combo_window = 0;
    p->combo_landed = 0;
}

/* one's complement of the 32-bit x speed (FF2 negates with a cleared carry) */
static void flip_vx(PlayerObj *p)
{
    p->vxfrac = (uint16_t)~p->vxfrac;
    p->vx = (uint16_t)~p->vx;
}

/* $82:AD44: landed */
static void landed(PlayerObj *p)
{
    set_anim(p, 0x18);
    eng_sound(data8(0x82E874u + p->chr));
    go(p, ST_LAND);
}

static void st_jump(PlayerObj *p, World *w, const Pad *pad)  /* 11: $82:AB8B */
{
    switch (p->sub) {
    case 0:
        ENG_TRACE(0x80F660, 0);        /* $80:F4FE: release a held object */
        if (p->holding) { player_unported = __LINE__; return; }
        p->vzfrac = 0; p->vz = 6;
        p->vxfrac = p->vx = p->vyfrac = p->vy = 0;
        p->air_attack = p->wall = 0;
        p->air_kick = 0;
        set_anim(p, 0x12);
        p->mode = 2;
        p->sub = 2;
        return;
    case 2:
        anim_advance(&p->an);
        if (!(pad->held & p->btn_attack) && !(pad->held & 0x0300) && !(anim_record_flags(&p->an) & 0x80)) return;
        p->sub = 4;
        p->wall = 0xFF;
        if (!(pad->held & 0x0300)) { set_anim(p, 0x1E); return; }
        p->vxfrac = 0; p->vx = 2;
        if (p->facing) flip_vx(p);
        if (pad->held & (p->facing ? 0x0100 : 0x0200)) {
            flip_vx(p);
            set_anim(p, 0x2A);
        } else {
            set_anim(p, 0x24);
            if (p->chr == 0) p->wall = 0;
        }
        return;
    case 4:
        anim_advance(&p->an);
        if (!airborne(p, w)) { landed(p); return; }
        if (!(p->wall & 0x80)) {
            uint8_t pushed = w->phys->pushed;
            if (pushed == 3 || (w->wall_kick_any && pushed == 1)) {
                if (p->wall == 0 && (pad->now & p->btn_jump)) { p->sub = 6; p->step = 0; return; }
            } else {
                p->wall = 0;
            }
        }
        air_attack(p, w, pad);
        return;
    case 6:
        p->facing = (p->vx & 0x8000) ? 1 : 0;
        anim_start(&p->an, 0x81C7);
        p->sub += 2;
        p->step = 0;
        return;
    case 8:
        anim_advance(&p->an);
        if (!(anim_record_flags(&p->an) & 0xF0)) return;
        p->kind = 2;
        eng_sound(data8(0x82E808u + p->chr));
        p->vxfrac = 0; p->vx = 2;
        p->facing ^= 1;
        if (p->facing) flip_vx(p);
        p->vyfrac = p->vy = 0;
        p->vzfrac = 0; p->vz = 3;
        if (pad->held & (p->facing ? 0x0200 : 0x0100)) {
            uint32_t v = (((uint32_t)p->vx << 16) | p->vxfrac) << 1;
            p->vx = (uint16_t)(v >> 16); p->vxfrac = (uint16_t)v;
        }
        p->air_attack = 1;
        p->air_kick = 0;
        p->wall = 1;
        p->sub = 4;
        return;
    default:
        player_unported = __LINE__;
        return;
    }
}

static void st_land(PlayerObj *p, World *w, const Pad *pad)  /* 12: $82:AD3B */
{
    if (p->sub == 0) {
        p->mode = 3;
        p->sub = 2;
        return;
    }
    anim_advance(&p->an);
    if (anim_record_flags(&p->an) & 0x80) go(p, ST_IDLE);
    buttons(p, w, pad);
}

/* ---- grabs and throws ---- */

static Enemy *held(PlayerObj *p, World *w)
{
    Enemy *e = world_enemy(w, p->holding);
    if (p->holding && !e) player_unported = __LINE__;              /* holding a player */
    return e;
}

static void hold_offsets(Enemy *e, uint16_t x, uint16_t y, uint16_t z)
{
    e->xfrac = x;     /* +0F/+13/+17 hold the offsets while held */
    e->yfrac = y;
    e->hfrac = z;
}

/* $82:9BA5: take hold of an enemy */
static void grab(PlayerObj *p, World *w, uint16_t enemy)
{
    uint16_t x = (uint16_t)(p->chr * 8);
    Enemy *e;
    p->holding = enemy;
    e = held(p, w);
    if (!e) return;
    hold_offsets(e, data16(0x82E882u + x), data16(0x82E884u + x), data16(0x82E886u + x));
    react_enter(e, w, 0);
    p->mode = 2;
}

/* $80:F660 (D = the holder): place the held object; $80:F6A3 moves it out
 * from the holder in steps of at most 8 with a stage probe after each */
static void place_held(PlayerObj *p, World *w)
{
    Enemy *e;
    ENG_TRACE(0x80F660, 0);
    if (!p->holding) return;
    e = held(p, w);
    if (!e) return;
    obj_place_held(w, p->x, p->y, p->height, p->facing, e->xfrac, e->hfrac, &e->x, &e->y, &e->height);
}

/* $80:F4FE: let go of the held object */
static void release(PlayerObj *p, World *w)
{
    Enemy *e;
    place_held(p, w);
    if (!p->holding) return;
    e = held(p, w);
    if (!e) return;
    e->f34 &= (uint8_t)~0x80;
    getup_flag(e);
    obj_done(e, w, 2);
    if (e->type == 0x0F) shrineboss_released(e);                     /* $81:E05F */
    p->holding = 0;
}

/* $82:B6F4: grip again after a knee */
static void regrip(PlayerObj *p, World *w)
{
    uint16_t x = (uint16_t)(p->chr * 8);
    Enemy *e;
    anim_start(&p->an, data16(0x82E898u + x));
    e = held(p, w);
    if (!e) return;
    hold_offsets(e, data16(0x82E89Au + x), data16(0x82E89Cu + x), data16(0x82E89Eu + x));
    anim_start(&e->an, reaction_anim(e, data16(0x82E880u + x)));
    p->state = ST_HOLD;
    p->sub = 2;
}

/* knee hits: $82:B88F, $82:B95E, $82:BA24 */
typedef struct { uint16_t anim; uint16_t ox, oy, oz; int held_anim; uint8_t sound, sound_first; uint16_t spark_dx, spark_dz; } Knee;
static const Knee knees[3] = {
    { 0x80FC, 0x0027, 0x0001, 0xFFFE, 0x14, 0x02, 0, 0x18, 0x20 },
    { 0x861E, 0x0014, 0xFFFF, 0x0010, -1,   0x36, 0, 0x16, 0x44 },
    { 0x8B7B, 0x001A, 0xFFFF, 0x0002, 0x04, 0x02, 1, 0x18, 0x34 },
};

static void knee(PlayerObj *p, World *w, const Knee *k)
{
    Enemy *e = held(p, w);
    HitInfo h;
    uint8_t out;
    if (!e) return;
    anim_start(&p->an, k->anim);
    if (k->sound_first) eng_sound(k->sound);
    hold_offsets(e, k->ox, k->oy, k->oz);
    if (k->held_anim >= 0) anim_start(&e->an, reaction_anim(e, (uint16_t)k->held_anim));
    obj_spawn_spark(w, 0, (uint16_t)(p->x + (p->facing ? -k->spark_dx : k->spark_dx)),
              (uint16_t)(p->y + 2), (uint16_t)(p->height + k->spark_dz));
    if (!k->sound_first) eng_sound(k->sound);
    obj_award(w, p->base, data8(0x82E8B6u + (uint8_t)(p->chr * 4 + p->knees)));   /* $82:BB19 */
    e->hit_by = p->base;
    hit_clear(&h);
    h.index = (uint8_t)(p->knees + 4); h.mode = 2;
    h.att_table = p->dmg_table; h.att_level = p->level;
    out = health_take(&e->health, hit_damage(e->f7c, &h));   /* $81:89D3 */
    if (!out && ++p->knees < 3) {
        obj_health_bar(w, p->base, e->base);
    } else {
        uint16_t was = p->holding;
        e->f34 &= (uint8_t)~0x80;
        if (out) {
            ENG_TRACE(0x818275, 0);           /* descriptor +0E */
            if (data16(0x810000u | (uint16_t)(e->desc + 0x0E)) == 0x829A)
                react_enter(e, w, 0x12);                     /* $81:829A, every stage 1 enemy's */
            else player_unported = __LINE__;
        } else {
            react_enter(e, w, 0x12);
        }
        place_held(p, w);
        p->holding = 0;
        obj_health_bar(w, p->base, was);
    }
    p->sub += 2;
    p->step = 0;
}

/* $82:BCC2: the pile driver's fall: speeds up once it starts to drop */
static void pile_fall(PlayerObj *p, World *w)
{
    if (fall(p, w, 0x10) == 2) {
        uint32_t v;
        if (p->timer || !(p->vz & 0x8000)) return;
        p->timer++;
        p->an.flags |= 0x04;
        p->special = 2;
        v = (((uint32_t)p->vz << 16) | p->vzfrac) + 0xFFFD8000u;
        p->vz = (uint16_t)(v >> 16); p->vzfrac = (uint16_t)v;
        return;
    }
    land(p, w);
    p->sub = 0x22;
}

static void st_hold(PlayerObj *p, World *w, const Pad *pad)  /* 14: $82:B6AA */
{
    Enemy *e;
    if (p->hold_time) p->hold_time--;
    switch (p->sub) {
    case 0: {                                                   /* $82:B734 */
        uint16_t x = (uint16_t)(p->chr * 8);
        if (p->chr) p->f34 &= (uint8_t)~0x40; else p->f34 |= 0x40;
        set_anim(p, 0x7E);
        ENG_TRACE(0x80F53C, 0);
        e = held(p, w);
        if (!e) return;
        e->facing = (uint8_t)(p->facing ^ 1);                   /* $80:F53C */
        hold_offsets(e, data16(0x82E882u + x), data16(0x82E884u + x), data16(0x82E886u + x));
        anim_start(&e->an, reaction_anim(e, data16(0x82E880u + x)));
        p->hold_time = e->type == 0x0F ? shrineboss_hold_time(w) : 0x78;   /* $81:E051 */
        p->knees = 0;
        if (p->chr == 1) { p->timer = 6; p->sub = 4; }
        else p->sub = 2;
        return;
    }
    case 2: case 6: {                                           /* $82:B7A6: holding */
        uint8_t b;
        if (!p->hold_time || p->on_object) { release(p, w); go(p, ST_STOP); return; }
        if (p->chr == 1 && dir_input(p, w, pad)) {
            Body me, o;
            Box a;
            int i;
            if (walk(p, w) == 2) { release(p, w); go(p, ST_BLOCKED); return; }
            to_body(p, &me);                                    /* $82:84A8 */
            if (box_of(&me, &a)) {
                uint16_t bases[17], hx, hz;
                int n = 0;
                bases[n++] = P1_BASE; bases[n++] = P2_BASE;
                if (w->player_count == 3) bases[n++] = P3_BASE;
                for (i = 0; i < 14; i++) bases[n++] = (uint16_t)(0x1170 + i * 0xB7);
                for (i = 0; i < n; i++) {
                    if (bases[i] == p->base || !obj_body(w, bases[i], &o)) continue;
                    if (box_touch(&a, &o, 3, &hx, &hz) == 1) {
                        Enemy *t = world_enemy(w, bases[i]);
                        if (t && t->type >= 3) ENG_TRACE(0x818267, 0);
                        break;
                    }
                }
            }
            e = held(p, w);
            if (e) e->hfrac = (uint16_t)((anim_record_flags(&p->an) >> 4) + 8);
        }
        b = decode_buttons(p, pad);
        if (b == 2) {
            if (p->chr != 1) { go(p, ST_JUMP); release(p, w); }
            else p->sub = 0x14;
        } else if (b == 4) {
            if (pad->held & 0x0300) {                           /* throw */
                p->state = ST_ATTACK;
                p->sub = data8(0x82E8B0u + p->chr);
                p->step = 0;
            } else {
                p->sub = data8(0x82E8B3u + p->chr);             /* knee */
            }
        } else if (b == 6) {
            release(p, w);
            p->state = ST_ATTACK;
            p->sub = data8(0x82E7FFu + p->chr);
            p->step = 0;
        }
        return;
    }
    case 4:                                                     /* $82:B866 */
        if (--p->timer) return;
        anim_start(&p->an, 0x86A3);
        e = held(p, w);
        if (e) hold_offsets(e, 0x001F, 0xFFFF, 0x0008);
        p->sub += 2;
        p->step = 0;
        return;
    case 8: knee(p, w, &knees[0]); return;
    case 12: knee(p, w, &knees[1]); return;
    case 16: knee(p, w, &knees[2]); return;
    case 0x14:                                                  /* $82:BB2C: jump while holding */
        anim_start(&p->an, 0x8694);
        p->timer = 5;
        e = held(p, w);
        if (e) { hold_offsets(e, 0x001F, 0xFFFF, 0xFFFA); e->hit_by = p->base; }
        p->sub += 2; p->step = 0;
        return;
    case 0x16:                                                  /* $82:BB58 */
        anim_advance(&p->an);
        if (--p->timer) return;
        p->vxfrac = 0;
        p->vx = (pad->held & 0x0200) ? 0xFFFE : (pad->held & 0x0100) ? 0x0002 : 0;
        p->vyfrac = p->vy = 0;
        p->vzfrac = 0x8000; p->vz = 8;
        p->timer = 0;
        p->sub += 2; p->step = 0;
        return;
    case 0x18:                                                  /* $82:BB9E: in the air */
        anim_advance(&p->an);
        if (!airborne(p, w)) { p->sub += 2; p->step = 0; return; }
        p->timer++;
        if (p->timer >= 4 && p->timer < 0x18 && (pad->held & p->btn_attack)) p->sub = 0x1E;
        e = held(p, w);
        if (e) hold_offsets(e, 0x001F, 0xFFFF, 0x0008);
        return;
    case 0x1A:                                                  /* $82:BBDF: landed holding */
        anim_start(&p->an, 0x8694);
        e = held(p, w);
        if (e) hold_offsets(e, 0x001F, 0xFFFF, 0xFFFA);
        p->timer = 6;
        p->sub += 2; p->step = 0;
        return;
    case 0x1C:                                                  /* $82:BC07 */
        if (--p->timer == 0) regrip(p, w);
        return;
    case 0x1E:                                                  /* $82:BC11: pile driver */
        anim_start(&p->an, 0x86BE);
        p->kind = 0x35;
        p->an.flags &= (uint8_t)~0x04;
        p->height = (uint16_t)(p->height + 0x10);
        ENG_TRACE(0x80F53C, 0);
        e = held(p, w);
        if (!e) return;
        e->facing = (uint8_t)(p->facing ^ 1);
        hold_offsets(e, 0x000A, 0x0000, 0x0010);
        react_enter(e, w, 8);
        anim_start(&e->an, reaction_anim(e, 0x10));
        eng_sound(3);
        p->f34 &= (uint8_t)~0x40;
        p->f08 = 0;
        p->timer = 0;
        p->sub += 2; p->step = 0;
        pile_fall(p, w);
        return;
    case 0x20: {                                                /* $82:BC6F */
        uint8_t f;
        anim_advance(&p->an);
        f = (uint8_t)(anim_record_flags(&p->an) & 0xF0);
        if (f != p->f08) {
            uint8_t x;
            p->f08 = f;
            x = (uint8_t)(((uint8_t)(f >> 1) + f) >> 2);
            e = held(p, w);
            if (e) {
                hold_offsets(e, data16(0x82E8C2u + x), data16(0x82E8C4u + x), data16(0x82E8C6u + x));
                anim_advance(&e->an);
            }
            if (p->f08 == 0x30) p->f34 |= 0x40; else p->f34 &= (uint8_t)~0x40;
            if (p->f08 == 0) eng_sound(3);
        }
        pile_fall(p, w);
        return;
    }
    case 0x22:                                                  /* $82:BCFF: slam */
        ENG_TRACE(0x809199, 0);
        stage_shake_start(w);
        e = held(p, w);
        if (e) {
            hold_offsets(e, 0x0010, 0xFFFF, 0x0000);
            e->f34 &= (uint8_t)~0x80;
            e->step += 2;
        }
        place_held(p, w);
        p->holding = 0;
        obj_award(w, p->base, 0x44);
        anim_start(&p->an, 0x86D1);
        p->sub += 2; p->step = 0;
        return;
    case 0x24:                                                  /* $82:BD3C: hop back */
        anim_advance(&p->an);
        if (!(anim_record_flags(&p->an) & 0xF0)) return;
        p->vxfrac = 0;
        p->vx = p->facing ? 0x0002 : 0xFFFE;
        p->vyfrac = p->vy = 0;
        p->vzfrac = 0; p->vz = 3;
        p->sub += 2; p->step = 0;
        return;
    case 0x26:                                                  /* $82:BD71 */
        if (fall(p, w, 0x10) == 2) return;
        land(p, w);
        p->sub += 2; p->step = 0;
        return;
    case 0x28:                                                  /* $82:BD86 */
        anim_advance(&p->an);
        if (anim_record_flags(&p->an) & 0x80) go(p, ST_STOP);
        return;
    case 10: case 14: case 18:                                 /* $82:BAF3 */
        anim_advance(&p->an);
        e = held(p, w);
        if (e) anim_advance(&e->an);
        if (!(anim_record_flags(&p->an) & 0x80)) return;
        if (!p->holding) go(p, ST_STOP);
        else regrip(p, w);
        return;
    default:
        player_unported = __LINE__;                                    /* jump slam, others */
        return;
    }
}

/* forward / back throw: attack moves 0 and 2 ($82:AE1F, $82:AE24) */
static void st_throw(PlayerObj *p, World *w, const Pad *pad)
{
    Enemy *e = held(p, w);
    switch (p->step) {
    case 0:
        if (p->sub == 0) turn_to_held(p, w, pad);
        else p->facing ^= 1;
        anim_start(&p->an, 0x8107);
        ENG_TRACE(0x80F52E, 0);
        if (!e) { player_unported = __LINE__; return; }
        e->facing = p->facing;                                  /* $80:F52E */
        hold_offsets(e, 0xFFF2, 0x0001, 0x0009);
        e->hit_by = p->base;
        react_enter(e, w, 2);
        p->mode = 0;
        p->kind = 2;
        p->step += 2;
        return;
    case 2:
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) != 0x10) return;
        eng_sound(6);
        if (e) hold_offsets(e, 0x000E, 0x0001, 0x0020);
        p->step += 2;
        return;
    case 4:
        place_held(p, w);
        if (e) e->step += 2;                                    /* launch: thrown step 4 */
        p->holding = 0;
        obj_award(w, p->base, 0x24);
        p->step += 2;
        return;
    case 6:
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) == 0x20) p->step += 2;
        return;
    default:
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) == 0xF0) go(p, ST_IDLE);
        return;
    }
}

/* $82:9D18: a direction held turns the player away from it */
static void turn_from_held(PlayerObj *p, const World *w, const Pad *pad)
{
    if (w->cutscene) return;
    if (pad->held & 0x0200) { p->facing = 0; p->dir = 8; }
    else if (pad->held & 0x0100) { p->facing = 1; p->dir = 8; }
}

/* swing-over throw: attack moves 4 and 6 ($82:B04D, $82:B052) */
static void st_swing_throw(PlayerObj *p, World *w, const Pad *pad)
{
    Enemy *e = held(p, w);
    switch (p->step) {
    case 0:
        if (p->sub == 4) turn_from_held(p, w, pad);
        anim_start(&p->an, 0x86E4);
        eng_sound(0x1B);
        ENG_TRACE(0x80F53C, 0);
        if (!e) { player_unported = __LINE__; return; }
        e->facing = (uint8_t)(p->facing ^ 1);
        hold_offsets(e, 0xFFF8, 0xFFFF, 0x0054);
        e->hit_by = p->base;
        react_enter(e, w, 4);
        p->mode = 0;
        p->special = 2;
        p->kind = 0x0F;
        p->step += 2;
        return;
    case 2:
    case 4:
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) != (p->step == 2 ? 0x10 : 0x20)) return;
        if (e) {
            if (p->step == 2) hold_offsets(e, 0xFFCC, 0xFFFF, 0x003C);
            else hold_offsets(e, 0xFFA0, 0xFFFF, 0x0000);
            anim_advance(&e->an);
        }
        p->step += 2;
        return;
    case 6:
        place_held(p, w);
        if (e) { e->step += 2; e->f34 &= (uint8_t)~0x80; }
        p->holding = 0;
        ENG_TRACE(0x809199, 0);
        stage_shake_start(w);
        eng_sound(4);
        obj_award(w, p->base, 0x40);
        p->step += 2;
        return;
    default:
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) == 0xF0) go(p, ST_IDLE);
        return;
    }
}

/* moves 8 / $0A ($82:B201 / $82:B206, character 2's throw): the held enemy
 * into reaction 6, carried round in three marked steps, let go with score $24 */
static void st_toss(PlayerObj *p, World *w, const Pad *pad)
{
    Enemy *e = held(p, w);
    switch (p->step) {
    case 0:
        if (p->sub == 8) turn_from_held(p, w, pad);              /* $82:9D18 */
        anim_start(&p->an, 0x8B86);
        ENG_TRACE(0x80F53C, 0);
        if (!e) { player_unported = __LINE__; return; }
        e->facing = (uint8_t)(p->facing ^ 1);                   /* $80:F53C */
        hold_offsets(e, 0x0008, 0xFFFF, 0x000E);
        e->hit_by = p->base;
        react_enter(e, w, 6);
        p->mode = 0;
        p->special = 2;
        p->kind = 2;
        p->step += 2;
        return;
    case 2:                                                     /* $82:B25E */
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) != 0x10) return;
        eng_sound(0x13);
        if (e) {
            hold_offsets(e, 0xFFE8, 0xFFFF, 0x001C);
            anim_advance(&e->an);
        }
        p->step += 2;
        return;
    case 4:                                                     /* $82:B297 */
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) != 0x20) return;
        if (e) hold_offsets(e, 0xFFC0, 0xFFFF, 0x0022);
        p->step += 2;
        return;
    case 6:                                                     /* $82:B2C4 */
        anim_advance(&p->an);
        place_held(p, w);
        if (e) { e->step += 2; e->f34 &= (uint8_t)~0x80; }
        p->holding = 0;
        obj_award(w, p->base, 0x24);
        p->step += 2;
        return;
    default:                                                    /* $82:AEF0 */
        anim_advance(&p->an);
        if ((anim_record_flags(&p->an) & 0xF0) == 0xF0) go(p, ST_IDLE);
        return;
    }
}

/* ---- attacks (state 13; the sub-state is the move) ---- */

/* $82:9CEB: a direction held when an attack starts turns the player */
static void turn_to_held(PlayerObj *p, const World *w, const Pad *pad)
{
    if (w->cutscene) return;
    if (pad->held & 0x0200) { p->facing = 1; p->dir = 8; }
    else if (pad->held & 0x0100) { p->facing = 0; p->dir = 8; }
}

/* $82:B693: punches: combo presses at marked frames, stop at the end */
static void punch_running(PlayerObj *p, World *w, const Pad *pad)
{
    uint8_t f = (uint8_t)(anim_record_flags(&p->an) & 0xF0);
    if (f & 0x80) { go(p, ST_STOP); return; }
    if (f) buttons(p, w, pad);
    anim_advance(&p->an);
}

/* $82:B67B / $82:B67F: run the move to its end, then idle; `+98` blocks the
 * next special for `timer` frames */
static void move_to_end(PlayerObj *p)
{
    anim_advance(&p->an);
    if (anim_record_flags(&p->an) & 0x80) {
        p->special_wait = p->timer;
        go(p, ST_IDLE);
    }
}

static void punch_start(PlayerObj *p, const World *w, const Pad *pad, uint16_t record, int by_table, uint8_t kind, int sound)
{
    if (by_table) set_anim(p, (uint8_t)record);
    turn_to_held(p, w, pad);
    if (!by_table) anim_start(&p->an, record);
    p->step = 2;
    p->mode = 2;
    p->combo_window = 0x3C;
    p->kind = kind;
    if (sound) eng_sound(3);
}

/* $82:B4E2: the held weapon's attack kind and animation */
static void weapon_move(PlayerObj *p, const World *w, const Pad *pad)
{
    turn_to_held(p, w, pad);                                    /* $82:9CEB */
    p->kind = data8(0x82E877u + p->weapon);
    set_anim(p, (uint8_t)data16(0x82E87Au + (uint8_t)(p->weapon * 2)));
    p->mode = 2;
    p->step = (uint8_t)(p->step + 2);
}

/* $82:B550: to the animation's last frame, then idle ($82:A680) */
static void weapon_end(PlayerObj *p)
{
    if (anim_record_flags(&p->an) & 0x80) { go(p, ST_IDLE); return; }
    anim_advance(&p->an);
}

static void st_attack(PlayerObj *p, World *w, const Pad *pad)  /* 13: $82:AD80 */
{
    switch (p->sub) {
    case 0x18:                                                  /* $82:B4C2: weapon swing */
        if (p->step == 0) { weapon_move(p, w, pad); eng_sound(0x37); return; }
        weapon_end(p);
        return;
    case 0x1A:                                                  /* $82:B4F9: knife throw */
        if (p->step == 0) { weapon_move(p, w, pad); return; }
        if (p->step == 2) {                                     /* $82:B515 */
            Enemy *k;
            anim_advance(&p->an);
            if (!(anim_record_flags(&p->an) & 0xF0)) return;    /* the release frame */
            k = weapon_spawn(p, w, 0x17, (uint8_t)(p->weapon | (p->facing ? 0x80 : 0)));   /* the flying knife */
            if (k) {
                k->hit_by = p->base;
                eng_sound(0x37);
            }
            p->weapon = 0xFF;
            p->step = 4;
            return;
        }
        weapon_end(p);
        return;
    case 0x0C:                                                  /* $82:B409 */
        if (p->step == 0) punch_start(p, w, pad, 0x30, 1, 1, 1);
        else punch_running(p, w, pad);
        return;
    case 0x0E:                                                  /* $82:B412 */
        if (p->step == 0) punch_start(p, w, pad, 0x8055, 0, 1, 1);
        else punch_running(p, w, pad);
        return;
    case 0x10:                                                  /* $82:B44E */
    case 0x14:                                                  /* $82:B476 */
        if (p->step == 0) {
            turn_to_held(p, w, pad);
            anim_start(&p->an, p->sub == 0x10 ? 0x80C0 : 0x8ABD);
            p->kind = 1;
            p->mode = 2;
            p->combo_window = 0x3C;
            p->step += 2;
        } else {
            punch_running(p, w, pad);
        }
        return;
    case 0x12:                                                  /* $82:ADAB: hop kick */
        switch (p->step) {
        case 0:
            anim_start(&p->an, 0x81B4);
            eng_sound(6);
            p->kind = 5;
            p->mode = 2;
            p->vxfrac = p->vx = p->vyfrac = p->vy = 0;
            p->vzfrac = 0; p->vz = 5;
            p->step += 2;
            return;
        case 2:
            if (!(anim_record_flags(&p->an) & 0xF0)) anim_advance(&p->an);
            if (fall(p, w, 0) == 2) return;
            land(p, w);
            p->step += 2;
            return;
        default:
            anim_advance(&p->an);
            if (anim_record_flags(&p->an) & 0x80) go(p, ST_STOP);
            return;
        }
    case 0x16:                                                  /* $82:B49E */
    case 0x24:                                                  /* $82:B657 */
        if (p->step == 0) {
            turn_to_held(p, w, pad);
            anim_start(&p->an, p->sub == 0x16 ? 0x8AD0 : 0x8607);
            p->kind = p->sub == 0x16 ? 2 : 0x34;
            p->mode = 2;
            p->step += 2;
        } else {
            p->timer = 0;
            move_to_end(p);
        }
        return;
    case 0x1E:                                                  /* $82:B597: special */
        if (p->step == 0) {
            uint8_t f;
            turn_to_held(p, w, pad);
            anim_start(&p->an, 0x8BFE);
            eng_sound(0x14);
            p->kind = 0x39;
            p->mode = 0;
            p->half_depth = 0x0C;
            p->f08 = 0;
            p->step += 2;
            (void)f;
        } else {
            uint8_t f;
            anim_advance(&p->an);
            f = anim_record_flags(&p->an);
            if (f & 0x80) { p->special_wait = 9; go(p, ST_IDLE); return; }
            f &= 0xF0;
            if (f != p->f08) {
                p->f08 = f;
                if (f == 0x10) eng_sound(3);
            }
        }
        return;
    case 0x20:                                                  /* $82:B5EF */
    case 0x22:                                                  /* $82:B623 */
        if (p->step == 0) {
            turn_to_held(p, w, pad);
            if (p->sub == 0x20) {
                anim_start(&p->an, 0x8647);
                eng_sound(0x1B);
                p->kind = 0x0F;
            } else {
                anim_start(&p->an, 0x816B);
                p->kind = 0x35;
                eng_sound(6);
            }
            p->mode = 0;
            p->half_depth = 0x0C;
            p->timer = 9;
            p->step += 2;
        } else {
            move_to_end(p);
        }
        return;
    case 0x00: case 0x02:
        st_throw(p, w, pad);
        return;
    case 0x04: case 0x06:
        st_swing_throw(p, w, pad);
        return;
    case 0x08: case 0x0A:
        st_toss(p, w, pad);
        return;
    case 0x1C:                                                  /* $82:B67B: after a pickup */
        p->timer = 0;
        move_to_end(p);
        return;
    default:
        player_unported = __LINE__;                                    /* grabs, throws, weapons */
        return;
    }
}

/* ---- falls (states 4, 5, 6) ---- */

static void st_fall(PlayerObj *p, World *w)                 /* $82:A6CC/A6D5/A6DE */
{
    if (p->sub == 0) {
        if (p->state == ST_DROP) {                           /* respawn drop */
            p->vxfrac = p->vx = p->vyfrac = p->vy = 0;
            p->vzfrac = 0; p->vz = 0xFFFA;
            set_anim(p, 0x48);
            p->flags &= (uint8_t)~0x20;
            p->mode = 0;
        } else {
            if (p->state == ST_BLOCKED) {                     /* walked off a ledge */
                p->vxfrac = p->vx = p->vyfrac = p->vy = 0;
                p->vzfrac = p->vz = 0;
                set_anim(p, 0x48);
            } else {
                set_anim(p, 0x1E);
            }
            p->mode = 2;
            p->flags &= (uint8_t)~0x20;
        }
        p->sub += 2;
        p->step = 0;
        return;
    }
    if (fall(p, w, 0) == 2) return;
    land(p, w);
    p->flags |= 0x20;
    landed(p);
}

/* ---- hurt (state 7, entered by the was-hit handler with +7E = reaction) ---- */

static void hurt_anim(PlayerObj *p, uint8_t id)            /* $82:A806 */
{
    set_anim(p, id);
    eng_sound(data8(0x82E85Cu + p->chr));
    p->f2b = 0x0A;
    p->mode = 3;
}

static void hurt_enter(PlayerObj *p, uint8_t sub)
{
    p->sub = sub;
    p->step = 0;
    p->flags |= 0x10;
}

static void recoil_end(PlayerObj *p)                       /* $82:A82F */
{
    anim_advance(&p->an);
    if (anim_record_flags(&p->an) & 0x80) go(p, ST_STOP);
}

/* $82:A875: stunned under circling stars (the overlay $83:C3F5) for 60
 * frames, the stars and the body's attribute blinking on a 10-frame cycle */
static void stars(PlayerObj *p, World *w)
{
    if (p->step == 0) {                                      /* $82:A87E */
        p->ov_pal = w->overlay_pal;
        p->ov_prio = 0x20;
        p->f34 &= (uint8_t)~0x03;
        p->f4e = 0xFF;
        p->ox = p->x; p->oy = p->y; p->oz = p->height;
        set_anim(p, 0x60);
        p->ov_table = 0xC3F5; p->ov_bank = 0x83;             /* $82:E071 */
        p->ov_frame = 0;
        p->ov_entry = data16(0x830000u | p->ov_table);       /* $82:E07A */
        p->ov_entry_bank = p->ov_bank;
        p->an.flags |= 0x02;
        p->timer = 0x3C;
        p->f7f = 0;
        p->step += 2;
        return;
    }
    switch (p->f7f) {                                        /* $82:A8C5 */
    case 9: p->f7f = 0; /* fall through */
    case 0: p->f5b = 0x25; p->f34 |= 0x01; break;
    case 6: p->f5b = 0x24; p->f34 |= 0x01; break;
    case 3: p->f34 |= 0x02; break;
    case 2: case 5: case 8: p->f34 &= (uint8_t)~0x03; break;
    default: break;
    }
    p->f7f++;
    if (--p->timer) return;
    p->f5b = p->f2d;
    p->an.flags &= (uint8_t)~0x02;
    p->f34 &= (uint8_t)~0x02;
    p->f34 |= 0x01;
    p->f4e = 1;
    p->sub = 4;
    p->step = 0;
}

/* $82:E07A: the overlay's frame entry from its table */
static void overlay_frame(PlayerObj *p)
{
    p->ov_entry = data16(((uint32_t)p->ov_bank << 16) | (uint16_t)(p->ov_table + (uint8_t)(p->ov_frame << 2)));
    p->ov_entry_bank = p->ov_bank;
    p->an.flags |= 0x02;
}

/* $82:A98F: thrown back and up */
static void knock_start(PlayerObj *p)
{
    set_anim(p, 0x6C);
    p->vxfrac = 0x8000;
    p->vx = p->facing ? 0x0002 : 0xFFFD;
    p->vyfrac = p->vy = 0;
    p->vzfrac = 0x8000; p->vz = 2;
    p->height = (uint16_t)(p->height + 0x10);
}

/* $82:A9CB: the knock-out voice, next step */
static void knock_sound(PlayerObj *p)
{
    if (p->health == 0) eng_sound(data8(0x82E85Fu + p->chr));
    p->step += 2;
}

/* $82:AA26: on the ground: the bounce */
static void knock_landed(PlayerObj *p)
{
    set_anim(p, 0x72);
    eng_sound(4);
    p->vxfrac = 0;
    if (p->health) p->vx = (p->vx & 0x8000) ? 0xFFFF : 0x0001;
    else p->vx = (p->vx & 0x8000) ? 0xFFFE : 0x0002;
    p->vyfrac = p->vy = 0;
    p->vzfrac = 0x4000; p->vz = 2;
    p->step += 2;
}

/* $82:AA89, $82:AA9F: the bounce lands, a pause, then up (or dead) */
static void knock_rest(PlayerObj *p, World *w)
{
    if (p->step == 4) {
        if (airborne(p, w)) return;
        p->f08 = 0x10;
        p->step += 2;
        return;
    }
    if (--p->f08) return;
    if (p->health == 0) { p->mode = 0; go(p, ST_DEAD); return; }
    p->flags &= (uint8_t)~0x10;
    go(p, ST_GETUP);
}

static void st_hurt(PlayerObj *p, World *w)                 /* 7: $82:A77D */
{
    switch (p->sub) {
    case 0: {
        uint8_t t = p->timer;
        ENG_TRACE(0x80F660, 0);
        if (p->holding) { player_unported = __LINE__; return; }    /* $80:F4FE */
        player_drop_weapon(p, w);                                 /* $82:A040 */
        p->flags &= (uint8_t)~0x20;
        p->mode = 0;
        p->an.flags &= (uint8_t)~0x02;
        if (t == 3) { hurt_enter(p, 2); return; }
        if (t == 4) { hurt_enter(p, 6); return; }
        if (physics_probe_obj(w->phys, p) == 2 || p->health == 0) { hurt_enter(p, 4); return; }
        if (t == 0 || t == 1) { hurt_anim(p, t ? 0x60 : 0x66); p->sub = 8; return; }
        if (t == 6) { hurt_anim(p, 0x66); p->f7f = 0; p->sub = 10; return; }
        hurt_enter(p, 4);
        return;
    }
    case 4:                                                   /* knocked down ($82:A924) */
        switch (p->step) {
        case 0:
            if (p->timer == 5) set_anim(p, 0x78);
            else knock_start(p);
            knock_sound(p);
            return;
        case 2:
            if (airborne(p, w)) return;
            knock_landed(p);
            return;
        default:
            knock_rest(p, w);
            return;
        }
    case 6:                                                   /* knocked down with stars ($82:A931) */
        switch (p->step) {
        case 0:                                               /* $82:A93E */
            p->f4e = 0xFF;
            p->ov_pal = w->overlay_pal;
            p->ov_prio = 0x14;
            p->f34 &= (uint8_t)~0x01;
            p->f34 |= 0x02;
            p->an.flags33 &= (uint8_t)~0x02;
            p->ox = p->x; p->oy = p->y; p->oz = (uint16_t)(p->height + 0x10);
            p->ov_table = 0xC42D; p->ov_bank = 0x83;              /* $82:E071 */
            p->knees = 0;
            p->ov_frame = 0;
            overlay_frame(p);
            knock_start(p);
            knock_sound(p);
            return;
        case 2: {                                             /* $82:A9E4: the stars blink between two frames */
            uint8_t f = p->ov_frame;
            if (++p->knees >= data8(0x82E872u + f)) {
                p->knees = 0;
                p->ov_frame = (uint8_t)(f ^ 1);
                overlay_frame(p);
            }
            if (airborne(p, w)) { p->ox = p->x; p->oz = p->height; return; }
            p->f34 &= (uint8_t)~0x02;
            p->f34 |= 0x01;
            p->an.flags33 &= (uint8_t)~0x03;
            p->f4e = 1;
            knock_landed(p);
            return;
        }
        default:
            knock_rest(p, w);
            return;
        }
    case 8:
        recoil_end(p);
        return;
    case 10: {                                                /* pushed back */
        uint8_t i = p->f7f < 15 ? p->f7f : 15;
        uint16_t v = sx8(data8(0x82E862u + i));
        if (!p->facing) v = (uint16_t)-v;
        p->vx = v; p->vxfrac = 0;
        p->vyfrac = p->vy = 0;
        p->vzfrac = p->vz = 0;
        move(p, w, 0x10);
        p->f7f++;
        recoil_end(p);
        return;
    }
    case 2:                                                   /* $82:A875: stars */
        stars(p, w);
        return;
    default:
        player_unported = __LINE__;
        return;
    }
}

static void st_getup(PlayerObj *p, World *w, const Pad *pad) /* 8: $82:AAB5 */
{
    uint8_t f;
    if (p->sub == 0) {
        set_anim(p, 0x84);
        p->sub += 2;
        p->step = 0;
        return;
    }
    f = (uint8_t)(anim_record_flags(&p->an) & 0xF0);
    if (f & 0x80) { go(p, ST_STOP); return; }
    if (f) p->mode = 2;
    if (pad->now) p->an.timer = 1;          /* button presses speed it up */
    anim_advance(&p->an);
    off_object(p, w);
}

/* ---- death and respawn (state 15) ---- */

/* $80:F426: object reset */
void player_reset(PlayerObj *p, World *w)
{
    ENG_TRACE(0x80F426, 0);
    p->flags = 0x80;
    p->facing = 0;
    p->an.flags = 0;
    p->an.flags33 = 0;
    p->f34 = 0x03;
    p->f2b = 0;
    p->f4e = 1;
    p->mode = 0;
    p->kind = 0x0D;
    p->hitstop = 0;
    p->invuln = 0;
    p->half_depth = 6;
    p->draw = w->draw_reset;
    p->hit_serial[0] = p->hit_serial[1] = 0;
    if (p->index < 2) w->p3_serial[p->index] = 0;             /* and player 3's */
    p->holding = 0;
    p->hit_by = 0;
}

/* $82:9B60: first open respawn spot around the camera */
static void respawn_spot(PlayerObj *p, World *w)
{
    int tries, i;
    p->height = 0;
    for (tries = 0; tries < 4; tries++) {
        for (i = 0; i < 10; i += 2) {
            uint8_t r;
            p->x = (uint16_t)(data16(0x82E64Eu + i) + w->cam_x);
            p->y = (uint16_t)(data16(0x82E656u + i) + w->cam_y);
            r = physics_probe_obj(w->phys, p);
            if (r == 0 || r == 2) goto found;
        }
    }
found:
    p->height = 0x100;
}

void reset_fields(PlayerObj *p)                             /* $82:A23B */
{
    p->fab = 5;
    p->health_max = data16(p->dmg_table);
    p->walk_clock = 0;
    p->hitstop = 0;
    p->combo = p->combo_window = p->special = p->special_wait = 0;
    p->on_object = 0;
    p->weapon = 0xFF;
}

static void st_enter(PlayerObj *p)                          /* 1: $82:A487 */
{
    reset_fields(p);
    p->height = 0;
    go(p, ST_IDLE);                                         /* $82:A680 */
}

static void respawn(PlayerObj *p, World *w)                 /* $82:A6F9 */
{
    reset_fields(p);
    p->invuln = 0x3C;
    p->health = p->health_max;
    p->prev_health = 0;
    respawn_spot(p, w);
    go(p, ST_DROP);
}

/* $82:A604 (no lives left): out of play (+00 = 0), the HUD's panel
 * ($82:CCE3, the platform's), the character's count and graphics set given
 * back ($82:A28F), shown ($34 bit 7 clear), then $82:A4A1: +AB = 2, state 4
 * (FF2's continue, $82:A492: the arcade shell's, not ported) */
static void player_out(PlayerObj *p, World *w)
{
    p->flags = 0;
    ENG_TRACE(0x82CCE3, 0);
    w->lv.chr_count[p->chr]--;
    eng_gfx_free(p->faa);
    p->f34 &= (uint8_t)~0x80;
    p->fab = 2;
    p->state = 4;
    p->sub = 0;
}

void player_respawn(PlayerObj *p, World *w) { respawn(p, w); }

static void st_dead(PlayerObj *p, World *w)                 /* 15: $82:A5A5 */
{
    switch (p->sub) {
    case 0:
        p->flags &= (uint8_t)~0x20;
        p->timer = 0x3C;
        p->sub += 2; p->step = 0;
        return;
    case 2:
        p->f34 ^= 0x01;
        if (--p->timer) return;
        p->f34 &= (uint8_t)~0x01;
        p->timer = 0x3C;
        p->sub += 2; p->step = 0;
        return;
    default:
        if (--p->timer) return;
        if (!p->lives) {                                          /* game over: $82:A604 */
            if (!w->shell) { player_unported = __LINE__; return; }
            player_out(p, w);
            return;
        }
        p->lives = (uint8_t)(((p->lives & 0x0F) == 0) ? p->lives - 7 : p->lives - 1);
        eng_lives_hud(p);
        player_reset(p, w);
        respawn(p, w);
        return;
    }
}

/* ---- hit ($82:9BD7, A = the object that hit) ---- */

void player_was_hit(PlayerObj *p, World *w, const HitInfo *h)
{
    if (p->invuln) return;
    eng_sound(h->att_kind);
    release(p, w);                                          /* $80:F4FE */
    player_drop_weapon(p, w);                               /* $82:A040 */
    obj_hit_spark(w, h->spark_x, (uint16_t)(p->y + 1), h->spark_z);   /* $82:9C6F */
    if (h->mode == 2) {                                       /* $82:9C13 */
        if (player_index(p->hit_by) >= 0) player_obj(w, p->hit_by)->combo_window = 0;
        else { Enemy *a = world_enemy(w, p->hit_by); if (a) a->f91 = 0; }
        if (!h->no_effects) health_take(&p->health, 2);
    } else {
        health_take(&p->health, hit_damage(p->defence, h));
    }
    p->facing = h->direction;
    p->an.flags33 &= (uint8_t)~0x04;
    p->an.flags &= (uint8_t)~0x04;
    p->mode = 0;
    p->timer = (uint8_t)(h->type & 0x7F);                     /* $82:A78E */
    p->f34 &= (uint8_t)~0x80;
    go(p, ST_HURT);
}

void player_knock(PlayerObj *p, uint8_t kind)
{
    p->timer = kind;
    p->f34 &= (uint8_t)~0x80;
    p->state = ST_HURT;
    p->sub = 0;
}

void player_held(PlayerObj *p, World *w, uint8_t anim, uint16_t holder)
{
    obj_health_bar(w, p->base, holder);                         /* $82:CDF3: the holder's bar (its +6F) */
    release(p, w);                                              /* $80:F4FE */
    player_drop_weapon(p, w);                                   /* $82:A040 */
    p->xfrac = p->yfrac = p->hfrac = 0;
    p->mode = 0;
    p->f34 |= 0x80;
    p->state = 0x20;
    set_anim(p, anim);                                          /* $82:9CA5 */
}

void player_grabbed(PlayerObj *p, World *w, uint16_t holder)
{
    player_held(p, w, 0x66, holder);                                    /* $82:A646 */
}

void player_add_life(PlayerObj *p)
{
    p->lives = (uint8_t)bcd_add16(p->lives, 1);
    eng_sound(0x3F);
    eng_lives_hud(p);                                           /* $82:CC98 */
}

void player_heal(PlayerObj *p, uint8_t index)
{
    uint16_t h = (uint16_t)(p->health + data16(0x82F8FBu + index));
    p->health = h < p->health_max ? h : p->health_max;
}

/* $82:A166: extra life when the score passes the next threshold */
static void extra_life(PlayerObj *p)
{
    if (p->extend_at > p->score) return;
    p->extend_at = bcd_add16(p->extend_at, 0x20);
    player_add_life(p);
}


/* ---- scripted actions (camera programs): states $22-$28 ---- */

static void next_sub(PlayerObj *p) { p->sub += 2; p->step = 0; }   /* $82:A37F */

/* add the speeds to the position */
static void glide(PlayerObj *p)
{
    uint32_t v = (((uint32_t)p->x << 16) | p->xfrac) + (((uint32_t)p->vx << 16) | p->vxfrac);
    p->x = (uint16_t)(v >> 16); p->xfrac = (uint16_t)v;
    v = (((uint32_t)p->y << 16) | p->yfrac) + (((uint32_t)p->vy << 16) | p->vyfrac);
    p->y = (uint16_t)(v >> 16); p->yfrac = (uint16_t)v;
}

/* height +/- the x speed (kind 1 down, 2 and 4 up). FF2's floor check after
 * kinds 1 and 2 reads and clears the absolute address $0019, not the
 * player's height, so the height is not clamped. */
static void climb(PlayerObj *p, int down)
{
    uint32_t h = ((uint32_t)p->height << 16) | p->hfrac, v = ((uint32_t)p->vx << 16) | p->vxfrac;
    h = down ? h - v : h + v;
    p->height = (uint16_t)(h >> 16); p->hfrac = (uint16_t)h;
}

void player_walk_to(PlayerObj *p, uint16_t x, uint16_t y, uint8_t kind)
{
    uint16_t d = (uint16_t)(x - p->x);
    p->mode = 0;
    p->tx = x; p->ty = y;
    p->timer = kind;
    if (kind == 1) p->height = (d & 0x8000) ? (uint16_t)-d : d;
    else if (kind == 2) p->height = (d & 0x8000) ? d : (uint16_t)-d;
    p->dir = heading_between(p->x, p->y, x, y);                  /* $81:884B */
    p->facing = (uint8_t)(p->dir >> 7);                           /* $81:88E8 */
    p->flags &= (uint8_t)~0x20;
    p->state = 0x22;
    p->sub = 0;
}

static void st_walk_to(PlayerObj *p, World *w)                    /* $82:BFD3 */
{
    switch (p->sub) {
    case 0:                                                       /* $82:C03C */
        p->speed = 0x100;
        set_anim(p, 0x0C);
        next_sub(p);
        /* fall through */
    case 2:                                                       /* $82:C04C */
        anim_advance(&p->an);
        ENG_TRACE(0x8188AA, 8);
        p->dir = heading_turn(p->dir, heading_between(p->x, p->y, p->tx, p->ty), 8);   /* $81:88AA */
        ENG_TRACE(0x8188F3, 0);
        heading_speeds(p->dir, p->speed, &p->vxfrac, &p->vx, &p->vyfrac, &p->vy);       /* $81:88F3 */
        glide(p);
        if (p->timer == 1) climb(p, 1);
        else if (p->timer == 2 || p->timer == 4) climb(p, 0);
        if (p->on_object && !stand_on(p, w)) { p->on_object = 0; p->sub = 4; return; }
        if ((uint16_t)(p->tx - p->x + 2) >= 4 || (uint16_t)(p->ty - p->y + 2) >= 4) return;
        if (p->timer == 1 || p->timer == 2) { p->hfrac = 0; p->height = 0; }
    arrived:
        set_anim(p, 6);
        p->flags |= 0x20;
        p->sub = 0x0A;
        return;
    case 4:                                                       /* $82:C127: stepped off an object */
        p->vxfrac = p->vx = p->vyfrac = p->vy = p->vzfrac = p->vz = 0;
        set_anim(p, 0x48);
        next_sub(p);
        /* fall through */
    case 6:                                                       /* $82:C13E */
        if (fall(p, w, 0) == 2) return;
        land(p, w);
        p->hfrac = 0; p->height = 0;
        goto arrived;
    case 8:                                                       /* $82:C15B */
        anim_advance(&p->an);
        if (anim_last_frame(&p->an)) p->sub = 0;
        return;
    default:                                                      /* $82:C16C */
        return;
    }
}

void player_hop(PlayerObj *p)
{
    set_anim(p, 0x12);
    p->flags &= (uint8_t)~0x20;
    p->state = 0x24;
    p->sub = 0;
}

static void st_hop(PlayerObj *p, World *w)                        /* $82:C16D */
{
    switch (p->sub) {
    case 0:                                                       /* $82:C18F */
        if (!anim_last_frame(&p->an)) { anim_advance(&p->an); return; }
        set_anim(p, 0x24);
        next_sub(p);
        return;
    case 2:                                                       /* $82:C1A9 */
        anim_advance(&p->an);
        fall(p, w, 0xFFFF);
        if ((p->vz & 0x8000) && (p->height & 0x8000)) {
            p->hfrac = 0; p->height = 0;
            set_anim(p, 0x18);
            next_sub(p);
        }
        return;
    case 4:                                                       /* $82:C1CE */
        if (!anim_last_frame(&p->an)) { anim_advance(&p->an); return; }
        set_anim(p, 6);
        p->timer = 0x10;
        next_sub(p);
        return;
    default:                                                      /* $82:C1EE */
        if (p->timer && --p->timer == 0) p->flags |= 0x20;
        return;
    }
}

void player_pose(PlayerObj *p)
{
    set_anim(p, 0x30);
    p->flags &= (uint8_t)~0x20;
    p->state = 0x26;
    p->sub = 0;
}

static void st_pose(PlayerObj *p)                                 /* $82:C1FD */
{
    if (p->sub != 0) return;
    anim_advance(&p->an);
    if (!anim_last_frame(&p->an)) return;
    p->flags |= 0x20;
    next_sub(p);
}

void player_leap(PlayerObj *p)
{
    set_anim(p, 0x3C);
    p->vxfrac = 0xA000; p->vx = 3;
    p->vyfrac = 0; p->vy = 0;
    p->vzfrac = 0xC000; p->vz = 4;
    p->flags &= (uint8_t)~0x20;
    p->mode = 0;
    p->state = 0x28;
    p->sub = 0;
}

static void st_leap(PlayerObj *p, World *w)                       /* $82:C232 */
{
    switch (p->sub) {
    case 0:                                                       /* $82:C270 */
        anim_advance(&p->an);
        fall(p, w, 0xFFFF);
        if (!(p->height & 0x8000)) return;
        p->height = 0;
        set_anim(p, 0x18);
        next_sub(p);
        return;
    case 2:                                                       /* $82:C28F */
        anim_advance(&p->an);
        if (!anim_last_frame(&p->an)) return;
        set_anim(p, 6);
        p->flags |= 0x20;
        next_sub(p);
        return;
    default:
        return;
    }
}

void player_release_script(PlayerObj *p, World *w)
{
    p->f34 &= (uint8_t)~0x80;
    if (physics_probe_obj(w->phys, p) != 2) go(p, ST_IDLE);   /* $82:A680 */
    else go(p, 0x0A);                                                       /* $82:A6E7 */
}

/* $82:9C90 (a player's +12, from a boss's knock-out $81:82AC): let go of the held object
 * when active and holding */
void player_let_go(PlayerObj *p, World *w)
{
    if (!(p->flags & 0x80) || !p->holding) return;
    release(p, w);                                                          /* $80:F4FE */
    player_release_script(p, w);                                            /* $82:A658 */
}

void player_update(PlayerObj *p, World *w, const Pad *pad)
{
    p->pad_last = *pad;
    if (p->flags & 0x80) {
        p->prev_health = p->health;
        if (p->fa3 & 1) {
            p->fa3 &= (uint8_t)~1;
            extra_life(p);
            eng_score_hud(p);
        }
        if (p->combo_window) p->combo_window--;
        if (p->special_wait) p->special_wait--;
        if (p->hitstop) {
            p->hitstop--;
            goto after;
        }
        if (p->invuln) {
            p->f34 ^= 0x80;
            if ((w->tick_a & 1) && --p->invuln == 0) p->f34 &= (uint8_t)~0x80;
        }
    }
    switch (p->state) {
    case ST_IDLE: st_idle(p, w, pad); break;
    case ST_WALK: st_walk(p, w, pad); break;
    case ST_STOP: st_stop(p, w, pad); break;
    case ST_JUMP: st_jump(p, w, pad); break;
    case ST_LAND: st_land(p, w, pad); break;
    case ST_ATTACK: st_attack(p, w, pad); break;
    case ST_DROP: case ST_BLOCKED: case ST_FALL: st_fall(p, w); break;
    case ST_HURT: st_hurt(p, w); break;
    case ST_GETUP: st_getup(p, w, pad); break;
    case ST_DEAD: st_dead(p, w); break;
    case ST_HOLD: st_hold(p, w, pad); break;
    case 0x02: st_enter(p); break;
    case 0x00: case 0x04:                                      /* out of the game: join $82:A335, continue $82:A492 */
        if (w->shell) break;                                   /* the arcade shell's (shell_engine.c) */
        player_unported = __LINE__;
        return;
    case 0x20: break;                                          /* $82:A619: nothing */
    case 0x22: st_walk_to(p, w); break;
    case 0x24: st_hop(p, w); break;
    case 0x26: st_pose(p); break;
    case 0x28: st_leap(p, w); break;
    default: player_unported = __LINE__; return;
    }
after:
    /* $82:A072: weapon overlay */
    if ((p->flags & 0x80) && p->f4e == 0) {
        if ((p->weapon & 0x80) || !weapon_place(p)) p->f34 &= (uint8_t)~0x02;
        else p->f34 |= 0x02;
    }
}

void player_anim(PlayerObj *p, uint8_t id) { set_anim(p, id); }
