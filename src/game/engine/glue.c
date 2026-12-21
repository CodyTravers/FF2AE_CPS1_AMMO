/* Engine glue (see glue.h). */
#include "glue.h"
#include "scenery.h"
#include "container.h"
#include "breakable.h"
#include "car.h"
#include "item.h"
#include "props.h"
#include "train.h"
#include "bonus2.h"
#ifdef BODY_CHECK
#include "../player/player.h"                 /* (the snapshot's check) */
#endif
#include "scenery6.h"
#include "ending.h"
#include "venice.h"
#include "../ai/grappler.h"
#include "../ai/stalker.h"
#include "../ai/charger.h"
#include "../ai/leaper.h"
#include "../ai/wrestler.h"
#include "../ai/stomper.h"
#include "../ai/thrower.h"
#include "../ai/bruiser.h"
#include "../ai/roofboss.h"
#include "../ai/shrineboss.h"
#include "../ai/acrobat.h"
#include "../ai/engine.h"
#include "../ai/thug.h"
#include "react.h"
#include "boxes.h"
#include "../player/player.h"

#define THUG_DESC 0x89E3

void (*eng_trace)(uint32_t pc, uint16_t a);
unsigned char eng_enemy_touch;
unsigned char eng_bodies_live;
#ifndef BOXED_ALL
/* bit n: enemy n was active with a frame (+33 bit 0) and a box (+53) as the last frame fields left it (game_frame;
 * the ending's set it all); all set when not known. Only the frame fields write +53 and set +33 bit 0 (a slot made
 * active again is reset with +33 0), so an enemy outside it fails every test that wants a frame and a box until the
 * next frame fields, whatever runs meanwhile: read by the resolver's refresh after a hit handler (combat_glue.c) and
 * by touch_scan. -DBOXED_ALL: not kept (every enemy tested) */
uint16_t eng_boxed = 0x3FFF;
#endif
uint16_t eng_grab;
/* eng_slot's tables (ff2_world.h): eng_slot_of[k] = n for the n with ($B7 n) >> 4 = k, else $FF */
const unsigned char eng_slot_of[149] = {
    0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 1, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 2,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 3, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 4,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 5, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 6,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 7, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 8,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 9, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 10,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 11, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 12,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 13 };
const unsigned short eng_slot_off[14] = { 0, 183, 366, 549, 732, 915, 1098, 1281, 1464, 1647, 1830, 2013, 2196, 2379 };
#ifdef BODY_STALE_CHECK
uint16_t body_stale;
unsigned long body_stale_reads, body_stale_checked;
#endif
#ifdef BODY_CHECK
void body_check_live(World *w);
#endif

#ifdef WORLD_ENEMY_CALL
/* n = i / $B7 without a divide: floor(i * 359 / 65536) is n for every multiple i = $B7 n with n < 407 (i < 65536
 * gives n < 359), and a non-multiple fails n * $B7 == i */
Enemy *world_enemy(World *w, uint16_t base)
{
    uint16_t i = (uint16_t)(base - 0x1170), n;
    if (base < 0x1170) return 0;
    n = (uint16_t)(((uint32_t)i * 359u) >> 16);
    if (n >= 14 || (uint16_t)(n * 0xB7) != i) return 0;
    eng_touch(w);
    return w->enemies[n];
}
#endif

#ifndef SNAPSHOT_FULL
unsigned char eng_grab_kept;
uint16_t eng_grab_x[14], eng_grab_y[14];
#ifdef BODY_CHECK
Body eng_snap_check[14];   /* a check: the full copy the old snapshot made */
#endif
/* The first enemy taken writable while the Bodies are live: the players' code reads the copy from here on, where only
 * player_grab_target reads a Body that is not solid (the solid ones are already current, and the blocker tests, the
 * standing test and the step read solid Bodies alone). Its tests on a full copy made now (active, +0A 0, +65 >= 3,
 * height under 4) pass for eng_grab's enemies exactly (made by game_frame on the same objects: nothing changed them
 * since, BODY_CHECK's body_check_live), so their x and y are what it needs (the base never changes). -DSNAPSHOT_FULL:
 * the full copy. (Out of line: the callers' common path keeps its registers) */
__attribute__((noinline)) void eng_bodies_snapshot(World *w)
{
    uint16_t m = eng_grab;
    int i;
#ifdef BODY_CHECK
    body_check_live(w);
#endif
    eng_bodies_live = 0;
    eng_grab_kept = 1;
    for (i = 0; m; i++, m >>= 1)
        if (m & 1) { const Enemy *e = w->enemies[i]; eng_grab_x[i] = e->x; eng_grab_y[i] = e->y; }
#ifdef BODY_CHECK
    for (i = 0; i < 14; i++) {                                /* the full copy, for player_grab_target's check */
        const Enemy *e = w->enemies[i];
        if (e->flags & 0x80) enemy_body(e, &eng_snap_check[i]);
        else { eng_snap_check[i].flags = e->flags; eng_snap_check[i].base = e->base; }
    }
    {   /* and its kept path run here for every active player at both reaches (each call compares itself with the scan
         * on that copy), the trace hook off */
        void (*t)(uint32_t pc, uint16_t a) = eng_trace;
        int k;
        eng_trace = 0;
        for (k = 0; k < (w->player_count == 3 ? 3 : 2); k++) {
            const struct PlayerObj *p = w->players[k];
            if (!p || !(p->flags & 0x80)) continue;
            (void)player_grab_target(p, w, 0x20);
            (void)player_grab_target(p, w, 0x40);
        }
        eng_trace = t;
    }
#endif
}
#else
/* the full Body copy (as frame_bodies; the solid mask is unchanged: the solid Bodies are already current) */
void eng_bodies_snapshot(World *w)
{
    PhysWorld *p = w->phys;
    Body *b = p->bodies, *end;
    Enemy *const *ep = w->enemies;
    int n = p->body_count < 14 ? p->body_count : 14;
#ifdef BODY_CHECK
    body_check_live(w);
#endif
    eng_bodies_live = 0;
    for (end = b + n; b != end; b++) {
        const Enemy *e = *ep++;
        uint8_t f = e->flags;
        if (f & 0x80) { enemy_body_kept(e, b); BODY_FRESH(p->bodies, b); }
        else b->flags = f;                                    /* (the base set once, game_frame) */
    }
}
#endif
void (*eng_award_trace)(uint16_t base, uint8_t index);
int glue_unported;

/* $80:F0B6: the blocker's descriptor +0C with A = its x */
static void offscreen_blocked(void *ctx, uint16_t other)
{
    World *w = ctx;
    Enemy *o = world_enemy(w, other);
    if (o) obj_done(o, w, (uint8_t)o->x);
    else glue_unported = __LINE__;
}

uint8_t obj_move(Enemy *e, World *w, uint16_t mode)
{
    Body b;
    uint8_t r;
    w->phys->blocked = offscreen_blocked;
    w->phys->ctx = w;
#ifndef MOVE_STEP
    if ((mode & 0x8020) == 0x8020) {
        /* physics_step with $D72D bits 15 and 5 set from the start: no blocker test, no stage collision, the move
         * alone and result 0 (the Body copy and its write-back changed nothing else). -DMOVE_STEP: the step. */
        PhysWorld *p = w->phys;
        uint32_t pos;
        p->flags = mode;
        p->old_x = e->x;
        p->old_y = e->y;
        pos = fx_get(&e->xfrac) + fx_get(&e->vxfrac); fx_put(&e->xfrac, pos);
        pos = fx_get(&e->yfrac) + fx_get(&e->vyfrac); fx_put(&e->yfrac, pos);
        w->hit_obj = p->blocker;
        return 0;
    }
#endif
#ifndef STEP_BODY_FULL
    enemy_motion(e, &b);                                        /* all the step reads ... */
    if (step_reads_body(w->phys)) enemy_body_rest(e, &b, blocker_reads_all(w->phys));   /* ... unless it may call physics_blocker */
#else
    enemy_body(e, &b);
#endif
    r = physics_step(&b, w->phys, mode);
    e->xfrac = b.xfrac; e->x = b.x; e->yfrac = b.yfrac; e->y = b.y; e->height = b.height;
    w->hit_obj = w->phys->blocker;
    return r;
}

