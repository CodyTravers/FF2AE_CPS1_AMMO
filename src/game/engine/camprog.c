/*
 * FF2's camera programs ($80:D938 by camera mode $ADDB, from the table at
 * $80:D872). Each mode is a list of steps ($ADDC, the current step x 2) built
 * from shared step routines; a step's own phase is $ADDD, its counter or
 * parameter $D60E / $D610. The steps wait for the area to be clear, take the
 * players' controls ($D60D), walk them to points ($84:F099), make them hop,
 * pose or leap, and hand control back. Stage 3's area 7 program (mode 2) also
 * moves an object (type $18, its slot in $D612) and the camera up; area 8's
 * (mode 4) drops the players into the barn while the camera follows.
 */
#include "camprog.h"
#include "glue.h"
#include "level.h"
#include "scenery.h"
#include "../ai/engine.h"
#include "../player/player.h"

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

typedef void (*Step)(World *w);

static void next_step(World *w)                                   /* $82:868F */
{
    w->lv.addc += 2;
    w->lv.addd = 0;
}

static uint8_t lo(const World *w) { return (uint8_t)w->lv.d60e; }
static void set_lo(World *w, uint8_t v) { w->lv.d60e = (uint16_t)((w->lv.d60e & 0xFF00) | v); }

/* the players still in play are engageable again (their scripts ended) */
static int players_free(const World *w)
{
    uint8_t m = 0x20;
    int i;
    for (i = 0; i < world_players(w); i++) if (w->players[i]->flags & 0x80) m &= w->players[i]->flags;
    return m != 0;
}

/* $82:9A0E: no enemies, no timed wave, both position scripts at their end */
static int area_clear(const World *w)
{
    const Level *l = &w->lv;
    if (w->enemies_active || l->wave) return 0;
    return (data16(0x84C000u + l->scenery) & data16(0x84C000u + l->enemies)) == 0xFFFF;
}

/* $82:BF97 for every player in play: idle, walking, stopping or landing */
static int players_still(const World *w)
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        uint8_t s = w->players[i]->state;
        if (!(w->players[i]->flags & 0x80)) continue;
        if (s != 0x18 && s != 0x06 && s != 0x12 && s != 0x14) return 0;
    }
    return 1;
}

static void param(World *w, uint16_t a, uint8_t x)                /* $82:8793 */
{
    w->lv.d60e = a;
    w->lv.d610 = x;
    next_step(w);
}

/* ---- the step routines ---- */

static void wait_clear(World *w)                                  /* $82:870B */
{
    switch (w->lv.addd) {
    case 0: set_lo(w, 0); w->lv.addd += 2; return;
    case 2:
        if (!area_clear(w)) set_lo(w, 0);
        set_lo(w, (uint8_t)(lo(w) + 1));
        if (lo(w) >= 4) { w->cutscene |= 0x20; w->lv.addd += 2; }
        return;
    default:
        if (players_still(w)) next_step(w);
        return;
    }
}

static void drop_weapons(World *w)                                /* $82:869B */
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if (!(p->flags & 0x80)) continue;
        hook(0x82A040, 0);
        player_drop_weapon(p, w);
    }
    next_step(w);
}

static void face_right(World *w)                                  /* $82:86C2 */
{
    if (w->lv.addd == 0) {
        w->players[0]->facing = 0;
        w->players[1]->facing = 0;
        if (w->player_count == 3) w->players[2]->facing = 0;
        set_lo(w, 0x14);
        w->lv.addd += 2;
        return;
    }
    set_lo(w, (uint8_t)(lo(w) - 1));
    if (!lo(w)) next_step(w);
}

/* wait for the players' scripts, then 30 frames */
static int wait_free(World *w, uint8_t settle)
{
    if (!players_free(w)) return 0;
    if (settle) { set_lo(w, 0x1E); w->lv.addd += 2; }
    return 1;
}

static void countdown(World *w)
{
    set_lo(w, (uint8_t)(lo(w) - 1));
    if (!lo(w)) next_step(w);
}

/* three players: the players in the game (+AB = 5) before a walker take
 * FF2's points in turn (player 2's rule: the second point when player 1 is
 * in), a third walker goes between the two points */
static void walk_player3(World *w)
{
    PlayerObj *p = w->players[2];
    uint16_t x = w->lv.d60e;
    int before = (w->players[0]->fab == 5) + (w->players[1]->fab == 5);
    if (!(p->flags & 0x80)) return;
    if (before < 2) {
        if (before) x = (uint16_t)(x + 4);
        player_walk_to(p, data16(0x84F099u + x), data16(0x84F09Bu + x), w->lv.d610);
    } else
        player_walk_to(p, (uint16_t)((data16(0x84F099u + x) + data16(0x84F09Du + x)) >> 1),
                       (uint16_t)((data16(0x84F09Bu + x) + data16(0x84F09Fu + x)) >> 1), w->lv.d610);
}

static void walk_players(World *w)                                /* $82:879E */
{
    int i;
    switch (w->lv.addd) {
    case 0:
        for (i = 0; i < 2; i++) {
            PlayerObj *p = w->players[i];
            uint16_t x = w->lv.d60e;
            if (!(p->flags & 0x80)) continue;
            if (p->index && w->players[0]->fab == 5) x = (uint16_t)(x + 4);
            player_walk_to(p, data16(0x84F099u + x), data16(0x84F09Bu + x), w->lv.d610);  /* $82:BFE4 */
        }
        if (w->player_count == 3) walk_player3(w);
        w->lv.addd += 2;
        return;
    case 2: wait_free(w, 1); return;
    default: countdown(w); return;
    }
}

