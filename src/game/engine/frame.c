/*
 * One FF2 game frame ($80:DAD5), in FF2's order: tick, clear the attacker
 * list ($82:8000), the players ($82:A29D), the enemy-area objects ($80:F2B2,
 * which also counts invulnerability down every other frame), the draw pass's
 * frame fields ($82:E161 / $82:E211) and held-object placement ($82:E366),
 * cleanup of removed objects ($80:F309)
 * and the combat resolver ($82:8017), with the level script, camera, stage
 * time, enemy level ramp, screen shake, GO reminder and wall probes in between
 * (game/engine/level.c, stage.c). FF2's HUD tile writes and palette effects
 * are not ported: the CPS-1 build draws its own.
 */
#include "frame.h"
#include "glue.h"
#include "physics.h"
#include "../ai/engine.h"
#include "../ai/thug.h"
#include "level.h"
#include "stage.h"
#include "scenery.h"
#include "container.h"
#include "car.h"
#include "area.h"
#include "ending.h"
#include "../ai/grappler.h"
#include "../ai/stalker.h"
#include "../ai/charger.h"
#include "../ai/leaper.h"
#include "../ai/wrestler.h"
#include "../ai/stomper.h"

#define THUG_DESC 0x89E3
#define SPARK_DESC 0xE904

void combat_frame_start(void);
void combat_frame(World *w);

#ifndef FRAME_FIELDS_READ
#ifdef FRAME_CACHE_CHECK
unsigned long frame_cache_n, frame_cache_bad;   /* a check: the frame fields compared with the entry's bytes, those differing */
#endif
/* the box and attack ids load_frame read with the frame (fbox, fatt); -DFRAME_FIELDS_READ: read from the frame entry
 * here every frame. -DFRAME_CACHE_CHECK compares the two on every call (glue_unported on a difference) */
static inline __attribute__((always_inline)) void frame_fields(Anim *a, uint8_t *box, uint8_t *attack)
{
    a->flags33 = a->flags;
    if (!(a->flags & 1)) return;
#ifdef FRAME_CACHE_CHECK
    {
        uint8_t b = a->fbox, t = a->fatt;
        anim_frame_ids(a);
        frame_cache_n++;
        if (a->fbox != b || a->fatt != t) { frame_cache_bad++; glue_unported = __LINE__; }
    }
#endif
    *box = a->fbox;
    *attack = a->fatt;
}
#else
static void frame_fields(Anim *a, uint8_t *box, uint8_t *attack)
{
    uint32_t f;
    a->flags33 = a->flags;
    if (!(a->flags & 1)) return;
    f = ((uint32_t)a->frame_bank << 16) | a->frame;
#if defined(FF2_FLAT_DATA) && !defined(DATA_MASKED) && !defined(FRAME_DATA_AT)
    {   /* data_at(f) with its bank's end from a table: (f >> 1) & $38000 is (bank & 7) << 15 for any 16-bit offset;
         * -DFRAME_DATA_AT: data_at */
        static const uint8_t *const bank_end[8] = {
            ff2_data + 0x08000, ff2_data + 0x10000, ff2_data + 0x18000, ff2_data + 0x20000,
            ff2_data + 0x28000, ff2_data + 0x30000, ff2_data + 0x38000, ff2_data + 0x40000 };
        const uint8_t *q = bank_end[a->frame_bank & 7] + (int16_t)(a->frame | 0x8000);
        (void)f;
        *box = q[1];
        *attack = q[2];
    }
#elif defined(FF2_FLAT_DATA)
    {
        const uint8_t *q = data_at(f);                        /* the frame entry's +1, +2 from one address */
        *box = q[1];
        *attack = q[2];
    }
#else
    *box = data8(f + 1);
    *attack = data8(f + 2);
#endif
}

#endif

/* bit n: enemy n may pass the combat scan's first tests (active, +0A 0, +65 >= 2, a frame and a box) as the frame
 * fields leave them; a superset (all set) when not known. Read by combat_frame (combat_glue.c) */
