/* Engine glue: running the verified subsystems on game objects. */
#ifndef GLUE_H
#define GLUE_H

#include <stddef.h>
#include "../ai/ff2_world.h"
#include "physics.h"
#include "react.h"
#include "../ai/engine.h"

/* $80:F058 on an enemy: returns the physics result byte */
uint8_t obj_move(Enemy *e, World *w, uint16_t mode);
/* $80:F4CA: move, apply gravity, probe the ground; returns the probe result
 * (2 = still in the air) */
uint8_t obj_fall(Enemy *e, World *w, uint16_t mode);
/* $80:F4F1: land on the probed surface */
void obj_land(Enemy *e, World *w);

/* $81:826E: the object's type descriptor +0C entry (reaction finished) */
void obj_done(Enemy *e, World *w, uint8_t which);
/* $81:827C: type descriptor +10, down for good (the thug's $81:82A3: dying) */
void obj_ko(Enemy *e, World *w);
/* $81:82AC (a boss's +10) called directly: down for good, every other enemy with it */
void obj_boss_down(Enemy *e, World *w);
/* $82:D021 with D = `base`: score for a player */
void obj_award(World *w, uint16_t base, uint8_t index);
/* $80:F426: reset an object's draw and fight state */
void obj_reset(Enemy *e, World *w);
/* $80:F35F: spawn an object of `type` in a free enemy slot (from $D737 on);
 * `level_sel` 0 = $ADD8, else $83:DAB5[level_sel * 4 + $ADD0]. Runs the
 * type's init. Returns the object, or 0 when every slot is taken. */
Enemy *obj_spawn(World *w, uint8_t type, uint8_t sub, uint8_t level_sel, uint16_t x, uint16_t y, uint16_t z);
/* $82:9C3F: hit spark (type $11) at x, depth y, height z */
void obj_hit_spark(World *w, uint16_t x, uint16_t y, uint16_t z);
/* $82:9C3F with A = `sub` ($82:9C63: 1) */
void obj_spark(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z);
/* obj_spawn(w, $11, sub, 0, x, y, z): a spark as obj_spawn makes it (no $201F store, as obj_spark's), without its
 * descriptor read and dispatch; -DSPAWN_GENERIC: obj_spawn */
#ifndef SPAWN_GENERIC
void obj_spawn_spark(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z);
#else
#define obj_spawn_spark(w, sub, x, y, z) ((void)obj_spawn((w), 0x11, (sub), 0, (x), (y), (z)))
#endif
/* obj_break_wall's n debris pieces (type $19, sub-type sub, all at x, y, z), as n obj_spawn calls */
void obj_debris(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z, int n);
/* spark per frame (descriptor $81:E904 +02, $82:D1BD) */
void spark_update(Enemy *e);
/* any object by its slot address (players and enemies) */
int obj_body(World *w, uint16_t base, Body *b);          /* 0 if no such object */
/* the enemy's physics view. xfrac, x, yfrac, y and vxfrac, vx, vyfrac, vy are
 * runs of words in both structures: each run goes as two longs (word aligned,
 * which a 68000 long access needs) */
typedef uint32_t __attribute__((may_alias)) glue_u32;
typedef char enemy_fx_ok[offsetof(Enemy, x) - offsetof(Enemy, xfrac) == 2 && offsetof(Enemy, y) - offsetof(Enemy, yfrac) == 2 &&
                        offsetof(Enemy, vx) - offsetof(Enemy, vxfrac) == 2 && offsetof(Enemy, vy) - offsetof(Enemy, vyfrac) == 2 &&
                        offsetof(Enemy, height) - offsetof(Enemy, hfrac) == 2 && offsetof(Enemy, vz) - offsetof(Enemy, vzfrac) == 2 &&
                        offsetof(Enemy, xfrac) % 2 == 0 && offsetof(Enemy, yfrac) % 2 == 0 && offsetof(Enemy, hfrac) % 2 == 0 &&
                        offsetof(Enemy, vxfrac) % 2 == 0 && offsetof(Enemy, vyfrac) % 2 == 0 && offsetof(Enemy, vzfrac) % 2 == 0 ? 1 : -1];   /* fx_get / fx_put */
typedef char glue_runs_ok[offsetof(Enemy, y) - offsetof(Enemy, xfrac) == 6 && offsetof(Body, y) - offsetof(Body, xfrac) == 6 &&
                          offsetof(Enemy, vy) - offsetof(Enemy, vxfrac) == 6 && offsetof(Body, vy) - offsetof(Body, vxfrac) == 6 ? 1 : -1];