uint8_t obj_fall(Enemy *e, World *w, uint16_t mode)
{
    uint32_t h;
    uint32_t v;
    obj_move(e, w, mode);
    v = fx_get(&e->vzfrac) - 0x4800u; fx_put(&e->vzfrac, v);
    h = fx_get(&e->hfrac) + v; fx_put(&e->hfrac, h);
    return physics_probe_obj(w->phys, e);
}

void obj_land(Enemy *e, World *w)
{
    e->height = w->phys->result;
}

void obj_done(Enemy *e, World *w, uint8_t which)
{
    ENG_TRACE(0x81826E, which);
    if (e->desc == THUG_DESC) thug_reaction_done(e, w, which);
    else if (e->desc == CONTAINER_DESC) container_blocked(e);
    else if (e->desc == CRATE_DESC) crate_blocked(e);
    else if (e->desc == GRAPPLER_DESC) grappler_reaction_done(e, w, which);
    else if (e->desc == STALKER_DESC || e->desc == THROWER_DESC) stalker_reaction_done(e, w, which);
    else if (e->desc == CHARGER_DESC) charger_reaction_done(e, w, which);
    else if (e->desc == LEAPER_DESC) leaper_reaction_done(e, w, which);
    else if (e->desc == WRESTLER_DESC || e->desc == WRESTLER_BOSS_DESC) wrestler_reaction_done(e, w, which);
    else if (e->desc == STOMPER_DESC) stomper_reaction_done(e, w, which);
    else if (e->desc == BRUISER_DESC) bruiser_reaction_done(e, w, which);
    else if (e->desc == ROOFBOSS_DESC) roofboss_reaction_done(e, w, which);
    else if (e->desc == SHRINEBOSS_DESC) shrineboss_reaction_done(e, w, which);
    else if (e->desc == ACROBAT_DESC) acrobat_reaction_done(e, w, which);
    else glue_unported = __LINE__;
}

int thug_family(uint16_t desc)
{
    return desc == 0x89E3 || desc == 0x94A9 || desc == 0xACDE || desc == 0x8FA1 || desc == 0x9C33 || desc == 0xA790;
}

/* the boss types ($0A-$0F): +10 $81:82AC, +12 $81:82A3 (reaction $18) */
static int boss_type(uint16_t desc)
{
    return desc == 0xB47E || desc == 0x9C5B || desc == 0xBD39 || desc == 0xC4F8 || desc == 0xCB00 || desc == 0xD5CF;
}

/* $81:8283 on an enemy-area object: its type descriptor +12 */
static void obj_desc12(Enemy *o, World *w)
{
    if (o->desc == GRAPPLER_DESC || o->desc == WRESTLER_DESC) obj_release(o, w);   /* $81:9C2E, $81:A74E */
    else if (boss_type(o->desc)) react_enter(o, w, 0x18);
    else if (o->desc == BLAST_DESC) blast_ko(o);                   /* type $1C: $82:DDD5 */
}

/* $81:8275 on an enemy-area object: its type descriptor +0E */
static void obj_desc0e(Enemy *o, World *w)
{
    ENG_TRACE(0x818275, 0);
    if (thug_family(o->desc) || boss_type(o->desc) || o->desc == THROWER_DESC) react_enter(o, w, 0x12);  /* $81:829A */
    else if (o->desc == CONTAINER_DESC || o->desc == CRATE_DESC) glue_unported = __LINE__;  /* $82:D4C4, $82:D61D */
}

/* $81:82AC (a boss's +10): down for good, and every other enemy with it */
static void boss_ko(Enemy *e, World *w)
{
    int i;
    w->no_getup = 1;
    e->flags |= 0x10;
    w->spawn_next = e->base;
    for (i = 0; i < world_players(w); i++) player_let_go(w->players[i], w);   /* players' +12: $82:9C90 */
    for (i = 0; i < 14; i++) {
        Enemy *o = w->enemies[i];
        if ((o->flags & 0xC0) != 0x80) continue;
        obj_desc12(o, w);
        if (!(o->flags & 0x10)) obj_desc0e(o, w);
        if (o->health) { o->health = 0; o->hit_by = 0; }
    }
}

void obj_boss_down(Enemy *e, World *w) { boss_ko(e, w); }

void obj_ko(Enemy *e, World *w)
{
    ENG_TRACE(0x81827C, 0);
    if (thug_family(e->desc)) react_enter(e, w, 0x18);             /* +10: $81:82A3 */
    else if (boss_type(e->desc)) boss_ko(e, w);
    else if (e->desc == THROWER_DESC) thrower_ko(e, w);
    else glue_unported = __LINE__;
}

void obj_award(World *w, uint16_t base, uint8_t index)
{
    Enemy *e;
    if (eng_award_trace) eng_award_trace(base, index);
    if (player_index(base) >= 0) { player_award(player_obj(w, base), index); return; }
    e = world_enemy(w, base);
    if (!e) { glue_unported = __LINE__; return; }
    {
        /* $82:D021 on an enemy's slot: the same fields as a player's score */
        unsigned c = 0;
        uint16_t lo = (uint16_t)((e->fa3 >> 8) | (e->fa5 << 8));
        e->fa3 |= 1;
        lo = bcd_add16c(lo, data16(0x82F873u + index), &c);
        e->fa6 = bcd_add16c(e->fa6, data16(0x82F875u + index), &c);
        if (e->fa6 >= 0x1000) { e->fa6 = 0x0999; lo = 0x9999; }
        e->fa3 = (uint16_t)((e->fa3 & 0xFF) | (lo << 8));
        e->fa5 = (uint8_t)(lo >> 8);
    }
}

/* obj_reset's fields, the slot's player 3 serial apart (obj_spawn's search knows the slot) */
static inline __attribute__((always_inline)) void obj_reset_fields(Enemy *e, const World *w)
{
    e->flags = 0x80;
    e->facing = 0;
    e->an.flags = 0;
    e->an.flags33 = 0;
    e->f34 = 0x03;
    e->f2b = 0;
    e->f4e = 1;
    e->mode = 0;
    e->kind = 0x0D;
    e->hitstop = 0;
    e->f0a = 0;
    e->half_depth = 6;
    e->draw = w->draw_reset;
    e->held_by = 0;
    e->hit_by = 0;
    e->hit_serial[0] = e->hit_serial[1] = 0;
}

void obj_reset(Enemy *e, World *w)
{
    obj_reset_fields(e, w);
#ifndef DIV_CALLS
    {   /* the slot by eng_slot (its table, equal to the divide for every address); -DDIV_CALLS: the % and / by $B7
         * (a __divsi3 call on the 68000) */
        unsigned n = eng_slot(e->base);
        if (n < 14) w->p3_serial[2 + n] = 0;                      /* and player 3's */
    }
#else
    {
        uint16_t i = (uint16_t)(e->base - 0x1170);
        if (!(i % 0xB7) && i / 0xB7 < 14) w->p3_serial[2 + i / 0xB7] = 0;    /* and player 3's */
    }
#endif
}

