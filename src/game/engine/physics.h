/* FF2 physics step: movement, screen clamp, object blocking, stage collision
 * (docs/re/ff2_engine_notes.md, "Physics"). */
#ifndef PHYSICS_H
#define PHYSICS_H

#include <stdint.h>
#include <stddef.h>

typedef struct Body {
    uint16_t base;       /* slot address */
    uint8_t flags;       /* +00: bit 7 active, bit 6 off, bit 3 solid */
    uint8_t f0a;         /* +0A */
    uint8_t facing;      /* +0E */
    uint16_t xfrac, x;   /* +0F, +11 */
    uint16_t yfrac, y;   /* +13, +15 (depth) */
    uint16_t height;     /* +19 (altitude) */
    uint16_t vxfrac, vx; /* +1B, +1D */
    uint16_t vyfrac, vy; /* +1F, +21 */
    uint8_t anim_flags;  /* +33 (bit 0: has a frame) */
    uint8_t box;         /* +53: collision box id from the frame entry */
    uint8_t mode;        /* +65 */
    uint16_t box_table;  /* +66: box table address (bank $83) */
    uint8_t half_depth;  /* +6A */
} Body;
typedef char body_fx_ok[offsetof(Body, x) - offsetof(Body, xfrac) == 2 && offsetof(Body, y) - offsetof(Body, yfrac) == 2 &&
                       offsetof(Body, vx) - offsetof(Body, vxfrac) == 2 && offsetof(Body, vy) - offsetof(Body, vyfrac) == 2 &&
                       offsetof(Body, xfrac) % 2 == 0 && offsetof(Body, yfrac) % 2 == 0 &&
                       offsetof(Body, vxfrac) % 2 == 0 && offsetof(Body, vyfrac) % 2 == 0 ? 1 : -1];   /* fx_get / fx_put */

/* a 16.16 value kept as its fraction word followed by its whole word (frac, then whole: Body's, Enemy's position and
 * speed): fx_get gives whole << 16 | frac, fx_put writes it back. On a big-endian 68000 each is one long access (the
 * pair is word aligned) and a swap; -DSTEP_WORDS: by words */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ && !defined(STEP_WORDS)
typedef uint32_t __attribute__((may_alias)) fx_u32;
static inline __attribute__((always_inline)) uint32_t fx_get(const uint16_t *frac)
{
    uint32_t a = *(const fx_u32 *)frac;
    return (a << 16) | (a >> 16);
}
static inline __attribute__((always_inline)) void fx_put(uint16_t *frac, uint32_t v)
{
    *(fx_u32 *)frac = (v << 16) | (v >> 16);
}
#else
static inline uint32_t fx_get(const uint16_t *frac) { return ((uint32_t)frac[1] << 16) | frac[0]; }
static inline void fx_put(uint16_t *frac, uint32_t v) { frac[0] = (uint16_t)v; frac[1] = (uint16_t)(v >> 16); }
#endif

typedef struct PhysWorld {
    uint16_t cam_x, cam_y;       /* $AB3D, $AB41 */
    uint16_t screen_w;           /* 256 in FF2; 384 in the arcade edition (players stay 32 px inside) */
    /* stage collision maps: block table ($7E:D62D) and cells ($7E:E000) */
    uint8_t (*block)(uint16_t index);
    uint16_t (*cell)(uint16_t offset);
    /* the block table itself, when the host has one (non-null): read directly (indexes from blocks_len on: no block,
     * as `block` gives) instead of through `block` */
    const uint8_t *blocks;
    uint16_t blocks_len;
    /* the cells themselves, when the host has them (cells non-null): cell_collide reads a cell word there, at
     * offset o (always even) from cells, or, with cells_bix, from cells + (cells_bix[o >> 4] << 4) + (o & 15)
     * (0 at o + 1 >= cells_len), unless the host's run-time patches may cover it (*patches non-zero and o >= 4096
     * or its bit in patch_bits set): then through `cell`, as always when cells is null. The host keeps these
     * current (an area's switch changes them; patches and patch_bits change as cells are set) */
    const unsigned char *cells;
    unsigned short cells_len;
    const unsigned char *cells_bix;
    const int *patches;
    const unsigned char *patch_bits;
    /* solid-object scan: bodies in the enemy area, in slot order */
    Body *bodies;
    int body_count;
    /* results FF2 leaves in globals */
    uint16_t result;     /* $202B: collision cell / result word */
    uint16_t blocker;    /* $202D: blocking object when the step returns 3; otherwise
                          * stage-collision scratch (the cell's second height) */
    uint16_t flags;      /* $D72D: step flags and movement directions */
    uint16_t old_x, old_y; /* $D72F, $D731 */
    uint8_t iterations;  /* $D733 */
    uint8_t pushed;      /* $D734 */
    /* push amounts: FF2 keeps these in global scratch ($2021, $2025), and some
     * collision paths reuse whatever they already hold */
    uint16_t push_x, push_y;
    int unported;        /* set when a collision shape not yet ported is met */
    /* writes one collision cell ($7E:E000 + offset); null: the map stays */
    void (*cell_set)(uint16_t offset, uint16_t value);
    /* an object blocks the moving one while both are left of the camera:
     * the blocker's descriptor +0C ($81:826E, A = its x), run by the caller
     * that set it (with `ctx`); null: phys_offscreen_block */
    void (*blocked)(void *ctx, uint16_t other);
    void *ctx;
    uint16_t h1;         /* $2029: the last cell's first height (stage-collision scratch, kept
                          * between calls; type $0E's spawns read its low byte as the level) */
    /* bit n: bodies[n] is solid (+00 bit 3), kept by game_frame's copies when
     * solid_known (game/engine/frame.c); physics_blocker returns at once when
     * none is. 0: unknown (a host that fills the bodies itself), every body scanned */
    uint16_t solid;
    uint8_t solid_known;
    /* with solid_known: bit n set when bodies[n] is solid and passes blocks()' first tests (+00 bits 7-6 = 10, +0A 0,
     * +65 not 0, a frame, a box): the only Bodies that can block (kept by the same copies as solid) */
    uint16_t blk;
    /* the cells by 16-px square (cell_collide), when the host gives the storage (null: every lookup in full): an
     * entry holds the cell word of a square whose block is not $FF. A square's word changes only when the area's maps
     * do (load_blocks) or a cell is set (stage_cells_floor); both clear it (physics_cells_changed) */
    struct PhysCellCache *cell_cache;
} PhysWorld;