static void hop_players(World *w)                                 /* $82:8830 */
{
    switch (w->lv.addd) {
    case 0:
        if (w->lv.d610) {
            int i;
            for (i = 0; i < world_players(w); i++) if (w->players[i]->flags & 0x80) player_hop(w->players[i]);
            w->lv.addd += 2;
            return;
        }
        if (lo(w) == 0x10) {
            if (w->players[1]->flags & 0x80) player_hop(w->players[1]);
        } else if (lo(w) == 0x18 && w->player_count == 3) {     /* player 3 between player 2 (16) and player 1 (32) */
            if (w->players[2]->flags & 0x80) player_hop(w->players[2]);
        } else if (lo(w) == 0x20) {
            w->lv.addd += 2;
            if (w->players[0]->flags & 0x80) player_hop(w->players[0]);
        }
        set_lo(w, (uint8_t)(lo(w) + 1));
        return;
    case 2:
        if (!players_free(w)) return;
        if (w->lv.d610) { next_step(w); return; }
        set_lo(w, 0x1E);
        w->lv.addd += 2;
        return;
    default: countdown(w); return;
    }
}

/* the first player whose +AB is 5 does `act`; none: next step */
static int one_player(World *w, void (*act)(PlayerObj *))
{
    PlayerObj *p = w->players[0]->fab == 5 ? w->players[0] : w->players[1]->fab == 5 ? w->players[1] : 0;
    if (!p && w->player_count == 3 && w->players[2]->fab == 5) p = w->players[2];
    if (!p) { next_step(w); return 0; }
    act(p);
    w->lv.addd += 2;
    return 1;
}

static void pose(World *w)                                        /* $82:88CB */
{
    switch (w->lv.addd) {
    case 0: one_player(w, player_pose); return;                   /* $82:C206 */
    case 2: wait_free(w, 1); return;
    default: countdown(w); return;
    }
}

static void leap(World *w)                                        /* $82:8934 */
{
    switch (w->lv.addd) {
    case 0: w->no_friendly_fire = 1; one_player(w, player_leap); return;   /* $82:C23D */
    case 2: if (wait_free(w, 1)) w->no_friendly_fire = 0; return;
    default: countdown(w); return;
    }
}

static void controls_back(World *w)                               /* $82:89AD */
{
    w->cutscene &= (uint8_t)~0x01;
    hook(0x80DDBF, 0);
    w->lv.cam_mode = 0; w->lv.addc = w->lv.addd = 0;              /* $80:DDBF */
}

static void release_players(World *w)                             /* $82:86EE */
{
    int i;
    for (i = 0; i < world_players(w); i++)
        if (w->players[i]->flags & 0x80) { hook(0x82A658, 0); player_release_script(w->players[i], w); }
}

static void finish(World *w) { release_players(w); controls_back(w); }   /* $82:8DAF */

static void lock_58(World *w) { w->lv.d60e = 0x58; w->lv.d610 = 0; w->cutscene |= 0x80; next_step(w); }   /* $82:8E81 */
static void lock_90(World *w) { w->lv.d60e = 0x90; w->lv.d610 = 0; w->cutscene |= 0x80; next_step(w); }   /* $82:8E88 */
static void lock_a0(World *w) { w->lv.d60e = 0xA0; w->lv.d610 = 0; w->cutscene |= 0x80; next_step(w); }   /* $82:8E8F */
static void set_60(World *w) { w->lv.d60e = 0x60; w->lv.d610 = 0; next_step(w); }  /* $82:8EC2 */
static void set_98(World *w) { w->lv.d60e = 0x98; w->lv.d610 = 0; next_step(w); }  /* $82:8EC9 */
static void set_a8(World *w) { w->lv.d60e = 0xA8; w->lv.d610 = 0; next_step(w); }  /* $82:8ED0 */
static void set_70(World *w) { w->lv.d60e = 0x70; w->lv.d610 = 0; next_step(w); }  /* $82:8F65 */
static void set_118(World *w) { w->lv.d60e = 0x118; w->lv.d610 = 0; next_step(w); }   /* $82:92C8 */
static void controls_off(World *w)                                /* $82:8EFC */
{
    w->cutscene = (uint8_t)((w->cutscene & 0xDE) | 0x80);
    next_step(w);
}
static void stay(World *w) { (void)w; }                           /* $82:8F0B */
static void walk_48(World *w)                                     /* $82:8D8E */
{
    w->lv.d60e = 0x48; w->lv.d610 = 0;
    w->cutscene |= 0x01;                                          /* $82:89A5 */
    next_step(w);
}
static void param_68(World *w) { param(w, 0x68, 1); w->cutscene |= 0x01; }   /* $82:8F45 */
static void param_68_2(World *w) { param(w, 0x68, 2); w->cutscene |= 0x01; } /* $82:8F4F */
static void set_78(World *w) { w->lv.d60e = 0x78; w->lv.d610 = 0; next_step(w); }  /* $82:9011 */
static void set_80_4(World *w) { w->lv.d60e = 0x80; w->lv.d610 = 4; next_step(w); }   /* $82:9028 */
static void param_88(World *w) { param(w, 0x88, 0); }             /* $82:8F98 */
static void param_b0(World *w) { param(w, 0xB0, 0); }             /* $82:9088 */
static void timer_78(World *w) { set_lo(w, 0x78); next_step(w); } /* $82:8FA4 */
static void throw_players(World *w)                               /* $82:8FB9 */
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        p->vxfrac = 0; p->vx = 4; p->vyfrac = p->vy = 0; p->vzfrac = 0; p->vz = 8;
    }
    next_step(w);
}
static void arena_lock(World *w)                                  /* $82:92AD */
{
    w->cutscene |= 0x81;
    set_lo(w, 0x3C);
    next_step(w);
}
static void arena_open(World *w)                                  /* $82:92D8 */
{
    release_players(w);
    w->cutscene &= (uint8_t)~0x81;
    controls_back(w);
}

