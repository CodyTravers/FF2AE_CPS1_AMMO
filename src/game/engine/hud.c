/*
 * FF2's HUD contents, from its routines that fill the HUD tilemap buffer
 * ($7E:223E, 32 words a row; row 0 of the HUD is buffer row 0): the health
 * bar ($82:CA2B for players by $82:CB93), lives ($82:CC98), the score
 * ($82:CC31) and the big clock digits ($82:C94F). The
 * font is ASCII: a digit's tile is $30 + digit.
 */
#include "hud.h"
#include "../ai/engine.h"
#include "../player/player.h"

void hud_init(HudMap *h, const uint16_t template_words[HUD_ROWS * HUD_COLS])
{
    int r, c;
    for (r = 0; r < HUD_ROWS; r++)
        for (c = 0; c < HUD_COLS; c++) h->w[r][c] = template_words[r * HUD_COLS + c];
}

static uint16_t *at(HudMap *h, uint16_t byte_off) { return &h->w[byte_off >> 6][(byte_off >> 1) & 31]; }

/* $82:CA2B: nine bar tiles from the maximum (X) and current (Y) health */
static void bar_tiles(uint16_t max, uint16_t cur, uint8_t out[9])
{
    uint8_t a, b, n = 0, k, t3, v;
    uint16_t m = (uint16_t)((max + 1) >> 1), c = (uint16_t)((cur + 1) >> 1);
    a = (uint8_t)((int16_t)(m - 0x48) < 0 ? m : 0x47);
    b = (uint8_t)((int16_t)(c - 0x48) < 0 ? c : 0x47);
    if (a == 0) goto fill;
    if (a == b) {
        for (k = (uint8_t)(b >> 3); k; k--) out[n++] = 0x90;
        out[n++] = data8(0x82E997u + (b & 7));
        goto fill;
    }
    if (b & 0x80) { v = a; goto empty; }
    for (k = (uint8_t)(b >> 3); k; k--) out[n++] = 0x90;
    t3 = (uint8_t)(b & 7);
    v = (uint8_t)(a - b + t3);
    if (v >= 8) v = 0;
    out[n++] = data8(0x82E9A7u + (uint8_t)((v << 3) | t3));
    v = (uint8_t)(a - ((b + 8) & 0xF8));
    if (v & 0x80) goto fill;
empty:
    for (k = (uint8_t)(v >> 3); k; k--) out[n++] = 0x98;
    out[n++] = data8(0x82E99Fu + (a & 7));
fill:
    while (n < 9) out[n++] = 0x20;
}

/* $82:CB93: a player's bar, written right to left from $82:EA37[player] */
void hud_bar(HudMap *h, const PlayerObj *p) { hud_bar_at(h, p->index, p); }
void hud_lives(HudMap *h, const PlayerObj *p) { hud_lives_at(h, p->index, p); }
void hud_score(HudMap *h, const PlayerObj *p) { hud_score_at(h, p->index, p); }

void hud_bar_at(HudMap *h, int slot, const PlayerObj *p)
{
    uint8_t t[9];
    uint16_t pos, attr;
    int i;
    if ((unsigned)slot > 1) return;                               /* FF2's tables hold two panels */
    pos = data8(0x82EA37u + slot); attr = (uint16_t)(((slot | 0x0C) << 2) << 8);
    bar_tiles(p->health_max, p->health, t);
    for (i = 8; i >= 0; i--) { *at(h, pos) = (uint16_t)(attr | t[i]); pos = (uint16_t)(pos - 2); }
}

/* $82:CC98: lives, 'x' and one digit, or two digits */
void hud_lives_at(HudMap *h, int slot, const PlayerObj *p)
{
    uint16_t pos;
    uint8_t tens = (uint8_t)(p->lives >> 4);
    if ((unsigned)slot > 1) return;
    pos = data8(0x82EA47u + slot);
    *at(h, pos) = (uint16_t)(0x2800 | (uint8_t)((tens ? tens : 0x48) + 0x30));
    *at(h, (uint16_t)(pos + 2)) = (uint16_t)(0x2800 | ((p->lives & 0x0F) + 0x30));
}

