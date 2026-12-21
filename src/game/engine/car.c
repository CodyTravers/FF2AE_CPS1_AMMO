/*
 * The bonus stage's car (type $10, descriptor $81:E08D).
 *
 * Sub-type 0 is the car and runs the stage: the opening messages, the stage
 * time (30), its own block of the background swapped as its parts take
 * damage ($D8DA-$D8DC), a shake per hit ($D8DF-$D8EE timers moving it, the
 * second background layer ($AB45 / $AB49) and the players standing on it),
 * and once it is wrecked (or the time is up) the time bonus, the bonus
 * count-down into the winner's score and the end of the area. Sub-types 1-3
 * are its parts: each breaks in three stages (any hit, health $78, health 0),
 * throwing car parts (type $1A) and scoring for the player who hit it. Hits on
 * a part shake the car; once all five parts' flags are in, hits go to the
 * car itself. Sub-type 4 is the bonus stage without the car: $D8D9 counts
 * what is left to break. The car's messages and HUD digits are SNES tilemap
 * work: they go through eng_trace ($82:C9B8 clear, $82:C9CC text, $82:C991
 * transfer, $82:D060 / $82:D08F digits).
 *
 * State (+05) and sub-state (+06) per sub-type; +97 / +98 counters, +99-+9B
 * the background block shown per part, +9C / +9D this frame's shake, +9E the
 * winner, +9F / +A1 / +A2 the winner's message, +A3 the random seed kept.
 */
#include "car.h"
#include "anim.h"
#include "glue.h"
#include "scenery.h"
#include "stage.h"
#include "../ai/engine.h"
#include "../ai/thug.h"
#include "../player/player.h"

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint16_t a) { ENG_TRACE(pc, a); }

static void next_state(Enemy *e) { e->state += 2; }

/* +97 and +98 are byte counters (the low and high byte of `script`) */
static uint8_t c97(const Enemy *e) { return (uint8_t)e->script; }
static uint8_t c98(const Enemy *e) { return (uint8_t)(e->script >> 8); }
static void set97(Enemy *e, uint8_t v) { e->script = (uint16_t)((e->script & 0xFF00) | v); }
static void set98(Enemy *e, uint8_t v) { e->script = (uint16_t)((e->script & 0x00FF) | (v << 8)); }

/* ---- packed BCD ($82:D0D0 and $82:D153 run in decimal mode) ---- */

static uint16_t bcd_add(uint16_t a, uint16_t b, int digits, int *carry)
{
    uint16_t r = 0;
    int i, c = *carry;
    for (i = 0; i < digits; i++) {
        int d = ((a >> (i * 4)) & 0xF) + ((b >> (i * 4)) & 0xF) + c;
        c = d > 9;
        if (c) d -= 10;
        r = (uint16_t)(r | ((d & 0xF) << (i * 4)));
    }
    *carry = c;
    return r;
}

static uint16_t bcd_sub(uint16_t a, uint16_t b, int digits, int *borrow)
{
    uint16_t r = 0;
    int i, c = *borrow;
    for (i = 0; i < digits; i++) {
        int d = ((a >> (i * 4)) & 0xF) - ((b >> (i * 4)) & 0xF) - c;
        c = d < 0;
        if (c) d += 10;
        r = (uint16_t)(r | ((d & 0xF) << (i * 4)));
    }
    *borrow = c;
    return r;
}

static uint16_t tally16(const World *w, int at) { return (uint16_t)(w->lv.bonus_tally[at] | (w->lv.bonus_tally[at + 1] << 8)); }
static void set_tally16(World *w, int at, uint16_t v) { w->lv.bonus_tally[at] = (uint8_t)v; w->lv.bonus_tally[at + 1] = (uint8_t)(v >> 8); }

/* a player's bonus: FF2's two at $D8CF / $D8D2 (offset from $82:F905 by +04), player 3's in
 * World.p3_bonus (docs/re/three_players.md); the low four digits, the two high digits */
static uint8_t *bonus_of(World *w, int player)
{
    if (player == 2) return w->p3_bonus;
    return &w->lv.bonus_tally[data8(0x82F905u + w->players[player]->index)];
}
static uint16_t bonus_lo(const uint8_t *t) { return (uint16_t)(t[0] | (t[1] << 8)); }

