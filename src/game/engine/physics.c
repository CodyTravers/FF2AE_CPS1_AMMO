/*
 * FF2 physics step, rewritten from $80:F058-$80:F210, the stage collision
 * $80:E9DE-$80:F011 and object blocking $82:84F4-$82:8670.
 * 8- and 16-bit arithmetic follows FF2 exactly (sign extension of 8-bit box
 * offsets, 8-bit overlap tests, unsigned compares).
 */
#include <stddef.h>
#include "physics.h"
#include "../ai/engine.h"
#ifdef PHYS_CHECK
extern int glue_unported;
#endif

static uint16_t abs16(uint16_t v) { return (v & 0x8000) ? (uint16_t)-v : v; }
static uint16_t sx8(uint8_t v) { return (v & 0x80) ? (uint16_t)(0xFF00 | v) : v; }
static int neg8(uint8_t v) { return (v & 0x80) != 0; }

/* ---- object blocking ($82:84F4) ---- */

typedef struct { uint16_t x, y, z; uint8_t w, d, h, half; } Box;

static int self_box(const Body *o, Box *b)            /* $82:85C4 */
{
    uint16_t t;
    uint8_t dx;
    if (!(o->anim_flags & 1) || o->box == 0) return 0;
    t = (uint16_t)(o->box * 4 + o->box_table);
    dx = o->facing ? (uint8_t)(0 - data8(0x830000u + t)) : data8(0x830000u + t);
    b->x = (uint16_t)(sx8(dx) + o->x);
    b->z = (uint16_t)(sx8((uint8_t)(0 - data8(0x830000u + (uint16_t)(t + 1)))) + o->height);
    b->y = o->y;
    b->w = data8(0x830000u + (uint16_t)(t + 2));
    b->h = data8(0x830000u + (uint16_t)(t + 3));
    b->half = o->half_depth;
    return 1;
}

static int blocks(const Body *s, const Box *b)        /* $82:862E with $82:81E4/8205/824E */
{
    uint16_t t, d;
    uint8_t dx;
    if ((s->flags & 0xC0) != 0x80 || s->f0a != 0 || s->mode < 1) return 0;
    if (!(s->anim_flags & 1) || s->box == 0) return 0;
    t = (uint16_t)(s->box * 4 + s->box_table);
    d = abs16((uint16_t)(s->y - b->y));                                   /* depth */
    if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - b->half - s->half_depth))) return 0;
    dx = s->facing ? (uint8_t)(0 - data8(0x830000u + t)) : data8(0x830000u + t);
    d = abs16((uint16_t)((uint16_t)(sx8(dx) + s->x) - b->x));            /* x */
    if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - b->w - data8(0x830000u + (uint16_t)(t + 2))))) return 0;
    d = abs16((uint16_t)((uint16_t)(sx8((uint8_t)(0 - data8(0x830000u + (uint16_t)(t + 1)))) + s->height) - b->z));
    if (d >= 0x80) return 0;                                              /* altitude */
    return neg8((uint8_t)((uint8_t)d - b->h - data8(0x830000u + (uint16_t)(t + 3))));
}

static __attribute__((noinline)) uint16_t blocker_scan(const Body *o, const PhysWorld *w)   /* (out of line: the fast path keeps its registers) */
{
    Box b;
    const Body *s = w->bodies, *end = s + w->body_count;
    uint16_t me = o->base;
    if (w->solid_known && !w->solid) return 0;    /* no solid body (as the scan below finds) */
    for (; s != end; s++)                         /* the first solid body but o (most frames: none) */
        if ((s->flags & 0x08) && s->base != me) break;
    if (s == end || !self_box(o, &b)) return 0;
    for (; s != end; s++) {
        if (!(s->flags & 0x08) || s->base == me) continue;
        BODY_READ(w->bodies, s);
        if (blocks(s, &b)) return s->base;
    }
    return 0;
}

/* blocks()' x and altitude tests of s against o's own box, made in *b on the first call (self_box's x, z, w, h); out of
 * line, so that the Body loop keeps its few registers */