/* $82:CC31: seven score digits from buffer offset $82:EA45[player], leading
 * zeros blank (the last digit always shown) */
void hud_score_at(HudMap *h, int slot, const PlayerObj *p)
{
    uint32_t s = ((uint32_t)(p->score & 0x0FFF) << 16) | p->score_lo;
    uint16_t pos;
    int i, lead = 1;
    if ((unsigned)slot > 1) return;
    pos = data8(0x82EA45u + slot);
    for (i = 6; i >= 0; i--) {
        uint8_t d = (uint8_t)((s >> (i * 4)) & 0x0F);
        if (d || i == 0) lead = 0;
        *at(h, pos) = (uint16_t)(0x2000 | (lead ? 0x20 : 0x30 + d));
        pos = (uint16_t)(pos + 2);
    }
}

/* $82:C94F: the clock, two digits of 2 x 2 tiles at buffer offset $9C */
void hud_clock(HudMap *h, uint8_t time)
{
    uint16_t pos = 0x9C;
    int k;
    for (k = 0; k < 2; k++) {
        uint8_t d = (uint8_t)(k ? time & 0x0F : time >> 4);
        uint16_t t = (uint16_t)((0x1200 | data8(0x82E967u + d)) << 1);
        *at(h, pos) = t;
        *at(h, (uint16_t)(pos + 2)) = (uint16_t)(t + 1);
        *at(h, (uint16_t)(pos + 0x40)) = (uint16_t)(t + 0x10);
        *at(h, (uint16_t)(pos + 0x42)) = (uint16_t)(t + 0x11);
        pos = (uint16_t)(pos + 4);
    }
}

void hud_frame(HudMap *h, const World *w)
{
    int i;
    for (i = 0; i < 2; i++) {                                     /* FF2's two panels (player 3: hud3_* or *_at) */
        const PlayerObj *p = w->players[i];
        if (!(p->flags & 0x80)) continue;                         /* not in play: the arcade shell's panel */
        hud_bar(h, p);
        hud_lives(h, p);
        hud_score(h, p);
    }
    hud_clock(h, w->lv.time);
}

uint16_t hud_bar_colour(uint16_t h)                              /* $82:CB0E */
{
    uint16_t a = (uint16_t)(h >> 3);
    if (a >= 0x40) a = 0x3F;
    return data16(0x82E9E7u + data8(0x82E9F7u + a));
}

/* ---- the object panel ($82:CEAF / $82:CEB4) ----
 * Its cells are written through a PanelDst: each HUD row's cell of the panel's
 * first column (FF2 column 1 for player 1, 18 for player 2; a 3-player panel's
 * screen column), and the index whose tiles and palettes the cells take. */
typedef struct { uint16_t *r[HUD_ROWS]; uint8_t index; } PanelDst;

static uint16_t panel_col(int index) { return (uint16_t)(index ? 0x24 : 0x02); }   /* $05 */

static void dst2(PanelDst *d, HudMap *h, int index)
{
    int r;
    for (r = 0; r < HUD_ROWS; r++) d->r[r] = &h->w[r][panel_col(index) >> 1];
    d->index = (uint8_t)index;
}

static void portrait_words(const PanelDst *d, uint16_t t)        /* $82:CB61 / $82:CB81 */
{
    d->r[1][11] = t;
    d->r[1][12] = (uint16_t)(t == 0x2C20 ? t : t + 1);
    d->r[2][11] = (uint16_t)(t == 0x2C20 ? t : t + 2);
    d->r[2][12] = (uint16_t)(t == 0x2C20 ? t : t + 3);
}

static void panel_name(const PanelDst *d, uint16_t record)       /* $82:CDB1: ten cells of row 3 */
{
    uint16_t *q = &d->r[3][3], attr = (uint16_t)(data8(0x820000u | (uint16_t)(record + 1)) << 8);
    int y;
    for (y = 2; y < 12; y++) *q++ = (uint16_t)(attr | data8(0x820000u | (uint16_t)(record + y)));
}