#define SPARK_DESC 0xE904

static void spark_init(Enemy *e, const World *w)                 /* $82:D1AD */
{
    e->f2c = w->overlay_pal;
    e->f2d = 0x32;
    e->state = 0;
}

/* (out of line: enemy_update then saves no registers for its tail calls; -DUPDATE_INLINE lets GCC inline it and
 * enemy_tests) */
#ifndef UPDATE_INLINE
__attribute__((noinline))
#endif
void spark_update(Enemy *e)                                         /* $82:D1BD */
{
    if (e->state == 0) {
        anim_start(&e->an, data16(0x82FAA7u + (uint16_t)(e->f04 * 2)));
        e->state = 2;
        e->sub = e->step = 0;
        return;
    }
    if (anim_record_flags(&e->an) & 0x80) e->flags |= 0x40;
    else anim_advance(&e->an);
}

static uint16_t spawn_k;           /* the index of the slot at the spawn_next a search left */
/* $80:F35F to the type's init: the free slot from spawn_next on and the fields every type gets; 0 when no slot is
 * free. Inline in obj_spawn and in obj_spark (a spark's type, level and descriptor known: no seven-argument call,
 * no descriptor read or dispatch). The slot's player 3 serial by the search's index (obj_reset's eng_slot gives
 * the same; -DSPAWN_CHECK compares); x, y and height stored once. -DSPAWN_GENERIC: obj_spark calls obj_spawn, and
 * obj_spawn zeroes x, y, height and calls obj_reset as written first */
static inline __attribute__((always_inline)) Enemy *spawn_slot(World *w, uint8_t type, uint8_t sub, uint8_t level_sel,
                                                               uint16_t x, uint16_t y, uint16_t z)
{
    uint16_t at = w->spawn_next, start, k;
    Enemy *e = 0;
    eng_touch(w);
    ENG_TRACE(0x80F35F, type);
    if (at >= 0x1B72) at = 0x1170;
    start = at;
    if (w->enemies[spawn_k]->base == at) k = spawn_k;           /* the slot the last search left */
    else {
        if (!world_enemy(w, at)) { glue_unported = __LINE__; return 0; }
        k = (uint16_t)((at - 0x1170) / 0xB7);
    }
#ifndef SPAWN_GENERIC
    {   /* the slots follow on by index: a pointer into the slot table walked with k */
        Enemy *const *ep = &w->enemies[k];
        for (;;) {
            Enemy *c = *ep++;
            uint16_t next = (uint16_t)(at + 0xB7);
            if (!(c->flags & 0x80)) { w->spawn_next = next; spawn_k = (uint16_t)(k + 1 == 14 ? 0 : k + 1); e = c; break; }
            if (++k == 14) { k = 0; next = 0x1170; ep = w->enemies; }
            if (next == start) return 0;
            at = next;
        }
    }
#else
    for (;;) {                                                  /* the slots follow on by index */
        Enemy *c = w->enemies[k];
        uint16_t next = (uint16_t)(at + 0xB7);
        if (!(c->flags & 0x80)) { w->spawn_next = next; spawn_k = (uint16_t)(k + 1 == 14 ? 0 : k + 1); e = c; break; }
        if (++k == 14) { k = 0; next = 0x1170; }
        if (next == start) return 0;
        at = next;
    }
#endif
#ifndef SPAWN_GENERIC
    e->xfrac = e->yfrac = e->hfrac = 0;
    e->vxfrac = e->vx = e->vyfrac = e->vy = e->vzfrac = e->vz = 0;
    obj_reset_fields(e, w);
#ifdef SPAWN_CHECK
    if (eng_slot(e->base) != k) glue_unported = __LINE__;
#endif
    w->p3_serial[2 + k] = 0;                                    /* and player 3's */
#else
    e->xfrac = e->x = e->yfrac = e->y = e->hfrac = e->height = 0;
    e->vxfrac = e->vx = e->vyfrac = e->vy = e->vzfrac = e->vz = 0;
    obj_reset(e, w);
#endif
    e->type = type;
    e->f04 = sub;
    e->f7b = level_sel ? data8(0x83DAB5u + (uint8_t)((uint8_t)(level_sel * 4) + w->level_base)) : w->level_default;
    e->x = x; e->y = y; e->height = z;
    e->target = 0x1000;
    e->f91 = 0;
    e->f8e = 0;
    e->dmg_table |= 0xFF0000u;
    return e;
}

/* the stats after a type's init: from the damage table when the init gave one */
static inline __attribute__((always_inline)) void spawn_stats(Enemy *e)
{
    if ((e->dmg_table >> 16) != 0xFF) {
        e->f7c = (uint8_t)(0x20 - data8((e->dmg_table + (uint8_t)(e->f7b + 0x40)) & 0xFFFFFFu));
        e->aggression = data8((e->dmg_table + (uint8_t)(e->f7b + 0x60)) & 0xFFFFFFu);
    }
}