/* $82:D0D0 with D = `base`: points `index` into that player's bonus and score */
static void bonus_award(World *w, uint16_t base, uint8_t index)
{
    uint8_t *t;
    uint16_t v;
    int c = 0;
    if (base != P1_BASE && base != P2_BASE && !(base == P3_BASE && w->player_count == 3)) { glue_unported = __LINE__; return; }
    t = bonus_of(w, player_index(base));
    v = bcd_add(bonus_lo(t), data16(0x82F873u + index), 4, &c);
    t[0] = (uint8_t)v; t[1] = (uint8_t)(v >> 8);
    t[2] = (uint8_t)bcd_add(t[2], data8(0x82F875u + index), 2, &c);
    obj_award(w, base, index);                                    /* $82:D021 */
    hook(0x82D060, 0);                                            /* the bonus digits */
    w->scratch_201f = 0xFF;                                       /* $82:D060 counts $201F from 4 to -1 */
}

/* $81:E8F8: points `index` for the player who hit it last (+71) */
static void award_hitter(Enemy *e, World *w, uint8_t index) { bonus_award(w, e->hit_by, index); }

/* ---- the background and the messages ---- */

/* $81:E698: block `k` of $82:F98F (10 bytes each) onto BG2 */
static void block(uint8_t k)
{
    uint32_t t = 0x82F98Fu + k;
    uint16_t size = data16(t + 8);
    BgCopy c;
    c.src_x = data16(t);
    c.src_y = data16(t + 2);
    c.dst_x = data16(t + 4);
    c.dst_y = data16(t + 6);
    c.width = (uint8_t)size;
    c.rows = (uint8_t)(size >> 8);
    c.keep = 0;
    c.layer = 1;
    hook(0x80A340, 1);
    eng_bg_copy(&c);
}

static void text_clear(void) { hook(0x82C9B8, 0); }              /* $82:C9B8 */
static void text(uint16_t str) { hook(0x82C9CC, str); }           /* $82:C9CC (column, palette in X, Y) */
static void text_send(uint16_t len) { hook(0x82C991, len); }      /* $82:C991: to VRAM $4CE0 */

/* $82:C90D: stage time 30, a unit every 60 frames */
static void bonus_time(World *w)
{
    w->lv.time_reload = 0x3C;
    w->lv.time_frames = 0x3C;
    w->lv.time = 0x30;
    hook(0x82C94F, 0);                                            /* the time digits */
}

/* ---- car parts thrown off ---- */

/* $81:E8BA: the car-part set `k` ($82:FA7E) at its position, `carry` added
 * to the height (the carry left by the caller's last addition) */
static void throw_parts(Enemy *e, World *w, uint8_t k, int carry)
{
    uint8_t i = data8(0x82FA7Eu + k);
    int8_t n = (int8_t)data8(0x82FA7Eu + i);
    uint16_t z = (uint16_t)(e->height + 0x38 + carry);
    do {
        i++;
        obj_spawn(w, 0x1A, data8(0x82FA7Eu + i), 0, e->x, e->y, z);
    } while (--n >= 0);
}

/* $81:E8AA: a part breaks: sound $0C, its set (sub-type + 6) */
static void part_breaks(Enemy *e, World *w)
{
    eng_sound(0x0C);
    throw_parts(e, w, (uint8_t)(e->f04 + 6), 0);
}

/* $81:E88D: after a hit (+97), one of the part's two small sets, at random */
static void hit_parts(Enemy *e, World *w)
{
    uint16_t s;
    uint8_t k;
    int carry;
    if (!c97(e)) return;
    set97(e, 0);
    k = (uint8_t)((e->f04 - 1) << 1);
    s = w->seed;
    if (ff2_random(w) & 1) k++;
    carry = (uint32_t)(uint16_t)(s * 0x89) + 0x3BE1 > 0xFFFF;    /* $80:8D4D's last addition */
    throw_parts(e, w, k, carry);
}

/* ---- the car's shake ---- */

