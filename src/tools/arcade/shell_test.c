/*
 * PC unit test of the coin-op shell (game/arcade/shell.c, select.c): drives
 * the state machine through coinage, free play, join-in (full select screen
 * and a running game's in-panel select), same-character palette variants,
 * death, the continue countdown, a paid continue, game over, extra lives and
 * the DIP decoding, against a fake engine that logs every callback.
 * usage: tools/arcade/run_shell_test.sh (or build this with the two .c files)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/arcade/shell.h"
#include "../../game/arcade/hw_inputs.h"

static char log_buf[4096];
static int fails, checks;

static void logf_(const char *s) { strncat(log_buf, s, sizeof log_buf - strlen(log_buf) - 1); }
static void e_join(void *c, int p, int ch, int v, int l) { char b[64]; (void)c; sprintf(b, "join%d:%d/%d/%d ", p, ch, v, l); logf_(b); }
static void e_leave(void *c, int p) { char b[32]; (void)c; sprintf(b, "leave%d ", p); logf_(b); }
static void e_cont(void *c, int p, int ch, int v, int l) { char b[64]; (void)c; sprintf(b, "cont%d:%d/%d/%d ", p, ch, v, l); logf_(b); }
static void e_over(void *c) { (void)c; logf_("over "); }
static void e_life(void *c, int p) { char b[32]; (void)c; sprintf(b, "life%d ", p); logf_(b); }
static void e_start(void *c) { (void)c; logf_("start "); }
static const ShellEngine eng = { 0, e_join, e_leave, e_cont, e_over, e_life, e_start };

static Shell sh;
static int8_t slot[SHELL_PLAYERS];
static ShellInput in;
static ShellEngineState es;

#define CHECK(cond, what) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)
#define EXPECT_LOG(s) do { checks++; if (strcmp(log_buf, s)) { fails++; printf("FAIL %s:%d log \"%s\" want \"%s\"\n", __FILE__, __LINE__, log_buf, s); } log_buf[0] = 0; } while (0)

/* the factory settings, as On = 1 bytes: every switch Off (shell.c dsw_factory:
 * Difficulty 1 Normal, 2 Normal, Lives 2, Bonus 100k, Demo Sounds On, Allow
 * Continue Yes, the 2-player cabinet) */
static const uint8_t dsw_default[3] = { 0x00, 0x00, 0x00 };
/* the same with C5 On: the 3-player cabinet */
static const uint8_t dsw_3p[3] = { 0x00, 0x00, 0x10 };

static void frame(void) { shell_frame(&sh, &in, &es, &eng); }
static void frames(int n) { while (n--) frame(); }
/* press a bit of a field for 3 frames, then release for 2 */
static void tap(uint8_t *field, uint8_t bit) { *field |= bit; frames(3); *field &= (uint8_t)~bit; frames(2); }

static void reset(const uint8_t dsw[3])
{
    memset(&in, 0, sizeof in);
    memset(&es, 0, sizeof es);
    memcpy(in.dsw, dsw, 3);
    shell_init(&sh, dsw);
    log_buf[0] = 0;
}

static void test_dips(void)
{
    ShellDips d;
    uint8_t all_on[3] = { 0xFF, 0xFF, 0xFF };
    shell_read_dips(&d, dsw_default);
    CHECK(d.coins_a == 1 && d.credits_a == 1 && d.coins_b == 1 && d.credits_b == 1, "default coinage 1C1C");
    CHECK(d.lives == 2 && d.extend == 1 && d.difficulty == 3 && d.difficulty2 == 1, "default lives 2, 100k, normal");
    CHECK(!d.free_play && !d.infinite_time && d.friendly_fire && d.demo_sounds && d.allow_continue && !d.test,
          "default flags");
    CHECK(d.two_players, "default: 2 players (C5 Off)");
    shell_read_dips(&d, all_on);
    CHECK(d.coins_a == 4 && d.credits_a == 1 && d.coins_b == 4 && d.credits_b == 1, "all On: 4C1C");
    CHECK(d.lives == 1 && d.extend == 0 && d.difficulty == 4 && d.difficulty2 == 2, "all On: 1 life, no extend, medium, hard");
    CHECK(d.free_play && d.infinite_time && !d.friendly_fire && d.two_to_start && d.test && !d.two_players && d.freeze &&
          !d.demo_sounds && !d.allow_continue, "all On: flags");
}

