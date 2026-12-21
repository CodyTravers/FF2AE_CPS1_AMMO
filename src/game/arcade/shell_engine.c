/*
 * The engine's side of the coin-op shell (shell_engine.h).
 */
#include "shell_engine.h"
#include "../engine/area.h"

static void zero(void *p, unsigned n)
{
    uint8_t *b = p;
    while (n--) *b++ = 0;
}

void shell_game_init(ShellGame *g, World *w, PlayerObj *slots[SHELL_PLAYERS])
{
    int k;
    zero(g, sizeof *g);
    g->w = w;
    for (k = 0; k < SHELL_PLAYERS; k++) g->pl[k] = slots[k];
}

/* the ending's version by the game's continues (FF2's $2000: 3 its fullest, 1 its normal one) */
static uint8_t ending_of(uint8_t continues)
{
    return (uint8_t)(continues == 0 ? 3 : continues == 1 ? 2 : 1);
}

void shell_game_difficulty(const Shell *sh, World *w)
{
    w->level_base = sh->dip.difficulty2;
    w->options = ending_of(0);
    w->lv.add1 = (uint8_t)(sh->dip.difficulty >> 1);
}

static void on_start(void *ctx)
{
    ShellGame *g = ctx;
    int k;
    g->start = 1;
    g->over = g->ended = 0;
    g->cs = CS_OFF;
    g->in_place = 0;
    g->drop = 0;
    g->continues = 0;
    for (k = 0; k < SHELL_PLAYERS; k++) g->joined[k] = g->pending[k] = 0;
}

static void take(ShellGame *g, int k, int chr, int variant, int lives)
{
    if (g->chr[k] != chr || g->variant[k] != variant) g->looks |= (uint8_t)(1 << k);
    g->chr[k] = (uint8_t)chr;
    g->variant[k] = (uint8_t)variant;
    g->lives[k] = (uint8_t)lives;
}

static void on_join(void *ctx, int k, int chr, int variant, int lives)
{
    ShellGame *g = ctx;
    take(g, k, chr, variant, lives);
    g->looks |= (uint8_t)(1 << k);
    if (g->start) { g->joined[k] = 1; return; }                  /* the game's start: area_start takes it in */
    g->pending[k] = 1;
    g->is_cont[k] = 0;
}

static void on_cont(void *ctx, int k, int chr, int variant, int lives)
{
    ShellGame *g = ctx;
    take(g, k, chr, variant, lives);
    g->pending[k] = 1;
    g->is_cont[k] = 1;
    if (g->continues != 255) g->continues++;
    if (!g->ff2_rules) g->w->options = ending_of(g->continues);
}

/* out of the game for good: FF2's not-in-the-game slot ($82:A342: +AB 0,
 * state 0) */
static void on_leave(void *ctx, int k)
{
    ShellGame *g = ctx;
    PlayerObj *p = g->pl[k];
    g->pending[k] = 0;
    if (!(g->pending[0] | g->pending[1] | g->pending[2])) g->drop = 0;
    if (p->flags & 0x80) return;                                  /* still in play: not the shell's call */
    p->fab = 0;
    p->state = 0;
    p->sub = 0;
}

static void on_over(void *ctx)
{
    ShellGame *g = ctx;
    g->ended = 1;
}

static void on_life(void *ctx, int k)
{
    ShellGame *g = ctx;
    PlayerObj *p = g->pl[k];
    if (g->ff2_rules || p->fab < 3) return;
    player_add_life(p);                                           /* $82:A17F */
}

void shell_game_engine(ShellEngine *e, ShellGame *g)
{
    e->ctx = g;
    e->join = on_join;
    e->leave = on_leave;
    e->cont = on_cont;
    e->game_over = on_over;
    e->add_life = on_life;
    e->game_start = on_start;
}

static int in_world(const ShellGame *g, int k)
{
    return k < 2 || g->w->player_count == 3;
}

void shell_game_state(const ShellGame *g, ShellEngineState *es)
{
    int k;
    for (k = 0; k < SHELL_PLAYERS; k++) {
        const PlayerObj *p = g->pl[k];
        int in = in_world(g, k) && p->fab >= 3;
        es->in_play[k] = (uint8_t)in;
        es->score[k] = in ? ((uint32_t)(p->score & 0x0FFF) << 16) | p->score_lo : 0;
    }
}