/* $81:E655 */
static void shake_reset(World *w)
{
    int i;
    for (i = 0; i < 16; i++) w->lv.bonus_shake[i] = 0xFF;
}

/* $81:E662: a free timer starts at 14 */
static void shake_start(World *w)
{
    int i;
    for (i = 15; i >= 0; i--)
        if (w->lv.bonus_shake[i] & 0x80) { w->lv.bonus_shake[i] = 0x0E; return; }
}

/* $81:E675: this frame's offsets ($82:FA18 x, $82:FA27 height) from every
 * running timer */
static void shake_sum(Enemy *e, World *w)
{
    int y;
    for (y = 15; y >= 0; y--) {
        uint8_t t = w->lv.bonus_shake[y];
        if (t & 0x80) continue;
        e->f9c = (uint8_t)(e->f9c + data8(0x82FA18u + t));
        e->f9d = (uint8_t)(e->f9d + data8(0x82FA27u + t));
        w->lv.bonus_shake[y]--;
    }
}

/* ---- sub-type 0: the car ---- */

/* $81:E4F7: a message's time runs out: cleared */
static void message_timer(Enemy *e)
{
    if (!c98(e)) return;
    set98(e, (uint8_t)(c98(e) - 1));
    if (c98(e)) return;
    text_clear();
    text_send(0x80);
}

/* state 0: the opening messages ($81:E3C2) */
static void st_intro(Enemy *e, World *w)
{
    uint8_t t;
    switch (e->sub) {
    case 0:                                                       /* $81:E3CF */
        text_clear();
        text(0xFA36);
        text_send(0x80);
        set98(e, 0x3C);
        e->sub = 2;
        return;
    case 2:                                                       /* $81:E3F5 */
        set98(e, (uint8_t)(c98(e) - 1));
        if (c98(e)) return;
        text_clear();
        text_send(0x80);
        set98(e, 0x14);
        set97(e, 0);
        e->sub = 4;
        return;
    case 4:                                                       /* $81:E418: blinks 3 times */
        set98(e, (uint8_t)(c98(e) - 1));
        if (c98(e)) return;
        text_clear();
        if (c97(e) == 6) {
            text_send(0x80);
            set98(e, 0);
            set97(e, 0);
            e->sub = 6;
            return;
        }
        text(e->f04 ? 0xFA72 : 0xFA42);                           /* palette $30 on odd counts */
        text_send(0x80);
        set97(e, (uint8_t)(c97(e) + 1));
        set98(e, 0x14);
        return;
    default:                                                      /* 6: $81:E478 */
        set98(e, (uint8_t)(c98(e) - 1));
        if (!(c98(e) & 0x80)) return;
        text_clear();
        set98(e, 0x0A);
        t = c97(e);
        set97(e, (uint8_t)(t + 1));
        if (t == 6) {                                             /* $81:E4B4: go */
            uint8_t music = 0x17;
            set98(e, 0x28);
            w->no_effects = 1;
            if (music != 6) music = 0x18;                         /* compares A, not the X = $ADC6 just loaded */
            hook(0x8180DA, music);
            w->cutscene &= (uint8_t)~0x08;
            next_state(e);
            e->sub = 0;
            text_clear();
            text(0xFA53);
            text_send(0x80);
            return;
        }
        if (!(t & 1)) {
            text(0xFA4D);
            set98(e, 0x14);
        }
        text_send(0x80);
        return;
    }
}