Enemy *obj_spawn(World *w, uint8_t type, uint8_t sub, uint8_t level_sel, uint16_t x, uint16_t y, uint16_t z)
{
    Enemy *e = spawn_slot(w, type, sub, level_sel, x, y, z);
    if (!e) return 0;
    e->desc = data16(0x83DA3Bu + (uint16_t)(type * 2));
#ifndef SPAWN_CHAIN
    /* the type's init by the descriptor: the spark first (the most spawned), then a compare tree over the chain's
     * descriptors; each test of the chain (is_scenery, train_obj, scenery6_init, ending_init) matches only the
     * descriptors listed with it here, and a descriptor twice would not compile, so the switch takes the chain's
     * branch; any other descriptor runs the chain's tests in order. -DSPAWN_CHAIN: the chain */
    if (e->desc == SPARK_DESC) spark_init(e, w);
    else switch (e->desc) {
    case THUG_DESC: thug_init(e, w); break;
    case SCENERY27_DESC: case SCENERY28_DESC: case SCENERY29_DESC: case SCENERY2A_DESC: case PALCYCLE_DESC:
        scenery_init(e); break;                                     /* is_scenery's five */
    case CONTAINER_DESC: container_init(e, w); break;
    case CRATE_DESC: crate_init(e, w); break;
    case WALL_DESC: wall_init(e); break;
    case DEBRIS_DESC: debris_init(e, w); break;
    case PARTS_DESC: parts_init(e, w); break;
    case ITEM_DESC: item_init(e, w); break;
    case GRAPPLER_DESC: grappler_init(e, w); break;
    case STALKER_DESC: stalker_init(e, w); break;
    case THROWER_DESC: thrower_init(e, w); break;
    case BRUISER_DESC: bruiser_init(e, w); break;
    case ROOFBOSS_DESC: roofboss_init(e, w); break;
    case SHRINEBOSS_DESC: shrineboss_init(e, w); break;
    case ACROBAT_DESC: acrobat_init(e, w); break;
    case BLAST_DESC: blast_init(e, w); break;
    case CHARGER_DESC: charger_init(e, w); break;
    case LEAPER_DESC: leaper_init(e, w); break;
    case WRESTLER_DESC: wrestler_init(e, w); break;
    case WRESTLER_BOSS_DESC: wrestler_boss_init(e, w); break;
    case STOMPER_DESC: stomper_init(e, w); break;
    case OBSTACLE_DESC: obstacle_init(e); break;
    case THROWN_ITEM_DESC: thrown_item_init(e, w); break;
    case KNIFE_DESC: knife_init(e, w); break;
    case PALSET_DESC: palset_init(e); break;
    case WOBBLE_DESC: wobble_init(e); break;
    case SHUTTER_DESC: shutter_init(e); break;
    case TEXT_DESC: text_init(e); break;
    case CAR_DESC: car_init(e, w); break;
    case PROP18_DESC: prop18_init(e); break;
    case HAZARD_DESC: hazard_init(e, w); break;
    case BOMB_DESC: bomb_init(e, w); break;
    case BURST_DESC: burst_init(e, w); break;
    case ANIM2B_DESC: anim2b_init(e, w); break;
    case BANDS_DESC: case DEPART_DESC: case ROOF_DESC: train_init(e, w); break;   /* train_obj's three */
    case BOX13_DESC: container_init(e, w); break;                   /* $82:D1FE, the container's */
    case SPARK1D_DESC: spark1d_init(e, w); break;
    case TORCH_DESC: case BANDS6_DESC: case CYCLE6_DESC: case BLOCKS6_DESC:
        scenery6_init(e, w); break;                                 /* stage 6's area objects */
    case FIGURE_DESC: case DIRECTOR_DESC: case SCENES_DESC: case END_DESC: case END_FIGURE_DESC:
        ending_init(e, w); break;                                   /* the ending's objects */
    case WATER_DESC: water_init(e, w); break;
    case BOB_DESC: bob_init(e, w); break;
    case GATE_DESC: gate_init(e); break;
    case BLINK2F_DESC: blink2f_init(e); break;
    default:
        if (is_scenery(e)) scenery_init(e);
        else if (train_obj(e)) train_init(e, w);
        else if (scenery6_init(e, w)) { }
        else if (ending_init(e, w)) { }
        else glue_unported = __LINE__;
    }
#else
    if (e->desc == SPARK_DESC) spark_init(e, w);
    else if (e->desc == THUG_DESC) thug_init(e, w);
    else if (is_scenery(e)) scenery_init(e);
    else if (e->desc == CONTAINER_DESC) container_init(e, w);
    else if (e->desc == CRATE_DESC) crate_init(e, w);
    else if (e->desc == WALL_DESC) wall_init(e);
    else if (e->desc == DEBRIS_DESC) debris_init(e, w);
    else if (e->desc == PARTS_DESC) parts_init(e, w);
    else if (e->desc == ITEM_DESC) item_init(e, w);
    else if (e->desc == GRAPPLER_DESC) grappler_init(e, w);
    else if (e->desc == STALKER_DESC) stalker_init(e, w);
    else if (e->desc == THROWER_DESC) thrower_init(e, w);
    else if (e->desc == BRUISER_DESC) bruiser_init(e, w);
    else if (e->desc == ROOFBOSS_DESC) roofboss_init(e, w);
    else if (e->desc == SHRINEBOSS_DESC) shrineboss_init(e, w);
    else if (e->desc == ACROBAT_DESC) acrobat_init(e, w);
    else if (e->desc == BLAST_DESC) blast_init(e, w);
    else if (e->desc == CHARGER_DESC) charger_init(e, w);
    else if (e->desc == LEAPER_DESC) leaper_init(e, w);
    else if (e->desc == WRESTLER_DESC) wrestler_init(e, w);
    else if (e->desc == WRESTLER_BOSS_DESC) wrestler_boss_init(e, w);
    else if (e->desc == STOMPER_DESC) stomper_init(e, w);
    else if (e->desc == OBSTACLE_DESC) obstacle_init(e);
    else if (e->desc == THROWN_ITEM_DESC) thrown_item_init(e, w);
    else if (e->desc == KNIFE_DESC) knife_init(e, w);
    else if (e->desc == PALSET_DESC) palset_init(e);
    else if (e->desc == WOBBLE_DESC) wobble_init(e);
    else if (e->desc == SHUTTER_DESC) shutter_init(e);
    else if (e->desc == TEXT_DESC) text_init(e);
    else if (e->desc == CAR_DESC) car_init(e, w);
    else if (e->desc == PROP18_DESC) prop18_init(e);
    else if (e->desc == HAZARD_DESC) hazard_init(e, w);
    else if (e->desc == BOMB_DESC) bomb_init(e, w);
    else if (e->desc == BURST_DESC) burst_init(e, w);
    else if (e->desc == ANIM2B_DESC) anim2b_init(e, w);
    else if (train_obj(e)) train_init(e, w);
    else if (e->desc == BOX13_DESC) container_init(e, w);         /* $82:D1FE, the container's */
    else if (e->desc == SPARK1D_DESC) spark1d_init(e, w);
    else if (scenery6_init(e, w)) { }                               /* stage 6's area objects */
    else if (ending_init(e, w)) { }                                 /* the ending's objects */
    else if (e->desc == WATER_DESC) water_init(e, w);
    else if (e->desc == BOB_DESC) bob_init(e, w);
    else if (e->desc == GATE_DESC) gate_init(e);
    else if (e->desc == BLINK2F_DESC) blink2f_init(e);
    else glue_unported = __LINE__;
#endif
    spawn_stats(e);
    return e;
}

#ifndef SPAWN_GENERIC
/* obj_spawn's type $11 (its descriptor $83:DA5D the spark's), level 0 */
static inline __attribute__((always_inline)) void spawn_spark(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z)
{
    Enemy *e = spawn_slot(w, 0x11, sub, 0, x, y, z);
    if (!e) return;
#ifdef SPAWN_CHECK
    if (data16(0x83DA3Bu + 0x11 * 2) != SPARK_DESC) glue_unported = __LINE__;
#endif
    e->desc = SPARK_DESC;
    spark_init(e, w);
    spawn_stats(e);
}

void obj_spawn_spark(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z)
{
    spawn_spark(w, sub, x, y, z);
}
#endif

/* obj_spark's work, inline in it and in obj_hit_spark (no second call) */
static inline __attribute__((always_inline)) void spark_at(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z)
{
    w->scratch_201f = (uint8_t)x;                                 /* $201F = $AD9D */
#ifndef SPAWN_GENERIC
    spawn_spark(w, sub, x, y, z);
#else
    obj_spawn(w, 0x11, sub, 0, x, y, z);
#endif
}

#ifndef SPAWN_GENERIC
/* a break's debris (obj_break_wall's, the obstacle's, the crate's): n spawns of type $19 (its descriptor $83:DA6D the
 * debris') with the same sub-type and position, each as obj_spawn makes it (the slot search, the fields, debris_init,
 * the stats), with no seven-argument call, descriptor read or dispatch per piece; a spawn with no free slot does
 * nothing, as obj_spawn's. -DSPAWN_GENERIC: they call obj_spawn */
void obj_debris(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z, int n)
{
    for (; n > 0; n--) {
        Enemy *e = spawn_slot(w, 0x19, sub, 0, x, y, z);
        if (!e) continue;
#ifdef SPAWN_CHECK
        if (data16(0x83DA3Bu + 0x19 * 2) != DEBRIS_DESC) glue_unported = __LINE__;
#endif
        e->desc = DEBRIS_DESC;
        debris_init(e, w);
        spawn_stats(e);
    }
}
#endif

void obj_hit_spark(World *w, uint16_t x, uint16_t y, uint16_t z)
{
    spark_at(w, 0, x, y, z);
}

void obj_spark(World *w, uint8_t sub, uint16_t x, uint16_t y, uint16_t z)
{
    spark_at(w, sub, x, y, z);
}