static void panel_bar_cells(const PanelDst *d, uint16_t max, uint16_t health)   /* $82:CD0A's tiles: nine cells of row 2 */
{
    uint8_t t[9];
    uint16_t *q = &d->r[2][2], attr = (uint16_t)(((d->index | 0x1E) << 2) << 8);
    int i;
    bar_tiles(max, health, t);
    for (i = 8; i >= 0; i--) *q++ = (uint16_t)(attr | t[i]);
}

static void panel_clear(const PanelDst *d)                       /* $82:D000: $82:CDD0, $82:CD4A */
{
    int i;
    portrait_words(d, 0x2C20);
    for (i = 0; i < 10; i++) d->r[3][3 + i] = 0x2020;
    for (i = 0; i < 9; i++) d->r[2][2 + i] = 0x2020;
}

void hud_panel_name(HudMap *h, int index, uint16_t record)
{
    PanelDst d;
    dst2(&d, h, index);
    panel_name(&d, record);
}

void hud_panel_bar(HudMap *h, int index, uint16_t max, uint16_t health)
{
    PanelDst d;
    dst2(&d, h, index);
    panel_bar_cells(&d, max, health);
}

void hud_panel_clear(HudMap *h, int index)
{
    PanelDst d;
    dst2(&d, h, index);
    panel_clear(&d);
}

void hud_panel_init(HudPanel *pp)                                /* $82:CE3D */
{
    uint8_t *b = (uint8_t *)pp;
    unsigned i;
    for (i = 0; i < sizeof *pp; i++) b[i] = 0;
    pp->portrait = 0xFF;
}

void hud_panel_hit(HudPanel *pp, uint16_t obj, uint16_t now, uint16_t shown)   /* $82:CDF3 */
{
    uint8_t y = pp->wr;
    pp->q[y].now = now; pp->q[y].shown = shown; pp->q[y].obj = obj;
    if (++y >= 8) y = 0;
    if (y != pp->rd) pp->wr = y;                                  /* full: the entry is overwritten next time */
}

static void panel_bar(HudPanel *pp, const PanelDst *d)           /* $82:CD0A */
{
    pp->colour = hud_bar_colour(pp->shown);
    pp->colour_set = 1;
    pp->drawn = 1;
    panel_bar_cells(d, pp->max, pp->shown);
}

static void panel_face(HudPanel *pp, const PanelDst *d)          /* $82:CD72 */
{
    pp->face = 1;
    portrait_words(d, d->index ? 0x2C1C : 0x2C18);
}

static void panel_show(HudPanel *pp, const PanelDst *d)          /* $82:CD8E */
{
    uint8_t id = data8(0x820000u | pp->record);
    pp->drawn = 1; pp->face = 1; pp->name = 0;
    if (id & 0x80) portrait_words(d, 0x2C20);
    else {
        pp->portrait = id;                                        /* $82:CB2A: its graphics to the portrait tiles */
        panel_face(pp, d);
    }
    panel_name(d, pp->record);
    pp->name = pp->record;
}

static void panel_blink(HudPanel *pp, const PanelDst *d, uint8_t tick)   /* $82:CFE4 */
{
    if (pp->sub) return;
    pp->face = 1;
    if (tick & 2) panel_face(pp, d);
    else portrait_words(d, 0x240C);                               /* $82:CD62 */
}

static void panel_take(HudPanel *pp, uint16_t obj)               /* $82:CF33 */
{
    if (obj == pp->obj) { pp->busy = 0xFF; pp->state = 2; pp->timer = 1; }
    else { pp->obj = obj; pp->busy = 0xFF; pp->state = 0; }
}

