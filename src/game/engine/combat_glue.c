/*
 * The combat resolver (combat.c, $82:8017) on the game objects: each frame its
 * Fighter views are built from the players and enemies, and its callbacks go to
 * the objects' own handlers (type descriptor +06 was hit, +08 attack landed),
 * the HUD health bar ($82:CDF3) and the hit score ($82:8671).
 */
#include "combat.h"
#include "../ai/charger.h"
#include "glue.h"
#include "react.h"
#include "../ai/engine.h"
#include "../player/player.h"

static World *cw;
#ifdef PLAYER_FIGHTERS
static Fighter fp[3];                  /* the players' fighters (by default the resolver reads the player objects) */
#elif defined(COMBAT_LOOPS)
#error "-DCOMBAT_LOOPS needs -DPLAYER_FIGHTERS"
#endif
static Fighter fe[14];
static int np;                         /* player fighters in use: 2, or 3 with player 3 */
static Combat c;
uint16_t eng_attackers[32];
uint8_t eng_n_attackers;

/* $82:8006: an enemy with an attack frame out registers itself */
#if !defined(__m68k__) || defined(HIT_CHECK_CALL)
void eng_hit_check(Enemy *e)
{
    if (eng_n_attackers < 32) eng_attackers[eng_n_attackers++] = e->base;
}
#endif

void combat_frame_start(void) { eng_n_attackers = 0; }     /* $82:8000 */

typedef uint16_t __attribute__((may_alias)) glue_u16;
#if !defined(FROM_ENEMY_FIELDS) && !defined(COMBAT_LOOPS) && !defined(BASES_EACH_FRAME)
#define FROM_ENEMY_RUNS
/* from_enemy by runs as from_player: type / f04 one word, box_table / attack_table and hit_serial[0] / [1] one long
 * each; the base is set with the world's (bases_world), f97 stays 0 (no other write to an enemy fighter's).
 * -DFROM_ENEMY_FIELDS: field by field */
typedef char from_enemy_runs_ok[offsetof(Enemy, f04) - offsetof(Enemy, type) == 1 && offsetof(Enemy, type) % 2 == 0 &&
                                offsetof(Enemy, attack_table) - offsetof(Enemy, box_table) == 2 && offsetof(Enemy, box_table) % 2 == 0 &&
                                offsetof(Enemy, hit_serial) % 2 == 0 ? 1 : -1];
#endif
static void from_enemy(Fighter *f, const Enemy *e)
{
#ifdef FROM_ENEMY_RUNS
    *(glue_u16 *)&f->type = *(const glue_u16 *)&e->type;
    f->flags = e->flags; f->f0a = e->f0a;
    f->facing = e->facing; f->x = e->x; f->y = e->y; f->height = e->height;
    f->anim_flags = e->an.flags33; f->box = e->box; f->attack = e->f54; f->mode = e->mode;
    *(glue_u32 *)&f->box_table = *(const glue_u32 *)&e->box_table; f->half_depth = e->half_depth;
    f->hit_by = e->hit_by; f->marker = (uint16_t)e->dmg_table; f->serial = e->an.serial;
    *(glue_u32 *)f->hit_serial = *(const glue_u32 *)e->hit_serial;
    f->hit_once = e->an.f8c;
#else
    f->base = e->base; f->flags = e->flags; f->type = e->type; f->index = e->f04; f->f0a = e->f0a;
    f->facing = e->facing; f->x = e->x; f->y = e->y; f->height = e->height;
    f->anim_flags = e->an.flags33; f->box = e->box; f->attack = e->f54; f->mode = e->mode;
    f->box_table = e->box_table; f->attack_table = e->attack_table; f->half_depth = e->half_depth;
    f->hit_by = e->hit_by; f->marker = (uint16_t)e->dmg_table; f->serial = e->an.serial;
    f->hit_serial[0] = e->hit_serial[0]; f->hit_serial[1] = e->hit_serial[1];
    f->hit_once = e->an.f8c; f->f97 = 0;
#endif
}