uint16_t eng_hittable = 0x3FFF;

void frame_fields_enemy(Enemy *e) { frame_fields(&e->an, &e->box, &e->f54); }
void frame_fields_player(PlayerObj *p) { frame_fields(&p->an, &p->box, &p->attack); }

#ifdef BODY_CHECK
static Body body_shadow[14];   /* the full copy the live Bodies stand for (frame_bodies_players) */
static void bodies_into(World *w, Body *b)
{
    Body *end;
    Enemy *const *ep = w->enemies;
    int n = w->phys->body_count < 14 ? w->phys->body_count : 14;   /* (the copies cannot change these) */
    for (end = b + n; b != end; b++) {
        const Enemy *e = *ep++;
        uint8_t f = e->flags;
        if (f & 0x80) enemy_body(e, b);
        else { b->flags = f; b->base = e->base; }
    }
}
#endif

/* the Bodies copied from the enemies (as the check's bodies_into), the solid mask made on the way (a Body's flags
 * are its object's +00) */
void frame_bodies(World *w)
{
    PhysWorld *p = w->phys;
    Body *b = p->bodies, *end;
    Enemy *const *ep = w->enemies;
    uint16_t m = 0, k = 0, bit = 1;
    int n = p->body_count < 14 ? p->body_count : 14;
    for (end = b + n; b != end; b++, bit = (uint16_t)(bit << 1)) {
        const Enemy *e = *ep++;
        uint8_t f = e->flags;
        if (f & 0x80) { enemy_body(e, b); BODY_FRESH(p->bodies, b); }
        else { b->flags = f; b->base = e->base; }
        if (f & 0x08) { m |= bit; if (body_can_block(b)) k |= bit; }
    }
    p->solid = m;
    p->blk = k;
    p->solid_known = 1;
}

#if !defined(LOOPS_ROLLED) && !defined(BODY_FULL)
/* a solid enemy's Body copy and its can-block test, out of line for the unrolled slot loops below (a solid active enemy
 * is the rare case: inline, each of the 14 copies would carry the whole copy) */
static __attribute__((noinline)) uint16_t body_kept_blk(const Enemy *e, Body *b, Body *bodies)
{
    enemy_body_kept(e, b); BODY_FRESH(bodies, b);
    (void)bodies;
    return body_can_block(b);
}
#endif
#ifndef BODY_FULL
/* the Bodies the enemy loop reads: there only physics reads them (physics_blocker and the blocked call), and only
 * solid ones (+00 bit 3), so a Body not solid and active keeps its flags (the scan skips it) and base; the players
 * get the full copy (frame_bodies_players, eng_bodies_snapshot). -DBODY_FULL: full copies everywhere. */
/* grab: also eng_grab, the enemies player_grab_target's live loop can take (active, +0A 0, +65 >= 3, height < 4) */
/* the Bodies' bases (each its enemy's slot address, which never changes), set while the masks are not kept yet (a
 * host's first frame, or after it cleared PhysWorld): the copies below then leave the base as it is
 * (enemy_body_kept). -DBODY_BASE_COPY: the base in every copy */
static __attribute__((noinline)) void bodies_bases(World *w)
{
    PhysWorld *p = w->phys;
    int i, n = p->body_count < 14 ? p->body_count : 14;
    for (i = 0; i < n; i++) p->bodies[i].base = w->enemies[i]->base;
}
static inline __attribute__((always_inline)) void bodies_solid(World *w, int grab)
{
    PhysWorld *p = w->phys;
    Body *b = p->bodies, *end;
    Enemy *const *ep = w->enemies;
    uint16_t m = 0, k = 0, g = 0, bit = 1;
    int n = p->body_count < 14 ? p->body_count : 14;
#ifndef BODY_BASE_COPY
    if (!p->solid_known) bodies_bases(w);
#endif
#define BODIES_SOLID_SLOT(e, b, bit, call) do { \
        uint8_t f = (e)->flags; \
        if (grab && (f & 0x80) && !(e)->f0a && (e)->mode >= 3 && (e)->height < 4) g |= (bit); \
        if ((f & 0x88) == 0x88) { \
            m |= (bit); \
            if (call ? BODY_KEPT_BLK(e, b, p->bodies) : (enemy_body_kept((e), (b)), BODY_FRESH(p->bodies, (b)), body_can_block(b))) k |= (bit); \
        } \
        else { \
            (b)->flags = f; \
            BODIES_SOLID_BASE(e, b); \
            if (f & 0x08) m |= (bit); \
            if (f & 0x80) BODY_STALE(p->bodies, (b));         /* a full copy would have copied it */ \
        } \
    } while (0)