/* ---- stage 3's steps ---- */

/* $82:8746: 20 frames with no timed wave and no enemy, then the controls are
 * taken and the players come to rest */
static void wait_quiet(World *w)
{
    switch (w->lv.addd) {
    case 0: set_lo(w, 0); w->lv.addd += 2; return;
    case 2:
        if (w->lv.wave || w->enemies_active) set_lo(w, 0);
        set_lo(w, (uint8_t)(lo(w) + 1));
        if (lo(w) >= 0x14) { w->cutscene |= 0x01; w->lv.addd += 2; }
        return;
    default:
        if (players_still(w)) next_step(w);                       /* $82:BFAF */
        return;
    }
}

static uint16_t prop(const World *w) { return (uint16_t)(w->lv.d612_lo | (w->lv.d612_hi << 8)); }   /* $D612 */
static Enemy *prop_obj(World *w) { return prop(w) ? world_enemy(w, prop(w)) : 0; }

static void hold_spawns(World *w) { w->lv.spawn_hold = 1; param(w, 0, 0); }   /* $82:89E2 */

static void spawn_prop(World *w)                                  /* $82:89F9: type $18 at ($5C0, $C0) */
{
    Enemy *e;
    w->scratch_201f = 0xC0; w->scratch_2020 = 0x05;
    w->scratch_2023 = 0;
    w->scratch_2027 = 0x18;
    e = obj_spawn(w, 0x18, 0, 0, 0x5C0, 0xC0, 0);
    w->lv.d612_lo = (uint8_t)(e ? e->base : 0); w->lv.d612_hi = (uint8_t)((e ? e->base : 0) >> 8);
    w->lv.d610 = 0xC0;
    next_step(w);
}

static void prop_down(World *w)                                   /* $82:8A2B: 1 px a frame for $C0 frames */
{
    Enemy *e = prop_obj(w);
    if (e) e->y++;
    if (--w->lv.d610 == 0) next_step(w);
}

static void param_8(World *w) { param(w, 0x08, 0); }              /* $82:8A40 */
static void param_10(World *w) { param(w, 0x10, 0); }             /* $82:8ACA */
static void param_18(World *w) { param(w, 0x18, 0); }             /* $82:8B78 */
static void param_20(World *w) { param(w, 0x20, 0); }             /* $82:8B88 */
static void param_c8(World *w) { param(w, 0xC8, 0); }             /* $82:9092 */
static void param_b8(World *w) { param(w, 0xB8, 0); }             /* $82:90D0 */
static void param_c0(World *w) { param(w, 0xC0, 0); }             /* $82:90E7 */
static void walk_130(World *w) { param(w, 0x130, 0); w->cutscene |= 0x01; }   /* $82:8D9C */
static void clear_lo(World *w) { set_lo(w, 0); next_step(w); }    /* $82:8A50 */

/* $82:8B1B / $82:8B2B: the 12x15-tile block at ($5A0, $78) from (x, $78) */
static void barn_block(uint16_t x)
{
    BgCopy c;
    c.src_x = x; c.src_y = 0x78;
    c.dst_x = 0x5A0; c.dst_y = 0x78;
    c.width = 0x0C; c.rows = 0x0F;
    c.keep = 0; c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}

static void rise(uint16_t *frac, uint16_t *pos)                   /* 1.125 px up */
{
    uint32_t v = (((uint32_t)*pos << 16) | *frac) - 0x12000u;
    *pos = (uint16_t)(v >> 16); *frac = (uint16_t)v;
}

/* $82:8A58: for 256 frames the camera moves up a pixel a frame ($80:91DE,
 * direction 3) and the players and the object 1.125 px; from frame $C0 the
 * object's overlay goes with it; then the barn's block */
static void climb(World *w)
{
    Enemy *e;
    int i;
    level_scroll_by(w, 3, 0, 1);
    for (i = 0; i < 2; i++) rise(&w->players[i]->yfrac, &w->players[i]->y);   /* players 1 and 2, active or not */
    if (w->player_count == 3) rise(&w->players[2]->yfrac, &w->players[2]->y);
    if ((e = prop_obj(w)) != 0) {
        rise(&e->yfrac, &e->y);
        if (lo(w) >= 0xC0) { e->oyfrac = e->yfrac; e->oy = e->y; }
    }
    set_lo(w, (uint8_t)(lo(w) + 1));
    if (!lo(w)) { barn_block(0x1A0); next_step(w); }
}

