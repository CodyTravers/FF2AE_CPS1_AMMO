/*
 * FF2 per-frame combat resolver, rewritten from $82:8017-$82:849B.
 * Box tests are the 8-bit overlap tests shared with physics. A player's
 * attack id with bit 7 is the held weapon's: its box comes from the
 * overlay's frame entry and the table at +AF, placed at the overlay.
 */
#include "combat.h"
#include "../ai/engine.h"
#ifndef PLAYER_FIGHTERS
#include "../player/player.h"
#endif

/* a player's fields (CombatPlayer, combat.h): its object's, or with -DPLAYER_FIGHTERS its fighter's. P_SERIAL_AT is
 * the serial of player k's last hit on it (+88 / +8A; player 3's: World.p3_serial by the player's slot) */
#ifndef PLAYER_FIGHTERS
#define P_F0A(p) ((p)->invuln)
#define P_ANIM(p) ((p)->an.flags33)
#define P_SERIAL(p) ((p)->an.serial)
#define P_F97(p) ((p)->special)
#define P_OV_ENTRY(p) (((uint32_t)(p)->ov_entry_bank << 16) | (p)->ov_entry)
#define P_WTABLE(p) ((uint16_t)0xCA8B)                          /* +AF: $82:9FD6 */
#define P_SERIAL_AT(c, p, k) (*((k) < 2 ? &(p)->hit_serial[k] : &(c)->p3_serial[player_index((p)->base)]))
#else
#define P_F0A(p) ((p)->f0a)
#define P_ANIM(p) ((p)->anim_flags)
#define P_SERIAL(p) ((p)->serial)
#define P_F97(p) ((p)->f97)
#define P_OV_ENTRY(p) ((p)->ov_entry)
#define P_WTABLE(p) ((p)->weapon_table)
#define P_SERIAL_AT(c, p, k) ((p)->hit_serial[k])
#endif

static uint16_t abs16(uint16_t v) { return (v & 0x8000) ? (uint16_t)-v : v; }
static uint16_t sx8(uint8_t v) { return (v & 0x80) ? (uint16_t)(0xFF00 | v) : v; }
static int neg8(uint8_t v) { return (v & 0x80) != 0; }
static uint8_t tab(uint16_t t, int i) { return data8(0x830000u + (uint16_t)(t + i)); }
static uint8_t mirrored(uint8_t facing, uint16_t t) { return facing ? (uint8_t)(0 - tab(t, 0)) : tab(t, 0); }

/* overlap of a box (table entry t; its object's facing, x, y, height, +6A) with the box in c->ax.. */
static int overlap_depth(const Combat *c, uint16_t y, uint8_t half_depth)   /* $82:81E4 */
{
    uint16_t d = abs16((uint16_t)(y - c->ay));
    return d < 0x80 && neg8((uint8_t)((uint8_t)d - c->ahalf - half_depth));
}
static int overlap_x(Combat *c, uint8_t facing, uint16_t x, uint16_t t)     /* $82:8205 */
{
    uint16_t d;
    c->hit_x = (uint16_t)(sx8(mirrored(facing, t)) + x);
    d = abs16((uint16_t)(c->hit_x - c->ax));
    if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - c->aw - tab(t, 2)))) return 0;
    c->vw = tab(t, 2);
    return 1;
}
static int overlap_z(Combat *c, uint16_t height, uint16_t t)                /* $82:824E */
{
    uint16_t d;
    c->hit_z = (uint16_t)(sx8((uint8_t)(0 - tab(t, 1))) + height);
    d = abs16((uint16_t)(c->hit_z - c->az));
    if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - c->ah - tab(t, 3)))) return 0;
    c->vh = tab(t, 3);
    return 1;
}

/* $82:82E2: centre of the overlap of [a-aw, a+aw] and [b-bw, b+bw] */
static uint16_t overlap_centre(uint16_t a, uint16_t aw, uint16_t b, uint16_t bw)
{
    uint16_t hi = (uint16_t)(a + aw), lo = (uint16_t)(a - aw), t;
    t = (uint16_t)(b + bw);
    if (t < hi) hi = t;
    t = (uint16_t)(b - bw);
    if (t >= lo) lo = t;
    return (uint16_t)((uint16_t)((uint16_t)(hi - lo) >> 1) + 1 + lo);
}
static void hit_point(Combat *c)                                 /* $82:828D */
{
    c->hit_x = overlap_centre(c->hit_x, c->vw, c->ax, c->aw);
    c->hit_z = overlap_centre(c->hit_z, c->vh, c->az, c->ah);
}

