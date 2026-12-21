/*
 * The coin-op shell (shell.h; rules modelled on arcade Final Fight, DIP sheet
 * in docs/arcade_hw.md).
 */
#include "shell.h"
#include "hw_inputs.h"

/* Coin A / Coin B switch value (Off = 1, as MAME's ffight lists it) ->
 * coins and credits */
static const uint8_t coin_coins[8] = { 4, 3, 2, 1, 1, 1, 1, 1 };
static const uint8_t coin_credits[8] = { 1, 1, 1, 6, 4, 3, 2, 1 };
/* Lives (C1-2) switch value -> lives */
static const uint8_t lives_of[4] = { 1, 4, 3, 2 };
/* Bonus Life (B6-7) switch value -> extend rule (shell.h) */
static const uint8_t extend_of[4] = { 0, 3, 2, 1 };

/* Final Fight's factory settings as switch positions (On = 1: B1, B2, B4,
 * C6, C7). The banks are taken relative to them, so every switch Off reads
 * as the factory settings (Normal difficulties, 1 coin 1 credit, 2 lives,
 * 100k, demo sounds, continues, 2 players); the decode below is Final Fight's
 * sheet with C5 as Players. */
static const uint8_t dsw_factory[3] = { 0x00, 0x0B, 0x60 };

void shell_read_dips(ShellDips *d, const uint8_t dsw[3])
{
    uint8_t a = (uint8_t)~(dsw[0] ^ dsw_factory[0]), b = (uint8_t)~(dsw[1] ^ dsw_factory[1]),
            c = (uint8_t)~(dsw[2] ^ dsw_factory[2]);   /* Final Fight's switch values, Off = 1 */
    d->coins_a = coin_coins[a & 7];
    d->credits_a = coin_credits[a & 7];
    d->coins_b = coin_coins[(a >> 3) & 7];
    d->credits_b = coin_credits[(a >> 3) & 7];
    d->two_to_start = (uint8_t)!(a & 0x40);
    d->infinite_time = (uint8_t)!(a & 0x80);
    d->difficulty = (uint8_t)(7 - (b & 7));
    d->difficulty2 = (uint8_t)(3 - ((b >> 3) & 3));
    d->extend = extend_of[(b >> 5) & 3];
    d->friendly_fire = (uint8_t)((b >> 7) & 1);
    d->lives = lives_of[c & 3];
    d->free_play = (uint8_t)!(c & 0x04);
    d->freeze = (uint8_t)!(c & 0x08);
    d->two_players = (uint8_t)!!(c & 0x10);   /* C5 Off: the 2-player cabinet */
    d->demo_sounds = (uint8_t)!(c & 0x20);
    d->allow_continue = (uint8_t)!(c & 0x40);
    d->test = (uint8_t)!(c & 0x80);
}

/* the power-on table: 50,000 down to 10,000 (BCD) */
static const uint8_t table_score0[SHELL_TABLE] = { 0x05, 0x04, 0x03, 0x02, 0x01 };   /* x 10,000 */
static const char table_name[SHELL_TABLE][3] = { { 'C', 'A', 'P' }, { 'H', 'A', 'G' }, { 'C', 'R', 'L' }, { 'M', 'A', 'K' }, { 'F', '.', 'F' } };
static const uint8_t table_look[SHELL_TABLE] = { 0x10, 0x10, 0x20, 0x00, 0x10 };

static uint8_t letter_of(char c)
{
    return (uint8_t)(c >= 'A' && c <= 'Z' ? c - 'A' : c == '.' ? 26 : 27);
}

void shell_init(Shell *sh, const uint8_t dsw[3])
{
    uint8_t *b = (uint8_t *)sh;
    unsigned i, j;
    for (i = 0; i < sizeof *sh; i++) b[i] = 0;
    shell_read_dips(&sh->dip, dsw);
    for (i = 0; i < SHELL_TABLE; i++) {
        sh->table.row[i].score[1] = table_score0[i];
        for (j = 0; j < 3; j++) sh->table.row[i].name[j] = letter_of(table_name[i][j]);
        sh->table.row[i].look = table_look[i];
    }
}

