/*
 * FF2 level flow, rewritten from $82:967D (level script) and $80:A025
 * (camera mode 0); docs/re/level.md. Commands whose effect is SNES-only
 * (colour math, background column streaming) or not ported yet go to engine
 * hooks (eng_trace) or set level_unported.
 */
#include "level.h"
#include "camprog.h"
#include "train.h"
#include "glue.h"
#include "physics.h"
#include "scenery.h"
#include "../ai/engine.h"
#include "../player/player.h"

int level_unported;
unsigned char eng_m4_off;

#define SCRIPT 0x84C000u

#include "m4_waves.h"
#define M4_GAP 32                                           /* frames between a wave's extra entries */

static uint16_t sw(uint16_t cur) { return data16(SCRIPT + cur); }
static uint8_t sb(uint16_t cur) { return data8(SCRIPT + cur); }
static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

/* the scratch word $201F-$2020 */
static void scratch_word(World *w, uint16_t v) { w->scratch_201f = (uint8_t)v; w->scratch_2020 = (uint8_t)(v >> 8); }
static uint16_t scratch_get(const World *w) { return (uint16_t)(w->scratch_201f | (w->scratch_2020 << 8)); }

/* Three players (player_count 3, eng_m4_off clear): the cap of $8B spawns is m4_cap[area] instead of 3, but 3 while
 * the boss ($D73D) is active; above FF2's 3 a spawn also waits for two free slots, so sparks and items keep room */
static int m4_hold(const World *w)
{
    unsigned n = (uint8_t)(w->enemies_b + w->enemies_active), k, cap = 3, used = 0;
    if (!eng_m4_off && w->adc6 < M4_AREAS) {
        k = eng_slot(w->boss);
        if (!(k < 14 && (w->enemies[k]->flags & 0x80))) cap = m4_cap[w->adc6];
    }
    if (n >= cap) return 1;
    if (n < 3) return 0;
    for (k = 0; k < 14; k++) used += w->enemies[k]->flags >> 7;
    return used > 12;
}

/* $82:993E / $82:995E: spawn entry at the command's cursor (8 bytes) */
static int spawn(World *w, int limited)
{
    Level *l = &w->lv;
    uint16_t c = l->op, x, y, ty;
    uint8_t mask, b0, sel;
#if defined(FF2_FLAT_DATA) && !defined(SPAWN_SW)
    const uint8_t *q;
#endif
    if (limited && (uint8_t)(w->enemies_b + w->enemies_active) >= 3 && (w->player_count != 3 || m4_hold(w))) {
        if (!l->wave) l->op = (uint16_t)(l->op + 8);
        return 1;
    }
    if (l->spawn_hold) return 1;
    mask = data8(0x82E5B6u + w->level_base);
    w->scratch_201f = mask;                                 /* $82:9970: a byte store */
    l->op = (uint16_t)(c + 8);
#if defined(FF2_FLAT_DATA) && !defined(SPAWN_SW)
    /* the entry's 8 bytes from one address (data_at: the bytes after it in order, across a bank's end too) when the
     * cursor does not wrap within them (the flat data; elsewhere and -DSPAWN_SW: each by sb / sw) */
    q = c <= 0xFFF8 ? data_at(SCRIPT + c) : 0;
    b0 = q ? q[0] : sb(c);
#else
    b0 = sb(c);
#endif
    if (b0 & 0x80) {                                        /* a two-player game's enemy */
        if (w->player_count == 3) {                         /* three slots: two or more players in the game */
            if ((w->players[0]->fab == 5) + (w->players[1]->fab == 5) + (w->players[2]->fab == 5) < 2) return 0;
        } else if (!(w->players[0]->fab == 5 && w->players[1]->fab == 5)) return 0;
    }
    if (!(b0 & mask)) return 0;
#if defined(FF2_FLAT_DATA) && !defined(SPAWN_SW)
    if (q) {
        x = (uint16_t)(q[2] | (q[3] << 8));
        y = (uint16_t)(q[4] | (q[5] << 8));
        ty = (uint16_t)(q[6] | (q[7] << 8));
    } else
#endif
    {
        x = sw((uint16_t)(c + 2));
        y = sw((uint16_t)(c + 4));
        ty = sw((uint16_t)(c + 6));
    }
    scratch_word(w, (uint16_t)(x & 0x0FFF));                /* $82:99A9: $80:F35F's parameters */
    if (w->phys) w->phys->push_x = (uint16_t)(y & 0x0FFF);  /* $2021 */
    w->scratch_2023 = 0;
    w->scratch_2027 = ty;
    sel = (uint8_t)(((x >> 8) & 0xF0) | (((y >> 8) & 0xF0) >> 4));
    obj_spawn(w, (uint8_t)ty, (uint8_t)(ty >> 8), sel, (uint16_t)(x & 0x0FFF), (uint16_t)(y & 0x0FFF), 0);
    return 0;
}