static inline void enemy_body(const Enemy *e, Body *b)
{
    const glue_u32 *p = (const glue_u32 *)&e->xfrac, *v = (const glue_u32 *)&e->vxfrac;
    glue_u32 *q = (glue_u32 *)&b->xfrac, *w = (glue_u32 *)&b->vxfrac;
    b->base = e->base; b->flags = e->flags; b->facing = e->facing; b->anim_flags = e->an.flags33;
    q[0] = p[0]; q[1] = p[1];                 /* between Body byte neighbours: GCC pairs neighbouring byte stores through a shifted register */
    b->f0a = e->f0a; b->box = e->box;
    b->height = e->height;
    w[0] = v[0]; w[1] = v[1];
    b->mode = e->mode; b->box_table = e->box_table; b->half_depth = e->half_depth;
}
/* enemy_body in two parts: the fields physics_step reads and writes when it calls no physics_blocker (step_reads_body
 * 0), and the rest */
static inline void enemy_motion(const Enemy *e, Body *b)
{
    const glue_u32 *p = (const glue_u32 *)&e->xfrac, *v = (const glue_u32 *)&e->vxfrac;
    glue_u32 *q = (glue_u32 *)&b->xfrac, *w = (glue_u32 *)&b->vxfrac;
    q[0] = p[0]; q[1] = p[1];
    b->height = e->height;
    w[0] = v[0]; w[1] = v[1];
}
static inline void enemy_body_rest(const Enemy *e, Body *b, int all)
{
    b->base = e->base; b->facing = e->facing; b->anim_flags = e->an.flags33; b->box = e->box;
    b->box_table = e->box_table; b->half_depth = e->half_depth;
    if (all) { b->flags = e->flags; b->f0a = e->f0a; b->mode = e->mode; }
}
/* enemy_body without the base, for PhysWorld.bodies: game_frame sets each Body's base once (its enemy's slot address,
 * which never changes; game/engine/frame.c). -DBODY_BASE_COPY: the base too, every copy */
static inline void enemy_body_kept(const Enemy *e, Body *b)
{
#ifdef BODY_BASE_COPY
    enemy_body(e, b);
#else
    const glue_u32 *p = (const glue_u32 *)&e->xfrac, *v = (const glue_u32 *)&e->vxfrac;
    glue_u32 *q = (glue_u32 *)&b->xfrac, *w = (glue_u32 *)&b->vxfrac;
    b->flags = e->flags; b->facing = e->facing; b->anim_flags = e->an.flags33;
    q[0] = p[0]; q[1] = p[1];
    b->f0a = e->f0a; b->box = e->box;
    b->height = e->height;
    w[0] = v[0]; w[1] = v[1];
    b->mode = e->mode; b->box_table = e->box_table; b->half_depth = e->half_depth;
#endif
}
/* the object's damage table (+78) and level (+7B) */
void obj_stats(World *w, uint16_t base, uint32_t *table, uint8_t *level);
/* $81:8259: the object's type descriptor +06 (was hit) */
void obj_was_hit(World *w, uint16_t base, const HitInfo *h);
/* $82:CDF3 with D = `holder`: the HUD health bar shows `obj`; obj's +6F = health. Every call goes to the host's
 * eng_health_bar when it is set (the sandbox queues the hit for the holder's panel there, as FF2's $82:CDF3 does, and
 * calls obj_health_bar_set itself), else to obj_health_bar_set */
void obj_health_bar(World *w, uint16_t holder, uint16_t obj);
/* the port's part of $82:CDF3: obj's +6F = health */
void obj_health_bar_set(World *w, uint16_t holder, uint16_t obj);
extern void (*eng_health_bar)(World *w, uint16_t holder, uint16_t obj);
/* debug trace of engine events (pc, A); null in the game */
extern void (*eng_trace)(uint32_t pc, uint16_t a);
/* 1 when a host may act on pc: the PC hosts (bot_host, frame_check) trace every event; the 68000 build's only host is
 * the sandbox, whose sandbox_trace acts on trace_pcs.h's pcs and returns at once for any other, so a call site with
 * another pc (a constant: the test folds) makes no call there. -DTRACE_ALL: every event on the 68000 too */
#include "trace_pcs.h"
#define ENG_TRACE_IS(p) || pc == (p)
static inline __attribute__((always_inline)) int eng_trace_on(uint32_t pc)
{
#if defined(__m68k__) && !defined(TRACE_ALL)
    return 0 ENG_TRACE_PCS(ENG_TRACE_IS);
#else
    (void)pc;
    return 1;
#endif
}
/* eng_trace(pc, a) when it is set and the host may act on pc */
#define ENG_TRACE(pc, a) do { if (eng_trace_on(pc) && eng_trace) eng_trace((pc), (a)); } while (0)
extern int glue_unported;   /* set to the line of a path not ported yet */
/* $80:F660 (D = the holder): where the held object goes: at the holder, out
 * along x by its offset (+0F, mirrored by the holder's facing) in steps of at
 * most 8 px with a stage probe after each, up by its height offset (+17) when
 * that is positive. The caller traces $80:F660 and checks there is one. */