static void barn_restore(World *w) { barn_block(0x5A0); set_lo(w, 0xC0); next_step(w); }   /* $82:8ADA */

static void prop_sink(World *w)                                   /* $82:8AE7 */
{
    Enemy *e = prop_obj(w);
    if (e) { e->y++; e->oy++; }
    set_lo(w, (uint8_t)(lo(w) - 1));
    if (!lo(w)) { barn_block(0x1A0); next_step(w); }
}

static void prop_done(World *w)                                   /* $82:8B01 */
{
    Enemy *e = prop_obj(w);
    release_players(w);
    if (e) e->flags |= 0x40;
    w->lv.spawn_hold = 0;
    controls_back(w);
}

/* $82:8B98: players 1 and 2 drop $C0 px further down the map, still */
static void drop_players(World *w)
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if (i == 2 && !(p->flags & 0x80)) continue;
        p->y = (uint16_t)(p->y + 0xC0);
        p->height = (uint16_t)(p->height + 0xC0);
        p->vxfrac = p->vx = p->vyfrac = p->vy = p->vzfrac = 0;
        p->vz = 2;
    }
    next_step(w);
}

static void wait_cam_y(World *w) { if (w->cam_y >= 0x2E0) next_step(w); }   /* $82:8BCB */

/* ---- stage 6's steps ---- */

static void set_120(World *w) { param(w, 0x120, 0); }             /* $82:90D7 */
static void set_128(World *w) { param(w, 0x128, 0); }             /* $82:90EE */
static void set_138(World *w) { param(w, 0x138, 0); }             /* $82:9303 */
static void set_140(World *w) { param(w, 0x140, 0); }             /* $82:934E */
static void set_148(World *w) { param(w, 0x148, 0); }             /* $82:9018 */
static void set_150_4(World *w) { param(w, 0x150, 4); }           /* $82:902F */
static void set_168(World *w) { param(w, 0x168, 0); }             /* $82:8EEC */
static void lock_160(World *w) { w->lv.d60e = 0x160; w->lv.d610 = 0; w->cutscene |= 0x80; next_step(w); }   /* $82:8EAB */
static void param_158_2(World *w) { param(w, 0x158, 2); w->cutscene |= 0x01; }   /* $82:8F56 */

/* $82:9313: players 1 and 2 ($82:9329 on both slots, in play or not) put
 * $30 px up the map and set moving right at 0.5 px a frame, up at 5 */
static void raise(PlayerObj *p)
{
    p->y = (uint16_t)(p->y - 0x30);
    p->height = (uint16_t)(p->height - 0x30);
    p->vxfrac = 0x8000; p->vx = 0;
    p->vyfrac = p->vy = 0;
    p->vzfrac = 0; p->vz = 5;
}
static void raise_players(World *w)
{
    raise(w->players[0]);
    raise(w->players[1]);
    if (w->player_count == 3 && (w->players[2]->flags & 0x80)) raise(w->players[2]);
    w->lv.d610 = 0;
    next_step(w);
}

/* ---- the final boss's arena (mode 62, area 21) ---- */

static void scratch_word(World *w, uint16_t v) { w->scratch_201f = (uint8_t)v; w->scratch_2020 = (uint8_t)(v >> 8); }   /* $201F */
static uint8_t hi(const World *w) { return (uint8_t)(w->lv.d60e >> 8); }
static void set_hi(World *w, uint8_t v) { w->lv.d60e = (uint16_t)((w->lv.d60e & 0x00FF) | (v << 8)); }

static void walk_170(World *w)                                    /* $82:9390 */
{
    w->cutscene |= 0x01;
    w->lv.d60e = 0x170;
    w->lv.d610 = 0;
    w->lv.d612_lo = 0;
    next_step(w);
}

static void zero_d60e(World *w) { w->lv.d60e = 0; next_step(w); } /* $82:93A6 */

/* $82:93B1: palette sets from $84:F211 (set, frames; 12 pairs), each held
 * for its count of frames */
static void palette_sets(World *w)
{
    if (!lo(w)) {
        uint8_t x = hi(w);
        if (x >= 0x18) { next_step(w); return; }
        set_lo(w, data8(0x84F212u + x));
        w->scratch_201f = data8(0x84F211u + x);
        set_hi(w, (uint8_t)(x + 2));
        hook(0x808E32, w->scratch_201f);                          /* $80:8E32 keeps the set in $201F */
    }
    set_lo(w, (uint8_t)(lo(w) - 1));
}

/* $82:93EC: one of five spawns ($84:F229: x, depth, type and sub-type) a frame */
static void arena_spawns(World *w)
{
    uint8_t x = lo(w);
    uint16_t ty = data16(0x84F22Du + x);
    scratch_word(w, data16(0x84F229u + x));
    if (w->phys) w->phys->push_x = data16(0x84F22Bu + x);       /* $2021 */
    w->scratch_2023 = 0;
    w->scratch_2027 = ty;
    obj_spawn(w, (uint8_t)ty, (uint8_t)(ty >> 8), 0, data16(0x84F229u + x), data16(0x84F22Bu + x), 0);
    set_lo(w, (uint8_t)(x + 6));
    if (lo(w) >= 0x1E) next_step(w);
}