#if !defined(FROM_PLAYER_FIELDS) && !defined(COMBAT_LOOPS) && !defined(BASES_EACH_FRAME)
#define FROM_PLAYER_RUNS
#endif
#ifdef FROM_PLAYER_RUNS
/* from_player by runs: chr / index one word, box_table / attack_table and hit_serial[0] / [1] one long each (even
 * offsets in both structures), the overlay's entry as its bank byte and word into the long's low three bytes (its
 * top byte stays 0: nothing else writes a player fighter's ov_entry); the base (the world's slot) and weapon_table
 * (a constant) are set once with the fighters' places. -DFROM_PLAYER_FIELDS: field by field. */
typedef char from_player_runs_ok[offsetof(PlayerObj, index) - offsetof(PlayerObj, chr) == 1 && offsetof(PlayerObj, chr) % 2 == 0 &&
                                 offsetof(Fighter, index) - offsetof(Fighter, type) == 1 && offsetof(Fighter, type) % 2 == 0 &&
                                 offsetof(PlayerObj, attack_table) - offsetof(PlayerObj, box_table) == 2 && offsetof(PlayerObj, box_table) % 2 == 0 &&
                                 offsetof(Fighter, attack_table) - offsetof(Fighter, box_table) == 2 && offsetof(Fighter, box_table) % 2 == 0 &&
                                 offsetof(PlayerObj, hit_serial) % 2 == 0 && offsetof(Fighter, hit_serial) % 2 == 0 &&
                                 offsetof(Fighter, ov_entry) % 2 == 0 ? 1 : -1];
#endif
static inline __attribute__((always_inline)) void from_player(Fighter *f, const PlayerObj *p)
{
#ifdef FROM_PLAYER_RUNS
    *(glue_u16 *)&f->type = *(const glue_u16 *)&p->chr;
    f->flags = p->flags; f->f0a = p->invuln;
    f->facing = p->facing; f->x = p->x; f->y = p->y; f->height = p->height;
    f->anim_flags = p->an.flags33; f->box = p->box; f->attack = p->attack; f->mode = p->mode;
    *(glue_u32 *)&f->box_table = *(const glue_u32 *)&p->box_table; f->half_depth = p->half_depth;
    f->hit_by = p->hit_by; f->marker = (uint16_t)p->dmg_table; f->serial = p->an.serial;
    *(glue_u32 *)f->hit_serial = *(const glue_u32 *)p->hit_serial;
    f->hit_once = p->an.f8c; f->f97 = p->special;
    f->weapon = p->weapon;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    ((uint8_t *)&f->ov_entry)[1] = p->ov_entry_bank; ((glue_u16 *)&f->ov_entry)[1] = p->ov_entry;
#else
    f->ov_entry = ((uint32_t)p->ov_entry_bank << 16) | p->ov_entry;
#endif
    f->ox = p->ox; f->oz = p->oz;
#else
    f->base = p->base; f->flags = p->flags; f->type = p->chr; f->index = p->index; f->f0a = p->invuln;
    f->facing = p->facing; f->x = p->x; f->y = p->y; f->height = p->height;
    f->anim_flags = p->an.flags33; f->box = p->box; f->attack = p->attack; f->mode = p->mode;
    f->box_table = p->box_table; f->attack_table = p->attack_table; f->half_depth = p->half_depth;
    f->hit_by = p->hit_by; f->marker = (uint16_t)p->dmg_table; f->serial = p->an.serial;
    f->hit_serial[0] = p->hit_serial[0]; f->hit_serial[1] = p->hit_serial[1];
    f->hit_once = p->an.f8c; f->f97 = p->special;
    f->weapon = p->weapon; f->ov_entry = ((uint32_t)p->ov_entry_bank << 16) | p->ov_entry;
    f->ox = p->ox; f->oz = p->oz; f->weapon_table = 0xCA8B;         /* +AF: $82:9FD6 */
#endif
}

/* The resolver reads an enemy's fighter only when it is active (+00 bit 7)
 * or registered as an attacker this frame, so the others get their base and
 * flags only; their objects get nothing written back (the full copy would
 * write back what it just read). fe_full[i]: fe[i] was copied in full. */