/* state 2: the stage runs ($81:E257) */
static void st_run(Enemy *e, World *w)
{
    unsigned s;
    switch (e->sub) {
    case 0:                                                       /* $81:E275 */
        s = (unsigned)e->script_bank + e->f9a;
        if ((uint8_t)(s + e->f9b + (s > 0xFF)) == 6) {            /* every part wrecked */
            e->sub = 2;
            block(data8(0x82F98Cu));
            break;
        }
        if (w->lv.bonus_part[0] != e->script_bank) {              /* $81:E2E4 */
            e->script_bank = w->lv.bonus_part[0];
            block(data8(0x82F982u + e->script_bank));
        }
        if (w->lv.bonus_part[1] != e->f9a) {                      /* $81:E2F8 */
            e->f9a = w->lv.bonus_part[1];
            block(data8(0x82F984u + e->f9a));
        }
        if (w->lv.bonus_part[2] != e->f9b) {                      /* $81:E311: stage 2 has two blocks */
            uint8_t k;
            e->f9b = w->lv.bonus_part[2];
            k = e->f9b;
            for (;;) {
                block(data8(0x82F986u + k));
                if (k != 2) break;
                k++;
            }
        }
        message_timer(e);
        break;
    case 2:                                                       /* $81:E29B */
        if (e->health > 0x78) break;
        w->lv.bonus_flags |= 0x20;
        e->sub = 4;
        block(data8(0x82F98Du));
        award_hitter(e, w, 0x68);
        part_breaks(e, w);
        break;
    default:                                                      /* 4: $81:E2C3 */
        if (e->health) break;
        w->lv.bonus_flags |= 0xC0;
        w->no_effects = 0xFF;
        block(data8(0x82F98Eu));
        award_hitter(e, w, 0x68);
        break;
    }
    if (w->no_effects & 0x80) {                                   /* wrecked, or the time is up */
        w->cutscene |= 0x88;
        next_state(e);
        e->sub = 0;
    }
}

/* state 4: the wreck sinks ($81:E335) */
static void st_sink(Enemy *e, World *w)
{
    int8_t d;
    switch (e->sub) {
    case 0:                                                       /* $81:E340 */
        if (w->lv.bonus_flags & 0x80) { set97(e, 0); e->sub = 2; return; }
        w->lv.bonus_part[0] = w->lv.bonus_part[1] = w->lv.bonus_part[2] = 0xFF;
        next_state(e);
        e->sub = 8;
        return;
    case 2:                                                       /* $81:E362 */
        d = (int8_t)data8(0x82FA07u + c97(e));
        set97(e, (uint8_t)(c97(e) + 1));
        if (d < 0) { e->sub = 4; return; }
        e->f9d = (uint8_t)(e->f9d - d);
        return;
    default:                                                      /* 4: $81:E37C */
        stage_shake_start(w);                                     /* $80:9199 */
        next_state(e);
        e->sub = 0;
        return;
    }
}

/* $81:E0B1: the end: seed back, input back, end of the area, removed */
static void finish(Enemy *e, World *w)
{
    w->seed = e->fa3;
    w->cutscene &= (uint8_t)~0x08;
    w->lv.area_end = 0xFF;
    e->flags |= 0x40;
}

/* $82:D101: one unit of time left becomes bonus for each player in play;
 * 0 once the time is out */
static int time_bonus(World *w)
{
    int b = 0, i;
    if (!w->lv.time) return 0;
    w->lv.time = (uint8_t)bcd_sub(w->lv.time, 1, 2, &b);
    hook(0x82C94F, 0);
    for (i = 0; i < world_players(w); i++)                       /* player 3 too in a 3-player game */
        if (w->players[i]->flags & 0x80) bonus_award(w, i == 2 ? P3_BASE : i ? P2_BASE : P1_BASE, 0x30);
    eng_sound(0x0D);
    return 1;
}

/* $82:D153: 500 of the count-down into player `who`'s score; 0 when done */
static int count_down(World *w, uint8_t who)
{
    int b = 0;
    bonus_award(w, who == 1 ? P1_BASE : who == 3 && w->player_count == 3 ? P3_BASE : P2_BASE, 0x30);
    eng_sound(0x0D);
    set_tally16(w, 6, bcd_sub(tally16(w, 6), 0x0500, 4, &b));
    w->lv.bonus_tally[8] = (uint8_t)bcd_sub(w->lv.bonus_tally[8], 0, 2, &b);
    hook(0x82D08F, 0);
    w->scratch_201f = 0xFF;                                       /* $82:D08F counts $201F from 4 to -1 */
    return w->lv.bonus_tally[8] || tally16(w, 6);
}

/* $81:E530's choice with three player slots: the players in the game (+AB = 5) are
 * compared as FF2 compares two (the high digits, then the low four; a tie to the
 * lower-numbered player). Two or more: WINNER ($FA6B) at the winner's column, FF2's
 * $04 / $24 for players 1 and 2 and the centre's $14 for player 3, the count-down's
 * position ($D8D8) likewise ($88, $A8, $98); one: PERFECT ($FA63) in the centre for that
 * player; none: +9E 0 as FF2. +9E is the player's number (1-3) for the count-down. */
