/*
 * The coin-op shell (docs/arcade_hw.md): coins and credits, Start to join for
 * players 1-3 at any time, character select, lives per credit, the continue
 * countdown, game over, extra lives at score thresholds and the DIP switch
 * values the engine reads. It holds no engine state: each frame the platform
 * passes the inputs (coins, starts, pads, the DIP banks) and what it needs of
 * the engine (each player in play, score), and the shell calls the engine
 * back through ShellEngine. Freestanding C (no library calls, no multiply or
 * divide by a variable).
 */
#ifndef SHELL_H
#define SHELL_H

#include <stdint.h>

#include "select.h"

#define SHELL_PLAYERS 3
#define SHELL_CREDITS_MAX 9
#define SHELL_CONTINUE_FROM 10    /* the countdown shows 10 .. 0 (FF2's $82:A4AE) */
#define SHELL_CONTINUE_FIRST 61   /* frames the first count shows (FF2: sub-states 0 and 2) */
#define SHELL_CONTINUE_TICK 60    /* frames per count */
#define SHELL_GAME_OVER_TIME 240  /* frames "GAME OVER" stays in a panel ($82:A57E) */
#define SHELL_CONT_SELECT 5       /* a continue's PLAYER SELECT counts 5 .. 0 ($82:A388) */

/* one frame of inputs, active high */
typedef struct {
    uint8_t coin;                 /* bit k: coin slot k + 1 (1-3) held */
    uint8_t service;              /* 1: the service coin held (a credit, no counter) */
    uint8_t start;                /* bit k: player k + 1's Start held */
    uint8_t pad[SHELL_PLAYERS];   /* HW_PAD_* bits (hw_inputs.h): directions, buttons 1-2 */
    uint8_t dsw[3];               /* DIP banks A, B, C, On = 1 (switch k = bit k - 1) */
} ShellInput;

/* what the shell reads of the engine each frame. in_play: 1 from the
 * player's entry into play until it is out of lives; it must stay 1
 * through a death with lives left and the respawn, and go to 0 only where
 * FF2 would put the player in state 0 (its own join / continue state, which
 * the shell replaces): the shell takes "was 1, now 0" for out of lives */
typedef struct {
    uint8_t in_play[SHELL_PLAYERS];
    uint32_t score[SHELL_PLAYERS];    /* BCD, FF2's seven digits: (+score & $FFF) << 16 | +score_lo */
} ShellEngineState;

/* the engine's side, called from shell_frame; ctx is ShellEngine.ctx */
typedef struct {
    void *ctx;
    /* the player enters play: FF2 character 0-2 (0 Maki, 1 Haggar, 2 Carlos), palette
     * variant 0-2 (select.h: 0 = FF2's, 1 = FF2's second-player colours, 2 =
     * the third set), lives as the DIP counts them (arcade Final Fight: the
     * life in play included, 1-4); the engine sets FF2's lives counter
     * from it */
    void (*join)(void *ctx, int player, int character, int variant, int lives);
    /* the player leaves play (continue not taken, or the game ends) */
    void (*leave)(void *ctx, int player);
    /* a continue was paid: back in play with this character, variant, lives */
    void (*cont)(void *ctx, int player, int character, int variant, int lives);
    /* nobody is playing, selecting or counting down any more */
    void (*game_over)(void *ctx);
    /* an extra life (the DIP's score threshold; the engine's own FF2
     * score extends are to be off while the shell runs, or players get both) */
    void (*add_life)(void *ctx, int player);
    /* the whole game starts (first join from attract): the engine starts stage 1 */
    void (*game_start)(void *ctx);
} ShellEngine;

/* a player's place in the shell, also what its HUD panel shows */
enum {
    SH_IDLE,          /* not playing: panel "INSERT COIN" / "PUSH START" / "FREE PLAY" */
    SH_SELECT,        /* picking a character (select.h) */
    SH_PLAYING,
    SH_CONTINUE,      /* out of lives: "CONTINUE" and the countdown; Start or button 1 or 2
                         with a credit (or free play) continues */
    SH_GAME_OVER      /* "GAME OVER" for SHELL_GAME_OVER_TIME frames, then SH_IDLE */
};
/* the whole machine */
enum {
    SHM_ATTRACT,      /* no game: title / demo; Start (with credit) opens the select screen */
    SHM_SELECT,       /* the full character select screen before the game */
    SHM_GAME,         /* a game runs; others join through their panel's select */
    SHM_ENTRY         /* after a game (its game over or the ending): the players whose
                         score made the table enter their initials (shell_game_end) */
};