static uint8_t fe_full[14];
#if !defined(COMBAT_LOOPS) && !defined(BASES_EACH_FRAME)
static const World *bases_world;       /* the world fe[].base was set from */
#endif
#ifndef COMBAT_LOOPS
static uint16_t full_mask;             /* bit i: fe_full[i] (the write-back runs over ~stale & full_mask) */
#endif

static int registered(uint16_t base)
{
    int k;
    for (k = 0; k < eng_n_attackers; k++) if (eng_attackers[k] == base) return 1;
    return 0;
}

static inline void refresh_enemy(int i)
{
    const Enemy *e = cw->enemies[i];
    fe_full[i] = (uint8_t)((e->flags & 0x80) || registered(e->base));
#ifndef COMBAT_LOOPS
    if (fe_full[i]) full_mask |= (uint16_t)(1u << i);
    else full_mask &= (uint16_t)~(1u << i);
#endif
    if (fe_full[i]) { from_enemy(&fe[i], e); if (np == 3) fe[i].hit_serial[2] = cw->p3_serial[2 + i]; }
    else { fe[i].base = e->base; fe[i].flags = e->flags; }
}

/* The fighters from the objects, at the frame's start and after each hit
 * handler (the players have none: the resolver reads and writes their objects,
 * so what a handler changed in a player is what it reads next, whichever path
 * changed it; -DPLAYER_FIGHTERS: the players' copied here too), each enemy's
 * when the resolver next reads it
 * (enemy_at in combat.c: what it reads is then what a full copy here would
 * have given, as until then the objects change only in fields no fighter
 * copies). A fighter's base never changes, so find() can match it meanwhile.
 * A fighter not read again is not written back either: a copy and its
 * write-back leave the object as it is. */
static inline __attribute__((always_inline)) void refresh(void)   /* inline: its callers as before */
{
#ifndef PLAYER_FIGHTERS
    /* the players: the resolver reads their objects, as they are now (combat.h's CombatPlayer) */
    c.player[0] = cw->players[0]; c.player[1] = cw->players[1];
    if (np == 3) c.player[2] = cw->players[2];
#else
#ifdef COMBAT_LOOPS
    int i;
#endif
#ifdef FROM_PLAYER_RUNS
    Fighter *f = fp;
#ifdef __m68k__
    __asm__("" : "+a"(f));                             /* the fighters through an address register, not absolute */
#endif
    from_player(&f[0], cw->players[0]);
    from_player(&f[1], cw->players[1]);
    if (np == 3) {
        from_player(&f[2], cw->players[2]);
        f[2].base = cw->players[2]->base;              /* player 3's slot can join within a world */
        f[0].hit_serial[2] = cw->p3_serial[0]; f[1].hit_serial[2] = cw->p3_serial[1];
    }
#else
    from_player(&fp[0], cw->players[0]);
    from_player(&fp[1], cw->players[1]);
    if (np == 3) {
        from_player(&fp[2], cw->players[2]);
        fp[0].hit_serial[2] = cw->p3_serial[0]; fp[1].hit_serial[2] = cw->p3_serial[1];
    }
#endif
#ifdef COMBAT_LOOPS
    for (i = 0; i < 14; i++) fe[i].base = cw->enemies[i]->base;
#endif
#endif
    c.stale = 0x3FFF;
    c.att_valid = 0;
#ifndef BOXED_ALL
    c.unhittable = (uint16_t)(~eng_boxed & 0x3FFF);    /* (after a handler; combat_work sets the frame's start's) */
#else
    c.unhittable = 0;
#endif
}
static void fresh_enemy(Combat *cc, int i)
{
    cc->stale = (uint16_t)(cc->stale & ~(1u << i));
    refresh_enemy(i);
}