static void panel_frame(HudPanel *pp, const PanelDst *d, int active, uint16_t held, uint16_t boss,
                        uint8_t tick, HudObjGet get)
{
    HudObj o;
    if (!(pp->busy & 0x80)) {
        if (pp->rd != pp->wr) {                                   /* $82:CEDE: the next queued hit */
            const HudHit *e = &pp->q[pp->rd];
            pp->now = e->now; pp->shown = e->shown;
            if (++pp->rd >= 8) pp->rd = 0;
            panel_take(pp, e->obj);
        } else if (active && held && get(held, &o)) {             /* $82:CF26: the object held */
            pp->now = o.health; pp->shown = o.shown;
            panel_take(pp, held);
        } else if (!pp->busy) {
            if (!active || !boss || !get(boss, &o)) return;       /* $82:CF16 */
            pp->now = o.health; pp->shown = o.shown;
            panel_take(pp, boss);
        }
    }
    if (!active) {                                                /* $82:CF59 */
        if (pp->busy) { pp->busy = 0; pp->obj = 0; panel_clear(d); pp->drawn = 1; pp->face = 1; pp->name = 0; }
        return;
    }
    switch (pp->state) {
    case 0:                                                       /* $82:CF75 */
        if (!get(pp->obj, &o)) o.max = 0, o.record = 0;
        pp->max = o.max;
        pp->record = o.record;
        if (!pp->record) {
            panel_clear(d);
            pp->drawn = 1; pp->face = 1; pp->name = 0;
            pp->obj = 0; pp->state = 0; pp->busy = 0;
            return;
        }
        panel_show(pp, d);
        panel_bar(pp, d);
        pp->timer = 2;
        pp->state = 2;
        return;
    case 2:                                                       /* $82:CF8A */
        if (--pp->timer) return;
        pp->timer = 2;
        pp->state = 4;
        pp->sub = 2;
        if (!(data8(0x820000u | pp->record) & 0x80)) {
            pp->shown = pp->now;
            if (!pp->shown) { pp->sub = 0; pp->obj = 0; }
        }
        panel_bar(pp, d);
        panel_blink(pp, d, tick);
        return;
    case 4:                                                       /* $82:CFB3 */
        panel_blink(pp, d, tick);
        if (--pp->timer) return;
        pp->timer = 0x3C;
        pp->busy = 1;
        pp->state = 6;
        return;
    default:                                                      /* $82:CFC9 */
        if (--pp->timer) { panel_blink(pp, d, tick); return; }
        if (!boss) { panel_clear(d); pp->obj = 0; pp->drawn = 1; pp->face = 1; pp->name = 0; }
        pp->state = 0;
        pp->busy = 0;
        return;
    }
}

void hud_panel_frame(HudPanel *pp, HudMap *h, int index, int active, uint16_t held, uint16_t boss,
                     uint8_t tick, HudObjGet get)
{
    PanelDst d;
    dst2(&d, h, index);
    panel_frame(pp, &d, active, held, boss, tick, get);
}

/* ---- the 3-player layout ---- */

const uint8_t hud3_panel_col[3] = { 1, 20, 34 };

static void dst3(PanelDst *d, HudMap3 *h, int k)
{
    int r;
    for (r = 0; r < HUD_ROWS; r++) d->r[r] = &h->w[r][hud3_panel_col[k]];
    d->index = 0;                                                 /* player 1's tiles and palettes */
}

/* a cell of panel k given by player 1's buffer offset in FF2's tables */
static uint16_t *at3(HudMap3 *h, int k, uint16_t byte_off)
{
    return &h->w[byte_off >> 6][hud3_panel_col[k] + ((byte_off >> 1) & 31) - 1];
}

static void copy_panel(HudMap3 *h, int k, const uint16_t *tmpl)
{
    int r, c;
    for (r = 0; r < HUD_ROWS; r++)
        for (c = 0; c < HUD3_PANEL_COLS; c++) h->w[r][hud3_panel_col[k] + c] = tmpl[r * HUD_COLS + 1 + c];
}

void hud3_panel_clear(HudMap3 *h, int k)
{
    PanelDst d;
    dst3(&d, h, k);
    panel_clear(&d);
}

void hud3_panel_restore(HudMap3 *h, int k, const uint16_t template_words[HUD_ROWS * HUD_COLS])
{
    copy_panel(h, k, template_words);
    hud3_panel_clear(h, k);
}

void hud3_init(HudMap3 *h, const uint16_t template_words[HUD_ROWS * HUD_COLS])
{
    int r, c, k;
    for (r = 0; r < HUD_ROWS; r++) {
        for (c = 0; c < HUD3_COLS; c++) h->w[r][c] = template_words[r * HUD_COLS];   /* the template's blank (column 0) */
        for (c = 0; c < 4; c++) h->w[r][HUD3_TIME_COL + c] = template_words[r * HUD_COLS + 14 + c];
    }
    for (k = 0; k < 3; k++) hud3_panel_restore(h, k, template_words);
}