typedef struct { uint16_t x, z; uint8_t w, h, have; } OwnBox;
static __attribute__((noinline, noipa)) int blk_meets(const Body *o, const Body *s, OwnBox *b)
{
    uint16_t t, d;
    uint8_t dx;
    if (!b->have) {
        t = (uint16_t)(o->box * 4 + o->box_table);
        dx = o->facing ? (uint8_t)(0 - data8(0x830000u + t)) : data8(0x830000u + t);
        b->x = (uint16_t)(sx8(dx) + o->x);
        b->z = (uint16_t)(sx8((uint8_t)(0 - data8(0x830000u + (uint16_t)(t + 1)))) + o->height);
        b->w = data8(0x830000u + (uint16_t)(t + 2));
        b->h = data8(0x830000u + (uint16_t)(t + 3));
        b->have = 1;
    }
    t = (uint16_t)(s->box * 4 + s->box_table);
    dx = s->facing ? (uint8_t)(0 - data8(0x830000u + t)) : data8(0x830000u + t);
    d = abs16((uint16_t)((uint16_t)(sx8(dx) + s->x) - b->x));
    if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - b->w - data8(0x830000u + (uint16_t)(t + 2))))) return 0;
    d = abs16((uint16_t)((uint16_t)(sx8((uint8_t)(0 - data8(0x830000u + (uint16_t)(t + 1)))) + s->height) - b->z));
    return d < 0x80 && neg8((uint8_t)((uint8_t)d - b->h - data8(0x830000u + (uint16_t)(t + 3))));
}

/* physics_blocker's Body loop in 68000 (-DBLOCK_C: the C loop; hosts other than the 68000 build and the stale check
 * use the C): from s, the first Body whose bit in *m (bit 0: s) is set, whose base is not me and whose depth meets
 * (|its y - y| < $80 and (that - half - its +6A) negative in 8 bits); *m is then shifted past it. 0 when none */
#if defined(__m68k__) && !defined(BLOCK_C) && !defined(BLOCK_SOLID) && !defined(BODY_STALE_CHECK)
#define BLOCK_ASM 1
_Static_assert(sizeof(Body) == 32 && offsetof(Body, base) == 0 && offsetof(Body, y) == 12 && offsetof(Body, half_depth) == 30,
               "blk_next's Body offsets");
static inline __attribute__((always_inline)) const Body *blk_next(uint16_t *mp, const Body *s, uint16_t me, uint16_t y, uint8_t half)
{
    uint16_t m = *mp, d;
    __asm__("   tst.w   %[m]\n"
            "   jeq     9f\n"
            "1: lsr.w   #1,%[m]\n"
            "   jcc     3f\n"
            "   cmp.w   (%[s]),%[me]\n"
            "   jeq     3f\n"
            "   move.w  12(%[s]),%[d]\n"
            "   sub.w   %[y],%[d]\n"
            "   jpl     2f\n"
            "   neg.w   %[d]\n"
            "2: cmp.w   #0x80,%[d]\n"
            "   jcc     3f\n"
            "   sub.b   %[half],%[d]\n"
            "   sub.b   30(%[s]),%[d]\n"
            "   jmi     8f\n"
            "3: lea     32(%[s]),%[s]\n"
            "   tst.w   %[m]\n"
            "   jne     1b\n"
            "9: sub.l   %[s],%[s]\n"
            "8:\n"
            : [m] "+d"(m), [s] "+a"(s), [d] "=&d"(d)
            : [me] "d"(me), [y] "d"(y), [half] "d"(half)
            : "cc");
    *mp = m;
    return s;
}
#else
#define BLOCK_ASM 0
#endif
#ifdef BODY_CHECK
extern unsigned long body_check_n, body_check_bad;
#endif
/* with the solid mask kept (game_frame: bit n set exactly when bodies[n] has +00 bit 3), only the solid Bodies are
 * visited, in slot order as the scan; a host that fills the Bodies itself (solid_known 0) scans them all.
 * -DBLOCK_SCAN: always the scan. */