int obj_body(World *w, uint16_t base, Body *b)
{
    Enemy *e;
    if (player_index(base) >= 0) { player_body(player_obj(w, base), b); return 1; }
    e = world_enemy(w, base);
    if (!e) return 0;
    enemy_body(e, b);
    return 1;
}

void obj_stats(World *w, uint16_t base, uint32_t *table, uint8_t *level)
{
    Enemy *e;
    if (player_index(base) >= 0) {
        PlayerObj *p = player_obj(w, base);
        *table = p->dmg_table; *level = p->level;
        return;
    }
    e = world_enemy(w, base);
    if (!e) { glue_unported = __LINE__; *table = 0; *level = 0; return; }
    *table = e->dmg_table; *level = e->f7b;
}

void obj_was_hit(World *w, uint16_t base, const HitInfo *h)
{
    Enemy *e;
    if (player_index(base) >= 0) { player_was_hit(player_obj(w, base), w, h); return; }
    e = world_enemy(w, base);
    if (e && e->desc == THUG_DESC) thug_was_hit(e, w, h);
    else if (e && (e->desc == CONTAINER_DESC || e->desc == CRATE_DESC)) container_was_hit(e, w, h, 0);
    else if (e && e->desc == WALL_DESC) wall_was_hit(e);
    else if (e && e->desc == OBSTACLE_DESC) obstacle_was_hit(e);
    else if (e && e->desc == CAR_DESC) car_was_hit(e, w, h);
    else if (e && e->desc == KNIFE_DESC) knife_was_hit(e, w, h);
    else if (e && e->desc == BOMB_DESC) bomb_was_hit(e, w, h);
    else if (e && e->desc == THROWER_DESC) thrower_was_hit(e, w, h);
    else if (e && e->desc == BOX13_DESC) box13_was_hit(e, w, h);
    else if (e && e->desc == SPARK1D_DESC) return;               /* +06 $81:82A2 */
    else if (e && e->desc == GRAPPLER_DESC) grappler_was_hit(e, w, h);
    else if (e && (e->desc == STALKER_DESC || e->desc == CHARGER_DESC || e->desc == LEAPER_DESC ||
                  e->desc == WRESTLER_DESC || e->desc == WRESTLER_BOSS_DESC || e->desc == STOMPER_DESC ||
                  e->desc == BRUISER_DESC || e->desc == ROOFBOSS_DESC ||
                  e->desc == BRUISER_DESC || e->desc == SHRINEBOSS_DESC ||
                  e->desc == ACROBAT_DESC)) thug_was_hit(e, w, h);   /* +06: the thug's $81:896D */
    else glue_unported = __LINE__;
}

void (*eng_health_bar)(World *w, uint16_t holder, uint16_t obj);

void obj_health_bar_set(World *w, uint16_t holder, uint16_t obj)
{
    Enemy *e = world_enemy(w, obj);
    (void)holder;
    if (e) e->prev_health = e->health;
    else if (player_index(obj) >= 0) player_obj(w, obj)->prev_health = player_obj(w, obj)->health;
}

void obj_health_bar(World *w, uint16_t holder, uint16_t obj)
{
    if (eng_health_bar) eng_health_bar(w, holder, obj);
    else obj_health_bar_set(w, holder, obj);
}

/* types $2A and $26 straight to their routines, which scenery_update would call after its own tests, and $27-$29 to
 * scenery_update's form for each (its animator known, no search) (-DSCENERY_VIA: through scenery_update) */
#ifndef SCENERY_VIA
#define UPD_2A(e, w) anim2a_update(e, w)
#define UPD_26(e, w) palcycle_update(e)
#define UPD_27(e, w) scenery27_update(e, w)
#define UPD_28(e, w) scenery28_update(e, w)
#define UPD_29(e, w) scenery29_update(e, w)
#else
#define UPD_2A(e, w) scenery_update(e, w)
#define UPD_26(e, w) scenery_update(e, w)
#define UPD_27(e, w) scenery_update(e, w)
#define UPD_28(e, w) scenery_update(e, w)
#define UPD_29(e, w) scenery_update(e, w)
#endif
/* the train's three straight to their routines, which train_update would pick by the descriptor (-DTRAIN_VIA: through
 * train_update) */
#ifndef TRAIN_VIA
#define UPD_BANDS(e, w) (w->lv.wobble_y = (uint16_t)(w->lv.cam2_x >> 1))   /* train_update's $81:F4D9 */
#define UPD_DEPART(e, w) depart_update(e, w)
#define UPD_ROOF(e, w) roof_update(e, w)
#else
#define UPD_BANDS(e, w) train_update(e, w)
#define UPD_DEPART(e, w) train_update(e, w)
#define UPD_ROOF(e, w) train_update(e, w)
#endif
/* the type's update by the descriptor (+01), as FF2's per-type dispatch: one list in the test order, each entry
 * D(desc, update), D2(desc, desc, update) or T(test, update) (a test other than the descriptor's value; T(test,
 * (void)0): the test is the update). enemy_update switches on the D / D2 descriptors (a compare tree, no RAM) and runs
 * the tests in order for any other: a D descriptor matches no T test before it (each T test is another type's
 * descriptors), so the switch takes the branch the tests take. -DUPDATE_CHAIN: the tests every time. */
#define ENEMY_TYPES \
    D(THUG_DESC, thug_update(e, w)) \
    D(SPARK_DESC, spark_update(e)) \
    D(SCENERY27_DESC, UPD_27(e, w)) /* is_scenery's five (the switch, not its call) */ \
    D(SCENERY28_DESC, UPD_28(e, w)) \
    D(SCENERY29_DESC, UPD_29(e, w)) \
    D(SCENERY2A_DESC, UPD_2A(e, w)) \
    D(PALCYCLE_DESC, UPD_26(e, w)) \
    T(is_scenery(e), scenery_update(e, w)) \
    D(CONTAINER_DESC, container_update(e, w)) \
    D(CRATE_DESC, crate_update(e, w)) \
    D(WALL_DESC, wall_update(e, w)) \
    D2(DEBRIS_DESC, PARTS_DESC, debris_update(e, w)) \
    D(ITEM_DESC, item_update(e, w)) \
    D(GRAPPLER_DESC, grappler_update(e, w)) \
    D(STALKER_DESC, stalker_update(e, w)) \
    D(THROWER_DESC, thrower_update(e, w)) \
    D(BRUISER_DESC, bruiser_update(e, w)) \
    D(ROOFBOSS_DESC, roofboss_update(e, w)) \
    D(SHRINEBOSS_DESC, shrineboss_update(e, w)) \
    D(ACROBAT_DESC, acrobat_update(e, w)) \
    D(BLAST_DESC, blast_update(e, w)) \
    D(CHARGER_DESC, charger_update(e, w)) \
    D(LEAPER_DESC, leaper_update(e, w)) \
    D(WRESTLER_DESC, wrestler_update(e, w)) \
    D(WRESTLER_BOSS_DESC, wrestler_boss_update(e, w)) \
    D(STOMPER_DESC, stomper_update(e, w)) \
    D(OBSTACLE_DESC, obstacle_update(e, w)) \
    D(THROWN_ITEM_DESC, thrown_item_update(e, w)) \
    D(KNIFE_DESC, knife_update(e, w)) \
    D(PALSET_DESC, (void)0) /* +02 $81:82A2 */ \
    D(WOBBLE_DESC, wobble_update(e, w)) \
    D(SHUTTER_DESC, shutter_update(e)) \
    D(TEXT_DESC, text_update(e, w)) \
    D(CAR_DESC, car_update(e, w)) \
    D(PROP18_DESC, (void)0) /* +02 $82:DA1D: draws only */ \
    D(HAZARD_DESC, hazard_update(e, w)) \
    D(BOMB_DESC, bomb_update(e, w)) \
    D(BURST_DESC, burst_update(e, w)) \
    D(ANIM2B_DESC, anim2b_update(e, w)) \
    D(BANDS_DESC, UPD_BANDS(e, w)) /* train_obj's three (they match no T test before) */ \
    D(DEPART_DESC, UPD_DEPART(e, w)) \
    D(ROOF_DESC, UPD_ROOF(e, w)) \
    T(train_obj(e), train_update(e, w)) \
    D(BOX13_DESC, box13_update(e, w)) \
    D(SPARK1D_DESC, spark1d_update(e, w)) \
    D(TORCH_DESC, torch_update(e, w)) /* scenery6_update's four (they match no T test before) */ \
    D(BANDS6_DESC, bands6_update(e, w)) \
    D(CYCLE6_DESC, cycle6_update(e)) \
    D(BLOCKS6_DESC, blocks6_update(e)) \
    T(scenery6_update(e, w), (void)0) \
    T(ending_update(e, w), (void)0) \
    D(WATER_DESC, water_update(e, w)) \
    D(BOB_DESC, bob_update(e, w)) \
    D(GATE_DESC, gate_update(e, w)) \
    D(BLINK2F_DESC, blink2f_update(e, w)) \
    /* end */