static void winner3(Enemy *e, World *w)
{
    static const uint8_t col[3] = { 0x04, 0x24, 0x14 }, pos[3] = { 0x88, 0xA8, 0x98 };
    int i, n = 0, best = -1;
    for (i = 0; i < 3; i++) {
        const uint8_t *t, *b;
        if (w->players[i]->fab != 5) continue;
        n++;
        if (best < 0) { best = i; continue; }
        t = bonus_of(w, i); b = bonus_of(w, best);
        if (t[2] != b[2] ? t[2] > b[2] : bonus_lo(t) > bonus_lo(b)) best = i;
    }
    if (n >= 2) {
        e->f9e = (uint8_t)(best + 1);
        e->fa1 = col[best];
        e->fa2 = pos[best];
        e->f9f = 0x6B; e->fa0 = 0xFA;                             /* message $FA6B */
    } else {
        e->f9e = (uint8_t)(best + 1);
        e->fa1 = 0x14;
        e->fa2 = 0x98;
        e->f9f = 0x63; e->fa0 = 0xFA;                             /* message $FA63 */
    }
}

/* state 6 (the car) / 4 (sub-type 4): the bonuses ($81:E512) */
static void st_bonus(Enemy *e, World *w)
{
    uint8_t t;
    switch (e->sub) {
    case 0:                                                       /* $81:E525 */
        set98(e, 0x28);
        e->sub = 2;
        return;
    case 2: {                                                     /* $81:E530: the time bonus */
        uint8_t who = 0;
        set98(e, (uint8_t)(c98(e) - 1));
        if (!(c98(e) & 0x80)) return;
        set98(e, 0x10);
        if (time_bonus(w)) return;
        e->sub = 4;
        set98(e, 0);
        set97(e, 0);
        if (w->player_count == 3) { winner3(e, w); return; }
        if (w->players[0]->fab == 5) who++;
        if (w->players[1]->fab == 5) who += 2;
        if (who == 3) {                                           /* both: the higher bonus wins ($82:D19A) */
            int first = w->lv.bonus_tally[2] != w->lv.bonus_tally[5] ? w->lv.bonus_tally[2] >= w->lv.bonus_tally[5]
                                                                     : tally16(w, 0) >= tally16(w, 3);
            e->f9e = first ? 1 : 2;
            e->fa1 = first ? 0x04 : 0x24;
            e->fa2 = first ? 0x88 : 0xA8;
            e->f9f = 0x6B; e->fa0 = 0xFA;                         /* message $FA6B */
        } else {
            e->f9e = who;
            e->fa1 = 0x14;
            e->fa2 = 0x98;
            e->f9f = 0x63; e->fa0 = 0xFA;                         /* message $FA63 */
        }
        return;
    }
    case 4:                                                       /* $81:E596: the winner's message blinks */
        set98(e, (uint8_t)(c98(e) - 1));
        if (!(c98(e) & 0x80)) return;
        text_clear();
        set98(e, 0x14);
        t = c97(e);
        set97(e, (uint8_t)(t + 1));
        if (!(t & 1)) {
            text((uint16_t)(e->f9f | (e->fa0 << 8)));
            if (c97(e) == 5) {
                e->sub = 6;
                w->lv.bonus_tally[6] = w->lv.bonus_tally[7] = 0;   /* $82:D142: 20000 to count down */
                w->lv.bonus_tally[8] = 2;
                w->lv.bonus_tally[9] = e->fa2;
                hook(0x82D08F, 0);
                w->scratch_201f = 0xFF;
            }
        }
        text_send(0x100);
        return;
    case 6:                                                       /* $81:E5E0: count it down */
        set98(e, (uint8_t)(c98(e) - 1));
        if (!(c98(e) & 0x80)) return;
        text_send(0x100);
        set98(e, 2);
        if (count_down(w, e->f9e)) return;
        set98(e, 0x64);
        e->sub = 12;
        return;
    case 8:                                                       /* $81:E601: time up */
        text_clear();
        text(0xFA59);
        text_send(0x80);
        set98(e, 0x64);
        e->sub = 10;
        return;
    case 10:                                                      /* $81:E627 */
        set98(e, (uint8_t)(c98(e) - 1));
        if (c98(e)) return;
        text_clear();
        text_send(0x80);
        set98(e, 0x64);
        e->sub = 12;
        return;
    default:                                                      /* 12: $81:E64B */
        set98(e, (uint8_t)(c98(e) - 1));
        if (!c98(e)) finish(e, w);
        return;
    }
}