uint16_t physics_blocker(const Body *o, const PhysWorld *w)
{
#ifndef BLOCK_SCAN
#ifndef BLOCK_BOX
    /* the scan below with blocks() inlined: o's own box x / z (its table reads) made only when a Body passes the
     * tests before them (its flags, +0A, +65, a frame and box, the depth); -DBLOCK_BOX: self_box first, as FF2 */
    if (w->solid_known) {
        const Body *s = w->bodies;
        uint16_t me = o->base, r = 0;
#ifndef BLOCK_SOLID
        uint16_t m = w->blk;                              /* the solid Bodies past blocks()' first tests */
#else
        uint16_t m = w->solid;                            /* -DBLOCK_SOLID: every solid Body */
#endif
#if !BLOCK_ASM
        for (; m; m >>= 1, s++)                           /* (an early out only: blk_next skips me itself) */
            if ((m & 1) && s->base != me) break;
#endif
        if (m && (o->anim_flags & 1) && o->box != 0) {
            uint16_t y = o->y;
            uint8_t half = o->half_depth;
            OwnBox ob;
            ob.have = 0;
#if BLOCK_ASM
            for (;; s++) {                                  /* (blk_next shifted m past s's bit) */
                s = blk_next(&m, s, me, y, half);             /* the next Body past the bit, me and depth tests */
                if (!s) break;
#else
            for (; m; m >>= 1, s++) {
                if (!(m & 1) || s->base == me) continue;
                BODY_READ(w->bodies, s);
#ifdef BLOCK_SOLID
                if ((s->flags & 0xC0) != 0x80 || s->f0a != 0 || s->mode < 1 || !(s->anim_flags & 1) || s->box == 0) continue;
#endif
                {
                    uint16_t d = abs16((uint16_t)(s->y - y));
                    if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - half - s->half_depth))) continue;
                }
#endif
                if (blk_meets(o, s, &ob)) { r = s->base; break; }
            }
        }
#ifdef BODY_CHECK
        body_check_n++;
        if (r != blocker_scan(o, w)) body_check_bad++;
#endif
#ifdef PHYS_CHECK
        if (r != blocker_scan(o, w)) glue_unported = __LINE__;   /* a check (68000 runs): the loop against the scan */
#endif
        return r;
    }
#else
    if (w->solid_known) {
        Box b;
        const Body *s = w->bodies;
        uint16_t m = w->solid, me = o->base, r = 0;
        for (; m; m >>= 1, s++)
            if ((m & 1) && s->base != me) break;
        if (m && self_box(o, &b))
            for (; m; m >>= 1, s++)
                if ((m & 1) && s->base != me && (BODY_READ(w->bodies, s), blocks(s, &b))) { r = s->base; break; }
#ifdef BODY_CHECK
        body_check_n++;
        if (r != blocker_scan(o, w)) body_check_bad++;
#endif
        return r;
    }
#endif
#endif
    return blocker_scan(o, w);
}

/* ---- screen clamp ($80:F1A6): returns how many edges were hit ---- */

static int screen_clamp(Body *o, const PhysWorld *w)
{
    int n = 0;
    uint16_t d;
    if (!(w->flags & 0x10)) return 0;
    d = (uint16_t)(o->x - w->cam_x);
    if ((d & 0x8000) || d < 0x20) { o->x = (uint16_t)(0x20 + w->cam_x); n++; }
    else if (d >= (uint16_t)(w->screen_w - 0x20)) { o->x = (uint16_t)(w->screen_w - 0x21 + w->cam_x); n++; }
    d = (uint16_t)(o->y - w->cam_y);
    if (d < 0x60) { o->y = (uint16_t)(0x60 + w->cam_y); n++; return n; }
    d = (uint16_t)(o->y - o->height - w->cam_y);
    if (!(d & 0x8000) && d >= 0xD8) { o->y = (uint16_t)(0xD7 + o->height + w->cam_y); n++; }
    return n;
}

/* ---- stage collision ($80:E9DE) ---- */