enum { UNPORTED_LINE = __LINE__ };
#ifdef UPDATE_CHAIN
static void enemy_chain(Enemy *e, World *w)
{
#define D(c, update) if (e->desc == c) { update; return; }
#define D2(c, c2, update) if (e->desc == c || e->desc == c2) { update; return; }
#define T(test, update) if (test) { update; return; }
    ENEMY_TYPES
#undef D
#undef D2
#undef T
    glue_unported = UNPORTED_LINE;
}
#endif
#ifndef UPDATE_CHAIN
/* the compare tree's default: the descriptor matched no D entry, so of the chain only the T tests can match, in
 * the chain's order (-DUPDATE_CHAIN: the whole chain) */
#ifndef UPDATE_INLINE
__attribute__((noinline))
#endif
static void enemy_tests(Enemy *e, World *w)
{
#define D(c, update)
#define D2(c, c2, update)
#define T(test, update) if (test) { update; return; }
    ENEMY_TYPES
#undef D
#undef D2
#undef T
    glue_unported = UNPORTED_LINE;
}
#endif

void enemy_update(Enemy *e, World *w)
{
#ifndef UPDATE_CHAIN
    if (e->desc == THUG_DESC) { thug_update(e, w); return; }   /* the most common type, before the compare tree */
    switch (e->desc) {
#define D(c, update) case c: update; return;
#define D2(c, c2, update) case c: case c2: update; return;
#define T(test, update)
    ENEMY_TYPES
#undef D
#undef D2
#undef T
    default: break;
    }
    enemy_tests(e, w);
#else
    enemy_chain(e, w);
#endif
}

#if !defined(UPDATE_CHAIN) && !defined(UPDATE_SWITCH)
/* the routine for a descriptor, as enemy_update's switch picks it: one function per D entry (the update with
 * enemy_update's arguments, most a tail call), enemy_tests for any other descriptor (its T tests run on each call,
 * as before) */
#define D(c, update) static void upd_##c(Enemy *e, World *w) { (void)e; (void)w; update; }
#define D2(c, c2, update) static void upd_##c(Enemy *e, World *w) { (void)e; (void)w; update; }
#define T(test, update)
ENEMY_TYPES
#undef D
#undef D2
#undef T
/* (out of line: called only when a slot's descriptor changes, and game_frame's 14 unrolled slots would each hold a
 * copy of the switch. -DUPD_FN_INLINE: the compiler's choice) */
#ifndef UPD_FN_INLINE
__attribute__((noinline))
#endif
EnemyFn enemy_update_fn(uint16_t desc)
{
    switch (desc) {
#define D(c, update) case c: return upd_##c;
#define D2(c, c2, update) case c: case c2: return upd_##c;
#define T(test, update)
    ENEMY_TYPES
#undef D
#undef D2
#undef T
    default: return enemy_tests;
    }
}
/* game_frame's routine per slot and the descriptor it was picked for (enemy_update itself for a descriptor of 0
 * until a slot first meets another) */
uint16_t eng_upd_desc[14];
EnemyFn eng_upd_fn[14] = { enemy_update, enemy_update, enemy_update, enemy_update, enemy_update, enemy_update,
                           enemy_update, enemy_update, enemy_update, enemy_update, enemy_update, enemy_update,
                           enemy_update, enemy_update };
#endif

#ifdef OFF_SCREEN_CALL
int obj_off_screen(const Enemy *e, const World *w, uint16_t margin)
{
    return obj_off_screen_sides(e, w, margin, data8(0x83DB46u + w->section));
}

int obj_off_screen_sides(const Enemy *e, const World *w, uint16_t margin, uint8_t sides)
{
    uint16_t dx = (uint16_t)(e->x - w->cam_x);
    uint16_t dy = (uint16_t)(e->y - e->height - w->cam_y);
    if ((sides & 1) && ((uint16_t)(dy - 0xFFC0) & 0x8000)) return 1;
    if ((sides & 2) && !((uint16_t)(dy - 0x0140) & 0x8000)) return 1;
    if ((sides & 4) && ((uint16_t)(dx + margin) & 0x8000)) return 1;
    if ((sides & 8) && !((uint16_t)((uint16_t)(dx - margin) - 0x0100) & 0x8000)) return 1;
    return 0;
}
#endif

/* box_touch's first tests (active, on screen, not invulnerable, mode, a box,
 * the depths within reach) on the object's own fields; those that pass take
 * its x and height tests (box_touch_xz) on the same fields, so no Body is
 * built. The active test first, then the depths (they reject most). */
#define MAY_TOUCH(A, O, F0A, MIN_MODE)                                                             \
    (((O)->flags & 0xC0) == 0x80 && touch_depth(A, (O)->y, (O)->half_depth) && !(F0A) &&         \
     (O)->mode >= (MIN_MODE) && ((O)->an.flags33 & 1) && (O)->box)
static inline int touch_depth(const Box *a, uint16_t y, uint8_t half_depth)
{
    uint16_t d = (uint16_t)(y - a->ay);
    if (d & 0x8000) d = (uint16_t)-d;
    return d < 0x80 && ((uint8_t)((uint8_t)d - a->ahalf - half_depth) & 0x80);
}

#ifndef TOUCH_CALLS
/* obj_first_hit's scan with the box in locals and box_touch_xz inline (its table bytes from one address): no Box in
 * memory, no eight-long call per candidate. obj_touch_hit makes the box from its object's fields (no Body copy).
 * -DTOUCH_CALLS: the Body, the Box and the calls; -DTOUCH_CHECK: both, compared on every call (glue_unported) */