/* an attack id's entry: (ASL; ADC id) in 8 bits, the ASL's carry (bit 7) added, times 2, + the table */
static uint16_t box_entry(uint8_t id, uint16_t table)
{
    return (uint16_t)((uint8_t)(id * 3 + (id >> 7)) * 2 + table);
}
static uint16_t attack_entry(const Fighter *f)
{
    return box_entry(f->attack, f->attack_table);
}

/* $82:808F: set up player `p`'s attack box; 0 if it has no live attack */
static inline __attribute__((always_inline)) int attack_box(Combat *c, CombatPlayer *p)
{
    uint16_t t;
    c->attacker = p->base;
    if (!(p->flags & 0x80) || !(P_ANIM(p) & 0x04) || p->attack == 0) return 0;
    if (p->attack & 0x80) {                                      /* $82:80AE: the held weapon's box */
        uint8_t id;
        if ((p->weapon & 0x80) || !(P_ANIM(p) & 0x02)) return 0;
        id = data8(P_OV_ENTRY(p) + 2);                           /* [+3F],Y with Y = 2 */
        if (!id) return 0;
        t = box_entry(id, P_WTABLE(p));
        c->ax = (uint16_t)(sx8(mirrored(p->facing, t)) + p->ox);
        c->az = (uint16_t)(sx8((uint8_t)(0 - tab(t, 1))) + p->oz);
    } else {
        t = box_entry(p->attack, p->attack_table);
        c->ax = (uint16_t)(sx8(mirrored(p->facing, t)) + p->x);
        c->az = (uint16_t)(sx8((uint8_t)(0 - tab(t, 1))) + p->height);
    }
    c->attacker_x = p->x;
    c->ay = p->y;
    c->damage_lo = tab(t, 4);
    c->damage_hi = tab(t, 5);
    c->aw = tab(t, 2);
    c->ah = tab(t, 3);
    c->ahalf = p->half_depth;
    c->who = (uint8_t)(p->index << 1);
    c->aserial = P_SERIAL(p);
    c->direction = (uint8_t)(p->facing ^ 1);
    c->param = P_F97(p);
    return 1;
}

/* enemy n's fighter, current (a fighter's base never changes) */
static Fighter *enemy_at(Combat *c, int n)
{
    if (c->stale & (1u << n)) c->fresh(c, n);
    return c->enemy[n];
}

/* the fighter with slot `base` (an attacker: enemies_vs_player's, try_victim's with -DPLAYER_FIGHTERS). The players'
 * objects are no fighters: an attacker registered (eng_hit_check, an enemy's own slot $1170 + $B7 n) is never a
 * player's slot ($1000, $10B8, $0F48), so only the enemies are searched */
static Fighter *find(Combat *c, uint16_t base)
{
    int i;
#ifdef PLAYER_FIGHTERS
    for (i = 0; i < (c->player_count == 3 ? 3 : 2); i++) if (c->player[i]->base == base) return c->player[i];
#endif
#ifndef FIND_SCAN
    /* enemy n is slot $1170 + $B7 n (the fighters' bases are their slots', all different): try that n first,
     * floor(d * 359 / 65536) = d / $B7 for every multiple d of $B7 under 65536 (world_enemy); else the scan */
    if (base >= 0x1170) {
        uint16_t k = (uint16_t)(((uint32_t)(uint16_t)(base - 0x1170) * 359u) >> 16);
        if (k < 14 && c->enemy[k]->base == base) return enemy_at(c, k);
    }
#endif
    for (i = 0; i < 14; i++) if (c->enemy[i]->base == base) return enemy_at(c, i);
    return 0;
}