enum { R_FREE = 0, R_PUSH = 1, R_BLOCK = 2 };
/* direction resolvers ($80:EFA5-$80:F00D) */
enum { PUSH_Y_UP, PUSH_Y_KEEP, PUSH_Y_DOWN, PUSH_Y_DOWN_KEEP, PUSH_X_UP, PUSH_X_KEEP, PUSH_X_DOWN, PUSH_X_DOWN_KEEP, NONE };

typedef struct { uint16_t x, y, z, h1, h2; } Probe;

/* the stage collision inlined into physics_step's loop and physics_probe (the probe then stays in registers);
 * -DPROBE_CALLS: as calls */
#ifndef PROBE_CALLS
#define PROBE_INLINE static inline __attribute__((always_inline))
#else
#define PROBE_INLINE static
#endif
PROBE_INLINE uint8_t resolve(int how, Probe *p, PhysWorld *w)
{
    uint16_t *dx = &w->push_x, *dy = &w->push_y;
    switch (how) {
    case PUSH_Y_UP: *dy = (uint16_t)((~p->y & 0x0F) + 1); /* fall through */
    case PUSH_Y_KEEP: *dx = 0; w->flags &= (uint16_t)~0x0003; break;
    case PUSH_Y_DOWN: *dy = (uint16_t)~(p->y & 0x0F); *dx = 0; w->flags &= (uint16_t)~0x0003; break;
    case PUSH_Y_DOWN_KEEP: *dx = 0; w->flags &= (uint16_t)~0x0003; break;
    case PUSH_X_UP: *dx = (uint16_t)((~p->x & 0x0F) + 1); /* fall through */
    case PUSH_X_KEEP: *dy = 0; w->flags &= (uint16_t)~0x000C; break;
    case PUSH_X_DOWN: *dx = (uint16_t)~(p->x & 0x0F); *dy = 0; w->flags &= (uint16_t)~0x000C; break;
    case PUSH_X_DOWN_KEEP: *dy = 0; w->flags &= (uint16_t)~0x000C; break;
    default: break;
    }
    return R_PUSH;
}

/* direction tables, indexed by the movement bits in $D72D (low 4 bits) */
#define A PUSH_Y_UP
#define B PUSH_Y_DOWN
#define C PUSH_X_UP
#define D PUSH_X_DOWN
#define N NONE
#define AK PUSH_Y_KEEP
#define DK PUSH_X_DOWN_KEEP
#define CK PUSH_X_KEEP
#define BK PUSH_Y_DOWN_KEEP
static const signed char dir_tables[10][16] = {
    /* shape 1 ($80:EB23) */ { A, A, B, N, C, A, C, C, D, A, D, D, N, A, B, N },
    /* shape 2 ($80:EB63) */ { B, A, B, N, C, C, B, C, D, D, B, D, N, A, B, N },
    /* shape 3 ($80:EBA3) */ { C, A, B, N, C, C, C, C, D, A, B, D, N, A, B, N },
    /* shape 4 ($80:EBE3) */ { D, A, B, N, C, A, B, C, D, D, D, D, N, A, B, N },
    /* shapes 8, 13, 14 ($80:EDA0) */ { AK, AK, B, N, C, AK, B, C, DK, DK, DK, DK, N, AK, B, N },
    /* shapes 7, 11, 12 ($80:ED28) */ { AK, AK, B, N, CK, CK, CK, CK, D, AK, B, D, N, AK, B, N },
    /* shape 5 ($80:EC4B) */ { AK, AK, B, N, C, AK, C, C, D, AK, D, D, N, AK, B, N },
    /* shape 6 ($80:ECB3) */ { BK, A, BK, N, C, C, BK, C, D, D, BK, D, N, A, BK, N },
    /* shape 9 ($80:EE16) */ { BK, A, BK, N, CK, CK, CK, CK, D, A, BK, D, N, A, BK, N },
    /* shape 10 ($80:EE8D) */ { BK, A, BK, N, C, A, BK, C, DK, DK, DK, DK, N, A, BK, N },
};
#undef BK
#undef A
#undef B
#undef C
#undef D
#undef N
#undef AK
#undef DK
#undef CK