#ifndef LOOPS_ROLLED
#define BODY_KEPT_BLK(e, b, bodies) body_kept_blk((e), (b), (bodies))
#else
#define BODY_KEPT_BLK(e, b, bodies) 0
#endif
#ifdef BODY_BASE_COPY
#define BODIES_SOLID_BASE(e, b) ((b)->base = (e)->base)
#else
#define BODIES_SOLID_BASE(e, b) ((void)0)
#endif
#ifndef LOOPS_ROLLED
    if (grab && n == 14) {                                    /* (before a player, every host's count: unrolled) */
        int i;
#pragma GCC unroll 14
        for (i = 0; i < 14; i++) BODIES_SOLID_SLOT(ep[i], &b[i], (uint16_t)(1u << i), 1);
    } else
#endif
    for (end = b + n; b != end; b++, bit = (uint16_t)(bit << 1)) {
        const Enemy *e = *ep++;
        BODIES_SOLID_SLOT(e, b, bit, 0);
    }
#undef BODIES_SOLID_SLOT
#undef BODIES_SOLID_BASE
#undef BODY_KEPT_BLK
    p->solid = m;
    p->blk = k;
    p->solid_known = 1;
    if (grab) eng_grab = g;
}
static void frame_bodies_solid(World *w) { bodies_solid(w, 0); }

/* before a player: the solid Bodies copied, the others left to the live enemies (player_grab_target reads them
 * there) until an enemy is taken writable (eng_touch, which then makes the full copy) */
static void frame_bodies_players(World *w)
{
    bodies_solid(w, 1);
    eng_bodies_live = 1;
#ifndef SNAPSHOT_FULL
    eng_grab_kept = 0;
#endif
#ifdef BODY_CHECK
    bodies_into(w, body_shadow);
#endif
}
#else
#define frame_bodies_solid frame_bodies
#define frame_bodies_players frame_bodies
#endif

#ifdef BODY_CHECK
/* a check (not FF2): where game_frame keeps the Bodies (no enemy taken
 * writable since the last copy), a full copy must equal them byte for byte */
unsigned long body_check_n, body_check_bad;
void body_check_live(World *w);
static void body_check(World *w)
{
    Body t[14];
    const unsigned char *x = (const unsigned char *)t, *y = (const unsigned char *)w->phys->bodies;
    if (eng_bodies_live) { body_check_live(w); return; }
    unsigned short k, n = (unsigned short)((w->phys->body_count < 14 ? w->phys->body_count : 14) * sizeof(Body));
    for (k = 0; k < n; k++) ((unsigned char *)t)[k] = y[k];
    bodies_into(w, t);
    body_check_n++;
    for (k = 0; k < n; k++) if (x[k] != y[k]) { body_check_bad++; break; }
}
/* while the Bodies are live: a full copy now must equal the one made when they were left live */
void body_check_live(World *w)
{
    Body t[14];
    const unsigned char *x = (const unsigned char *)t, *y = (const unsigned char *)body_shadow;
    unsigned short k, n = (unsigned short)((w->phys->body_count < 14 ? w->phys->body_count : 14) * sizeof(Body));
    for (k = 0; k < n; k++) ((unsigned char *)t)[k] = y[k];
    bodies_into(w, t);
    body_check_n++;
    for (k = 0; k < n; k++) if (x[k] != y[k]) { body_check_bad++; break; }
}
#endif