/* try_victim's tests: 1 when the current player attack overlaps `v` (sets hit_x / hit_z and vw / vh as they go) */
static inline __attribute__((always_inline)) int victim_tests(Combat *c, const Fighter *v)
{
    uint16_t t;
    if (v->hit_serial[c->who >> 1] == c->aserial) return 0;
    if (v->mode < 2 || !(v->anim_flags & 1) || v->box == 0) return 0;
    t = (uint16_t)(v->box * 4 + v->box_table);
    return overlap_depth(c, v->y, v->half_depth) && overlap_x(c, v->facing, v->x, t) && overlap_z(c, v->height, t);
}
#ifdef SCAN_CHECK
int combat_victim_tests(Combat *c, const Fighter *v) { return victim_tests(c, v); }
#endif

/* try_victim after its tests passed (hit_x / hit_z, vw / vh set) */
static inline __attribute__((always_inline)) int victim_landed(Combat *c, Fighter *v, CombatPlayer *a)
{
#ifdef PLAYER_FIGHTERS
    (void)a;
#endif
    hit_point(c);
    v->hit_serial[c->who >> 1] = c->aserial;
    if (c->param) c->direction = c->attacker_x >= v->x ? 0 : 1;
    v->hit_by = c->attacker;
    combat_victim_hit(c, v);
#ifdef PLAYER_FIGHTERS
    a = find(c, c->attacker);
#endif
    if (!c->no_sound && !c->no_effects) {
        combat_spark(c, c->attacker, v->base);
        combat_player_sound(c, a);
    }
    combat_player_landed(c, a);
    return 1;
}

/* $82:81A6 / $82:8322: does the current player attack (player `a`'s, whose slot c->attacker holds) hit enemy `v`? */
static int try_victim(Combat *c, Fighter *v, CombatPlayer *a)
{
    if (!victim_tests(c, v)) return 0;
    return victim_landed(c, v, a);
}
#ifndef PLAYER_FIGHTERS
/* try_victim on player `v` (another player's attack: friendly fire), its fields on its object */
static int try_player(Combat *c, CombatPlayer *v, CombatPlayer *a)
{
    uint16_t t;
    if (P_SERIAL_AT(c, v, c->who >> 1) == c->aserial) return 0;
    if (v->mode < 2 || !(P_ANIM(v) & 1) || v->box == 0) return 0;
    t = (uint16_t)(v->box * 4 + v->box_table);
    if (!overlap_depth(c, v->y, v->half_depth) || !overlap_x(c, v->facing, v->x, t) || !overlap_z(c, v->height, t)) return 0;
    hit_point(c);
    P_SERIAL_AT(c, v, c->who >> 1) = c->aserial;
    if (c->param) c->direction = c->attacker_x >= v->x ? 0 : 1;
    v->hit_by = c->attacker;
    combat_player_hit(c, v);
    if (!c->no_sound && !c->no_effects) {
        combat_spark(c, c->attacker, v->base);
        combat_player_sound(c, a);
    }
    combat_player_landed(c, a);
    return 1;
}
#else
#define try_player try_victim
#endif

static int scan_enemies(Combat *c, CombatPlayer *a)              /* $82:806B */
{
    int i;
#ifndef SCAN_FIGHTERS
    /* the host finds the first enemy that passes the tests on the objects (c->scan_first): only that one is copied and
     * tried (its fighter, copied now, passes them: a hit). -DSCAN_FIGHTERS: each enemy copied and tried below */
    if (c->scan_first) {
#ifndef SCAN_PEEK
        uint16_t m = (uint16_t)(~c->unhittable & 0x3FFF);
#else
        uint16_t m = 0x3FFF;
#endif
        while ((i = c->scan_first(c, m)) >= 0) {
            Fighter *e = enemy_at(c, i);
#ifndef SCAN_RETEST
            /* scan_first made try_victim's tests on the object (the copy equals it) and left their hit_x / hit_z,
             * vw / vh: the hit without them again. -DSCAN_RETEST: try_victim; -DSCAN_CHECK: both, compared */
            if ((e->flags & 0x80) && e->f0a == 0) {
#ifdef SCAN_CHECK
                extern int glue_unported;
                const uint16_t hx = c->hit_x, hz = c->hit_z;
                const uint8_t vw = c->vw, vh = c->vh;
                if (!victim_tests(c, e) || c->hit_x != hx || c->hit_z != hz || c->vw != vw || c->vh != vh)
                    glue_unported = __LINE__;
#endif
                return victim_landed(c, e, a);
            }
#else
            if ((e->flags & 0x80) && e->f0a == 0 && try_victim(c, e, a)) return 1;
#endif
            m &= (uint16_t)~((2u << i) - 1);                        /* (not reached: the copy passes) */
        }
        return 0;
    }
#endif
#ifndef SCAN_PEEK
    /* only the enemies the host has not marked as failing the first tests (unhittable) */
    uint16_t m = (uint16_t)(~c->unhittable & 0x3FFF);
    for (i = 0; m; i++, m >>= 1) {
        Fighter *e;
        if (!(m & 1)) continue;
        if ((c->stale & (1u << i)) && c->peek && !c->peek(c, i)) continue;
        e = enemy_at(c, i);
        if ((e->flags & 0x80) && e->f0a == 0 && try_victim(c, e, a)) return 1;
    }
#else
    for (i = 0; i < 14; i++) {
        Fighter *e;
        if ((c->stale & (1u << i)) && c->peek && !c->peek(c, i)) continue;
        e = enemy_at(c, i);
        if ((e->flags & 0x80) && e->f0a == 0 && try_victim(c, e, a)) return 1;
    }
#endif
    return 0;
}