/* try_victim's first tests on enemy i's object (equal to a copy of it made now) */
static int peek_enemy(Combat *cc, int i)
{
    const Enemy *e = cw->enemies[i];
    uint16_t d, serial;
    int k = cc->who >> 1;
    if (!(e->flags & 0x80) || e->f0a) return 0;
    serial = k < 2 ? e->hit_serial[k] : cw->p3_serial[2 + i];
    if (serial == cc->aserial || e->mode < 2 || !(e->an.flags33 & 1) || e->box == 0) return 0;
    d = (uint16_t)(e->y - cc->ay);
    if (d & 0x8000) d = (uint16_t)-d;
    return d < 0x80 && ((uint8_t)((uint8_t)d - cc->ahalf - e->half_depth) & 0x80);
}

#ifndef SCAN_FIGHTERS
/* scan_enemies' tests on the objects of the enemies in m, in order (an object equals the fighter a copy of it made now
 * would give: c->scan_first in combat.h); the attack box in locals, no copy, no call per enemy. -DSCAN_CHECK: each
 * answer compared with the fighters' (combat.c's victim_tests on a copy of each enemy in m) */
#ifdef SCAN_CHECK
int combat_victim_tests(Combat *c, const Fighter *v);
static int scan_first_check(Combat *cc, uint16_t m, int got)
{
    int i, want = -1;
    m |= (uint16_t)(cc->unhittable & 0x3FFF);                  /* the enemies the masks left out must fail too */
    for (i = 0; m; i++, m >>= 1) {
        Fighter f;
        const Enemy *e = cw->enemies[i];
        if (!(m & 1)) continue;
        f = fe[i];
        from_enemy(&f, e);
        if (np == 3) f.hit_serial[2] = cw->p3_serial[2 + i];
        if ((f.flags & 0x80) && f.f0a == 0 && combat_victim_tests(cc, &f)) { want = i; break; }
    }
    if (want != got) glue_unported = __LINE__;
    return got;
}
#endif
static int scan_first(Combat *cc, uint16_t m)
{
    const uint16_t ax = cc->ax, ay = cc->ay, az = cc->az, aserial = cc->aserial;
    const uint8_t aw = cc->aw, ah = cc->ah, ahalf = cc->ahalf;
    const int k = cc->who >> 1;
    Enemy *const *ep = cw->enemies;
    int i;
#ifdef SCAN_CHECK
    const uint16_t m0 = m;
#endif
    for (i = 0; m; i++, m >>= 1) {
        const Enemy *e;
        uint16_t d, h, t, hx;
        uint8_t x0;
        if (!(m & 1)) continue;
        e = ep[i];
        if (!(e->flags & 0x80) || e->f0a) continue;
        if ((k < 2 ? e->hit_serial[k] : cw->p3_serial[2 + i]) == aserial) continue;
        if (e->mode < 2 || !(e->an.flags33 & 1) || !e->box) continue;
        d = (uint16_t)(e->y - ay);                                  /* overlap_depth */
        if (d & 0x8000) d = (uint16_t)-d;
        if (d >= 0x80 || !((uint8_t)((uint8_t)d - ahalf - e->half_depth) & 0x80)) continue;
        t = (uint16_t)(e->box * 4 + e->box_table);                 /* the box entry (bank $83; the offset wraps) */
        x0 = data8(0x830000u + t);                                  /* overlap_x */
        if (e->facing) x0 = (uint8_t)-x0;
        h = (uint16_t)((uint16_t)(int16_t)(int8_t)x0 + e->x);
        d = (uint16_t)(h - ax);
        if (d & 0x8000) d = (uint16_t)-d;
        if (d >= 0x80 || !((uint8_t)((uint8_t)d - aw - data8(0x830000u + (uint16_t)(t + 2))) & 0x80)) continue;
        hx = h;
        h = (uint16_t)((uint16_t)(int16_t)(int8_t)(uint8_t)-data8(0x830000u + (uint16_t)(t + 1)) + e->height);   /* overlap_z */
        d = (uint16_t)(h - az);
        if (d & 0x8000) d = (uint16_t)-d;
        if (d >= 0x80 || !((uint8_t)((uint8_t)d - ah - data8(0x830000u + (uint16_t)(t + 3))) & 0x80)) continue;
        /* the tests' results, as overlap_x / overlap_z leave them for the hit (scan_enemies) */
        cc->hit_x = hx; cc->vw = data8(0x830000u + (uint16_t)(t + 2));
        cc->hit_z = h; cc->vh = data8(0x830000u + (uint16_t)(t + 3));
#ifdef SCAN_CHECK
        return scan_first_check(cc, m0, i);
#endif
        return i;
    }
#ifdef SCAN_CHECK
    return scan_first_check(cc, m0, -1);
#endif
    return -1;
}
#endif