void hud3_bar(HudMap3 *h, int k, const PlayerObj *p)             /* $82:CB93 for player 1 */
{
    uint8_t t[9];
    uint16_t *q = at3(h, k, data8(0x82EA37u)), attr = (uint16_t)((0x0C << 2) << 8);
    int i;
    bar_tiles(p->health_max, p->health, t);
    for (i = 8; i >= 0; i--) *q-- = (uint16_t)(attr | t[i]);
}

void hud3_lives(HudMap3 *h, int k, const PlayerObj *p)           /* $82:CC98 */
{
    uint16_t *q = at3(h, k, data8(0x82EA47u));
    uint8_t tens = (uint8_t)(p->lives >> 4);
    q[0] = (uint16_t)(0x2800 | (uint8_t)((tens ? tens : 0x48) + 0x30));
    q[1] = (uint16_t)(0x2800 | ((p->lives & 0x0F) + 0x30));
}

void hud3_score(HudMap3 *h, int k, const PlayerObj *p)           /* $82:CC31 */
{
    uint32_t s = ((uint32_t)(p->score & 0x0FFF) << 16) | p->score_lo;
    uint16_t *q = at3(h, k, data8(0x82EA45u));
    int i, lead = 1;
    for (i = 6; i >= 0; i--) {
        uint8_t d = (uint8_t)((s >> (i * 4)) & 0x0F);
        if (d || i == 0) lead = 0;
        *q++ = (uint16_t)(0x2000 | (lead ? 0x20 : 0x30 + d));
    }
}

/* a big clock digit ($82:C94F's tiles): 2 x 2 cells from row r, column c */
static void big_digit(uint16_t *r0, uint16_t *r1, uint8_t d)
{
    uint16_t t = (uint16_t)((0x1200 | data8(0x82E967u + d)) << 1);
    r0[0] = t; r0[1] = (uint16_t)(t + 1);
    r1[0] = (uint16_t)(t + 0x10); r1[1] = (uint16_t)(t + 0x11);
}

void hud_big_digit(uint8_t d, uint16_t w[4])
{
    big_digit(&w[0], &w[2], d);
}

void hud3_clock(HudMap3 *h, uint8_t time)                        /* $82:C94F at FF2 columns 14-17 */
{
    big_digit(&h->w[2][HUD3_TIME_COL], &h->w[3][HUD3_TIME_COL], (uint8_t)(time >> 4));
    big_digit(&h->w[2][HUD3_TIME_COL + 2], &h->w[3][HUD3_TIME_COL + 2], (uint8_t)(time & 0x0F));
}

/* $82:D060's five digits of a bonus tally (3 BCD bytes, low byte first): for $201F = 4 down to 0,
 * $82:D0B5 takes the high nibble of the byte when $201F is odd, else the low nibble and moves to
 * the byte below; the first byte is the top one */
static uint8_t tally_digit(const uint8_t t[3], int i)
{
    static const uint8_t byte_of[5] = { 2, 1, 1, 0, 0 };
    uint8_t b = t[byte_of[i]];
    return (uint8_t)(i & 1 ? b >> 4 : b & 0x0F);
}

/* $82:C96F with $D865 = $1C: big digit d at a cell */
static void car_digit(uint16_t *r0, uint16_t *r1, uint8_t d)
{
    uint16_t t = (uint16_t)((0x1C00 | data8(0x82E967u + d)) << 1);
    r0[0] = t; r0[1] = (uint16_t)(t + 1);
    r1[0] = (uint16_t)(t + 0x10); r1[1] = (uint16_t)(t + 0x11);
}

void hud_car_digits(HudMap *h, int slot, const uint8_t t[3])
{
    uint16_t pos;
    int i;
    if ((unsigned)slot > 1) return;                               /* $82:F907 holds two offsets */
    pos = data8(0x82F907u + slot);
    for (i = 0; i < 5; i++, pos = (uint16_t)(pos + 4))
        car_digit(at(h, pos), at(h, (uint16_t)(pos + 0x40)), tally_digit(t, i));
}