/* DIP switch values, decoded (docs/arcade_hw.md, the sheet) */
typedef struct {
    uint8_t coins_a, credits_a;   /* Coin A (slots 1 and 3): coins per credits_a credits */
    uint8_t coins_b, credits_b;   /* Coin B (slot 2) */
    uint8_t two_to_start;         /* A7: a start costs 2 credits, a continue 1 */
    uint8_t infinite_time;        /* A8 */
    uint8_t difficulty;           /* B1-3: 0 easiest .. 7 hardest */
    uint8_t difficulty2;          /* B4-5: 0 easy .. 3 hardest */
    uint8_t extend;               /* B6-7: 0 none, 1 100k, 2 200k, 3 100k and every 200k */
    uint8_t friendly_fire;        /* B8 Off: players hit each other (FF2's own two-player rule) */
    uint8_t lives;                /* C1-2: 1-4 per credit */
    uint8_t free_play;            /* C3 */
    uint8_t freeze;               /* C4 */
    uint8_t two_players;          /* C5 Off: a 2-player cabinet (coin 3, Start 3 and player 3's pad ignored); On: 3 players */
    uint8_t demo_sounds;          /* C6 Off: silent attract */
    uint8_t allow_continue;       /* C7 */
    uint8_t test;                 /* C8: test mode */
} ShellDips;

/* the score table (arcade Final Fight's ranking: initials and score) in work RAM, the
 * power-on table again at every power-on and reset, as most CPS-1 games (the board has no
 * EEPROM or battery RAM) */
#define SHELL_TABLE 5
#define SHELL_ENTRY_TIME 30       /* seconds of the initials entry */
#define SHELL_LETTERS 28          /* A-Z, '.', ' ' */
typedef struct {
    struct {
        uint8_t score[4];         /* BCD, big-endian ($00 $51 $23 $00: 512,300) */
        uint8_t name[3];          /* letters 0-27 (shell_letter) */
        uint8_t look;             /* character << 4 | colour set (select.h variant) */
    } row[SHELL_TABLE];           /* best first */
} ShellTable;
typedef struct {
    uint8_t active;               /* the player is entering */
    uint8_t pos;                  /* the letter being chosen (0-2); 3: done */
    uint8_t held;                 /* frames up / down has been held (the repeat) */
    int8_t row;                   /* the table row it fills */
} ShellEntry;

typedef struct {
    uint8_t state;                /* SH_* */
    uint8_t character, variant;   /* while selecting: the pick so far; else the pick */
    uint8_t count;                /* SH_CONTINUE, or SH_SELECT in a running game: the digit shown */
    uint8_t timer;                /* frames to the next count, or of GAME OVER left */
    uint8_t extends;              /* extra lives given so far */
    uint8_t cont_paid;            /* the select is a continue's */
    uint8_t seen;                 /* SH_PLAYING: the engine has shown the player in play */
    uint8_t join_pend;            /* SH_IDLE / SH_GAME_OVER: a Start during a running game's hold (a scene), with a
                                     credit or free play: the join (its in-panel select) is made once play
                                     resumes (hold bits 1 and 2 clear) */
    uint32_t next_extend;         /* BCD score of the next extra life, 0: none */
    SelectCursor sel;             /* SH_SELECT */
} ShellPlayer;