/* enemies_vs_player's first tests on enemy i's object (equal to a copy of it made now) */
static int peek_attacker(Combat *cc, int i)
{
    const Enemy *e = cw->enemies[i];
    cc->marker_flag = (uint16_t)e->dmg_table == 0xF871 ? 4 : 0;
    return (cc->who & e->an.f8c) || !(e->an.flags33 & 0x04) || e->f54 == 0;
}

#ifndef EVP_FIGHTER
/* enemies_vs_player's attacker from its object: an enemy slot's (find(): the players' bases are under $1170) */
static AttBox att_boxes[ATT_BOXES];
static void att_box(Combat *cc, uint16_t base, AttBox *b)
{
    const Enemy *e;
    uint16_t k;
    b->state = 2;
    k = (uint16_t)eng_slot(base);
    if (k >= 14 || cc->enemy[k]->base != base) return;
    e = cw->enemies[k];
    if (!(e->an.flags33 & 0x04) || e->f54 == 0) { b->state = 0; return; }
    b->state = 1;
    b->hit_once = e->an.f8c;
    b->marker = (uint16_t)e->dmg_table == 0xF871 ? 4 : 0;
    b->facing = e->facing; b->attack = e->f54; b->table = e->attack_table; b->half = e->half_depth;
    b->x = e->x; b->y = e->y; b->z = e->height;
}
#endif

/* the resolver's own writes go back before a handler runs; every Fighter is
 * fp[i] (players[i]) or fe[i] (enemies[i]), as refresh() built them */
static void write_fighter(const Fighter *f, uint16_t *hit_serial, uint16_t *hit_by, uint8_t *f8c, uint16_t *p3)
{
    hit_serial[0] = f->hit_serial[0]; hit_serial[1] = f->hit_serial[1];
    *hit_by = f->hit_by; *f8c = f->hit_once;
    if (p3) *p3 = f->hit_serial[2];
}
#ifdef PLAYER_FIGHTERS
static void write_player(int i)
{
    PlayerObj *p = cw->players[i];
    write_fighter(&fp[i], p->hit_serial, &p->hit_by, &p->an.f8c, np == 3 && i < 2 ? &cw->p3_serial[i] : 0);
}
#endif
static void write_enemy(int i)
{
    Enemy *e = cw->enemies[i];
    if (fe_full[i] && !(c.stale & (1u << i))) write_fighter(&fe[i], e->hit_serial, &e->hit_by, &e->an.f8c, np == 3 ? &cw->p3_serial[2 + i] : 0);
}
static void write_back(const Fighter *f)
{
#ifndef WRITE_BACK_SCAN
    /* the fighter by its slot (fp[i]: i, fe[i]: 3 + i, set with the fighters' places); -DWRITE_BACK_SCAN: the
     * pointer compares */
    uint8_t k = f->slot;
    if (k >= 3) write_enemy(k - 3);
#ifdef PLAYER_FIGHTERS
    else if (k < np) write_player(k);
#endif
#else
    int i;
#ifdef PLAYER_FIGHTERS
    for (i = 0; i < np; i++) if (f == &fp[i]) { write_player(i); return; }
#endif
    for (i = 0; i < 14; i++) if (f == &fe[i]) { write_enemy(i); return; }
#endif
}