/* $81:E1D5 */
static void car_frame(Enemy *e, World *w)
{
    int i;
    uint16_t dx, dz;
    e->f9c = e->f9d = 0;
    switch (e->state) {
    case 0: st_intro(e, w); break;
    case 2: st_run(e, w); break;
    case 4: st_sink(e, w); break;
    default: st_bonus(e, w); break;
    }
    shake_sum(e, w);
    dx = (uint16_t)(int16_t)(int8_t)e->f9c;
    dz = (uint16_t)(int16_t)(int8_t)e->f9d;
    w->scratch_201f = (uint8_t)dx;                                /* $201F, $2021: the offsets */
    hook(0x81E1F1, dx);
    hook(0x81E208, dz);
    w->lv.cam2_x = (uint16_t)(w->lv.cam2_x + dx);
    w->lv.cam2_y = (uint16_t)(w->lv.cam2_y + dz);
    e->x = (uint16_t)(e->x - dx);
    e->height = (uint16_t)(e->height + dz);
    for (i = 0; i < world_players(w); i++) {                      /* players standing on it move with it */
        PlayerObj *p = w->players[i];
        if (!(p->flags & 0x80) || !p->on_object) continue;
        p->height = (uint16_t)(p->height + dz);
        p->x = (uint16_t)(p->x - dx);
    }
}

/* ---- sub-type 4: the stage without the car ($81:E389) ---- */

static void stage_frame(Enemy *e, World *w)
{
    switch (e->state) {
    case 0: st_intro(e, w); return;
    case 2:                                                       /* $81:E394 */
        message_timer(e);
        if (w->no_effects & 0x80) { w->cutscene |= 0x88; next_state(e); e->sub = 8; return; }
        if (w->lv.bonus_flags) return;
        w->no_effects = 0xFF;
        w->cutscene |= 0x88;
        next_state(e);
        e->sub = 0;
        return;
    default: st_bonus(e, w); return;
    }
}

/* ---- sub-types 1-3: the parts ---- */

/* the part's `stage` byte ($D8DA + n) */
static uint8_t *part_stage(Enemy *e, World *w) { return &w->lv.bonus_part[e->f04 - 1]; }

static void part_frame(Enemy *e, World *w)
{
    uint8_t n = e->f04;
    static const uint8_t first_flag[] = { 0, 0x01, 0x02, 0x02 }, last_flag[] = { 0, 0x04, 0x08, 0x10 };
    if (*part_stage(e, w) & 0x80) { e->flags |= 0x40; return; }   /* $81:E0C4 */
    switch (e->state) {
    case 0:                                                       /* $81:E6EA / $81:E788: hit at all */
        if (n != 1 && (w->lv.bonus_flags & 0x02)) { next_state(e); break; }
        if (e->health == e->health_max) break;
        w->lv.bonus_flags |= first_flag[n];
        if (n == 1) next_state(e);
        block(data8(n == 1 ? 0x82F98Au : 0x82F98Bu));
        part_breaks(e, w);
        if (n != 1) next_state(e);
        break;
    case 2:                                                       /* $81:E708 / $81:E7B1 / $81:E810 */
        if (e->health > 0x78) break;
        (*part_stage(e, w))++;
        next_state(e);
        if (n == 3) { award_hitter(e, w, 0x5C); part_breaks(e, w); }
        else { part_breaks(e, w); award_hitter(e, w, 0x5C); }
        break;
    case 4:                                                       /* $81:E727 / $81:E7D0 / $81:E82D */
        hit_parts(e, w);
        if (e->health) break;
        (*part_stage(e, w))++;
        w->lv.bonus_flags |= last_flag[n];
        next_state(e);
        if (n == 3) { award_hitter(e, w, 0x64); part_breaks(e, w); }
        else { part_breaks(e, w); award_hitter(e, w, 0x64); }
        break;
    case 6:                                                       /* $81:E749: all five flags */
        if ((w->lv.bonus_flags & 0x1F) == 0x1F) next_state(e);
        break;
    default:                                                      /* 8: $81:E759 */
        if (w->lv.bonus_flags & 0x80) { part_breaks(e, w); e->flags |= 0x40; break; }
        hit_parts(e, w);
        break;
    }
}