int shell_game_anyone(const ShellGame *g)
{
    int k;
    for (k = 0; k < SHELL_PLAYERS; k++)
        if (in_world(g, k) && g->pl[k]->fab >= 3) return 1;
    return 0;
}

/* the DIP's lives (the one in play counted) as FF2's +A2 (lives after it,
 * BCD; 0-3 here) and FF2's extends off */
static void lives_in(ShellGame *g, int k)
{
    PlayerObj *p = g->pl[k];
    if (g->ff2_rules) return;
    p->lives = (uint8_t)(g->lives[k] ? g->lives[k] - 1 : 0);
    p->extend_at = 0xFFFF;
    eng_lives_hud(p);
}

void shell_game_started(ShellGame *g)
{
    int k;
    g->start = 0;
    g->w->shell = 1;
    for (k = 0; k < SHELL_PLAYERS; k++)
        if (g->joined[k] && in_world(g, k)) lives_in(g, k);
}

/* a join or a paid continue: into the running area (area.c) */
static void enter(ShellGame *g, int k)
{
    World *w = g->w;
    PlayerObj *p = g->pl[k];
    if (k == 2 && w->player_count != 3) {                         /* the third slot comes into the game */
        zero(&w->player3, sizeof w->player3);
        zero(w->p3_serial, sizeof w->p3_serial);
        w->players[2] = p;
        w->player_count = 3;
    }
    if (!g->is_cont[k]) { p->score = 0; p->score_lo = 0; p->fa3 = 0; }
    p->chr = g->chr[k];
    area_player_join(w, p);
    lives_in(g, k);
    g->pending[k] = 0;
}

int shell_game_runs(const ShellGame *g)
{
    return g->cs == CS_OFF && (shell_game_anyone(g) || g->drop || (g->w->shell & 2) ||
                               (g->w->lv.loop_result == 3 && g->w->lv.loop_phase != AREA_PLAY &&
                                g->w->lv.loop_phase != AREA_STOPPED));
}

/* the continue screen's players (cs_shown, cs_n, cs_order): those counting (SH_CONTINUE) and, with
 * no credits and no free play (FF2: threshold 1 with no credits), those at GAME OVER */
static void cs_players(ShellGame *g, const Shell *sh)
{
    int k, game_over_too = !sh->credits && !sh->dip.free_play;
    g->cs_shown = 0;
    g->cs_n = 0;
    for (k = 0; k < SHELL_PLAYERS; k++) {
        uint8_t s = sh->p[k].state;
        if (s == SH_CONTINUE || (game_over_too && s == SH_GAME_OVER)) {
            g->cs_shown |= (uint8_t)(1 << k);
            g->cs_order[g->cs_n++] = (uint8_t)k;
        }
    }
}

/* every player out in play (FF2 would end the area for its continue screen and start it again
 * after a continue), by damage or by the clock: the screen now, over the area as it stands,
 * when anyone can continue; no game step runs until the pick or the game's end. Nobody counting
 * (counted out, or continues off): the area's end as FF2's */
static void in_place_start(ShellGame *g, const Shell *sh)
{
    World *w = g->w;
    int k;
    if (w->lv.loop_phase != AREA_PLAY || w->lv.loop_result == 3 || g->ff2_rules) return;
    for (k = 0; k < SHELL_PLAYERS; k++)
        if (sh->p[k].state == SH_PLAYING) return;
    for (k = 0; k < SHELL_PLAYERS && sh->p[k].state != SH_CONTINUE; k++) {}
    if (k == SHELL_PLAYERS) return;
    cs_players(g, sh);
    g->in_place = 1;
    g->cs = CS_BUILD;
    g->cs_t = 0;
}