/* probe: physics_probe's call (w->flags $000F, and nothing on its way here changes them): every table's entry 15 is
 * NONE, so the resolver writes nothing and gives R_PUSH */
PROBE_INLINE uint8_t against(uint16_t h, int table, Probe *p, PhysWorld *w, int probe)
{
    w->result = h;
    if (h == p->z) return R_FREE;
    if ((uint16_t)(h - p->z) & 0x8000) return R_BLOCK;
#ifdef PHYS_CHECK
    if (probe && ((w->flags & 0x0F) != 0x0F || dir_tables[table][0x0F] != NONE)) glue_unported = __LINE__;
#endif
    if (probe) return R_PUSH;
    return resolve(dir_tables[table][w->flags & 0x0F], p, w);
}

static uint16_t height_field(uint16_t v)
{
    v &= 0x01F8;
    return v == 0x01F8 ? 0xC000 : v;
}

/* t[i] for i under $8000: on the 68000 one (An,Dn.w) read (GCC zero-extends a 16-bit index to a long first);
 * -DCELL_INDEX_LONG: t[i] */
static inline __attribute__((always_inline)) uint8_t byte_w(const uint8_t *t, uint16_t i)
{
#if defined(__m68k__) && !defined(CELL_INDEX_LONG)
    uint8_t r;
    __asm__("move.b (%1,%2.w),%0" : "=d"(r) : "a"(t), "d"(i));
    return r;
#else
    return t[i];
#endif
}

/* the cell word at square (x, y) (*cellp); 1 when its block is $FF (no block: nothing stored) */
static inline __attribute__((always_inline)) int cell_word(uint16_t x, uint16_t y, PhysWorld *w, uint16_t *cellp)
{
    uint16_t index = (uint16_t)((((y & 0xFF00) >> 4) | ((x & 0xFF00) >> 8)) << 1);
#ifndef BLOCK_CALL
#ifndef CELL_INDEX_LONG
    /* index <= $1FFE: a word index (byte_w); -DCELL_INDEX_LONG: the long index */
    uint8_t blk = w->blocks ? (index < w->blocks_len ? byte_w(w->blocks, index) : 0xFF) : w->block(index);
#else
    uint8_t blk = w->blocks ? (index < w->blocks_len ? w->blocks[index] : 0xFF) : w->block(index);
#endif
#else
    uint8_t blk = w->block(index);                     /* -DBLOCK_CALL: always through the host's function */
#endif
    uint16_t cell;
#ifdef PHYS_CHECK
    if (w->blocks && blk != w->block(index)) glue_unported = __LINE__;   /* a check: the inline block read */
#endif
    if (blk == 0xFF) return 1;
    {
        uint16_t o = (uint16_t)((blk << 9) + (((y & 0xF0) << 1) | ((x & 0xF0) >> 3)));
#ifndef CELL_CALL
        /* the cell read inline (PhysWorld.cells); -DCELL_CALL: always through the host's function */
        if (w->cells && !(*w->patches && (o >= 4096 || (byte_w(w->patch_bits, (uint16_t)(o >> 3)) & (1 << (o & 7)))))) {
            const unsigned char *q;
#ifndef CELL_INDEX_LONG
            /* o is even, so o + 1 does not wrap in 16 bits; o >> 3, o >> 4 and a block's (n << 4) | (o & 15) are under
             * $2000: word indexes (byte_w, (An,Dn.w)). -DCELL_INDEX_LONG: the long forms */
            if ((uint16_t)(o + 1) >= w->cells_len) cell = 0;
            else {
                q = w->cells_bix ? w->cells + (int16_t)((byte_w(w->cells_bix, (uint16_t)(o >> 4)) << 4) | (o & 15)) : w->cells + o;
                cell = (uint16_t)(q[0] | (q[1] << 8));
            }
#else
            if ((unsigned long)o + 1 >= w->cells_len) cell = 0;
            else {
                q = w->cells_bix ? w->cells + (((unsigned short)w->cells_bix[o >> 4] << 4) | (o & 15)) : w->cells + o;
                cell = (uint16_t)(q[0] | (q[1] << 8));
            }
#endif
#ifdef PHYS_CHECK
            if ((o & 1) || cell != w->cell(o)) glue_unported = __LINE__;   /* a check: an odd offset or a differing word */
#endif
        } else
#endif
            cell = w->cell(o);
    }
    *cellp = cell;
    return 0;
}