#ifdef WB_CHECK
/* a write-back the frame's end leaves out would write only what the object holds */
static void wb_check(const Fighter *f, const uint16_t *hit_serial, uint16_t hit_by, uint8_t f8c, const uint16_t *p3)
{
    if (hit_serial[0] != f->hit_serial[0] || hit_serial[1] != f->hit_serial[1] || hit_by != f->hit_by ||
        f8c != f->hit_once || (p3 && *p3 != f->hit_serial[2])) glue_unported = __LINE__;
}
#endif

static uint8_t kind_of(uint16_t base)
{
    Enemy *e;
    if (player_index(base) >= 0) return player_obj(cw, base)->kind;
    e = world_enemy(cw, base);
    return e ? e->kind : 0;
}

/* the hit handler on victim `base` (its +71 is hit_by) */
static inline __attribute__((always_inline)) void victim_hit(Combat *cc, uint16_t base, uint16_t hit_by)
{
    HitInfo h;
    h.attacker = cc->attacker;
    h.att_kind = kind_of(hit_by);                                  /* the hitter's +64 (an enemy's hit: cc->attacker is the player) */
    obj_stats(cw, hit_by, &h.att_table, &h.att_level);
    h.direction = cc->direction;
    h.type = cc->damage_lo;
    h.index = cc->damage_hi;
    h.mode = cc->marker_flag;
    h.spark_x = cc->hit_x;
    h.spark_z = cc->hit_z;
    h.no_effects = cw->no_effects;
    obj_was_hit(cw, base, &h);
    refresh();
}
void combat_victim_hit(Combat *cc, Fighter *v)                    /* $81:8259 */
{
    write_back(v);
    victim_hit(cc, v->base, v->hit_by);
}
#ifndef PLAYER_FIGHTERS
/* a player victim: the resolver wrote its object itself (+88 / +8A or player 3's serial, +71) */
void combat_player_hit(Combat *cc, PlayerObj *p)                  /* $81:8259 */
{
    victim_hit(cc, p->base, p->hit_by);
}
#endif

/* No full refresh here: since the last one (the frame's or a handler's) the
 * objects changed only through the fighters (written back above) and through
 * obj_health_bar (+6F) and obj_award (score), which no fighter copies; this
 * handler changes +97 of a player (the fighter's f97) and +09 / +9E of an
 * enemy (not copied), so only a player attacker's fighter is copied again. */
#ifndef PLAYER_FIGHTERS
/* a player attacker (its object: nothing to write back or copy again) */
void combat_player_landed(Combat *cc, PlayerObj *a)               /* $81:8260 */
{
    PlayerObj *p;
    (void)cc;
    if (!a) return;
    p = cw->players[player_index(a->base)];                        /* $82:9C7D */
    p->combo_landed = 1;
    p->hitstop = 6;
    if (p->special) p->special |= 0x80;
}
#endif
void combat_attacker_landed(Combat *cc, Fighter *a)               /* $81:8260 */
{
    if (!a) return;
    write_back(a);
#ifdef PLAYER_FIGHTERS
    if (player_index(a->base) >= 0) {                              /* $82:9C7D */
        int k = player_index(a->base);
        PlayerObj *p = cw->players[k];
        p->combo_landed = 1;
        p->hitstop = 6;
        if (p->special) p->special |= 0x80;
#ifndef LANDED_COPY
        /* fp[k] is its object as copied by the refresh after the victim's handler (the attacker lands only after a
         * victim's hit), but for what changed since: the write-back above writes the fighter's own fields, combo_landed
         * and hitstop are not copied, so only special (f97). -DLANDED_COPY: the whole copy */
        fp[k].f97 = p->special;
#else
        from_player(&fp[k], p);
        if (np == 3 && k < 2) fp[k].hit_serial[2] = cw->p3_serial[k];
#endif
    } else
#endif
    {   /* an enemy (with the players' objects as the resolver's players, every attacker fighter is one) */
        Enemy *e = world_enemy(cw, a->base);
        if (e && e->desc == CHARGER_DESC) charger_landed(e, &cc->damage_lo, &cc->damage_hi);
        else if (e) e->hitstop = 6;                                 /* the thug's $81:89DC */
    }
}