/* $82:E366 (in the draw pass $82:E2B0, after the frame fields and before
 * the cleanup and the combat resolver): every object the draw pass reaches
 * (active, +34 bit 7 clear) that holds another (+73) puts it at its own x
 * +/- the held object's +0F (minus when the holder faces left), depth + its
 * +13, height + its +17, in the order of the draw list (by depth +15, the
 * largest first). Objects 0 to np - 1 are the players, then the enemies. */
static void holds_place(World *w, int *order, uint16_t *oy, int n);
#ifdef HOLDS_APART
static void place_holds(World *w)
{
    int order[17], n = 0, i;
    uint16_t oy[17];
    int np = world_players(w);
    for (i = 0; i < np; i++) {
        const PlayerObj *p = w->players[i];
        if ((p->flags & 0x80) && !(p->f34 & 0x80) && p->holding) { oy[n] = p->y; order[n++] = i; }
    }
    for (i = 0; i < 14; i++) {
        const Enemy *e = w->enemies[i];
        if ((e->flags & 0x80) && !(e->f34 & 0x80) && e->held_by) { oy[n] = e->y; order[n++] = np + i; }
    }
    holds_place(w, order, oy, n);
}
#endif

/* the holders found (objects 0 to np - 1 the players, then the enemies), placed */
static void holds_place(World *w, int *order, uint16_t *oy, int n)
{
    int i, j, np = world_players(w);
    for (i = 1; i < n; i++) {                                 /* by depth, the largest first */
        int t = order[i];
        uint16_t ty = oy[i];
        for (j = i - 1; j >= 0 && oy[j] < ty; j--) { order[j + 1] = order[j]; oy[j + 1] = oy[j]; }
        order[j + 1] = t; oy[j + 1] = ty;
    }
    for (i = 0; i < n; i++) {
        int k = order[i], ph;
        uint16_t hx, hy, hz, held;
        uint8_t facing;
        if (k < np) {
            const PlayerObj *p = w->players[k];
            hx = p->x; hy = p->y; hz = p->height; facing = p->facing; held = p->holding;
        } else {
            const Enemy *e = w->enemies[k - np];
            hx = e->x; hy = e->y; hz = e->height; facing = e->facing; held = e->held_by;
        }
        ph = held == w->players[0]->base ? 0 : held == w->players[1]->base ? 1 : np == 3 && held == w->players[2]->base ? 2 : -1;
        if (ph >= 0) {
            PlayerObj *t = w->players[ph];
            t->height = (uint16_t)(hz + t->hfrac);
            t->y = (uint16_t)(hy + t->yfrac);
            t->x = (uint16_t)(facing ? hx - t->xfrac : hx + t->xfrac);
        } else {
            Enemy *t = world_enemy(w, held);
            if (!t) continue;
            t->height = (uint16_t)(hz + t->hfrac);
            t->y = (uint16_t)(hy + t->yfrac);
            t->x = (uint16_t)(facing ? hx - t->xfrac : hx + t->xfrac);
        }
    }
}