void physics_cells_changed(PhysWorld *w)
{
    int i;
    if (w->cell_cache) for (i = 0; i < PHYS_CELL_CACHE; i++) w->cell_cache->e[i].tag = 0;
}

#ifndef CELL_NO_CACHE
/* a square not in the cache: the full lookup, kept in entry e (tag, word) when the block is not $FF; e null (a host
 * with no cache): only the lookup. The word, or $10000 for block $FF. Out of line, so the common path (a cached
 * square) keeps the callers' register saves small. cell_word reads only bits 4-11 of x and 4-10 of y (x < $1000,
 * y < $800), which the tag holds (x >> 4 in bits 7-0, y >> 4 in 14-8): x and y are rebuilt from it, not passed */
static __attribute__((noinline)) uint32_t cell_fill(PhysWorld *w, uint16_t *e, uint16_t tag)
{
    uint16_t cell;
    if (cell_word((uint16_t)((tag & 0x00FF) << 4), (uint16_t)((tag & 0x7F00) >> 4), w, &cell)) return 0x10000;
    if (e) { e[0] = tag; e[1] = cell; }
    return cell;
}
#endif

PROBE_INLINE uint8_t cell_shape(uint16_t cell, Probe *p, PhysWorld *w, int probe);
PROBE_INLINE uint8_t cell_collide(Probe *p, PhysWorld *w, int probe)    /* $80:EA3C */
{
    uint16_t cell;
#ifndef CELL_NO_CACHE
    /* the square's word from the host's cache when it has one (PhysWorld.cell_cache); p->x < $1000 and p->y < $800
     * (stage_collide), so the key (y >> 4 in bits 14-8, x >> 4 in 7-0) fits 15 bits. -DCELL_NO_CACHE: every lookup
     * in full, inline */
    {
        uint16_t key = (uint16_t)(((p->y & 0x07F0) << 4) | (p->x >> 4)), tag = (uint16_t)(key | 0x8000);
        uint16_t *e = 0;
        if (w->cell_cache) {
            e = (uint16_t *)((char *)w->cell_cache->e + (int16_t)(((key ^ (key >> 6)) & (PHYS_CELL_CACHE - 1)) << 2));
            if (e[0] == tag) {
                cell = e[1];
#ifdef PHYS_CHECK
                {   /* a check: the cached word against a full lookup */
                    uint16_t c2;
                    if (cell_word(p->x, p->y, w, &c2) || c2 != cell) glue_unported = __LINE__;
                }
#endif
                goto found;
            }
        }
        {
            uint32_t r = cell_fill(w, e, tag);
            if (r & 0x10000) goto none;
            cell = (uint16_t)r;
        }
    }
found:
#else
    if (cell_word(p->x, p->y, w, &cell)) goto none;
#endif
    return cell_shape(cell, p, w, probe);
none:                                                  /* block $FF */
    w->blocker = (uint16_t)((p->y & 0xFF00) >> 4);    /* $202D doubles as scratch here */
    if (p->z != 0 && !(p->z & 0x8000)) return R_BLOCK;
    w->result = 0;
    return R_FREE;
}