int shell_game_frame(ShellGame *g, Shell *sh)
{
    World *w = g->w;
    int k, anyone;
    uint8_t hold;
    if ((g->pending[0] | g->pending[1] | g->pending[2]) && w->lv.loop_phase == AREA_PLAY && g->cs == CS_OFF) {
        for (k = 0; k < SHELL_PLAYERS; k++)
            if (g->pending[k] && g->pl[k]->fab < 3) enter(g, k);
        g->drop = 0;                                              /* (a continue in place's picks are in) */
    }
    anyone = g->pl[0]->fab >= 3 || g->pl[1]->fab >= 3 || (w->player_count == 3 && g->pl[2]->fab >= 3);
    if (anyone && g->cs == CS_OFF && w->lv.loop_result != 3 && !g->held && w->lv.loop_phase != AREA_SCENE) {   /* play: nothing
                                                                    held, no game over, not the scene between stages */
        if (w->shell != 1 || sh->hold) {                          /* (the slow path below set them otherwise) */
            w->shell = 1;
            sh->hold = (uint8_t)(w->lv.loop_phase != AREA_PLAY ? 4 : 0);   /* a kept join waits for the HUD (play) */
        }
    } else {
        int busy = anyone;
        for (k = 0; k < SHELL_PLAYERS && !busy; k++)
            if (g->pending[k] || sh->p[k].state == SH_SELECT) busy = 1;
        if (!busy && g->cs == CS_OFF) in_place_start(g, sh);
        if (g->in_place) busy = 1;                                /* the area stays as it is under the screen */
        w->shell = (uint8_t)(busy ? 1 : 3);
        if (g->cs == CS_COUNT) hold = 2;                          /* the screen's count: joins held */
        else if (g->cs != CS_OFF || (w->lv.loop_result == 3 && w->lv.loop_phase != AREA_PLAY) ||
                 w->lv.loop_phase == AREA_SCENE) hold = 3;   /* (the scene between stages runs no player: FF2's counts stand) */
        else hold = 0;
        if (w->lv.loop_phase != AREA_PLAY) hold |= 4;            /* the area's fade-in and title card: no HUD yet */
        if (g->held && !(hold & 1)) shell_counts_restart(sh);    /* FF2: sub 8 -> 0, state 2: from 10 again */
        g->held = (uint8_t)(hold & 1);
        sh->hold = hold;
    }
    w->lv.infinite_time = shell_infinite_time(sh);                /* A8: the clock stays (and never times out) */
    if (w->lv.infinite_time) w->lv.time_frames = (uint16_t)(w->lv.time_reload > 1 ? w->lv.time_reload : 2);
    if (!shell_friendly_fire(sh)) {                               /* B8 On: players never hit each other ($AD9C) */
        w->no_friendly_fire = 1;
        g->ff_forced = 1;
    } else if (g->ff_forced) {
        w->no_friendly_fire = 0;
        g->ff_forced = 0;
    }
    return g->cs == CS_OFF && (anyone || g->drop || (w->shell & 2) ||
                               (w->lv.loop_result == 3 && w->lv.loop_phase != AREA_PLAY && w->lv.loop_phase != AREA_STOPPED));
}

/* ---- the continue screen ---- */

int shell_game_stepped(ShellGame *g, Shell *sh)
{
    World *w = g->w;
    int k;
    if (g->cs == CS_OFF && w->lv.loop_phase == AREA_STOPPED && w->lv.loop_result == 4) {
        /* the ending done (game_step's result 4): as the coin-op after its ending, no continue
         * screen; everyone out, the score table's initials, the attract */
        for (k = 0; k < SHELL_PLAYERS; k++) {
            sh->p[k].state = SH_IDLE;
            g->pending[k] = 0;
        }
        sh->mode = SHM_ATTRACT;
        shell_game_end(sh);
        g->over = 1;
        return 0;
    }
    if (g->cs != CS_OFF || w->lv.loop_phase != AREA_STOPPED || w->lv.loop_result != 3) return 0;
    cs_players(g, sh);
    if (!g->cs_n)                                                 /* (FF2 always has one) the GAME OVER players */
        for (k = 0; k < SHELL_PLAYERS; k++)
            if (sh->p[k].state == SH_GAME_OVER) {
                g->cs_shown |= (uint8_t)(1 << k);
                g->cs_order[g->cs_n++] = (uint8_t)k;
            }
    g->cs = CS_BUILD;
    g->cs_t = 0;
    return 1;
}