/* $80:9E9B: section `sec` (0: none; 1-8: scroll right / left / up / down,
 * 5-8 also pushed by the players; 9: horizontal arena; 10: vertical arena).
 * The end $AB54 is whatever the scratch word $201F holds: the command's word
 * for sections 1-10, an older value for section 0. The arena's width comes
 * from $2023. The old section's class goes to $2021 (a byte). */
void level_section(World *w, uint8_t sec)
{
    Level *l = &w->lv;
    uint32_t cam, start;
    uint16_t end = scratch_get(w), width = w->scratch_2023;
    uint8_t cls = data8(0x82E4CBu + w->section);
    l->section_end = end;
    if (w->phys) w->phys->push_x = (uint16_t)((w->phys->push_x & 0xFF00) | cls);
    if (cls != data8(0x82E4CBu + sec)) l->speed_frac = l->speed = 0;
    w->section = sec;
    if (sec == 9 || sec == 10) {
        if (!(width & 0x8000)) start = (((uint32_t)l->progress << 16) | l->progress_frac) - ((uint32_t)end << 16);
        else start = ((uint32_t)end << 16) - (((uint32_t)l->progress << 16) | l->progress_frac);
        l->ab56 = (uint16_t)start; l->ab58 = (uint16_t)(start >> 16);
        cam = sec == 9 ? ((uint32_t)w->cam_x << 16) | l->cam_xfrac : ((uint32_t)w->cam_y << 16) | l->cam_yfrac;
        if (!(width & 0x8000)) { l->arena_l = (uint16_t)((cam - start) >> 16); l->arena_r = (uint16_t)(l->arena_l + width); }
        else { l->arena_r = (uint16_t)((cam - start) >> 16); l->arena_l = (uint16_t)(l->arena_r - width); }
    }
    if (sec == 1 || sec == 2 || sec == 5 || sec == 6 || sec == 9) {   /* $80:9F40: align the other axis */
        w->cam_y = (uint16_t)((w->cam_y + 4) & 0xFFF8); l->cam_yfrac = 0;
        if (l->parallax) { l->cam2_y = (uint16_t)((l->cam2_y + 4) & 0xFFF8); l->cam2_yfrac = 0; }
    } else if (sec) {                                             /* $80:9FC0; section 0: $80:9FE5 only */
        w->cam_x = (uint16_t)((w->cam_x + 4) & 0xFFF8); l->cam_xfrac = 0;
        if (l->parallax) { l->cam2_x = (uint16_t)((l->cam2_x + 4) & 0xFFF8); l->cam2_xfrac = 0; }
    }
    if (w->phys) { w->phys->cam_x = w->cam_x; w->phys->cam_y = w->cam_y; }
    l->stream[0] = l->stream[2] = 0;                              /* $80:9FE5 */
    l->stream[1] = l->stream[3] = 0x20;
}

/* $80:90B1 (layer 0: BG1 at VRAM $5000 from the camera $AB3D/$AB41) and
 * $80:90DE (otherwise: BG2 at $5800 from the second layer $AB45/$AB49): the
 * screen's map drawn at once. $80:910B uploads the 32x32-tile page of the
 * stage map ($AB67 by the high bytes of y and x; $FFFF: zeros) under
 * ($201F, $2023), into the tilemap's second half when x bit 8 is set; a second
 * page at x + $100 follows when x is not page-aligned. The VRAM writes are
 * SNES-only (the CPS-1 build draws from the camera); the scratch stays. */