/* the collision with the square's cell word */
PROBE_INLINE uint8_t cell_shape(uint16_t cell, Probe *p, PhysWorld *w, int probe)
{
    uint16_t h;
    w->result = cell;
    h = (uint16_t)((cell & 0xFFF0) >> 1);
    p->h1 = height_field(h);
    w->h1 = p->h1;
    p->h2 = height_field((uint16_t)(h >> 6));
    w->blocker = p->h2;
    switch (cell & 0x0F) {
    case 0: w->result = p->h1; return R_BLOCK;
    case 1: return against(p->h2, 0, p, w, probe);
    case 2: return against(p->h2, 1, p, w, probe);
    case 3: return against(p->h2, 2, p, w, probe);
    case 4: return against(p->h2, 3, p, w, probe);
    case 7: {                                          /* $80:ECD3: the other diagonal */
        uint16_t d = (uint16_t)((~p->y & 0x0F) - (p->x & 0x0F));
        if (!(d & 0x8000)) {
            w->push_x = w->push_y = (uint16_t)(d + 1);
            return against(p->h2, 5, p, w, probe);
        }
        return against(p->h1, 2, p, w, probe);
    }
    case 8: {
        uint16_t d = (uint16_t)((p->y & 0x0F) - (p->x & 0x0F));
        if (d == 0 || (p->y & 0x0F) < (p->x & 0x0F)) {
            w->push_x = (uint16_t)(d - 1);
            w->push_y = (uint16_t)-(uint16_t)(d - 1);
            return against(p->h2, 4, p, w, probe);
        }
        return against(p->h1, 3, p, w, probe);
    }
    case 5:                                            /* $80:EC03: the lower half of the cell */
        if ((p->y & 0x0F) < 8) {
            w->push_y = (uint16_t)(((p->y & 0x0F) ^ 7) + 1);
            return against(p->h2, 6, p, w, probe);
        }
        return against(p->h1, 0, p, w, probe);
    case 6:                                            /* $80:EC6B: the upper half */
        if ((p->y & 0x0F) >= 8) {
            w->push_y = (uint16_t)~((p->y & 0x0F) - 8);
            return against(p->h2, 7, p, w, probe);
        }
        return against(p->h1, 1, p, w, probe);
    case 9: {                                          /* $80:EDC0 */
        uint16_t d = (uint16_t)((p->y & 0x0F) - (p->x & 0x0F));
        if (!(d & 0x8000)) {
            w->push_x = (uint16_t)(d + 1);
            w->push_y = (uint16_t)-(uint16_t)(d + 1);
            return against(p->h2, 8, p, w, probe);
        }
        return against(p->h1, 2, p, w, probe);
    }
    case 10: {                                         /* $80:EE36 */
        uint16_t d = (uint16_t)((~p->y & 0x0F) - (p->x & 0x0F));
        if (d == 0 || (d & 0x8000)) {
            w->push_x = w->push_y = (uint16_t)(d - 1);
            return against(p->h2, 9, p, w, probe);
        }
        return against(p->h1, 3, p, w, probe);
    }
    case 11:                                           /* $80:EEAD: half slopes, x at twice the rate */
    case 12: {                                         /* $80:EF0B */
        uint16_t v = (uint16_t)(~p->y & 0x0F);
        uint16_t d;
        if ((cell & 0x0F) == 11) v |= 0x10;
        d = (uint16_t)(v - ((p->x & 0x0F) << 1));
        if (!(d & 0x8000)) {
            w->push_y = (uint16_t)(d + 2);
            w->push_x = (uint16_t)((d >> 1) + 1);
            return against(p->h2, 5, p, w, probe);
        }
        return against(p->h1, 2, p, w, probe);
    }
    case 13:                                           /* $80:EF22 */
    case 14: {                                         /* $80:EF84 */
        uint16_t v = (uint16_t)(p->y & 0x0F);
        uint16_t d;
        if ((cell & 0x0F) == 14) v |= 0x10;
        d = (uint16_t)(v - ((p->x & 0x0F) << 1));
        if (d == 0 || (d & 0x8000)) {
            uint16_t n = (uint16_t)-d;
            w->push_y = (uint16_t)(n + 2);
            w->push_x = (uint16_t)-(uint16_t)((n >> 1) + 1);
            return against(p->h2, 4, p, w, probe);
        }
        return against(p->h1, 3, p, w, probe);
    }
    default:                                           /* 15, $80:EF9B: open at the first height */
        w->result = p->h1;
        return R_FREE;
    }
}