int game_frame(World *w, const Pad *pads)
{
    int i, np = world_players(w);
#if !defined(REMOVE_SCAN) && !defined(HOLDS_APART)
    uint8_t any_flags;
#endif
    w->tick_a++;
    if (!(w->no_effects & 0x80) && stage_time_tick(w)) stage_time_out(w);
    combat_frame_start();
    level_script(w);
    /* The physics sees the enemies through Body copies: rebuilt before each
     * player (player 2 sees what player 1 changed: an enemy player 1 grabbed
     * has +65 = 2 and cannot be grabbed again, as FF2's live reads give) and
     * after them, then each enemy's own copy after it moves. Other enemies
     * changed by an enemy (a thrown body hitting one) are seen from the next
     * frame on; FF2 reads them live. Before players 2 and 3 the copy is made
     * only when the player before took an enemy writable (eng_enemy_touch):
     * otherwise every Body already equals it (BODY_CHECK compares). */
#ifndef SKIP_PLAYERS
    for (i = 0; i < np; i++) {
        if (i == 0 || eng_enemy_touch) frame_bodies_players(w);
#ifdef BODY_CHECK
        else body_check(w);
#endif
        eng_enemy_touch = 0;
        player_update(w->players[i], w, &pads[i]);
    }
#else
    frame_bodies(w);
#endif
    level_camera(w);
    stage_wall_probe(w);                                      /* $81:85BD */
#ifndef SKIP_PLAYERS
    if (!np || eng_enemy_touch) frame_bodies_solid(w);        /* else the copy before the last player still holds */
#ifdef BODY_CHECK
    else body_check(w);
#endif
    eng_bodies_live = 0;
#if !defined(SNAPSHOT_FULL) && !defined(BODY_FULL)
    eng_grab_kept = 0;
#endif
#else
    frame_bodies(w);
#endif
    /* the AI's views of the players as they are after this frame's moves: FF2's enemies read the player objects
     * (+00, +11, +15, +19) live, after the players' loop */
    frame_player_views(w);
#if !defined(ENEMY_LOOP_INDEX) && !defined(BODY_FULL)
    {   /* the slot's Body and mask bit kept running with i, w->phys and its body count read once (the host sets them
         * before the game; nothing in the loop changes them). -DENEMY_LOOP_INDEX: indexed as below */
        PhysWorld *p = w->phys;
        Body *b = p->bodies;
        uint16_t bit = 1;
        int nb = p->body_count;
        /* (unrolled: an inactive slot costs its +00 test alone, each slot's Body, bit and routine at constant offsets;
         * -DLOOPS_ROLLED: the loop) */
#ifndef LOOPS_ROLLED
#pragma GCC unroll 14
#endif
        for (i = 0; i < 14; i++, b++, bit = (uint16_t)(bit << 1)) {
            Enemy *e = w->enemies[i];
#ifdef TICK_B_EACH
            w->tick_b = (uint8_t)i;
#endif
            if (!(e->flags & 0x80)) continue;
#ifndef TICK_B_EACH
            /* tick_b ($D739) for the active slots only: an inactive slot runs no code, so its store was overwritten
             * before any read (the next active slot's, or the 14 below). -DTICK_B_EACH: every slot */
            w->tick_b = (uint8_t)i;
#endif
            if (e->f0a && (w->tick_a & 1)) e->f0a--;
#ifdef SKIP_ENEMIES
            continue;
#endif
            enemy_update_at(e, w, i);
            if (i < nb) {
                if (e->flags & 0x08) {
#ifndef LOOPS_ROLLED
                    p->solid |= bit;
                    if (body_kept_blk(e, b, p->bodies)) p->blk |= bit; else p->blk &= (uint16_t)~bit;
#else
                    enemy_body_kept(e, b); BODY_FRESH(p->bodies, b); p->solid |= bit;
                    if (body_can_block(b)) p->blk |= bit; else p->blk &= (uint16_t)~bit;
#endif
                } else { b->flags = e->flags; BODY_STALE(p->bodies, b); p->solid &= (uint16_t)~bit; p->blk &= (uint16_t)~bit; }   /* as frame_bodies_solid */
            }
        }
    }
#else
    for (i = 0; i < 14; i++) {
        Enemy *e = w->enemies[i];
        w->tick_b = (uint8_t)i;
        if (!(e->flags & 0x80)) continue;
        if (e->f0a && (w->tick_a & 1)) e->f0a--;
#ifdef SKIP_ENEMIES
        continue;
#endif
        enemy_update_at(e, w, i);
        if (i < w->phys->body_count) {
            PhysWorld *p = w->phys;
#ifndef BODY_FULL
            uint16_t bit = (uint16_t)(1u << i);
            if (e->flags & 0x08) {
                enemy_body_kept(e, &p->bodies[i]); BODY_FRESH(p->bodies, &p->bodies[i]); p->solid |= bit;
                if (body_can_block(&p->bodies[i])) p->blk |= bit; else p->blk &= (uint16_t)~bit;
            } else { p->bodies[i].flags = e->flags; BODY_STALE(p->bodies, &p->bodies[i]); p->solid &= (uint16_t)~bit; p->blk &= (uint16_t)~bit; }   /* as frame_bodies_solid */
#else
            uint16_t bit = (uint16_t)(1u << i);
            enemy_body(e, &p->bodies[i]);
            if (p->bodies[i].flags & 0x08) p->solid |= bit;
            else p->solid &= (uint16_t)~bit;
            if ((p->bodies[i].flags & 0x08) && body_can_block(&p->bodies[i])) p->blk |= bit; else p->blk &= (uint16_t)~bit;
#endif
        }
    }
#endif
    w->tick_b = 14;
    stage_shake(w);                                           /* $80:91A1 */
    stage_go_reminder(w);                                     /* $82:9A85 */
#ifndef HOLDS_APART
    {   /* the frame fields, and the holders for place_holds found on the way (the frame fields change none of what
         * that tests: +00, +34, +73, +15); -DHOLDS_APART: as two passes */
        int order[17], n = 0;
#ifndef REMOVE_SCAN
        any_flags = 0;
#endif
        uint16_t oy[17];
        for (i = 0; i < np; i++) {
            PlayerObj *p = w->players[i];
            if (!(p->flags & 0x80)) continue;
            frame_fields_player(p);
            if (!(p->f34 & 0x80) && p->holding) { oy[n] = p->y; order[n++] = i; }
        }
#ifndef SCAN_PEEK
        uint16_t hit = 0;
#ifndef BOXED_ALL
        uint16_t boxed = 0;
#endif
#endif
#ifndef SCAN_PEEK
        uint16_t hbit = 1;                                    /* 1 << i */
#endif
        /* (unrolled; -DLOOPS_ROLLED: the loop) */
#ifndef LOOPS_ROLLED
#pragma GCC unroll 14
#endif
        for (i = 0; i < 14; i++
#ifndef SCAN_PEEK
             , hbit = (uint16_t)(hbit << 1)
#endif
            ) {
            Enemy *e = w->enemies[i];
            uint8_t f = e->flags;
#ifndef REMOVE_SCAN
            any_flags |= f;
#endif
            if (!(f & 0x80)) continue;
            frame_fields_enemy(e);
#ifndef SCAN_PEEK
#ifndef BOXED_ALL
            if ((e->an.flags33 & 1) && e->box) { boxed |= hbit; if (!e->f0a && e->mode >= 2) hit |= hbit; }
#else
            if (!e->f0a && e->mode >= 2 && (e->an.flags33 & 1) && e->box) hit |= hbit;
#endif
#endif
            if (!(e->f34 & 0x80) && e->held_by) { oy[n] = e->y; order[n++] = np + i; }
        }
#ifndef SCAN_PEEK
        eng_hittable = hit;
#ifndef BOXED_ALL
        eng_boxed = boxed;
#endif
#endif
        holds_place(w, order, oy, n);                         /* $82:E2B0's $82:E366 */
    }
#else
    eng_hittable = 0x3FFF;
    for (i = 0; i < np; i++) if (w->players[i]->flags & 0x80) frame_fields_player(w->players[i]);
    for (i = 0; i < 14; i++) if (w->enemies[i]->flags & 0x80) frame_fields_enemy(w->enemies[i]);
    place_holds(w);                                           /* $82:E2B0's $82:E366 */
#endif
#if !defined(REMOVE_SCAN) && !defined(HOLDS_APART)
    /* the enemies' +00 ORed in the frame-fields pass (which, as place_holds, changes no +00): no slot has bit 6, so the
     * loop below would remove none. -DREMOVE_SCAN: the loop every frame */
    if (any_flags & 0x40)
#endif
    for (i = 0; i < 14; i++) {                               /* $80:F309 */
        Enemy *e = w->enemies[i];
        if (!(e->flags & 0x40)) continue;
        obj_remove(e, w);                                     /* type descriptor +04 */
        e->flags = 0;
        eng_hittable = 0x3FFF;                                /* (a removal may change other objects) */
        /* (eng_boxed stays: no removal sets another slot's +33 bit 0 or +53, and this slot is no longer active) */
    }
    stage_ramp(w);                                            /* $80:D5B2 */
#ifndef SKIP_COMBAT
    combat_frame(w);
#endif
    return stage_result(w);
}