static void palette_25(World *w)                                  /* $82:93DC, then $82:93EC */
{
    w->scratch_201f = 0x25;
    hook(0x808E32, 0x25);
    set_lo(w, 0);
    next_step(w);
    arena_spawns(w);
}

/* a block copy kept in the stage map */
static void kept_copy(uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy, uint8_t width, uint8_t rows)
{
    BgCopy c;
    c.src_x = sx; c.src_y = sy;
    c.dst_x = dx; c.dst_y = dy;
    c.width = width; c.rows = rows;
    c.keep = 1; c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}

/* $82:9432: the gate closes over 8 rounds of three frames (a column of
 * the gate on frame 2, its two side pieces on frame 1); then the fight */
static void gate_close(World *w)
{
    uint8_t n = lo(w);
    if (n == 1) {
        uint16_t x = (uint16_t)(hi(w) * 8);
        kept_copy((uint16_t)(x + 0x80), 0, 0x1E8, 0x28, 3, 0x0F);
        kept_copy((uint16_t)(x + 0x98), 0, 0x200, 0x28, 4, 0x0F);
    } else if (n >= 2) {
        set_lo(w, 0);
        if (hi(w) >= 8) {
            next_step(w);
            w->lv.d612_lo++;
            w->enemies_active++;
            w->cutscene &= (uint8_t)~0x01;
            release_players(w);
        } else {
            kept_copy((uint16_t)((uint8_t)(8 - hi(w)) * 8 + 0x80), 0x80, 0x220, 0x28, 8, 0x0F);
            set_hi(w, (uint8_t)(hi(w) + 1));
        }
    }
    set_lo(w, (uint8_t)(lo(w) + 1));
}

static void gate_start(World *w) { w->lv.d60e = 0; next_step(w); gate_close(w); }   /* $82:9427 */

static void wait_boss(World *w)                                   /* $82:9518: until the boss's removal clears $D612 */
{
    if (w->lv.d612_lo) return;
    w->enemies_active = 0;
    next_step(w);
}

/* $82:9533: the camera right 8 px a frame until its x is $200 */
static void pan_right(World *w)
{
    uint16_t d = (uint16_t)(0x200 - w->cam_x), v = 8;
    if (d < 8) { v = d; next_step(w); }
    level_move_camera(w, 0, 0, v);                                /* $80:91F2 */
}

static void pan_start(World *w)                                   /* $82:9526, then $82:9533 */
{
    w->cutscene |= 0x20;
    eng_sound(0xF2);
    pan_right(w);
}

/* ---- the rescue (mode 64, area 22) ---- */

/* $82:9573: three type $3C objects ($82:E5AA: x, depth; sub-types 0, 1, $82) */
static void rescue_spawns(World *w)
{
    uint8_t i;
    for (i = 0; i < 3; i++) {
        uint8_t sub = (uint8_t)(i == 2 ? (i | 0x80) : i);
        uint16_t x = data16(0x82E5AAu + (uint8_t)(i * 4)), y = data16(0x82E5ACu + (uint8_t)(i * 4));
        w->scratch_2027 = (uint16_t)(0x3C | (sub << 8));
        scratch_word(w, x);
        if (w->phys) w->phys->push_x = y;
        w->scratch_2023 = 0;
        obj_spawn(w, 0x3C, sub, 0, x, y, 0);
    }
    w->cutscene |= 0x81;
    hook(0x82C9B8, 0);                                            /* the text layer cleared */
    hook(0x80A649, 0);                                            /* SNES graphics set-up */
    next_step(w);
}

static void wait_effect(World *w) { if (!(w->cutscene & 0x02)) next_step(w); }   /* $82:95BF */

static void rescue_text(World *w)                                 /* $82:95DE */
{
    hook(0x82C718, 0);                                            /* the stage's clear text, blinking */
    set_lo(w, (uint8_t)(lo(w) - 1));
    if (!lo(w)) w->cutscene &= (uint8_t)~0x01;
}

static void rescue_music(World *w)                                /* $82:95CC, then $82:95DE */
{
    hook(0x8180DA, 0x1E);
    set_lo(w, 0x78);
    next_step(w);
    rescue_text(w);
}

/* ---- stage 5's steps ---- */

static void controls_lock(World *w) { w->cutscene |= 0x01; next_step(w); }   /* $82:8688 */
static void param_30(World *w) { param(w, 0x30, 0); }             /* $82:8C90 */
static void param_40(World *w) { param(w, 0x40, 0); }             /* $82:8D51 */
static void param_38(World *w) { param(w, 0x38, 0); w->lv.d612_lo = 0; }   /* $82:8D00 */
static void lock_e8(World *w) { w->lv.d60e = 0xE8; w->lv.d610 = 0; w->cutscene |= 0x80; next_step(w); }   /* $82:8E96 */
static void lock_f8(World *w) { w->lv.d60e = 0xF8; w->lv.d610 = 0; w->cutscene |= 0x80; next_step(w); }   /* $82:8E9D */
static void lock_108(World *w) { w->lv.d60e = 0x108; w->lv.d610 = 0; w->cutscene |= 0x80; next_step(w); } /* $82:8EA4 */
static void set_f0(World *w) { w->lv.d60e = 0xF0; w->lv.d610 = 0; next_step(w); }    /* $82:8ED7 */
static void set_100(World *w) { w->lv.d60e = 0x100; w->lv.d610 = 0; next_step(w); }  /* $82:8EDE */
static void set_110(World *w) { w->lv.d60e = 0x110; w->lv.d610 = 0; next_step(w); }  /* $82:8EE5 */