static void draw_screen(World *w, uint8_t lo)
{
    Level *l = &w->lv;
    uint16_t x = lo ? l->cam2_x : w->cam_x;
    hook(lo ? 0x8090DE : 0x8090B1, lo);
    w->scratch_2027 = lo ? 0x5800 : 0x5000;
    scratch_word(w, x);
    w->scratch_2023 = lo ? l->cam2_y : w->cam_y;
    hook(0x80910B, 0);
    if (x & 0x00FF) {
        scratch_word(w, (uint16_t)(x + 0x0100));
        hook(0x80910B, 0);
    }
}

/* one command (word at l->op); returns 1 to stop for this frame ($82:974A) */
static int command(World *w, uint16_t word)
{
    Level *l = &w->lv;
    uint16_t c = l->op;
    uint8_t lo = (uint8_t)word;
    switch ((word >> 8) & 0x0F) {
    case 0x0:                                               /* camera position */
        if (lo == 0) {
            w->cam_x = sw((uint16_t)(c + 2));
            w->cam_y = sw((uint16_t)(c + 4));
            if (w->phys) { w->phys->cam_x = w->cam_x; w->phys->cam_y = w->cam_y; }
            l->cam_xfrac = l->cam_yfrac = 0;                /* $80:915C */
            l->cam_copy[0] = w->cam_x;
            l->cam_copy[1] = (uint16_t)(w->cam_y - 1);
            l->ab4b = l->ab4d = 0;
            hook(0x80915C, 0);
        } else {
            l->cam2_x = sw((uint16_t)(c + 2));
            l->cam2_y = sw((uint16_t)(c + 4));
            l->cam2_xfrac = l->cam2_yfrac = 0;              /* $80:9178 */
            l->cam_copy[2] = l->cam2_x;
            l->cam_copy[3] = (uint16_t)(l->cam2_y - 1);
            hook(0x809178, 0);
        }
        l->op = (uint16_t)(c + 6);
        return 0;
    case 0x1:                                               /* $82:9817: draw a layer's screen */
        l->op = (uint16_t)(c + 2);
        draw_screen(w, lo);
        return 0;
    case 0x2:
        l->op = (uint16_t)(c + 2);
        l->parallax = (uint8_t)(lo << 1);                   /* $80:9FF8 */
        hook(0x809FF8, lo);
        return 0;
    case 0x3:                                               /* $82:984B: section */
        l->op = (uint16_t)(c + 2);
        if (lo) {                                           /* the end into $201F, an arena's width into $2023 */
            scratch_word(w, sw(l->op));
            l->op = (uint16_t)(l->op + 2);
            if (lo == 9 || lo == 10) { w->scratch_2023 = sw(l->op); l->op = (uint16_t)(l->op + 2); }
        }
        hook(0x809E9B, lo);
        if (lo > 10) { level_unported = __LINE__; return 0; }   /* $80:9ED2 has 11 entries */
        level_section(w, lo);
        return 0;
    case 0x4:                                               /* $82:9892: two bytes into a streaming pair */
        l->op = (uint16_t)(c + 4);
        level_stream_bytes(w, lo, data8(0x84C000u + (uint16_t)(c + 2)), data8(0x84C000u + (uint16_t)(c + 3)));
        return 0;
    case 0x5:                                               /* palette set load: $80:8E32 copies 192 bytes from
                                                               $7F:8000 + 192 n into BG palettes 2-7 */
        l->op = (uint16_t)(c + 2);
        hook(0x808E32, lo);
        w->scratch_201f = lo;                               /* $80:8E32 keeps the set number in $201F */
        return 0;
    case 0x6:                                               /* SNES colour math */
        l->op = (uint16_t)(c + 3);
        hook(0x80808B, lo);
        return 0;
    case 0x7: {                                             /* $82:98F9: a block copy, five words */
        BgCopy b;
        b.src_x = sw((uint16_t)(c + 2)); b.src_y = sw((uint16_t)(c + 4));
        b.dst_x = sw((uint16_t)(c + 6)); b.dst_y = sw((uint16_t)(c + 8));
        b.width = sb((uint16_t)(c + 10)); b.rows = sb((uint16_t)(c + 11));
        b.keep = 0;
        b.layer = lo;
        scratch_word(w, b.src_x);                           /* $80:A340's parameters, $201F-$2029 */
        if (w->phys) { w->phys->push_x = b.src_y; w->phys->push_y = b.dst_y; }
        w->scratch_2023 = b.dst_x;
        w->scratch_2027 = sw((uint16_t)(c + 10));
        l->op = (uint16_t)(c + 12);
        hook(0x80A340, lo);
        eng_bg_copy(&b);
        return 0;
    }
    case 0x8:                                               /* start a timed wave */
        if (w->player_count == 3) w->m4_extra = 0;
        l->wave = sw((uint16_t)(c + 2));
        l->op = (uint16_t)(c + 4);
        l->delay = 0;
        hook(0x809FFD, 0);
        l->speed_frac = l->speed = 0;                       /* $80:9FFD */
        return 1;
    case 0x9:                                               /* camera mode */
        l->op = (uint16_t)(c + 2);
        l->cam_mode = lo; l->addc = l->addd = 0;            /* $80:DDBF */
        hook(0x80DDBF, lo);
        return 0;
    case 0xA: {                                             /* draw reset word */
        int i;
        uint16_t v = (uint16_t)((uint8_t)(lo << 4) << 8);
        l->op = (uint16_t)(c + 2);
        hook(0x80F2E9, lo);
        w->draw_reset = v;                                  /* $80:F2E9 */
        w->players[0]->draw = w->players[1]->draw = v;
        if (w->player_count == 3) w->players[2]->draw = v;
        for (i = 0; i < 14; i++) w->enemies[i]->draw = v;
        return 0;
    }
    case 0xB: return spawn(w, 1);
    case 0xC: return spawn(w, 0);
    case 0xD:
        l->op = (uint16_t)(c + 2);
        eng_sound(lo);
        return 0;
    case 0xE:
        l->op = (uint16_t)(c + 2);
        hook(0x8180DA, lo);
        return 0;
    default:                                                /* $8F */
        l->op = (uint16_t)(c + 2);
        l->d623 = lo;
        w->wall_kick_any = lo;
        return 0;
    }
}