typedef struct { uint16_t ax, ay, az; uint8_t aw, ah, ahalf; } TouchBox;
static inline __attribute__((always_inline)) int touch_box(uint8_t flags33, uint8_t box, uint16_t box_table,
                                                           uint8_t facing, uint16_t x, uint16_t y, uint16_t height,
                                                           uint8_t half_depth, TouchBox *o)
{                                                               /* box_of ($82:85C4) */
    uint16_t t;
    uint8_t m;
    if (!(flags33 & 1) || !box) return 0;
    t = (uint16_t)(box * 4 + box_table);
    m = data8(0x830000u + t);
    if (facing) m = (uint8_t)-m;
    o->ax = (uint16_t)((uint16_t)(int16_t)(int8_t)m + x);
    o->ay = y;
    o->az = (uint16_t)((uint16_t)(int16_t)(int8_t)(uint8_t)-data8(0x830000u + (uint16_t)(t + 1)) + height);
    o->aw = data8(0x830000u + (uint16_t)(t + 2)); o->ah = data8(0x830000u + (uint16_t)(t + 3)); o->ahalf = half_depth;
    return 1;
}
static inline __attribute__((always_inline)) uint16_t tabs16(uint16_t v) { return (v & 0x8000) ? (uint16_t)-v : v; }
/* box_touch_xz == 1 ($82:862E's x and height tests; 2, the height edge alone, is not a hit here) */
static inline __attribute__((always_inline)) int touch_xz(uint16_t ax, uint16_t az, uint8_t aw, uint8_t ah,
                                                          uint8_t facing, uint16_t x, uint16_t height, uint8_t box,
                                                          uint16_t box_table, uint16_t *hit_x, uint16_t *hit_z)
{
    uint16_t t = (uint16_t)(box * 4 + box_table), d, hx;
    uint8_t m = data8(0x830000u + t);
    if (facing) m = (uint8_t)-m;
    hx = (uint16_t)((uint16_t)(int16_t)(int8_t)m + x);
    *hit_x = hx;
    d = tabs16((uint16_t)(hx - ax));
    if (d >= 0x80 || !((uint8_t)((uint8_t)d - aw - data8(0x830000u + (uint16_t)(t + 2))) & 0x80)) return 0;
    hx = (uint16_t)((uint16_t)(int16_t)(int8_t)(uint8_t)-data8(0x830000u + (uint16_t)(t + 1)) + height);
    *hit_z = hx;
    d = tabs16((uint16_t)(hx - az));
    if (d >= 0x80) return 0;
    return (((uint8_t)((uint8_t)d - ah - data8(0x830000u + (uint16_t)(t + 3)))) & 0x80) != 0;
}
#define TOUCH_DEPTH(Y, HALF) ({ uint16_t d_ = (uint16_t)((Y) - b.ay); if (d_ & 0x8000) d_ = (uint16_t)-d_;              \
                                d_ < 0x80 && ((uint8_t)((uint8_t)d_ - b.ahalf - (HALF)) & 0x80); })
#ifndef TOUCH_SCAN_STORES
/* touch_xz with the hit point kept in locals: the scan stores it only for the object it returns (every caller reads
 * the point only after a hit; -DTOUCH_SCAN_STORES: each candidate's, as touch_xz), the box's fields in locals, and
 * the active test (+00 bit 7, the sign) apart from the on-screen one (bit 6) */
#define TOUCH_XZ(O)                                                                                                 \
    ({ uint16_t t_ = (uint16_t)((O)->box * 4 + (O)->box_table), d_;                                                \
       uint8_t m_ = data8(0x830000u + t_);                                                                          \
       int r_ = 0;                                                                                                  \
       if ((O)->facing) m_ = (uint8_t)-m_;                                                                          \
       hx = (uint16_t)((uint16_t)(int16_t)(int8_t)m_ + (O)->x);                                                     \
       d_ = tabs16((uint16_t)(hx - ax));                                                                            \
       if (d_ < 0x80 && ((uint8_t)((uint8_t)d_ - aw - data8(0x830000u + (uint16_t)(t_ + 2))) & 0x80)) {             \
           hz = (uint16_t)((uint16_t)(int16_t)(int8_t)(uint8_t)-data8(0x830000u + (uint16_t)(t_ + 1)) + (O)->height); \
           d_ = tabs16((uint16_t)(hz - az));                                                                        \
           r_ = d_ < 0x80 && ((uint8_t)((uint8_t)d_ - ah - data8(0x830000u + (uint16_t)(t_ + 3))) & 0x80);          \
       }                                                                                                            \
       r_; })
#endif
static __attribute__((noinline)) uint16_t touch_scan(World *w, TouchBox b, uint16_t self_base, uint8_t min_mode,
                                                     uint16_t *hit_x, uint16_t *hit_z)
{
    int i, np = world_players(w);
    Enemy *const *ep = w->enemies;
#ifndef TOUCH_SCAN_STORES
    const uint16_t ax = b.ax, ay = b.ay, az = b.az;
    const uint8_t aw = b.aw, ah = b.ah, ahalf = b.ahalf;
    uint16_t hx, hz;
#define TOUCH_DEPTH_L(Y, HALF) ({ uint16_t d_ = (uint16_t)((Y) - ay); if (d_ & 0x8000) d_ = (uint16_t)-d_;              \
                                  d_ < 0x80 && ((uint8_t)((uint8_t)d_ - ahalf - (HALF)) & 0x80); })
    for (i = 0; i < np; i++) {                                    /* players first */
        const PlayerObj *p = w->players[i];
        uint8_t f = p->flags;
        if (!(f & 0x80) || (f & 0x40) || !TOUCH_DEPTH_L(p->y, p->half_depth) || p->invuln || p->mode < min_mode ||
            !(p->an.flags33 & 1) || !p->box || p->base == self_base) continue;
        if (TOUCH_XZ(p)) { *hit_x = hx; *hit_z = hz; return p->base; }
    }
#if !defined(BOXED_ALL) && !defined(TOUCH_ALL)
    {   /* then $1170 on: only the enemies with a frame and a box at the last frame fields (eng_boxed; the others fail
         * the +33 / +53 tests below); -DTOUCH_ALL: every slot */
        uint16_t m = eng_boxed;
        for (i = 0; m; i++, m >>= 1) {
            const Enemy *e;
            uint8_t f;
            if (!(m & 1)) continue;
            e = ep[i];
            f = e->flags;
            if (!(f & 0x80) || (f & 0x40) || !TOUCH_DEPTH_L(e->y, e->half_depth) || e->f0a || e->mode < min_mode ||
                !(e->an.flags33 & 1) || !e->box || e->base == self_base) continue;
            if (TOUCH_XZ(e)) { *hit_x = hx; *hit_z = hz; return e->base; }
        }
    }
#else
    for (i = 0; i < 14; i++) {                                    /* then $1170 on */
        const Enemy *e = ep[i];
        uint8_t f = e->flags;
        if (!(f & 0x80) || (f & 0x40) || !TOUCH_DEPTH_L(e->y, e->half_depth) || e->f0a || e->mode < min_mode ||
            !(e->an.flags33 & 1) || !e->box || e->base == self_base) continue;
        if (TOUCH_XZ(e)) { *hit_x = hx; *hit_z = hz; return e->base; }
    }
#endif
#undef TOUCH_DEPTH_L
#else
    for (i = 0; i < np; i++) {                                    /* players first */
        const PlayerObj *p = w->players[i];
        if ((p->flags & 0xC0) != 0x80 || !TOUCH_DEPTH(p->y, p->half_depth) || p->invuln || p->mode < min_mode ||
            !(p->an.flags33 & 1) || !p->box || p->base == self_base) continue;
        if (touch_xz(b.ax, b.az, b.aw, b.ah, p->facing, p->x, p->height, p->box, p->box_table, hit_x, hit_z)) return p->base;
    }
    for (i = 0; i < 14; i++) {                                    /* then $1170 on */
        const Enemy *e = ep[i];
        if ((e->flags & 0xC0) != 0x80 || !TOUCH_DEPTH(e->y, e->half_depth) || e->f0a || e->mode < min_mode ||
            !(e->an.flags33 & 1) || !e->box || e->base == self_base) continue;
        if (touch_xz(b.ax, b.az, b.aw, b.ah, e->facing, e->x, e->height, e->box, e->box_table, hit_x, hit_z)) return e->base;
    }