/* ---- descriptor entries ---- */

/* $81:E145: a part: health `hp`, animation `anim` */
static void part_init(Enemy *e, World *w, uint16_t anim, uint16_t hp)
{
    e->health_max = e->health = e->prev_health = hp;
    e->box_table = 0xCA37;
    e->f2c = e->ov_pal = w->overlay_pal;
    e->f2d = 0x11;
    anim_start(&e->an, anim);
    e->f34 &= (uint8_t)~0x01;
    e->mode = 2;
    e->f7c = 0x20;
}

void car_init(Enemy *e, World *w)
{
    e->reactions = 0x82F961u;
    e->height = 0;
    e->half_depth = 4;
    w->enemies_active++;
    e->state = e->sub = 0;
    switch (e->f04) {
    case 0:                                                       /* $81:E101: the car */
        e->mode = 1;
        w->lv.bonus_flags = 0;
        e->script_bank = e->f9a = e->f9b = 0;
        w->cutscene |= 0x08;
        w->lv.bonus_car = e->base;
        e->health_max = e->health = e->prev_health = 0xB4;
        e->fa3 = w->seed;
        e->box_table = 0xCA37;
        anim_start(&e->an, 0xC568);
        e->f34 &= (uint8_t)~0x01;
        e->flags |= 0x08;
        shake_reset(w);
        bonus_time(w);
        return;
    case 1: part_init(e, w, 0xC568, 0xB4); w->lv.bonus_part[0] = 0; return;   /* $81:E174 */
    case 2: part_init(e, w, 0xC56F, 0x8C); w->lv.bonus_part[1] = 0; return;   /* $81:E183 */
    case 3: part_init(e, w, 0xC576, 0x8C); w->lv.bonus_part[2] = 0; return;   /* $81:E192 */
    case 4:                                                       /* $81:E1A1: no car */
        e->mode = 0;
        w->cutscene |= 0x08;
        w->lv.bonus_flags = 0x13;
        e->fa3 = w->seed;
        w->seed = 0x682C;
        bonus_time(w);
        return;
    default: glue_unported = __LINE__; return;
    }
}

void car_update(Enemy *e, World *w)
{
    switch (e->f04) {
    case 0: car_frame(e, w); return;
    case 1: case 2: case 3: part_frame(e, w); return;
    case 4: stage_frame(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

void car_remove(World *w)
{
    w->enemies_active--;                                          /* and $82:E143: out of the draw list */
}

void car_was_hit(Enemy *e, World *w, const HitInfo *h)
{
    Enemy *t = e;
    set97(e, 0xFF);
    if ((w->lv.bonus_flags & 0x1F) == 0x1F) {                     /* every part's flag: the car takes it */
        t = world_enemy(w, w->lv.bonus_car);
        if (!t) { glue_unported = __LINE__; return; }
        t->hit_by = e->hit_by;
    }
    shake_start(w);
    if (t->health) {
        obj_take_damage(t, obj_damage(t, h));                     /* $81:89D3 */
        obj_spawn_spark(w, 0, h->spark_x, (uint16_t)(e->y + 1), h->spark_z);   /* $82:9C3B */
        eng_sound(0x3C);
        return;
    }
    obj_spawn_spark(w, 1, h->spark_x, (uint16_t)(e->y + 1), h->spark_z);       /* $82:9C63 */
    eng_sound(0x38);
}

void car_bonus_award(World *w, uint16_t base, uint8_t index) { bonus_award(w, base, index); }