/* players 1 and 2 (FF2 moves both slots, in play or not; player 3 when in
 * play) move `dy` px along the map's depth and height, still but for vx, vz */
static void place_players(World *w, uint16_t dy, uint16_t vx, uint16_t vz)
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if (i == 2 && !(p->flags & 0x80)) continue;
        p->y = (uint16_t)(p->y + dy);
        p->height = (uint16_t)(p->height + dy);
        p->vxfrac = 0; p->vx = vx;
        p->vyfrac = p->vy = p->vzfrac = 0;
        p->vz = vz;
    }
}

static void drop_d8(World *w) { place_players(w, 0xD8, 0, 5); next_step(w); }   /* $82:8CA0: $D8 px down, falling */

static void wait_cam_e0(World *w) { if (w->cam_y >= 0xE0) next_step(w); }   /* $82:8CD3 */

/* $82:8D13: $38 px up the map, leaping right (3 px a frame, up 8) */
static void leap_ashore(World *w)
{
    place_players(w, (uint16_t)-0x38, 3, 8);
    w->lv.d610 = 0;
    w->lv.d612_lo++;
    next_step(w);
}

/* ---- stage 4's steps ---- */

/* The camera program runs with player 2's slot as its direct page: $82:8BFA
 * and $82:8C03 count player 2's +7E, in play or not. */
static void p2_timer_8c(World *w) { w->players[1]->timer = 0x8C; next_step(w); }   /* $82:8BFA */
static void p2_timer_wait(World *w) { if (--w->players[1]->timer == 0) next_step(w); }   /* $82:8C03 */

static void section_510(World *w)                                 /* $82:8C0D: section 1 to $510 */
{
    w->scratch_201f = 0x10; w->scratch_2020 = 0x05;
    hook(0x809E9B, 1);
    level_section(w, 1);
    w->lv.d60e = 0x28; w->lv.d610 = 0;
    next_step(w);
}

/* $82:8C2D: players 1 and 2 in play (the C: and 3) drop 256 px down the map
 * and jump right (2 px a frame, up 5) */
static void jump_down(World *w)
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if (!(p->flags & 0x80)) continue;
        p->y = (uint16_t)(p->y + 0x100);
        p->height = (uint16_t)(p->height + 0x100);
        p->vxfrac = 0; p->vx = 2; p->vyfrac = p->vy = 0; p->vzfrac = 0; p->vz = 5;
    }
    next_step(w);
}

static void step_8c69(World *w) { next_step(w); }                 /* $82:8C69 (compares $AB41 with $E0, then goes on) */

static void walk_50(World *w)                                     /* $82:8D95 */
{
    w->lv.d60e = 0x50; w->lv.d610 = 0;
    w->cutscene |= 0x01;                                          /* $82:89A5 */
    next_step(w);
}

static void param_d0(World *w) { param(w, 0xD0, 0); }             /* $82:911D */
static void param_d8(World *w) { param(w, 0xD8, 0); }             /* $82:9220 */

static void spawn_depart(World *w)                                /* $82:912D: type $34 ($80:F34F) */
{
    w->scratch_201f = w->scratch_2020 = 0;
    if (w->phys) w->phys->push_x = 0;
    w->scratch_2023 = 0;
    w->scratch_2027 = 0x34;
    obj_spawn(w, 0x34, 0, 0, 0, 0, 0);
    w->lv.d60e = 0x270;
    next_step(w);
}

/* $82:9164: up onto the train ($52 px, 0.875 px a frame right; player 2 with
 * player 1 in the game: $4E, straight up), a jump of 8 */
static void board(PlayerObj *p, int straight)
{
    uint16_t d = straight ? 0x4E : 0x52;
    p->y = (uint16_t)(p->y - d);
    p->height = (uint16_t)(p->height - d);
    p->vxfrac = straight ? 0 : 0xE000; p->vx = 0;
    p->vyfrac = p->vy = 0; p->vzfrac = 0; p->vz = 8;
    if (p->flags & 0x80) player_hop(p);                           /* $82:C17A */
}

/* $82:9144: when the $270 frames are up, players 1 and 2 (in play or not; the
 * C: player 3 in play, as player 1) board the train */
static void leap_board(World *w)
{
    if (--w->lv.d60e) return;
    board(w->players[0], 0);
    board(w->players[1], w->players[0]->fab == 5);
    if (w->player_count == 3 && (w->players[2]->flags & 0x80)) board(w->players[2], 0);
    w->lv.d610 = 1;
    next_step(w);
}

static void set_lo_f0(World *w) { set_lo(w, 0xF0); next_step(w); }   /* $82:91C4 */

/* $82:91CE: $F0 frames; players in play standing on the floor are carried
 * right a pixel a frame */
static void ride(World *w)
{
    int i;
    if (lo(w)) { set_lo(w, (uint8_t)(lo(w) - 1)); if (!lo(w)) next_step(w); }
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if ((p->flags & 0x80) && !p->height) p->x++;
    }
}

static void brake(World *w)                                       /* $82:922B */
{
    w->cutscene |= 0x80;
    eng_sound(0x45);
    w->lv.d60e = 0x14A;
    next_step(w);
}