void combat_spark(Combat *cc, uint16_t d, uint16_t a)             /* $82:CDF3 */
{
    (void)cc;
    obj_health_bar(cw, d, a);
}

void combat_sound(Combat *cc, Fighter *attacker)                  /* $82:8671 */
{
    uint8_t x;
    if (!attacker) return;
    x = data8(0x83D500u + attacker->type);
    x = data8(0x83D500u + (uint8_t)(x + cc->damage_hi));
    obj_award(cw, attacker->base, x);
}
#ifndef PLAYER_FIGHTERS
void combat_player_sound(Combat *cc, PlayerObj *attacker)         /* $82:8671: a player's (+03 its character) */
{
    uint8_t x;
    if (!attacker) return;
    x = data8(0x83D500u + attacker->chr);
    x = data8(0x83D500u + (uint8_t)(x + cc->damage_hi));
    obj_award(cw, attacker->base, x);
}
#endif

static __attribute__((noinline)) void combat_work(World *w)
{
    int i;
    cw = w;
    np = world_players(w);
#ifndef COMBAT_LOOPS
#ifndef BASES_EACH_FRAME
    /* the slots' bases (a handler changes none; a world's slots keep theirs): again only for another world.
     * -DBASES_EACH_FRAME: every frame */
    if (w != bases_world) {
        bases_world = w;
        for (i = 0; i < 14; i++) fe[i].base = w->enemies[i]->base;
#if defined(FROM_PLAYER_RUNS) && defined(PLAYER_FIGHTERS)
        fp[0].base = w->players[0]->base; fp[1].base = w->players[1]->base;
        for (i = 0; i < 3; i++) fp[i].weapon_table = 0xCA8B;   /* +AF: $82:9FD6 */
#endif
    }
#else
    for (i = 0; i < 14; i++) fe[i].base = w->enemies[i]->base;   /* the slots' bases (a handler changes none) */
#endif
#endif
    refresh();
    c.unhittable = (uint16_t)(~eng_hittable & 0x3FFF);   /* as the frame fields left the objects (game_frame) */
    /* The enemies' fighters are copied when first read (c.fresh), and the
     * scan skips those peek_enemy shows would fail. A copy made at the frame's
     * start (as before) holds the same values: until the first handler every
     * object is as refresh() saw it, and the first handler's refresh() makes
     * every fighter stale again; a fighter the resolver changed was read, and
     * writing back one it did not change writes what the object holds. */
#ifndef COMBAT_LOOPS
    if (!c.enemy[0]) {                                  /* the fighters' places never change */
#ifdef PLAYER_FIGHTERS
        c.player[0] = &fp[0]; c.player[1] = &fp[1]; c.player[2] = &fp[2];
        for (i = 0; i < 3; i++) fp[i].slot = (uint8_t)i;
#endif
        for (i = 0; i < 14; i++) c.enemy[i] = &fe[i];
        for (i = 0; i < 14; i++) fe[i].slot = (uint8_t)(3 + i);
        c.fresh = fresh_enemy;
        c.peek = peek_enemy;
        c.peek_attacker = peek_attacker;
#ifndef EVP_FIGHTER
        c.att_box = att_box;
        c.att_boxes = att_boxes;
#endif
#ifndef SCAN_FIGHTERS
        c.scan_first = scan_first;
#endif
    }
#else
    c.player[0] = &fp[0]; c.player[1] = &fp[1]; c.player[2] = &fp[2];
    for (i = 0; i < 14; i++) c.enemy[i] = &fe[i];
    for (i = 0; i < 3; i++) fp[i].slot = (uint8_t)i;
    for (i = 0; i < 14; i++) fe[i].slot = (uint8_t)(3 + i);
    c.fresh = fresh_enemy;
    c.peek = peek_enemy;
    c.peek_attacker = peek_attacker;
#ifndef EVP_FIGHTER
    c.att_box = att_box;
    c.att_boxes = att_boxes;
#endif
#ifndef SCAN_FIGHTERS
    c.scan_first = scan_first;
#endif
#endif
#ifndef PLAYER_FIGHTERS
    c.p3_serial = w->p3_serial;
#endif
    c.player_count = (uint8_t)np;
    for (i = 0; i < eng_n_attackers; i++) c.attackers[i] = eng_attackers[i];
    c.attacker_count = eng_n_attackers;
    c.no_friendly_fire = w->no_friendly_fire;
    c.no_effects = w->no_effects;
    c.no_sound = w->cutscene;
    combat_resolve(&c);
#if (defined(WB_END) || defined(COMBAT_LOOPS)) && defined(PLAYER_FIGHTERS)
    write_player(0);
    write_player(1);
    if (np == 3) write_player(2);
#else
    /* no write-back here: the resolver writes a fighter's hit fields (+88 / +8A, +71, +8C, player 3's serial) only
     * just before that fighter's handler (combat_victim_hit, combat_attacker_landed), which writes them back first, and
     * every fighter it copies after that holds its object's (the handlers after a refresh, combat_spark /
     * combat_sound / the landed code, change none of these fields): each write here would write what the object
     * holds. -DWB_END: the write-backs; -DWB_CHECK: each fighter compared with its object instead */
#ifdef WB_CHECK
#ifdef PLAYER_FIGHTERS
    for (i = 0; i < np; i++) wb_check(&fp[i], cw->players[i]->hit_serial, cw->players[i]->hit_by, cw->players[i]->an.f8c,
                                     np == 3 && i < 2 ? &cw->p3_serial[i] : 0);
#endif
    {
        uint16_t m = (uint16_t)(~c.stale & full_mask & 0x3FFF);
        for (i = 0; m; i++, m >>= 1)
            if (m & 1) wb_check(&fe[i], cw->enemies[i]->hit_serial, cw->enemies[i]->hit_by, cw->enemies[i]->an.f8c,
                                np == 3 ? &cw->p3_serial[2 + i] : 0);
    }
#endif
#endif
#if defined(WB_END)
#ifndef COMBAT_LOOPS
    {   /* write_enemy's test as a mask: the fighters copied in full and not made stale since */
        uint16_t m = (uint16_t)(~c.stale & full_mask & 0x3FFF);
        for (i = 0; m; i++, m >>= 1)
            if (m & 1) write_fighter(&fe[i], cw->enemies[i]->hit_serial, &cw->enemies[i]->hit_by, &cw->enemies[i]->an.f8c,
                                     np == 3 ? &cw->p3_serial[2 + i] : 0);
    }
#else
    for (i = 0; i < 14; i++) write_enemy(i);
#endif
#elif defined(COMBAT_LOOPS)
    for (i = 0; i < 14; i++) write_enemy(i);
#endif
}