static int counting(const Shell *sh)
{
    int k;
    for (k = 0; k < SHELL_PLAYERS; k++)
        if (sh->p[k].state == SH_CONTINUE || sh->p[k].state == SH_SELECT) return 1;
    return 0;
}

/* the players whose continue's select is done enter at the area's start
 * (+AB 4 before $80:D699), as FF2's screen leaves them */
static void restart(ShellGame *g)
{
    World *w = g->w;
    int k;
    uint8_t in = 0;
    for (k = 0; k < SHELL_PLAYERS; k++) {
        PlayerObj *p = g->pl[k];
        if (!g->pending[k] || (k == 2 && w->player_count != 3)) continue;
        p->chr = g->chr[k];
        p->fab = 4;
        in |= (uint8_t)(1 << k);
    }
    area_restart(w);
    for (k = 0; k < SHELL_PLAYERS; k++)
        if (in & (1 << k)) { lives_in(g, k); g->pending[k] = 0; }
}

/* the continue in place: the area faded in again as it stood; each player who picked drops in near
 * the camera (enter: area_player_join's respawn, the score kept) once the area is in play
 * (shell_game_frame), the area shown through its fade-in first: FF2's restart ($80:D869, $ADCC = 2,
 * $80:D699) has the players walk on from the left (state $22) in its fade-in's last frames */
static void resume(ShellGame *g)
{
    area_resume(g->w);
    g->drop = 1;
    g->in_place = 0;
}

int shell_screen_frame(ShellGame *g, Shell *sh)
{
    int k;
    g->cs_t++;
    switch (g->cs) {
    case CS_BUILD:
        if (g->cs_t < CS_COUNT_AT) break;
        g->cs = CS_COUNT;
        g->cs_t = 0;
        if (!counting(sh)) g->cs = CS_GREY;                       /* FF2 with no credits: straight to grey */
        break;
    case CS_COUNT:
        for (k = 0; k < SHELL_PLAYERS; k++)
            if (g->pending[k] && g->is_cont[k]) { g->cs = CS_PICKED; g->cs_t = 0; }
        if (g->cs == CS_COUNT && (g->ended || !counting(sh))) { g->cs = CS_GREY; g->cs_t = 0; }
        break;
    case CS_PICKED:
        if (g->cs_t < CS_PICK_TIME) break;
        g->cs = CS_OFF;
        g->cs_t = 0;
        if (g->in_place) resume(g);
        else restart(g);
        break;
    case CS_GREY:
        if (g->cs_t >= CS_GREY_TIME) { g->cs = CS_OVER; g->cs_t = 0; }
        break;
    case CS_OVER:
        if (g->cs_t >= CS_OVER_TIME) { g->cs = CS_FADE; g->cs_t = 0; }
        break;
    case CS_FADE:
        if (g->cs_t >= CS_FADE_TIME) { g->cs = CS_OFF; g->cs_t = 0; g->over = 1; shell_game_end(sh); }
        break;
    }
    return g->cs;
}

static uint32_t mix(uint32_t h, uint32_t v)
{
    h ^= v;
    return h * 16777619UL;
}

uint32_t world_digest(const World *w)
{
    uint32_t h = 2166136261UL;
    int k;
    for (k = 0; k < world_players(w); k++) {
        const PlayerObj *p = w->players[k];
        h = mix(h, p->x); h = mix(h, p->y); h = mix(h, p->health); h = mix(h, p->state);
        h = mix(h, p->sub); h = mix(h, p->lives); h = mix(h, p->score_lo); h = mix(h, p->fab);
    }
    h = mix(h, w->cam_x); h = mix(h, w->cam_y); h = mix(h, w->adc6); h = mix(h, w->lv.loop_phase);
    h = mix(h, w->lv.progress);
    for (k = 0; k < 14; k++) {
        const Enemy *e = w->enemies[k];
        h = mix(h, e->flags); h = mix(h, e->type); h = mix(h, e->x); h = mix(h, e->y); h = mix(h, e->health);
    }
    return h;
}