void obj_place_held(World *w, uint16_t hx, uint16_t hy, uint16_t hz, uint8_t hfacing,
                    uint16_t offx, uint16_t offz, uint16_t *x, uint16_t *y, uint16_t *z);
/* $80:FB0B (margin $20) / $80:FB12 (margin $B0): the object has left the
 * camera window, by the margin, on a side the current section watches */
#ifdef OFF_SCREEN_CALL
int obj_off_screen(const Enemy *e, const World *w, uint16_t margin);
/* the same with the sides given ($80:FAFD: margin $20, every side $0F) */
int obj_off_screen_sides(const Enemy *e, const World *w, uint16_t margin, uint8_t sides);
#else
/* (inline, the call cost more than the tests; -DOFF_SCREEN_CALL: out of line in glue.c) the same with the sides given
 * ($80:FAFD: margin $20, every side $0F) */
static inline int obj_off_screen_sides(const Enemy *e, const World *w, uint16_t margin, uint8_t sides)
{
    uint16_t dx = (uint16_t)(e->x - w->cam_x);
    uint16_t dy = (uint16_t)(e->y - e->height - w->cam_y);
    if ((sides & 1) && ((uint16_t)(dy - 0xFFC0) & 0x8000)) return 1;
    if ((sides & 2) && !((uint16_t)(dy - 0x0140) & 0x8000)) return 1;
    if ((sides & 4) && ((uint16_t)(dx + margin) & 0x8000)) return 1;
    if ((sides & 8) && !((uint16_t)((uint16_t)(dx - margin) - 0x0100) & 0x8000)) return 1;
    return 0;
}
static inline int obj_off_screen(const Enemy *e, const World *w, uint16_t margin)
{
    return obj_off_screen_sides(e, w, margin, data8(0x83DB46u + w->section));
}
#endif
/* $82:84A2 ($AD98 = 2) / $82:84A8 ($AD98 = 3): the first object, players
 * first (player 3 after players 1 and 2), then $1170 on, whose box overlaps
 * `self`'s current box; only `self` itself is skipped. `min_mode` is $AD98.
 * 0 when none (or no own box). */
uint16_t obj_first_hit(World *w, const Body *self, uint8_t min_mode, uint16_t *hit_x, uint16_t *hit_z);
/* $82:DFF8: a hazard's touch. The first object whose box meets this one's
 * ($82:84A2) is hit by it (type 4, index 0, mode 4, this object's damage
 * table; facing this object), if it is a fighter or the car (type up to $10);
 * a player hit shows this object's health bar. 1 when any box met. */
int obj_touch_hit(Enemy *e, World *w);
/* stage 1's enemy types whose descriptor +08, +0E and +10 are the thug's
 * ($81:89DC, $81:829A reaction $12, $81:82A3 reaction $18) */
int thug_family(uint16_t desc);
/* the enemies that may pass the combat scan's first tests this frame (game/engine/frame.c) */
extern uint16_t eng_hittable;
#ifndef BOXED_ALL
extern uint16_t eng_boxed;
#endif
/* one enemy-area object's per-frame routine, by its type descriptor (+02) */
void enemy_update(Enemy *e, World *w);
/* game_frame's form for slot i: the routine enemy_update would pick, kept per slot with the descriptor it was
 * picked for and picked again when the slot's descriptor changes (enemy_update_fn), then called. -DUPDATE_SWITCH (and
 * -DUPDATE_CHAIN): enemy_update every time */
typedef void (*EnemyFn)(Enemy *e, World *w);
#if !defined(UPDATE_CHAIN) && !defined(UPDATE_SWITCH)
EnemyFn enemy_update_fn(uint16_t desc);
extern uint16_t eng_upd_desc[14];
extern EnemyFn eng_upd_fn[14];
static inline void enemy_update_at(Enemy *e, World *w, int i)
{
    uint16_t d = e->desc;
    if (d != eng_upd_desc[i]) { eng_upd_desc[i] = d; eng_upd_fn[i] = enemy_update_fn(d); }
    eng_upd_fn[i](e, w);
}
#else
static inline void enemy_update_at(Enemy *e, World *w, int i) { (void)i; enemy_update(e, w); }
#endif
/* an object's type removal (descriptor +04) */
void obj_remove(Enemy *e, World *w);
extern void (*eng_award_trace)(uint16_t base, uint8_t index);

#endif