PROBE_INLINE uint8_t stage_collide(Probe *p, PhysWorld *w, int probe)
{
    if (p->x & 0x8000) { w->push_x = (uint16_t)-p->x; w->push_y = 0; }
    else if (p->x >= 0x1000) { w->push_x = (uint16_t)(0x1000 - p->x); w->push_y = 0; }
    else if (p->y & 0x8000) { w->push_y = (uint16_t)-p->y; w->push_x = 0; }
    else if (p->y >= 0x0800) { w->push_y = (uint16_t)(0x0800 - p->y); w->push_x = 0; }
    else return cell_collide(p, w, probe);
    w->result = 0x3FFF;
    return R_PUSH;
}

/* ---- the step ($80:F058) ---- */

/* physics_blocker with its most common answer inline: with the masks kept, no Body that can block (blk 0) gives 0
 * without the call. -DBLOCKER_CALL (and the check builds, which compare every call with the scan): always the call */
static inline __attribute__((always_inline)) uint16_t step_blocker(const Body *o, const PhysWorld *w)
{
    if (!step_reads_body(w)) return 0;
    return physics_blocker(o, w);
}

uint8_t physics_step(Body *o, PhysWorld *w, uint16_t mode)
{
    uint32_t pos;
    uint8_t r;
    w->flags = mode;
    if (!(mode & 0x60) && step_blocker(o, w)) w->flags |= 0x20;
    w->old_x = o->x;
    w->old_y = o->y;
    pos = fx_get(&o->xfrac) + fx_get(&o->vxfrac); fx_put(&o->xfrac, pos);
    pos = fx_get(&o->yfrac) + fx_get(&o->vyfrac); fx_put(&o->yfrac, pos);
    if (!(w->flags & 0x20)) {
        uint16_t other = step_blocker(o, w);
        if (other) {
            if (o->x >= w->cam_x) {
                /* nothing extra */
            } else {
                int i;
                for (i = 0; i < w->body_count; i++)
                    if (w->bodies[i].base == other && (BODY_READ(w->bodies, &w->bodies[i]), w->bodies[i].x < w->cam_x)) {
                        if (w->blocked) w->blocked(w->ctx, other);
                        else phys_offscreen_block(other);
                    }
            }
            w->blocker = other;
            w->pushed = 3;
            o->x = w->old_x;
            o->y = w->old_y;
            return 3;
        }
    }
    if (w->flags & 0x8000) return 0;
    screen_clamp(o, w);
    if (o->x != w->old_x) w->flags |= (o->vx & 0x8000) ? 0x0004 : 0x0008;
    if (o->y != w->old_y) w->flags |= (o->vy & 0x8000) ? 0x0001 : 0x0002;
    w->iterations = 0;
    w->pushed = 0;
    for (;;) {
        Probe p;
        p.x = o->x; p.y = o->y; p.z = o->height;
        r = stage_collide(&p, w, 0);
        if (r == R_FREE || r == R_BLOCK) {
            if (w->pushed) { o->x = p.x; o->y = p.y; o->height = p.z; }
            return r == R_BLOCK ? R_BLOCK : w->pushed;
        }
        w->pushed = r;
        o->x = (uint16_t)(p.x + w->push_x);
        o->y = (uint16_t)(p.y + w->push_y);
        if (screen_clamp(o, w)) {
            o->x = w->old_x;
            o->y = w->old_y;
            return w->pushed;
        }
        if (++w->iterations >= 4) return w->pushed;
    }
}

static inline __attribute__((always_inline)) uint8_t probe_at(PhysWorld *w, uint16_t x, uint16_t y, uint16_t z)
{
    Probe p;
    p.x = x; p.y = y; p.z = z;
    w->flags = 0x000F;
#ifndef PROBE_DIR_READ
    return stage_collide(&p, w, 1);       /* the movement bits known: no resolver (against). -DPROBE_DIR_READ: read */
#else
    return stage_collide(&p, w, 0);
#endif
}

uint8_t physics_probe(PhysWorld *w, uint16_t x, uint16_t y, uint16_t z) { return probe_at(w, x, y, z); }
#ifndef PROBE_ARGS
uint8_t physics_probe_at(PhysWorld *w, const uint16_t *xyz) { return probe_at(w, xyz[0], xyz[2], xyz[4]); }
#endif