uint32_t shell_table_score(const Shell *sh, int row)
{
    const uint8_t *b = sh->table.row[row].score;
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

/* BCD a + b (seven digits; saturates at 9999999) */
static uint32_t bcd_add(uint32_t a, uint32_t b)
{
    uint32_t r = 0;
    unsigned carry = 0, i;
    for (i = 0; i < 28; i += 4) {
        unsigned d = (unsigned)((a >> i) & 15) + (unsigned)((b >> i) & 15) + carry;
        carry = d >= 10;
        if (carry) d -= 10;
        r |= (uint32_t)d << i;
    }
    return carry ? 0x9999999UL : r;
}

static uint32_t first_extend(uint8_t rule)
{
    return rule == 0 ? 0 : rule == 2 ? 0x200000UL : 0x100000UL;
}

static void add_credits(Shell *sh, uint8_t n)
{
    uint8_t c = (uint8_t)(sh->credits + n);
    sh->credits = c > SHELL_CREDITS_MAX ? SHELL_CREDITS_MAX : c;
}

/* A coin's counter pulse: on for SHELL_CTR_ON frames, then off for SHELL_CTR_OFF before the next coin's, so an
 * electromechanical meter gets about 100 ms whatever the coins' rate (coins that come faster wait their turn). */
#define SHELL_CTR_ON 6
#define SHELL_CTR_OFF 6
static void counters(Shell *sh)
{
    int k;
    sh->counter_pulse = 0;
    for (k = 0; k < 2; k++) {
        if (!sh->ctr_t[k] && sh->ctr_pend[k]) { sh->ctr_pend[k]--; sh->ctr_t[k] = SHELL_CTR_ON + SHELL_CTR_OFF; }
        if (!sh->ctr_t[k]) continue;
        if (sh->ctr_t[k] > SHELL_CTR_OFF) sh->counter_pulse |= (uint8_t)(1 << k);
        sh->ctr_t[k]--;
    }
}

static void coins(Shell *sh, const ShellInput *in)
{
    uint8_t now = (uint8_t)(in->coin & ~sh->prev_coin);
    int k;
    sh->prev_coin = in->coin;
    for (k = 0; k < 3; k++) {
        uint8_t need, give;
        if (!(now & (1 << k))) continue;
        if (k < 2 && sh->ctr_pend[k] < 255) sh->ctr_pend[k]++;
        need = k == 1 ? sh->dip.coins_b : sh->dip.coins_a;
        give = k == 1 ? sh->dip.credits_b : sh->dip.credits_a;
        if (++sh->coin_acc[k] >= need) { sh->coin_acc[k] = 0; add_credits(sh, give); }
    }
    if (in->service && !sh->prev_service) add_credits(sh, 1);
    sh->prev_service = in->service;
    counters(sh);
}

/* take `cost` credits (free play: nothing); 0 when there are not enough */
static int pay(Shell *sh, uint8_t cost)
{
    if (sh->dip.free_play) return 1;
    if (sh->credits < cost) return 0;
    sh->credits = (uint8_t)(sh->credits - cost);
    return 1;
}

/* the variants other players on chr hold (picked, playing or counting down) */
static uint8_t variants_used(const Shell *sh, int k, uint8_t chr)
{
    uint8_t used = 0;
    int j;
    for (j = 0; j < SHELL_PLAYERS; j++) {
        const ShellPlayer *q = &sh->p[j];
        if (j == k || q->character != chr) continue;
        if (q->state == SH_PLAYING || q->state == SH_CONTINUE || (q->state == SH_SELECT && q->sel.done))
            used |= (uint8_t)(1 << q->variant);
    }
    return used;
}

static void picked(Shell *sh, int k)
{
    ShellPlayer *p = &sh->p[k];
    p->character = p->sel.chr;
    p->variant = (uint8_t)select_variant(variants_used(sh, k, p->character));
    p->sel.variant = p->variant;
}

static void enter_play(Shell *sh, int k, const ShellEngine *eng)
{
    ShellPlayer *p = &sh->p[k];
    p->state = SH_PLAYING;
    p->seen = 0;
    sh->entered |= (uint8_t)(1 << k);
    if (p->cont_paid) {
        p->cont_paid = 0;
        eng->cont(eng->ctx, k, p->character, p->variant, sh->dip.lives);
    } else {
        p->extends = 0;
        p->next_extend = first_extend(sh->dip.extend);
        eng->join(eng->ctx, k, p->character, p->variant, sh->dip.lives);
    }
}

static void begin_select(Shell *sh, int k, uint8_t chr)
{
    ShellPlayer *p = &sh->p[k];
    p->state = SH_SELECT;
    p->character = chr;
    select_begin(&p->sel, chr);
    p->count = p->cont_paid ? SHELL_CONT_SELECT : SELECT_PANEL_TIME;
    p->timer = SHELL_CONTINUE_TICK;
}

static void count_from(ShellPlayer *p)
{
    p->count = SHELL_CONTINUE_FROM;
    p->timer = SHELL_CONTINUE_FIRST;
}

int shell_lone_player(const Shell *sh)
{
    switch (sh->entered) {
    case 1: return 0;
    case 2: return 1;
    case 4: return 2;
    default: return -1;
    }
}

void shell_counts_restart(Shell *sh)
{
    int k;
    for (k = 0; k < SHELL_PLAYERS; k++)
        if (sh->p[k].state == SH_CONTINUE) count_from(&sh->p[k]);
}

static void out_of_play(Shell *sh, int k, const ShellEngine *eng)
{
    ShellPlayer *p = &sh->p[k];
    p->state = SH_GAME_OVER;
    p->timer = SHELL_GAME_OVER_TIME;
    eng->leave(eng->ctx, k);
}

static void player_frame(Shell *sh, int k, const ShellInput *in, const ShellEngineState *es, const ShellEngine *eng)
{
    ShellPlayer *p = &sh->p[k];
    uint8_t start = (uint8_t)((in->start & ~sh->prev_start) >> k & 1);
    uint8_t pressed = (uint8_t)(in->pad[k] & ~sh->prev_pad[k]);
    switch (p->state) {
    case SH_IDLE:
    case SH_GAME_OVER:
        if (p->state == SH_GAME_OVER && --p->timer == 0) p->state = SH_IDLE;
        if ((sh->hold & 2) && sh->mode == SHM_GAME) {           /* FF2: no join in a cut-scene ($82:A35E): */
            if (start && (sh->dip.free_play || sh->credits >= (sh->dip.two_to_start ? 2 : 1)))
                p->join_pend = 1;                                 /* a Start with a credit is kept for the hold's end */
            return;
        }
        if (p->join_pend) {                                       /* in play again with the HUD shown: the kept join's */
            if ((sh->hold & 4) && sh->mode == SHM_GAME) return;   /* in-panel select, as a Start in play */
            p->join_pend = 0;
            if (sh->mode == SHM_GAME) start = 1;
        }
        if (!start || !pay(sh, sh->dip.two_to_start ? 2 : 1)) return;
        if (sh->mode == SHM_ATTRACT) {
            int j;
            for (j = 0; j < SHELL_PLAYERS; j++) sh->best[j] = 0;   /* a new game */
            sh->entered = 0;
            sh->mode = SHM_SELECT;
            sh->select_count = SELECT_TIME;
            sh->select_tick = SHELL_CONTINUE_TICK;
        }
        begin_select(sh, k, select_order[k]);         /* players 1-3 start on Haggar, Maki, Carlos */
        return;
    case SH_SELECT:
        if (p->sel.done) return;                                  /* waits for the full screen to end */
        if (select_input(&p->sel, pressed, start || (pressed & HW_PAD_BUTTON1))) picked(sh, k);
        else if (sh->mode == SHM_GAME && --p->timer == 0) {     /* a running game's join: its own clock */
            p->timer = SHELL_CONTINUE_TICK;
            if (p->count) p->count--;
            else { select_force(&p->sel); picked(sh, k); }
        }
        if (p->sel.done && sh->mode == SHM_GAME) enter_play(sh, k, eng);
        return;
    case SH_PLAYING:
        if (es->in_play[k]) {
            p->seen = 1;
            if (es->score[k] > sh->best[k]) sh->best[k] = es->score[k];   /* for the table at the game's end */
            sh->best_look[k] = (uint8_t)(p->character << 4 | p->variant);
            if (p->next_extend && es->score[k] >= p->next_extend) {
                eng->add_life(eng->ctx, k);
                p->extends++;
                p->next_extend = sh->dip.extend == 3 ? bcd_add(p->next_extend, 0x200000UL) : 0;
            }
            return;
        }
        if (!p->seen) return;                                     /* not in the engine's slot yet */
        if (!sh->dip.allow_continue) { out_of_play(sh, k, eng); return; }
        p->state = SH_CONTINUE;
        count_from(p);
        return;
    case SH_CONTINUE:
        if (sh->hold & 1) return;
        if ((start || (pressed & (HW_PAD_BUTTON1 | HW_PAD_BUTTON2))) && pay(sh, 1)) {   /* FF2: B, Y, A, X, Start */
            p->cont_paid = 1;
            begin_select(sh, k, p->character);
            return;
        }
        if (--p->timer) return;
        p->timer = SHELL_CONTINUE_TICK;
        if (p->count) p->count--;
        else out_of_play(sh, k, eng);
        return;
    }
}

/* a running game's frame in which nothing but the pads moves and no player
 * has anything to do (idle without a start, a pick made, playing with the
 * next extend not reached, out of play before being seen): only the pads are
 * kept; 1 when it is one */
static int quiet(Shell *sh, const ShellInput *in, const ShellEngineState *es)
{
    int k, busy = 0;
    if (sh->mode != SHM_GAME || !sh->dsw_valid || sh->counter_pulse || sh->ctr_t[0] || sh->ctr_t[1] || in->coin != sh->prev_coin ||
        in->start != sh->prev_start || in->service != sh->prev_service || in->dsw[0] != sh->dsw_seen[0] ||
        in->dsw[1] != sh->dsw_seen[1] || in->dsw[2] != sh->dsw_seen[2])
        return 0;
    for (k = 0; k < SHELL_PLAYERS; k++) {
        const ShellPlayer *p = &sh->p[k];
        switch (p->state) {
        case SH_IDLE: if (p->join_pend) return 0; continue;
        case SH_SELECT: if (!p->sel.done) return 0; break;
        case SH_PLAYING:
            if (es->in_play[k] ? !p->seen || (p->next_extend && es->score[k] >= p->next_extend) : p->seen) return 0;
            break;
        default: return 0;
        }
        busy = 1;
    }
    if (!busy) return 0;
    for (k = 0; k < SHELL_PLAYERS; k++) sh->prev_pad[k] = in->pad[k];
    return 1;
}

static void entry_frame(Shell *sh, const ShellInput *in);

/* player 3's byte is read from the C-board ($800176), which may have no
 * harness or a floating input: a pad no joystick can give (up with down, or
 * left with right) is taken as no player 3 at all that frame: its pad, coin 3
 * and Start 3 read released */
static int pad_impossible(uint8_t pad)
{
    return (pad & (HW_PAD_UP | HW_PAD_DOWN)) == (HW_PAD_UP | HW_PAD_DOWN) ||
           (pad & (HW_PAD_LEFT | HW_PAD_RIGHT)) == (HW_PAD_LEFT | HW_PAD_RIGHT);
}

int shell_frame(Shell *sh, const ShellInput *in, const ShellEngineState *es, const ShellEngine *eng)
{
    int k, busy;
    ShellInput guarded;
    if (pad_impossible(in->pad[2]) || !(in->dsw[2] & 0x10)) {  /* (C5 Off: the 2-player cabinet, no player 3) */
        guarded.coin = in->coin;                                  /* (field by field: a struct copy of these 9 bytes */
        guarded.service = in->service;                            /* is made of long moves, an address error at an */
        guarded.start = in->start;                                /* odd address on the 68000) */
        guarded.pad[0] = in->pad[0];
        guarded.pad[1] = in->pad[1];
        guarded.dsw[0] = in->dsw[0];
        guarded.dsw[1] = in->dsw[1];
        guarded.dsw[2] = in->dsw[2];
        guarded.pad[2] = 0;
        guarded.coin &= (uint8_t)~4;
        guarded.start &= (uint8_t)~4;
        in = &guarded;
    }
    if (quiet(sh, in, es)) return 1;
    if (in->dsw[0] != sh->dsw_seen[0] || in->dsw[1] != sh->dsw_seen[1] || in->dsw[2] != sh->dsw_seen[2] || !sh->dsw_valid) {
        shell_read_dips(&sh->dip, in->dsw);                       /* decoded again only when a switch moved */
        for (k = 0; k < 3; k++) sh->dsw_seen[k] = in->dsw[k];
        sh->dsw_valid = 1;
    }
    coins(sh, in);
    if (sh->mode == SHM_ENTRY) {                                  /* coins count; starts wait for the attract */
        entry_frame(sh, in);
        sh->prev_start = in->start;
        for (k = 0; k < SHELL_PLAYERS; k++) sh->prev_pad[k] = in->pad[k];
        return 0;
    }
    for (k = 0; k < SHELL_PLAYERS; k++) player_frame(sh, k, in, es, eng);
    sh->prev_start = in->start;
    for (k = 0; k < SHELL_PLAYERS; k++) sh->prev_pad[k] = in->pad[k];
    if (sh->mode == SHM_SELECT) {                                 /* the full screen's clock */
        int all = 1;
        for (k = 0; k < SHELL_PLAYERS; k++)
            if (sh->p[k].state == SH_SELECT && !sh->p[k].sel.done) all = 0;
        if (!all && --sh->select_tick == 0) {
            sh->select_tick = SHELL_CONTINUE_TICK;
            if (sh->select_count) sh->select_count--;
            else all = 1;
        }
        if (all) {
            for (k = 0; k < SHELL_PLAYERS; k++)
                if (sh->p[k].state == SH_SELECT && !sh->p[k].sel.done) { select_force(&sh->p[k].sel); picked(sh, k); }
            sh->mode = SHM_GAME;
            eng->game_start(eng->ctx);
            for (k = 0; k < SHELL_PLAYERS; k++)
                if (sh->p[k].state == SH_SELECT) enter_play(sh, k, eng);
        }
        return 0;
    }
    if (sh->mode != SHM_GAME) return 0;
    for (k = 0, busy = 0; k < SHELL_PLAYERS; k++) {
        uint8_t s = sh->p[k].state;
        if (s == SH_SELECT || s == SH_PLAYING || s == SH_CONTINUE) busy = 1;
    }
    if (!busy) {
        sh->mode = SHM_ATTRACT;
        eng->game_over(eng->ctx);
    }
    return 0;
}

void shell_game_end(Shell *sh)
{
    ShellTable *t = &sh->table;
    int k, i, j, any = 0;
    if (sh->mode != SHM_ATTRACT && sh->mode != SHM_GAME) return;  /* a new game's select already */
    for (k = 0; k < SHELL_PLAYERS; k++) {
        sh->entry[k].active = 0;
        sh->entry[k].pos = 0;
        sh->entry[k].held = 0;
        sh->entry[k].row = -1;
        sh->p[k].state = SH_IDLE;
        sh->p[k].join_pend = 0;
    }
    for (;;) {                                                    /* the best score not yet placed first */
        int who = -1;
        for (k = 0; k < SHELL_PLAYERS; k++)
            if (!sh->entry[k].active && sh->best[k] > shell_table_score(sh, SHELL_TABLE - 1) &&
                (who < 0 || sh->best[k] > sh->best[who]))
                who = k;
        if (who < 0) break;
        for (i = 0; i < SHELL_TABLE - 1 && shell_table_score(sh, i) >= sh->best[who]; i++) ;   /* below equal scores */
        for (j = SHELL_TABLE - 1; j > i; j--) t->row[j] = t->row[j - 1];
        for (k = 0; k < SHELL_PLAYERS; k++)                       /* rows pushed down */
            if (sh->entry[k].active && sh->entry[k].row >= i) sh->entry[k].row++;
        t->row[i].score[0] = (uint8_t)(sh->best[who] >> 24);
        t->row[i].score[1] = (uint8_t)(sh->best[who] >> 16);
        t->row[i].score[2] = (uint8_t)(sh->best[who] >> 8);
        t->row[i].score[3] = (uint8_t)sh->best[who];
        t->row[i].name[0] = 0;                                    /* 'A', the rest blank */
        t->row[i].name[1] = t->row[i].name[2] = 27;
        t->row[i].look = sh->best_look[who];
        sh->entry[who].active = 1;
        sh->entry[who].row = (int8_t)i;
        any = 1;
    }
    for (k = 0; k < SHELL_PLAYERS; k++)                           /* one pushed off the table enters nothing */
        if (sh->entry[k].active && sh->entry[k].row >= SHELL_TABLE) { sh->entry[k].active = 0; sh->entry[k].row = -1; }
    for (k = 0; k < SHELL_PLAYERS; k++) sh->best[k] = 0;
    sh->hold = 0;
    if (!any) { sh->mode = SHM_ATTRACT; return; }
    sh->mode = SHM_ENTRY;
    sh->entry_count = SHELL_ENTRY_TIME;
    sh->entry_tick = SHELL_CONTINUE_TICK;
}

int shell_entry_row(const Shell *sh, int k)
{
    return sh->entry[k].active ? sh->entry[k].row : -1;
}

/* SHM_ENTRY: up / down choose the letter (held: again after 16 frames, then every 6), button 1
 * takes it, button 2 goes back a letter; the third letter taken, or the clock out, ends it */
static void entry_frame(Shell *sh, const ShellInput *in)
{
    int k, left = 0;
    for (k = 0; k < SHELL_PLAYERS; k++) {
        ShellEntry *e = &sh->entry[k];
        uint8_t pressed = (uint8_t)(in->pad[k] & ~sh->prev_pad[k]), dir = (uint8_t)(in->pad[k] & (HW_PAD_UP | HW_PAD_DOWN));
        uint8_t *name;
        if (!e->active || e->pos >= 3) continue;
        name = sh->table.row[e->row].name;
        if (dir) {
            uint8_t step = 0;
            e->held++;
            if (e->held == 1) step = 1;
            else if (e->held >= 16) { step = 1; e->held = 10; }  /* again after 16 frames, then every 6 */
            if (step) {
                uint8_t v = name[e->pos];
                name[e->pos] = (uint8_t)(dir & HW_PAD_UP ? (v + 1 == SHELL_LETTERS ? 0 : v + 1) : (v ? v - 1 : SHELL_LETTERS - 1));
            }
        } else e->held = 0;
        if (pressed & HW_PAD_BUTTON1) {
            e->pos++;
            if (e->pos < 3 && name[e->pos] == 27) name[e->pos] = name[e->pos - 1];   /* the next letter starts at this one */
        } else if ((pressed & HW_PAD_BUTTON2) && e->pos) {
            name[e->pos] = 27;
            e->pos--;
        }
        if (e->pos < 3) left = 1;
    }
    if (left && --sh->entry_tick == 0) {
        sh->entry_tick = SHELL_CONTINUE_TICK;
        if (sh->entry_count) sh->entry_count--;
        else left = 0;
    }
    if (left) return;
    for (k = 0; k < SHELL_PLAYERS; k++) { sh->entry[k].active = 0; sh->entry[k].row = -1; }
    sh->mode = SHM_ATTRACT;
}

int shell_panel_text(const Shell *sh, int k)
{
    switch (sh->p[k].state) {
    case SH_SELECT: return SHT_SELECT;
    case SH_CONTINUE: return SHT_CONTINUE;
    case SH_GAME_OVER: return SHT_GAME_OVER;
    case SH_PLAYING: return SHT_NONE;
    }
    if (sh->dip.free_play) return SHT_FREE_PLAY;
    return sh->credits >= (sh->dip.two_to_start ? 2 : 1) ? SHT_PUSH_START : SHT_INSERT_COIN;
}

int shell_hud_layout(const Shell *sh, int8_t slot[SHELL_PLAYERS])
{
    int k, n = 0;
    for (k = 0; k < SHELL_PLAYERS; k++) slot[k] = -1;
    for (k = 0; k < SHELL_PLAYERS; k++)
        if (sh->p[k].state != SH_IDLE) slot[k] = (int8_t)n++;
    if (n == SHELL_PLAYERS) return 3;
    for (k = 0; k < SHELL_PLAYERS && n < 2; k++)                  /* idle players' messages in the slots left */
        if (slot[k] < 0) slot[k] = (int8_t)n++;
    return 2;
}
