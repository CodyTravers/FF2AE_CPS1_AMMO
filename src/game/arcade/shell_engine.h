/*
 * The engine's side of the coin-op shell (shell.h's ShellEngine): the shell's
 * callbacks applied to FF2's player slots, what the shell reads of the
 * engine each frame, and the DIP switches the engine takes. Shared by the
 * CPS-1 sandbox (game/sandbox/main.c) and the PC bot host
 * (tools/bot/bot_host.c), so both play the same game.
 *
 * Player in / out (docs/re/three_players.md, "Values the HUD and the arcade
 * shell read"): +AB 4-5 in the game, below 3 out; +00 bit 7 on the screen.
 * A player out of lives leaves play as FF2's $82:A604 does (+00 = 0,
 * +AB = 2: player.c player_out with World.shell set), which the shell sees
 * as in_play 1 -> 0 and counts CONTINUE down. FF2's own join / continue
 * (player state 0 / 4) is not ported: with World.shell set those states
 * idle, and a join or a paid continue enters the player here
 * (area_player_join) once the area is in play.
 *
 * Lives: the DIP counts the life in play (1-4); FF2's +A2 counts the lives
 * left after it (BCD), so +A2 = lives - 1. FF2's own score extends ($82:A166,
 * threshold +A8) are off while the shell runs (+A8 = $FFFF, past any score):
 * the shell gives the DIP's extends (add_life).
 */
#ifndef SHELL_ENGINE_H
#define SHELL_ENGINE_H

#include "shell.h"
#include "../ai/ff2_world.h"
#include "../player/player.h"

typedef struct {
    World *w;
    PlayerObj *pl[SHELL_PLAYERS];  /* the three slots (pl[2]: P3_BASE) */
    uint8_t start;                 /* game_start called: the platform sets the slots up (joined[],
                                      chr[]), runs area_start, then shell_game_started */
    uint8_t over;                  /* the game is over (after the continue screen's GAME OVER):
                                      the platform goes back to the attract */
    uint8_t ended;                 /* game_over called: nobody plays, selects or counts down; the
                                      area ends and the continue screen shows its GAME OVER */
    uint8_t joined[SHELL_PLAYERS]; /* in the game from its start (the select screen) */
    uint8_t pending[SHELL_PLAYERS];/* a join or continue waiting for the area's play */
    uint8_t is_cont[SHELL_PLAYERS];/* ... which is a continue (the score kept) */
    uint8_t chr[SHELL_PLAYERS], variant[SHELL_PLAYERS], lives[SHELL_PLAYERS];
    uint8_t looks;                 /* bit k: player k's character or variant changed (the
                                      platform reloads its palettes) */
    uint8_t ff_forced;             /* no_friendly_fire set by the DIP */
    uint8_t ff2_rules;             /* a check (bot_host SHELL_FF2_RULES=1, not the arcade's):
                                      FF2's lives (+A2 = 4 from player_init) and its own extends,
                                      the shell's extends ignored; with the 2-player bot this is
                                      FF2's game, game step for game step */
    uint8_t held;                  /* the countdowns were held last frame (Shell.hold bit 0) */
    /* the continue screen (FF2 $80:E006, docs/re/continue.md): CS_* phase,
     * frames in it, the players shown (bit k) and their order left to right */
    uint8_t cs, cs_shown, cs_n, cs_order[SHELL_PLAYERS];
    uint16_t cs_t;
    /* the continue in place (as arcade Final Fight's): every player out in play,
     * by damage or by the clock, with anyone counting: the screen comes on over the area as the
     * last life left it (no area end), and each pick drops that player back in there (area_resume) */
    uint8_t in_place;
    uint8_t drop;                  /* after a continue in place: the picks wait (pending) for the area's play,
                                      game steps running through its fade-in with nobody in play */
    uint8_t continues;             /* continues taken in this game, every player's (at most 255):
                                      the ending's version (World.options) */
} ShellGame;