/* $82:9716: a position script; returns 1 at its end ($FFFF) */
static int position_script(World *w, uint16_t *cur)
{
    Level *l = &w->lv;
    for (;;) {
        uint16_t word = sw(*cur);
        if (!(word & 0x8000)) {
            if (word > l->progress) return 0;
            *cur = (uint16_t)(*cur + 2);
            continue;
        }
        if (word == 0xFFFF) return 1;
        l->op = *cur;
        if (command(w, word)) { *cur = l->op; return 0; }
        *cur = l->op;
    }
}

/* $82:9A3D: show the GO arrow for the scroll direction */
static void go_arrow(World *w)
{
    Level *l = &w->lv;
    uint8_t s = w->section;
    hook(0x829A3D, 0);
    if (l->go_timer) hook(0x829AD5, 0x60);                  /* HUD tiles: CPS-1 draws its own */
    if (s == 0) return;
    if (s == 1 || s == 5) { l->go_pos = 0x4D9A; l->go_count = 0x18; }
    else if (s == 3 || s == 7) { l->go_pos = 0x4E8E; l->go_count = 0x30; }
    else { l->go_pos = 0x4CAE; l->go_count = 0x48; }
    l->go_timer = 0x60;
}

/* Three players: at the wave's $FFFF (cursor `end`) its extra entries (m4_waves.h), one each M4_GAP frames, each an
 * FF2 entry of the wave spawned again whatever its mask, held by m4_hold as an $8B spawn; 1 while the wave waits on
 * them */
static int m4_wave_extra(World *w, uint16_t end)
{
    Level *l = &w->lv;
    unsigned lo = 0, hi = M4_WAVES, i;
    uint16_t c, x, y, ty;
    uint8_t sel;
    if (eng_m4_off) return 0;
    while (lo < hi) {                                       /* the wave by its end cursor */
        i = (lo + hi) >> 1;
        if (m4_wave_end[i] < end) lo = i + 1; else hi = i;
    }
    if (lo >= M4_WAVES || m4_wave_end[lo] != end) return 0;
    i = m4_wave_first[lo] + w->m4_extra;
    if (i >= m4_wave_first[lo + 1]) return 0;
    if (m4_hold(w)) return 1;
    c = m4_wave_entry[i];
    x = sw((uint16_t)(c + 2)); y = sw((uint16_t)(c + 4)); ty = sw((uint16_t)(c + 6));
    scratch_word(w, (uint16_t)(x & 0x0FFF));                /* $80:F35F's parameters, as spawn */
    if (w->phys) w->phys->push_x = (uint16_t)(y & 0x0FFF);
    w->scratch_2023 = 0;
    w->scratch_2027 = ty;
    sel = (uint8_t)(((x >> 8) & 0xF0) | (((y >> 8) & 0xF0) >> 4));
    obj_spawn(w, (uint8_t)ty, (uint8_t)(ty >> 8), sel, (uint16_t)(x & 0x0FFF), (uint16_t)(y & 0x0FFF), 0);
    w->m4_extra++;
    l->delay = M4_GAP;
    return 1;
}