typedef struct {
    uint8_t mode;                 /* SHM_* */
    uint8_t credits;
    uint8_t coin_acc[3];          /* coins counted toward the next credit, per slot */
    uint8_t prev_coin, prev_start, prev_service;
    uint8_t prev_pad[SHELL_PLAYERS];
    uint8_t counter_pulse;        /* coin counter bits on this frame (hw_inputs.h: HW_COINCTRL_CTR1 >> 8 ...) */
    uint8_t ctr_t[2];             /* counter 1-2: frames left of the pulse in progress (on, then off) */
    uint8_t ctr_pend[2];          /* counter 1-2: coins whose pulse has not started */
    uint8_t select_count;         /* SHM_SELECT: the clock's seconds */
    uint8_t select_tick;          /* SHM_SELECT: frames to the clock's next second */
    ShellDips dip;
    uint8_t dsw_seen[3], dsw_valid; /* the banks sh->dip was decoded from */
    uint8_t hold;                 /* set by the engine side: bit 0 countdowns neither count nor
                                     take a continue, bit 1 no join in a running game (FF2's
                                     $82:A59B, $82:A35E: the area's end for a game over, the
                                     continue screen, the next area's fade-in), bit 2 not in play (the area's
                                     fade-in and title card, no HUD: a join kept from a scene waits) */
    ShellPlayer p[SHELL_PLAYERS];
    ShellTable table;             /* the score table (shell_init: the power-on table) */
    ShellEntry entry[SHELL_PLAYERS];
    uint32_t best[SHELL_PLAYERS]; /* each player's best score in this game (0: did not play) */
    uint8_t best_look[SHELL_PLAYERS]; /* its character << 4 | colour set */
    uint8_t entry_count;          /* SHM_ENTRY: the clock's seconds */
    uint8_t entry_tick;           /* SHM_ENTRY: frames to the clock's next second */
    uint8_t entered;              /* bit k: player k has entered play in this game */
} Shell;

void shell_init(Shell *sh, const uint8_t dsw[3]);
/* decode the three banks into sh->dip (also done by shell_frame each frame) */
void shell_read_dips(ShellDips *d, const uint8_t dsw[3]);
/* one frame (decodes the DIP banks when they change); 1 when nothing but the
 * pads changed (a running game's quiet frame: no coin, start, DIP or player
 * state to act on), 0 otherwise */
int shell_frame(Shell *sh, const ShellInput *in, const ShellEngineState *es, const ShellEngine *eng);

/* the game is over (everyone out after the continue countdowns, or the ending done): the
 * players whose best score of the game beats the table's last enter their initials
 * (SHM_ENTRY, all at once, SHELL_ENTRY_TIME seconds), then the attract. The engine side
 * calls it once the game's end is shown (the continue screen's GAME OVER done, or the
 * ending); a new game's select begun meanwhile keeps it out */
void shell_game_end(Shell *sh);
uint32_t shell_table_score(const Shell *sh, int row);
/* a table letter as ASCII ('A'-'Z', '.', ' ') */
#define shell_letter(v) ((char)((v) < 26 ? 'A' + (v) : (v) == 26 ? '.' : ' '))
/* the table row player k is entering, -1 none */
int shell_entry_row(const Shell *sh, int k);

/* the game's lone player: k when player k is the only one who has entered play since the game
 * began (a 1-player game), else -1 */
int shell_lone_player(const Shell *sh);

/* every countdown (SH_CONTINUE) starts again at SHELL_CONTINUE_FROM: FF2's
 * continue screen as it comes on ($80:E2E8 state 2) and the panels after it
 * (state 4 sub 8 -> 0) */
void shell_counts_restart(Shell *sh);

/* engine queries (the values the engine applies) */
#define shell_infinite_time(sh) ((sh)->dip.infinite_time)
#define shell_friendly_fire(sh) ((sh)->dip.friendly_fire)
#define shell_difficulty(sh) ((sh)->dip.difficulty)
#define shell_demo_sounds(sh) ((sh)->dip.demo_sounds)
/* the player's panel: SH_* state; for SH_CONTINUE and a running game's
 * SH_SELECT the digit is p[k].count, the cursor p[k].sel.chr */
#define shell_panel_state(sh, k) ((sh)->p[k].state)
/* the panel message for a player not in play (hud3: text in the panel) */
enum { SHT_NONE, SHT_INSERT_COIN, SHT_PUSH_START, SHT_FREE_PLAY, SHT_CONTINUE, SHT_GAME_OVER, SHT_SELECT };
int shell_panel_text(const Shell *sh, int k);
/* the HUD layout by the number of players shown (selecting, playing,
 * counting down or GAME OVER): 3 when all three are, else 2, the widened
 * 2-player HUD. slot[k] is player k's panel: in the 3-player layout k; in
 * the 2-player one the players shown take slots 0, 1 in player order and
 * idle players fill a slot left (its INSERT COIN / PUSH START), -1 none.
 * When the layout or a slot changes, the platform redraws the HUD and
 * starts the object panels again (hud_panel_init). */
int shell_hud_layout(const Shell *sh, int8_t slot[SHELL_PLAYERS]);

#endif