/* $82:836E: enemy attacks against player `p` */
static __attribute__((noinline)) void evp_tests(Combat *c, CombatPlayer *p);
/* with no attacker registered the tests set only box scratch, which nothing reads before attack_box (or the next
 * call) sets it again, so a host that copies fighters lazily (c->fresh) skips them and the call's register saves;
 * -DEVP_ALWAYS: the tests every time */
static inline __attribute__((always_inline)) void enemies_vs_player(Combat *c, CombatPlayer *p)
{
#ifndef EVP_ALWAYS
    if (!c->attacker_count && c->fresh) { c->attacker = p->base; return; }
#endif
    evp_tests(c, p);
}
/* player p's box for the tests below (the depth, x and z centre, the half sizes) */
static inline __attribute__((always_inline)) void evp_player_box(Combat *c, const CombatPlayer *p)
{
    uint16_t t = (uint16_t)(p->box * 4 + p->box_table);
    c->ay = p->y;
    c->ax = (uint16_t)(sx8(mirrored(p->facing, t)) + p->x);
    c->az = (uint16_t)(sx8((uint8_t)(0 - tab(t, 1))) + p->height);
    c->aw = tab(t, 2);
    c->ah = tab(t, 3);
    c->ahalf = p->half_depth;
}
/* the player's box made only when an attacker passes its first tests (most do not: no live attack, or this player
 * already hit by it); for a miss nothing reads the box before attack_box or the next call sets it again.
 * -DEVP_BOX_FIRST: the box first */
#ifndef EVP_BOX_FIRST
#define EVP_BOX() do { if (!boxed) { evp_player_box(c, p); boxed = 1; } } while (0)
#else
#define EVP_BOX() ((void)0)
#endif
static __attribute__((noinline)) void evp_tests(Combat *c, CombatPlayer *p)
{
    int i;
#ifndef EVP_BOX_FIRST
    int boxed = 0;
#endif
    c->attacker = p->base;
    if (!(p->flags & 0x80) || P_F0A(p) != 0 || p->mode < 2 || !(P_ANIM(p) & 1) || p->box == 0) return;
#ifdef EVP_BOX_FIRST
    evp_player_box(c, p);
#endif
    c->who = (uint8_t)(1 << p->index);                /* FF2: index + 1 (1, 2); player 3: 4 */
    for (i = 0; i < c->attacker_count; i++) {
        Fighter *a;
        uint16_t at;
#ifndef EVP_FIGHTER
        /* the attacker's box made once from its object (equal to its fighter's: a fighter, copied or not, holds its
         * object's values until a handler, and the host's refresh after one clears att_valid); its fighter is
         * copied only for a hit. marker_flag, damage_lo / hi, hit_x / hit_z and vw / vh as the tests below leave
         * them for a hit; for a miss nothing reads them before they are set again. -DEVP_FIGHTER: the tests below */
        if (c->att_box && i < ATT_BOXES) {
            AttBox *b = &c->att_boxes[i];
            uint16_t d;
            if (!(c->att_valid & (1u << i))) {
                c->att_valid |= (uint16_t)(1u << i);
                c->att_box(c, c->attackers[i], b);
                if (b->state == 1) {
                    at = box_entry(b->attack, b->table);
                    b->x = (uint16_t)(sx8(b->facing ? (uint8_t)(0 - tab(at, 0)) : tab(at, 0)) + b->x);
                    b->z = (uint16_t)(sx8((uint8_t)(0 - tab(at, 1))) + b->z);
                    b->w = tab(at, 2);
                    b->h = tab(at, 3);
                    b->dmg_lo = tab(at, 4);
                    b->dmg_hi = tab(at, 5);
                }
            }
            if (b->state != 2) {
                if (b->state == 0 || (c->who & b->hit_once)) continue;
                EVP_BOX();
                d = abs16((uint16_t)(b->y - c->ay));
                if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - c->ahalf - b->half))) continue;
                d = abs16((uint16_t)(b->x - c->ax));
                if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - c->aw - b->w))) continue;
                d = abs16((uint16_t)(b->z - c->az));
                if (d >= 0x80 || !neg8((uint8_t)((uint8_t)d - c->ah - b->h))) continue;
                a = find(c, c->attackers[i]);
                c->marker_flag = b->marker;
                c->damage_lo = b->dmg_lo;
                c->damage_hi = b->dmg_hi;
                c->hit_x = b->x; c->vw = b->w;
                c->hit_z = b->z; c->vh = b->h;
                goto hit;
            }
        }