/* no attacker registered and no player with a live attack (attack_box's first test, on the objects as a refresh would
 * copy them): the resolver would only set the attacker (each player's attack_box and enemies_vs_player, the last
 * player's base last) and marker_flag, and the write-backs would write what the refresh read. Such a frame leaves c as
 * the resolver would and copies no fighter; any other runs combat_work (its register saves only then).
 * -DCOMBAT_ALWAYS: combat_work every frame */
void combat_frame(World *w)
{
#ifndef COMBAT_ALWAYS
    if (!eng_n_attackers) {
        int i, n = world_players(w);
        for (i = 0; i < n; i++) {
            const PlayerObj *p = w->players[i];
            if ((p->flags & 0x80) && (p->an.flags33 & 0x04) && p->attack) break;
        }
        if (i == n) {
            c.stale = 0x3FFF;
            c.att_valid = 0;
            c.unhittable = (uint16_t)(~eng_hittable & 0x3FFF);
            c.player_count = (uint8_t)n;
            c.attacker_count = 0;
            c.no_friendly_fire = w->no_friendly_fire;
            c.no_effects = w->no_effects;
            c.no_sound = w->cutscene;
            c.marker_flag = 2;
            c.attacker = w->players[n - 1]->base;
            return;
        }
    }
#endif
    combat_work(w);
}