static void wait_d60e(World *w) { if (--w->lv.d60e == 0) next_step(w); }   /* $82:9243 */
static void unlock_e0(World *w) { w->cutscene &= (uint8_t)~0x20; param(w, 0xE0, 0); }   /* $82:924E */

/* $82:9260: players 1 and 2 (in play or not; the C: player 3 in play) drop
 * $A0 px down the map, drawn at $3000, falling */
static void drop_a0(World *w)
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if (i == 2 && !(p->flags & 0x80)) continue;
        p->draw = 0x3000;
        p->y = (uint16_t)(p->y + 0xA0);
        p->height = (uint16_t)(p->height + 0xA0);
        p->vxfrac = p->vx = p->vyfrac = p->vy = p->vzfrac = 0;
        p->vz = 4;
    }
    next_step(w);
}

/* ---- programs ($80:D872 entries) ---- */

static const Step mode12[] = { walk_48, walk_players, finish };                           /* $82:8D6A */
static const Step mode14[] = { wait_clear, drop_weapons, lock_58, walk_players, face_right, pose, set_60,
                               controls_off, walk_players, stay };                         /* $82:8DBF */
static const Step mode16[] = { param_68, walk_players, set_70, walk_players, finish };     /* $82:8F15 */
static const Step mode18[] = { wait_clear, drop_weapons, set_78, walk_players, set_80_4, controls_off,
                               walk_players, stay };                                       /* $82:8FE8 */
static const Step mode26[] = { param_68_2, walk_players, set_70, walk_players, finish };   /* $82:8F28 */
static const Step mode20[] = { wait_clear, drop_weapons, lock_90, walk_players, face_right, leap, controls_off,
                               set_98, walk_players, stay };                               /* $82:8DDC */
static const Step mode22[] = { wait_clear, drop_weapons, lock_a0, walk_players, face_right, leap, controls_off,
                               set_a8, walk_players, stay };                               /* $82:8DF9 */
static const Step mode24[] = { wait_clear, drop_weapons, controls_off, param_b0, walk_players, stay };   /* $82:904E */
static const Step mode28[] = { wait_clear, drop_weapons, param_88, walk_players, controls_off, face_right,
                               timer_78, countdown, throw_players, hop_players, stay };    /* $82:8F82 */
static const Step mode46[] = { arena_lock, countdown, leap, set_118, walk_players, arena_open };  /* $82:92A1 */
static const Step mode2[] = { wait_quiet, hold_spawns, walk_players, spawn_prop, prop_down, param_8, walk_players,
                              clear_lo, climb, param_10, walk_players, face_right, barn_restore, prop_sink,
                              prop_done };                                                 /* $82:89C4 */
static const Step mode4[] = { wait_quiet, param_18, walk_players, param_20, walk_players, face_right, drop_players,
                              hop_players, wait_cam_y, finish };                           /* $82:8B64 */
static const Step mode30[] = { wait_clear, drop_weapons, param_b8, walk_players, controls_off, param_c0,
                               walk_players, stay };                                       /* $82:90A7 */
static const Step mode32[] = { wait_clear, drop_weapons, controls_off, param_c8, walk_players, stay };   /* $82:9067 */
static const Step mode52[] = { walk_130, walk_players, finish };                           /* $82:8D88 */
static const Step mode50[] = { wait_clear, drop_weapons, set_120, walk_players, controls_off, set_128,
                               walk_players, stay };                                       /* $82:90C0 */
static const Step mode54[] = { wait_clear, drop_weapons, set_138, walk_players, raise_players, hop_players,
                               controls_off, set_140, walk_players, stay };                /* $82:92EF */
static const Step mode56[] = { wait_clear, drop_weapons, set_148, walk_players, controls_off, set_150_4,
                               walk_players, stay };                                       /* $82:9001 */
static const Step mode58[] = { param_158_2, walk_players, set_70, walk_players, finish };  /* $82:8F3B */
static const Step mode62[] = { walk_170, walk_players, zero_d60e, palette_sets, palette_25, arena_spawns,
                               gate_start, gate_close, wait_boss, pan_start, pan_right, wait_quiet,
                               controls_off, stay };                                       /* $82:9374 */
static const Step mode64[] = { rescue_spawns, wait_effect, rescue_music, rescue_text };   /* $82:956B */
static const Step mode60[] = { wait_clear, drop_weapons, lock_160, walk_players, face_right, pose, controls_off,
                               set_168, walk_players, stay };                              /* $82:8E6D */

/* scroll: the program then runs camera mode 0 ($80:A025); 2: while the step is below 9 */
static const Step mode8[] = { wait_quiet, param_30, walk_players, drop_d8, hop_players, wait_cam_e0, finish };   /* $82:8C82 */
static const Step mode10[] = { controls_lock, param_38, walk_players, leap_ashore, hop_players, controls_off, param_40,
                               walk_players, stay };                                       /* $82:8CEE */
static const Step mode40[] = { wait_clear, drop_weapons, lock_e8, walk_players, face_right, pose, controls_off,
                               set_f0, walk_players, stay };                               /* $82:8E16 */
static const Step mode42[] = { wait_clear, drop_weapons, lock_f8, walk_players, face_right, pose, controls_off,
                               set_100, walk_players, stay };                              /* $82:8E33 */