/* coin counter pulses: each coin 6 frames on, 6 off; coins faster than that wait their turn */
static void test_counter_pulse(void)
{
    int i, on = 0, edges = 0, prev = 0;
    reset(dsw_default);
    in.coin = 1; frame(); in.coin = 0;
    CHECK(sh.counter_pulse == 1, "counter 1 on at the coin's frame");
    for (i = 0; i < 5; i++) { frame(); on += sh.counter_pulse & 1; }
    CHECK(on == 5, "counter 1 held 6 frames");
    frame();
    CHECK(sh.counter_pulse == 0, "counter 1 off after 6 frames");
    reset(dsw_default);
    for (i = 0; i < 3; i++) { in.coin = 2; frame(); in.coin = 0; frame(); }       /* three coin 2s in 6 frames */
    for (i = 0; i < 60; i++) { int c = (sh.counter_pulse >> 1) & 1; edges += c && !prev; prev = c; frame(); }
    CHECK(edges == 3 && sh.credits == 3, "three quick coins: three counter 2 pulses");
    CHECK(sh.counter_pulse == 0 && sh.ctr_t[1] == 0 && sh.ctr_pend[1] == 0, "counter 2 idle afterwards");
}

static void test_coinage(void)
{
    uint8_t dsw[3];
    memcpy(dsw, dsw_3p, 3);                                       /* (coin 3: the 3-player cabinet) */
    reset(dsw);
    tap(&in.coin, 1);
    CHECK(sh.credits == 1, "1 coin = 1 credit");
    CHECK(shell_panel_text(&sh, 0) == SHT_PUSH_START, "PUSH START with a credit");
    tap(&in.coin, 4);                                             /* slot 3: Coin A */
    CHECK(sh.credits == 2, "coin 3 at Coin A");
    in.service = 1; frames(3); in.service = 0; frames(1);
    CHECK(sh.credits == 3, "service credit");
    dsw[0] = (uint8_t)~(2 | (6 << 3) | 0xC0);                     /* Coin A 2C1C (2), Coin B 1C2C (6) */
    reset(dsw);
    tap(&in.coin, 1);
    CHECK(sh.credits == 0 && sh.coin_acc[0] == 1, "2C1C: one coin, no credit");
    tap(&in.coin, 1);
    CHECK(sh.credits == 1, "2C1C: two coins, one credit");
    tap(&in.coin, 2);
    CHECK(sh.credits == 3, "Coin B 1C2C");
    in.coin = 1; frames(10); in.coin = 0; frames(1);
    CHECK(sh.credits == 3 && sh.coin_acc[0] == 1, "a held coin counts once");
    for (int i = 0; i < 30; i++) tap(&in.coin, 2);
    CHECK(sh.credits == SHELL_CREDITS_MAX, "credits capped");
    reset(dsw_default);
    CHECK(shell_panel_text(&sh, 2) == SHT_INSERT_COIN, "INSERT COIN without credits");
    CHECK(shell_hud_layout(&sh, slot) == 2 && slot[0] == 0 && slot[1] == 1 && slot[2] == -1, "attract: players 1 and 2's messages");
    tap(&in.start, 1);
    CHECK(sh.mode == SHM_ATTRACT && sh.p[0].state == SH_IDLE, "Start without a credit does nothing");
}