#endif
#ifndef EVP_COPY
        /* a stale enemy fighter the first tests below would skip stays stale (no copy; -DEVP_COPY: copied) */
        uint16_t base = c->attackers[i];
        if (c->peek_attacker && base >= 0x1170) {
            uint16_t k = (uint16_t)(((uint32_t)(uint16_t)(base - 0x1170) * 359u) >> 16);
            if (k < 14 && c->enemy[k]->base == base && (c->stale & (1u << k)) && c->peek_attacker(c, k)) continue;
        }
#endif
        a = find(c, c->attackers[i]);
        if (!a) continue;
        c->marker_flag = a->marker == 0xF871 ? 4 : 0;
        if ((c->who & a->hit_once) || !(a->anim_flags & 0x04) || a->attack == 0) continue;
        at = attack_entry(a);
        c->damage_lo = tab(at, 4);
        c->damage_hi = tab(at, 5);
        EVP_BOX();
        if (!overlap_depth(c, a->y, a->half_depth) || !overlap_x(c, a->facing, a->x, at) || !overlap_z(c, a->height, at)) continue;
#ifndef EVP_FIGHTER
    hit:
#endif
        hit_point(c);
        a->hit_once |= c->who;
        combat_attacker_landed(c, a);
        c->direction = (uint8_t)(a->facing ^ 1);
        p->hit_by = a->base;
        combat_player_hit(c, p);
        if (!c->no_effects) combat_spark(c, p->base, a->base);
        return;
    }
}
#undef EVP_BOX

/* three players: a player's attack that hit no enemy is tested on the
 * other players in turn, the first hit ending it (FF2: one hit per player a
 * frame); player 3 resolves after players 1 and 2 */
static __attribute__((noinline)) void resolve3(Combat *c)
{
    int i, k;
    for (i = 0; i < 3; i++) {
        CombatPlayer *p = c->player[i];
        if (!attack_box(c, p)) continue;
        if (scan_enemies(c, p)) continue;
        if (c->no_friendly_fire) continue;
        for (k = 0; k < 3; k++) {
            CombatPlayer *other = c->player[k];
            if (k == i || !(other->flags & 0x80) || P_F0A(other) != 0) continue;
            if (try_player(c, other, p)) break;
        }
    }
    for (i = 0; i < 3; i++) enemies_vs_player(c, c->player[i]);
}

void combat_resolve(Combat *c)
{
    int i;
    c->marker_flag = 2;
    if (c->player_count == 3) { resolve3(c); return; }
    for (i = 0; i < 2; i++) {
        CombatPlayer *p = c->player[i], *other = c->player[i ^ 1];
        if (!attack_box(c, p)) continue;
        if (scan_enemies(c, p)) continue;
        if (c->no_friendly_fire) continue;
        if ((other->flags & 0x80) && P_F0A(other) == 0) try_player(c, other, p);
    }
    enemies_vs_player(c, c->player[0]);
    enemies_vs_player(c, c->player[1]);
}