/*
 * One frame of FF2's game-mode loop ($80:D67C-$80:D816): play until the
 * frame's result is not 0, then the area's end (stage-clear effect, 60-frame
 * fade-out), the next area's load and setup, a 64-frame fade-in and the title
 * card, with game frames running all through (game/engine/area.c). The frame
 * that sets the next area up runs no game frame (FF2's screen is off). After
 * areas 2 and $10 the scene between stages ($80:D160, ending.c) runs first,
 * one pass of its loop a frame (AREA_SCENE).
 */
#define ENDING_WAIT 600                                       /* 10 s */

uint8_t eng_start_pressed;

int game_step(World *w, const Pad *pads)
{
    Level *l = &w->lv;
    int r;
    switch (l->loop_phase) {
    case AREA_PLAY:
        r = game_frame(w, pads);
        if (r) area_end(w, (uint8_t)r);
        return r;
    case AREA_CLEAR:                                          /* $80:D76D */
        area_clear_step(w);
        game_frame(w, pads);
        if (!(w->cutscene & 4)) area_cleared(w);
        return 0;
    case AREA_FADE_OUT:                                       /* $80:D7A6 */
        if (!area_fading_out(w)) {
            uint32_t pc = area_next(w);
            if (pc == 0x80C26F) { ending_start(w); l->loop_phase = AREA_ENDING; return 0; }   /* the ending */
            if (pc == 0x80D160) { l->loop_phase = AREA_SCENE; return 0; }   /* the scene between stages */
            if (pc == 0x80D839 && w->shell) l->loop_phase = AREA_STOPPED;   /* the shell's continue screen */
            else if (pc) { area_unported = (int)(pc & 0xFFFF); l->loop_phase = AREA_STOPPED; }
            return 0;
        }
        area_clear_step(w);
        game_frame(w, pads);
        return 0;
    case AREA_FADE_IN:                                        /* $80:D6C5 */
        if (area_fading_in(w)) { game_frame(w, pads); return 0; }
        area_faded_in(w);
        /* fall through - no frame passes */
    case AREA_TITLE:                                          /* $80:D70D */
        area_title_step(w);
        game_frame(w, pads);
        if (!(w->cutscene & 4)) { w->tick_a = 0; l->loop_phase = AREA_PLAY; }
        return 0;
    case AREA_SCENE:                                          /* $80:D1A3: the scene's loop, then area_next's rest */
        if (scene_frame(w, eng_start_pressed)) {
            scene_finish(w);
            if (area_next_stage(w) == 0x80C26F) { ending_start(w); l->loop_phase = AREA_ENDING; }   /* (not after areas 2, $10) */
        }
        return 0;
    case AREA_ENDING:                                         /* $80:C2BA: the ending's loop, then the end */
        w->pads_any = (uint16_t)(pads[0].now | pads[1].now);   /* $2440 | $2446 */
        /* the arcade shell: the closing words go on after ENDING_WAIT frames without a
         * button, as a coin-op's ending does (FF2 waits for one) */
        if (w->shell && ending_wants_button(w)) {
            if (++w->ending_wait >= ENDING_WAIT) w->pads_any |= 0x0080;
        } else w->ending_wait = 0;
        if (ending_frame(w, 1)) {
            ending_finish(w);
            l->loop_phase = AREA_STOPPED;
            l->loop_result = 4;                               /* the game cleared (C only): the shell's game over */
        }
        return 0;
    default:
        return 0;
    }
}