static void test_game(void)
{
    reset(dsw_3p);
    tap(&in.coin, 1); tap(&in.coin, 1);
    tap(&in.start, 1);                                            /* P1 opens the select screen */
    CHECK(sh.mode == SHM_SELECT && sh.p[0].state == SH_SELECT && sh.credits == 1, "P1 start: select screen, a credit paid");
    CHECK(sh.p[0].sel.chr == 1, "P1's cursor starts on Haggar");
    tap(&in.start, 2);                                            /* P2 joins the select screen */
    CHECK(sh.p[1].state == SH_SELECT && sh.p[1].sel.chr == 0 && sh.credits == 0, "P2 joins the screen on Maki");
    tap(&in.pad[1], HW_PAD_LEFT);                                 /* P2 -> Haggar */
    CHECK(sh.p[1].sel.chr == 1, "P2's cursor moves left to Haggar");
    tap(&in.pad[1], HW_PAD_BUTTON1);
    CHECK(sh.p[1].sel.done && sh.p[1].variant == 0, "P2 picks Haggar first: variant 0");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(sh.p[0].variant == 1, "P1 picks Haggar second: variant 1");
    EXPECT_LOG("start join0:1/1/2 join1:1/0/2 ");
    CHECK(sh.mode == SHM_GAME && sh.p[0].state == SH_PLAYING && sh.p[1].state == SH_PLAYING, "game runs");
    CHECK(shell_hud_layout(&sh, slot) == 2 && slot[0] == 0 && slot[1] == 1 && slot[2] == -1, "two players: 2P HUD");
    es.in_play[0] = es.in_play[1] = 1;
    frames(5);
    /* P3 joins the running game: in-panel select from Carlos, moved to Haggar, times out */
    tap(&in.coin, 4);
    tap(&in.start, 4);
    CHECK(sh.p[2].state == SH_SELECT && shell_hud_layout(&sh, slot) == 3 && slot[2] == 2, "P3 selecting: 3P HUD");
    CHECK(shell_panel_text(&sh, 2) == SHT_SELECT, "P3's panel shows the select");
    tap(&in.pad[2], HW_PAD_RIGHT);                                /* Carlos -> Haggar (wraps) */
    CHECK(sh.p[2].sel.chr == 1 && sh.p[2].sel.pos == 0, "P3's cursor wraps to Haggar");
    frames(SELECT_PANEL_TIME * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    EXPECT_LOG("join2:1/2/2 ");
    CHECK(sh.p[2].state == SH_PLAYING && sh.p[2].variant == 2, "P3 timed out on Haggar: third variant");
    es.in_play[2] = 1;
    frames(2);
    /* extra lives: 100k once (default rule) */
    es.score[0] = 0x99999;
    frames(2);
    EXPECT_LOG("");
    es.score[0] = 0x100000;
    frames(2);
    EXPECT_LOG("life0 ");
    es.score[0] = 0x900000;
    frames(2);
    EXPECT_LOG("");
    /* P1 dies: countdown 10..0 (10 for 61 frames, FF2's), not paid: GAME OVER */
    es.in_play[0] = 0;
    frames(1);
    CHECK(sh.p[0].state == SH_CONTINUE && sh.p[0].count == 10, "P1 out of lives: CONTINUE 10");
    CHECK(shell_panel_text(&sh, 0) == SHT_CONTINUE, "P1's panel shows the countdown");
    frames(SHELL_CONTINUE_FIRST - 1);
    CHECK(sh.p[0].count == 10, "10 shows 61 frames");
    frames(1 + SHELL_CONTINUE_TICK * 5);
    CHECK(sh.p[0].count == 4, "countdown at 4 after 6 counts");
    frames(SHELL_CONTINUE_TICK * 5);
    EXPECT_LOG("leave0 ");
    CHECK(sh.p[0].state == SH_GAME_OVER && shell_panel_text(&sh, 0) == SHT_GAME_OVER, "P1 GAME OVER");
    frames(SHELL_GAME_OVER_TIME);
    CHECK(sh.p[0].state == SH_IDLE && shell_panel_text(&sh, 0) == SHT_INSERT_COIN, "P1 idle again");
    CHECK(shell_hud_layout(&sh, slot) == 2 && slot[0] == -1 && slot[1] == 0 && slot[2] == 1,
          "players 2 and 3 in play: 2P HUD, player 3 in the right panel");
    /* P2 dies, pays a continue during the countdown with button 1 (FF2: B, Y, A, X, Start), re-picks Maki */
    es.in_play[1] = 0;
    frames(SHELL_CONTINUE_TICK * 3);
    tap(&in.coin, 2);
    tap(&in.pad[1], HW_PAD_BUTTON1);
    CHECK(sh.p[1].state == SH_SELECT && sh.p[1].cont_paid, "P2 continue paid: select");
    tap(&in.pad[1], HW_PAD_RIGHT);
    tap(&in.start, 2);
    EXPECT_LOG("cont1:0/0/2 ");
    es.in_play[1] = 1;
    frames(2);
    /* P3 leaves (countdown runs out): back to the 2P HUD */
    es.in_play[2] = 0;
    frames(1 + SHELL_CONTINUE_FIRST + SHELL_CONTINUE_TICK * 10);
    EXPECT_LOG("leave2 ");
    frames(SHELL_GAME_OVER_TIME);
    CHECK(shell_hud_layout(&sh, slot) == 2 && slot[1] == 0 && slot[0] == 1 && slot[2] == -1, "P3 gone: 2P HUD, P2 left, P1's message right");
    /* last player out: held (the area's end, the continue screen's build), then from 10 again */
    es.in_play[1] = 0;
    frames(1);
    sh.hold = 3;
    frames(SHELL_CONTINUE_TICK * 3);
    CHECK(sh.p[1].count == 10, "countdown held");
    tap(&in.coin, 2);
    tap(&in.start, 2);
    CHECK(sh.p[1].state == SH_CONTINUE, "no continue while held");
    sh.hold = 2;
    frames(SHELL_CONTINUE_TICK * 2);
    CHECK(sh.p[1].count == 9, "the screen's count: counting");
    shell_counts_restart(&sh);
    CHECK(sh.p[1].count == 10, "every countdown from 10 again");
    sh.credits = 0;
    sh.hold = 0;
    frames(SHELL_CONTINUE_TICK * 2);
    /* game over */
    es.in_play[1] = 0;
    frames(1 + SHELL_CONTINUE_FIRST + SHELL_CONTINUE_TICK * 10);
    EXPECT_LOG("leave1 over ");
    CHECK(sh.mode == SHM_ATTRACT, "attract after game over");
}

static void test_free_play_and_rules(void)
{
    uint8_t dsw[3];
    memcpy(dsw, dsw_default, 3);
    dsw[2] |= 0x04;                                               /* Free Play On */
    dsw[1] = (uint8_t)((dsw[1] & ~0x60) | 0x40);                  /* Bonus "100k and every 200k" (switch value 1) */
    reset(dsw);
    CHECK(shell_panel_text(&sh, 0) == SHT_FREE_PLAY, "FREE PLAY panel");
    tap(&in.start, 2);
    CHECK(sh.mode == SHM_SELECT && sh.credits == 0, "free play: start without coins");
    frames(SELECT_TIME * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    EXPECT_LOG("start join1:0/0/2 ");                             /* the screen's clock picked Maki */
    es.in_play[1] = 1;
    frames(1);
    es.score[1] = 0x100000; frames(1);
    es.score[1] = 0x250000; frames(1);
    es.score[1] = 0x300000; frames(1);
    es.score[1] = 0x500000; frames(1);
    EXPECT_LOG("life1 life1 life1 ");
    /* Allow Continue No: straight to GAME OVER and the game's end */
    memcpy(dsw, dsw_default, 3);
    dsw[2] |= 0x40;                                               /* C7 On: Allow Continue No */
    memcpy(in.dsw, dsw, 3);
    es.in_play[1] = 0;
    frames(1);
    EXPECT_LOG("leave1 over ");
    /* 2 coins to start, 1 to continue */
    memcpy(dsw, dsw_default, 3);
    dsw[0] |= 0x40;
    reset(dsw);
    tap(&in.coin, 1);
    CHECK(shell_panel_text(&sh, 0) == SHT_INSERT_COIN, "2 to start: one credit is not enough");
    tap(&in.start, 1);
    CHECK(sh.mode == SHM_ATTRACT, "2 to start: no start with one credit");
    tap(&in.coin, 1);
    tap(&in.start, 1);
    CHECK(sh.mode == SHM_SELECT && sh.credits == 0, "2 to start: two credits paid");
    tap(&in.start, 1);
    EXPECT_LOG("start join0:1/0/2 ");
    es.in_play[0] = 1; frames(1);
    es.in_play[0] = 0; frames(1);
    tap(&in.coin, 1);
    tap(&in.start, 1);
    CHECK(sh.p[0].state == SH_SELECT && sh.credits == 0, "2 to start: a continue costs 1");
}

/* player 3's port read as no joystick can (an open or floating C-board
 * input): no coin, no start, no join; a real player 3 still joins */
static void test_p3_guard(void)
{
    reset(dsw_3p);
    in.pad[2] = 0x3F; in.coin = 4; in.start = 4;                 /* every bit pressed (the port reads $00) */
    frames(120);
    CHECK(sh.credits == 0 && sh.mode == SHM_ATTRACT && sh.p[2].state == SH_IDLE, "P3 port all pressed: no coin, no start");
    in.pad[2] = HW_PAD_LEFT | HW_PAD_RIGHT; in.coin = 0; in.start = 0;
    frames(2);
    tap(&in.coin, 4);
    CHECK(sh.credits == 0, "P3 left and right held: coin 3 ignored");
    tap(&in.coin, 1);
    in.pad[2] = HW_PAD_UP | HW_PAD_DOWN | HW_PAD_BUTTON1;
    frames(2);
    tap(&in.start, 4);
    CHECK(sh.credits == 1 && sh.mode == SHM_ATTRACT && sh.p[2].state == SH_IDLE, "P3 up and down held: Start 3 ignored");
    EXPECT_LOG("");
    in.pad[2] = 0;
    frames(2);
    tap(&in.coin, 4);
    tap(&in.start, 4);
    CHECK(sh.credits == 1 && sh.mode == SHM_SELECT && sh.p[2].state == SH_SELECT, "a real P3 coins and starts");
}

/* a 1-player game (its lone player: the continue in place): continues keep it one, a second
 * player's join ends it, a new game starts it again; every player's paid continue is a cont
 * callback (the engine counts them for the ending's choice), a join is not */
static void test_lone_and_continues(void)
{
    int i;
    reset(dsw_default);
    tap(&in.coin, 1);
    tap(&in.start, 1);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    frames(SELECT_TIME * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    EXPECT_LOG("start join0:1/0/2 ");
    CHECK(shell_lone_player(&sh) == 0, "P1 alone: a 1-player game");
    es.in_play[0] = 1;
    frames(2);
    for (i = 1; i <= 2; i++) {                                    /* out, a coin, a continue */
        es.in_play[0] = 0;
        frames(SHELL_CONTINUE_TICK);
        tap(&in.coin, 1);
        tap(&in.start, 1);
        tap(&in.pad[0], HW_PAD_BUTTON1);
        frames(SHELL_CONT_SELECT * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
        es.in_play[0] = 1;
        frames(2);
        CHECK(shell_lone_player(&sh) == 0, "after a continue, still a 1-player game");
    }
    EXPECT_LOG("cont0:1/0/2 cont0:1/0/2 ");
    tap(&in.coin, 2);
    tap(&in.start, 2);
    frames(SELECT_PANEL_TIME * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    EXPECT_LOG("join1:0/0/2 ");
    CHECK(shell_lone_player(&sh) == -1, "P2 joins: not a 1-player game");
    es.in_play[1] = 1;
    frames(2);
    es.in_play[1] = 0;
    frames(SHELL_CONTINUE_TICK);
    tap(&in.coin, 2);
    tap(&in.pad[1], HW_PAD_BUTTON2);
    frames(SHELL_CONT_SELECT * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    EXPECT_LOG("cont1:0/0/2 ");
    es.in_play[1] = 1;
    frames(2);
    es.in_play[0] = es.in_play[1] = 0;                            /* both out, not paid: the game's end */
    frames(1 + SHELL_CONTINUE_FIRST + SHELL_CONTINUE_TICK * 10 + SHELL_GAME_OVER_TIME);
    EXPECT_LOG("leave0 leave1 over ");
    tap(&in.coin, 1);
    tap(&in.start, 1);
    CHECK(sh.mode == SHM_SELECT && sh.entered == 0 && shell_lone_player(&sh) == -1, "a new game: none entered");
}

/* C5 Off (factory): the 2-player cabinet: coin 3, Start 3 and player 3's pad ignored in the attract, the select
 * screen, a running game and the initials; players 1 and 2 as before */
static void test_two_players(void)
{
    uint8_t dsw[3] = { 0x00, 0x00, 0x00 };
    ShellDips d;
    shell_read_dips(&d, dsw);
    CHECK(d.two_players && !d.freeze && d.lives == 2 && d.demo_sounds, "C5 Off: 2 players, the rest factory");
    reset(dsw);
    tap(&in.coin, 4);
    CHECK(sh.credits == 0, "2P: coin 3 ignored");
    tap(&in.coin, 1);
    tap(&in.start, 4);
    CHECK(sh.credits == 1 && sh.mode == SHM_ATTRACT && sh.p[2].state == SH_IDLE, "2P: Start 3 ignored");
    tap(&in.start, 1);
    CHECK(sh.mode == SHM_SELECT && sh.p[0].state == SH_SELECT, "2P: Start 1 opens the select");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    frames(SELECT_TIME * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    EXPECT_LOG("start join0:1/0/2 ");
    es.in_play[0] = 1;
    frames(2);
    tap(&in.coin, 1);
    tap(&in.coin, 4);
    tap(&in.start, 4);
    tap(&in.pad[2], HW_PAD_BUTTON1);
    CHECK(sh.credits == 1 && sh.p[2].state == SH_IDLE && shell_hud_layout(&sh, slot) == 2, "2P: no P3 join in a game");
    tap(&in.start, 2);
    CHECK(sh.p[1].state == SH_SELECT && sh.credits == 0, "2P: P2 joins");
    EXPECT_LOG("");
}

/* a Start during a running game's hold (a scene between stages): kept with a credit, the join made
 * when the hold ends, the credit taken then, once; without a credit nothing is kept */
static void test_join_in_hold(void)
{
    reset(dsw_3p);
    tap(&in.coin, 1);
    tap(&in.start, 1);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    frames(SELECT_TIME * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    EXPECT_LOG("start join0:1/0/2 ");
    es.in_play[0] = 1;
    frames(2);
    sh.hold = 2;                                                  /* the scene */
    tap(&in.start, 4);
    CHECK(sh.p[2].state == SH_IDLE && !sh.p[2].join_pend, "no credit: Start 3 in the scene not kept");
    tap(&in.coin, 4);
    tap(&in.start, 4);
    frames(30);
    CHECK(sh.p[2].state == SH_IDLE && sh.p[2].join_pend && sh.credits == 1, "with a credit: kept, not paid yet");
    tap(&in.start, 4);
    CHECK(sh.credits == 1, "a second Start in the scene: still one");
    sh.hold = 4;                                                  /* the scene's end: the next area's fade-in, no HUD */
    frames(30);
    CHECK(sh.p[2].state == SH_IDLE && sh.p[2].join_pend && sh.credits == 1, "the fade-in and title card: still kept");
    sh.hold = 0;                                                  /* play resumes */
    frame();
    CHECK(sh.p[2].state == SH_SELECT && sh.p[2].sel.chr == 2 && !sh.p[2].join_pend && sh.credits == 0,
          "in play: P3's in-panel select (its own cursor, on Carlos), one credit");
    tap(&in.pad[2], HW_PAD_LEFT);                                 /* P3 picks: Carlos -> Maki, button 1 */
    tap(&in.pad[2], HW_PAD_BUTTON1);
    EXPECT_LOG("join2:0/0/2 ");
    CHECK(sh.p[2].state == SH_PLAYING && sh.credits == 0, "P3 in play on its pick (Maki), the credit taken once");
    /* free play: kept without a credit; the 2-player cabinet: never */
    reset(dsw_3p);
    in.dsw[2] = 0x14;                                             /* free play, 3-player cabinet */
    frames(1);
    tap(&in.start, 1);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    frames(SELECT_TIME * SHELL_CONTINUE_TICK + SHELL_CONTINUE_TICK);
    es.in_play[0] = 1;
    frames(2);
    sh.hold = 2;
    tap(&in.start, 2);
    CHECK(sh.p[1].join_pend, "free play: kept");
    in.dsw[2] = 0x04;                                             /* free play, 2-player cabinet */
    frames(1);
    tap(&in.start, 4);
    CHECK(!sh.p[2].join_pend, "2P cabinet: Start 3 in the scene ignored");
    sh.hold = 0;
    frame();
    CHECK(sh.p[1].state == SH_SELECT && sh.p[2].state == SH_IDLE, "free play: P2 joins at the hold's end");
    log_buf[0] = 0;
}

int main(void)
{
    test_two_players();
    test_join_in_hold();
    test_dips();
    test_coinage();
    test_counter_pulse();
    test_game();
    test_free_play_and_rules();
    test_p3_guard();
    test_lone_and_continues();
    printf("shell_test: %d of %d checks pass\n", checks - fails, checks);
    return fails != 0;
}