#define PHYS_CELL_CACHE 64
typedef struct PhysCellCache {
    struct { uint16_t tag, cell; } e[PHYS_CELL_CACHE];   /* tag: the square's key | $8000, 0 empty */
} PhysCellCache;
/* the cells, blocks or patches changed: no cached square is kept */
void physics_cells_changed(PhysWorld *w);

/* $80:F058. `mode` is A on entry. Returns the result byte (0 free, 1 pushed,
 * 2 blocked by the stage, 3 blocked by an object). */
uint8_t physics_step(Body *o, PhysWorld *w, uint16_t mode);
/* 1 when physics_step may call physics_blocker on its Body (its step_blocker); else the step reads and writes only
 * the Body's motion fields (xfrac to y, vxfrac to vy, height), so a caller may copy just those. The check builds
 * (and -DBLOCKER_CALL ...) always call it. -DSTEP_BODY_FULL: callers copy the whole Body every time */
static inline __attribute__((always_inline)) int step_reads_body(const PhysWorld *w)
{
#if !defined(BLOCKER_CALL) && !defined(BLOCK_SCAN) && !defined(BLOCK_SOLID) && !defined(BLOCK_BOX) && !defined(BODY_CHECK) && !defined(PHYS_CHECK)
    return !(w->solid_known && !w->blk);
#else
    (void)w;
    return 1;
#endif
}
/* with step_reads_body 1: 1 when physics_blocker may read the Body's +00, +0A and mode too (blocker_scan: no
 * solid_known, or the check builds); else it reads only the base, +33, the box and box table, the facing, x, y, the
 * height and the half depth */
static inline __attribute__((always_inline)) int blocker_reads_all(const PhysWorld *w)
{
#if !defined(BLOCK_SCAN) && !defined(BLOCK_BOX) && !defined(BODY_CHECK) && !defined(PHYS_CHECK)
    return !w->solid_known;
#else
    (void)w;
    return 1;
#endif
}
/* $80:F03C: stage collision at a point (direction flags $0F); result as above. physics_probe_at reads the point by a
 * pointer (no three zero-extended pushes): xyz[0] x, xyz[2] y, xyz[4] the height, as an object's x, yfrac, y, hfrac,
 * height run (physics_probe_obj: Enemy, PlayerObj; the layout checked at each use). The same code twice: a computed
 * point keeps physics_probe (a point built in the caller's frame cost stage_wall_probe a frame and two registers).
 * -DPROBE_ARGS: the four-argument call only */
uint8_t physics_probe(PhysWorld *w, uint16_t x, uint16_t y, uint16_t z);
#ifndef PROBE_ARGS
uint8_t physics_probe_at(PhysWorld *w, const uint16_t *xyz);
#define physics_probe_obj(w, o) \
    ((void)sizeof(char[offsetof(__typeof__(*(o)), y) - offsetof(__typeof__(*(o)), x) == 4 && \
                       offsetof(__typeof__(*(o)), height) - offsetof(__typeof__(*(o)), x) == 8 ? 1 : -1]), \
     physics_probe_at((w), &(o)->x))
#else
#define physics_probe_obj(w, o) physics_probe((w), (o)->x, (o)->y, (o)->height)
#endif
/* $82:84F4: the solid object blocking `o`, or 0 */
uint16_t physics_blocker(const Body *o, const PhysWorld *w);

/* a check (not FF2), -DBODY_STALE_CHECK: bit n of body_stale is set while bodies[n] holds a copy older than the full
 * copies game_frame made before the Bodies were kept solid-only (game/engine/frame.c: an active Body not solid keeps
 * its base and flags only); every read of a Body's other fields counts in body_stale_reads when its bit is set */
#ifdef BODY_STALE_CHECK
extern uint16_t body_stale;
extern unsigned long body_stale_reads, body_stale_checked;
#define BODY_READ(bodies, s) ((void)(body_stale_checked++, (body_stale & (1u << ((s) - (bodies)))) && body_stale_reads++))
#define BODY_FRESH(bodies, s) (body_stale &= (uint16_t)~(1u << ((s) - (bodies))))
#define BODY_STALE(bodies, s) (body_stale |= (uint16_t)(1u << ((s) - (bodies))))
#else
#define BODY_READ(bodies, s) ((void)0)
#define BODY_FRESH(bodies, s) ((void)0)
#define BODY_STALE(bodies, s) ((void)0)
#endif
/* blocks()' first tests on a copied Body: 1 when it can block (PhysWorld.blk) */
static inline uint16_t body_can_block(const Body *b)
{
    return (b->flags & 0xC0) == 0x80 && !b->f0a && b->mode && (b->anim_flags & 1) && b->box;
}
/* Called when an object blocks `o` while both are left of the camera ($81:826E) */
void phys_offscreen_block(uint16_t other);

#endif