static const Step mode44[] = { wait_clear, drop_weapons, lock_108, walk_players, face_right, pose, controls_off,
                               set_110, walk_players, stay };                              /* $82:8E50 */
static const Step mode48[] = { wait_clear, drop_weapons, controls_off, stay };             /* $82:9080 */
static const Step mode6[] = { wait_quiet, p2_timer_8c, p2_timer_wait, section_510, walk_players, p2_timer_8c,
                              jump_down, hop_players, step_8c69, finish };                 /* $82:8BE6 */
static const Step mode34[] = { wait_clear, drop_weapons, param_d0, walk_players, face_right, spawn_depart,
                               leap_board, controls_off, set_lo_f0, ride, stay };           /* $82:9107 */
static const Step mode36[] = { walk_50, walk_players, finish };                            /* $82:8D79 */
static const Step mode38[] = { wait_clear, drop_weapons, param_d8, walk_players, brake, wait_d60e, unlock_e0,
                               walk_players, drop_a0, hop_players, stay };                  /* $82:920A */

/* scroll: the program then runs camera mode 0 ($80:A025) */
#ifndef CAMPROG_SEARCH
/* the programs by mode (each mode once, all even, 2-64); a mode with none has n 0, so its step test fails as the
 * search's does when no mode matches. -DCAMPROG_SEARCH: the list below, searched in order */
static const struct { uint8_t n, scroll; const Step *steps; } by_mode[65] = {
    [2] = { 15, 0, mode2 }, [4] = { 10, 1, mode4 }, [6] = { 10, 1, mode6 }, [8] = { 7, 1, mode8 },
    [10] = { 9, 1, mode10 }, [12] = { 3, 0, mode12 }, [14] = { 10, 0, mode14 }, [16] = { 5, 0, mode16 },
    [18] = { 8, 0, mode18 }, [20] = { 10, 0, mode20 }, [22] = { 10, 0, mode22 }, [24] = { 6, 1, mode24 },
    [26] = { 5, 0, mode26 }, [28] = { 11, 1, mode28 }, [30] = { 8, 0, mode30 }, [32] = { 6, 1, mode32 },
    [34] = { 11, 0, mode34 }, [36] = { 3, 0, mode36 }, [38] = { 11, 1, mode38 }, [40] = { 10, 0, mode40 },
    [42] = { 10, 0, mode42 }, [44] = { 10, 0, mode44 }, [46] = { 6, 0, mode46 }, [48] = { 4, 1, mode48 },
    [50] = { 8, 0, mode50 }, [52] = { 3, 0, mode52 }, [54] = { 10, 0, mode54 }, [56] = { 8, 0, mode56 },
    [58] = { 5, 0, mode58 }, [60] = { 10, 0, mode60 }, [62] = { 14, 2, mode62 }, [64] = { 4, 0, mode64 },
};
#else
static const struct { uint8_t mode, n, scroll; const Step *steps; } programs[] = {
    { 12, 3, 0, mode12 }, { 14, 10, 0, mode14 }, { 16, 5, 0, mode16 }, { 18, 8, 0, mode18 }, { 20, 10, 0, mode20 }, { 22, 10, 0, mode22 },
    { 24, 6, 1, mode24 }, { 26, 5, 0, mode26 }, { 28, 11, 1, mode28 }, { 46, 6, 0, mode46 },
    { 2, 15, 0, mode2 }, { 4, 10, 1, mode4 }, { 30, 8, 0, mode30 }, { 32, 6, 1, mode32 }, { 52, 3, 0, mode52 },
    { 50, 8, 0, mode50 },
    { 54, 10, 0, mode54 },
    { 56, 8, 0, mode56 },
    { 58, 5, 0, mode58 },
    { 60, 10, 0, mode60 },
    { 62, 14, 2, mode62 },
    { 64, 4, 0, mode64 },
    { 8, 7, 1, mode8 },
    { 10, 9, 1, mode10 },
    { 40, 10, 0, mode40 },
    { 42, 10, 0, mode42 },
    { 44, 10, 0, mode44 },
    { 48, 4, 1, mode48 },
    { 6, 10, 1, mode6 }, { 34, 11, 0, mode34 }, { 36, 3, 0, mode36 }, { 38, 11, 1, mode38 },
};
#endif

int camera_program(World *w)
{
    unsigned k;
#ifndef CAMPROG_SEARCH
    unsigned m = w->lv.cam_mode;
    if (m > 64) return 0;
    k = (unsigned)(w->lv.addc >> 1);
    if (k >= by_mode[m].n) return 0;
    by_mode[m].steps[k](w);
    if (by_mode[m].scroll == 1 || (by_mode[m].scroll == 2 && w->lv.addc < 0x12)) { hook(0x80A025, 0); level_scroll(w); }
    return 1;
#else
    unsigned i;
    for (i = 0; i < sizeof programs / sizeof programs[0]; i++) {
        if (programs[i].mode != w->lv.cam_mode) continue;
        k = (unsigned)(w->lv.addc >> 1);
        if (k >= programs[i].n) return 0;
        programs[i].steps[k](w);
        if (programs[i].scroll == 1 || (programs[i].scroll == 2 && w->lv.addc < 0x12)) { hook(0x80A025, 0); level_scroll(w); }
        return 1;
    }
    return 0;
#endif
}