#endif
    return 0;
}
#endif
#if defined(TOUCH_CALLS) || defined(TOUCH_CHECK)
static uint16_t obj_first_hit_calls(World *w, const Body *self, uint8_t min_mode, uint16_t *hit_x, uint16_t *hit_z)
{
    Box a;
    int i, np = world_players(w);
    uint16_t self_base = self->base;
    Enemy *const *ep = w->enemies;
    if (!box_of(self, &a)) return 0;
    for (i = 0; i < np; i++) {                                    /* players first */
        const PlayerObj *p = w->players[i];
        if (!MAY_TOUCH(&a, p, p->invuln, min_mode) || p->base == self_base) continue;
        if (box_touch_xz(&a, p->facing, p->x, p->height, p->box, p->box_table, hit_x, hit_z) == 1) return p->base;
    }
    for (i = 0; i < 14; i++) {                                    /* then $1170 on */
        const Enemy *e = ep[i];
        if (!MAY_TOUCH(&a, e, e->f0a, min_mode) || e->base == self_base) continue;
        if (box_touch_xz(&a, e->facing, e->x, e->height, e->box, e->box_table, hit_x, hit_z) == 1) return e->base;
    }
    return 0;
}

#endif
#ifdef TOUCH_CHECK
static uint16_t touch_check(World *w, const Body *self, uint8_t min_mode, uint16_t got, uint16_t hx, uint16_t hz)
{
    uint16_t x = hx, z = hz, r = obj_first_hit_calls(w, self, min_mode, &x, &z);
    if (r != got || (r && (x != hx || z != hz))) glue_unported = __LINE__;
    return got;
}
#endif

uint16_t obj_first_hit(World *w, const Body *self, uint8_t min_mode, uint16_t *hit_x, uint16_t *hit_z)
{
#ifndef TOUCH_CALLS
    TouchBox b;
    uint16_t r;
    if (!touch_box(self->anim_flags, self->box, self->box_table, self->facing, self->x, self->y, self->height,
                   self->half_depth, &b)) return 0;
    r = touch_scan(w, b, self->base, min_mode, hit_x, hit_z);
#ifdef TOUCH_CHECK
    r = touch_check(w, self, min_mode, r, *hit_x, *hit_z);
#endif
    return r;
#else
    return obj_first_hit_calls(w, self, min_mode, hit_x, hit_z);
#endif
}

/* $82:DFF8 */
int obj_touch_hit(Enemy *e, World *w)
{
    HitInfo h;
    uint16_t other, hx = 0, hz = 0, ox;
    uint8_t t;
#ifndef TOUCH_CALLS
    {
        TouchBox b;
        if (!touch_box(e->an.flags33, e->box, e->box_table, e->facing, e->x, e->y, e->height, e->half_depth, &b))
            return 0;
        other = touch_scan(w, b, e->base, 2, &hx, &hz);           /* $82:84A2 */
#ifdef TOUCH_CHECK
        { Body me; enemy_body(e, &me); other = touch_check(w, &me, 2, other, hx, hz); }
#endif
    }
#else
    Body me;
    enemy_body(e, &me);
    other = obj_first_hit(w, &me, 2, &hx, &hz);                  /* $82:84A2 */
#endif
    if (!other) return 0;
    if (player_index(other) >= 0) { t = player_obj(w, other)->chr; ox = player_obj(w, other)->x; }
    else { Enemy *o = world_enemy(w, other); t = o->type; ox = o->x; }
    if (t > 0x10) return 1;                                       /* not a fighter or the car */
    hit_clear(&h);
    h.attacker = e->base;
    h.att_kind = e->kind;
    h.att_table = e->dmg_table;                                   /* the hit object's +71 is this one */
    h.att_level = e->f7b;
    h.direction = e->x >= ox ? 0 : 1;
    h.type = 4; h.index = 0; h.mode = 4;
    h.spark_x = hx; h.spark_z = hz;
    h.no_effects = w->no_effects;
    if (player_index(other) >= 0) player_obj(w, other)->hit_by = e->base;
    else world_enemy(w, other)->hit_by = e->base;
    obj_was_hit(w, other, &h);                                    /* $81:8259 */
#ifndef TOUCH_BAR_UNQUEUED
    if (t < 3) obj_health_bar(w, other, e->base);                 /* $82:CDF3 */
#else
    if (t < 3) obj_health_bar_set(w, other, e->base);             /* a check: unqueued, as the linker's --wrap left it */
#endif
    return 1;
}

void obj_place_held(World *w, uint16_t hx, uint16_t hy, uint16_t hz, uint8_t hfacing,
                    uint16_t offx, uint16_t offz, uint16_t *x, uint16_t *y, uint16_t *z)
{
    uint16_t px = hx, pz = hz, left, last;
    left = hfacing ? (uint16_t)-offx : offx;
    if (!(offz & 0x8000)) pz = (uint16_t)(pz + offz);
    last = px;
    while (left) {
        uint16_t step;
        if (left & 0x8000) step = (left <= 0xFFF8) ? 0xFFF8 : left;
        else step = left > 8 ? 8 : left;
        w->phys->push_x = step;                              /* $2021 */
        left = (uint16_t)(left - step);
        px = (uint16_t)(px + step);
        if (physics_probe(w->phys, px, hy, pz) == 1) { px = last; break; }
        last = px;
    }
    *x = px; *y = hy; *z = pz;
}

/* an object's type removal (descriptor +04), as $80:F309 (removed objects)
 * and $80:F32F (every object, at an area's end) call it */
void obj_remove(Enemy *e, World *w)
{
    if (e->desc == THUG_DESC) thug_remove(e, w);
    else if (e->desc == CONTAINER_DESC || e->desc == CRATE_DESC) container_remove(w);
    else if (e->desc == GRAPPLER_DESC) grappler_remove(e, w);
    else if (e->desc == STALKER_DESC || e->desc == THROWER_DESC) stalker_remove(e, w);
    else if (e->desc == CHARGER_DESC) charger_remove(e, w);
    else if (e->desc == LEAPER_DESC) leaper_remove(e, w);
    else if (e->desc == WRESTLER_DESC || e->desc == WRESTLER_BOSS_DESC) wrestler_remove(e, w);
    else if (e->desc == STOMPER_DESC) stomper_remove(e, w);
    else if (e->desc == BRUISER_DESC) bruiser_remove(e, w);
    else if (e->desc == ROOFBOSS_DESC) roofboss_remove(e, w);
    else if (e->desc == SHRINEBOSS_DESC) shrineboss_remove(e, w);
    else if (e->desc == ACROBAT_DESC) acrobat_remove(e, w);
    else if (e->desc == CAR_DESC) car_remove(w);
    else if (e->desc == WOBBLE_DESC) wobble_remove(e);
    else if (e->desc == PROP18_DESC) prop18_remove(e);
    else if (train_obj(e)) train_remove(e, w);
    else if (e->desc == BOX13_DESC) container_remove(w);           /* $82:D462 */
    else if (scenery6_remove(e, w)) return;
    else if (ending_remove(e, w)) return;
    else if (e->desc == WATER_DESC) water_remove(e);
    else if (e->desc == BOB_DESC) bob_remove(e);
}