/* $82:96C3: the timed wave script; returns the new cursor */
static uint16_t wave_script(World *w, uint16_t cur)
{
    Level *l = &w->lv;
    if (w->no_getup) return 0;
    if (l->delay && --l->delay) return cur;
    for (;;) {
        uint16_t word = sw(cur);
        if (!(word & 0x8000)) { l->delay = word; return (uint16_t)(cur + 2); }
        if (word == 0xFFFF) {
            if (w->player_count == 3 && m4_wave_extra(w, cur)) return cur;
            if (w->enemies_active) return cur;          /* the wave ends when they are all gone */
            if (!l->cam_mode) go_arrow(w);
            return 0;
        }
        l->op = cur;
        if (command(w, word)) return l->op;
        cur = l->op;
    }
}

void level_script(World *w)
{
    Level *l = &w->lv;
    int done;
    if (l->wave) { l->wave = wave_script(w, l->wave); return; }
    done = position_script(w, &l->scenery);
    if (done && !w->enemies_active && !(w->cutscene & 0x7F)) {
        if (++l->end_count >= 0x1E) l->area_end = 0xFF;
    } else {
        l->end_count = 0;
    }
    position_script(w, &l->enemies);
}

/* ---- camera ---- */

/* $80:91F2 by direction X / 2 (table $80:91F6): move the camera by speed.frac
 * right (0, $80:91FE), left (1, $80:93AD), down (2, $80:974B) or up (3,
 * $80:9AFD), and the second layer by its mode ($AB5E: none, full, half,
 * quarter speed); background streaming is SNES-only */
static void move_camera(World *w, int dir, uint16_t frac, uint16_t speed)
{
    Level *l = &w->lv;
    uint32_t v, d = ((uint32_t)speed << 16) | frac;
    int vert = dir >= 2, back = dir == 1 || dir == 3;
    uint16_t *pos = vert ? &w->cam_y : &w->cam_x, *pfrac = vert ? &l->cam_yfrac : &l->cam_xfrac;
    uint16_t *pos2 = vert ? &l->cam2_y : &l->cam2_x, *pfrac2 = vert ? &l->cam2_yfrac : &l->cam2_xfrac;
    hook(0x8091F2, 0);
    v = ((uint32_t)*pos << 16) | *pfrac;
    v = back ? v - d : v + d;
    *pos = (uint16_t)(v >> 16); *pfrac = (uint16_t)v;
    if (w->phys) { w->phys->cam_x = w->cam_x; w->phys->cam_y = w->cam_y; }
    if (l->parallax == 0) return;
    if (l->parallax >= 6) d >>= 1;
    if (l->parallax >= 4) d >>= 1;
    v = ((uint32_t)*pos2 << 16) | *pfrac2;
    v = back ? v - d : v + d;
    *pos2 = (uint16_t)(v >> 16); *pfrac2 = (uint16_t)v;
}

void level_move_camera(World *w, int dir, uint16_t frac, uint16_t speed) { move_camera(w, dir, frac, speed); }

/* $80:91DE: the scroll counts towards the section's end */
void level_scroll_by(World *w, int dir, uint16_t frac, uint16_t speed)
{
    Level *l = &w->lv;
    uint32_t v;
    hook(0x8091DE, 0);
    v = (((uint32_t)l->progress << 16) | l->progress_frac) + (((uint32_t)speed << 16) | frac);
    l->progress = (uint16_t)(v >> 16); l->progress_frac = (uint16_t)v;
    move_camera(w, dir, frac, speed);
}

/* $80:A1EA: section 9, the camera follows the players both ways between
 * $AB5A and $AB5C, 4 pixels a frame at most */