/* the continue screen's phases */
enum {
    CS_OFF,        /* the game runs */
    CS_BUILD,      /* built, black ($80:E006 to the count's start: 25 frames, on screen from 28) */
    CS_COUNT,      /* CONTINUE nn per player, PLAYER SELECT for a continue */
    CS_PICKED,     /* a pick: the screen ends 2 frames later, the area starts again */
    CS_GREY,       /* nobody counting: the picture fades to grey (134 frames, $80:E7A8) */
    CS_OVER,       /* GAME OVER over the grey picture (246 frames) */
    CS_FADE        /* fade-out (56 frames), then the attract (ShellGame.over) */
};
#define CS_COUNT_AT 25
#define CS_SHOW_AT 28
#define CS_PICK_TIME 2
#define CS_GREY_TIME 134
#define CS_OVER_TIME 246
#define CS_FADE_TIME 56

void shell_game_init(ShellGame *g, World *w, PlayerObj *slots[SHELL_PLAYERS]);
/* a game's start, after the platform's world set-up and before area_start: the DIP's
 * difficulty as FF2's game start sets it from its options ($80:D662: $ADD0 = $ADD1 = $2000).
 * Difficulty Level 2 (B4-5: Easy, Normal*, Hard, Hardest) is FF2's four levels, $ADD0 (the
 * enemy level and its ceiling $83:D872, the spawn mask $82:E5B6); Difficulty Level 1 (B1-3,
 * eight levels) in pairs is $ADD1 (the enemy level's ramp period $83:D87A). The factory
 * settings (Normal, Normal) give FF2's default 1, 1. The ending's scenes ($2000, World.options,
 * read only by the ending) go by the game's continues instead: none 3 (FF2's
 * fullest ending), one 2, two or more 1 (FF2's normal-difficulty ending); each continue sets it
 * again. Not for the demo, which keeps its recorded game's. */
void shell_game_difficulty(const Shell *sh, World *w);
/* the callbacks for shell_frame, ctx = g */
void shell_game_engine(ShellEngine *e, ShellGame *g);
/* in play and the BCD score of each player, for shell_frame */
void shell_game_state(const ShellGame *g, ShellEngineState *es);
/* after the platform's game start (slots set up, area_start run): the DIP's
 * lives and FF2's extends off for every joined player */
void shell_game_started(ShellGame *g);
/* each frame before game_step: pending joins and continues enter once the
 * area is in play; every player out of lives in play with anyone counting: the
 * continue screen at once over the area as it stands (ShellGame.in_place); the infinite time and friendly fire switches; World.shell
 * bit 1 (the game may end: nobody playing, selecting or entering) and
 * Shell.hold (countdowns and joins held while the area ends for the
 * continue screen, while it is built, and through the next area's fade-in:
 * FF2's $82:A59B; the countdowns start again at 10 when it lifts); 1 when game steps
 * run (shell_game_runs) */
int shell_game_frame(ShellGame *g, Shell *sh);
/* 1 while any player is in the game (+AB >= 3) */
int shell_game_anyone(const ShellGame *g);
/* 1 while game steps run: a player in the game, or the area ending for the
 * continue screen (the frame's result 3, fade-out) */
int shell_game_runs(const ShellGame *g);
/* after a game step: 1 when the area's end for a game over is done (FF2
 * $80:D839): the continue screen starts (CS_BUILD) with the players shown
 * (FF2: +AB >= 2, or >= 1 with no credits: counting down, or GAME OVER too
 * when there are no credits and no free play) */
int shell_game_stepped(ShellGame *g, Shell *sh);
/* one frame of the continue screen (no game step), after shell_frame; the
 * phase after it. A pick (a paid continue's select done) ends the screen 2
 * frames later: the players who picked enter at the area's start ($80:D869,
 * area_restart), the others count again in their panels or finish their
 * select there; after a continue in place (ShellGame.in_place) the players who
 * picked drop back in where the last life ended once the area faded in again (area_resume) is in play, as FF2's
 * restart brings them on in its fade-in's last frames (ShellGame.drop). Nobody counting: grey, GAME OVER, fade-out, then
 * ShellGame.over. */
int shell_screen_frame(ShellGame *g, Shell *sh);
/* a check digest of the game state in plain fields (the same on the PC and the
 * 68000, whatever their struct layouts): each slot in the game's position,
 * health, state, lives and score, the camera, the area and phase, and each
 * enemy slot's flags, type, position and health. The attract's demo play
 * (tools/convert/build_demo.py) is compared by it. */
uint32_t world_digest(const World *w);

#endif