void hud3_car_digits(HudMap3 *h, int k, const uint8_t t[3])
{
    uint16_t *r0 = at3(h, k, data8(0x82F907u)), *r1 = r0 + HUD3_COLS;   /* player 1's offset in panel k */
    int i;
    for (i = 0; i < 5; i++, r0 += 2, r1 += 2) car_digit(r0, r1, tally_digit(t, i));
}

uint8_t hud_car_digit(const uint8_t t[3], int i) { return tally_digit(t, i); }

void hud3_frame(HudMap3 *h, const PlayerObj *const pl[3], uint8_t time)
{
    int k;
    for (k = 0; k < 3; k++) {
        const PlayerObj *p = pl[k];
        if (!p || !(p->flags & 0x80)) continue;
        hud3_bar(h, k, p);
        hud3_lives(h, k, p);
        hud3_score(h, k, p);
    }
    hud3_clock(h, time);
}

void hud3_panel_name(HudMap3 *h, int k, uint16_t record)
{
    PanelDst d;
    dst3(&d, h, k);
    panel_name(&d, record);
}

void hud3_panel_bar(HudMap3 *h, int k, uint16_t max, uint16_t health)
{
    PanelDst d;
    dst3(&d, h, k);
    panel_bar_cells(&d, max, health);
}

void hud3_panel_frame(HudPanel *pp, HudMap3 *h, int k, int active, uint16_t held, uint16_t boss,
                      uint8_t tick, HudObjGet get)
{
    PanelDst d;
    dst3(&d, h, k);
    panel_frame(pp, &d, active, held, boss, tick, get);
}

/* the shell's messages: FF2's HUD font (ASCII tiles), palette 2 as "TIME" */
static void text(uint16_t *q, const char *s)
{
    while (*s) *q++ = (uint16_t)(0x2800 | (uint8_t)*s++);
}

void hud_message_cells(uint16_t out[HUD_ROWS][HUD3_PANEL_COLS], int msg, int digit)
{
    int r, c;
    for (r = 0; r < HUD_ROWS; r++)
        for (c = 0; c < HUD3_PANEL_COLS; c++) out[r][c] = 0x2020;
    switch (msg) {
    case HUD_MSG_INSERT_COIN: text(&out[1][1], "INSERT COIN"); break;
    case HUD_MSG_PUSH_START: text(&out[1][1], "PUSH START"); break;
    case HUD_MSG_FREE_PLAY: text(&out[1][1], "PUSH START"); text(&out[2][2], "FREE PLAY"); break;
    case HUD_MSG_GAME_OVER: text(&out[1][2], "GAME OVER"); break;
    case HUD_MSG_CONTINUE:                                        /* 10 .. 0 ($82:A4AE: BCD from $10) */
        text(&out[1][0], "CONTINUE");
        if (digit >= 10) {
            big_digit(&out[1][9], &out[2][9], (uint8_t)(digit / 10));
            big_digit(&out[1][11], &out[2][11], (uint8_t)(digit % 10));
        } else big_digit(&out[1][10], &out[2][10], (uint8_t)digit);
        break;
    case HUD_MSG_SELECT:                                          /* the character's name and portrait (player 1's words) */
        for (c = 0; c < 4; c++) out[0][c] = (uint16_t)(0x2804 + c);
        out[1][0] = 0x6C11; out[1][1] = 0x6C10; out[2][0] = 0x6C13; out[2][1] = 0x6C12;
        text(&out[1][3], "SELECT");
        big_digit(&out[1][10], &out[2][10], (uint8_t)digit);
        break;
    }
}

void hud3_message(HudMap3 *h, int k, int msg, int digit)
{
    uint16_t m[HUD_ROWS][HUD3_PANEL_COLS];
    int r, c;
    hud_message_cells(m, msg, digit);
    for (r = 0; r < HUD_ROWS; r++)
        for (c = 0; c < HUD3_PANEL_COLS; c++) h->w[r][hud3_panel_col[k] + c] = m[r][c];
}