static void arena_scroll(World *w)
{
    Level *l = &w->lv;
    uint16_t right = 0, left = 0, room_r = (uint16_t)(l->arena_r - w->cam_x), room_l = (uint16_t)(w->cam_x - l->arena_l);
    uint16_t a;
    int i, dir;
    for (i = 0; i < world_players(w); i++) {
        const PlayerObj *p = w->players[i];                      /* the object itself, as moved this frame */
        uint16_t d, t, u;
        if (!(p->flags & 0x80)) continue;                         /* $80:A249 */
        d = (uint16_t)(p->x - w->cam_x);
        t = (uint16_t)(d - 0x87);
        if (!(t & 0x8000)) { room_l = 0; if (t >= right) right = t; }
        else if ((uint16_t)-t < room_l) room_l = (uint16_t)-t;
        u = (uint16_t)(d - 0x78);
        if (!(u & 0x8000)) { if (u < room_r) room_r = u; }
        else { room_r = 0; if ((uint16_t)-u >= left) left = (uint16_t)-u; }
    }
    if (room_r < right) right = room_r;
    if (room_l < left) left = room_l;
    dir = 0; a = right;
    if (!a) { dir = 1; a = left; if (!a) return; }
    if (a >= 4) a = 4;
    move_camera(w, dir, 0, a);
}

void level_camera(World *w)                                       /* $80:D938 */
{
    if (w->lv.cam_mode) {                                       /* camera programs */
        if (!camera_program(w)) level_unported = __LINE__;
        return;
    }
    level_scroll(w);
}

void level_scroll(World *w)                                       /* $80:A025 */
{
    Level *l = &w->lv;
    uint32_t acc;
    uint16_t frac, speed, push = 0;
    uint8_t sec = w->section;
    int i;
    if (l->wave && sec != 9) return;
    acc = (((uint32_t)l->speed << 16) | l->speed_frac) + 0x1000;
    l->speed_frac = (uint16_t)acc; l->speed = (uint16_t)(acc >> 16);
    if (l->speed >= 4) { l->speed_frac = 0; l->speed = 4; }
    speed = l->speed; frac = l->speed_frac;
    if (sec == 0) return;
    if (sec == 9) { arena_scroll(w); return; }
    if (sec >= 10) { level_unported = __LINE__; return; }
    if (sec >= 5) { push = 1; sec = (uint8_t)(sec - 4); }
    if (sec == 2) { level_unported = __LINE__; return; }      /* left ($80:A0E2) not reached by any recording */
    for (i = 0; i < world_players(w); i++) {
        const PlayerObj *p = w->players[i];                      /* the object itself, as moved this frame */
        uint16_t d, lim, t;
        if (!(p->flags & 0x80)) continue;
        if (sec == 1) {                                          /* $80:A09C: right */
            d = (uint16_t)(p->x - w->cam_x);
            lim = (uint16_t)(d - 0x40);
            t = (uint16_t)(d - 0x87);
        } else if (sec == 3) {                                   /* $80:A128: down, by the top of the body */
            d = (uint16_t)(p->y - p->height - w->cam_y);
            lim = (uint16_t)(d - 0x70);
            t = (uint16_t)(d - 0xAF);
        } else {                                                 /* $80:A170: up, by the depth alone */
            d = (uint16_t)(w->cam_y - p->y);
            lim = (uint16_t)(d + 0xC7);
            t = (uint16_t)(d + 0x90);
        }
        if (lim & 0x8000) lim = 0;
        if (lim <= speed) { speed = lim; frac = 0; }
        if (!(t & 0x8000) && t >= push) push = t;
    }
    if (push <= speed) { speed = push; frac = 0; }
    {
        uint32_t end = (((uint32_t)l->progress << 16) | l->progress_frac) + (((uint32_t)speed << 16) | frac);
        if ((uint16_t)(end >> 16) >= l->section_end) {
            uint32_t to = ((uint32_t)l->section_end << 16) - (((uint32_t)l->progress << 16) | l->progress_frac);
            frac = (uint16_t)to; speed = (uint16_t)(to >> 16);
        }
    }
    if (frac | speed) {
        level_scroll_by(w, sec == 3 ? 2 : sec == 4 ? 3 : 0, frac, speed);
        hook(0x829B28, 0);
        l->d626 = 0;                                        /* $82:9B28 */
    }
}
