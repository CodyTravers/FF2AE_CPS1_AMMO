/*
 * The sandbox for CPS-1 (ffightae board: CPS-B-21, mapper S224B): FF2 stage
 * 1 as a coin-op game for 1-3 players.
 *
 * The coin-op shell (game/arcade/shell.c, shell_engine.c; docs/arcade_hw.md)
 * runs from the boot: the attract ("INSERT COIN", the credits), coins and
 * starts, the character select screen (select_draw.c), and in a game the
 * joins, continues and game over in the HUD's panels. Each frame it reads
 * the ffightae inputs and DIP banks (hw_inputs.h) and writes the coin
 * control (unlock and counters). The HUD is FF2's widened two-player HUD
 * while at most two players are shown, the 3-player layout (hud3_*) when
 * all three are (shell_hud_layout). -DAUTO_START (implied by -DCHECK_HASH):
 * no shell, the milestone 1 start (PLAYERS players, the start state's
 * characters, FF2's lives) at frame 30.
 *
 * The game: a fresh game (the shell's picks) entered through
 * FF2's own area start ($80:D67C) and game-mode loop (game_step), so the
 * level script, the area ends, loads, setups, fades and title card run as in
 * FF2. Each area's backgrounds, palettes and collision cells are switched in
 * on FF2's area load hooks; both layers are streamed from FF2's camera
 * (widened 3/2: the arcade aspect). -DSTART_AREA=n starts in area n.
 * FF2's brightness fades are palette fades here (pal_frame); the stage
 * title card is drawn on scroll1 (title_frame); the HUD's object panels
 * (hud_panel_*) with their portraits as sprites. Not ported
 * yet: sound, enemy types without converted frames.
 * Sprites: frames keyed by graphics address index and frame entry, FF2's
 * palette ids mapped to CPS-1 palettes (assets: build_sandbox_assets.py).
 * Measurements live at STATS (fixed address) for the MAME Lua script.
 */
#include "assets.h"
#include "start_state.h"                           /* the start state game_init reads */
#include "hud_assets.h"
#if __has_include("hud_extra_assets.h")
#include "hud_extra_assets.h"                    /* the pairs and names hud_assets.h lacks (build_hud_extra.py) */
#else
#define HUD_EXTRA_PAIRS 0
#define HUD_EXTRA_NAMES 0
#endif
#include "title_assets.h"
#include "clear_assets.h"
#include "player_pal.h"
#include "hud3_assets.h"
#include "select_assets.h"
#include "title2_assets.h"
#include "intro_assets.h"
#include "continue_assets.h"
#include "scores_assets.h"
#include "contwater_assets.h"
#if CONTW_SPR_FIRST < SCORES_SPR_END || CONTW_SC2_FIRST < SCORES_SC2_END
#error "contwater_assets.h: the waterfalls' and water's tiles lie under the scores' (build_cont_water.py runs after build_scores.py)"
#endif
#include "../arcade/shell.h"
#include "../arcade/shell_engine.h"
#include "../arcade/select.h"
#include "../arcade/hud3_draw.h"
#include "../arcade/hw_inputs.h"
#include "sound.h"
#include "../engine/hud.h"
#include "../ai/engine.h"
#include "../engine/frame.h"
#include "../engine/glue.h"
#include "../engine/level.h"
#include "../engine/area.h"
#include "../engine/physics.h"
#include "../engine/slots.h"
#include "../engine/scenery.h"
#include "../player/player.h"
#include "../engine/ending.h"
#include "../engine/breakable.h"
#if __has_include("carhud_assets.h")
#include "carhud_assets.h"
#include "ending_assets.h"
#if CARHUD_SC1_FIRST < ENDING_SC1_END
#error "carhud_assets.h: the bonus digits' scroll1 tiles lie under the ending's font (build_car_hud.py runs after build_ending.py)"
#endif
#endif
#if __has_include("hudbar0_assets.h")
#include "hudbar0_assets.h"
#if defined(CARHUD_SC1_END) && HUDBAR0_SC1_FIRST < CARHUD_SC1_END
#error "hudbar0_assets.h: the bar start's scroll1 tiles lie under the bonus digits' (build_hud_bar0.py runs after build_car_hud.py)"
#endif
#endif
#if __has_include("hudown2_assets.h")
#include "hudown2_assets.h"
#if defined(HUDBAR0_SC1_END) && HUDOWN2_SC1_FIRST < HUDBAR0_SC1_END
#error "hudown2_assets.h: the own names' scroll1 tiles lie under the bar start's (build_hud_own2.py runs after build_hud_bar0.py)"
#endif
#endif
#if __has_include("test_assets.h")
#include "test_assets.h"                     /* the test / service menu's art (build_test_menu.py) */
#endif
#if __has_include("hudface_assets.h")
#include "hudface_assets.h"
#if defined(HUDOWN2_SC1_END) && HUDFACE_SC1_FIRST < HUDOWN2_SC1_END
#error "hudface_assets.h: the target portraits' scroll1 tiles lie under the own names' (build_hud_faces.py runs after build_hud_own2.py)"
#endif
#endif
#if __has_include("ending_assets.h")
#include "ending_assets.h"
static void ending_text(uint16_t vram, uint16_t words, const uint16_t *tiles);
#ifdef ENDING_TEXT
/* the port's credit, a block in FF2's layout (two blank lines, the heading, a blank line, the name; names
 * centred as FF2's, an odd length a column left) after FF2's last block */
static const char *const port_credits[] = {
    "                ",
    "                ",
    "CPS ARCADE PORT ",
    "                ",
    "      AMMO      ",
};
#endif
static short ending_on, ending_font;   /* ending_font: 1024 while BG3's character base is 4 (the credits) */
static short port_line_on;             /* the port's line on the ending's last screen (port_line_frame) */
static short endpic_mask;              /* scene $23's credits: black sprites over lines 0-15 and 208-223 (credits_mask) */
#if __has_include("endpic_assets.h")
#include "endpic_assets.h"
static void endpic_switch(short a);
static void endpic_hide(void);
#endif
#endif
#ifdef BOT
#include "bot.h"
#endif

#define REG16(a) (*(volatile unsigned short *)(a))
#define CPSA(o) REG16(0x800100 + (o))
#define CPSB(o) REG16(0x800140 + (o))
/* register writes the main loop asks for, applied by the next vblank in its first lines (reg_apply): JTCPS1
 * and a board take a CPS-A / CPS-B register from the next line on, so a write from the main loop would split
 * the picture it lands in. Index o / 2 for CPS-A $00-$22, 18 + (o - $26) / 2 for CPS-B $26-$30; the last value
 * asked for in a frame wins */
static volatile unsigned short reg_val[24];
static volatile unsigned long reg_dirty;
#define REG_Q(i, v) do { reg_val[i] = (unsigned short)(v); reg_dirty |= 1UL << (i); } while (0)
#define CPSA_Q(o, v) REG_Q((o) >> 1, v)
#define CPSB_Q(o, v) REG_Q(18 + (((o) - 0x26) >> 1), v)
#define CPSA_OBJ_BASE 0x00
#define CPSA_SC1_BASE 0x02
#define CPSA_SC2_BASE 0x04
#define CPSA_SC3_BASE 0x06
#define CPSA_OTHER_BASE 0x08
#define CPSA_PAL_BASE 0x0a
#define CPSA_SC1_X 0x0c
#define CPSA_SC1_Y 0x0e
#define CPSA_SC2_X 0x10
#define CPSA_SC2_Y 0x12
#define CPSA_SC3_X 0x14
#define CPSA_SC3_Y 0x16
#define CPSA_VIDEOCONTROL 0x22
#define CPSB_LAYER_CTRL 0x26
#define CPSB_PRIO0 0x28
#define CPSB_PALETTE_CTRL 0x30
#define IN1 REG16(0x800000)           /* players 1 (low byte) and 2, active low */
#define IN2 REG16(0x800176)           /* player 3 (low byte, CPS-B-21 register $36), active low */

#define SC1_RAM 0x900000UL
#define SC2_RAM 0x904000UL
#define SC3_RAM 0x908000UL
#define OBJ_RAM_A 0x90C000UL
#define OBJ_RAM_B 0x90C800UL
#define OBJ_RAM_C 0x90D000UL             /* three sprite lists in turn (obj_take) */
#define PAL_RAM 0x910000UL
#define PAL_RAM2 0x912000UL               /* the second palette set (see pal_frame) */
#define OTHER_RAM 0x914000UL
#define SC2_BLANK_RAM 0x918000UL         /* blank tilemaps the layers show while an area's columns load */
#define SC3_BLANK_RAM 0x91C000UL

#define SCREEN_W 384                  /* screen pixels */
#define VIEW_W 256                    /* FF2 world units on screen: x * 3 / 2 = pixels (arcade aspect) */
#define OBJ_X0 64
#define OBJ_Y0 16
/* An object's screen x from d = its FF2 x - cam_x: its world x widened 3/2 rounding up, less the widened camera
 * rounding down (the scroll's (cam * 3) >> 1), = (3 d + 1 + (cam & 1)) >> 1. With the scroll's own rounding a
 * standing object keeps its place on the background while the camera moves; rounding up puts a frame widened
 * from its origin (columns 2, 1, 2, 1 ...) closest to the widened picture facing either way. */
#define WIDEN_X(d) ((short)((((long)(short)(d)) * 3 + 1 + (cam_x & 1)) >> 1))
#define SPR_DY 2                       /* sprites: screen y = y - height - cam_y + 2 */
#define OBJ_FRONT 4                    /* sprite list entries kept first (the HUD portraits) */
#define OBJ_PIECES (255 - OBJ_FRONT)   /* game pieces a list holds (256 entries with the end mark) */
#ifndef START_AREA
#define START_AREA 0
#endif
/* Three player slots (docs/re/three_players.md): the third comes into the
 * game (World.player_count 3) when player 3 joins. PLAYERS: the players a
 * -DBOT game starts with, or an -DAUTO_START game has (2 or 3). With
 * -DAUTO_START player 3 is character P3_CHR in colour set P3_VARIANT. */
#ifdef CHECK_HASH
#define AUTO_START
#endif
#ifndef PLAYERS
#define PLAYERS 2
#endif
#ifndef P3_CHR
#define P3_CHR 0
#endif
#ifndef P3_VARIANT
#define P3_VARIANT 2                   /* player_pal: 0 FF2's, 1 FF2's second player's, 2 the third */
#endif
/* each player's own colours: CPS-1 sprite palette PLAYER_PAL0 + player,
 * player_pal[character][variant] (tools/convert/build_palettes3.py); a flash
 * (+5B not the player's +2D) keeps FF2's palette (pal_map) for the whole
 * frame. Maki's hair pieces (frame_hair: the frame's last pieces, hair pixels
 * only) take FF2's set-0 Maki palette pal_map[$00] in every set whose hair
 * palette (player_hair_pal) differs from its body palette: red hair, with
 * no palette of its own */
#define PLAYER_PAL0 27                 /* 27, 28, 29 (pal_map: 0-25, the HUD portraits 30-31) */
#define P3_SLOT 16                     /* the drawing's slot index of player 3 (after the enemies' 2-15) */
/* -DEND_AREA_AFTER=n (a check, not FF2): n frames into each area's play the
 * area's end flag $ADCA is set, as FF2 sets it once the scenery script has
 * ended and no enemy is left; FF2's own area end, load and setup follow */

typedef struct {
    unsigned long magic;               /* 'FF2S' once running */
    unsigned long frame;
    unsigned long vblanks;
    unsigned long idle_max;            /* idle passes per frame with no work */
    unsigned short load_last, load_max; /* per-mille of the frame used */
    unsigned long load_sum;
    unsigned long dropped;             /* vblanks missed */
    unsigned short objects;            /* sprite pieces drawn last frame */
    unsigned short missing_frames;     /* objects with no converted frame */
    unsigned short data_misses;        /* ROM data reads outside the banks carried (unused) */
    unsigned short unported;           /* frames that reached a path not ported */
    unsigned short p1_x, p1_hp, thugs;
    unsigned long score;
    unsigned short result;             /* game_frame: 0 play, 1 end of area, 3 game over */
    unsigned short time, level;        /* stage time (BCD), enemy level $ADD8 */
    unsigned short cam_x, scenery, unported_line;
    unsigned short hud_misses;         /* HUD pairs without a widened tile */
    unsigned short adc6, phase;        /* area ($ADC6), game-mode loop phase */
    unsigned long area_load_sum[3];    /* per area: load summed over its frames, */
    unsigned long area_frames[3];      /* frames counted (an area switch's frame and the next left out) */
    unsigned short area_load_max[3];
    unsigned short switches;           /* area switches done */
    unsigned short cam_y;
    unsigned short p1_state, p1_hold; /* state << 8 | sub; +73: the object held */
    unsigned long missing_total;       /* objects with no converted frame, summed over all frames */
    unsigned long missing_key;         /* the last such frame key */
    unsigned short missing_who;        /* and its slot */
    unsigned short gfx_misses;         /* graphics addresses without converted frames */
    unsigned short pal_misses;         /* parts drawn with a palette id that has no CPS-1 palette */
    unsigned short overlays;           /* overlay parts drawn last frame */
    unsigned short p2_state, p2_hold;
    unsigned long held_frames;         /* frames where a drawn holder holds an object (+73) */
    unsigned long held_shown;          /* ... and every held object's main sprite was drawn */
    short p1_tdx, p1_tdy, p2_tdx, p2_tdy; /* nearest fighting enemy from each player (0x7FFF: none) */
    unsigned long boss_frames;         /* frames with type $0A (the stomper) active */
    unsigned long boss_drawn;          /* ... and its main sprite drawn */
    unsigned long check_hash;          /* -DCHECK_HASH: running hash of the game and the drawing */
    unsigned long check_frame;         /* ... up to this frame */
    unsigned long game_steps;          /* game_step calls so far (the play bot's and tools/bot/bot_host.c's frame count) */
    unsigned short lives;              /* player 1's lives << 8 | player 2's (BCD) */
    unsigned short boss_hp;            /* health of the boss (type $0A), 0xFFFF while there is none */
    unsigned short p2_x, p2_hp;
    unsigned long phase_load_sum[6];   /* per game-mode loop phase (play, clear, fade-out, fade-in, title, */
    unsigned long phase_frames[6];     /* stopped): load summed, frames counted (as the areas' counts) */
    unsigned short phase_load_max[6];
    unsigned short want_targets;       /* set by sandbox.lua's hunt play: fill p1_tdx .. p2_tdy (not FF2) */
    unsigned long load_max_frame;      /* the frame (s->frame) of load_max */
    unsigned long culled_parts;        /* parts drawn piece by piece (near or past an edge) */
    unsigned short bg_copies, bg_misses; /* block copies drawn / without a converted patch */
    unsigned short players;            /* player slots in the game (2 or 3) */
    unsigned short p3_x, p3_hp, p3_state, p3_lives; /* player 3 (state << 8 | sub; lives BCD) */
    /* the coin-op shell (offset 250 on) */
    unsigned short shell_mode;         /* SHM_*: 0 attract, 1 select screen, 2 game */
    unsigned short credits;
    unsigned short pstate[3];          /* each player's SH_* << 8 | the countdown digit */
    unsigned short hud_layout;         /* 0 none, 2, 3 */
    unsigned short dsw_ab, dsw_c;      /* the DIP banks read (On = 1): A << 8 | B, C */
    unsigned short bot_ctl;            /* written by sandbox.lua (-DBOT): 0x8000 | bot_shell_on << 8 | passive << 4 | bot_mask */
    unsigned short dips;               /* decoded: lives | free play << 4 | infinite time << 5 | friendly fire << 6 | continue << 7 */
    unsigned short pchr[3];            /* each player's character << 8 | colour set */
    unsigned long boot_frame;          /* shell frames since the boot */
    unsigned long paused;              /* game frames skipped with nobody in play */
    unsigned short game_starts, game_overs;
    unsigned short layer_state;        /* the layers' colour state (layer_state_frame), offset 288 */
    unsigned short pres_bad;           /* -DPRES_HASH: quiet play frames whose drawn HUD differs from hud_want */
    unsigned long demo_digest;         /* world_digest after the attract's demo play (offset 292) */
    unsigned short demo_ok;            /* 1: it equals the recording's (DEMO_DIGEST / DEMO2_DIGEST), 2: it differs */
    unsigned short cont_screens;       /* continue screens shown */
    unsigned short cont_phase;         /* ShellGame.cs << 8 | the players shown (bits) */
    unsigned short screen;             /* the platform's screen (SCR_*) << 8 | the attract phase */
    unsigned short kill_req;           /* -DBOT (a check): written by sandbox.lua, the players (bits 0-2) whose
                                          lives become 0 and health 1 at the next game step; bit 3: the
                                          clock out at that step (FF2's time out) */
    unsigned short intro_frame;        /* the attract's story: the FF2 frame (power-on count) drawn, 0 outside it (offset 306) */
    unsigned short intro_scene;        /* its scene (0 CAPCOM, 1-6 A-F) */
    unsigned short cam_copy[4];        /* FF2's background scroll copies after the game frame ($2032-$2038,
                                          offset 310: tools/mame/snap_compare.py --mesen, by DUMP_RANGES) */
    unsigned short pal_loads;          /* a later area's sprite palettes taken by ids its map lacked (later.c) */
    unsigned short occ_last, occ_max;  /* the street's front cells drawn as sprites over priority-2 objects:
                                          the last list's, the most in one list (later.c, offsets 320, 322) */
    unsigned short occ_frames;         /* lists with any */
} Stats;
#define STATS ((volatile Stats *)0xFFF800)
_Static_assert(__builtin_offsetof(Stats, cam_copy) == 310, "tools/mame/snap_compare.py reads cam_copy at $FFF936");
_Static_assert(__builtin_offsetof(Stats, p3_lives) == 248 && __builtin_offsetof(Stats, shell_mode) == 250 &&
               __builtin_offsetof(Stats, bot_ctl) == 266 && __builtin_offsetof(Stats, boot_frame) == 276 &&
               __builtin_offsetof(Stats, game_overs) == 286 && __builtin_offsetof(Stats, layer_state) == 288 &&
               __builtin_offsetof(Stats, pres_bad) == 290 && __builtin_offsetof(Stats, demo_digest) == 292 &&
               __builtin_offsetof(Stats, screen) == 302 && __builtin_offsetof(Stats, kill_req) == 304 &&
               __builtin_offsetof(Stats, intro_frame) == 306,
               "tools/mame/sandbox.lua reads these offsets");

static PlayerObj players[3];
static Enemy enemies[14];
static Body bodies[14];
static World world;
static PhysWorld phys;
static PhysCellCache cell_cache;   /* phys.cell_cache */
static Pad pads[3];
static unsigned long prev_in;
static short cam_x, cam_y;             /* FF2 camera of the frame drawn */
static volatile unsigned long vbl_count;
/* a background layer: the area's columns are streamed into the 64-column
 * tilemap around the screen (tilemap column = area column & 63); every row
 * of the area fits the tilemap's height. A streamed column is written whole:
 * the area's rows, blank tiles below them, and a column outside the area
 * all blank, so an area switch needs no clear; filled[] keeps how many
 * chunks from the top of each tilemap column may hold tiles (the rest are
 * blank already, so only those are blanked again). */
typedef struct {
    unsigned long ram;                 /* tilemap */
    short dim, rows_per_chunk;         /* tile size; rows kept together in the tilemap layout */
    unsigned short col_bytes, chunk_bytes;
    short shift;                       /* log2 of dim */
    unsigned short blank;              /* blank tile code */
    const unsigned short *cols;        /* the area's columns: rows x (code, attribute) */
    const unsigned short *ix;          /* a later area's column -> its column in cols (each distinct once); 0: c */
    short ncols, rows;
    short loaded[64];
    unsigned char filled[64];
    short sx, sy;                      /* tilemap pixel at the screen's top left */
    short ok_first, ok_last;           /* columns first..last were all loaded by the last stream_columns
                                          (ok_first NOT_LOADED: unknown); cleared wherever loaded[] is */
    short wrap;                        /* the area's columns repeat every wrap columns (0: not) */
} Layer;
static Layer sc2 = { SC2_RAM, 16, 16, 64, 0x1000, 4, BLANK_SC2 }, sc3 = { SC3_RAM, 32, 8, 32, 0x800, 5, BLANK_SC3 };
#define NOT_LOADED 0x7FFF                /* loaded[]: the tilemap column holds no column of this area */
static volatile short bg_ready;        /* vblank may stream and scroll */
static volatile short bg_hidden;       /* the layers show the blank tilemaps until the screen's columns are in */
#define STREAM_HIDDEN_MAX 8            /* columns a layer streams a vblank while hidden */
#define STREAM_SHOWN_MAX 4             /* and while shown (scrolling needs one or two) */
static const StageArea *area;          /* the area whose backgrounds are loaded */
static volatile short area_pending = -1; /* an area load asked for these backgrounds */
static HudMap hud;                     /* FF2's HUD contents (players and clock) */
static HudMap panel_map;               /* the object panels' cells ($82:CEAF / $82:CEB4) */
static HudMap hud_show;                /* hud with the panels' cells over it (portrait cells blank): what draw_hud draws */
static HudPanel panels[3];             /* each player's object panel */
static Shell sh;                       /* the coin-op shell */
static ShellGame sg;                   /* its engine side */
static ShellEngine se;
#ifdef AUTO_START
#define shell_quiet 1                  /* no shell */
#else
static short shell_quiet;              /* this frame's shell_frame changed nothing but the pads */
#endif
static volatile short hud_ready;
static volatile short obj_back, obj_ready;
static volatile short obj_early;              /* the game's list: its base already written (the vblank flips only the palette) */
static const unsigned long obj_ram[3] = { OBJ_RAM_A, OBJ_RAM_B, OBJ_RAM_C };
/* The buffer the next sprite list is built in (obj_back: 0-2). A list made whole after the vblank meant
 * for it (the frame overran) still waits for its base when the next one starts: it is dropped, so no
 * buffer is written while its base is about to be or has been written. The vblank writes a list's base
 * and moves obj_back on to the next buffer, so a buffer is rewritten only two bases after its own, when
 * no model still reads it: MAME copies the list at the next vblank's start, JTCPS1 one entry a line from
 * about 20 lines into that vblank over the following frame (jtcps1_dma.v), the CPS-A within the frame
 * after its base. */
static volatile unsigned short *obj_take(void)
{
    __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
    obj_ready = 0;
    obj_early = 0;
    __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
    return (volatile unsigned short *)obj_ram[obj_back];
}
/* A list's end: a whole entry, x 0, y 0, code 0, attribute 0xFF00. JTCPS1's DMA (jtcps1_dma.v) copies an
 * entry's words in order and stops at the attribute word's 0xFF, so the mark entry's x, y and code stay in its
 * table with attribute 0 (palette 0, one tile) and are drawn; MAME stops before it. x 0 puts that tile left of
 * the CPS-A draw window (JTCPS1 obj_hpos 0x21-0x1CF, the screen from x 64), so no model shows it. */
static inline void obj_end(volatile unsigned short *o)
{
    o[0] = 0; o[1] = 0; o[2] = 0; o[3] = 0xFF00;
}
static unsigned short list_scroll[4];          /* scroll2 x, y, scroll3 x, y of the last finished game list */
static unsigned short shown_scroll[4];         /* the scroll of the list the vblank shows */
static volatile unsigned short *obj_built;     /* the sprite list build_objects wrote last */
#ifdef PRES_HASH
static volatile unsigned short *pres_list;     /* the sprite list written last, from its first entry */
#define PRES_LIST(p) (pres_list = (p))
#else
#define PRES_LIST(p) ((void)0)
#endif

/* 16 x 16 -> 32 unsigned (mulu.w: GCC calls __mulsi3 for a 32-bit product) */
static inline unsigned long mulu16(unsigned short a, unsigned short b)
{
    unsigned long r = a;
    __asm__("mulu.w %1,%0" : "+d"(r) : "d"(b) : "cc");
    return r;
}

/* long stores / copies once the address is even (a 68000 long access needs
 * only word alignment) */
/* n longs of v from d (an even address), written from the end down six at a
 * time (movem.l) */
static void fill_block(volatile void *d, unsigned long v, unsigned long n)
{
#ifdef __mc68000__
    volatile unsigned long *e = (volatile unsigned long *)d + n;
    __asm__ volatile("move.l %2,%%d1\n\tmove.l %%d1,%%d2\n\tmove.l %%d1,%%d3\n\tmove.l %%d1,%%d4\n"
                     "\tmove.l %%d1,%%d5\n\tmove.l %%d1,%%d6\n\tbra 2f\n"
                     "1:\tmovem.l %%d1-%%d6,-(%0)\n"
                     "2:\tsub.l #6,%1\n\tbcc 1b\n\taddq.l #6,%1\n\tbra 4f\n"
                     "3:\tmove.l %%d1,-(%0)\n"
                     "4:\tsubq.l #1,%1\n\tbcc 3b"
                     : "+a"(e), "+d"(n) : "d"(v) : "d1", "d2", "d3", "d4", "d5", "d6", "memory", "cc");
#else
    volatile unsigned long *p = d;
    while (n--) *p++ = v;
#endif
}

__attribute__((used, externally_visible)) void *memset(void *d, int c, unsigned long n)
{
    unsigned char *p = d;
    if (n >= 8) {
        unsigned long v = (unsigned char)c;
        v |= v << 8; v |= v << 16;
        if ((unsigned long)p & 1) { *p++ = (unsigned char)c; n--; }
        fill_block(p, v, n >> 2);
        p += n & ~3UL;
        n &= 3;
    }
    while (n--) *p++ = (unsigned char)c;
    return d;
}
__attribute__((used, externally_visible)) void *memcpy(void *d, const void *s, unsigned long n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    if (n >= 8 && !(((unsigned long)p ^ (unsigned long)q) & 1)) {
        if ((unsigned long)p & 1) { *p++ = *q++; n--; }
        for (; n >= 4; n -= 4, p += 4, q += 4)
            *(unsigned long __attribute__((may_alias)) *)p = *(const unsigned long __attribute__((may_alias)) *)q;
    }
    while (n--) *p++ = *q++;
    return d;
}

/* area column c's words (rows x (code, attribute)) */
static inline const unsigned short *col_words(const Layer *l, short c)
{
    return l->cols + mulu16(l->ix ? l->ix[c] : (unsigned short)c, (unsigned short)(l->rows * 2));
}

static short sc2_x_add;                 /* added to scroll2's x register (later.c: area 9's departure) */
#include "later.c"

/* ---- engine services ---- */

void eng_sound(uint8_t id) { extern void snd_send(unsigned char); snd_send(id); }   /* game/sandbox/sound.c */
void eng_score_hud(PlayerObj *p) { (void)p; }
void eng_lives_hud(PlayerObj *p) { (void)p; }
void phys_offscreen_block(uint16_t o) { (void)o; }
uint8_t eng_object_flags(uint16_t b) { (void)b; return 0; }
uint8_t eng_object_type(uint16_t b) { (void)b; return 0; }
uint16_t eng_object_x(uint16_t b) { (void)b; return 0; }
uint16_t eng_object_y(uint16_t b) { (void)b; return 0; }
void eng_hit_area(uint8_t f, uint16_t x, uint16_t w) { (void)f; (void)x; (void)w; }
void eng_object_event(uint16_t b, uint16_t s) { (void)b; (void)s; }
/* graphics sets ($80:823F): the set for a graphics address is that
 * address's index in the converted table gfx_keys (the converted frames are
 * keyed by it); 0xFF for an address without converted frames */
uint8_t eng_gfx_alloc(uint16_t key, uint8_t key_hi, uint16_t who)
{
    unsigned long a = ((unsigned long)key_hi << 16) | key;
    int lo = 0, hi = GFX_KEYS - 1;
    (void)who;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        if (gfx_keys[mid] == a) return (uint8_t)mid;
        if (gfx_keys[mid] < a) lo = mid + 1; else hi = mid - 1;
    }
    return later_gfx_alloc(a);
}
void eng_gfx_free(uint8_t set) { (void)set; }
/* background block copies ($80:A340: broken walls and obstacles, the scenery
 * animators): the street layer's cells the copied block touches, converted
 * per copy (stage_patches, tools/convert/build_stage_assets.py). The copy is
 * queued for the vblank, which writes the cells of the columns the tilemap
 * holds; a "keep" copy (FF2 writes it into its stage map too) is also kept
 * for the area, so a column streamed in later gets it again (bg_patch_column);
 * other copies are lost when their column is streamed again, as FF2's VRAM
 * copy is. An area switch (FF2 reloads the map) forgets them. */
#define BG_KEPT 16
#define BG_QUEUE 8
static const BgPatch *bg_kept[BG_KEPT];
static short n_kept;
static const BgPatch *bg_queue[BG_QUEUE];
static volatile short n_queued;
static short bg_qready, bg_qdraw;              /* the copies up to the last whole list / of the list shown next */
void eng_bg_copy(const BgCopy *c)
{
    short i;
    const BgPatch *p = 0;
    if (later) { later_copy(c); return; }
    for (i = 0; i < STAGE_PATCHES; i++) {
        const BgPatch *q = &stage_patches[i];
        if (q->area == world.adc6 && q->dst_x == c->dst_x && q->dst_y == c->dst_y && q->src_x == c->src_x &&
            q->src_y == c->src_y && q->width == c->width && q->rows == c->rows && !c->layer) { p = q; break; }
    }
    if (!p) { STATS->bg_misses++; return; }
    STATS->bg_copies++;
    if (c->keep) {
        for (i = 0; i < n_kept && bg_kept[i] != p; i++) ;
        if (i == n_kept && n_kept < BG_KEPT) bg_kept[n_kept++] = p;
    }
    __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");   /* the vblank takes queued copies */
    if (n_queued < BG_QUEUE) bg_queue[n_queued++] = p;
    __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
}
/* the palette objects ($25, $26): FF2 copies a colour set into its palette
 * buffer. The layers' colours in each state the copies make are converted
 * with the area (StageArea.state_pens: the palette cycle $26 copies set
 * ($7F:83C0 + $40 n, n = 0-2) into BG palettes 2 and 6, state n); the state
 * is loaded after the game frame (layer_state_frame) */
static short state_want = -1;
void eng_palette_copy(uint16_t src, uint16_t dst, uint16_t len)
{
    (void)len;
    if (dst == 0x207E && src >= 0x83C0 && !((src - 0x83C0) & 0x3F)) state_want = (short)((src - 0x83C0) >> 6);
    later_palette_copy(src, dst, &state_want);
}
/* the block table the area load built from bank $84 ($80:E977); indexes past
 * it (FF2 reads on into work RAM) count as no block */
static uint8_t blk(uint16_t i) { return i < sizeof area_maps.blocks ? area_maps.blocks[i] : 0xFF; }
/* the area's cells are in ROM: cells changed at run time ($80:F211, broken
 * obstacles) go in a small table that reads check first; an area load
 * ($80:A620) switches the cells and clears the table */
#define CELL_PATCHES 64
static uint16_t patch_at[CELL_PATCHES], patch_val[CELL_PATCHES];
static int n_patches;
static unsigned char patch_bits[512];  /* offsets below 4096 that have a patch */
#define PATCH_HASH 128                  /* open addressing over the patches: slot -> patch index + 1 (0: empty) */
static unsigned char patch_ix[PATCH_HASH];
#define PATCH_SLOT(o) ((unsigned short)(((o) >> 1) ^ ((o) >> 8)) & (PATCH_HASH - 1))
static const unsigned char *cells;
static unsigned short cells_len;
static const unsigned char *cells_bix;  /* a later area's: per 16 bytes its 16-byte block in cells (0: cells plain) */
#ifdef CELL_BYTES
static unsigned char cell_byte(uint16_t o) { return cells[((unsigned short)cells_bix[o >> 4] << 4) | (o & 15)]; }
#endif
static uint16_t cell(uint16_t o)
{
    int i;
    if (n_patches && (o >= 4096 || (patch_bits[o >> 3] & (1 << (o & 7)))))
        for (i = PATCH_SLOT(o); patch_ix[i]; i = (i + 1) & (PATCH_HASH - 1))
            if (patch_at[patch_ix[i] - 1] == o) return patch_val[patch_ix[i] - 1];
    if ((unsigned long)o + 1 >= cells_len) return 0;
#ifndef CELL_BYTES
    if (cells_bix) {   /* o is even (physics' and stage_cells_floor's offsets): o + 1 is in o's 16-byte block */
        const unsigned char *q = cells + (((unsigned short)cells_bix[o >> 4] << 4) | (o & 15));
        return (uint16_t)(q[0] | (q[1] << 8));
    }
#else
    if (cells_bix) return (uint16_t)(cell_byte(o) | (cell_byte((uint16_t)(o + 1)) << 8));   /* -DCELL_BYTES */
#endif
    return (uint16_t)(cells[o] | (cells[o + 1] << 8));
}
static void cell_set(uint16_t o, uint16_t v)
{
    int i, k;
    for (i = PATCH_SLOT(o); (k = patch_ix[i]) != 0 && patch_at[k - 1] != o; i = (i + 1) & (PATCH_HASH - 1)) ;
    if (k) { patch_val[k - 1] = v; return; }
    if (n_patches == CELL_PATCHES) return;          /* full: further changes are dropped */
    patch_ix[i] = (unsigned char)(n_patches + 1);
    patch_at[n_patches] = o; patch_val[n_patches] = v;
    n_patches++;
    if (o < 4096) patch_bits[o >> 3] |= (unsigned char)(1 << (o & 7));
}


/* FF2's area load hooks: $80:A56F (graphics) picks the area's backgrounds
 * and palettes, switched in by the main loop; $80:A620 (the cells
 * decompressed to $E000) the area's collision cells. */
static short pal_level;
/* FF2's area load ($80:D7C1 -> $80:D67C) runs with the screen off for as many frames as the SNES takes to
 * load the area entered: $244A's forced-blank frames, per area entered (areas 1-2: out/pres/door,
 * out/pres/area2; 3-22: captures/stages_2p frames.tsv). FF2's $244A holds level 1 for the fade-out's 4
 * frames, then those frames blank, then 5 at level 0 before the fade-in's level 1; this loop has the same 4
 * and 5 without them, so it holds the game for exactly that many frames after the load's frame: the screen
 * black, no game frame run (FF2's main loop is in the load). The SNES shows $244A a frame after the frame
 * that wrote it, but area_next's screen off ($80:800C) is written to $2100 in the vblank before the load's
 * frame is shown, so the 4th level-1 frame never reaches the screen: FF2 shows 3 frames at level 1, then
 * F + 6 black (INIDISP writes by scanline, areas 6, 7, 8, 18); here the 4th level-1 frame (tick_a $3B,
 * area_next at $3C) is shown at level 0 */
static const unsigned char load_frames[23] = {
    45, 48, 34, 39, 41, 45, 24, 51, 49, 36, 47, 25, 43, 38, 39, 41, 38, 35, 55, 41, 41, 36, 34
};
/* the other loads, from FF2's INIDISP writes by scanline (ours: the frames black or at $244A $8F without a hold):
 * - the game's first area (load_frames[0]: area 0's 45 frames off): from the select screen 50 frames black
 *   (45 off, 5 at level 0), ours 7 after the select's last frame: LOAD_SELECT; from the title into the demo 47
 *   black, the demo at level 15 with no fade-in, ours 6 after the title's last frame: LOAD_DEMO;
 * - area_restart (the continue screen's pick, $80:D869): area 0 57 frames black from the continue screen's
 *   last frame (51 off, 5 at level 0, the screen off before the last continue frame is shown), ours 4:
 *   load_frames[area] + LOAD_RESTART;
 * - the ending's scene loads ($80:CF65, $80:CA38: $244A $8F frames, FF2 against ours): area 32 20 / 4, 33 7 / 2,
 *   34 8 / 2, 35 7 / 2, 36 13 / 6, 24 24 / 9 (all three versions); the credits' start ($80:D203: the screen
 *   off, the video memory cleared, on again: 1 frame at $8F, ours 0): end_dark */
#define LOAD_SELECT 43
#define LOAD_DEMO 41
#define LOAD_RESTART 8
/* the scene between stages ($80:D160, after areas 2 and 16; INIDISP by scanline, segments 1 and 34): FF2 shows 3
 * frames at level 1 (the fade-out), 7 off, the story at level 15 (866 / 898 frames: 2 + 32 per line of
 * $83:E36A / $83:E4C2), then the next area's load as after a fade-out (41 / 37 off, 4 at level 0: load_frames + 6).
 * Here area_next's frame sets the scene up (tick_a $3C, the frame before shown black), SCENE_HOLD frames run no
 * game step (FF2's set-up and the text's screen clear wait for frames), then one pass of the loop a game step:
 * the text's screen on shown with its own step, the step that reads the text's end ($FFFF) shown black (the
 * loop's end and its screen off come first), the load's hold load_frames[area] from the loop's last step; a
 * Start ends the loop on the step that reads it, one frame after FF2 shows black: one more frame held */
#define SCENE_HOLD 5
static const unsigned char ending_load[14] = {   /* areas 23-36 */
    0, 15, 0, 0, 0, 0, 0, 0, 0, 16, 5, 6, 5, 7
};
static short load_hold;
static short load_next;                          /* area_next's load: area_switch blanks with the switch frame's list */
static short demo_on;
static short end_dark;                           /* the credits' start: this frame at level 0, the next one held */
static short hud_wait;                           /* game_enter: the start frame posts no HUD cells */
static int hud_carry;                            /* the HUD's change held over from that frame */
static short scene_on;                           /* the scene between stages drawn: 1 in it, 2 its last step (scene_draw) */
static short list_blank;                         /* the game list has no sprites: while scene_on, and the step that ends
                                                    the ending (ending_scroll) */
static __attribute__((noinline)) void sandbox_hook(uint32_t pc, uint16_t a)
{
    later_trace(pc, a);                                         /* the bonus stages' messages */
    if (pc == 0x8180DA) snd_area_music((unsigned char)(a - 0x10));   /* the music start ($81:80DA: upload $10-$24 = song block 0-20; $F2 in the demo play), game/sandbox/sound.c */
#ifdef ENDING_PICS
    if (pc == 0x808FE4 && world.lv.loop_phase == AREA_ENDING) endpic_hide();   /* the screen cleared: the credits on black */
#endif
    if (pc == 0x80A56F) {
        area_pending = world.adc6;
        if (world.lv.loop_phase == AREA_FADE_OUT && world.adc6 < sizeof load_frames) {   /* an area entered by area_next */
            load_hold = load_frames[world.adc6];
            load_next = 1;
        } else if (world.lv.loop_phase == AREA_SCENE && world.adc6 < sizeof load_frames) {   /* after the scene */
            load_hold = (short)(load_frames[world.adc6] + !scene_text_done(&world));
            load_next = 1;
        } else if (world.lv.loop_phase == AREA_STOPPED && world.adc6 < sizeof load_frames)   /* area_restart */
            load_hold = (short)(load_frames[world.adc6] + LOAD_RESTART);
        else if (world.lv.loop_phase == AREA_ENDING && world.adc6 >= 23 && world.adc6 < 23 + sizeof ending_load)
            load_hold = ending_load[world.adc6 - 23];
    }
    else if (pc == 0x80801E && world.lv.loop_phase == AREA_ENDING) { end_dark = 1; load_hold = 1; }   /* the credits' start */
    else if (pc == 0x80800C) pal_level = 0;                     /* screen off */
#ifdef ENDING_TEXT
    else if (pc == 0x80210C && world.lv.loop_phase == AREA_ENDING) ending_font = a == 4 ? 1024 : 0;   /* the ending's BG3
                                                                   character base (the scene between stages: base 2) */
    else if (pc == 0x808FE4 && ending_on && world.lv.loop_phase == AREA_ENDING)   /* the text layer cleared */
        fill_block((volatile void *)0x920000UL, 0x4bffUL << 16, 4096);
#endif
    else if (pc == 0x80D7AF || pc == 0x80D6D0) {                 /* fade-out, fade-in */
        pal_level = (short)a;
        if (pc == 0x80D7AF && world.tick_a == 0x3B) pal_level = 0;   /* the fade-out's last frame: area_next's screen off comes first */
        if (pc == 0x80D6D0 && demo_on) pal_level = 15;   /* FF2's demo comes on whole after its load, with no fade-in */
    }
    else if (pc == 0x80A620) {
        n_patches = 0;
        memset(patch_bits, 0, sizeof patch_bits);
        memset(patch_ix, 0, sizeof patch_ix);
        const StageArea *sa = stage_area(world.adc6);
        if (sa) {
            const unsigned char *blk;
            cells = sa->cells;
            cells_len = sa->cells_len;
            cells_bix = later_cells_bix(world.adc6, &blk);
            if (cells_bix) cells = blk;
        } else cells_len = 0;
        phys.cells = cells; phys.cells_len = cells_len; phys.cells_bix = cells_bix;   /* physics reads them inline */
    }
}
/* the engine's hooks (about 3 a frame): the pcs sandbox_hook and later_trace test go on, any other returns at once,
 * without sandbox_hook's register saves and compare chain; tools/build/check_trace_pcs.py (build_sandbox.sh) fails
 * the build when a pc either tests is missing here */
static void sandbox_trace(uint32_t pc, uint16_t a)
{
    switch (pc) {
    case 0x829AD5: case 0x82C718: case 0x82C991: case 0x82C9B8: case 0x82C9CC: case 0x82D08F:   /* later_trace */
    case 0x80210C: case 0x80800C: case 0x80801E: case 0x808FE4: case 0x80A56F: case 0x80A620:   /* sandbox_hook */
    case 0x80D6D0: case 0x80D7AF: case 0x8180DA:
        sandbox_hook(pc, a);
        return;
    default:
        return;
    }
}

/* a fresh game as FF2's character select leaves it before the first area
 * start ($80:D67C; the boot recording's $80:DB6D entry): each player slot
 * holds its character, index, buttons and extend score with +AB = 4
 * (joining) or 0 (not in the game), everything else is set up by the area
 * start. The buttons, extend score, difficulty $ADD0 / $ADD1 and seed come
 * from start_state.h (player 3: player 1's buttons), the characters
 * and who is in from the shell (sg: the select's picks). */
static void hud_health_bar(World *w, uint16_t holder, uint16_t obj);   /* the HUD panels' queue */
static __attribute__((noinline)) void game_init(void)
{
    int i;
    memset(&world, 0, sizeof world);
    memset(&phys, 0, sizeof phys);
    for (i = 0; i < 2; i++) {
        const StartPlayer *m = &start_player[i];
        PlayerObj *p = &players[i];
        memset(p, 0, sizeof *p);
        p->base = (uint16_t)(0x1000 + i * 0xB8);
        p->chr = m->chr;
        p->index = (uint8_t)i;
        p->fab = 4;
        p->extend_at = m->extend_at;
        p->btn_attack = m->btn_attack;
        p->btn_jump = m->btn_jump;
        p->btn_third = m->btn_third;
        world.players[i] = p;
    }
    {                                                    /* player 3: player 1's buttons and extend score */
        PlayerObj *p = &players[2];
        memset(p, 0, sizeof *p);
        p->base = P3_BASE;
        p->index = 2;
        p->extend_at = players[0].extend_at;
        p->btn_attack = players[0].btn_attack;
        p->btn_jump = players[0].btn_jump;
        p->btn_third = players[0].btn_third;
        world.players[2] = p;
    }
    for (i = 0; i < 3; i++) {
        players[i].chr = sg.chr[i];
        players[i].fab = (uint8_t)(sg.joined[i] ? 4 : 0);
    }
    if (sg.joined[2]) world.player_count = 3;
    for (i = 0; i < 14; i++) {
        memset(&enemies[i], 0, sizeof enemies[i]);
        enemies[i].base = (uint16_t)(0x1170 + i * 0xB7);
        world.enemies[i] = &enemies[i];
    }
    phys.block = blk; phys.cell = cell; phys.cell_set = cell_set; phys.bodies = bodies; phys.body_count = 14;
    phys.blocks = area_maps.blocks; phys.blocks_len = sizeof area_maps.blocks;   /* as blk() reads */
    phys.patches = &n_patches; phys.patch_bits = patch_bits;   /* cell()'s patches, read live (phys.cells: the area's) */
    phys.screen_w = VIEW_W;
    phys.cell_cache = &cell_cache; physics_cells_changed(&phys);   /* the cells by square (cell_collide) */
    world.phys = &phys;
    world.seed = START_SEED;
    world.level_base = START_LEVEL_BASE;
    world.options = START_OPTIONS;                             /* the options' difficulty (the ending's scenes) */
    world.lv.add1 = START_LEVEL_ADD1;
    world.adc6 = START_AREA;
    anim_serial = START_ANIM_SERIAL;
    eng_trace = sandbox_trace;
    eng_health_bar = hud_health_bar;                           /* the HUD panels' queue */
#ifdef ENDING_TEXT
    eng_ending_text = ending_text;
    eng_extra_credits = port_credits;
    eng_extra_credits_n = (uint8_t)(sizeof port_credits / sizeof port_credits[0]);
    eng_extra_credits_at = 56;                  /* after FF2's last block (SPECIAL THANKS ... USHI) */
    eng_text_from = "CHALLENGE THE OTHER MODE!";  /* the closing words of the shorter endings (1 continue or more) */
    eng_text_to = "TRY WITH FEWER CONTINUES!";
#endif
}

/* $80:D67C for the first area. FF2 enters every area this way (each area
 * list holds one entry, so area_next always goes on to the next $ADC6), so
 * any area can start the game; only a stage's first area ($ADCC = 1) refills
 * the players' health and shows the title card, so an area further in gets
 * full health here instead. */
static void game_start(void)
{
    int i;
    area_start(&world);
    if (world.lv.area_kind != 1)
        for (i = 0; i < 3; i++) players[i].health = players[i].health_max;
}

/* ---- input: CPS-1 joysticks -> FF2 pad records ---- */

/* the three pads, active high (player k in bits 8k..8k+7; player 3's coin 3
 * and start bits left out) */
/* the inputs, active high, as the last vblank sampled them (vblank: every
 * input a frame uses is read at one moment, right after the frame starts) */
__attribute__((used, externally_visible)) volatile unsigned short in_sys, in_p12;   /* (the replay latch reads them by name) */
__attribute__((used, externally_visible)) volatile unsigned char in_p3;
static volatile unsigned char in_dsw[3];
/* and as the main loop took them at the frame's start (interrupts off: one vblank's) */
static unsigned short f_sys, f_p12;
static unsigned char f_p3, f_dsw[3];
#define HW_PADS() ((unsigned long)f_p12 | ((unsigned long)(f_p3 & 0x3F) << 16))
#ifdef CHECK_HASH
/* a check build (not FF2): the input comes from a script keyed by the game
 * frame, so builds of any speed play the same game, and a running hash of
 * the game state and of what is drawn is kept in the stats.
 * CHECK_HASH=1: tools/mame/sandbox.lua's long play (4 s cycles of 2.5 s
 * walking right and 1.5 s punching, player 2 half a cycle later);
 * CHECK_HASH=2: both players walk right and punch every 20 frames (with
 * PLAYERS=3 player 3 as well; in the long play a quarter cycle after
 * player 1) */
static unsigned long game_frames;
static unsigned long script_in(void)
{
    unsigned long f = game_frames;
    unsigned long in = 0;
    int p;
    for (p = 0; p < world_players(&world); p++) {
        unsigned short b = 0;
#if CHECK_HASH == 2
        if (f > 30) b |= 0x01;
        if (f > 30 && f % 20 < 2) b |= 0x10;
#else
        unsigned long c = (f + (p == 1 ? 120 : p == 2 ? 60 : 0)) % 240;   /* player 3 a quarter cycle after player 1 */
        if (f > 30 && c < 150) b |= 0x01;
        if (f > 30 && c >= 150 && f % 16 < 2) b |= 0x10;
#endif
        in |= (unsigned long)b << (p * 8);
    }
    return in;
}
static unsigned long check_mix(unsigned long h, const void *p, unsigned long n)
{
    const unsigned char *b = p;
    while (n--) h = ((h << 5) | (h >> 27)) + *b++;
    return h;
}
/* check_mix over n objects of sz bytes, each Anim's fbox / fatt (at offset an) taken as 0: C-only values derived from
 * the frame, kept in what was alignment padding */
static unsigned long check_mix_objs(unsigned long h, const void *p, unsigned short n, unsigned short sz, unsigned short an)
{
    const unsigned char *b = p;
    unsigned short i, k, o1 = (unsigned short)(an + __builtin_offsetof(Anim, fbox)), o2 = (unsigned short)(an + __builtin_offsetof(Anim, fatt));
    for (i = 0; i < n; i++)
        for (k = 0; k < sz; k++, b++) h = ((h << 5) | (h >> 27)) + (k == o1 || k == o2 ? 0 : *b);
    return h;
}
/* each game frame's running hash, by frame & 63 (read by sandbox.lua once
 * the frame is two behind check_frame) */
#define CHECK_RING ((volatile unsigned long *)0xFFFA00)
#define PAD_IN() script_in()
#elif defined(BOT)
/* -DBOT (a check, not FF2): the play bot (game/sandbox/bot.c) gives the
 * input of the players in bot_mask from the game state, as
 * tools/bot/bot_host.c plays it on the PC (the others' from the hardware);
 * its frame count is the game_step calls made since the game's start */
static unsigned long bot_steps;
static unsigned char bot_passive;      /* players the bot walks but never lets fight (Stats.bot_ctl bits 4-6) */
/* each boot frame's inputs as the hardware would give them, by boot frame &
 * 127, 8 bytes: coins, starts, the shell's pads (ShellInput), the game's pads
 * (0 in a frame without a game step); tools/mame/sandbox.lua INPUT_LOG=<file>
 * writes them out and SANDBOX_PLAY=replay plays them into a build without
 * the bot (the same game, step for step) */
#define INPUT_RING ((volatile unsigned char *)0xFFF400)
static unsigned long bot_pads(void)
{
    unsigned long m = (bot_mask & 1 ? 0xFFUL : 0) | (bot_mask & 2 ? 0xFF00UL : 0) | (bot_mask & 4 ? 0xFF0000UL : 0);
    unsigned long q = (bot_passive & 1 ? 0x70UL : 0) | (bot_passive & 2 ? 0x7000UL : 0) | (bot_passive & 4 ? 0x700000UL : 0);
    unsigned long in = (bot_input(&world, bot_steps) & m & ~q) | (HW_PADS() & ~m);
    volatile unsigned char *r = INPUT_RING + ((STATS->boot_frame - 1) & 127) * 8;
    r[5] = (unsigned char)in; r[6] = (unsigned char)(in >> 8); r[7] = (unsigned char)(in >> 16);
    return in;
}
#define PAD_IN() bot_pads()
#else
#define PAD_IN() HW_PADS()
#endif

/* PAD_IN(): a byte per player, active high (player k in bits 8k..8k+7) */
#ifndef AUTO_START
#include "demo_assets.h"
static short demo_on;
static unsigned short demo_step;
/* the demo played (demo_start): its pads, length and digest; demo2 (two players) with the Players DIP on 2 (C5 Off) */
static const unsigned char (*demo_pads_of)[3];
static unsigned short demo_steps_of;
static unsigned long demo_digest_of;
/* the attract's demo play: the recorded pads of the step */
static unsigned long demo_pads(void)
{
    const unsigned char *d = demo_pads_of[demo_step < demo_steps_of ? demo_step : demo_steps_of - 1];
    demo_step++;
    return (unsigned long)d[0] | ((unsigned long)d[1] << 8) | ((unsigned long)d[2] << 16);
}
#define GAME_PADS(run) ((run) == 3 ? demo_pads() : PAD_IN())
#else
#define GAME_PADS(run) PAD_IN()
#endif
/* run 3: the attract's demo step (its recorded pads), else the frame's */
static void read_pads(int run)
{
    unsigned long in = GAME_PADS(run), now_new = in & ~prev_in;
    int i;
    prev_in = in;
    for (i = 0; i < 3; i++, in >>= 8, now_new >>= 8) {
        unsigned char b = (unsigned char)in, nb = (unsigned char)now_new;
        const PlayerObj *p = &players[i];
        unsigned short held, pressed = 0;
        if (!b) { pads[i].held = pads[i].now = pads[i].pressed = 0; continue; }   /* no input (nb is within b) */
        held = (unsigned short)((b & 0x0F) << 8);                                  /* right, left, down, up: $0100-$0800 */
        if (b & 0x10) held |= p->btn_attack;
        if (b & 0x20) held |= p->btn_jump;
        if (nb & 0x70) {
            if (nb & 0x10) pressed |= p->btn_attack;
            if (nb & 0x20) pressed |= p->btn_jump;
            if (nb & 0x40) pressed |= p->btn_third;   /* (0 when the character has none) */
        }
        pads[i].held = held;
        pads[i].now = pressed;
        pads[i].pressed = pressed;
    }
}

/* ---- drawing ---- */

/* each player's hair pieces' palette: its own, or pal_map[$00] (see PLAYER_PAL0) */
static unsigned short hair_pal[3] = { PLAYER_PAL0, PLAYER_PAL0 + 1, PLAYER_PAL0 + 2 };

/* frames by key: an open hash table of indexes (0xFFFF empty), built once */
#define FR_SIZE 2048
static unsigned short fr_index[FR_SIZE];
static unsigned short fr_hash(unsigned long key)
{
    return (unsigned short)((unsigned short)(mulu16((unsigned short)(key >> 16), 0x7F4B) ^ mulu16((unsigned short)key, 0x9E37)) >> 5);
}
static void frame_index_init(void)
{
    unsigned short i, h;
    memset(fr_index, 0xFF, sizeof fr_index);
    for (i = 0; i < FRAME_COUNT + FRAMES2; i++) {
        for (h = fr_hash(frame_at(i)->key); fr_index[h] != 0xFFFF; h = (h + 1) & (FR_SIZE - 1)) ;
        fr_index[h] = i;
    }
}
static unsigned short found_index;    /* the index find_frame_search found */
static const Frame *find_frame_search(unsigned long key)
{
    unsigned short h, i;
    for (h = fr_hash(key); (i = fr_index[h]) != 0xFFFF; h = (h + 1) & (FR_SIZE - 1))
        if (frame_at(i)->key == key) { found_index = i; return frame_at(i); }
    return 0;
}

/* the frame of a slot's part (2 * slot + main): an object keeps a frame for
 * several game frames, so the last key's frame is kept */
#define PARTS (2 * (P3_SLOT + 1))       /* two parts a slot: players 1-2, enemies, player 3 */
#define PART_BITS 6                     /* build_objects' sort key: the part's bits */
static short frame_ext[FRAME_COUNT + FRAMES2][6];   /* where a part lies wholly on screen (frame_ext_init) */
typedef struct {
    unsigned long key;
    const Frame *frame;
    const short *ext;                  /* its frame_ext row (the index taken once per new key) */
    unsigned char hair, set;           /* its frame_hair; the memo holds a key */
    short pad;                         /* 16 bytes */
} Memo;
static Memo memo[PARTS];
static const Frame *find_frame(Memo *m, unsigned long key)
{
    if (!m->set || m->key != key) {
        m->key = key;
        m->frame = find_frame_search(key);
        m->ext = m->frame ? frame_ext[found_index] : 0;
        m->hair = m->frame && found_index < FRAME_COUNT ? frame_hair[found_index] : 0;
        m->set = 1;
    }
    return m->frame;
}

/* a frame's pieces (dx, dy, code) as sprite entries x0 + dx (flipped:
 * x0 - dx), y0 + dy, code, attr; cnt > 0. The 68000 loop uses post-increment
 * moves (GCC turns the C loop's into indexed ones, a third slower). */
#ifdef BO_C                            /* bo_emit has these loops inline */
static volatile unsigned short *emit_pieces(volatile unsigned short *o, const short *q, unsigned short cnt,
                                            short x0, short y0, unsigned short attr)
{
#ifdef __mc68000__
    short t, n = (short)(cnt - 1);
    __asm__ volatile("1:\tmove.w (%1)+,%3\n\tadd.w %4,%3\n\tmove.w %3,(%0)+\n"
                     "\tmove.w (%1)+,%3\n\tadd.w %5,%3\n\tmove.w %3,(%0)+\n"
                     "\tmove.w (%1)+,(%0)+\n\tmove.w %6,(%0)+\n\tdbra %2,1b"
                     : "+a"(o), "+a"(q), "+d"(n), "=&d"(t) : "d"(x0), "d"(y0), "d"(attr) : "memory", "cc");
#else
    for (; cnt; cnt--) { *o++ = (unsigned short)(x0 + *q++); *o++ = (unsigned short)(y0 + *q++); *o++ = (unsigned short)*q++; *o++ = attr; }
#endif
    return o;
}
static volatile unsigned short *emit_flipped(volatile unsigned short *o, const short *q, unsigned short cnt,
                                             short x0, short y0, unsigned short attr)
{
#ifdef __mc68000__
    short t, n = (short)(cnt - 1);
    __asm__ volatile("1:\tmove.w %4,%3\n\tsub.w (%1)+,%3\n\tmove.w %3,(%0)+\n"
                     "\tmove.w (%1)+,%3\n\tadd.w %5,%3\n\tmove.w %3,(%0)+\n"
                     "\tmove.w (%1)+,(%0)+\n\tmove.w %6,(%0)+\n\tdbra %2,1b"
                     : "+a"(o), "+a"(q), "+d"(n), "=&d"(t) : "d"(x0), "d"(y0), "d"(attr) : "memory", "cc");
#else
    for (; cnt; cnt--) { *o++ = (unsigned short)(x0 - *q++); *o++ = (unsigned short)(y0 + *q++); *o++ = (unsigned short)*q++; *o++ = attr; }
#endif
    return o;
}
#endif

/* FF2's per-piece off-screen cull ($80:83A0's writer): a piece whose screen
 * x + $20 >= $120 ($80:84A9: x outside -32..287) or y + $20 >= $F8
 * ($80:84EA: y outside -32..215) takes no OAM entry. CPS-1 sprite
 * coordinates wrap at 512, so without it a piece far past one edge comes
 * back on the other. Here x is widened like the art: screen x -48..431
 * (sprite x - OBJ_X0), y as FF2's (sprite y - OBJ_Y0 - SPR_DY). A part
 * whose frame lies wholly inside keeps the fast loops: frame_ext holds, per
 * frame, the origins x0 (unflipped, flipped) and y0 for that as a low end
 * and a span (x0 - low <= span, unsigned). */
#define CULL_X0 (-48)
#define CULL_X1 431
#define CULL_Y0 (-32)
#define CULL_Y1 215
static void frame_ext_init(void)
{
    unsigned short i, k;
    for (i = 0; i < FRAME_COUNT + FRAMES2; i++) {
        const Piece *p = frame_at(i)->pieces;
        short *e = frame_ext[i], x0 = 0x7FFF, x1 = -0x7FFF, y0 = 0x7FFF, y1 = -0x7FFF, sx, sy;
        for (k = 0; k < frame_at(i)->count; k++) {
            if (p[k].dx < x0) x0 = p[k].dx;
            if (p[k].dx > x1) x1 = p[k].dx;
            if (p[k].dy < y0) y0 = p[k].dy;
            if (p[k].dy > y1) y1 = p[k].dy;
        }
        if (!frame_at(i)->count) x0 = x1 = y0 = y1 = 0;
        sx = (short)(CULL_X1 - CULL_X0 - (x1 - x0)); sy = (short)(CULL_Y1 - CULL_Y0 - (y1 - y0));
        e[0] = (short)(CULL_X0 + OBJ_X0 - x0); e[2] = (short)(CULL_X0 + OBJ_X0 + x1); e[1] = e[3] = sx;
        e[4] = (short)(CULL_Y0 + OBJ_Y0 + SPR_DY - y0); e[5] = sy;
        if (sx < 0) e[0] = e[2] = 0x7FFF, e[1] = e[3] = 0;           /* wider than the screen: never wholly on it */
        if (sy < 0) e[4] = 0x7FFF, e[5] = 0;
    }
}
/* the pieces one by one, those on screen only, at most *max; flipped: x0 - dx.
 * xs, ys: the origin less the cull's low ends, so a piece is kept when
 * xs +/- dx and ys + dy are within the spans (unsigned) */
#define CULL_LOOP(NEG) \
    __asm__ volatile("1:\tmove.w (%1)+,%%d0\n" NEG "\tadd.w %4,%%d0\n\tcmp.w %7,%%d0\n\tbhi 2f\n" \
                     "\tmove.w (%1)+,%%d1\n\tadd.w %5,%%d1\n\tcmp.w %8,%%d1\n\tbhi 3f\n" \
                     "\tadd.w %9,%%d0\n\tmove.w %%d0,(%0)+\n\tadd.w %10,%%d1\n\tmove.w %%d1,(%0)+\n" \
                     "\tmove.w (%1)+,(%0)+\n\tmove.w %6,(%0)+\n\tsubq.w #1,%3\n\tbeq 4f\n\tdbra %2,1b\n\tbra 4f\n" \
                     "2:\taddq.l #4,%1\n\tdbra %2,1b\n\tbra 4f\n3:\taddq.l #2,%1\n\tdbra %2,1b\n4:" \
                     : "+a"(o), "+a"(q), "+d"(n), "+d"(left) \
                     : "d"(xs), "d"(ys), "d"(attr), "i"(CULL_X1 - CULL_X0), "i"(CULL_Y1 - CULL_Y0), \
                       "i"(OBJ_X0 + CULL_X0), "i"(OBJ_Y0 + SPR_DY + CULL_Y0) : "d0", "d1", "memory", "cc")
static volatile unsigned short *emit_culled(volatile unsigned short *o, const short *q, unsigned short cnt,
                                            short x0, short y0, unsigned short attr, short flip, unsigned short *max)
{
    unsigned short left = *max;
    short xs = (short)(x0 - OBJ_X0 - CULL_X0), ys = (short)(y0 - OBJ_Y0 - SPR_DY - CULL_Y0);
    if (!cnt || !left) return o;
#ifdef __mc68000__
    {
        short n = (short)(cnt - 1);
        if (flip) CULL_LOOP("\tneg.w %%d0\n");
        else CULL_LOOP("");
    }
#else
    for (; cnt && left; cnt--, q += 3) {
        unsigned short xr = (unsigned short)(flip ? xs - q[0] : xs + q[0]);
        if (xr > CULL_X1 - CULL_X0 || (unsigned short)(ys + q[1]) > CULL_Y1 - CULL_Y0) continue;
        *o++ = (unsigned short)(xr + OBJ_X0 + CULL_X0); *o++ = (unsigned short)(ys + q[1] + OBJ_Y0 + SPR_DY + CULL_Y0);
        *o++ = (unsigned short)q[2]; *o++ = attr;
        left--;
    }
#endif
    *max = left;
    return o;
}

/* one part to draw (16 bytes): what the emission needs, made in the part pass */
typedef struct {
    unsigned long key;                 /* the frame's key */
    short x0, y0;                      /* the sprite origin (flipped: x - 16) */
    uint8_t attr;                      /* CPS-1 palette (pal_map's 0xFF: none) */
    uint8_t own;                       /* a player's own colours: its index + 1 (its hair pieces then hair_pal) */
    uint8_t facing, tag;
    uint8_t part, pad;                 /* memo index: 2 * slot + main */
    uint16_t who;
} Drawn;

/* $82:E211 (the upload scheduler, once a frame is loaded) sets +5B = +2D: a
 * flash written to +5B shows until the object's next frame; a frame counts as
 * loaded when the record pointer, the serial or the timer moved up */
static struct { uint16_t ptr, serial; uint8_t timer, pad[3]; } seen_anim[P3_SLOT + 1];   /* 8 bytes */

static inline uint8_t drawn_pal(int i, const Anim *an, uint8_t f2d, uint8_t *f5b)
{
    if (an->ptr != seen_anim[i].ptr || an->serial != seen_anim[i].serial || an->timer > seen_anim[i].timer)
        *f5b = f2d;
    seen_anim[i].ptr = an->ptr; seen_anim[i].serial = an->serial; seen_anim[i].timer = an->timer;
    return *f5b;
}

static int slot_of(uint16_t base)
{
    int k;
    if (base == P1_BASE) return 0;
    if (base == P2_BASE) return 1;
    if (base == P3_BASE && world.player_count == 3) return P3_SLOT;
    for (k = 0; k < 14; k++) if (enemies[k].base == base) return 2 + k;   /* $1170 + k * $B7 */
    return -1;
}

/* FF2's per-object draw ($82:E2C5, $82:E3A2), for the CPS-1:
 * - an object with +00 bit 6 or +34 bit 7 is not drawn by itself; the main
 *   sprite needs +32 and +34 bit 0, the overlay bit 1 (FF2 tests +33, which
 *   is +32 once the tiles are uploaded);
 * - an object holding another (+73; game_frame has placed it, $82:E366)
 *   draws it whatever the held object's +34 bit 7, right in front of itself
 *   when the holder has +34 bit 6, else right behind;
 * - the main sprite: graphics set +2C, frame +36, at x + the shake offset
 *   ($82:FDB2[+2B], +2B stepped each frame up to the $8000 end), depth -
 *   height, palette id +5B; the overlay: set +39, frame +3F, at +44 and
 *   +48 - +4C, palette id +3A (copied to +63), in front of the main sprite;
 * - objects in order of depth +15, the nearest in front.
 * Players (PlayerObj) and enemies (Enemy) name these fields alike; the
 * macros below read them straight from either. A player's main sprite drawn
 * with its own +2D takes its slot palette (PLAYER_PAL0 + k, its hair pieces
 * hair_pal[k]); everything else FF2's id through pal_map. */
#define D_HELD 1                       /* Drawn.tag: the main sprite of a held object */
static unsigned char held_at[P3_SLOT + 1];     /* build_objects: the slots held this frame (cleared after) */

#define D_BOSS 2                       /* the main sprite of the boss (type $0A) */
/* a holder (active, drawn, holding H) gives the held slot its depth */
#define HOLD_DEPTH(O, I, H)                                                                  \
    do {                                                                                     \
        if (H && (O->flags & 0xC0) == 0x80 && !(O->f34 & 0x80)) {                            \
            short j_ = (short)slot_of(H);                                                    \
            if (j_ >= 0 && j_ != (I)) {                                                      \
                hold_depth[j_] = ((long)O->y << 2) + 2 + ((O->f34 & 0x40) ? 1 : -1);          \
                held_at[j_] = 1;                                                             \
                held++;                                                                      \
            }                                                                                \
        }                                                                                    \
    } while (0)
/* slot I's parts: the overlay, then the main sprite (BOSS: its tag; OWN: the
 * player's index + 1, 0 for an enemy) */
#define SLOT_PARTS(O, I, BOSS, OWN)                                                          \
    do {                                                                                     \
        uint8_t f34_ = O->f34, af_ = (uint8_t)(O->an.flags & f34_);                          \
        long depth_;                                                                         \
        short shake_ = 0;                                                                    \
        Drawn *first_ = dp;                                                                  \
        if (held && held_at[I]) depth_ = hold_depth[I];                                      \
        else if ((O->flags & 0x40) || (f34_ & 0x80)) break;                                  \
        else depth_ = ((long)O->y << 2) + 2;                                                 \
        if (O->f2b) {                                         /* $82:E323 */                 \
            uint16_t sv_ = data16(0x82FDB2u + (uint16_t)((uint8_t)(O->f2b + 1) << 1));      \
            O->f2b = (uint8_t)(O->f2b + 1);                                                  \
            if (sv_ == 0x8000) O->f2b = 0;                                                   \
            else shake_ = (short)(O->facing ? -(short)sv_ : (short)sv_);                     \
        }                                                                                    \
        if (af_ & 2) {                                        /* the overlay, in front */    \
            short x_ = WIDEN_X(O->ox - cam_x);                                               \
            dp->key = ((unsigned long)(unsigned short)((O->ov_pal << 8) | O->ov_entry_bank) << 16) | O->ov_entry; \
            dp->facing = O->facing;                                                          \
            dp->x0 = (short)(x_ + (dp->facing ? OBJ_X0 - 16 : OBJ_X0));                      \
            dp->y0 = (short)(O->oy - O->oz + (OBJ_Y0 + SPR_DY) - cam_y);                     \
            dp->attr = cur_pal_map[O->ov_prio]; dp->own = 0; dp->tag = 0;                    \
            if (dp->attr == 0xFF) dp->attr = later_pal_slot(O->ov_prio);                     \
            pal_used |= 1UL << (dp->attr & 31);                                              \
            dp->part = (uint8_t)(2 * (I)); dp->who = O->base;                                \
            dp->pad = (uint8_t)((O->draw & 0x3000) != 0x3000);                               \
            dp++;                                                                            \
            overlays++;                                                                      \
        }                                                                                    \
        if (af_ & 1) {                                                                       \
            uint8_t pal_ = drawn_pal(I, &O->an, O->f2d, &O->f5b);                            \
            short x_ = WIDEN_X(O->x + shake_ - cam_x);                                       \
            dp->key = ((unsigned long)(unsigned short)((O->f2c << 8) | O->an.frame_bank) << 16) | O->an.frame; \
            dp->facing = O->facing;                                                          \
            dp->x0 = (short)(x_ + (dp->facing ? OBJ_X0 - 16 : OBJ_X0));                      \
            dp->y0 = (short)(O->y - O->height + (OBJ_Y0 + SPR_DY) - cam_y);                  \
            if ((OWN) && pal_ == O->f2d) { dp->attr = (uint8_t)(PLAYER_PAL0 + (OWN) - 1); dp->own = (uint8_t)(OWN); } \
            else {                                                                           \
                dp->attr = cur_pal_map[pal_]; dp->own = 0;                                   \
                if (dp->attr == 0xFF) dp->attr = later_pal_slot(pal_);                       \
                pal_used |= 1UL << (dp->attr & 31);                                          \
            }                                                                                \
            dp->part = (uint8_t)(2 * (I) + 1); dp->who = O->base;                            \
            dp->pad = (uint8_t)((O->draw & 0x3000) != 0x3000);                               \
            dp->tag = (uint8_t)((held && held_at[I] ? D_HELD : 0) | ((BOSS) ? D_BOSS : 0));   \
            dp++;                                                                            \
        }                                                                                    \
        if (dp != first_) {                                                                  \
            short f_ = (short)(first_ - d);                                                  \
            nparts[f_] = (unsigned char)(dp - first_);                                       \
            m = sort_in(sk, m, (depth_ << PART_BITS) | ((PARTS - 1) - f_));                  \
        }                                                                                    \
    } while (0)

/* key t into sk[0..m-1] (sorted down); the new count */
static inline short sort_in(long *sk, short m, long t)
{
    long *q = sk + m;
    while (q != sk && q[-1] < t) { q[0] = q[-1]; q--; }
    *q = t;
    return (short)(m + 1);
}

/* the frame's active thugs (descriptor $89E3) and the boss's health (type $0A,
 * the last such slot; 0xFFFF none), counted on the way for the stats */
static unsigned short frame_thugs, frame_boss_hp;
#if __has_include("endfig_assets.h")
#include "endfig_assets.h"
/* the ending's frames unwidened (build_ending_figs.py): a part whose key the table holds takes the table's frame
 * through its memo under the key with bit 31 set (frame keys' top byte is a graphics index under 128, so no frame
 * search ever meets it, and a later game's part with the plain key searches again); its ext row never holds, so
 * its pieces go through the culled loop */
#define ENDFIG_TAG 0x80000000UL
static const short endfig_ext[6] = { 0x7FFF, 0, 0x7FFF, 0, 0x7FFF, 0 };
static void endfig_take(Drawn *q)
{
    short j;
    for (j = 0; j < ENDFIG_N; j++)
        if (endfig_keys[j] == q->key) {
            Memo *m = &memo[q->part];
            q->key |= ENDFIG_TAG;
            m->key = q->key; m->frame = &endfig_frames[j]; m->ext = endfig_ext; m->hair = 0; m->set = 1;
            return;
        }
}
#endif
/* the ending's sprites unwidened as its pictures and text (FF2's x 0 at screen x 64): each part's x
 * taken back from the widened WIDEN_X (floor (2 w / 3) inverts it for either camera parity); y without SPR_DY: FF2's
 * line, as the ending's text and pictures (FF2's closing-words screen: with SPR_DY the figures sat 2 lines
 * below FF2's, the text on its lines) */
static void ending_flat(Drawn *q, const Drawn *e)
{
    for (; q < e; q++) {
        short f = q->facing ? 16 : 0;
        long n = 2L * (q->x0 - OBJ_X0 + f);
        short x = (short)(n >= 0 ? n / 3 : -((-n + 2) / 3));
        q->x0 = (short)(x + 64 + OBJ_X0 - f);
        q->y0 = (short)(q->y0 - SPR_DY);
#ifdef ENDFIG_N
        endfig_take(q);
#endif
    }
}
/* the types whose per-frame routine (descriptor +02) never reaches $82:E29B, so FF2 never links them into its
 * draw list and never draws them: $20-$34, $3A, $3B, $3D (bit t & 7 of byte t >> 3). Of these the breakable
 * wall ($3D) and the breakable obstacle ($24) have a frame with bit 0 (both $83:CC45, one 16 x 16 piece, their
 * +2C graphics set never written: a reused slot's), so build_objects passes them over before any lookup */
static const unsigned char never_linked[8] = { 0, 0, 0, 0, 0xFF, 0xFF, 0x1F, 0x2C };

#if defined(ENDPIC_SPR_SOLID) && defined(ENDING_TEXT)
/* scene $23's credits run over its picture (scroll2, scroll3), so their mask (FF2 shows them on lines
 * 16-207 only, its Mesen shots f308825-f311800) is two rows of black sprites over scroll1 (layer order
 * LAYERS_MASKED), sprite palette 31 (the HUD's icon, unused in the ending) pen 0 black, as wide as the
 * credits' 16 characters (FF2 x 64-191: screen x 128-255): 8 tiles on each of those 32 lines, which
 * hold no other sprite in the scene */
static __attribute__((noinline)) volatile unsigned short *endpic_mask_sprites(volatile unsigned short *o, unsigned short *pieces)
{
    short x, k;
    if (*pieces > OBJ_PIECES - 16) return o;
    for (k = 0; k < 2; k++)
        for (x = 128; x < 256; x += 16) {
            *o++ = (unsigned short)(x + OBJ_X0); *o++ = (unsigned short)(k * 208 + OBJ_Y0);
            *o++ = ENDPIC_SPR_SOLID; *o++ = 31;
        }
    *pieces = (unsigned short)(*pieces + 16);
    return o;
}
#endif
#ifndef BO_C
/* The enemies' part pass in 68000 (bo_enemies, below; -DBO_C: the C loop). Per active slot, as the C loop:
 * the thugs and the boss counted, then SLOT_PARTS. The common slot (not held, drawn, no shake, no
 * overlay, the main sprite) is made in the routine: drawn_pal, the Drawn entry, pal_used by bset, and the
 * sort key put in with a sentinel at sk[-1] (keys are under 2^24, the sentinel 0x7FFFFFFF). Any other slot
 * goes through bo_slot (SLOT_PARTS in C). In a later area, or once a stage 1 wall is seen (flags bit 2), a slot
 * of a type FF2 never links (never_linked) is passed over first: no parts, no frame or palette looked up. The
 * routine reaches its data through bo_ctx only. */
typedef struct {
    Drawn *dp;                         /* 0: the next part */
    long *sk_end;                      /* 4: sk + m */
    Drawn *d;                          /* 8 */
    long *sk;                          /* 12 */
    unsigned char *nparts;             /* 16 */
    long *hold_depth;                  /* 20 */
    const unsigned char *pal_map;      /* 24: cur_pal_map */
    unsigned long *pal_used;           /* 28 */
    void *seen;                        /* 32: seen_anim */
    unsigned char *held_at;            /* 36 */
    Enemy *enemies;                    /* 40 */
    const unsigned char *never_linked; /* 44 */
    short cam_x, cam_y;                /* 48, 50 */
    unsigned short flags;              /* 52: bit 0 a boss, bit 1 held, bit 2 never-linked types passed over */
    unsigned short thugs, boss_hp;     /* 54, 56 */
    unsigned short overlays;           /* 58 */
    volatile unsigned short *o;        /* 60: bo_emit's sprite list */
    Memo *memo;                        /* 64 */
    const unsigned short *hair_pal;    /* 68 */
    const short *sprite_front;         /* 72 */
    unsigned short pieces, missing;    /* 76, 78 */
    unsigned short held_shown, boss_shown;   /* 80, 82 */
    unsigned short left, pad;          /* 84: the slot's parts left */
    const short *q;                    /* 88: the part for the C paths: its pieces */
    const Drawn *dk;                   /* 92 */
    unsigned short count, hair, attr, hattr;   /* 96-102 */
    short x0, y0;                      /* 104, 106 */
    unsigned short facing;             /* 108 */
    long xr;                           /* 110: 1 + (cam_x & 1), WIDEN_X's rounding */
} BoCtx;
__attribute__((used, externally_visible)) BoCtx bo_ctx = { .pal_used = &pal_used, .seen = seen_anim, .held_at = held_at, .enemies = enemies, .never_linked = never_linked,
                 .memo = memo, .hair_pal = hair_pal, .sprite_front = &sprite_front };
_Static_assert(__builtin_offsetof(BoCtx, dp) == 0 && __builtin_offsetof(BoCtx, sk_end) == 4 && __builtin_offsetof(BoCtx, d) == 8 &&
               __builtin_offsetof(BoCtx, nparts) == 16 && __builtin_offsetof(BoCtx, pal_map) == 24 &&
               __builtin_offsetof(BoCtx, pal_used) == 28 && __builtin_offsetof(BoCtx, seen) == 32 &&
               __builtin_offsetof(BoCtx, held_at) == 36 && __builtin_offsetof(BoCtx, enemies) == 40 &&
               __builtin_offsetof(BoCtx, never_linked) == 44 && __builtin_offsetof(BoCtx, cam_x) == 48 &&
               __builtin_offsetof(BoCtx, cam_y) == 50 && __builtin_offsetof(BoCtx, flags) == 52 &&
               __builtin_offsetof(BoCtx, thugs) == 54 && __builtin_offsetof(BoCtx, boss_hp) == 56 &&
               __builtin_offsetof(BoCtx, xr) == 110, "bo_enemies' BoCtx offsets");
_Static_assert(__builtin_offsetof(Enemy, base) == 0 && __builtin_offsetof(Enemy, flags) == 2 && __builtin_offsetof(Enemy, desc) == 4 &&
               __builtin_offsetof(Enemy, type) == 6 && __builtin_offsetof(Enemy, facing) == 13 && __builtin_offsetof(Enemy, x) == 16 &&
               __builtin_offsetof(Enemy, y) == 20 && __builtin_offsetof(Enemy, height) == 24 && __builtin_offsetof(Enemy, draw) == 38 &&
               __builtin_offsetof(Enemy, f2b) == 40 && __builtin_offsetof(Enemy, f2c) == 41 && __builtin_offsetof(Enemy, f2d) == 42 &&
               __builtin_offsetof(Enemy, an.ptr) == 44 && __builtin_offsetof(Enemy, an.timer) == 47 &&
               __builtin_offsetof(Enemy, an.flags) == 48 && __builtin_offsetof(Enemy, an.frame) == 52 &&
               __builtin_offsetof(Enemy, an.frame_bank) == 54 && __builtin_offsetof(Enemy, an.serial) == 56 &&
               __builtin_offsetof(Enemy, f34) == 60 && __builtin_offsetof(Enemy, health) == 98 && __builtin_offsetof(Enemy, f5b) == 144 &&
               sizeof(Enemy) == 162, "bo_enemies' Enemy offsets");
_Static_assert(sizeof(Drawn) == 16 && __builtin_offsetof(Drawn, x0) == 4 && __builtin_offsetof(Drawn, y0) == 6 &&
               __builtin_offsetof(Drawn, attr) == 8 && __builtin_offsetof(Drawn, own) == 9 && __builtin_offsetof(Drawn, facing) == 10 &&
               __builtin_offsetof(Drawn, tag) == 11 && __builtin_offsetof(Drawn, part) == 12 && __builtin_offsetof(Drawn, pad) == 13 &&
               __builtin_offsetof(Drawn, who) == 14 && sizeof seen_anim[0] == 8 && PARTS == 34 && PART_BITS == 6 &&
               D_BOSS == 2 && OBJ_X0 == 64 && OBJ_Y0 + SPR_DY == 18, "bo_enemies' Drawn layout and constants");
void bo_enemies(void);
/* an uncommon slot (held, shaking, with an overlay): SLOT_PARTS on bo_ctx's state */
void __attribute__((noipa, used, externally_visible)) bo_slot(Enemy *e, int s, int boss)
{
    BoCtx *c = &bo_ctx;
    Drawn *dp = c->dp, *d = c->d;
    long *sk = c->sk, *hold_depth = c->hold_depth;
    short m = (short)(c->sk_end - sk), held = (short)(c->flags & 2);
    unsigned char *nparts = c->nparts;
    unsigned short overlays = c->overlays;
    SLOT_PARTS(e, s, boss, 0);                 /* (a type FF2 never links does not come here: bo_enemies) */
    c->dp = dp; c->sk_end = sk + m; c->overlays = overlays;
}
/* later_pal_slot for the routine (pal_used stored first) */
unsigned char __attribute__((noipa, used, externally_visible)) bo_pal_slot(int id) { return later_pal_slot((uint8_t)id); }
__asm__(
"\t.text\n\t.even\n\t.globl bo_enemies\n"
"bo_enemies:\n"
"\tmovem.l %d2-%d7/%a2-%a6,-(%sp)\n"
"\tlea bo_ctx,%a0\n"
"\tmove.l (%a0),%a3\n"                    /* dp */
"\tmove.l 4(%a0),%a4\n"                   /* sk_end */
"\tmove.l 24(%a0),%a6\n"                  /* pal map */
"\tmove.l 28(%a0),%a1\n\tmove.l (%a1),%d5\n"   /* pal_used */
"\tmove.l 32(%a0),%a5\n\tlea 16(%a5),%a5\n"    /* seen_anim[2] */
"\tmove.l 40(%a0),%a2\n"                  /* enemies */
"\tmove.w 52(%a0),%d7\n"
"\tmove.w 56(%a0),%d4\n"
"\tmove.l %a3,%d3\n\tsub.l 8(%a0),%d3\n\tlsr.l #4,%d3\n"   /* f: dp's part index */
"\tmoveq #2,%d2\n"
"1:\tmove.b 2(%a2),%d0\n"                 /* flags */
"\tjpl 20f\n"
"\tcmp.w #0x89E3,4(%a2)\n"
"\tjne 2f\n"
"\taddq.w #1,bo_ctx+54\n"
"2:\tbtst #2,%d7\n"                       /* a type FF2 never links: passed over */
"\tjeq 15f\n"
"\tmoveq #63,%d1\n"
"\tand.b 6(%a2),%d1\n"
"\tmove.w %d1,%d6\n"
"\tlsr.w #3,%d6\n"
"\tmove.l bo_ctx+44,%a0\n"
"\tmove.b 0(%a0,%d6.w),%d6\n"
"\tand.w #7,%d1\n"
"\tbtst %d1,%d6\n"
"\tjne 20f\n"
"15:\tmoveq #0,%d6\n"                     /* the tag */
"\tcmp.b #10,6(%a2)\n"
"\tjne 3f\n"
"\tmove.w 98(%a2),%d4\n"
"\tmoveq #2,%d6\n"
"\tbset #0,%d7\n"
"3:\tbtst #1,%d7\n"
"\tjeq 4f\n"
"\tmove.l bo_ctx+36,%a0\n"
"\ttst.b 0(%a0,%d2.w)\n"
"\tjne 30f\n"
"4:\tbtst #6,%d0\n"
"\tjne 20f\n"
"\tmove.b 60(%a2),%d1\n"                  /* f34 */
"\tjmi 20f\n"
"\ttst.b 40(%a2)\n"                       /* f2b: the shake */
"\tjne 30f\n"
"\tand.b 48(%a2),%d1\n"                   /* af */
"\tbtst #1,%d1\n"
"\tjne 30f\n"
"\tbtst #0,%d1\n"
"\tjeq 20f\n"
"\tmove.b %d6,11(%a3)\n"                  /* tag */
"\tmove.w 44(%a2),%d0\n"                  /* drawn_pal */
"\tmove.w 56(%a2),%d1\n"
"\tmove.b 47(%a2),%d6\n"
"\tcmp.w (%a5),%d0\n"
"\tjne 5f\n"
"\tcmp.w 2(%a5),%d1\n"
"\tjne 5f\n"
"\tcmp.b 4(%a5),%d6\n"
"\tjls 6f\n"
"5:\tmove.b 42(%a2),144(%a2)\n"
"6:\tmove.w %d0,(%a5)\n"
"\tmove.w %d1,2(%a5)\n"
"\tmove.b %d6,4(%a5)\n"
"\tmove.b 41(%a2),%d0\n"                  /* key */
"\tlsl.w #8,%d0\n"
"\tmove.b 54(%a2),%d0\n"
"\tswap %d0\n"
"\tmove.w 52(%a2),%d0\n"
"\tmove.l %d0,(%a3)\n"
"\tmove.b 13(%a2),%d1\n"                  /* facing, x0 */
"\tmove.b %d1,10(%a3)\n"
"\tmove.w 16(%a2),%d0\n"
"\tsub.w bo_ctx+48,%d0\n"
"\text.l %d0\n"
"\tmove.l %d0,%d6\n"
"\tadd.l %d0,%d0\n"
"\tadd.l %d6,%d0\n"
"\tadd.l bo_ctx+110,%d0\n"                /* WIDEN_X */
"\tasr.l #1,%d0\n"
"\tadd.w #64,%d0\n"
"\ttst.b %d1\n"
"\tjeq 7f\n"
"\tsub.w #16,%d0\n"
"7:\tmove.w %d0,4(%a3)\n"
"\tmove.w 20(%a2),%d0\n"                  /* y0 */
"\tsub.w 24(%a2),%d0\n"
"\tadd.w #18,%d0\n"
"\tsub.w bo_ctx+50,%d0\n"
"\tmove.w %d0,6(%a3)\n"
"\tmoveq #0,%d0\n"                        /* attr */
"\tmove.b 144(%a2),%d0\n"
"\tmove.b 0(%a6,%d0.w),%d1\n"
"\tcmp.b #-1,%d1\n"
"\tjne 8f\n"
"\tmove.l bo_ctx+28,%a0\n"
"\tmove.l %d5,(%a0)\n"
"\tmove.l %d0,-(%sp)\n"
"\tjsr bo_pal_slot\n"
"\taddq.l #4,%sp\n"
"\tmove.b %d0,%d1\n"
"8:\tmove.b %d1,8(%a3)\n"
"\tclr.b 9(%a3)\n"
"\tmoveq #31,%d0\n"
"\tand.w %d1,%d0\n"
"\tbset %d0,%d5\n"
"\tmove.b %d2,%d0\n"                      /* part 2 I + 1 */
"\tadd.b %d0,%d0\n"
"\taddq.b #1,%d0\n"
"\tmove.b %d0,12(%a3)\n"
"\tmove.w 38(%a2),%d0\n"                  /* pad */
"\tand.w #0x3000,%d0\n"
"\tcmp.w #0x3000,%d0\n"
"\tsne %d0\n"
"\tneg.b %d0\n"
"\tmove.b %d0,13(%a3)\n"
"\tmove.w (%a2),14(%a3)\n"                /* who */
"\tlea 16(%a3),%a3\n"
"\tmove.l bo_ctx+16,%a0\n"                /* nparts[f] = 1 */
"\tmove.b #1,0(%a0,%d3.w)\n"
"\tmoveq #0,%d0\n"                        /* key ((y << 2) + 2) << 6 | 33 - f */
"\tmove.w 20(%a2),%d0\n"
"\tlsl.l #8,%d0\n"
"\tadd.l #128,%d0\n"
"\tmoveq #33,%d1\n"
"\tsub.w %d3,%d1\n"
"\tor.w %d1,%d0\n"
"\tmove.l %a4,%a0\n"
"\taddq.l #4,%a4\n"
"10:\tmove.l -(%a0),%d1\n"
"\tcmp.l %d0,%d1\n"
"\tjge 11f\n"
"\tmove.l %d1,4(%a0)\n"
"\tjra 10b\n"
"11:\tmove.l %d0,4(%a0)\n"
"12:\taddq.w #1,%d3\n"
"20:\tlea 162(%a2),%a2\n"
"\taddq.l #8,%a5\n"
"\taddq.w #1,%d2\n"
"\tcmp.w #16,%d2\n"
"\tjne 1b\n"
"\tmove.l %a3,bo_ctx\n"
"\tmove.l %a4,bo_ctx+4\n"
"\tmove.w %d7,bo_ctx+52\n"
"\tmove.w %d4,bo_ctx+56\n"
"\tmove.l bo_ctx+28,%a0\n"
"\tmove.l %d5,(%a0)\n"
"\tmovem.l (%sp)+,%d2-%d7/%a2-%a6\n"
"\trts\n"
"30:\tmove.l bo_ctx+28,%a0\n"             /* bo_slot(e, I, tag) */
"\tmove.l %d5,(%a0)\n"
"\tmove.l %a3,bo_ctx\n"
"\tmove.l %a4,bo_ctx+4\n"
"\tmove.l %d6,-(%sp)\n"
"\tmove.l %d2,-(%sp)\n"
"\tmove.l %a2,-(%sp)\n"
"\tjsr bo_slot\n"
"\tlea 12(%sp),%sp\n"
"\tmove.l bo_ctx,%a3\n"
"\tmove.l bo_ctx+4,%a4\n"
"\tmove.l bo_ctx+28,%a0\n"
"\tmove.l (%a0),%d5\n"
"\tmove.l %a3,%d3\n"
"\tsub.l bo_ctx+8,%d3\n"
"\tlsr.l #4,%d3\n"
"\tjra 20b\n");
/* the emission's uncommon paths for bo_emit, on bo_ctx's fields: a frame not in the part's memo, a part held
 * back (later_defer), a part near or past an edge (emit_culled piece by piece) */
const Frame *__attribute__((noipa, used, externally_visible)) bo_find(void) { const Drawn *dk = bo_ctx.dk; return find_frame(&memo[dk->part], dk->key); }
int __attribute__((noipa, used, externally_visible)) bo_defer(void)
{
    BoCtx *c = &bo_ctx;
    return later_defer(c->q, (unsigned short)(c->count - c->hair), c->hair, c->attr, c->hattr, c->x0, c->y0, (short)c->facing);
}
void __attribute__((noipa, used, externally_visible)) bo_cull(void)
{
    BoCtx *c = &bo_ctx;
    unsigned short room = (unsigned short)(OBJ_PIECES - c->pieces), left = room;
    volatile unsigned short *o = emit_culled(c->o, c->q, (unsigned short)(c->count - c->hair), c->x0, c->y0, c->attr, (short)c->facing, &left);
    if (c->hair) o = emit_culled(o, c->q + 3 * (c->count - c->hair), c->hair, c->x0, c->y0, c->hattr, (short)c->facing, &left);
    c->pieces = (unsigned short)(c->pieces + room - left);
    STATS->culled_parts++;
    c->o = o;
}
_Static_assert(__builtin_offsetof(BoCtx, o) == 60 && __builtin_offsetof(BoCtx, memo) == 64 && __builtin_offsetof(BoCtx, hair_pal) == 68 &&
               __builtin_offsetof(BoCtx, sprite_front) == 72 && __builtin_offsetof(BoCtx, pieces) == 76 &&
               __builtin_offsetof(BoCtx, missing) == 78 && __builtin_offsetof(BoCtx, held_shown) == 80 &&
               __builtin_offsetof(BoCtx, boss_shown) == 82 && __builtin_offsetof(BoCtx, left) == 84 &&
               __builtin_offsetof(BoCtx, q) == 88 && __builtin_offsetof(BoCtx, dk) == 92 && __builtin_offsetof(BoCtx, count) == 96 &&
               __builtin_offsetof(BoCtx, hair) == 98 && __builtin_offsetof(BoCtx, attr) == 100 && __builtin_offsetof(BoCtx, hattr) == 102 &&
               __builtin_offsetof(BoCtx, x0) == 104 && __builtin_offsetof(BoCtx, y0) == 106 && __builtin_offsetof(BoCtx, facing) == 108,
               "bo_emit's BoCtx offsets");
_Static_assert(sizeof(Memo) == 16 && __builtin_offsetof(Memo, frame) == 4 && __builtin_offsetof(Memo, ext) == 8 &&
               __builtin_offsetof(Memo, hair) == 12 && __builtin_offsetof(Memo, set) == 13 &&
               __builtin_offsetof(Frame, count) == 4 && __builtin_offsetof(Frame, pieces) == 6 && sizeof(Piece) == 6 &&
               __builtin_offsetof(Stats, missing_key) == 106 && __builtin_offsetof(Stats, missing_who) == 110 &&
               __builtin_offsetof(Stats, pal_misses) == 114 && __builtin_offsetof(Stats, culled_parts) == 232 &&
               CULL_X1 - CULL_X0 == 479 && CULL_Y1 - CULL_Y0 == 247 && OBJ_PIECES == 251 && (unsigned long)STATS == 0xFFF800,
               "bo_emit's Memo, Frame and Stats layout");
void bo_emit(void);
/* block sprites (build_sprite_blocks.py): a frame with `blocks` wholly on screen goes out as its block entries
 * (each dx, dy, code, size, dxf: x0 + dx, or x0 - dxf when flipped; attribute | size), then its hair pieces;
 * PRES_HASH and CHECK_HASH builds keep the pieces (their lists and hashes as before), -DNO_BLOCKS too;
 * -DPRES_BLOCKS: a PRES_HASH build with the blocks (two such builds compare the block path) */
#if defined(FRAME_BLOCKS) && (defined(PRES_BLOCKS) || (!defined(PRES_HASH) && !defined(CHECK_HASH))) && !defined(NO_BLOCKS)
#define BO_BLOCKS 1
_Static_assert(__builtin_offsetof(Frame, blocks) == 10, "bo_emit's Frame.blocks");
#define BO_BLK_TAKE "\tmove.l 10(%a1),%a4\n"      /* the part's frame's blocks (a4 from here) */
/* the blocks when they and the hair fit the list's room; else (10:) the pieces */
#define BO_BLK_EMIT                                                                                         \
    "\tmove.l %a4,%d0\n\tjeq 10f\n"                                                \
    "\tmove.w #251,%d0\n\tsub.w %d3,%d0\n\tsub.w %d2,%d0\n\tcmp.w (%a4),%d0\n\tjlt 10f\n"               \
    "\tsub.w %d2,%d1\n\tadd.w %d1,%d1\n\tmove.w %d1,%d0\n\tadd.w %d1,%d1\n\tadd.w %d0,%d1\n"            \
    "\tadd.w %d1,%a1\n"                  /* the hair pieces: q + 6 x body */                              \
    "\tmove.w (%a4)+,%d1\n\tadd.w %d1,%d3\n\tsubq.w #1,%d1\n"                                            \
    "\ttst.l %d4\n\tjmi 12f\n"                                                                         \
    "11:\tmove.w (%a4)+,%d0\n\tadd.w %d4,%d0\n\tmove.w %d0,(%a0)+\n"                                      \
    "\tmove.w (%a4)+,%d0\n\tadd.w %d5,%d0\n\tmove.w %d0,(%a0)+\n"                                         \
    "\tmove.w (%a4)+,(%a0)+\n\tmove.w (%a4)+,%d0\n\tor.w %d6,%d0\n\tmove.w %d0,(%a0)+\n"                 \
    "\taddq.l #2,%a4\n\tdbra %d1,11b\n\tjra 13f\n"                                                       \
    "12:\tmove.w %d4,%d0\n\tsub.w 8(%a4),%d0\n\tmove.w %d0,(%a0)+\n"                                      \
    "\tmove.w 2(%a4),%d0\n\tadd.w %d5,%d0\n\tmove.w %d0,(%a0)+\n"                                         \
    "\tmove.w 4(%a4),(%a0)+\n\tmove.w 6(%a4),%d0\n\tor.w %d6,%d0\n\tmove.w %d0,(%a0)+\n"                \
    "\tlea 10(%a4),%a4\n\tdbra %d1,12b\n"                                                                  \
    "13:\ttst.w %d2\n\tjeq .Lbe_next\n\tadd.w %d2,%d3\n\tsubq.w #1,%d2\n"                                \
    BO_EMIT("%d7", ".Lbe_f4") "\tjra .Lbe_next\n10:\n"
#else
#define BO_BLK_TAKE ""
#define BO_BLK_EMIT ""
#endif
/* EMIT(A, F): pieces d2 + 1 from (a1) to (a0) at x0 d4.w (F: flipped, d4 < 0, x0 - dx), y0 d5, attr A (emit_pieces) */
#define BO_EMIT(A, L)                                                                                       \
    "\ttst.l %d4\n\tjmi " L "\n"                                                                        \
    "1:\tmove.w (%a1)+,%d0\n\tadd.w %d4,%d0\n\tmove.w %d0,(%a0)+\n"                                       \
    "\tmove.w (%a1)+,%d0\n\tadd.w %d5,%d0\n\tmove.w %d0,(%a0)+\n"                                         \
    "\tmove.w (%a1)+,(%a0)+\n\tmove.w " A ",(%a0)+\n\tdbra %d2,1b\n\tjra 2f\n"                              \
    L ":\tmove.w %d4,%d0\n\tsub.w (%a1)+,%d0\n\tmove.w %d0,(%a0)+\n"                                      \
    "\tmove.w (%a1)+,%d0\n\tadd.w %d5,%d0\n\tmove.w %d0,(%a0)+\n"                                         \
    "\tmove.w (%a1)+,(%a0)+\n\tmove.w " A ",(%a0)+\n\tdbra %d2," L "\n2:\n"
__asm__(
"\t.text\n\t.even\n\t.globl bo_emit\n"
"bo_emit:\n"
"\tmovem.l %d2-%d7/%a2-%a6,-(%sp)\n"
"\tmove.l bo_ctx+60,%a0\n"                /* o */
"\tmove.l bo_ctx+12,%a3\n"                /* sk */
"\tmove.l bo_ctx+8,%a5\n"                 /* d */
"\tmove.w bo_ctx+76,%d3\n"                /* pieces */
".Lbe_slot:\n"
"\tcmpa.l bo_ctx+4,%a3\n"
"\tjcc .Lbe_end\n"
"\tmove.l (%a3)+,%d0\n"
"\tand.w #63,%d0\n"
"\tmoveq #33,%d1\n"
"\tsub.w %d0,%d1\n"                       /* p */
"\tmove.l bo_ctx+16,%a1\n"
"\tmoveq #0,%d0\n"
"\tmove.b 0(%a1,%d1.w),%d0\n"             /* nparts[p] */
"\tjeq .Lbe_slot\n"
"\tmove.w %d0,bo_ctx+84\n"
"\tlsl.w #4,%d1\n"
"\tlea 0(%a5,%d1.w),%a2\n"                /* dk */
".Lbe_part:\n"
"\tmoveq #0,%d0\n"
"\tmove.b 12(%a2),%d0\n"
"\tlsl.w #4,%d0\n"
"\tmove.l bo_ctx+64,%a4\n"
"\tadd.w %d0,%a4\n"                       /* mm */
"\ttst.b 13(%a4)\n"
"\tjeq 1f\n"
"\tmove.l (%a4),%d0\n"
"\tcmp.l (%a2),%d0\n"
"\tjne 1f\n"
"\tmove.l 4(%a4),%d0\n"
"\tjra 2f\n"
"1:\tmove.l %a0,bo_ctx+60\n"
"\tmove.l %a2,bo_ctx+92\n"
"\tjsr bo_find\n"
"\tmove.l bo_ctx+60,%a0\n"
"2:\ttst.l %d0\n"
"\tjeq .Lbe_missing\n"
"\tmove.l %d0,%a1\n"                      /* f */
"\tmove.b 11(%a2),%d0\n"                  /* tag */
"\tjeq 1f\n"
"\tbtst #0,%d0\n"
"\tjeq 2f\n"
"\taddq.w #1,bo_ctx+80\n"
"2:\tbtst #1,%d0\n"
"\tjeq 1f\n"
"\tmove.w #1,bo_ctx+82\n"
"1:\tmoveq #0,%d6\n"
"\tmove.b 8(%a2),%d6\n"                   /* attr */
"\tmoveq #0,%d7\n"                        /* hattr */
"\tmoveq #0,%d2\n"                        /* hair */
"\tmoveq #0,%d0\n"
"\tmove.b 9(%a2),%d0\n"                   /* own */
"\tjeq 3f\n"
"\tmove.b 12(%a4),%d2\n"
"\tadd.w %d0,%d0\n"
"\tmove.l bo_ctx+68,%a6\n"
"\tmove.w -2(%a6,%d0.w),%d7\n"
"\tjra 4f\n"
"3:\tcmp.b #-1,%d6\n"
"\tjne 4f\n"
"\taddq.w #1,0xFFF800+114\n"
"\tmoveq #0,%d6\n"
"4:\tmoveq #0,%d4\n"                      /* d4: facing in bit 31 (tst.l), x0 in the low word */
"\ttst.b 10(%a2)\n"
"\tjeq 5f\n"
"\tmoveq #-1,%d4\n"
"\tor.w #32,%d6\n"
"\tor.w #32,%d7\n"
"5:\tmove.w 4(%a2),%d4\n"                 /* x0, y0 */
"\tmove.w 6(%a2),%d5\n"
"\tmove.l 8(%a4),%a6\n"                   /* ext */
BO_BLK_TAKE
"\tmove.w 4(%a1),%d1\n"                   /* count */
"\tmove.l 6(%a1),%a1\n"                   /* q */
"\ttst.b 13(%a2)\n"                       /* pad: later_defer while sprite_front > 0 */
"\tjeq 6f\n"
"\tmove.l %a4,%d0\n"
"\tmove.l bo_ctx+72,%a4\n"
"\ttst.w (%a4)\n"
"\tmove.l %d0,%a4\n"
"\tjle 6f\n"
"\tjbsr .Lbe_store\n"
"\tjsr bo_defer\n"
"\tmove.l bo_ctx+60,%a0\n"
"\tmove.l bo_ctx+88,%a1\n"
"\tmove.w bo_ctx+96,%d1\n"
"\ttst.l %d0\n"
"\tjne .Lbe_next\n"
"6:\tmove.w %d4,%d0\n"                    /* wholly on screen (frame_ext) */
"\ttst.l %d4\n"
"\tjmi 7f\n"
"\tsub.w (%a6),%d0\n"
"\tcmp.w 2(%a6),%d0\n"
"\tjhi .Lbe_cull\n"
"\tjra 8f\n"
"7:\tsub.w 4(%a6),%d0\n"
"\tcmp.w 6(%a6),%d0\n"
"\tjhi .Lbe_cull\n"
"8:\tmove.w %d5,%d0\n"
"\tsub.w 8(%a6),%d0\n"
"\tcmp.w 10(%a6),%d0\n"
"\tjhi .Lbe_cull\n"
BO_BLK_EMIT
"\tsub.w %d1,%d2\n"
"\tneg.w %d2\n"                           /* body */
"\tmove.w #251,%d0\n"
"\tsub.w %d3,%d0\n"                       /* room */
"\tcmp.w %d0,%d1\n"
"\tjcc 9f\n"
"\tmove.w %d1,%d0\n"                      /* cnt */
"9:\tadd.w %d0,%d3\n"
"\tcmp.w %d2,%d0\n"
"\tjls .Lbe_one\n"
"\tsub.w %d2,%d0\n"
"\tmove.w %d0,%d1\n"                      /* hair pieces */
"\ttst.w %d2\n"
"\tjeq 3f\n"
"\tsubq.w #1,%d2\n"
BO_EMIT("%d6", ".Lbe_f1")
"3:\tmove.w %d1,%d2\n"
"\tsubq.w #1,%d2\n"
BO_EMIT("%d7", ".Lbe_f2")
"\tjra .Lbe_next\n"
".Lbe_one:\n"
"\tmove.w %d0,%d2\n"
"\tjeq .Lbe_next\n"
"\tsubq.w #1,%d2\n"
BO_EMIT("%d6", ".Lbe_f3")
"\tjra .Lbe_next\n"
".Lbe_cull:\n"                           /* a part wholly off screen on one axis (frame_ext) has no piece kept */
"\tmove.l %a6,%a4\n"
"\ttst.l %d4\n"
"\tjpl 1f\n"
"\taddq.l #4,%a4\n"
"1:\tcmp.w #0x7FFF,(%a4)\n"
"\tjeq 2f\n"
"\tmove.w %d4,%d0\n"
"\tsub.w (%a4),%d0\n"
"\tcmp.w #479,%d0\n"
"\tjgt .Lbe_off\n"
"\tsub.w 2(%a4),%d0\n"
"\tadd.w #479,%d0\n"
"\tjmi .Lbe_off\n"
"2:\tcmp.w #0x7FFF,8(%a6)\n"
"\tjeq 3f\n"
"\tmove.w %d5,%d0\n"
"\tsub.w 8(%a6),%d0\n"
"\tcmp.w #247,%d0\n"
"\tjgt .Lbe_off\n"
"\tsub.w 10(%a6),%d0\n"
"\tadd.w #247,%d0\n"
"\tjmi .Lbe_off\n"
"3:\tjbsr .Lbe_store\n"
"\tmove.w %d3,bo_ctx+76\n"
"\tjsr bo_cull\n"
"\tmove.l bo_ctx+60,%a0\n"
"\tmove.w bo_ctx+76,%d3\n"
"\tjra .Lbe_next\n"
".Lbe_off:\n"
"\taddq.l #1,0xFFF800+232\n"              /* Stats.culled_parts */
"\tjra .Lbe_next\n"
".Lbe_missing:\n"
"\taddq.w #1,bo_ctx+78\n"
"\tmove.l (%a2),0xFFF800+106\n"
"\tmove.w 14(%a2),0xFFF800+110\n"
".Lbe_next:\n"
"\tlea 16(%a2),%a2\n"
"\tsubq.w #1,bo_ctx+84\n"
"\tjne .Lbe_part\n"
"\tjra .Lbe_slot\n"
".Lbe_end:\n"
"\tmove.l %a0,bo_ctx+60\n"
"\tmove.w %d3,bo_ctx+76\n"
"\tmovem.l (%sp)+,%d2-%d7/%a2-%a6\n"
"\trts\n"
".Lbe_store:\n"                           /* the part's fields for the C paths */
"\tmove.l %a0,bo_ctx+60\n"
"\tmove.l %a1,bo_ctx+88\n"
"\tmove.w %d1,bo_ctx+96\n"
"\tmove.w %d2,bo_ctx+98\n"
"\tmove.w %d6,bo_ctx+100\n"
"\tmove.w %d7,bo_ctx+102\n"
"\tmove.w %d4,bo_ctx+104\n"
"\tmove.w %d5,bo_ctx+106\n"
"\tmoveq #0,%d0\n"
"\tmove.b 10(%a2),%d0\n"
"\tmove.w %d0,bo_ctx+108\n"
"\trts\n");
#endif

static unsigned short build_objects(void)
{
    volatile unsigned short *o = obj_take() + 4 * OBJ_FRONT;
    Drawn d[PARTS], *dp = d;
    long hold_depth[P3_SLOT + 1];
#ifndef BO_C
    long skb[PARTS + 1], *sk = skb + 1;     /* skb[0]: bo_enemies' sentinel */
#else
    long sk[PARTS];
#endif
    short m = 0, i, held = 0, held_shown = 0, boss = 0, boss_shown = 0;
    unsigned char nparts[PARTS];            /* by a slot's first part: its parts */
    unsigned short pieces = 0, missing = 0, overlays = 0;
#ifdef BO_C
    unsigned short thugs = 0, boss_hp = 0xFFFF;
#endif
    obj_built = o;
#ifdef OCC_ALL
    o = later_occ_all(o);                   /* a check: the occluders alone */
    obj_end(o);
    return STATS->occ_last;
#endif
    pal_used = 0;
    PRES_LIST(o - 4 * OBJ_FRONT);
#ifndef BO_C
    skb[0] = 0x7FFFFFFFL;
#endif
    for (i = 0; i < 2; i++) { PlayerObj *p = &players[i]; HOLD_DEPTH(p, i, p->holding); }   /* held objects ($82:E366) */
    {   /* an enemy held by another object is rare: the 14 held_by words ored first (one unrolled pass), the
         * per-enemy test only when one is set */
        unsigned short any = 0;
        for (i = 0; i < 14; i++) any |= enemies[i].held_by;
        if (any) for (i = 0; i < 14; i++) { Enemy *e = &enemies[i]; HOLD_DEPTH(e, i + 2, e->held_by); }
    }
    if (world.player_count == 3) { PlayerObj *p = &players[2]; HOLD_DEPTH(p, P3_SLOT, p->holding); }
    if (world.lv.loop_phase != AREA_ENDING) {   /* the ending's cameras leave the players far off FF2's screen */
    if (players[0].flags & 0x80) { PlayerObj *p = &players[0]; SLOT_PARTS(p, 0, 0, 1); }
    if (players[1].flags & 0x80) { PlayerObj *p = &players[1]; SLOT_PARTS(p, 1, 0, 2); }
    if (world.player_count == 3 && (players[2].flags & 0x80)) { PlayerObj *p = &players[2]; SLOT_PARTS(p, P3_SLOT, 0, 3); }   /* after player 2 */
    }
#ifndef BO_C
    bo_ctx.dp = dp; bo_ctx.sk_end = sk + m; bo_ctx.d = d; bo_ctx.sk = sk; bo_ctx.nparts = nparts; bo_ctx.hold_depth = hold_depth;
    bo_ctx.pal_map = cur_pal_map; bo_ctx.cam_x = cam_x; bo_ctx.cam_y = cam_y; bo_ctx.overlays = overlays;
    bo_ctx.xr = 1 + (cam_x & 1);
    bo_ctx.flags = (unsigned short)((held ? 2 : 0) | (later || wall_seen ? 4 : 0)); bo_ctx.thugs = 0; bo_ctx.boss_hp = 0xFFFF;
    bo_enemies();
    dp = bo_ctx.dp; m = (short)(bo_ctx.sk_end - sk); overlays = bo_ctx.overlays; boss = (short)(bo_ctx.flags & 1);
    frame_thugs = bo_ctx.thugs;
    frame_boss_hp = bo_ctx.boss_hp;
    if (world.lv.loop_phase == AREA_ENDING) ending_flat(d, dp);
    if (later) later_water();
#else
    for (i = 0; i < 14; i++) {
        Enemy *e = &enemies[i];
        short is_boss;
        if (!(e->flags & 0x80)) continue;
        if (e->desc == 0x89E3) thugs++;
        is_boss = e->type == 0x0A;
        if (is_boss) boss_hp = e->health;
        boss |= is_boss;
        if (later || wall_seen) {               /* a type FF2 never links: no parts (no frame, no palette looked up) */
            unsigned char t = e->type & 63;
            if (never_linked[t >> 3] & (1 << (t & 7))) continue;
        }
        SLOT_PARTS(e, i + 2, is_boss, 0);
    }
    frame_thugs = thugs;
    frame_boss_hp = boss_hp;
    if (world.lv.loop_phase == AREA_ENDING) ending_flat(d, dp);
    if (later) later_water();
#endif
    /* nearest (largest depth) first, ties in slot order: earlier CPS-1
     * objects are drawn on top. A slot's parts are neighbours with one depth,
     * so the slots were sorted as they came (SLOT_PARTS): keys depth <<
     * PART_BITS | PARTS - 1 - first part (unique; depth < 2^18) sorted down
     * give that order, each slot's parts in turn. */
#ifndef BO_C
    bo_ctx.o = o; bo_ctx.sk = sk; bo_ctx.pieces = 0; bo_ctx.missing = 0; bo_ctx.held_shown = 0; bo_ctx.boss_shown = 0;
    bo_emit();
    o = bo_ctx.o; pieces = bo_ctx.pieces; missing = bo_ctx.missing; held_shown = (short)bo_ctx.held_shown; boss_shown = (short)bo_ctx.boss_shown;
#else
    for (i = 0; i < m; i++) {
        short p = (short)((PARTS - 1) - (sk[i] & ((1 << PART_BITS) - 1))), c = nparts[p];
        const Drawn *dk = &d[p];
        for (; c; c--, dk++) {
            Memo *mm = &memo[dk->part];
            const Frame *f = mm->set && mm->key == dk->key ? mm->frame : find_frame(mm, dk->key);
            const short *q, *b, *e;
            unsigned short attr, cnt, hair = 0, hattr = 0;
            short x0, y0;
            if (!f) {
                missing++;
                STATS->missing_key = dk->key;
                STATS->missing_who = dk->who;
                continue;
            }
            if (dk->tag) {
                if (dk->tag & D_HELD) held_shown++;
                if (dk->tag & D_BOSS) boss_shown = 1;
            }
            attr = dk->attr;
            if (dk->own) {                       /* the frame's last pieces: the hair */
                hair = mm->hair;
                hattr = hair_pal[dk->own - 1];
            } else if (attr == 0xFF) { STATS->pal_misses++; attr = 0; }
            x0 = dk->x0; y0 = dk->y0;
            q = (const short *)f->pieces;        /* Piece: dx, dy, code */
            b = mm->ext;
            e = b;
            if (dk->facing) { attr |= 0x0020; hattr |= 0x0020; e += 2; }
            if (sprite_front > 0 && dk->pad &&        /* priority 2 under a level at 3: after the rest (later.c) */
                later_defer(q, (unsigned short)(f->count - hair), hair, attr, hattr, x0, y0, dk->facing)) {
            } else if ((unsigned short)(x0 - e[0]) <= (unsigned short)e[1] && (unsigned short)(y0 - b[4]) <= (unsigned short)b[5]) {
                unsigned short body = (unsigned short)(f->count - hair);
                cnt = f->count < OBJ_PIECES - pieces ? f->count : (unsigned short)(OBJ_PIECES - pieces);
                pieces = (unsigned short)(pieces + cnt);
                if (cnt > body) {                /* the hair pieces in their palette */
                    if (body) {
                        if (dk->facing) o = emit_flipped(o, q, body, x0, y0, attr);
                        else o = emit_pieces(o, q, body, x0, y0, attr);
                    }
                    if (dk->facing) o = emit_flipped(o, q + 3 * body, (unsigned short)(cnt - body), x0, y0, hattr);
                    else o = emit_pieces(o, q + 3 * body, (unsigned short)(cnt - body), x0, y0, hattr);
                } else if (cnt) {
                    if (dk->facing) o = emit_flipped(o, q, cnt, x0, y0, attr);
                    else o = emit_pieces(o, q, cnt, x0, y0, attr);
                }
            } else {                             /* near or past an edge: piece by piece */
                unsigned short room = (unsigned short)(OBJ_PIECES - pieces), left = room;
                o = emit_culled(o, q, (unsigned short)(f->count - hair), x0, y0, attr, dk->facing, &left);
                if (hair) o = emit_culled(o, q + 3 * (f->count - hair), hair, x0, y0, hattr, dk->facing, &left);
                pieces = (unsigned short)(pieces + room - left);
                STATS->culled_parts++;
            }
        }
    }
#endif
    if (occ_ndef) o = later_occlude(o, &pieces);
    else STATS->occ_last = 0;
    o = later_band(o, &pieces);
    later_depart_frame();
#if defined(ENDPIC_SPR_SOLID) && defined(ENDING_TEXT)
    if (endpic_mask) o = endpic_mask_sprites(o, &pieces);
#endif
    obj_end(o);
    STATS->missing_frames = missing;
    STATS->missing_total += missing;
    STATS->overlays = overlays;
    if (boss) {                              /* the stomper: frames active, frames drawn */
        STATS->boss_frames++;
        if (boss_shown) STATS->boss_drawn++;
    }
    if (held) {                              /* frames with a held object, and those where all of them showed */
        for (i = 0; i <= P3_SLOT; i++) held_at[i] = 0;
        STATS->held_frames++;
        if (held_shown >= held) STATS->held_shown++;
    }
    return pieces;
}

/* long reads of word arrays (even addresses: a 68000 long access needs only
 * word alignment); the video RAM takes a long as two words, high first */
typedef unsigned long __attribute__((may_alias)) ulong_alias;

/* n > 0 longs to video RAM: move.l (a0)+,(a1)+ / move.l d,(a1)+ with dbra
 * (GCC's loops use indexed moves, about half as fast again) */
static volatile unsigned long *copy_longs(volatile unsigned long *d, const ulong_alias *q, short n)
{
#ifdef __mc68000__
    n--;
    __asm__ volatile("1:\tmove.l (%1)+,(%0)+\n\tdbra %2,1b" : "+a"(d), "+a"(q), "+d"(n) : : "memory", "cc");
#else
    while (n--) *d++ = *q++;
#endif
    return d;
}
static volatile unsigned long *fill_longs(volatile unsigned long *d, unsigned long v, short n)
{
#ifdef __mc68000__
    n--;
    __asm__ volatile("1:\tmove.l %2,(%0)+\n\tdbra %1,1b" : "+a"(d), "+d"(n) : "d"(v) : "memory", "cc");
#else
    while (n--) *d++ = v;
#endif
    return d;
}

/* n longs from q to d (even addresses), six at a time through registers
 * (movem.l), the rest one by one; the end of d */
static volatile unsigned long *copy_block(volatile unsigned long *d, const ulong_alias *q, short n)
{
#ifdef __mc68000__
    __asm__ volatile("bra 2f\n"
                     "1:\tmovem.l (%1)+,%%d1-%%d6\n\tmovem.l %%d1-%%d6,(%0)\n\tlea 24(%0),%0\n"
                     "2:\tsub.w #6,%2\n\tbcc 1b\n\taddq.w #6,%2\n\tbra 4f\n"
                     "3:\tmove.l (%1)+,(%0)+\n"
                     "4:\tsubq.w #1,%2\n\tbcc 3b"
                     : "+a"(d), "+a"(q), "+d"(n) : : "d1", "d2", "d3", "d4", "d5", "d6", "memory", "cc");
#else
    while (n-- > 0) *d++ = *q++;
#endif
    return d;
}
static void copy_words(unsigned long dst, const unsigned short *src, int n)
{
    volatile unsigned long *d = (volatile unsigned long *)dst;
    if (n >> 1) d = copy_block(d, (const ulong_alias *)src, (short)(n >> 1));
    if (n & 1) *(volatile unsigned short *)d = src[n - 1];
}

/* the scroll2 tilemap: SC2_CLEAN every tile blank, SC2_SELECT blank but the
 * select screen's (select_enter drew it on a clean one), 0 anything else */
enum { SC2_DIRTY, SC2_CLEAN, SC2_SELECT };
_Static_assert(SELECT_BG_H <= 16, "the select screen's rows lie in one chunk of each column");
static volatile short sc2_state;

/* a layer holds no area column */
static void layer_forget(Layer *l)
{
    short i;
    for (i = 0; i < 64; i++) { l->loaded[i] = -1; l->filled[i] = 0; }
    l->ok_first = NOT_LOADED;
}

/* every tile (code, attribute 0) of a 64 x 64 tilemap */
static void clear_layer(Layer *l, unsigned short blank)
{
    fill_block((volatile void *)l->ram, (unsigned long)blank << 16, 4096);
    layer_forget(l);
    if (l == &sc2) sc2_state = SC2_CLEAN;
}

static void hardware_init(void)
{
    int i;
    clear_layer(&sc2, BLANK_SC2);
    clear_layer(&sc3, BLANK_SC3);
    fill_longs((volatile unsigned long *)SC2_BLANK_RAM, (unsigned long)BLANK_SC2 << 16, 4096);
    fill_longs((volatile unsigned long *)SC3_BLANK_RAM, (unsigned long)BLANK_SC3 << 16, 4096);
    fill_block((volatile void *)0x920000UL, 0x4bffUL << 16, 4096);                   /* the screens' own tilemaps */
    fill_block((volatile void *)0x924000UL, (unsigned long)BLANK_SC2 << 16, 4096);
    fill_block((volatile void *)0x928000UL, (unsigned long)BLANK_SC3 << 16, 4096);
    for (i = 0; i < 4096; i++) { REG16(SC1_RAM + i * 4) = 0x4bff; REG16(SC1_RAM + i * 4 + 2) = 0; }
    /* FF2 shows screen lines 16-215 only: lines 0-15 have no layer on the main
     * screen ($212C = 0 until line 16, backdrop black) and the V-IRQ at line 216 ($4209 =
     * $D8) clears $212C and sets forced blank ($2100 = $8F) to the frame's end
     * (Mesen: every frame of the boot, door, area 1, area 2 and clear captures,
     * out/pres). scroll1 rows 2 and 3 (screen lines 0-15 at scroll 0) and row
     * 29 (lines 216-223) solid black, scroll1 palette 0 pen 0; scroll1 is
     * drawn over the sprites and both scroll layers (CPS-B layer control) */
    for (i = 0; i < 64; i++) {
        unsigned long at = SC1_RAM + (unsigned long)(2 + (i << 5)) * 4;
        REG16(at) = SC1_BLACK; REG16(at + 2) = 0;
        REG16(at + 4) = SC1_BLACK; REG16(at + 6) = 0;
        at = SC1_RAM + (unsigned long)(29 + (i << 5)) * 4;
        REG16(at) = SC1_BLACK; REG16(at + 2) = 0;
    }
    obj_end((volatile unsigned short *)OBJ_RAM_A);
    obj_end((volatile unsigned short *)OBJ_RAM_B);
    obj_end((volatile unsigned short *)OBJ_RAM_C);
    CPSA(CPSA_OBJ_BASE) = OBJ_RAM_B >> 8;
    CPSA(CPSA_SC1_BASE) = SC1_RAM >> 8;
    CPSA(CPSA_SC2_BASE) = SC2_RAM >> 8;
    CPSA(CPSA_SC3_BASE) = SC3_RAM >> 8;
    CPSA(CPSA_OTHER_BASE) = OTHER_RAM >> 8;
    /* the CPS-A registers nothing else writes: scroll1's x (FF2's HUD and texts at 0), the stars' scrolls and the
     * row-scroll offset (stars and row scroll off: CPSA_VIDEOCONTROL bit 0, CPSB_LAYER_CTRL); a board powers on
     * with them random (MAME at 0) */
    CPSA(CPSA_SC1_X) = 0;
    for (i = 0x18; i <= 0x20; i += 2) CPSA(i) = 0;    /* star 1 x / y, star 2 x / y, row-scroll offset */
    CPSA(CPSA_VIDEOCONTROL) = 0x003e;
    CPSB(CPSB_LAYER_CTRL) = 0x12ce;
    {
        static const unsigned short masks[4] = PRIORITY_MASKS;
        for (i = 0; i < 4; i++) CPSB(CPSB_PRIO0 + 2 * i) = masks[i];
    }
    CPSB(CPSB_PALETTE_CTRL) = 0x3f;
}


/* ---- palettes and FF2's screen brightness ----
 * pal_src holds the four palette pages at full brightness (sprites, scroll1,
 * scroll2, scroll3). The CPS-A copies the palette from GFX RAM when its base
 * register is written, so two palette sets in GFX RAM take turns: the one on
 * screen and the one built next, latched in the vblank that shows the
 * sprites of the same game frame. FF2 fades with the INIDISP brightness b
 * (0-15; Mesen draws a colour times b / 15): its hooks $80:D7AF (fade-out),
 * $80:D6D0 (fade-in) give b, screen off ($80:800C) is black. A page at level
 * b has each colour nibble n as round(n * b / 15) (two 256-byte tables, one
 * per colour byte; the brightness nibble stays). During a fade the next
 * level is built one page a frame ahead, so a level change only flips. */
static const unsigned long pal_set_ram[2] = { PAL_RAM, PAL_RAM2 };
static unsigned short pal_src[4][512];
static unsigned short pal_ver[4];        /* bumped on every change of a source page */
static unsigned short pal_words[4];      /* words in use: up to the last palette holding a colour */
static short pal_level = 15;             /* the level FF2 asks for */
static short pal_shown;                  /* the set latched last */
static volatile short pal_flip = -1;     /* the set the next vblank latches */
static struct { short level; unsigned short ver, done; } built[2][4];   /* each set's pages: level, source version, words done */
/* per level b: high byte (brightness, red), low byte (green, blue), each
 * colour nibble n as round(n * b / 15) = (n * b * 2 + 15) / 30; constant
 * tables in ROM */
#define PAL_SC(n, b) (((n) * (b) * 2 + 15) / 30)
#define PAL_TL1(b, i) (unsigned char)((PAL_SC((i) >> 4, b) << 4) | PAL_SC((i) & 15, b))
#define PAL_TH1(b, i) (unsigned char)(((i) & 0xF0) | PAL_SC((i) & 15, b))
#define PAL_R16(F, b, h) F(b, (h) * 16 + 0), F(b, (h) * 16 + 1), F(b, (h) * 16 + 2), F(b, (h) * 16 + 3), \
    F(b, (h) * 16 + 4), F(b, (h) * 16 + 5), F(b, (h) * 16 + 6), F(b, (h) * 16 + 7), F(b, (h) * 16 + 8), \
    F(b, (h) * 16 + 9), F(b, (h) * 16 + 10), F(b, (h) * 16 + 11), F(b, (h) * 16 + 12), F(b, (h) * 16 + 13), \
    F(b, (h) * 16 + 14), F(b, (h) * 16 + 15)
#define PAL_R256(F, b) { PAL_R16(F, b, 0), PAL_R16(F, b, 1), PAL_R16(F, b, 2), PAL_R16(F, b, 3), PAL_R16(F, b, 4), \
    PAL_R16(F, b, 5), PAL_R16(F, b, 6), PAL_R16(F, b, 7), PAL_R16(F, b, 8), PAL_R16(F, b, 9), PAL_R16(F, b, 10), \
    PAL_R16(F, b, 11), PAL_R16(F, b, 12), PAL_R16(F, b, 13), PAL_R16(F, b, 14), PAL_R16(F, b, 15) }
#define PAL_LEVELS(F) { PAL_R256(F, 0), PAL_R256(F, 1), PAL_R256(F, 2), PAL_R256(F, 3), PAL_R256(F, 4), PAL_R256(F, 5), \
    PAL_R256(F, 6), PAL_R256(F, 7), PAL_R256(F, 8), PAL_R256(F, 9), PAL_R256(F, 10), PAL_R256(F, 11), \
    PAL_R256(F, 12), PAL_R256(F, 13), PAL_R256(F, 14), PAL_R256(F, 15) }
static const unsigned char pal_th[16][256] = PAL_LEVELS(PAL_TH1), pal_tl[16][256] = PAL_LEVELS(PAL_TL1);
#define PAL_QUOTA 384                    /* words built ahead a frame (a stage's pages hold 1,400 or fewer) */

/* page's 32 palettes from src (its first npal, the rest 0: a source shorter than 32 palettes is not read past its
 * end), or by their indexes ix into the later areas' pool when ix is set */
static void pal_source_n(short page, const unsigned short *src, const unsigned short *ix, short npal)
{
    short n;
    if (ix) later_pals_copy(pal_src[page], ix, 32);
    else {
        const ulong_alias *q = (const ulong_alias *)src;
        ulong_alias *d = (ulong_alias *)pal_src[page];
        for (n = 0; n < npal * 8; n++) d[n] = q[n];
        if (n < 256) fill_block(&d[n], 0, (unsigned long)(256 - n));   /* (movem.l: the title's entry frame) */
    }
    n = 512;
    while (n > 0 && !(pal_src[page][n - 1] | pal_src[page][(n - 1) & ~15])) n = (short)((n - 1) & ~15);
    pal_words[page] = (unsigned short)n;
    pal_ver[page]++;
}
static void pal_source_ix(short page, const unsigned short *src, const unsigned short *ix) { pal_source_n(page, src, ix, 32); }
static void pal_source(short page, const unsigned short *src) { pal_source_n(page, src, 0, 32); }

/* up to `max` more words of set s, page p at `level`; the words built */
static short pal_build(short s, short p, short level, short max)
{
    unsigned short from;
    short n;
    if (built[s][p].level != level || built[s][p].ver != pal_ver[p]) {
        built[s][p].level = level; built[s][p].ver = pal_ver[p]; built[s][p].done = 0;
    }
    from = built[s][p].done;
    n = (short)(pal_words[p] - from);
    if (n > max) n = max;
    if (n <= 0) return 0;
    built[s][p].done = (unsigned short)(from + n);
    {
        volatile unsigned short *d = (volatile unsigned short *)(pal_set_ram[s] + (unsigned long)p * 0x400) + from;
        const unsigned short *q = pal_src[p] + from;
        if (level >= 15) copy_words((unsigned long)d, q, n);
        else if (level <= 0) {
            if (n >> 1) { fill_block(d, 0, (unsigned long)(n >> 1)); d += n & ~1; }
            if (n & 1) *d = 0;
        } else {
#ifdef __mc68000__
            /* each colour byte through its table; t's high byte stays 0 (an index). Scroll1's page is mostly
             * zero words (the HUD's and the texts' palettes, about 70%): there a zero word is written as it
             * is (both tables give 0 for 0) and a colour takes its high byte again from the source (34 / 78
             * cycles a word against 54); the other pages four words a pass (54 against 62) */
            volatile unsigned char *db = (volatile unsigned char *)d;
            const unsigned char *qb = (const unsigned char *)q;
            short t = 0, k = (short)(n - 1), w, j;
            if (p == 1)
                __asm__ volatile("1:\tmove.w (%1)+,%4\n\tjne 2f\n\tmove.w %4,(%0)+\n\tdbra %2,1b\n\tjra 3f\n"
                                 "2:\tmove.b -2(%1),%3\n\tmove.b 0(%5,%3.w),(%0)+\n"
                                 "\tmove.b %4,%3\n\tmove.b 0(%6,%3.w),(%0)+\n\tdbra %2,1b\n3:"
                                 : "+a"(db), "+a"(qb), "+d"(k), "+d"(t), "=&d"(w) : "a"(pal_th[level]), "a"(pal_tl[level]) : "memory", "cc");
            else {
                j = (short)((n >> 2) - 1);
                k = (short)((n & 3) - 1);
#define PAL_B1 "\tmove.b (%1)+,%4\n\tmove.b 0(%5,%4.w),(%0)+\n\tmove.b (%1)+,%4\n\tmove.b 0(%6,%4.w),(%0)+\n"
                __asm__ volatile("\ttst.w %2\n\tjmi 2f\n1:" PAL_B1 "\tdbra %2,1b\n"
                                 "2:\ttst.w %3\n\tjmi 4f\n3:" PAL_B1 PAL_B1 PAL_B1 PAL_B1 "\tdbra %3,3b\n4:"
                                 : "+a"(db), "+a"(qb), "+d"(k), "+d"(j), "+d"(t) : "a"(pal_th[level]), "a"(pal_tl[level]) : "memory", "cc");
#undef PAL_B1
            }
#else
            short k;
            for (k = 0; k < n; k++) d[k] = (unsigned short)((pal_th[level][q[k] >> 8] << 8) | pal_tl[level][q[k] & 0xFF]);
#endif
        }
    }
    return n;
}

/* one source colour changed in place: each set holding that page's current
 * version takes the word at its level, and the shown set is latched again
 * (the page needs no rebuild) */
static void pal_poke(short p, unsigned short i, unsigned short w)
{
    short s;
    pal_src[p][i] = w;
    for (s = 0; s < 2; s++) {
        short l = built[s][p].level;
        if (built[s][p].ver != pal_ver[p] || built[s][p].done <= i) continue;
        ((volatile unsigned short *)(pal_set_ram[s] + (unsigned long)p * 0x400))[i] =
            l >= 15 ? w : l <= 0 ? 0 : (unsigned short)((pal_th[l][w >> 8] << 8) | pal_tl[l][w & 0xFF]);
    }
    if (pal_flip < 0) pal_flip = pal_shown;
}

static int pal_set_ok(short s, short level)
{
    short p;
    for (p = 0; p < 4; p++)
        if (built[s][p].level != level || built[s][p].ver != pal_ver[p] || built[s][p].done < pal_words[p]) return 0;
    return 1;
}

static void hardware_palettes(void)
{
    short s, p, i;
    pal_source(0, palette_obj);
    for (i = 0; i < 32; i++) pal_src[0][HUD_PORTRAIT_PAL * 16 + i] = hud_obj_pal[i];   /* the HUD portraits' */
    pal_words[0] = 512;
    pal_source(1, palette_sc1);
    for (i = 0; i < 32; i++) pal_src[1][HUD3_PAL_OWN3 * 16 + i] = hud3_pal[i];   /* the 3-player HUD's two */
    for (i = 0; i < 32; i++) pal_src[1][TITLE2_AE_PAL * 16 + i] = title2_ae_pal[i];   /* the title's ARCADE EDITION */
    for (i = 0; i < 32; i++) pal_src[1][CONT_SC1_PAL * 16 + i] = cont_sc1_pal[i];      /* the continue screen's text */
#ifdef HUDFACE_SC1_FIRST
    for (i = 0; i < (short)sizeof hudface_icon_pals; i++)   /* the knock-out icon's colours in 2P panel 1's column 43 */
        for (p = 0; p < 3; p++)
            pal_src[1][hudface_icon_pals[i] * 16 + HUDFACE_ICON_PENS + p] = palette_sc1[HUDFACE_ICON_PAL * 16 + 1 + p];
#endif
    if (pal_words[1] < CONT_SC1_PAL_END * 16) pal_words[1] = CONT_SC1_PAL_END * 16;
    for (s = 0; s < 2; s++) {
        fill_longs((volatile unsigned long *)pal_set_ram[s], 0, 0x1800 / 4);   /* the backdrop pen too */
        for (p = 0; p < 4; p++) pal_build(s, p, 15, 512);
    }
    pal_shown = 0;
    CPSA(CPSA_PAL_BASE) = PAL_RAM >> 8;
}

/* once per game frame, after the game: the set for FF2's level now (what
 * the pre-build left is finished here), flipped at the vblank; during a fade
 * up to PAL_QUOTA words of the next level (4 frames a level) */
static unsigned short pal_seen;
#ifdef LINE_STRESS
/* A check (not FF2): bands of N 16 x 16 pieces on the same 16 lines, N per band from stress_n, six pages of bands
 * shown 128 frames each in turn. Piece i of a band is at x = step * i (step 16, or less to fit 384 pixels) in sprite
 * palettes 29 / 30 alternately (tile 0x5AFF, every pixel pen 0: white / red), so each drawn piece shows as a stripe
 * and the band ends early where a model drops pieces. The list replaces the game's (no other sprite). */
static const unsigned char stress_n[6][9] = { { 8, 16, 24, 32, 40, 48, 64 }, { 56, 72, 80 }, { 96, 112 },
                                              { 128, 88 }, { 160, 64 }, { 200, 48 } };
static void pal_poke(short p, unsigned short i, unsigned short w);
static void line_stress(volatile unsigned short *o)
{
    static unsigned short t;
    short k, i, page = (short)((t++ >> 7) % 6);
    pal_poke(0, 29 * 16, 0xFFFF);
    pal_poke(0, 30 * 16, 0xFF00);
    for (k = 0; k < 9; k++) {
        short n = stress_n[page][k], step = n <= 24 ? 16 : (short)(368 / (n - 1));
        if (!n) break;
        for (i = 0; i < n; i++) {
            *o++ = (unsigned short)(i * step + OBJ_X0); *o++ = (unsigned short)(k * 24 + 8 + OBJ_Y0);
            *o++ = 0x5AFF; *o++ = (unsigned short)(29 + (i & 1));
        }
    }
    obj_end(o);
}
#endif
static void pal_frame(void)
{
    /* pal_seen: the sources and level the shown set was checked for */
    short back = (short)(pal_shown ^ 1), p, next = -1, quota = PAL_QUOTA;
    unsigned short key = (unsigned short)(pal_ver[0] + pal_ver[1] + pal_ver[2] + pal_ver[3] + (pal_level << 12));
    short fading = world.lv.loop_phase == AREA_FADE_OUT || world.lv.loop_phase == AREA_FADE_IN;
    if (world.lv.loop_phase >= AREA_ENDING) {       /* the ending's screen on / off and fades write $2100's image; the
                                                       scene between stages' too, black from its text's end */
        pal_level = (short)(world.brightness & 0x80 || end_dark ||
                            (world.lv.loop_phase == AREA_SCENE && scene_text_done(&world)) ? 0 : world.brightness & 15);
        end_dark = 0;
        key = (unsigned short)(pal_ver[0] + pal_ver[1] + pal_ver[2] + pal_ver[3] + (pal_level << 12));
    }
    if (key == pal_seen && !fading) return;
    pal_seen = key;
    if (!pal_set_ok(pal_shown, pal_level)) {
        for (p = 0; p < 4; p++) pal_build(back, p, pal_level, 512);
        pal_shown = back;
        pal_flip = back;
        return;
    }
    if (world.lv.loop_phase == AREA_FADE_OUT && pal_level > 0) next = (short)(pal_level - 1);
    else if (world.lv.loop_phase == AREA_FADE_IN && pal_level < 15) next = (short)(pal_level + 1);
    if (next < 0) return;
    for (p = 0; p < 4 && quota > 0; p++) quota = (short)(quota - pal_build(back, p, next, quota));
}

/* x / dim, rounded toward zero as C division */
static short div_dim(const Layer *l, int x)
{
    return (short)(x >= 0 ? x >> l->shift : -((-x) >> l->shift));
}

/* area column c of patch p into the scroll2 tilemap (its column must be there) */
static void bg_patch_column(const BgPatch *p, short c)
{
    sc2_state = SC2_DIRTY;
    const unsigned short *q = p->cells + mulu16((unsigned short)(c - p->col), (unsigned short)(p->nrows * 2));
    unsigned long col = sc2.ram + mulu16((unsigned short)(c & 63), sc2.col_bytes);
    short r;
    for (r = p->row; r < p->row + p->nrows; r++, q += 2)
        *(volatile unsigned long *)(col + mulu16((unsigned short)(r >> 4), sc2.chunk_bytes) + ((r & 15) << 2)) = *(const ulong_alias *)q;
}

/* the line wobble (type $21, docs/re/objects.md): FF2 scrolls BG1's screen
 * lines 0-135 to $DC6F instead of $2034, moving the street's top 0-3 lines
 * down (a 128-frame triangle) while the rest stays. CPS-1 scroll2 has no
 * per-line vertical scroll: the street's cells above the split come in four
 * versions (stage_wobble: moved down 1-3 lines; build_stage_assets.py) and
 * the columns the tilemap holds take the one for $2034 - $DC6F, while the
 * object lives and the street's first screen line is the one they were made
 * for. */
static const StageWobble *wob;          /* the area's set, 0 none */
static short wob_k, wob_want;           /* lines moved down: in the tilemap, wanted */

/* rows 0..nrows - 1 of area column c, moved down k lines (0: the street's own) */
static void wob_column(short c, short k)
{
    sc2_state = SC2_DIRTY;
    const ulong_alias *q = (const ulong_alias *)(k ? wob->cells[k - 1] + mulu16((unsigned short)(c - wob->col), (unsigned short)(wob->nrows * 2))
                                                   : col_words(&sc2, c));
    copy_block((volatile unsigned long *)(sc2.ram + mulu16((unsigned short)(c & 63), sc2.col_bytes)), q,
               (short)wob->nrows);              /* nrows <= 16: one chunk */
}

/* an area whose street is converted by windows (build_stage_assets.py:
 * WIN_COLS columns, 16 palettes fitted to each and the colours FF2 shows
 * there; even windows palettes 0-15, odd 16-31): the windows on screen get
 * their palettes as the camera moves */
static short win_half[2];               /* the window whose palettes each half holds */
static short layer_state;               /* the layers' colour state (layer_state_frame) */
static short win_sx, win_h0, win_h1;      /* win_frame's last scroll and win_half as it left them */
static const StageArea *win_area;
static void win_frame(void)
{
    short k;
    if (!area || !area->windows) return;
    /* the screen's edges in the same windows, each half holding its window, as the last call left them: nothing
     * to do (both edges are less than 384 apart, so the halves hold both windows after a call) */
    if (sc2.sx == win_sx && win_half[0] == win_h0 && win_half[1] == win_h1 && area == win_area) return;
    for (k = 0; k < 2; k++) {
        short x = (short)(sc2.sx + k * (SCREEN_W - 1)), w;
        w = x < 0 ? 0 : (short)(mulu16((unsigned short)(x >> 7), 0xAAAB) >> 17);   /* x / 384 (WIN_COLS * 16) */
        unsigned short *d;
        const unsigned short *q;
        short i;
        if (w < 0) w = 0;
        if (w >= (short)area->windows) w = (short)(area->windows - 1);
        if (win_half[w & 1] == w) continue;
        win_half[w & 1] = w;
        d = &pal_src[2][(w & 1) * 256];
        if (later_pal_ix(2)) later_pals_copy(d, later_pal_ix(2) + (unsigned long)later_win_page(w, layer_state) * 16, 16);
        else {
            q = area->win_pal + (unsigned long)later_win_page(w, layer_state) * 256;
            for (i = 0; i < 256; i++) d[i] = q[i];
        }
        pal_words[2] = 512;
        pal_ver[2]++;
    }
    win_sx = sc2.sx; win_h0 = win_half[0]; win_h1 = win_half[1]; win_area = area;
}

/* the layers' colour state: by the camera (StageArea.state_x: FF2's level
 * script loads a palette set (op $85) once its scroll progress, the camera
 * before the game frame, reaches the set's x), the palette cycle
 * (eng_palette_copy), or both (StageArea.cycle: state = camera state x
 * cycle + the cycle's state); only the pens that differ between the states
 * change */
#define LAYER_POKES 24                  /* more pens than this changing: the pages are built again instead */
#define LAYER_PASS_N 64                 /* this many state pens or more: layer_state_frame's dbne passes */
static short layer_state, layer_cyc;
static unsigned short layer_cam;        /* the camera after the previous game frame */
/* with a cycle: the pens (indexes into state_pens) whose colour differs
 * between the cycle's states of one camera state; a step within one camera
 * state changes only those (the others hold that camera state's colours) */
#define CYC_PENS_MAX 256
static unsigned char cyc_pens[CYC_PENS_MAX];
static short n_cyc_pens = -1;           /* -1: not made for this area */
static unsigned short state_pen_end[4]; /* per page: the last state pen + 1 */
static unsigned short pass_end[4];      /* layer_state_frame's passes: state_pen_end of the state_pens below */
static const unsigned short *pass_end_of;
static void cyc_pens_make(void)
{
    const unsigned short *q = area->state_pens;
    short n = (short)q[0], i, k, c, step = (short)area->cycle;
    n_cyc_pens = 0;
    for (i = 0; i < 4; i++) state_pen_end[i] = 0;
    for (i = 0; i < n; i++)
        if ((q[1 + i] & 511) >= state_pen_end[q[1 + i] >> 9]) state_pen_end[q[1 + i] >> 9] = (unsigned short)((q[1 + i] & 511) + 1);
    for (i = 0; i < n; i++)
        for (k = 0; k < (short)area->states; k = (short)(k + step)) {
            for (c = 1; c < step; c++)
                if (q[1 + n + mulu16((unsigned short)(k + c), (unsigned short)n) + i] != q[1 + n + mulu16((unsigned short)k, (unsigned short)n) + i]) break;
            if (c < step) {
                if (n_cyc_pens == CYC_PENS_MAX || i > 255) { n_cyc_pens = -2; return; }   /* too many: every pen each time */
                cyc_pens[n_cyc_pens++] = (unsigned char)i;
                break;
            }
        }
}
/* layer_state_frame's pen passes (state pens below 2048, as one pal_src index). pen_same: how many of
 * src[x[0..n-1]] equal w[0..n-1] before the first that differs (n: all equal; n > 0). pen_set: each pen that
 * differs set, its page's bit (x >> 9) in the result */
static short pen_same(const unsigned short *x, const unsigned short *w, const unsigned short *src, short n)
{
#ifdef __mc68000__
    short k = (short)(n - 1);
    __asm__ volatile("1:\tmove.w (%0)+,%%d0\n\tadd.w %%d0,%%d0\n\tmove.w (%1)+,%%d1\n\tcmp.w 0(%3,%%d0.w),%%d1\n\tdbne %2,1b"
                     : "+&a"(x), "+&a"(w), "+&d"(k) : "a"(src) : "d0", "d1", "cc", "memory");
    return (short)(n - 1 - k);
#else
    short i;
    for (i = 0; i < n && src[x[i]] == w[i]; i++) ;
    return i;
#endif
}
static uint8_t pen_set(const unsigned short *x, const unsigned short *w, unsigned short *src, short n)
{
#ifdef __mc68000__
    unsigned long t = 0;
    short k = (short)(n - 1);
    /* x * 2 < 4096: rol.w #6 puts its page (bits 10-11) in bits 0-1 over zeros in bits 2-5 (bset takes bits 0-4) */
    __asm__ volatile("1:\tmove.w (%0)+,%%d0\n\tadd.w %%d0,%%d0\n\tmove.w (%1)+,%%d1\n\tcmp.w 0(%4,%%d0.w),%%d1\n\tjeq 2f\n"
                     "\tmove.w %%d1,0(%4,%%d0.w)\n\trol.w #6,%%d0\n\tbset %%d0,%3\n"
                     "2:\tdbra %2,1b"
                     : "+&a"(x), "+&a"(w), "+&d"(k), "+&d"(t) : "a"(src) : "d0", "d1", "cc", "memory");
    return (uint8_t)t;
#else
    uint8_t t = 0;
    short i;
    for (i = 0; i < n; i++) if (src[x[i]] != w[i]) { src[x[i]] = w[i]; t |= (uint8_t)(1 << (x[i] >> 9)); }
    return t;
#endif
}
static void layer_state_frame(void)
{
    short k, i, n, step;
    const unsigned short *q;
    unsigned short cam = layer_cam;
    layer_cam = (unsigned short)world.cam_x;
    if (!area || !area->states) return;
    step = area->cycle && area->state_x ? (short)area->cycle : 1;
    if (area->state_x) {
        for (k = 0; k + step < (short)area->states && cam >= area->state_x[k + step]; k = (short)(k + step)) ;
        if (step > 1) {
            if (state_want >= 0 && state_want < step) layer_cyc = state_want;
            k = (short)(k + layer_cyc);
        }
    }
    else if (state_want >= 0 && state_want < (short)area->states) k = state_want;
    else return;
    state_want = -1;
    if (k == layer_state) return;
    if (later_win_states() > 1) win_half[0] = win_half[1] = -1;   /* a later area's windows in each state */
    q = area->state_pens;
    n = (short)q[0];
    if (step > 1 && n_cyc_pens == -1) cyc_pens_make();
    if (step > 1 && n_cyc_pens >= 0 && k - layer_cyc == layer_state - layer_state % step &&
        pal_words[0] >= state_pen_end[0] && pal_words[1] >= state_pen_end[1] &&
        pal_words[2] >= state_pen_end[2] && pal_words[3] >= state_pen_end[3]) {   /* the cycle within one camera state */
        const unsigned short *w = q + 1 + n + mulu16((unsigned short)k, (unsigned short)n);
        layer_state = k;
        for (i = 0; i < n_cyc_pens; i++) {
            short j = cyc_pens[i], p = (short)(q[1 + j] >> 9);
            unsigned short pen = (unsigned short)(q[1 + j] & 511);
            if (pal_src[p][pen] != w[j]) pal_poke(p, pen, w[j]);
        }
        return;
    }
    layer_state = k;
    if (n >= LAYER_PASS_N) {   /* many state pens (a state pen, page << 9 | pen below 2048, indexes pal_src as one
                                * array; the converter's state_pens are sorted, each pen once): the pens that differ
                                * found by one dbne pass, their indexes kept while they are few; a page with a state
                                * pen past its words in use from state_pen_end, the pen where the pen-by-pen pass
                                * below would find it by a binary search, so the pokes and the pages' versions
                                * change in the same order */
        const unsigned short *wk = q + 1 + n + mulu16((unsigned short)k, (unsigned short)n), *pn = q + 1;
        unsigned short *src = &pal_src[0][0];
        short diff = 0, at[LAYER_POKES + 1], t[4], p;
        uint8_t wide = 0;
        if (pass_end_of != q)               /* per page its last pen + 1: the pen before the next page's first */
            for (p = 0; p < 4; p++) {
                unsigned short lo = 0, hi = (unsigned short)n, bound = (unsigned short)((p + 1) << 9);
                while (lo < hi) { unsigned short m = (unsigned short)((lo + hi) >> 1); if (pn[m] < bound) lo = (unsigned short)(m + 1); else hi = m; }
                pass_end[p] = (unsigned short)(lo && (pn[lo - 1] >> 9) == p ? (pn[lo - 1] & 511) + 1 : 0);
                pass_end_of = q;
            }
        for (p = 0; p < 4; p++) if (pass_end[p] > pal_words[p]) wide |= (uint8_t)(1 << p);
        for (i = 0; i < n; i++) {
            i = (short)(i + pen_same(pn + i, wk + i, src, (short)(n - i)));
            if (i == n) break;
            at[diff] = i;
            if (++diff > LAYER_POKES) break;
        }
        if (diff > LAYER_POKES) {           /* many: the sources set, the pages built again (pal_frame) */
            uint8_t touched = pen_set(pn + at[0], wk + at[0], src, (short)(n - at[0]));   /* pages with a pen changed */
            for (p = 0; p < 4; p++) {
                if (wide & (1 << p)) { pal_words[p] = 512; pal_ver[p]++; }
                if (touched & (1 << p)) pal_ver[p]++;
            }
            return;
        }
        for (p = 0; p < 4; p++) {           /* the index of page p's first pen past its words (n + 1: none) */
            unsigned short lo = 0, hi = (unsigned short)n, bound = (unsigned short)((p << 9) + pal_words[p]);
            t[p] = (short)(n + 1);
            if (!(wide & (1 << p))) continue;
            while (lo < hi) { unsigned short m = (unsigned short)((lo + hi) >> 1); if (pn[m] < bound) lo = (unsigned short)(m + 1); else hi = m; }
            t[p] = (short)lo;
        }
        for (i = 0; i <= diff; i++) {       /* the pens that differ in order (then n: the pages past their words left) */
            short a = i < diff ? at[i] : n;
            for (p = 0; p < 4; p++)
                if (t[p] <= a) { pal_words[p] = 512; pal_ver[p]++; t[p] = (short)(n + 1); }   /* the page again */
            if (i < diff) {
                unsigned short x = pn[a];
                pal_poke((short)(x >> 9), (unsigned short)(x & 511), wk[a]);
            }
        }
        return;
    }
    {                                       /* a state pen (page << 9 | pen) indexes pal_src as one array */
        const unsigned short *wk = q + 1 + n + mulu16((unsigned short)k, (unsigned short)n), *pn = q + 1;
        unsigned short *src = &pal_src[0][0];
        short diff = 0;
        for (i = 0; i < n && diff <= LAYER_POKES; i++) if (src[pn[i]] != wk[i]) diff++;
        if (diff > LAYER_POKES) {           /* many: the sources set, the pages built again (pal_frame) */
            uint8_t wide = 0, touched = 0;  /* pages with a pen past the words in use / with a pen changed */
            for (i = 0; i < n; i++) {
                unsigned short x = pn[i], w = wk[i];
                short p = (short)(x >> 9);
                if ((x & 511) >= pal_words[p]) wide |= (uint8_t)(1 << p);
                if (src[x] != w) { src[x] = w; touched |= (uint8_t)(1 << p); }
            }
            for (i = 0; i < 4; i++) {
                if (wide & (1 << i)) { pal_words[i] = 512; pal_ver[i]++; }
                if (touched & (1 << i)) pal_ver[i]++;
            }
            return;
        }
        for (i = 0; i < n; i++) {
            unsigned short x = pn[i], pen = (unsigned short)(x & 511), w = wk[i];
            short p = (short)(x >> 9);
            if (pen >= pal_words[p]) { pal_words[p] = 512; pal_ver[p]++; }   /* past the words in use: the page again */
            if (src[x] != w) pal_poke(p, pen, w);
        }
    }
}

static short wob_slot;                   /* where the wobble object was found last */
static void wob_frame(void)
{
    short i, k = 0;
    if (wob && sc2.sy == wob->line0) {
        const Enemy *e = &enemies[wob_slot];
        if ((e->flags & 0xC0) != 0x80 || e->desc != WOBBLE_DESC)   /* (any active one: k is the level's) */
            for (i = 0, e = enemies; i < 14 && ((e->flags & 0xC0) != 0x80 || e->desc != WOBBLE_DESC); i++, e++) ;
        else i = 0;
        if (i < 14) {
            wob_slot = (short)(e - enemies);
            k = (short)(world.lv.cam_copy[1] - world.lv.wobble_y);
            if (k < 0 || k > 3) k = 0;
        }
    }
    wob_want = k;
}

/* in the vblank: the queued copies' cells in the columns the tilemap holds */
static void bg_patches_draw(void)
{
    short i, c, k, n = bg_qdraw;
    for (i = 0; i < n; i++) {
        const BgPatch *p = bg_queue[i];
        for (c = (short)p->col; c < p->col + p->ncols; c++)
            if (sc2.loaded[c & 63] == c) bg_patch_column(p, c);
    }
    for (k = 0; i < n_queued; i++, k++) bg_queue[k] = bg_queue[i];
    n_queued = k;
    bg_qready = (short)(bg_qready > n ? bg_qready - n : 0);
    bg_qdraw = 0;
}

/* the columns around the screen, loaded when the tilemap column holds another;
 * at most max of them; returns how many were left for later. The same range
 * as last time with every column loaded then needs no scan. */
static short stream_columns(Layer *l, short max)
{
    short c, first = (short)(div_dim(l, l->sx) - 1), last = (short)(div_dim(l, l->sx + SCREEN_W) + 1);
    short rows, rpc, left = 0;
    unsigned short chunk;
    unsigned long blank;
    if (first == l->ok_first && last == l->ok_last) return 0;
    LATER_STREAM_MARK(l, first, last, max);    /* (later.c: a break's waiting cells on these columns lost) */
    rows = l->rows; rpc = l->rows_per_chunk; chunk = l->chunk_bytes;
    blank = (unsigned long)l->blank << 16;
    for (c = first; c <= last; c++) {
        const unsigned short *src;
        unsigned long at;
        short r, n = 0, filled;
        if (l->loaded[c & 63] == c) continue;
        if (!max) { left++; continue; }
        max--;
        if (l == &sc2) sc2_state = SC2_DIRTY;
        l->loaded[c & 63] = c;
        at = l->ram + mulu16((unsigned short)(c & 63), l->col_bytes);
        if (c >= 0 && (c < l->ncols || l->wrap)) {
            short k, cc = c;
            if (l->wrap) cc = (short)((unsigned short)c % (unsigned short)l->wrap);
            src = col_words(l, cc);
            for (r = 0; r < rows; r += rpc, at += chunk, n++) {     /* rpc tiles (code, attribute) a chunk */
                copy_longs((volatile unsigned long *)at, (const ulong_alias *)src, rpc);
                src += rpc * 2;
            }
            if (l == &sc2) {                                        /* the area's kept block copies, the wobble */
                for (k = 0; k < n_kept; k++)
                    if (c >= bg_kept[k]->col && c < bg_kept[k]->col + bg_kept[k]->ncols) bg_patch_column(bg_kept[k], c);
                if (wob_k && c >= wob->col && c < wob->col + wob->ncols) wob_column(c, wob_k);
            }
            if (later) later_column(l, c);                         /* a later area's copied cells */
        }
        filled = l->filled[c & 63];
        l->filled[c & 63] = (unsigned char)n;
        for (; n < filled; n++, at += chunk)                   /* below the area's rows, or outside it */
            fill_longs((volatile unsigned long *)at, blank, rpc);
    }
    l->ok_first = left ? NOT_LOADED : first;
    l->ok_last = last;
    return left;
}

/* the area's backgrounds and palettes. The layers show the blank tilemaps
 * (as FF2's screen is off between areas) while vblank streams the screen's
 * columns, a few a vblank, then the area's tilemaps again; streaming waits
 * for the main loop's scroll of the new area (bg_ready). */
/* area_next's switch (an area left after its fade-out): the blank layer bases wanted by the main loop (BLANK_WANT),
 * taken with the list of the switch's frame (BLANK_PEND) and written by the vblank that shows that list's frame,
 * with its black palette; the frame before (the fade-out's last, shown at level 0: sandbox_trace) keeps the old
 * area's layers, HUD and title rows, so no part of the new area's setup is drawn before its palette is black. One
 * word, so the vblank's frames without a switch test it once in each of its two places */
#define BLANK_WANT 1
#define BLANK_PEND 2
static volatile short blank_st;

static void area_switch(short a)
{
    short i;
    bg_ready = 0;
    wall_seen = 0;
    STATS->switches++;
    n_kept = 0;                                  /* FF2 loads the area's map again */
    n_queued = bg_qready = bg_qdraw = 0;
    go_reset();
    wob = 0; wob_k = wob_want = 0;
    for (i = 0; i < STAGE_WOBBLES; i++) if (stage_wobble[i].area == a) wob = &stage_wobble[i];
    if (load_next) blank_st |= BLANK_WANT;       /* area_next's: the layers blanked with this frame's list (vblank) */
    else {
        CPSA_Q(CPSA_SC2_BASE, SC2_BLANK_RAM >> 8);
        CPSA_Q(CPSA_SC3_BASE, SC3_BLANK_RAM >> 8);
    }
    load_next = 0;
    bg_hidden = 1;
    if (later_switch(a) && !scene_on)            /* a later area's copies, palette map, layer order (after the scene
                                                    between stages: from scene_draw, its mask kept until then) */
        CPSB_Q(CPSB_LAYER_CTRL, later_layers(0x12ce));
    if (later_area_sprites(pal_src[0])) pal_ver[0]++;
    {
        unsigned short w = later_text_pals(a, pal_src[1]);  /* the bonus stages' messages' palettes */
        if (w) { if (pal_words[1] < w) pal_words[1] = w; pal_ver[1]++; }
    }
    area = stage_area(a);
    if (!area) {                                 /* no converted backgrounds: the layers stay blank */
#ifdef ENDING_PICS
        endpic_switch(a);                        /* but the ending's two pictures */
#endif
        return;
    }
    sc2.cols = area->sc2; sc2.ncols = (short)area->sc2_cols; sc2.rows = (short)area->sc2_rows;
    sc3.cols = area->sc3; sc3.ncols = (short)area->sc3_cols; sc3.rows = (short)area->sc3_rows;
    sc2.ix = later_col_ix(2); sc3.ix = later_col_ix(3);
    sc3.wrap = later_back_wrap();
    for (i = 0; i < 64; i++) sc2.loaded[i] = sc3.loaded[i] = NOT_LOADED;
    sc2.ok_first = sc3.ok_first = NOT_LOADED;
    pal_source_ix(2, area->pal_sc2, later_pal_ix(0));   /* shown at FF2's level (black while the screen is off) */
    win_half[0] = 0; win_half[1] = 1;            /* pal_sc2 holds windows 0 and 1 */
    pal_source_ix(3, area->pal_sc3, later_pal_ix(1));
    layer_state = 0;                             /* pal_sc2 / pal_sc3: state 0 */
    layer_cyc = 0;
    n_cyc_pens = -1;
    layer_cam = 0;
    state_want = -1;
}

/* both layers' tilemap pixel at the screen's top left, from FF2's background
 * scroll copies ($2032-$2038: line copy + 1 is on the first screen line),
 * widened in x */
static void scroll_from_camera(void)
{
    const Level *l = &world.lv;
    if (!area) return;
    sc2.sx = (short)(((unsigned long)l->cam_copy[0] * 3) >> 1);
    sc2.sy = (short)(l->cam_copy[1] + 1 - area->y0);
    sc3.sx = (short)(((unsigned long)later_back_x(l->cam_copy[2]) * 3) >> 1);
    sc3.sy = (short)(l->cam_copy[3] + 1 - area->y1);
}

/* FF2's HUD widened to the arcade aspect: FF2 columns 2k, 2k + 1 of row r
 * become scroll1 columns 8 + 3k .. 10 + 3k of row 4 + r (screen line 16 on):
 * FF2 word A's left part, the pair's middle tile, word B's right part
 * (tools/convert/build_hud.py). Only changed pairs are rewritten. */
/* the HUD tables' entries by word / pair key: open hash tables of indexes
 * (0xFFFF empty), built once */
#define HS_SIZE 1024
#define HP_SIZE 4096
static unsigned short hs_index[HS_SIZE];
/* the pairs' table in GFX RAM after the three sprite lists ($90D800-$90F7FF: the CPS-A fetches no layer there;
 * work RAM is full) */
#define hp_index ((unsigned short *)0x90D800UL)
/* multiplicative hashes (mulu.w; the words are runs of tile codes, which an
 * xor-shift hash leaves in long clusters) */
static unsigned short hs_hash(unsigned short w) { return (unsigned short)((unsigned short)mulu16(w, 0x9E37) >> 6); }
static unsigned short hp_hash(unsigned long key)
{
    unsigned short a = (unsigned short)(key >> 16), b = (unsigned short)key;
    return (unsigned short)((unsigned short)(mulu16(a, 0x9E37) ^ mulu16(b, 0x7F4B)) >> 4);
}
static void hud_index_init(void)
{
    unsigned short i, h;
    memset(hs_index, 0xFF, sizeof hs_index);
    memset(hp_index, 0xFF, HP_SIZE * sizeof hp_index[0]);
    for (i = 0; i < HUD_SINGLES; i++) {
        for (h = hs_hash(hud_singles[i].word); hs_index[h] != 0xFFFF; h = (h + 1) & (HS_SIZE - 1)) ;
        hs_index[h] = i;
    }
    for (i = 0; i < HUD_PAIRS; i++) {
        for (h = hp_hash(hud_pairs[i].key); hp_index[h] != 0xFFFF; h = (h + 1) & (HP_SIZE - 1)) ;
        hp_index[h] = i;
    }
#if HUD_EXTRA_PAIRS
    for (i = 0; i < HUD_EXTRA_PAIRS; i++) {           /* index HUD_PAIRS + i: hud_extra_pairs[i] */
        for (h = hp_hash(hud_extra_pairs[i].key); hp_index[h] != 0xFFFF; h = (h + 1) & (HP_SIZE - 1)) ;
        hp_index[h] = (unsigned short)(HUD_PAIRS + i);
    }
    _Static_assert(HUD_PAIRS + HUD_EXTRA_PAIRS < HP_SIZE, "hp_index: room for both tables");
#endif
}

static const HudSingle *hud_single(unsigned short w)
{
    unsigned short h, i;
    for (h = hs_hash(w); (i = hs_index[h]) != 0xFFFF; h = (h + 1) & (HS_SIZE - 1))
        if (hud_singles[i].word == w) return &hud_singles[i];
    return 0;
}

static __attribute__((noinline)) const HudPair *hud_pair_search(unsigned long key)
{
    unsigned short h, i;
    for (h = hp_hash(key); (i = hp_index[h]) != 0xFFFF; h = (h + 1) & (HP_SIZE - 1)) {
#if HUD_EXTRA_PAIRS
        const HudPair *p = i < HUD_PAIRS ? &hud_pairs[i] : &hud_extra_pairs[i - HUD_PAIRS];
        if (p->key == key) return p;
#else
        if (hud_pairs[i].key == key) return &hud_pairs[i];
#endif
    }
    return 0;
}
/* the search's results kept by key: a two-way cache of HPC_SETS sets (entries 2s, 2s + 1), the newest key first
 * (a miss moves entry 2s to 2s + 1), so two keys of one set that alternate (a blinking cell's pair) both stay */
#define HPC_SETS 128
static struct { unsigned long key[2 * HPC_SETS]; const HudPair *val[2 * HPC_SETS]; } hpc;   /* one block: c2_pairs reaches both from one register */
_Static_assert(__builtin_offsetof(__typeof__(hpc), val) == 1024 && HPC_SETS == 128, "c2_pairs' cache layout");
/* a miss in set e / 2: entry e to e + 1, the key and its search into e; the result as a long (c2_pairs calls it too) */
unsigned long hpc_fill(unsigned long key, long e);   /* global: c2_pairs calls it by name */
unsigned long __attribute__((noinline, used, externally_visible)) hpc_fill(unsigned long key, long e)
{
    hpc.key[e + 1] = hpc.key[e]; hpc.val[e + 1] = hpc.val[e];
    hpc.key[e] = key;
    return (unsigned long)(hpc.val[e] = hud_pair_search(key));
}
static inline const HudPair *hud_pair(unsigned long key)
{
    unsigned short a = (unsigned short)(key >> 16), b = (unsigned short)key;
    short e = (short)(((a ^ b ^ (a >> 7) ^ (b >> 4)) & (HPC_SETS - 1)) << 1);
    if (hpc.key[e] == key) return hpc.val[e];
    if (hpc.key[e + 1] == key) return hpc.val[e + 1];
    return (const HudPair *)hpc_fill(key, e);
}
/* every entry holds key $FFFFFFFF with its own search result, so any key's hit is right (no valid flags) */
static void hpc_init(void)
{
    const HudPair *v = hud_pair_search(0xFFFFFFFFUL);
    short i;
    for (i = 0; i < 2 * HPC_SETS; i++) { hpc.key[i] = 0xFFFFFFFFUL; hpc.val[i] = v; }
}

static void sc1_put(short row, short col, unsigned short code, unsigned short attr)
{
    volatile unsigned short *t = (volatile unsigned short *)(SC1_RAM + (unsigned long)(row + (col << 5)) * 4);
    t[0] = code;
    t[1] = attr;
}

/* the HUD's scroll1 cells (rows 4-7, columns 8-55) as drawn, so the rows can
 * be moved: hud_top HUD rows are cut off at the top (FF2's title card hides
 * the HUD, then slides it down from behind screen line 16) and the rest
 * drawn from row 4 */
static unsigned short hud_cells[HUD_ROWS][48][2];
static short hud_top, hud_top_shown;
static void hud_move(void)
{
    short r, c;
    hud_top_shown = hud_top;
    for (r = 0; r < HUD_ROWS; r++) {
        short from = (short)(r + hud_top);
        for (c = 0; c < 48; c++) {
            if (from < HUD_ROWS) sc1_put((short)(4 + r), (short)(8 + c), hud_cells[from][c][0], hud_cells[from][c][1]);
            else sc1_put((short)(4 + r), (short)(8 + c), 0x4bff, 0);
        }
    }
}

/* ---- the HUD: FF2's (game/engine/hud.c) in the shell's layout ----
 * hud_want holds every HUD cell (HUD rows 0-3, screen columns 0-47) as a
 * scroll1 long (code << 16 | attribute); the vblank writes those that
 * differ from what is drawn (hud_cells), HUD_DRAW_MAX a vblank.
 * shell_hud_layout picks the layout and each player's panel:
 * - two panels (HUD_LAYOUT_2P): FF2's map widened by pairs (hud_show: FF2
 *   columns 2k, 2k + 1 become screen columns 3k .. 3k + 2, from the left
 *   part of word A, the pair's middle tile and the right part of word B;
 *   tools/convert/build_hud.py), then each panel's native cells over them:
 *   its player's name and portrait in its character's tiles (hud3_char_code,
 *   so any character shows its own), or the shell's message
 *   (hud_message_cells, centred in the panel), and an object panel's name
 *   (hud_name_cells). A panel shows player k at FF2's panel `slot`
 *   (hud_*_at), whatever k is;
 * - three panels (HUD_LAYOUT_3P): one cell per FF2 word of hud3 (hud3_cell),
 *   messages written into it (hud3_message). */
#define HUD_DRAW_MAX 64
#define HUD_CELLS (HUD_ROWS * 48)
#define HUD_BLANK 0x4BFF0000UL
#define SHOW_PARTS 0xFF                 /* a panel showing its player's parts (else a HUD_MSG_*) */
static unsigned long hud_want[HUD_ROWS][48];
static volatile uint8_t hud_dirty;              /* HUD rows (bits 0-3) whose hud_want cells may differ from the drawn */
/* per row, the columns of hud_want written (want_lo..want_hi, the frame loop's) and those not
 * drawn since (draw_lo..draw_hi, handed over by hud_span_post with the interrupts off; the
 * vblank's draw_hud compares only those); empty: lo 48, hi 0 */
static uint8_t want_lh[2 * HUD_ROWS] __attribute__((aligned(2))) = { 48, 48, 48, 48, 0, 0, 0, 0 };   /* one array: c3_words reaches both from one register */
#define want_lo want_lh
#define want_hi (want_lh + HUD_ROWS)
static volatile uint8_t draw_lo[HUD_ROWS] = { 48, 48, 48, 48 }, draw_hi[HUD_ROWS];
#define WANT_SPAN(R, C) do { if ((C) < want_lo[R]) want_lo[R] = (uint8_t)(C); if ((C) > want_hi[R]) want_hi[R] = (uint8_t)(C); } while (0)
/* hand the rows' spans to the vblank; `whole`: rows written without spans (every column) */
static inline __attribute__((always_inline)) void hud_span_post(uint8_t whole)   /* inlined into both callers */
{
#ifdef __mc68000__
    uint8_t *w = want_lh, t;
    volatile uint8_t *lo = draw_lo, *hi = draw_hi;
    short n = HUD_ROWS - 1;
    /* per row: a whole row's span is every column (draw_hi is 47 at most); then want_lh emptied (lo 48, hi 0) */
    __asm__ volatile("move.w #0x2700,%%sr\n"
                     "1:\tlsr.b #1,%[wh]\n\tjcc 2f\n\tclr.b (%[lo])\n\tmove.b #47,(%[hi])\n\tjra 4f\n"
                     "2:\tmove.b (%[w]),%[t]\n\tcmp.b (%[lo]),%[t]\n\tjcc 3f\n\tmove.b %[t],(%[lo])\n"
                     "3:\tmove.b 4(%[w]),%[t]\n\tcmp.b (%[hi]),%[t]\n\tjls 4f\n\tmove.b %[t],(%[hi])\n"
                     "4:\taddq.l #1,%[w]\n\taddq.l #1,%[lo]\n\taddq.l #1,%[hi]\n\tdbra %[n],1b\n"
                     "\tmove.l #0x30303030,-4(%[w])\n\tclr.l (%[w])\n"
                     "\tmove.w #0x2000,%%sr"
                     : [w] "+a"(w), [lo] "+a"(lo), [hi] "+a"(hi), [n] "+d"(n), [wh] "+d"(whole), [t] "=&d"(t) : : "memory", "cc");
    _Static_assert(HUD_ROWS == 4, "hud_span_post: want_lh's halves as longs");
#else
    short r;
    for (r = 0; r < HUD_ROWS; r++) if (whole & (1 << r)) { want_lo[r] = 0; want_hi[r] = 47; }
    for (r = 0; r < HUD_ROWS; r++) {
        if (want_lo[r] < draw_lo[r]) draw_lo[r] = want_lo[r];
        if (want_hi[r] > draw_hi[r]) draw_hi[r] = want_hi[r];
        want_lo[r] = 48; want_hi[r] = 0;
    }
#endif
}
static unsigned long pair_out[HUD_ROWS][48];    /* 2P: the pairs' cells */
static unsigned long pair_key[HUD_ROWS][16];    /* 2P: the pairs pair_out holds */
static HudMap3 hud3;
static uint16_t hud3_seen[HUD_ROWS][HUD3_COLS] __attribute__((aligned(2))); /* 3P: the words hud_want holds */
static uint8_t hud3_chr_seen[3];
static uint8_t hud_layout;                      /* 0: no HUD (attract, select screen), 2, 3 */
static int8_t hud_slot[3];                      /* each player's panel (-1 none) */
static uint8_t panel_show[3], panel_digit[3], panel_chr[3];
static short portrait_show[3] = { -1, -1, -1 }; /* each player's object portrait: sprite id (32 the icon), -1 none */
static short name_idx[3] = { -1, -1, -1 };      /* 2P: hud_name_rec index of the object panel's name (HUD_NAMES + i:
                                                    hud_extra_name_rec's i), -1 none */
static unsigned long part_last[3][2];          /* health_max << 16 | health, score_lo << 16 | score */
static uint8_t lives_last[3];
static uint8_t part_valid[3], clock_valid, clock_last;

static unsigned long cell_long(uint16_t code, uint16_t attr) { return ((unsigned long)code << 16) | attr; }
/* hud3_word_cell as a long, through a small cache (it depends on its arguments only) */
#define WC_SIZE 512
static unsigned long wc_key[WC_SIZE], wc_val[WC_SIZE];
/* 3P: each screen column's panel (-1: the clock, the gaps) and column in it, as hud3_cell takes them */
static int8_t col_panel[HUD3_COLS], col_rel[HUD3_COLS];
/* 3P: per cell class (its panel + 1, times 2, plus 1 for the panel's own name and portrait cells, whose tiles take
 * its player's character) the word cache's key low word and hash term and word_cell_miss's panel and character
 * (c3_salts, from panel_chr), then per cell (row * 48 + column) its row << 14 | column << 8 | class * 8 (wc_init) */
typedef struct { unsigned short klo, hs; short p, chr; } C3Salt;
static struct { C3Salt s[8]; unsigned short info[HUD_ROWS * HUD3_COLS]; } c3t;
_Static_assert(sizeof(C3Salt) == 8 && __builtin_offsetof(__typeof__(c3t), info) == 64, "c3_words' table layout");
static inline unsigned long word_cell(uint16_t w, int k, int chr);
static unsigned long word_cell_miss(uint16_t w, int k, int chr, short h, unsigned long key);
/* c3_words' addresses: hud3's words (as longs), hud3_seen, wc_key, wc_val, hud_want, c3t, want_lh, word_cell_miss */
struct { const void *cur; void *seen; unsigned long *wkey, *wval, *want; const void *tab; uint8_t *lh;
         unsigned long (*miss)(uint16_t, int, int, short, unsigned long); const short *rng; } c3_ctx __attribute__((used, externally_visible));   /* (read by c3_words' asm alone) */
/* the 3P HUD's words written since the last compose, by column group (bit 0 columns 0-19: panel 0 and the
 * clock; bit 1 20-33: panel 1; bit 2 34-47: panel 2), set where main.c writes hud3; c3_words scans only
 * those groups' longs (c3_rng: per mask, the runs of longs as byte offset and count - 1, -1 ending) */
static uint8_t hud3_dirty = 7;
#define H3D(K) (hud3_dirty |= (uint8_t)(1 << (K)))
static short c3_rng[8][2 * 3 * HUD_ROWS + 1];
static void c3_rng_init(void)
{
    static const uint8_t g0[3] = { 0, 10, 17 }, gn[3] = { 10, 7, 7 };   /* each group's first long in a row, its longs */
    short m, r, g;
    _Static_assert(HUD3_COLS == 48, "c3_rng: 24 longs a row");
    for (m = 0; m < 8; m++) {
        short *q = c3_rng[m], *last = 0;
        for (r = 0; r < HUD_ROWS; r++)
            for (g = 0; g < 3; g++) {
                short off = (short)((r * 24 + g0[g]) * 4);
                if (!(m & (1 << g))) continue;
                if (last && last[0] + (last[1] + 1) * 4 == off) last[1] = (short)(last[1] + gn[g]);
                else { last = q; q[0] = off; q[1] = (short)(gn[g] - 1); q += 2; }
            }
        *q = -1;
    }
}
static void c3_salts(void)
{
    short s;
    for (s = 0; s < 8; s++) {
        short p = (short)((s >> 1) - 1), chr = (short)((s & 1) && p >= 0 ? panel_chr[p] : -1);
        c3t.s[s].klo = (unsigned short)(((p + 1) << 8) | (uint8_t)(chr + 1));
        c3t.s[s].hs = (unsigned short)((chr << 3) ^ (p << 7));
        c3t.s[s].p = p; c3t.s[s].chr = chr;
    }
}
#ifdef HUDFACE_SC1_FIRST
/* the cell of word w in row r (1, 2) of panel k's portrait columns: portrait tiles $18-$1B (its id) or the
 * knock-out icon's $0C-$0F as hudface3's cells, else as hud3_cell */
static unsigned long face3_cell(uint16_t w, short k)
{
    uint16_t t = (uint16_t)(w & 0x3FF);
    short id = (short)(t >= 0x18 && t <= 0x1B ? panels[k].portrait : t >= 0x0C && t <= 0x0F ? HUDFACE_ICON : -1);
    if (id < 0 || id > HUDFACE_ICON) return word_cell(w, k, -1);
    return cell_long(hudface3[id][t & 3], id == HUDFACE_ICON ? HUDFACE_ICON_PAL : HUDFACE_PAL);
}
#endif
static void wc_init(void)
{
    short i, r;
    for (i = 0; i < WC_SIZE; i++) wc_key[i] = 0xFFFFFFFFUL;      /* (k + 1 and chr + 1 are below $FF) */
    for (i = 0; i < HUD3_COLS; i++) {
        int k = hud3_panel_of(i);
        col_panel[i] = (int8_t)k;
        col_rel[i] = (int8_t)(k >= 0 ? i - hud3_panel_col[k] : 99);
        for (r = 0; r < HUD_ROWS; r++) {
            int own = k >= 0 && ((r == 0 && col_rel[i] < 4) || ((r == 1 || r == 2) && col_rel[i] < 2));
            c3t.info[r * HUD3_COLS + i] = (unsigned short)((r << 14) | (i << 8) | (((k + 1) * 2 + own) << 3));
        }
    }
    c3_salts();
    c3_ctx.cur = &hud3.w[0][0]; c3_ctx.seen = &hud3_seen[0][0]; c3_ctx.wkey = wc_key; c3_ctx.wval = wc_val;
    c3_ctx.want = &hud_want[0][0]; c3_ctx.tab = &c3t; c3_ctx.lh = want_lh; c3_ctx.miss = word_cell_miss;
}
static __attribute__((noinline, used)) unsigned long word_cell_miss(uint16_t w, int k, int chr, short h, unsigned long key)
{
    uint16_t code, attr;
    hud3_word_cell(w, k, chr, &code, &attr);
    wc_key[h] = key;
    return wc_val[h] = cell_long(code, attr);
}
static inline unsigned long word_cell(uint16_t w, int k, int chr)
{
    unsigned long key = ((unsigned long)w << 16) | (unsigned short)(((k + 1) << 8) | (uint8_t)(chr + 1));
    short h = (short)((w ^ (w >> 6) ^ (chr << 3) ^ (k << 7)) & (WC_SIZE - 1));
    if (wc_key[h] == key) return wc_val[h];
    return word_cell_miss(w, k, chr, h, key);
}

/* 3P: hud_compose3's changed words in 68000: hud3's words against hud3_seen two at a time (cmpm.l, dbne), each long
 * that differs copied to hud3_seen and each of its words that differs (or is hud3_seen's mark 0xFFFF) through the
 * cache (word_cell: the cell's class from c3t.info, its key low word and hash term from c3t.s; a miss calls
 * word_cell_miss with the same arguments) into hud_want, the row's bit and the column's span (WANT_SPAN) when the
 * cell changed. Returns the rows changed. Registers: a0 / a1 the scan, a2 wc_key, a3 wc_val, a4 hud_want, a5 c3t,
 * a6 want_lh; d1 / d2 the long now / before, d5 the rows, d6 the word's byte offset (2 x cell), d7 the longs left - 1. */
#ifdef __mc68000__
uint8_t c3_words(void);
/* C3W(L): the word d0 at cell d6 / 2 (labels L0-L2) */
#define C3W(L)                                                                                             \
    "\tmove.w 64(%a5,%d6.w),%d3\n\tmoveq #0,%d4\n\tmove.b %d3,%d4\n\tmove.l 0(%a5,%d4.w),%d4\n"            \
    "\tmove.w %d0,%d3\n\tlsr.w #6,%d3\n\teor.w %d0,%d3\n\teor.w %d4,%d3\n\tand.w #511,%d3\n"              \
    "\tadd.w %d3,%d3\n\tadd.w %d3,%d3\n"            /* the hash x 4 */                                      \
    "\tmove.w %d0,%d4\n\tswap %d4\n"                /* the key: word << 16 | klo */                         \
    "\tcmp.l 0(%a2,%d3.w),%d4\n\tjeq " L "0\n"                                                              \
    "\tmovem.l %d1/%a0-%a1,-(%sp)\n\tmove.l %d4,-(%sp)\n\tlsr.w #2,%d3\n\text.l %d3\n\tmove.l %d3,-(%sp)\n"           \
    "\tmoveq #0,%d4\n\tmove.b 65(%a5,%d6.w),%d4\n"                                                          \
    "\tmove.w 6(%a5,%d4.w),%d3\n\text.l %d3\n\tmove.l %d3,-(%sp)\n"                                       \
    "\tmove.w 4(%a5,%d4.w),%d3\n\text.l %d3\n\tmove.l %d3,-(%sp)\n"                                       \
    "\tmoveq #0,%d3\n\tmove.w %d0,%d3\n\tmove.l %d3,-(%sp)\n"                                              \
    "\tmove.l c3_ctx+28,%a0\n\tjsr (%a0)\n\tlea 20(%sp),%sp\n\tmove.l %d0,%d4\n"                         \
    "\tmovem.l (%sp)+,%d1/%a0-%a1\n\tjra " L "1\n"                                                         \
    L "0:\tmove.l 0(%a3,%d3.w),%d4\n"                                                                       \
    L "1:\tmove.w %d6,%d3\n\tadd.w %d3,%d3\n"                                                               \
    "\tcmp.l 0(%a4,%d3.w),%d4\n\tjeq " L "2\n"                                                              \
    "\tmove.l %d4,0(%a4,%d3.w)\n"                                                                           \
    "\tmove.b 64(%a5,%d6.w),%d3\n\tmoveq #63,%d4\n\tand.b %d3,%d4\n"   /* the column */                    \
    "\tlsr.b #6,%d3\n\tand.w #3,%d3\n\tbset %d3,%d5\n"                  /* the row */                       \
    "\tcmp.b 0(%a6,%d3.w),%d4\n\tjcc 1f\n\tmove.b %d4,0(%a6,%d3.w)\n"                                       \
    "1:\tcmp.b 4(%a6,%d3.w),%d4\n\tjls " L "2\n\tmove.b %d4,4(%a6,%d3.w)\n"                                 \
    L "2:\n"
__asm__(
"\t.text\n\t.even\n\t.globl c3_words\n"
"c3_words:\n"
"\tmovem.l %d2-%d7/%a2-%a6,-(%sp)\n"
"\tmovem.l c3_ctx,%a0-%a6\n"              /* cur, seen, wc_key, wc_val, hud_want, c3t, want_lh */
"\tmoveq #0,%d5\n"
".Lc3_next:\n"                            /* the next run of longs (c3_rng): a0 / a1 to its first, d7 its count - 1 */
"\tmove.l c3_ctx+32,%a0\n"
"\tmove.w (%a0)+,%d0\n"
"\tjmi .Lc3_end\n"
"\tmove.w (%a0)+,%d7\n"
"\tmove.l %a0,c3_ctx+32\n"
"\tmove.l c3_ctx,%a0\n"
"\tadd.w %d0,%a0\n"
"\tmove.l c3_ctx+4,%a1\n"
"\tadd.w %d0,%a1\n"
".Lc3_scan:\n"
"\tcmpm.l (%a0)+,(%a1)+\n"
"\tdbne %d7,.Lc3_scan\n"
"\tjeq .Lc3_next\n"
"\tmove.l -4(%a0),%d1\n"
"\tmove.l -4(%a1),%d2\n"
"\tmove.l %d1,-4(%a1)\n"
"\tmove.l %a0,%d6\n"
"\tsub.l c3_ctx,%d6\n"
"\tsubq.w #4,%d6\n"                       /* the long's first word: byte offset 2 x cell */
"\tswap %d1\n"
"\tswap %d2\n"
"\tcmp.w %d1,%d2\n"
"\tjne 2f\n"
"\tcmp.w #-1,%d1\n"
"\tjne 3f\n"
"2:\tmove.w %d1,%d0\n"
C3W(".Lc3_a")
"3:\tswap %d1\n"
"\tswap %d2\n"
"\taddq.w #2,%d6\n"
"\tcmp.w %d1,%d2\n"
"\tjne 2f\n"
"\tcmp.w #-1,%d1\n"
"\tjne 3f\n"
"2:\tmove.w %d1,%d0\n"
C3W(".Lc3_b")
"3:\tsubq.w #1,%d7\n"
"\tjpl .Lc3_scan\n"
"\tjra .Lc3_next\n"
".Lc3_end:\n"
"\tmove.l %d5,%d0\n"
"\tmovem.l (%sp)+,%d2-%d7/%a2-%a6\n"
"\trts\n");
#undef C3W
_Static_assert(HUD_ROWS * HUD3_COLS == 192 && WC_SIZE == 512 && HUD_ROWS == 4, "c3_words' sizes");
#endif

/* 2P: pair k of row r (word 2k << 16 | word 2k + 1) into pair_out */
static inline void pair_cells(short r, short k, unsigned long key)
{
    unsigned short a = (unsigned short)(key >> 16), b = (unsigned short)key;
    const HudPair *p = hud_pair(key);                 /* every pair holds its words' outer codes too */
    const HudSingle *sa, *sb;
    unsigned long *o = &pair_out[r][3 * k];
    if (p) {
        o[0] = cell_long(p->left, (unsigned short)((a >> 10) & 7));
        o[1] = cell_long(p->mid, p->pal);
        o[2] = cell_long(p->right, (unsigned short)((b >> 10) & 7));
        return;
    }
    STATS->hud_misses++;
    sa = hud_single(a); sb = hud_single(b);
    o[0] = cell_long(sa ? sa->left : 0x4bff, (unsigned short)((a >> 10) & 7));
    o[1] = HUD_BLANK;
    o[2] = cell_long(sb ? sb->right : 0x4bff, (unsigned short)((b >> 10) & 7));
}

/* the index of the first of a[0..n-1], b[0..n-1] (n > 0) that differ, or n
 * (cmpm.l with dbne on the 68000) */
static short first_diff(const ulong_alias *a, const unsigned long *b, short n)
{
#ifdef __mc68000__
    short k = (short)(n - 1);
    __asm__ volatile("1:\tcmpm.l (%0)+,(%1)+\n\tdbne %2,1b" : "+a"(a), "+a"(b), "+d"(k) : : "cc", "memory");
    return (short)(n - 1 - k);
#else
    short i;
    for (i = 0; i < n && a[i] == b[i]; i++) ;
    return i;
#endif
}

/* 2P: the panels' own cells (over the pairs' cells), in the order written:
 * cell index (row * 48 + column) and value */
#define OV_MAX 84                       /* a panel's message: 4 rows x 21, each cell once */
static short ov_idx[2][OV_MAX], ov_n[2];         /* per panel (slot 0, 1) */
static unsigned long ov_val[2][OV_MAX];
static uint8_t ov_mask[HUD_CELLS];               /* bit s: panel s writes the cell */
static unsigned long ov_sig[2][2];              /* what each panel's cells were made from (hud_compose2) */
static uint8_t ov_valid[2];
static uint8_t ov_kind[2];                       /* the cell list's layout: 0 none, 1 a message, 2 parts, 3 parts and a name */
/* ov_cmp: panel_native2 writes the same cell list as before (ov_kind unchanged), so each value
 * is compared with the one held and a changed one goes to hud_want at once (ov_rows); a cell
 * listed twice (a parts panel's name and portrait columns) is first a blank, which never
 * changes, so the later value still wins */
static uint8_t ov_cmp, ov_rows;
static short ov_pn[2];                           /* a parts panel's cells before the object panel's name (kinds 2, 3) */
#define OV_NAME_MAX 18                   /* an object panel's name: 15 cells (panel 0), 18 (panel 1) */
static short ov_old[2][OV_NAME_MAX];             /* ov_name2: a name's cells dropped, wanted from the pairs after them */
/* per panel the last message's cell list (its key: message << 16 | digit << 8 | character, ~0 none): a
 * message's cells depend on those alone, and its indexes on the panel alone (OV_MAX, row by row) */
static unsigned long msg_key[2] = { 0xFFFFFFFFUL, 0xFFFFFFFFUL };
static short msg_idx[2][OV_MAX];
static unsigned long msg_val[2][OV_MAX];
/* the words msg_val's message cells were made from ($FFFF: a SELECT form's own cell, or none yet), and the
 * character and SELECT form they were made with: a new message's cell made only where its word differs, or in
 * its player's own cells the character (a cell's value depends on its word, its position and, in those, the
 * character; a SELECT form's own cells on the character alone) */
#define MSG_NO_WORD 0xFFFF                       /* (hud_message_cells writes no such word) */
static uint16_t msg_m[2][HUD_ROWS][HUD3_PANEL_COLS];
static int8_t msg_chr[2];
static uint8_t msg_sel[2];
/* the message lists' indexes (row by row: 4 blanks, the 13 message cells from column b = c0 + 4, the blanks to
 * column c0 + 20) and blank values: the same for every message of a panel */
static void msg_init(void)
{
    short s, r, c;
    for (s = 0; s < 2; s++) {
        short c0 = (short)(s ? 27 : 0), j = 0;
        for (r = 0; r < HUD_ROWS; r++)
            for (c = 0; c < 21; c++, j++) { msg_idx[s][j] = (short)(r * 48 + c0 + c); msg_val[s][j] = HUD_BLANK; }
        for (r = 0; r < HUD_ROWS; r++) for (c = 0; c < HUD3_PANEL_COLS; c++) msg_m[s][r][c] = MSG_NO_WORD;
    }
}
#define WANT(I, V, ROWS) do {                                                      \
        unsigned long *w_ = &hud_want[0][0] + (I), v_ = (V);                       \
        if (*w_ != v_) { *w_ = v_; ROWS |= (uint8_t)(1 << ((I) >= 144 ? 3 : (I) >= 96 ? 2 : (I) >= 48 ? 1 : 0)); } \
    } while (0)
/* a cell list's writer from an entry on (locals, so no global is read again per cell): cmp 0 each cell's
 * index and value; cmp 1 the value compared with the one held, a changed one wanted at once (rows) */
typedef struct { short *i; unsigned long *v; uint8_t cmp, rows; } OvCur;
#define OVP(P, R, C, V) do {                                                       \
        unsigned long ov_ = (V);                                                   \
        if (!(P).cmp) { *(P).i = (short)((R) * 48 + (C)); *(P).v = ov_; }          \
        else if (*(P).v != ov_) { *(P).v = ov_; WANT(*(P).i, ov_, (P).rows); }     \
        (P).i++; (P).v++;                                                          \
    } while (0)
#define OV(R, C, V) OVP(oc, R, C, V)

/* 2P: the object panel's name in panel `s` showing player k: its cells from the table (scroll1 row 7) */
static inline __attribute__((always_inline)) void panel_name2(short s, short k, OvCur *p)
{
    short c;
    if (name_idx[k] >= 0) {
#if HUD_EXTRA_NAMES
        const ulong_alias *q = (const ulong_alias *)(name_idx[k] < HUD_NAMES
            ? &hud_name_cells[(unsigned long)name_idx[k] * 66 + (s ? 30 : 0)]
            : &hud_extra_name_cells[(unsigned long)(name_idx[k] - HUD_NAMES) * 66 + (s ? 30 : 0)]);
#else
        const ulong_alias *q = (const ulong_alias *)&hud_name_cells[(unsigned long)name_idx[k] * 66 + (s ? 30 : 0)];
#endif
        short n = (short)(s ? 18 : 15), c0 = (short)(s ? 30 : 6);
        for (c = 0; c < n; c++) OVP(*p, 3, c0 + c, q[c]);
    }
}

/* 2P: the native cells of panel `s` (0, 1) showing player k, as the list's entries from 0 (ov_cmp: compared,
 * changed rows into ov_rows) */
static void panel_native2(short s, short k)
{
    short r, c, chr = panel_chr[k];
    OvCur oc;
    oc.i = ov_idx[s]; oc.v = ov_val[s]; oc.cmp = ov_cmp; oc.rows = 0;
    if (panel_show[k] != SHOW_PARTS) {                /* the shell's message, centred in the panel's 21 columns */
        unsigned long key = ((unsigned long)panel_show[k] << 16) | ((unsigned short)panel_digit[k] << 8) | (uint8_t)chr;
        ov_n[s] = OV_MAX;
        if (key == msg_key[s]) {                      /* the last message's cells (as held already when compared) */
            if (!oc.cmp) {
                copy_block((volatile unsigned long *)ov_val[s], (const ulong_alias *)msg_val[s], OV_MAX);
                copy_block((volatile unsigned long *)ov_idx[s], (const ulong_alias *)msg_idx[s], OV_MAX / 2);
            }
            return;
        }
        {
            uint16_t m[HUD_ROWS][HUD3_PANEL_COLS];
            unsigned long *mv = msg_val[s];
            int8_t ch = (int8_t)chr;
            uint8_t sel = 0, chg = (uint8_t)(ch != msg_chr[s]), sel_same;
#ifdef HUDOWN2_COL4
            sel = (uint8_t)(panel_show[k] == HUD_MSG_SELECT && chr >= 0 && chr < 3);
#endif
            sel_same = (uint8_t)(msg_sel[s] && !chg);       /* a SELECT form's own cells as made */
            hud_message_cells(m, panel_show[k], panel_digit[k]);
            for (r = 0; r < HUD_ROWS; r++) {
                uint16_t *pm = msg_m[s][r];
                for (c = 0; c < HUD3_PANEL_COLS; c++) {
                    short j = (short)(r * 21 + 4 + c);
                    int own = (r == 0 && c < 4) || ((r == 1 || r == 2) && c < 2);   /* the SELECT cursor's name and portrait */
                    unsigned long v;
#ifdef HUDOWN2_COL4
                    if (sel && (r == 0 ? c < 6 : r < 3 && c < 3)) {
                        /* widened as the panel's own, from screen column b (a cell-aligned start, as panel 1's):
                         * the name's six cells, the portrait's three a row (the character's alone) */
                        if (sel_same) continue;
                        pm[c] = MSG_NO_WORD;
                        v = r ? cell_long(hudown2_face[1][chr][r - 1][c], HUDOWN2_FACE_PAL)
                              : cell_long(hudown2_name[1][chr][c], HUDOWN2_NAME_PAL);
                    } else
#endif
                    {
                        if (pm[c] == m[r][c] && !(own && chg)) continue;
                        pm[c] = m[r][c];
                        v = word_cell(m[r][c], -1, own ? chr : -1);
                    }
                    if (mv[j] == v) continue;
                    mv[j] = v;
                    if (oc.cmp) { ov_val[s][j] = v; WANT(msg_idx[s][j], v, oc.rows); }
                }
            }
            msg_chr[s] = ch; msg_sel[s] = sel;
        }
        msg_key[s] = key;
        if (!oc.cmp) {                                /* a new list: every cell (the indexes as every message's) */
            copy_block((volatile unsigned long *)ov_val[s], (const ulong_alias *)msg_val[s], OV_MAX);
            copy_block((volatile unsigned long *)ov_idx[s], (const ulong_alias *)msg_idx[s], OV_MAX / 2);
        }
        ov_rows |= oc.rows;
        return;
    }
#ifdef HUDOWN2_COL4
    /* the player's name (FF2 row 0, its character's name tiles) and portrait (rows 1-2) widened as
     * the HUD is (hudown2_name: panel 0 screen columns 1-7, panel 1 27-32; hudown2_face: panel 0
     * columns 1-3, panel 1 27-29; panel 0's column 4, the portrait's end and the bar's start,
     * hud_compose2) */
    if (chr >= 0 && chr < 3) {
        short c0 = (short)(s ? 27 : 1), n = (short)(s ? 6 : 7);
        for (c = 0; c < n; c++) OV(0, c0 + c, cell_long(hudown2_name[s][chr][c], HUDOWN2_NAME_PAL));
        for (r = 1; r <= 2; r++) {
            for (c = 0; c < 3; c++) OV(r, c0 + c, cell_long(hudown2_face[s][chr][r - 1][c], HUDOWN2_FACE_PAL));
            if (!s) OV(r, 4, HUD_BLANK);              /* the bar's first cell: hud_compose2 writes it each time */
        }
    } else
#endif
    /* the player's name (FF2 words $2804-$2807, row 0) and portrait ($6C11 $6C10 /
     * $6C13 $6C12, rows 1-2) in its character's tiles, unwidened, where the
     * widened ones were (panel 0: screen columns 1-7, 1-4; panel 1: 27-32, 27-29) */
    if (!s) {
        for (c = 1; c <= 7; c++) OV(0, c, HUD_BLANK);
        for (c = 0; c < 4; c++) OV(0, 2 + c, word_cell((uint16_t)(0x2804 + c), -1, chr));
        for (r = 1; r <= 2; r++) {
            OV(r, 1, HUD_BLANK);
            OV(r, 2, word_cell(r == 1 ? 0x6C11 : 0x6C13, -1, chr));
            OV(r, 3, word_cell(r == 1 ? 0x6C10 : 0x6C12, -1, chr));
            OV(r, 4, HUD_BLANK);                      /* the bar's first cell: hud_compose2 writes it each time */
        }
    } else {
        for (c = 27; c <= 32; c++) OV(0, c, HUD_BLANK);
        for (c = 0; c < 4; c++) OV(0, 28 + c, word_cell((uint16_t)(0x2804 + c), -1, chr));
        for (r = 1; r <= 2; r++) {
            OV(r, 27, HUD_BLANK);
            OV(r, 28, word_cell(r == 1 ? 0x6C11 : 0x6C13, -1, chr));
            OV(r, 29, word_cell(r == 1 ? 0x6C10 : 0x6C12, -1, chr));
        }
    }
    ov_pn[s] = (short)(oc.i - ov_idx[s]);
    panel_name2(s, k, &oc);                           /* the object panel's name, last (ov_name2) */
    ov_n[s] = (short)(oc.i - ov_idx[s]);
    ov_rows |= oc.rows;
}

/* 2P: panel g's parts as they were (kinds 2, 3 both ways), its object panel's name alone: the name's
 * cells compared (3 -> 3), recorded, masked and wanted (2 -> 3) or unmasked into ov_old (3 -> 2, wanted
 * from the pairs after them); changed rows in ov_rows; the cells dropped */
static __attribute__((noinline)) short ov_name2(short g, short kk, uint8_t kind)
{
    short i, n, was = ov_n[g];
    uint8_t bit = (uint8_t)(1 << g);
    OvCur oc;
    oc.i = &ov_idx[g][ov_pn[g]]; oc.v = &ov_val[g][ov_pn[g]];
    oc.cmp = (uint8_t)(ov_kind[g] == 3 && kind == 3); oc.rows = 0;
    ov_kind[g] = kind;
    panel_name2(g, kk, &oc);
    ov_rows = oc.rows;
    n = ov_n[g] = (short)(oc.i - ov_idx[g]);
    for (i = was; i < n; i++) { short c = ov_idx[g][i]; ov_mask[c] |= bit; WANT(c, ov_val[g][i], ov_rows); }
    for (i = n; i < was; i++) { short c = ov_idx[g][i]; ov_mask[c] &= (uint8_t)~bit; ov_old[g][i - n] = c; }
    return (short)(was > n ? was - n : 0);
}
/* hud_compose2's loops over a panel's cell list (n > 0 entries), in 68000 (dbra, indexed by the cell):
 * ov_unmask: each cell's bit `bit` cleared in ov_mask, the indexes kept in `save`; ov_remask: set;
 * ov_want: each value into hud_want; ov_restore: each cell no panel writes from pair_out into hud_want.
 * The wanting ones return the rows changed (cell_rowbit). */
#define CR16(B) B, B, B, B, B, B, B, B, B, B, B, B, B, B, B, B
static const uint8_t cell_rowbit[HUD_CELLS] = { CR16(1), CR16(1), CR16(1), CR16(2), CR16(2), CR16(2),
                                                CR16(4), CR16(4), CR16(4), CR16(8), CR16(8), CR16(8) };
_Static_assert(HUD_CELLS == 192, "cell_rowbit: four rows of 48");
static void ov_unmask(const short *idx, short *save, short n, uint8_t bit)
{
#ifdef __mc68000__
    short t;
    uint8_t nb = (uint8_t)~bit;
    uint8_t *m = ov_mask;
    n--;
    __asm__ volatile("1:\tmove.w (%[i])+,%[t]\n\tmove.w %[t],(%[s])+\n\tand.b %[nb],0(%[m],%[t].w)\n\tdbra %[n],1b"
                     : [i] "+a"(idx), [s] "+a"(save), [n] "+d"(n), [t] "=&d"(t) : [m] "a"(m), [nb] "d"(nb) : "memory", "cc");
#else
    short i;
    for (i = 0; i < n; i++) { save[i] = idx[i]; ov_mask[idx[i]] &= (uint8_t)~bit; }
#endif
}
static void ov_remask(const short *idx, short n, uint8_t bit)
{
#ifdef __mc68000__
    short t;
    uint8_t *m = ov_mask;
    n--;
    __asm__ volatile("1:\tmove.w (%[i])+,%[t]\n\tor.b %[b],0(%[m],%[t].w)\n\tdbra %[n],1b"
                     : [i] "+a"(idx), [n] "+d"(n), [t] "=&d"(t) : [m] "a"(m), [b] "d"(bit) : "memory", "cc");
#else
    short i;
    for (i = 0; i < n; i++) ov_mask[idx[i]] |= bit;
#endif
}
static uint8_t ov_want(const short *idx, const unsigned long *val, short n)
{
    uint8_t rows = 0;
#ifdef __mc68000__
    short t, o;
    unsigned long x;
    unsigned long *w = &hud_want[0][0];
    const uint8_t *rb = cell_rowbit;
    n--;
    __asm__ volatile("1:\tmove.w (%[i])+,%[t]\n\tmove.w %[t],%[o]\n\tadd.w %[o],%[o]\n\tadd.w %[o],%[o]\n"
                     "\tmove.l (%[v])+,%[x]\n\tcmp.l 0(%[w],%[o].w),%[x]\n\tjeq 2f\n"
                     "\tmove.l %[x],0(%[w],%[o].w)\n\tor.b 0(%[rb],%[t].w),%[r]\n"
                     "2:\tdbra %[n],1b"
                     : [i] "+a"(idx), [v] "+a"(val), [n] "+d"(n), [r] "+d"(rows), [t] "=&d"(t), [o] "=&d"(o), [x] "=&d"(x)
                     : [w] "a"(w), [rb] "a"(rb) : "memory", "cc");
#else
    short i;
    for (i = 0; i < n; i++) WANT(idx[i], val[i], rows);
#endif
    return rows;
}
static uint8_t ov_restore(const short *idx, short n)
{
    uint8_t rows = 0;
#ifdef __mc68000__
    short t, o;
    unsigned long x;
    unsigned long *w = &hud_want[0][0];
    const unsigned long *p = &pair_out[0][0];
    const uint8_t *rb = cell_rowbit, *m = ov_mask;
    n--;
    __asm__ volatile("1:\tmove.w (%[i])+,%[t]\n\ttst.b 0(%[m],%[t].w)\n\tjne 2f\n"
                     "\tmove.w %[t],%[o]\n\tadd.w %[o],%[o]\n\tadd.w %[o],%[o]\n"
                     "\tmove.l 0(%[p],%[o].w),%[x]\n\tcmp.l 0(%[w],%[o].w),%[x]\n\tjeq 2f\n"
                     "\tmove.l %[x],0(%[w],%[o].w)\n\tor.b 0(%[rb],%[t].w),%[r]\n"
                     "2:\tdbra %[n],1b"
                     : [i] "+a"(idx), [n] "+d"(n), [r] "+d"(rows), [t] "=&d"(t), [o] "=&d"(o), [x] "=&d"(x)
                     : [w] "a"(w), [p] "a"(p), [m] "a"(m), [rb] "a"(rb) : "memory", "cc");
#else
    short i;
    for (i = 0; i < n; i++) { short c = idx[i]; if (!ov_mask[c]) WANT(c, (&pair_out[0][0])[c], rows); }
#endif
    return rows;
}
/* the cells ov_name2 dropped (trim: the panels, n: how many), from the pairs where no panel writes them */
static __attribute__((noinline)) void ov_trim(uint8_t trim, const short n[2], uint8_t *rows)
{
    short g, i;
    for (g = 0; g < 2; g++) {
        if (!(trim & (1 << g))) continue;
        for (i = 0; i < n[g]; i++) {
            short c = ov_old[g][i];
            if (!ov_mask[c]) WANT(c, (&pair_out[0][0])[c], *rows);
        }
    }
}

/* ---- the bonus stages' tallies ($82:D060) ----
 * While $ADCB is set (a bonus stage, area_load) FF2's HUD redraw ($82:C893: $82:CCC7 for each player
 * in play) and each award ($82:D0D0) draw a player's tally as five big digits, palette $1C, over HUD
 * rows 2-3, and $82:C893 loads BG3 palette 6 from $83:DCB0 ($82:C2F5) after $83:DC70's eight
 * ($82:C2E4). Here the digits follow the tallies (car_hud_frame, a later area's pass). 3P:
 * hud3_car_digits into each panel's cells, whose palette 6 is the panel's object-bar palette (6, 7,
 * HUD3_PAL_OBJ3): all three take $83:DCB0's colours. 2P: each digit as the clock's three widened
 * cells (its top left word's left part, the pair's middle, its top right word's right part; the
 * same for the bottom row) in scroll1 palette 6 over the pairs (ov_mask bit 2): panel 1's from
 * screen column 30 (FF2 column 20 widened). Panel 0's digits lie at FF2's odd column 3, which widens
 * to screen column 4.5: with build_car_hud.py's tiles (carhud_assets.h) screen columns 4-19 are FF2
 * columns 2-13's pairs, each digit's left word's right part, its right word's left part and the
 * pairs' middles (two digits, or column 2's word and the first digit, or the last digit and column
 * 13's blank); column 2's lives digit (row 3) in pens 5-7 of scroll1 palette 6, which car_pals gives
 * BG3 palette 2's colours. Without those tiles panel 0's digits start at screen column 5. */
static uint8_t car_want2[2][5];                  /* 2P: per panel the digits wanted, 0xFF none */
static uint8_t car_dirty2;
#define CAR_OFF(I) do {                                                             \
        if (ov_mask[I] & 4) {                                                      \
            ov_mask[I] &= (uint8_t)~4;                                             \
            if (!ov_mask[I]) WANT(I, (&pair_out[0][0])[I], rows);                  \
        }                                                                          \
    } while (0)
static void __attribute__((noinline)) car_cells2(uint8_t *rows_)
{
    uint8_t rows = *rows_;
    short g, i, r, j;
    car_dirty2 = 0;
#ifdef CARHUD_SC1_FIRST
    for (r = 0; r < 2; r++) {                    /* panel 0: screen columns 4-19 */
        short idx = (short)((2 + r) * 48 + 4);
        const uint8_t *d = car_want2[0];
        if (d[0] == 0xFF) {
            for (j = 0; j < 16; j++) CAR_OFF(idx + j);
            continue;
        }
        {
            unsigned short lv = (unsigned short)((hud_show.w[3][2] & 0x3FF) - (CARHUD_LIVES0 & 0x3FF));
            for (j = 0; j < 16; j++) ov_mask[idx + j] |= 4;
            WANT(idx, cell_long(carhud_start[r][r && lv < 10 ? lv : 10][d[0]], 6), rows);
            for (i = 0; i < 5; i++) {
                short x = (short)(idx + 1 + 3 * i);
                WANT(x, cell_long(carhud_right[r][d[i]], 6), rows);
                WANT(x + 1, cell_long(carhud_left[r][d[i]], 6), rows);
                WANT(x + 2, cell_long(i < 4 ? carhud_mid[r][d[i]][d[i + 1]] : carhud_end[r][d[i]], 6), rows);
            }
        }
    }
    for (g = 1; g < 2; g++)
#else
    for (g = 0; g < 2; g++)
#endif
        for (i = 0; i < 5; i++) {
            uint8_t d = car_want2[g][i];
            for (r = 0; r < 2; r++) {
                short idx = (short)((2 + r) * 48 + (g ? 30 : 5) + 3 * i);
                if (d == 0xFF) {
                    for (j = 0; j < 3; j++) CAR_OFF(idx + j);
                } else {
                    unsigned short t = (unsigned short)((0x2400 | (data8(0x82E967u + d) << 1)) + (r ? 0x10 : 0));
                    const HudPair *p = hud_pair(((unsigned long)t << 16) | (unsigned short)(t + 1));   /* the clock's */
                    for (j = 0; j < 3; j++) ov_mask[idx + j] |= 4;
                    WANT(idx, cell_long(p ? p->left : 0x4bff, 6), rows);
                    WANT(idx + 1, cell_long(p ? p->mid : 0x4bff, 6), rows);
                    WANT(idx + 2, cell_long(p ? p->right : 0x4bff, 6), rows);
                }
            }
        }
    *rows_ = rows;
}

#if __has_include("cards_assets.h")
/* the winner's count-down (later.c cnt_want) on scroll1 rows 13-14 (BG3 rows 9-10): FF2's column is even,
 * so each digit is the clock's three widened cells (as car_cells2) at screen column 3 / 2 x its column,
 * in scroll1 palette 0 (FF2's BG3 palette 0, the message's $10); the cells drawn before blanked */
static void car_count_cells(void)
{
    static short col_shown = -1;
    short seq = cnt_seq, i, r, j, col = cnt_want[0] == 0xFF ? -1 : (short)(3 * (cnt_want[0] >> 1));
    for (r = 0; r < 2; r++) {
        if (col_shown >= 0 && col_shown != col)
            for (j = 0; j < 15 && col_shown + j < 48; j++) sc1_put((short)(13 + r), (short)(8 + col_shown + j), 0x4bff, 0);
        if (col < 0) continue;
        for (i = 0; i < 5; i++) {
            unsigned short t = (unsigned short)((0x2400 | (data8(0x82E967u + cnt_want[1 + i]) << 1)) + (r ? 0x10 : 0));
            const HudPair *p = hud_pair(((unsigned long)t << 16) | (unsigned short)(t + 1));
            short c = (short)(8 + col + 3 * i);
            if (c + 2 >= 56) break;
            sc1_put((short)(13 + r), c, p ? p->left : 0x4bff, 0);
            sc1_put((short)(13 + r), (short)(c + 1), p ? p->mid : 0x4bff, 0);
            sc1_put((short)(13 + r), (short)(c + 2), p ? p->right : 0x4bff, 0);
        }
    }
    col_shown = col;
    cnt_seq_shown = seq;
}
#endif

/* 2P: panel 0's bar cell (screen column 4, rows 1-2) for FF2 column 3's word w: the widened pair's
 * middle cell with a blank left word (X 8-11 clear, X 12-15 w's pixels 0, 0, 1, 2; hudbar0_assets.h),
 * so the bar starts at screen x 36 and the pair's right cell (w's pixels 2-7) continues it; a word
 * the table lacks shows unwidened */
static unsigned long bar0_cell(uint16_t w)
{
#ifdef HUDBAR0_WORDS
    short lo = 0, hi = HUDBAR0_WORDS - 1;
    while (lo <= hi) {
        short m = (short)((lo + hi) >> 1);
        if (hudbar0[m][0] == w) return cell_long(hudbar0[m][1], (unsigned short)((w >> 10) & 7));
        if (hudbar0[m][0] < w) lo = (short)(m + 1); else hi = (short)(m - 1);
    }
    STATS->hud_misses++;
#endif
    return word_cell(w, -1, -1);
}
#ifdef HUDOWN2_COL4
/* 2P: panel 0's column 4 with the own portrait widened (hudown2_assets.h): its last 4 pixels and the
 * bar word's first 4, for character chr and HUD row r (1, 2) */
static unsigned long own0_cell(short chr, short r, uint16_t w)
{
    unsigned long key = ((unsigned long)(chr * 2 + r - 1) << 16) | w;
    short lo = 0, hi = HUDOWN2_COL4 - 1;
    while (lo <= hi) {
        short m = (short)((lo + hi) >> 1);
        if (hudown2_c4key[m] == key) return cell_long(hudown2_c4val[m][0], hudown2_c4val[m][1]);
        if (hudown2_c4key[m] < key) lo = (short)(m + 1); else hi = (short)(m - 1);
    }
    STATS->hud_misses++;
    return bar0_cell(w);
}
#endif
static unsigned long bar0_word[2] = { 0xFFFFFFFFUL, 0xFFFFFFFFUL };   /* the character << 16 | word of bar0_val (rows 1, 2) */
static unsigned long bar0_val[2];
static unsigned long bar0_at(short chr, short r, uint16_t w)       /* panel 0's column 4, row r, through bar0_val */
{
    unsigned long key = ((unsigned long)(unsigned short)chr << 16) | w;
    if (key != bar0_word[r - 1]) {
        bar0_word[r - 1] = key;
#ifdef HUDOWN2_COL4
        if (chr >= 0 && chr < 3) bar0_val[r - 1] = own0_cell(chr, r, w);
        else
#endif
        bar0_val[r - 1] = bar0_cell(w);
    }
    return bar0_val[r - 1];
}

/* the pairs' cells with the panels' own over them, as hud_want: a cell no
 * panel writes holds its pair's cell (pair_out), so only the pairs that
 * changed, a panel's cells when what it shows changed (its key: player,
 * message, digit, character, name) and panel 0's two bar cells are written
 * (where they differ); the rows that changed */
#ifdef HUDFACE_SC1_FIRST
/* the object portraits as scroll1 cells, written only when what they show changes (face2_sync, face3_sync):
 * in face_post when panels_frame saw a portrait change or the HUD composed (face_pending) */
static uint8_t face_pending;                    /* FACE_RUN: face_post's call (its deferral after a compose); FACE_SYNC: the
                                                   portraits' inputs may have changed, so face2_sync / face3_sync run */
#define FACE_RUN 1
#define FACE_SYNC 2
#define FACE_WANT(R, C, V) do {                                                    \
        unsigned long *w_ = &hud_want[R][C], v_ = (V);                             \
        if (*w_ != v_) { *w_ = v_; rows |= (uint8_t)(1 << (R)); WANT_SPAN(R, C); } \
    } while (0)
/* 2P: the object portrait's cells, FF2 columns 12-13 / 29-30 widened: panel 0 screen columns 18-20 (pair 6),
 * panel 1 43-46 (pair 14's last two cells, pair 15's first two; 43: FF2 column 28's last 3 pixels, the bar's
 * end, and the portrait's first 3, by that word's class), rows 1-2. They take the pairs' place in pair_out
 * (face2_under keeps the pairs' cells, face2_get the portrait's), so each path that writes pair_out's cells
 * (a pair made again, a message's or the bonus digits' end) writes the portrait; a message or the digits
 * stay over it (ov_mask). */
static short face2_id[2] = { -1, -1 };          /* the portrait id each panel's cells show, -1 none */
static uint8_t face2_on;                        /* face2_id[0] or face2_id[1] >= 0 */
static unsigned long face2_under[2][2][4];      /* per panel and row: the pairs' cells under the portrait */
/* per panel the cells of its last two ids (the knock-out blink alternates the portrait and the icon), [row - 1]
 * [cell]; w28: per row the FF2 column-28 word its column-43 cell was made for (panel 1) */
typedef struct { short id; uint16_t w28[2]; unsigned long v[2][4]; } Face2Set;
static Face2Set face2_set[2][2] = { { { -1 }, { -1 } }, { { -1 }, { -1 } } };
static uint8_t face2_next[2];                   /* the entry made next */
static Face2Set *face2_now[2];                  /* the entry of face2_id */
static unsigned long face2_col43(short r, short id)
{
    uint16_t w = hud_show.w[r][28];             /* column 43: the class of FF2 column 28's word */
    short lo = 0, hi = HUDFACE_WORDS - 1, cls = 0;
    while (lo <= hi) {
        short m = (short)((lo + hi) >> 1);
        if (hudface_word[m] == w) { cls = hudface_cls[m]; break; }
        if (hudface_word[m] < w) lo = (short)(m + 1); else hi = (short)(m - 1);
    }
    return cell_long(hudface2m[id][r - 1][cls][0], hudface2m[id][r - 1][cls][1]);
}
/* panel g's entry for portrait id (>= 0), made when it holds neither of the last two ids; panel 1's column 43
 * made again when FF2 column 28's word changed */
static Face2Set *face2_get(short g, short id)
{
    Face2Set *e = face2_set[g];
    short r, c;
    uint16_t pal = (uint16_t)(id == HUDFACE_ICON ? HUDFACE_ICON_PAL : HUDFACE_PAL);
    if (e[0].id != id) {
        if (e[1].id == id) e++;
        else {
            e += face2_next[g];
            e->id = id;
            for (r = 0; r < 2; r++) {
                if (!g) for (c = 0; c < 3; c++) e->v[r][c] = cell_long(hudface2a[id][r][c], pal);
                else {
                    for (c = 1; c < 4; c++) e->v[r][c] = cell_long(hudface2b[id][r][c - 1], pal);
                    e->w28[r] = (uint16_t)~hud_show.w[r + 1][28];
                }
            }
        }
    }
    face2_next[g] = (uint8_t)(e == face2_set[g]);
    if (g)
        for (r = 0; r < 2; r++)
            if (e->w28[r] != hud_show.w[r + 1][28]) { e->w28[r] = hud_show.w[r + 1][28]; e->v[r][0] = face2_col43((short)(r + 1), id); }
    return e;
}
/* pair p of row r was made again (pair_cells): the portrait's cells in it over the pair's */
static void face2_patch(short r, short p)
{
    short g, c, c1, c0;
    Face2Set *e;
    if (r < 1 || r > 2) return;
    if (p == 6) { g = 0; c = 0; c1 = 3; }        /* panel 0: cells 18-20 */
    else if (p == 14) { g = 1; c = 0; c1 = 2; }  /* panel 1: cells 43-44 */
    else { g = 1; c = 2; c1 = 4; }               /* cells 45-46 */
    if (face2_id[g] < 0) return;
    e = face2_now[g];
    if (p == 14 && e->w28[r - 1] != hud_show.w[r][28]) { e->w28[r - 1] = hud_show.w[r][28]; e->v[r - 1][0] = face2_col43(r, e->id); }
    c0 = (short)(g ? 43 : 18);
    for (; c < c1; c++) {
        face2_under[g][r - 1][c] = pair_out[r][c0 + c];
        pair_out[r][c0 + c] = e->v[r - 1][c];
    }
}
/* the portrait each panel now shows (-1 none) into pair_out and, where no message or digits lie over it,
 * hud_want; only a panel whose id changed */
static void face2_sync(uint8_t *rows_)
{
    uint8_t rows = *rows_;
    short k, g, r, c, slot_k[2] = { -1, -1 };
    for (k = 0; k < 3; k++) if (hud_slot[k] == 0 || hud_slot[k] == 1) slot_k[hud_slot[k]] = k;
    for (g = 0; g < 2; g++) {
        short kk = slot_k[g], was = face2_id[g], c0 = (short)(g ? 43 : 18), n = (short)(g ? 4 : 3);
        short id = kk >= 0 && panel_show[kk] == SHOW_PARTS && name_idx[kk] >= 0 ? portrait_show[kk] : -1;
        const unsigned long *v;
        if (id == was) continue;
        if (id >= 0) face2_now[g] = face2_get(g, id);
        for (r = 1; r <= 2; r++) {
            unsigned long *o = &pair_out[r][c0], *u = face2_under[g][r - 1];
            v = id >= 0 ? face2_now[g]->v[r - 1] : u;
            for (c = 0; c < n; c++) {
                if (was < 0) u[c] = o[c];
                o[c] = v[c];
                if (!ov_mask[r * 48 + c0 + c]) FACE_WANT(r, c0 + c, v[c]);
            }
        }
        face2_id[g] = id;
    }
    face2_on = (uint8_t)(face2_id[0] >= 0 || face2_id[1] >= 0);
    *rows_ = rows;
}
/* 3P: each panel's portrait cells (columns + 11, + 12, rows 1-2) from its four words (face3_cell), when they or
 * the panel's portrait id changed; hud3_seen takes the words, so hud_compose3's scan passes those cells by */
static uint8_t face3_ok;                        /* bit k: face3_w / face3_p hold what panel k's cells show */
static uint16_t face3_w[3][4];
static uint8_t face3_p[3];
static void face3_sync(uint8_t *rows_)
{
    uint8_t rows = *rows_;
    short k, j;
    for (k = 0; k < 3; k++) {
        short c0 = (short)(hud3_panel_col[k] + 11);
        uint16_t *q = face3_w[k], w[4];
        w[0] = hud3.w[1][c0]; w[1] = hud3.w[1][c0 + 1]; w[2] = hud3.w[2][c0]; w[3] = hud3.w[2][c0 + 1];
        if ((face3_ok & (1 << k)) && face3_p[k] == panels[k].portrait &&
            q[0] == w[0] && q[1] == w[1] && q[2] == w[2] && q[3] == w[3]) continue;
        for (j = 0; j < 4; j++) {
            short r = (short)(1 + (j >> 1)), c = (short)(c0 + (j & 1));
            FACE_WANT(r, c, face3_cell(w[j], k));
            hud3_seen[r][c] = w[j];
            q[j] = w[j];
        }
        face3_p[k] = panels[k].portrait;
        face3_ok |= (uint8_t)(1 << k);
    }
    *rows_ = rows;
}
/* hud_compose3: the portraits' words as seen, so its scan leaves their cells to face3_sync (face_post) */
static void face3_hold(void)
{
    short k;
    for (k = 0; k < 3; k++) {
        short c0 = (short)(hud3_panel_col[k] + 11);
        hud3_seen[1][c0] = hud3.w[1][c0]; hud3_seen[1][c0 + 1] = hud3.w[1][c0 + 1];
        hud3_seen[2][c0] = hud3.w[2][c0]; hud3_seen[2][c0 + 1] = hud3.w[2][c0 + 1];
    }
    face_pending = FACE_RUN | FACE_SYNC;
}
#endif
/* 2P: hud_compose2's pair scan in 68000 (c2_pairs): hud_show's pairs against pair_key two words at a time (cmpm.l,
 * dbne); each pair that changed copied to pair_key, its three cells into pair_out (a hit in hud_pair's cache: here,
 * as pair_cells; anything else, and the portraits' pairs 6, 14, 15 while face2_on: c2_slow, pair_cells and
 * face2_patch in C), then those of the three no panel writes (ov_mask) into hud_want (WANT). Pair i's cells are
 * 3i .. 3i + 2 (48 a row, 16 pairs a row), its row i >> 4. Registers: a0 / a1 the scan, a2 hpc (key, then val at
 * 512), a3 the pair, a4 pair_out, a5 hud_want, a6 ov_mask; d1 the pair's key, d4 the portraits' pairs (bit i - 16:
 * rows 1-2, the panels with a portrait), d5 the rows, d6 4i, d7 the pairs left - 1. */
static __attribute__((noinline, used)) void c2_slow(short i)
{
    pair_cells((short)(i >> 4), (short)(i & 15), (&pair_key[0][0])[i]);
#ifdef HUDFACE_SC1_FIRST
    if (face2_on && ((i & 15) == 6 || (i & 15) >= 14)) face2_patch((short)(i >> 4), (short)(i & 15));
#endif
}
/* c2_pairs' addresses: hud_show's words (as longs), pair_key, hpc, pair_out, hud_want, ov_mask, c2_slow; the
 * portraits' pairs (c2_pairs' d4); the first pair that differs (hud_compose2 calls c2_pairs only when one does) */
struct { const void *cur; void *seen; const void *hpc; const void *unused; unsigned long *out, *want; const uint8_t *mask;
         void (*slow)(short); unsigned long face; short start; } c2_ctx __attribute__((used, externally_visible));   /* (read by the c2 asm) */
#ifdef __mc68000__
uint8_t c2_pairs(void);
/* C2W(D): cell 3i + D of the pair (d2 3i, d0 12i) wanted unless a panel writes it */
#define C2W(D, D4)                                                                                          \
    "\ttst.b " D "(%a6,%d2.w)\n\tjne 1f\n"                                                                  \
    "\tmove.l " D4 "(%a4,%d0.w),%d3\n\tcmp.l " D4 "(%a5,%d0.w),%d3\n\tjeq 1f\n"                             \
    "\tmove.l %d3,"  D4 "(%a5,%d0.w)\n\tmove.w %d6,%d3\n\tlsr.w #6,%d3\n\tbset %d3,%d5\n"                  \
    "1:\n"
__asm__(
"\t.text\n\t.even\n\t.globl c2_pairs\n"
"c2_pairs:\n"
"\tmovem.l %d2-%d7/%a2-%a6,-(%sp)\n"
"\tmovem.l c2_ctx,%a0-%a6\n"              /* cur, seen, hpc, (a3), pair_out, hud_want, ov_mask */
"\tmove.l c2_ctx+32,%d4\n"
"\tmoveq #0,%d5\n"
"\tmove.w c2_ctx+36,%d0\n"                /* the first pair that differs (hud_compose2's first_diff) */
"\tmoveq #63,%d7\n"                       /* HUD_ROWS * 16 pairs */
"\tsub.w %d0,%d7\n"
"\tlsl.w #2,%d0\n"
"\tadd.w %d0,%a0\n"
"\tadd.w %d0,%a1\n"
".Lc2_scan:\n"
"\tcmpm.l (%a0)+,(%a1)+\n"
"\tdbne %d7,.Lc2_scan\n"
"\tjeq .Lc2_end\n"
"\tmove.l -4(%a0),%d1\n"
"\tmove.l %d1,-4(%a1)\n"
"\tmove.l %a0,%d6\n"
"\tsub.l c2_ctx,%d6\n"
"\tsubq.w #4,%d6\n"                       /* 4i */
"\tmove.w %d6,%d0\n"
"\tlsr.w #2,%d0\n"
"\tsub.w #16,%d0\n"                     /* rows 1-2 only: bit i - 16 */
"\tcmp.w #31,%d0\n"
"\tjhi 1f\n"
"\tbtst %d0,%d4\n"
"\tjne .Lc2_slow\n"
"1:\n"
"\tmove.l %d1,%d2\n"
"\tswap %d2\n"                            /* a: word 2k */
"\tmove.w %d2,%d0\n"                      /* hud_pair's hash: a ^ b ^ a >> 7 ^ b >> 4 */
"\tlsr.w #7,%d0\n"
"\teor.w %d2,%d0\n"
"\teor.w %d1,%d0\n"
"\tmove.w %d1,%d3\n"
"\tlsr.w #4,%d3\n"
"\teor.w %d3,%d0\n"
"\tand.w #127,%d0\n"
"\tlsl.w #3,%d0\n"                         /* the set's first entry x 4 */
"\tcmp.l 0(%a2,%d0.w),%d1\n"
"\tjeq 2f\n"
"\tcmp.l 4(%a2,%d0.w),%d1\n"
"\tjeq 3f\n"
"\tmovem.l %d1/%a0-%a1,-(%sp)\n"            /* a miss: hpc_fill(key, entry) (C: d0-d1 / a0-a1 not kept) */
"\tlsr.w #2,%d0\n"
"\text.l %d0\n"
"\tmove.l %d0,-(%sp)\n"
"\tmove.l %d1,-(%sp)\n"
"\tjsr hpc_fill\n"
"\taddq.l #8,%sp\n"
"\tmovem.l (%sp)+,%d1/%a0-%a1\n"
"\ttst.l %d0\n"
"\tjra 4f\n"
"3:\taddq.w #4,%d0\n"                      /* the second entry (left there: hud_pair moves only on a miss) */
"2:\tadd.w #1024,%d0\n"
"\tmove.l 0(%a2,%d0.w),%d0\n"
"4:\tjeq .Lc2_slow\n"
"\tmove.l %d0,%a3\n"                      /* the HudPair: key, left, mid, right, pal */
"\tmove.w %d6,%d0\n"
"\tadd.w %d0,%d0\n"
"\tadd.w %d6,%d0\n"                       /* 12i: pair_out's and hud_want's cell 3i */
"\tmove.w 4(%a3),%d3\n"
"\tswap %d3\n"
"\tmove.w %d2,%d3\n"
"\trol.w #6,%d3\n"
"\tand.w #7,%d3\n"                        /* left << 16 | (a >> 10) & 7 */
"\tmove.l %d3,0(%a4,%d0.w)\n"
"\tmove.w 6(%a3),%d3\n"
"\tswap %d3\n"
"\tmove.w 10(%a3),%d3\n"
"\tmove.l %d3,4(%a4,%d0.w)\n"             /* mid << 16 | pal */
"\tmove.w 8(%a3),%d3\n"
"\tswap %d3\n"
"\tmove.w %d1,%d3\n"
"\trol.w #6,%d3\n"
"\tand.w #7,%d3\n"
"\tmove.l %d3,8(%a4,%d0.w)\n"             /* right << 16 | (b >> 10) & 7 */
".Lc2_want:\n"
"\tmove.w %d0,%d2\n"
"\tlsr.w #2,%d2\n"                        /* 3i */
C2W("0", "0") C2W("1", "4") C2W("2", "8")
"\tsubq.w #1,%d7\n"
"\tjpl .Lc2_scan\n"
".Lc2_end:\n"
"\tmove.l %d5,%d0\n"
"\tmovem.l (%sp)+,%d2-%d7/%a2-%a6\n"
"\trts\n"
".Lc2_slow:\n"
"\tmovem.l %a0-%a1,-(%sp)\n"
"\tmove.w %d6,%d0\n"
"\tlsr.w #2,%d0\n"
"\text.l %d0\n"
"\tmove.l %d0,-(%sp)\n"
"\tmove.l c2_ctx+28,%a0\n"
"\tjsr (%a0)\n"
"\taddq.l #4,%sp\n"
"\tmovem.l (%sp)+,%a0-%a1\n"
"\tmove.w %d6,%d0\n"
"\tadd.w %d0,%d0\n"
"\tadd.w %d6,%d0\n"
"\tjra .Lc2_want\n");
#undef C2W
static void c2_init(void)
{
    c2_ctx.cur = &hud_show.w[0][0]; c2_ctx.seen = &pair_key[0][0]; c2_ctx.hpc = &hpc; c2_ctx.out = &pair_out[0][0];
    c2_ctx.want = &hud_want[0][0]; c2_ctx.mask = ov_mask; c2_ctx.slow = c2_slow;
}
_Static_assert(sizeof(HudPair) == 12 && __builtin_offsetof(HudPair, left) == 4 && __builtin_offsetof(HudPair, mid) == 6 &&
               __builtin_offsetof(HudPair, right) == 8 && __builtin_offsetof(HudPair, pal) == 10 && HUD_ROWS == 4,
               "c2_pairs' HudPair layout");
#endif
/* A HUD compose split over two frames on a frame predicted heavy, from game state alone (no time measured, so
 * every machine and replay splits the same frames): an object panel changes (a player's panel shows another
 * enemy's name, portrait and bar, or another player) while HUD_SPLIT_LIVE or more enemy slots are active (the
 * 2P game's compose frames over 738 per mille all are such; about 500 of rec2m's 18,000 composes). On a split
 * frame hud_compose2 does the pairs of rows 1-2 (the players' health bars) and leaves the object panels and the
 * pairs of rows 0 and 3 (the names, the scores, the lives) to the next frame's compose, which is never split: they
 * show one frame late. -DHUD_ONE_FRAME: every compose whole, as FF2 (2P; the 3P layout's compose is never split). */
#ifndef HUD_SPLIT_LIVE
#define HUD_SPLIT_LIVE 7
#endif
static uint8_t hud_split_st;                    /* the last compose was split (the caller: the rest next frame) */
#ifdef HUD_SPLIT_COUNT
unsigned long hud_split_n __attribute__((used));
#endif
static uint8_t hud_compose2(void)
{
    short k, g, slot_k[2] = { -1, -1 }, old_n[2] = { 0, 0 }, trim_n[2];
    static short old_idx[2][OV_MAX];
    uint8_t rows = 0, redo = 0, trim = 0, face_chg = 0;
#ifndef HUD_ONE_FRAME
    uint8_t split = 0, was = hud_split_st;              /* (the compose after a split is whole) */
    hud_split_st = 0;
#endif
    for (k = 0; k < 3; k++) if (hud_slot[k] == 0 || hud_slot[k] == 1) slot_k[hud_slot[k]] = k;
    for (g = 0; g < 2; g++) {
        short kk = slot_k[g];
        unsigned long a = kk < 0 ? 0xFFFFFFFFUL : ((unsigned long)kk << 24) | ((unsigned long)panel_show[kk] << 16) |
                                                   ((unsigned long)panel_digit[kk] << 8) | panel_chr[kk];
        unsigned long b = kk < 0 ? 0 : (unsigned long)(unsigned short)name_idx[kk];
        uint8_t kind = kk < 0 ? 0 : panel_show[kk] != SHOW_PARTS ? 1 : name_idx[kk] >= 0 ? 3 : 2;
        short same_a = (short)(ov_valid[g] && ov_sig[g][0] == a);
        if (same_a && ov_sig[g][1] == b) continue;
#ifndef HUD_ONE_FRAME
        if (!was) {                                    /* the first panel that changes: split when HUD_SPLIT_LIVE slots are active */
            short n = 0;
            for (k = 0; k < 14; k++) if (enemies[k].flags & 0x80) n++;
            was = 1;
            if (n >= HUD_SPLIT_LIVE) {
                split = hud_split_st = 1;
#ifdef HUD_SPLIT_COUNT
                hud_split_n++;
#endif
                break;                                 /* the panels next frame */
            }
        }
#endif
        ov_valid[g] = 1; ov_sig[g][0] = a; ov_sig[g][1] = b;
        face_chg = 1;
        if (same_a && kind >= 2 && ov_kind[g] >= 2) {    /* the object panel's name alone */
            short d = ov_name2(g, kk, kind);
            rows |= ov_rows;
            if (d) { trim_n[g] = d; trim |= (uint8_t)(1 << g); }
            continue;
        }
        if (kind && kind == ov_kind[g]) {                 /* the same cells: the values that changed */
            ov_n[g] = 0;
            ov_cmp = 1; ov_rows = 0;
            panel_native2(g, kk);
            ov_cmp = 0;
            rows |= ov_rows;
            continue;
        }
        ov_kind[g] = kind;
        redo |= (uint8_t)(1 << g);
        if (ov_n[g]) ov_unmask(ov_idx[g], old_idx[g], ov_n[g], (uint8_t)(1 << g));
        old_n[g] = ov_n[g];
        ov_n[g] = 0;
        if (kk >= 0) panel_native2(g, kk);
        if (ov_n[g]) ov_remask(ov_idx[g], ov_n[g], (uint8_t)(1 << g));
    }
#ifdef HUDFACE_SC1_FIRST
    face_pending |= (uint8_t)(face_chg ? FACE_RUN | FACE_SYNC : FACE_RUN);   /* face_post; face2_sync only when a panel's
                                                          player, show or name changed (its other input, portrait_show,
                                                          sets FACE_SYNC in panels_frame) */
#endif
#ifdef __mc68000__
    {                                                 /* the pairs that changed (as below, in 68000), from the first */
        short i0;
#ifndef HUD_ONE_FRAME
        unsigned long row3[16];
        if (split) {                                  /* rows 1-2 only: row 3 seen as it is (put back after), from row 1 */
            for (k = 0; k < 16; k++) { row3[k] = pair_key[3][k]; pair_key[3][k] = ((const unsigned long *)(const void *)&hud_show.w[0][0])[48 + k]; }
            i0 = (short)(16 + first_diff((const ulong_alias *)&hud_show.w[0][0] + 16, &pair_key[1][0], 32));
            if (i0 == 48) i0 = HUD_ROWS * 16;
        } else
#endif
        i0 = first_diff((const ulong_alias *)&hud_show.w[0][0], &pair_key[0][0], HUD_ROWS * 16);
        if (i0 < HUD_ROWS * 16) {
#ifdef HUDFACE_SC1_FIRST
            unsigned long m = (face2_id[0] >= 0 ? 1UL << 6 : 0) | (face2_id[1] >= 0 ? 3UL << 14 : 0);
            c2_ctx.face = m | m << 16;                /* the pairs face2_patch writes: rows 1-2, panel 0's 6, panel 1's 14, 15 */
#endif
            c2_ctx.start = i0;
            rows |= c2_pairs();
        }
#ifndef HUD_ONE_FRAME
        if (split) for (k = 0; k < 16; k++) pair_key[3][k] = row3[k];
#endif
    }
#else
    {
    const ulong_alias *cur = (const ulong_alias *)&hud_show.w[0][0];
    unsigned long *seen = &pair_key[0][0];
    short i = 0;
    for (;;) {
        short j, c;
        i = (short)(i + first_diff(cur + i, seen + i, (short)(HUD_ROWS * 16 - i)));
        if (i == HUD_ROWS * 16) break;
        seen[i] = cur[i];
        pair_cells((short)(i >> 4), (short)(i & 15), cur[i]);
#ifdef HUDFACE_SC1_FIRST
        if (face2_on && ((i & 15) == 6 || (i & 15) >= 14)) face2_patch((short)(i >> 4), (short)(i & 15));
#endif
        for (j = 0, c = (short)((i >> 4) * 48 + 3 * (i & 15)); j < 3; j++, c++)
            if (!ov_mask[c]) WANT(c, (&pair_out[0][0])[c], rows);
        if (++i == HUD_ROWS * 16) break;
    }
    }
#endif
    for (g = 0; g < 2; g++) {
        if (!(redo & (1 << g))) continue;
        if (old_n[g]) rows |= ov_restore(old_idx[g], old_n[g]);
        if (ov_n[g]) rows |= ov_want(ov_idx[g], ov_val[g], ov_n[g]);
    }
    if (trim) ov_trim(trim, trim_n, &rows);
    k = slot_k[0];
    if (k >= 0 && panel_show[k] == SHOW_PARTS) {       /* panel 0's bar cells (bar0_cell: the pair's middle shares a cell with the portrait) */
        WANT(48 + 4, bar0_at(panel_chr[k], 1, hud_show.w[1][3]), rows);
#ifdef CARHUD_SC1_FIRST
        if (!(ov_mask[96 + 4] & 4))                      /* not under the bonus stages' digits (car_cells2) */
#endif
        {
            WANT(96 + 4, bar0_at(panel_chr[k], 2, hud_show.w[2][3]), rows);
        }
    }
    if (car_dirty2) car_cells2(&rows);
    return rows;
}

/* the changed words' cells into hud_want; the rows that changed */
static uint8_t hud3_full;                       /* hud3_seen holds nothing (hud_reset): every cell again */
static uint8_t hud3_whole;                      /* the rows the last compose wrote without spans (the full pass) */
static uint8_t hud_compose3(void)
{
    short r, c, k;
    uint8_t rows = 0;
    hud3_whole = 0;
    if (hud3_full) {                                   /* every pair of words (as below, row by row) */
        hud3_full = 0;
        hud3_dirty = 0;
        hud3_whole = 0x0F;
        for (k = 0; k < 3; k++) hud3_chr_seen[k] = panel_chr[k];
        c3_salts();
        for (r = 0; r < HUD_ROWS; r++) {
            const uint16_t *wp = hud3.w[r];
            const ulong_alias *wl = (const ulong_alias *)wp;
            unsigned long *hw = hud_want[r], *seen = (unsigned long *)hud3_seen[r];
            for (c = 0; c < HUD3_COLS; c += 2) {
                short j;
                if (wl[c >> 1] == 0xFFFFFFFFUL) continue;   /* (equal to hud3_seen's mark: the pairwise scan skips it) */
                seen[c >> 1] = wl[c >> 1];
                for (j = c; j < c + 2; j++) {
                    short p = col_panel[j], rel = col_rel[j];
                    int own = (r == 0 && rel < 4) || ((r == 1 || r == 2) && rel < 2);
                    unsigned long v = word_cell(wp[j], p, own ? panel_chr[p] : -1);
                    if (hw[j] != v) { hw[j] = v; rows |= (uint8_t)(1 << r); }
                }
            }
        }
#ifdef HUDFACE_SC1_FIRST
        face3_ok = 0;                                  /* face_post: the portraits' cells again */
        face_pending = FACE_RUN | FACE_SYNC;
#endif
        return rows;
    }
    for (k = 0; k < 3; k++)
        if (panel_chr[k] != hud3_chr_seen[k]) {       /* the panel's own name and portrait cells again */
            hud3_chr_seen[k] = panel_chr[k];
            for (r = 0; r < 3; r++)
                for (c = 0; c < 4; c++) hud3_seen[r][hud3_panel_col[k] + c] = 0xFFFF;
            c3_salts();
            H3D(k);                                    /* (those marks scanned) */
        }
#ifdef HUDFACE_SC1_FIRST
    face3_hold();
#endif
#ifdef __mc68000__
    c3_ctx.rng = c3_rng[hud3_dirty];                  /* the groups written since the last compose */
    hud3_dirty = 0;
    rows |= c3_words();                               /* the words that changed (as below, in 68000) */
#else
    {                                                 /* the words that changed, two at a time (longs) */
        const ulong_alias *cur = (const ulong_alias *)&hud3.w[0][0];
        unsigned long *seen = (unsigned long *)&hud3_seen[0][0];
        short i = 0, n = HUD_ROWS * HUD3_COLS / 2;
        unsigned long *want = &hud_want[0][0];          /* word 2i + k is hud_want cell 2i + k (48 a row in both) */
        for (;;) {
            unsigned long was, now;
            short j;
            i = (short)(i + first_diff(cur + i, seen + i, (short)(n - i)));
            if (i == n) break;
            was = seen[i]; now = cur[i];
            seen[i] = now;
            for (j = (short)(2 * i); j < 2 * i + 2; j++) {
                uint16_t w = (uint16_t)(j & 1 ? now : now >> 16), o = (uint16_t)(j & 1 ? was : was >> 16);
                if (w != o || w == 0xFFFF) {
                    const C3Salt *t = &c3t.s[(c3t.info[j] & 0xFF) >> 3];
                    short c = (short)((c3t.info[j] >> 8) & 63), r = (short)(c3t.info[j] >> 14);
                    unsigned long v = word_cell(w, t->p, t->chr);
                    if (want[j] != v) { want[j] = v; rows |= (uint8_t)(1 << r); WANT_SPAN(r, c); }
                }
            }
            if (++i == n) break;
        }
    }
#endif
    return rows;
}

#ifdef HUDFACE_SC1_FIRST
/* the portraits' cells when what they show changed, handed to the vblank as spans (hud_span_post's merge
 * with whole 0); after a compose (hu) a frame later, as the HUD's busiest frames are the composes of a hit */
static uint8_t face_late;
static void __attribute__((noinline)) face_post(int hu)
{
    uint8_t rows = 0;
    if (hu && !face_late) { face_late = 1; return; }
    face_late = 0;
    if (hud_layout == HUD_LAYOUT_3P) { face_pending = 0; face3_sync(&rows); }
    else {
        uint8_t p = face_pending;
        face_pending = 0;
        if (!(p & FACE_SYNC)) return;                 /* every 2P portrait input as at the last sync */
        if (hud_layout) face2_sync(&rows);
    }
    if (!rows) return;
    hud_span_post(0);
    hud_dirty |= rows;
    hud_ready = 1;
}
#endif
/* hud_off's scroll1 cells blanked by the vblank (hud_cells already say blank): the game's scroll1 keeps the HUD it
 * showed under a screen's own tilemaps, so a cell the next HUD wants blank would keep its old tile */
static volatile uint8_t hud_wipe;
static void hud_wipe_cells(void)
{
    short c;
    for (c = 0; c < 48; c++) {                         /* rows 4-7 of each column: four longs */
        volatile unsigned long *t = (volatile unsigned long *)(SC1_RAM + (unsigned long)(4 + ((8 + c) << 5)) * 4);
        t[0] = HUD_BLANK; t[1] = HUD_BLANK; t[2] = HUD_BLANK; t[3] = HUD_BLANK;
    }
}
/* in the vblank: the cells that changed, in the rows marked, HUD_DRAW_MAX at most; 1 when all are drawn */
static int draw_hud(void)
{
    short r, n = HUD_DRAW_MAX;                        /* the cells left to draw this vblank */
    for (r = 0; r < HUD_ROWS; r++) {
        ulong_alias *drawn = (ulong_alias *)&hud_cells[r][0][0];
        const unsigned long *want = hud_want[r];
        volatile unsigned long *t = (volatile unsigned long *)(SC1_RAM + (unsigned long)(4 + r - hud_top_shown + (8 << 5)) * 4);
        short i = draw_lo[r], end = (short)(draw_hi[r] + 1);
        if (!(hud_dirty & (1 << r))) continue;
#ifdef __mc68000__
        if (i < end) {                                /* as below: cmpm.l / dbne, n the cells left to draw */
            ulong_alias *a = drawn + i;
            const unsigned long *b = want + i;
            volatile unsigned long *tt = t + (i << 5);
            short k = (short)(end - i - 1), stop = 0;
            unsigned long x, o;
            uint8_t sh = (uint8_t)(r >= hud_top_shown);
            __asm__ volatile("1:\tcmpm.l (%[b])+,(%[a])+\n\tdbne %[k],1b\n\tjeq 3f\n"
                             "\ttst.w %[n]\n\tjeq 4f\n\tsubq.w #1,%[n]\n"
                             "\tmove.l -4(%[b]),%[x]\n\tmove.l %[x],-4(%[a])\n"   /* code, attribute as one long */
                             "\ttst.b %[sh]\n\tjeq 2f\n"
                             "\tmove.l %[a],%[o]\n\tsub.l %[s],%[o]\n\tlsl.l #5,%[o]\n\tmove.l %[x],-128(%[t],%[o].l)\n"
                             "2:\tsubq.w #1,%[k]\n\tjpl 1b\n\tjra 3f\n"
                             "4:\tmoveq #1,%[st]\n"
                             "3:\n"
                             : [a] "+&a"(a), [b] "+&a"(b), [k] "+&d"(k), [n] "+&d"(n), [st] "+&d"(stop), [x] "=&d"(x), [o] "=&d"(o)
                             : [s] "a"(drawn + i), [t] "a"(tt), [sh] "d"(sh) : "memory", "cc");
            if (stop) { draw_lo[r] = (uint8_t)(a - drawn - 1); return 0; }
        }
#else
        while (i < end) {
            i = (short)(i + first_diff(drawn + i, want + i, (short)(end - i)));
            if (i == end) break;
            if (n-- == 0) { draw_lo[r] = (uint8_t)i; return 0; }
            drawn[i] = want[i];                       /* code, attribute as one long */
            if (r >= hud_top_shown) t[i << 5] = want[i];
            i++;
        }
#endif
        draw_lo[r] = 48; draw_hi[r] = 0;
        hud_dirty &= (uint8_t)~(1 << r);
    }
    return 1;
}

/* what player k's panel shows (the shell's state): its parts, or a message
 * with its digit (the countdown) and character (the SELECT cursor's) */
static void panel_content(int k, uint8_t *show, uint8_t *digit, uint8_t *chr)
{
    *digit = 0;
    *chr = players[k].chr;
#ifdef AUTO_START
    *show = k < PLAYERS ? SHOW_PARTS : HUD_MSG_NONE;
#else
    {
        const ShellPlayer *q = &sh.p[k];
        int in = (k < 2 || world.player_count == 3) && players[k].fab >= 3;
        if (demo_on) { *show = in ? SHOW_PARTS : HUD_MSG_NONE; return; }
        switch (q->state) {
        case SH_PLAYING: *show = in ? SHOW_PARTS : HUD_MSG_NONE; break;   /* NONE: entering at the area's play */
        case SH_SELECT: *show = HUD_MSG_SELECT; *digit = q->count; *chr = q->sel.chr; break;
        case SH_CONTINUE: *show = HUD_MSG_CONTINUE; *digit = q->count; break;
        case SH_GAME_OVER: *show = HUD_MSG_GAME_OVER; break;
        default: {
            int t = shell_panel_text(&sh, k);
            *show = t == SHT_FREE_PLAY ? HUD_MSG_FREE_PLAY : t == SHT_PUSH_START ? HUD_MSG_PUSH_START : HUD_MSG_INSERT_COIN;
        }
        }
        if (*digit > 9 && q->state != SH_CONTINUE) *digit = 9;
    }
#endif
}

static unsigned short panel_own[3];
static void panel_restart(int k)
{
    hud_panel_init(&panels[k]);
    panels[k].face = 1;
    panel_own[k] = 0xFFFF;
    part_valid[k] = 0;
    portrait_show[k] = -1;
    name_idx[k] = -1;
}

/* a new layout or new panels: the HUD from FF2's template, the object panels
 * started again (shell.h) */
static void hud_reset(int layout, const int8_t slot[3])
{
    int k;
    hud_layout = (uint8_t)layout;
    for (k = 0; k < 3; k++) hud_slot[k] = slot[k];
    hud_init(&hud, hud_template);
    panel_map = hud;
    hud_panel_clear(&panel_map, 0);
    hud_panel_clear(&panel_map, 1);
    hud_show = hud;
    hud3_init(&hud3, hud_template);
    memset(pair_key, 0xFF, sizeof pair_key);
    memset(ov_mask, 0, sizeof ov_mask);
    ov_n[0] = ov_n[1] = 0;
    ov_valid[0] = ov_valid[1] = 0;
    ov_kind[0] = ov_kind[1] = 0;
    memset(hud3_seen, 0xFF, sizeof hud3_seen);
    hud3_full = 1;
    hud3_dirty = 7;
    for (k = 0; k < 3; k++) { panel_restart(k); panel_show[k] = 0xFE; hud3_chr_seen[k] = 0xFF; }
    clock_valid = 0;
}

/* player k's panel now shows `show` */
static void panel_set(int k, uint8_t show, uint8_t digit, uint8_t chr)
{
    uint8_t was = panel_show[k];
    panel_show[k] = show; panel_digit[k] = digit; panel_chr[k] = chr;
    if (show == SHOW_PARTS) {
        if (was == SHOW_PARTS) return;
        panel_restart(k);
        if (hud_layout == HUD_LAYOUT_3P) { hud3_panel_restore(&hud3, k, hud_template); H3D(k); }
        else if (hud_slot[k] == 0 || hud_slot[k] == 1) hud_panel_clear(&panel_map, hud_slot[k]);
    } else {
        panel_restart(k);
        if (hud_layout == HUD_LAYOUT_3P) { hud3_message(&hud3, k, show, digit); H3D(k); }
    }
}

/* the layout and each panel's contents from the shell; 1 when changed. They
 * depend on the shell's state, each slot's character and whether it is in
 * play, and the slot count: a quiet shell frame (shell_frame) with those
 * unchanged changes nothing */
static unsigned long hsf_key = 0xFFFFFFFFUL;  /* those of the last run (hud_off: none) */
static inline __attribute__((always_inline)) int hud_shell_frame(void)   /* (one call, in the frame loop) */
{
    int8_t slot[3];
    int layout, k, changed = 0;
    unsigned long key = ((unsigned long)world.player_count << 24) |
                        ((unsigned long)((players[0].fab >= 3) << 7 | players[0].chr) << 16) |
                        ((unsigned long)((players[1].fab >= 3) << 7 | players[1].chr) << 8) |
                        (unsigned long)((players[2].fab >= 3) << 7 | players[2].chr);
    if (shell_quiet && key == hsf_key) return 0;
    hsf_key = key;
#ifdef AUTO_START
    layout = PLAYERS == 3 ? HUD_LAYOUT_3P : HUD_LAYOUT_2P;
    for (k = 0; k < 3; k++) slot[k] = (int8_t)(k < PLAYERS ? k : -1);
#else
    if (demo_on) {                                       /* the attract's demo: its players' panels */
        layout = world.player_count == 3 ? HUD_LAYOUT_3P : HUD_LAYOUT_2P;
        for (k = 0; k < 3; k++) slot[k] = (int8_t)(k < world_players(&world) ? k : -1);
    } else layout = shell_hud_layout(&sh, slot);
#endif
    if (layout != hud_layout || slot[0] != hud_slot[0] || slot[1] != hud_slot[1] || slot[2] != hud_slot[2]) {
        hud_reset(layout, slot);
        changed = 1;
    }
    for (k = 0; k < 3; k++) {
        uint8_t show, digit, chr;
        panel_content(k, &show, &digit, &chr);
        if (show != panel_show[k] || digit != panel_digit[k] || chr != panel_chr[k]) {
            panel_set(k, show, digit, chr);
            changed = 1;
        }
    }
    return changed;
}

/* hud_frame's parts, each run only when what it reads changed (their cells
 * are disjoint, so this leaves the map as hud_frame would): for each panel
 * showing a player in play (+00 bit 7) the bar (health, maximum), lives and
 * score (all three when the panel starts); the clock (stage time). 1 when
 * anything ran. */
static int hud_parts(void)
{
    int k, ran = 0;
    for (k = 0; k < 3; k++) {
        const PlayerObj *p = &players[k];
        unsigned long *q = part_last[k], hp, sc;
        int all, s = hud_slot[k];
        if (panel_show[k] != SHOW_PARTS || s < 0 || !(p->flags & 0x80)) continue;
        hp = *(const ulong_alias *)&p->health_max;          /* health_max, health */
        sc = *(const ulong_alias *)&p->score_lo;            /* score_lo, score */
        all = !part_valid[k];
        if (!all && hp == q[0] && sc == q[1] && p->lives == lives_last[k]) continue;
        part_valid[k] = 1;
        if (all || hp != q[0]) {
            if (hud_layout == HUD_LAYOUT_3P) { hud3_bar(&hud3, k, p); H3D(k); } else hud_bar_at(&hud, s, p);
            ran = 1;
        }
        if (all || p->lives != lives_last[k]) {
            if (hud_layout == HUD_LAYOUT_3P) { hud3_lives(&hud3, k, p); H3D(k); } else hud_lives_at(&hud, s, p);
            ran = 1;
        }
        if (all || sc != q[1]) {
            if (hud_layout == HUD_LAYOUT_3P) { hud3_score(&hud3, k, p); H3D(k); } else hud_score_at(&hud, s, p);
            ran = 1;
        }
        q[0] = hp; q[1] = sc; lives_last[k] = p->lives;
    }
    if (!clock_valid || world.lv.time != clock_last) {
        if (hud_layout == HUD_LAYOUT_3P) { hud3_clock(&hud3, world.lv.time); H3D(0); } else hud_clock(&hud, world.lv.time);
        ran = 1;
    }
    clock_last = world.lv.time;
    clock_valid = 1;
    return ran;
}

/* ---- the stage title card ($82:C306 / $82:C34C, docs/re/level.md) ----
 * FF2 draws the card on BG3 and moves it with an HDMA table ($D74C) that
 * gives BG3's vertical scroll for each of screen lines 16-91: the stage's
 * map drops in as one stretched line ($82:C380), is revealed upwards with
 * its top line stretched above it ($82:C3C6), scrolls up and away
 * ($82:C44B), then the HUD (hidden since the card's start, $82:C81D) slides
 * down from behind line 16 ($82:C4AD). tools/convert/build_title.py runs
 * those table writes (checked against FF2's table, every frame of the boot
 * capture) and gives, for each frame that writes it, keyed by the step and
 * sweep word before that frame, which map lines every 8-line screen row
 * shows (a pattern, drawn from tiles made for it) and how many HUD rows are
 * cut off. The name is typed one letter per 8 frames ($82:C525) and cleared
 * at step C; the flag blinks by palette ($82:C759: count 5-6 and 7-10).
 * The HUD's slide moves whole tile rows: FF2's 4-line steps are taken to the
 * next multiple of 8 lines (every other step shows a frame later). */
static short title_on;                  /* the table is live (HUD hidden or moving) */
static short title_art;                 /* the card's graphics are for this stage */
static unsigned char title_want[10], title_shown[10];   /* screen rows 2-11: pattern + 1, 0 blank */
static short text_want, text_shown;     /* letters typed */
static short text_next;                 /* FF2's name tiles go through its VRAM queue: in Mesen they
                                           show a frame after the HDMA table and the palettes
                                           (boot capture: letter typed in frame 1007, seen at 1010;
                                           table written in 982, seen at 984) */
static short title_blink = -1;          /* palette state loaded: 0 normal, 1 / 2 blink */
static volatile short title_ready;
static const unsigned short *art_rows = title_rows;   /* the patterns' tiles: the title card's or the stage clear's */
static short art_col0 = TITLE_COL0, art_cols = TITLE_COLS;   /* their columns */
static const CardArt *card = &card1;    /* the stage's title card and clear art (card_for) */
static short clear_on;                  /* the stage clear's rows are shown (clear_frame) */
static short clear_text_want, clear_text_shown;   /* "ROUND 1 CLEAR" (BG3 rows 10-11 on lines 96-111) */
static short title_left;                /* rows still to blank after the card */

/* the frame's state id (build_title.py's state_id), -1 when the step writes no table */
static short title_state(short step, unsigned short n)
{
    switch (step) {
    case 0x02: return (short)(n >> 2);
    case 0x04: return 18;
    case 0x06: return (short)(18 + n);
    case 0x0E: return (short)(84 + (n >> 2));
    case 0x12: return 103;
    case 0x14: return (short)(103 + (n >> 2));
    default: return -1;
    }
}

/* after the game frame: phase, step and sweep word from before it */
static short title_last_phase = AREA_STOPPED;
static void title_frame(short phase0, short step0, unsigned short n0)
{
    const Level *l = &world.lv;
    short r, blink = 0, ran, st;
    if (title_last_phase != AREA_FADE_IN && l->loop_phase == AREA_FADE_IN && l->hdma) {   /* $82:C81D */
        title_on = 1;
        if (clear_on) {                                  /* the stage clear's rows: the card's again */
            clear_on = 0;
            clear_text_want = 0;
            for (r = 0; r < 10; r++) title_shown[r] = 0xFF;
        }
        {
            const CardArt *k = card_for(data8(0x84C128u + world.adc6) & 0x1F);
            title_art = k != 0 && k->rows != 0;
            if (title_art) { card = k; art_rows = k->rows; art_col0 = k->col0; art_cols = k->cols; }
        }
        title_blink = -1;
        hud_top = HUD_ROWS;
        for (r = 0; r < 10; r++) title_want[r] = 0;
    }
    else if (clear_on && title_last_phase != AREA_FADE_IN && l->loop_phase == AREA_FADE_IN) {   /* an area without
                                                            a card (the car): the clear's rows go, the HUD comes back */
        clear_on = 0;
        clear_text_want = 0;
        hud_top = 0;
        title_left = 1;
        for (r = 0; r < 10; r++) title_want[r] = 0;
    }
    title_last_phase = (short)l->loop_phase;
    if (!title_on) return;
    ran = phase0 == AREA_TITLE || (phase0 == AREA_FADE_IN && l->loop_phase != AREA_FADE_IN);
    st = ran ? title_state(step0, n0) : -1;
    if ((ran && step0 == 0x16) || l->loop_phase == AREA_PLAY) {   /* $82:C4DD: the channel off */
        title_on = 0;
        title_left = 1;
        hud_top = 0;
        for (r = 0; r < 10; r++) title_want[r] = 0;
    } else if (st >= 0 && st < TITLE_STATES) {
        const unsigned char *q = &title_states[st * 11];
        hud_top = q[10];
        if (title_art) for (r = 0; r < 10; r++) title_want[r] = q[r];
    }
    if (!title_art) return;
    text_want = text_next;                               /* the name's tiles a frame later (below) */
    /* step0 >= 2: the frame that enters step 2 has not run text_start ($82:C380), so text_pos still holds the
       previous card's length; FF2 writes no letter on that frame */
    text_next = title_on && step0 >= 0x02 && l->fx_step >= 0x02 && l->fx_step <= 0x0C ? l->text_pos : 0;
    if (text_next > card->text_len) text_next = card->text_len;
    if (title_on && l->fx_step == 0x0A) blink = l->fx_count >= 7 ? 2 : l->fx_count >= 5 ? 1 : 0;
    if (blink != title_blink) {                          /* the card's palettes in the scroll1 page */
        unsigned short *d = &pal_src[1][card->pal0 * 16];
        const unsigned short *q = &card->pal[blink * card->pals * 16];
        for (r = 0; r < card->pals * 16; r++) d[r] = q[r];
        if (pal_words[1] < (card->pal0 + card->pals) * 16) pal_words[1] = (unsigned short)((card->pal0 + card->pals) * 16);
        pal_ver[1]++;
        title_blink = blink;
    }
}

/* n scroll1 cells (code, attribute) along a row from column col */
static void sc1_row(short row, short col, const unsigned short *q, short n)
{
    volatile unsigned long *t = (volatile unsigned long *)(SC1_RAM + (unsigned long)(row + (col << 5)) * 4);
    const ulong_alias *c = (const ulong_alias *)q;
    for (; n > 0; n--, t += 32) *t = *c++;
}

/* in the vblank: the rows and the name that changed */

/* ---- the stage clear ($82:C5D4 with the stage-end flag, $82:C604; area.c) ----
 * FF2 runs the title card's HDMA table on BG3 again: the HUD scrolls up
 * behind line 16 (step 2), the stage's map drops in from the top (step 6),
 * "ROUND 1 CLEAR" is written into BG3 rows 10-11, shown on lines 96-111
 * (step 8), the flag blinks (step A, $82:C759 as the card's flag) and the
 * text turns red / cream every 16 frames ($ADC8 - 1, bit 4). tools/convert/build_clear.py takes
 * each frame's table from a Mesen capture of it and gives, keyed by the step
 * and sweep word after the frame, the pattern of each screen row and the HUD
 * rows cut off; the patterns are drawn like the title card's (title_draw with
 * art_rows) until the next area's title card. */
static void clear_frame(void)
{
    const Level *l = &world.lv;
    unsigned short key;
    short lo, hi, r, blink;
    if (!clear_on) {
        if (l->loop_phase != AREA_CLEAR || !l->hdma) return;
        {
            const CardArt *k = card_for(data8(0x84C128u + world.adc6) & 0x1F);
            if (!k || !k->ckeys) return;                 /* no art for this stage's clear */
            card = k;
        }
        clear_on = 1;
        art_rows = card->crows; art_col0 = card->ccol0; art_cols = card->ccols;
        for (r = 0; r < 10; r++) { title_want[r] = 0; title_shown[r] = 0xFF; }   /* every row drawn again */
        title_blink = -1;
    }
    key = (unsigned short)((l->fx_step << 8) | (l->fx_step < 8 ? l->fx_count : 0));
    lo = 0; hi = (short)(card->cnkeys - 1);
    while (lo <= hi) {
        short mid = (short)((lo + hi) >> 1);
        if (card->ckeys[mid] == key) {
            const unsigned char *q = &card->cstates[mid * 11];
            for (r = 0; r < 10; r++) title_want[r] = q[r];
            hud_top = q[10];
            break;
        }
        if (card->ckeys[mid] < key) lo = (short)(mid + 1); else hi = (short)(mid - 1);
    }
    clear_text_want = l->fx_step >= 0x08;
    blink = (short)((l->fx_step == 0x0A ? (l->fx_count >= 7 ? 2 : l->fx_count >= 5 ? 1 : 0) : 0) +
                    3 * (((world.tick_a - 1) >> 4) & 1));     /* the flag's state; the text red / cream */
    if (blink != title_blink) {                          /* the clear's palettes in the scroll1 page */
        const unsigned short *q = &card->cpal[blink * card->cpals * 16];
        short p0 = card->cpal0, np = card->cpals;
        if (title_blink < 0 || pal_words[1] < (p0 + np) * 16) {   /* the first: the page again */
            unsigned short *d = &pal_src[1][p0 * 16];
            for (r = 0; r < np * 16; r++) d[r] = q[r];
            if (pal_words[1] < (p0 + np) * 16) pal_words[1] = (unsigned short)((p0 + np) * 16);
            pal_ver[1]++;
        } else                                           /* then only the pens that change (the blink runs on
                                                            through the fade-out, whose levels are built ahead) */
            for (r = 0; r < np * 16; r++)
                if (pal_src[1][p0 * 16 + r] != q[r]) pal_poke(1, (unsigned short)(p0 * 16 + r), q[r]);
        title_blink = blink;
    }
}

static void title_draw(void)
{
    short r, c;
    for (r = 0; r < 10; r++) {
        const unsigned short *q;
        if (title_want[r] == title_shown[r]) continue;
        title_shown[r] = title_want[r];
        if (!title_want[r]) {
            for (c = 0; c < art_cols; c++) sc1_put((short)(r + 4), (short)(art_col0 + c), 0x4bff, 0);
            continue;
        }
        q = &art_rows[mulu16((unsigned short)(title_want[r] - 1), (unsigned short)(art_cols * 2))];
        sc1_row((short)(r + 4), art_col0, q, art_cols);
    }
    if (clear_text_want != clear_text_shown) {          /* the stage clear's text, or its rows blank */
        static short ct_row, ct_col0, ct_cols;           /* where the text shown was drawn: the next stage's card
                                                            (card) may have another clear, or none (stage 6) */
        clear_text_shown = clear_text_want;
        if (clear_text_want) { ct_row = card->ctext_row; ct_col0 = card->ctext_col0; ct_cols = card->ctext_cols; }
        for (r = 0; r < 2; r++)
            if (clear_text_want) sc1_row((short)(ct_row + r), ct_col0, &card->ctext[r * ct_cols * 2], ct_cols);
            else for (c = 0; c < ct_cols; c++) sc1_put((short)(ct_row + r), (short)(ct_col0 + c), 0x4bff, 0);
    }
    if (text_want != text_shown) {
        const unsigned short *q = &card->text[mulu16((unsigned short)text_want, (unsigned short)(2 * card->text_cols * 2))];
        text_shown = text_want;
        for (r = 0; r < 2; r++, q += card->text_cols * 2) sc1_row((short)(card->text_row + r), card->text_col0, q, card->text_cols);
    }
}

/* ---- the HUD's object panels ($82:CDF3, $82:CEAF; game/engine/hud.c) ----
 * FF2 queues every HUD health-bar call ($82:CDF3, obj_health_bar in the
 * port, which keeps only +6F: obj_health_bar_set) for the player's panel:
 * the engine sends every call to hud_health_bar (eng_health_bar, set by
 * game_init), which queues the hit as FF2 does and calls the port's. One panel per player
 * (player 3's too), drawn where the layout puts the player. 2P: the panels'
 * cells are drawn over the HUD; their portraits are sprites (in FF2 two by
 * two BG3 tiles at columns 12-13 / 29-30, a column parity the widened HUD's
 * pairs cannot follow), so their cells draw blank. 3P: the cells are hud3's,
 * the portrait a 16 x 16 sprite (hud3_portrait). Bar colours: FF2 sets
 * colour 2 of BG3 palettes 4 + player (own bar, when its +6F changes) and
 * 6 + player (object bar) by health ($82:CB0E); every scroll1 palette made
 * from those takes it (hud_combo); the 3-player layout's player 3 has
 * scroll1 palettes hud3_pal_own[2], hud3_pal_obj[2]. */
static void hud_health_bar(World *w, uint16_t holder, uint16_t obj)
{
    uint16_t now = 0, shown = 0;
    int idx, k = slot_of(obj);
    if (k == P3_SLOT) { now = players[2].health; shown = players[2].prev_health; }
    else if (k >= 2) { now = enemies[k - 2].health; shown = enemies[k - 2].prev_health; }
    else if (k >= 0) { now = players[k].health; shown = players[k].prev_health; }
    obj_health_bar_set(w, holder, obj);
    if (holder == P1_BASE) idx = 0;
    else if (holder == P2_BASE) idx = 1;
    else if (holder == P3_BASE) idx = 2;
    else {                                             /* FF2 picks the queue by D's +04 */
        k = slot_of(holder);
        idx = k >= 2 && k < P3_SLOT ? enemies[k - 2].f04 : 0;
        if (idx > 2 || (idx == 2 && world.player_count != 3)) idx = 1;
    }
    hud_panel_hit(&panels[idx], obj, now, shown);
}

/* +6B, +6D, +6F and the name record (the word at [+75] + $20, bank $82;
 * the players' reaction tables are $82:E618 + 2 x character) */
static int panel_get(uint16_t obj, HudObj *o)
{
    const Enemy *e;
    int k = slot_of(obj);
    if (obj == P1_BASE || obj == P2_BASE || (obj == P3_BASE && world.player_count == 3)) {
        const PlayerObj *p = &players[obj == P2_BASE ? 1 : obj == P3_BASE ? 2 : 0];
        o->max = p->health_max; o->health = p->health; o->shown = p->prev_health;
        o->record = data16(0x82E638u + 2u * p->chr);
        return 1;
    }
    if (k < 2 || k == P3_SLOT) return 0;
    e = &enemies[k - 2];
    o->max = e->health_max; o->health = e->health; o->shown = e->prev_health;
    o->record = data16(e->reactions + 0x20);
    return 1;
}

/* SNES colour c (BGR555) as a CPS-1 colour word */
static unsigned short snes_colour(uint16_t c)
{
    return (unsigned short)(0xF000 | (((c & 31) >> 1) << 8) | ((((c >> 5) & 31) >> 1) << 4) | (((c >> 10) & 31) >> 1));
}

/* SNES colour c as FF2 palette q's colour n, in every scroll1 palette made from it */
static void hud_colour(short q, short n, uint16_t c)
{
    unsigned short w = snes_colour(c);
    short k;
    if (pal_src[1][q * 16 + n] == w) return;
    pal_poke(1, (unsigned short)(q * 16 + n), w);
    for (k = 0; k < SC1_HUD_PALS - 8; k++) {
        if ((hud_combo[k] & 15) == q) pal_poke(1, (unsigned short)((8 + k) * 16 + n), w);
        if ((hud_combo[k] >> 4) == q) pal_poke(1, (unsigned short)((8 + k) * 16 + n + 4), w);
    }
}

/* a bar's colour 2: FF2 palette q (0-7) as hud_colour, or a 3-player HUD palette of its own */
static void bar_colour(short q, uint16_t c)
{
    unsigned short w;
    if (q < 8) { hud_colour(q, 2, c); return; }
    w = snes_colour(c);
    if (pal_src[1][q * 16 + 2] != w) pal_poke(1, (unsigned short)(q * 16 + 2), w);
}

/* $82:CE9E, before the game frame in FF2's fade-in, title and play loops
 * ($80:D6D3, $80:D70D, $80:D73B): one player's panel a frame, player 2 when
 * $ADC8 is odd (player 3 with player 2): the own bar's colour when its +6F
 * changed ($82:CEB7), then the object panel */
static void panel_one(short i)
{
    PlayerObj *p = &players[i];
    HudPanel *pp = &panels[i];
    int active = (p->flags & 0x80) != 0;
    short s = hud_slot[i], own, obj;
    if (panel_show[i] != SHOW_PARTS || s < 0) return;
    if (hud_layout == HUD_LAYOUT_3P) { own = hud3_pal_own[i]; obj = hud3_pal_obj[i]; }
    else { own = (short)(4 + s); obj = (short)(6 + s); }
    if (active && p->prev_health != panel_own[i]) {
        panel_own[i] = p->prev_health;
        bar_colour(own, hud_bar_colour(p->health));
    }
    if (pp->busy || pp->rd != pp->wr || (active && (p->holding || world.boss))) {   /* else it would do nothing */
        if (hud_layout == HUD_LAYOUT_3P) { hud3_panel_frame(pp, &hud3, i, active, p->holding, world.boss, (uint8_t)world.tick_a, panel_get); H3D(i); }
        else hud_panel_frame(pp, &panel_map, s, active, p->holding, world.boss, (uint8_t)world.tick_a, panel_get);
    }
    if (pp->colour_set) { pp->colour_set = 0; bar_colour(obj, pp->colour); }
}
static void panel_step(void)
{
    short ph = (short)world.lv.loop_phase, i = (short)(world.tick_a & 1);
    if (ph != AREA_FADE_IN && ph != AREA_TITLE && ph != AREA_PLAY) return;
    if (!hud_layout) return;
    panel_one(i);
    if (i && world.player_count == 3) panel_one(2);
}

/* after the game frame: the panels' setup at an area's ($82:CE3D), each
 * panel's cells into what the HUD shows; 1 when it changed */
static short panels_last_phase = AREA_STOPPED;
static int panels_frame(int hud_changed)
{
    int i, changed = hud_changed, copied;
    if (panels_last_phase != AREA_FADE_IN && world.lv.loop_phase == AREA_FADE_IN) {
        for (i = 0; i < 3; i++) {
            panel_restart(i);
            part_valid[i] = 1;                                    /* the parts stay */
            if (hud_layout == HUD_LAYOUT_3P) { if (panel_show[i] == SHOW_PARTS) { hud3_panel_clear(&hud3, i); H3D(i); } }
            else if (hud_slot[i] == 0 || hud_slot[i] == 1) hud_panel_clear(&panel_map, hud_slot[i]);
        }
        changed = 1;
    }
    panels_last_phase = (short)world.lv.loop_phase;
    if (hud_layout == HUD_LAYOUT_3P) {
        for (i = 0; i < 3; i++) {
            if (panels[i].face) {
                uint16_t t = (uint16_t)(hud3.w[1][hud3_panel_col[i] + 11] & 0x3FC);
                panels[i].face = 0;
#ifdef HUDFACE_SC1_FIRST
                {
                    short was = portrait_show[i];
#endif
                portrait_show[i] = (short)(panel_show[i] != SHOW_PARTS ? -1 : t == 0x18 ? panels[i].portrait : t == 0x0C ? 32 : -1);
#ifdef HUDFACE_SC1_FIRST
                    if (portrait_show[i] != was) face_pending = FACE_RUN | FACE_SYNC;   /* face3_sync */
                }
#endif
            }
            if (panels[i].drawn) { panels[i].drawn = 0; changed = 1; }
        }
        return changed;
    }
    copied = changed;
    if (copied) {                                                 /* hud_show = hud: 64 longs, move.l 16 times a dbra pass */
#ifdef __mc68000__
        unsigned long *d = (unsigned long *)(void *)&hud_show;
        const ulong_alias *q = (const ulong_alias *)(const void *)&hud;
        short n = (short)(sizeof hud / 64 - 1);
        __asm__ volatile("1:\n" ".rept 16\n\tmove.l (%1)+,(%0)+\n.endr\n\tdbra %2,1b"
                         : "+a"(d), "+a"(q), "+d"(n) : : "memory", "cc");
        _Static_assert(sizeof hud % 64 == 0, "hud_show's copy: 16 longs a pass");
#else
        hud_show = hud;
#endif
    }
    for (i = 0; i < 3; i++) {
        short s = hud_slot[i], col;
        uint16_t t;
        if ((s != 0 && s != 1) || panel_show[i] != SHOW_PARTS) continue;
        col = (short)(s ? 18 : 1);
        if (panels[i].face) {                                     /* the portrait: a sprite, its cells blank */
            panels[i].face = 0;
            t = panel_map.w[1][col + 11];
#ifdef HUDFACE_SC1_FIRST
            {
                short was = portrait_show[i];
#endif
            portrait_show[i] = (short)((t & 0x3FC) == (s ? 0x1C : 0x18) ? panels[i].portrait : (t & 0x3FC) == 0x0C ? 32 : -1);
#ifdef HUDFACE_SC1_FIRST
                if (portrait_show[i] != was) face_pending = FACE_RUN | FACE_SYNC;   /* face2_sync */
            }
#endif
        }
        if (!copied && !panels[i].drawn) continue;
        panels[i].drawn = 0;
        changed = 1;
        {                                                         /* bar (row 2, 9 cells), name (row 3, 10 cells): word pairs as longs */
            ulong_alias *d = (ulong_alias *)&hud_show.w[2][col + 2];
            const ulong_alias *q = (const ulong_alias *)&panel_map.w[2][col + 2];
            d[0] = q[0]; d[1] = q[1]; d[2] = q[2]; d[3] = q[3];
            hud_show.w[2][col + 10] = panel_map.w[2][col + 10];
            d = (ulong_alias *)&hud_show.w[3][col + 3];
            q = (const ulong_alias *)&panel_map.w[3][col + 3];
            d[0] = q[0]; d[1] = q[1]; d[2] = q[2]; d[3] = q[3]; d[4] = q[4];
            hud_show.w[1][col + 11] = hud_show.w[1][col + 12] = hud_show.w[2][col + 11] = hud_show.w[2][col + 12] = 0x2C20;
        }
        name_idx[i] = -1;
        if (panels[i].name) {                                     /* a name: its cells straight from the table */
            short lo = 0, hi = HUD_NAMES - 1;
            while (lo <= hi) {
                short mid = (short)((lo + hi) >> 1);
                if (hud_name_rec[mid] == panels[i].name) { name_idx[i] = mid; break; }
                if (hud_name_rec[mid] < panels[i].name) lo = (short)(mid + 1); else hi = (short)(mid - 1);
            }
#if HUD_EXTRA_NAMES
            for (lo = 0; name_idx[i] < 0 && lo < HUD_EXTRA_NAMES; lo++)
                if (hud_extra_name_rec[lo] == panels[i].name) name_idx[i] = (short)(HUD_NAMES + lo);
#endif
        }
    }
    return changed;
}

/* the bonus stages' tallies (see car_cells2): drawn again when a tally, the layout, a panel or
 * the loop's phase changed (an area's fade-in clears the panels, panels_frame); 1 when drawn */
typedef union { uint8_t b[20]; unsigned long l[5]; } CarSig;   /* compared and copied as longs */
static CarSig car_sig;
static uint8_t car_hud_on;                 /* 0, or the layout the digits are drawn in */
static void car_pal(short q, short n, unsigned short w)   /* as hud_colour, a CPS-1 colour */
{
    short k;
    if (pal_src[1][q * 16 + n] != w) pal_poke(1, (unsigned short)(q * 16 + n), w);
    for (k = 0; k < SC1_HUD_PALS - 8; k++) {
        if ((hud_combo[k] & 15) == q && pal_src[1][(8 + k) * 16 + n] != w) pal_poke(1, (unsigned short)((8 + k) * 16 + n), w);
        if ((hud_combo[k] >> 4) == q && pal_src[1][(8 + k) * 16 + n + 4] != w) pal_poke(1, (unsigned short)((8 + k) * 16 + n + 4), w);
    }
}
static void car_pals(int on)                                /* $82:C2F5's colours, or $82:C2E4's again */
{
    short n;
    for (n = 1; n < 4; n++) {
        unsigned short b = snes_colour(data16(0x83DCB0u + 2u * (unsigned)n));
        car_pal(6, n, on ? b : palette_sc1[6 * 16 + n]);
        car_pal(7, n, on ? b : palette_sc1[7 * 16 + n]);
        b = on ? b : hud3_pal[16 + n];
        if (pal_src[1][HUD3_PAL_OBJ3 * 16 + n] != b) pal_poke(1, (unsigned short)(HUD3_PAL_OBJ3 * 16 + n), b);
#ifdef CARHUD_SC1_FIRST
        b = on ? palette_sc1[2 * 16 + n] : palette_sc1[6 * 16 + 4 + n];   /* car_cells2's lives digit: pens 5-7 */
        if (pal_src[1][6 * 16 + 4 + n] != b) pal_poke(1, (unsigned short)(6 * 16 + 4 + n), b);
#endif
    }
}
static int __attribute__((noinline)) car_hud_frame(void)
{
    CarSig sig;
    short k, i, r;
    int on = world.no_effects && hud_layout;
    if (!on && !car_sig.b[0]) return 0;     /* sig would be all 0, as car_sig is (car_sig.b[0] is the layout while on) */
    sig.l[0] = sig.l[1] = sig.l[2] = sig.l[3] = sig.l[4] = 0;
    if (on) {
        sig.b[0] = hud_layout; sig.b[1] = (uint8_t)world.lv.loop_phase;
        for (k = 0; k < 3; k++) { sig.b[2 + k] = (uint8_t)hud_slot[k]; sig.b[5 + k] = panel_show[k]; }
        for (i = 0; i < 6; i++) sig.b[8 + i] = world.lv.bonus_tally[i];
        if (world.player_count == 3) for (i = 0; i < 3; i++) sig.b[14 + i] = world.p3_bonus[i];
    }
    if (sig.l[0] == car_sig.l[0] && sig.l[1] == car_sig.l[1] && sig.l[2] == car_sig.l[2] && sig.l[3] == car_sig.l[3] &&
        sig.l[4] == car_sig.l[4]) return 0;
    car_sig = sig;
    if (on != (car_hud_on != 0)) car_pals(on);
    if (car_hud_on == HUD_LAYOUT_3P && hud_layout == HUD_LAYOUT_3P && !on)   /* the cells FF2's template has there */
        for (k = 0; k < 3; k++) {
            if (panel_show[k] != SHOW_PARTS || hud_slot[k] < 0) continue;
            for (r = 2; r < 4; r++)
                for (i = 0; i < 10; i++) hud3.w[r][hud3_panel_col[k] + 2 + i] = hud_template[r * HUD_COLS + 3 + i];
            hud3_panel_clear(&hud3, k);
            H3D(k);
        }
    memset(car_want2, 0xFF, sizeof car_want2);
    if (on)
        for (k = 0; k < 3; k++) {
            const uint8_t *t;
            short s = hud_slot[k];
            if (panel_show[k] != SHOW_PARTS || s < 0 || (k == 2 && world.player_count != 3)) continue;
            t = k == 2 ? world.p3_bonus : &world.lv.bonus_tally[data8(0x82F905u + players[k].index)];
            if (hud_layout == HUD_LAYOUT_3P) { hud3_car_digits(&hud3, k, t); H3D(k); }
            else if (s < 2) for (i = 0; i < 5; i++) car_want2[s][i] = hud_car_digit(t, i);
        }
    car_dirty2 = 1;
    car_hud_on = (uint8_t)(on ? hud_layout : 0);
    return 1;
}

/* the object portraits as sprites in the list's first OBJ_FRONT entries (o:
 * the list), in front of every game sprite as FF2's BG3 portrait is (CPS-1
 * draws earlier entries on top); an entry not in use lies left of the
 * screen. 2P: FF2 columns 12 / 29 widened (x 96 / 232), two 16-pixel tiles
 * (24 wide); 3P: hud3_portrait's 16 x 16 at CPS-1 pixels. HUD rows 1-2
 * (screen line 24). */
/* the title and continue screens draw into tilemaps of their own (scroll1-3
 * at SCR_SC1..3) with their scroll values latched by the vblank */
static volatile short scr_on;
static volatile unsigned short scr_sx2, scr_sy2, scr_sx3, scr_sy3, scr_sy1;
static unsigned short pt_list[3][4 * OBJ_FRONT];   /* per sprite list (A, B, C): its portrait entries as written */
static uint8_t pt_valid[3];
static void pt_forget(void)
{
    pt_valid[0] = pt_valid[1] = pt_valid[2] = 0;
}
static void portrait_sprites(volatile unsigned short *o)
{
    short i, k, n = 0, b = (short)(((unsigned long)o - OBJ_RAM_A) >> 11);
    unsigned short e[4 * OBJ_FRONT], *q = e;
#ifdef HUDFACE_SC1_FIRST
    (void)k;
    for (i = 0; i < 0; i++) {                          /* the portraits are scroll1 cells (hudface_assets.h) */
#else
    for (i = 0; i < 3 && !hud_top_shown; i++) {
#endif
        short id = portrait_show[i], s = hud_slot[i];
        if (id < 0 || s < 0) continue;
        if (hud_layout == HUD_LAYOUT_3P) {             /* hud3_portrait */
            short col = (short)(hud3_panel_col[i] + 11);
            uint16_t t = (uint16_t)(hud3.w[1][col] & 0x3FC);
            short p = (short)(t == 0x18 ? panels[i].portrait : t == 0x0C ? 32 : -1);
            if (p < 0 || p > 32) continue;
            *q++ = (unsigned short)(col * 8 + OBJ_X0); *q++ = (unsigned short)(16 + 8 + OBJ_Y0);
            *q++ = (unsigned short)(HUD3_PORTRAIT_CODE + p); *q++ = (unsigned short)(HUD_PORTRAIT_PAL + (p == 32));
            n++;
            continue;
        }
        for (k = 0; k < 2; k++) {
            *q++ = (unsigned short)((s ? 232 : 96) * 3 / 2 + 16 * k + OBJ_X0);
            *q++ = (unsigned short)(24 + OBJ_Y0);
            *q++ = (unsigned short)(HUD_PORTRAIT_CODE + 2 * id + k);
            *q++ = (unsigned short)(HUD_PORTRAIT_PAL + (id == 32));
            n++;
        }
    }
    for (; n < OBJ_FRONT; n++) { *q++ = 0; *q++ = 0; *q++ = 0; *q++ = 0; }
    {                                                  /* written only where the list's entries differ */
        const ulong_alias *x = (const ulong_alias *)e;
        ulong_alias *y = (ulong_alias *)pt_list[b];
        if (pt_valid[b] && first_diff(x, (const unsigned long *)y, 2 * OBJ_FRONT) == 2 * OBJ_FRONT) return;
        for (i = 0; i < 2 * OBJ_FRONT; i++) y[i] = x[i];
        pt_valid[b] = 1;
        copy_longs((volatile unsigned long *)o, x, 2 * OBJ_FRONT);
    }
}

static void vblank_stash(short based);
static void reg_apply(void)
{
    unsigned long m = reg_dirty;
    short i;
    reg_dirty = 0;
    for (i = 0; m; i++, m >>= 1)
        if (m & 1) REG16(i < 18 ? 0x800100UL + 2 * i : 0x800166UL + 2 * (i - 18)) = reg_val[i];
}
/* The sprite list's timing (docs/m3_art.md, "The sprite list's timing"): a game list's base is written
 * first thing in the vblank after the list is whole, and the scroll, copied cells, palette page and the
 * departure band made with it are applied by the vblank after that. MAME takes the list at the start of
 * the next vblank (cps1_v.cpp cps1_objram_latch) and JTCPS1 about 20 lines into this one, copying it over
 * the next frame (jtcps1_dma.v); both show it after the next vblank, with the registers and tilemaps that
 * vblank writes. */
static short game_pend;                       /* the last vblank wrote a game list's base */
static unsigned short pend_scroll[4];         /* that list's scroll */
static short pend_pal = -1;                   /* that list's palette page */
static volatile short scr_pal = -1;           /* a screen's palette set to latch without a list (main loop, !run) */
void vblank(void)
{
    short fresh = 0, based = 0;                 /* this vblank shows a game list's frame / wrote a list's base */
    if (obj_ready) {                             /* the base before CPS-A takes it (JTCPS1: ~20 lines in) */
        CPSA(CPSA_OBJ_BASE) = (unsigned short)(obj_ram[obj_back] >> 8);
        obj_back = (short)(obj_back == 2 ? 0 : obj_back + 1);
        if (obj_early) based = 1;
        else if (pal_flip >= 0) {                /* the screens' lists: their palette now (as before) */
            CPSA(CPSA_PAL_BASE) = (unsigned short)(pal_set_ram[pal_flip] >> 8);
            pal_flip = -1;
        }
        obj_early = 0;
        obj_ready = 0;
    }
    { extern void snd_vblank(void); snd_vblank(); }   /* game/sandbox/sound.c: one sound command a frame */
    if (game_pend) {                             /* the frame of the list based by the last vblank */
        short regs = bg_ready;
        fresh = 1;
        if (blank_st) {                          /* area_next's switch (area_switch) */
            if (blank_st & BLANK_PEND) {         /* the switch's frame: its layers blank */
                CPSA(CPSA_SC2_BASE) = SC2_BLANK_RAM >> 8;
                CPSA(CPSA_SC3_BASE) = SC3_BLANK_RAM >> 8;
                blank_st &= ~BLANK_PEND;
            }
            if (blank_st & BLANK_WANT) regs = 0; /* the old area's last frame: its scroll as it is */
        }
        shown_scroll[0] = pend_scroll[0]; shown_scroll[1] = pend_scroll[1];
        shown_scroll[2] = pend_scroll[2]; shown_scroll[3] = pend_scroll[3];
        if (pend_pal >= 0) CPSA(CPSA_PAL_BASE) = (unsigned short)(pal_set_ram[pend_pal] >> 8);
        pend_pal = -1;
        if (regs) {                              /* the scroll the list was made with, before any cell (JTCPS1 and a
                                                    board take a register from the next line on, the picture from
                                                    38 lines after the vblank's start) */
            later_depart_regs();
            CPSA(CPSA_SC2_X) = (unsigned short)(shown_scroll[0] + sc2_x_add); CPSA(CPSA_SC2_Y) = shown_scroll[1];
            CPSA(CPSA_SC3_X) = shown_scroll[2]; CPSA(CPSA_SC3_Y) = shown_scroll[3];
        }
    } else if (!bg_ready) {                      /* (a screen bases no game list) */
        if (scr_on) {                            /* the title or continue screen: its own tilemaps */
            CPSA(CPSA_SC2_X) = scr_sx2; CPSA(CPSA_SC2_Y) = scr_sy2;
            CPSA(CPSA_SC3_X) = scr_sx3; CPSA(CPSA_SC3_Y) = scr_sy3;
            CPSA(CPSA_SC1_Y) = scr_sy1;
        }
        if (scr_pal >= 0 && pal_flip == scr_pal) {   /* a screen's palette that no list carried (none was built, or
                                                        its base went out before pal_frame): latched alone */
            CPSA(CPSA_PAL_BASE) = (unsigned short)(pal_set_ram[pal_flip] >> 8);
            pal_flip = -1;
        }
        scr_pal = -1;
    }
    if (reg_dirty) reg_apply();                  /* the main loop's, after the frame's own (the ending's scroll wins) */
    in_sys = HW_SYSTEM();
    in_p12 = HW_PADS12();
    in_p3 = HW_PAD3();
    in_dsw[0] = HW_DSW_ON(HW_DSW_A);
    in_dsw[1] = HW_DSW_ON(HW_DSW_B);
    in_dsw[2] = HW_DSW_ON(HW_DSW_C);
    vbl_count++;
    STATS->vblanks = vbl_count;
    if (blank_st && (blank_st & BLANK_WANT)) {   /* the old area's last frame: layers, HUD and title rows as they are */
        if (based) blank_st = BLANK_PEND;        /* the switch's list: its layers blank with it */
        vblank_stash(based);
        return;
    }
    if (hud_wipe) { hud_wipe_cells(); hud_wipe = 0; }   /* before any draw into rows 4-7 (the title's, the HUD's): the
                                                           cells hud_off left blank in hud_cells */
    if (title_ready) {                           /* the title card's rows first: they share rows 4-7 with the HUD */
        title_draw();
        if (hud_top != hud_top_shown) hud_move();
        title_ready = 0;
        title_left = 0;
    }
    if (hud_ready && draw_hud()) hud_ready = 0;
    if (!bg_ready) {
        vblank_stash(based);
        return;
    }
    if (fresh && bg_qdraw) bg_patches_draw();
    later_vblank(fresh);
    if (wob && wob_want != wob_k) {              /* the wobble's columns on screen now; the others streamed again */
        short j, c0 = (short)(div_dim(&sc2, sc2.sx) - 1), c1 = (short)(div_dim(&sc2, sc2.sx + SCREEN_W) + 1);
        short w0 = (short)wob->col, w1 = (short)(wob->col + wob->ncols);
        wob_k = wob_want;
        for (j = 0; j < 64; j++) {               /* the tilemap's columns (column c in slot c & 63) */
            short c = sc2.loaded[j];
            if (c == NOT_LOADED || c < w0 || c >= w1) continue;
            if (c >= c0 && c <= c1) wob_column(c, wob_k);
            else sc2.loaded[j] = NOT_LOADED;
        }
        sc2.ok_first = NOT_LOADED;
    }
    if (bg_hidden) {
        short left = stream_columns(&sc2, STREAM_HIDDEN_MAX);
        left += stream_columns(&sc3, STREAM_HIDDEN_MAX);
        if (!left) {                             /* shown from the next vblank's start */
            CPSA_Q(CPSA_SC2_BASE, SC2_RAM >> 8);
            CPSA_Q(CPSA_SC3_BASE, SC3_RAM >> 8);
            bg_hidden = 0;
        }
    } else if (stream_columns(&sc2, STREAM_SHOWN_MAX) + stream_columns(&sc3, STREAM_SHOWN_MAX)) {
        CPSA(CPSA_SC2_BASE) = SC2_BLANK_RAM >> 8;   /* a camera jump (an area's start): blank until loaded */
        CPSA(CPSA_SC3_BASE) = SC3_BLANK_RAM >> 8;
        bg_hidden = 1;
    }
    vblank_stash(based);
}

/* a game list's base was written by this vblank: what goes with it is applied by the next one */
static void vblank_stash(short based)
{
    game_pend = based;
    if (!based) return;
    pend_scroll[0] = list_scroll[0]; pend_scroll[1] = list_scroll[1];
    pend_scroll[2] = list_scroll[2]; pend_scroll[3] = list_scroll[3];
    pend_pal = pal_flip;
    pal_flip = -1;
    bg_qdraw = bg_qready;
    later_stash();
}

extern int glue_unported, react_unported;

/* the idle loop: passes until the next vblank (kept out of line, so a
 * profiler sees it apart from main) */
#ifdef LOAD_SHOW
/* a test build (the budget's calibration against other machines through video): each frame the sandbox frame
 * number (16 bits) and the frame's load (10 bits, per mille) as 26 scroll1 cells on cell row 28 (screen lines
 * 224-231) from screen column 0, bit 0 first: SC1_BLACK in scroll1 palette 31 (pen 0 white) for a 1, palette 30
 * (pen 0 black) for a 0, both written into the two palette sets each frame (outside the fades' builds) */
static void load_show(unsigned short frame, unsigned short load)
{
    unsigned long v = (unsigned long)frame | ((unsigned long)(load > 1023 ? 1023 : load) << 16);
    short i, k;
    for (k = 0; k < 2; k++) {
        volatile unsigned short *q = (volatile unsigned short *)(pal_set_ram[k] + 0x400);
        q[30 * 16] = 0xF000;
        q[31 * 16] = 0xFFFF;
    }
    for (i = 0; i < 26; i++) sc1_put(28, (short)(8 + i), SC1_BLACK, (unsigned short)(((v >> i) & 1) ? 31 : 30));
}
#endif
static __attribute__((noinline)) unsigned long wait_vblank(unsigned long v0)
{
    unsigned long idle = 0;
    while (vbl_count == v0) idle++;
    return idle;
}

/* ---- the coin-op shell around the game ----
 * Each frame from the boot: the ffightae inputs and DIP banks into the
 * shell (shell_frame), the coin control written (coins 1-2 unlocked, a
 * counter pulse per coin taken), then the screen of the shell's mode: the
 * attract (the panel message and the credits), the select screen (FF2's,
 * select_draw.c) or the game. */

/* the sprite palettes of a game: FF2's ids (pal_map), the HUD portraits, each
 * player's colour set */
static void player_looks(void)
{
    short k, i;
    for (k = 0; k < 3; k++) {
        const unsigned short *b = player_pal[sg.chr[k]][sg.variant[k]], *h = player_hair_pal[sg.chr[k]][sg.variant[k]];
        unsigned short *d = &pal_src[0][(PLAYER_PAL0 + k) * 16];
        short same = 1;
        for (i = 0; i < 16; i++) { d[i] = b[i]; if (h[i] != b[i]) same = 0; }
        hair_pal[k] = (unsigned short)(same || sg.chr[k] != 0 ? PLAYER_PAL0 + k : pal_map[0x00]);
    }
    pal_words[0] = 512;
    pal_ver[0]++;
}
static __attribute__((noinline)) void sprite_palettes(void)
{
    short i;
    pal_source(0, palette_obj);
    cur_pal_map = pal_map;
    later_area_sprites(pal_src[0]);              /* a later area's own */
    for (i = 0; i < 32; i++) pal_src[0][HUD_PORTRAIT_PAL * 16 + i] = hud_obj_pal[i];
    player_looks();
}

/* screen rows 0-27 of scroll1 blank; black_bars: rows 0-1 and 27 black, as
 * in a game (hardware_init) */
/* scroll1 since the select screen's entry: blank (no bars) but the cells in
 * sel_box (rows, columns written by the select screen; sel_box[0] > sel_box[1]: none) */
static short sc1_select, sel_box[4];
static __attribute__((noinline)) void sc1_blank_screen(int black_bars)
{
    short c;
    unsigned long blank = 0x4bffUL << 16, bar = black_bars ? (unsigned long)SC1_BLACK << 16 : blank;
    if (black_bars && sc1_select) {                    /* from the select screen: its cells and the bars */
        short r;
        for (c = sel_box[2]; c <= sel_box[3]; c++)
            for (r = sel_box[0]; r <= sel_box[1]; r++) sc1_put(r, c, 0x4bff, 0);
        for (c = 8; c < 56; c++) {
            volatile unsigned long *t = (volatile unsigned long *)(SC1_RAM + (unsigned long)(2 + (c << 5)) * 4);
            t[0] = t[1] = t[27] = bar;
        }
        sc1_select = 0;
        return;
    }
    sc1_select = 0;
    for (c = 8; c < 56; c++) {                        /* a column's rows 2-29 are consecutive cells */
        volatile unsigned long *t = (volatile unsigned long *)(SC1_RAM + (unsigned long)(2 + (c << 5)) * 4);
        fill_block(t, blank, 28);
        t[0] = t[1] = t[27] = bar;
    }
}

/* text in the HUD's font (FF2's ASCII tiles, palette 2) at screen row, column */
static void sc1_text(short row, short col, const char *t)
{
    for (; *t; t++, col++) {
        uint16_t code, attr;
        hud3_word_cell((uint16_t)(0x2800 | (uint8_t)*t), -1, -1, &code, &attr);
        sc1_put((short)(row + 2), (short)(col + 8), code, attr);
    }
}
static short text_len(const char *t) { short n = 0; while (t[n]) n++; return n; }

/* no HUD: its cells blank, drawn (once the vblank's hud_wipe_cells ran) and wanted */
static __attribute__((noinline)) void hud_off(void)
{
    short r;
    hsf_key = 0xFFFFFFFFUL;
    hud_layout = 0;
    for (r = 0; r < 3; r++) hud_slot[r] = -1;
    fill_block(hud_want, HUD_BLANK, HUD_CELLS);
    fill_block(hud_cells, HUD_BLANK, HUD_CELLS);        /* code $4BFF, attribute 0 */
    hud_wipe = 1;
    hud_ready = 0;
    hud_dirty = 0;
    for (r = 0; r < HUD_ROWS; r++) { want_lo[r] = draw_lo[r] = 48; want_hi[r] = draw_hi[r] = 0; }
    hud_top = hud_top_shown = 0;
    for (r = 0; r < 3; r++) portrait_show[r] = -1;
}

/* the title card's and stage clear's state as at the boot */
static void title_reset(void)
{
    short r;
    title_ready = 0;
    title_on = clear_on = 0;
    title_left = 0;
    text_want = text_shown = text_next = 0;
    clear_text_want = clear_text_shown = 0;
    title_blink = -1;
    art_rows = title_rows;
    art_col0 = TITLE_COL0; art_cols = TITLE_COLS;
    card = &card1;
    for (r = 0; r < 10; r++) title_want[r] = title_shown[r] = 0;
    title_last_phase = panels_last_phase = AREA_STOPPED;
}


/* ---- the title and continue screens: tilemaps of their own ----
 * GFX RAM $920000-$92BFFF holds a scroll1, scroll2 and scroll3 tilemap for
 * these screens, so the game's (the HUD, the streamed area columns) stay as
 * they are under them; the layer order is the screen's (CPS-B layer control:
 * bits 6-13 the layers bottom to top, 0 sprites, 1-3 scroll1-3). */
#define SCR_SC1 0x920000UL
#define SCR_SC2 0x924000UL
#define SCR_SC3 0x928000UL
#define LAYERS_GAME 0x12ce                 /* scroll3, scroll2, sprites, scroll1 */
#define LAYERS_TITLE 0x1e0e                /* sprites, scroll2, scroll3, scroll1: FINAL FIGHT over the 2 */
#define LAYERS_CONT 0x18ce                 /* scroll3 (wall), sprites, scroll2 (water), scroll1 */
static void scr_put1(short row, short col, unsigned short code, unsigned short attr)
{
    volatile unsigned short *t = (volatile unsigned short *)(SCR_SC1 + (unsigned long)(row + (col << 5)) * 4);
    t[0] = code;
    t[1] = attr;
}
/* text in the shell's font at screen row, column (FF2's ASCII tiles, the copyright sign '#') */
static void scr_text(short row, short col, const char *t)
{
    for (; *t; t++, col++) {
        uint16_t code, attr;
        hud3_word_cell((uint16_t)(0x2800 | (uint8_t)*t), -1, -1, &code, &attr);
        if (*t == '#') code = TITLE2_COPY_CODE;
        else if (*t == ',') code = TITLE2_COMMA_CODE;
        scr_put1((short)(row + 2), (short)(col + 8), code, attr);
    }
}
static void scr_clear_row(short row, short col0, short n)
{
    short c;
    for (c = 0; c < n; c++) scr_put1((short)(row + 2), (short)(col0 + c + 8), 0x4bff, 0);
}
static __attribute__((noinline)) void scr_enter(unsigned short layers)
{
    bg_ready = 0;
    CPSA_Q(CPSA_SC1_BASE, SCR_SC1 >> 8);              /* shown from the next vblank, with the cells below */
    CPSA_Q(CPSA_SC2_BASE, SCR_SC2 >> 8);
    CPSA_Q(CPSA_SC3_BASE, SCR_SC3 >> 8);
    {                                                  /* only the cells the screens write (the boot cleared the rest) */
        short c;
        for (c = 8; c < 56; c++) {                     /* scroll1: screen rows 0-27, lines 0-15 black as in a game */
            volatile unsigned long *t = (volatile unsigned long *)(SCR_SC1 + (unsigned long)(2 + (c << 5)) * 4);
            fill_block(t, 0x4bffUL << 16, 28);
            t[0] = t[1] = (unsigned long)SC1_BLACK << 16;
        }
        for (c = 0; c < 24; c++)                       /* scroll2: the water's columns, rows 0-15 */
            fill_block((volatile void *)(SCR_SC2 + (unsigned long)c * 64), (unsigned long)BLANK_SC2 << 16, 16);
        for (c = 0; c < 16; c++)                       /* scroll3: the wall's and FINAL FIGHT's columns, rows 0-7 */
            fill_block((volatile void *)(SCR_SC3 + (unsigned long)c * 32), (unsigned long)BLANK_SC3 << 16, 8);
    }
    scr_sx2 = scr_sx3 = (unsigned short)-OBJ_X0;
    scr_sy2 = scr_sy3 = (unsigned short)-OBJ_Y0;
    scr_on = 1;
    CPSB_Q(CPSB_LAYER_CTRL, layers);
    pt_forget();
}
static void scr_leave(void)
{
    if (!scr_on) return;
    scr_on = 0;
    CPSA_Q(CPSA_SC1_BASE, SC1_RAM >> 8);
    CPSA_Q(CPSA_SC2_BASE, SC2_BLANK_RAM >> 8);
    CPSA_Q(CPSA_SC3_BASE, SC3_BLANK_RAM >> 8);
    bg_hidden = 1;
    CPSB_Q(CPSB_LAYER_CTRL, later_layers(LAYERS_GAME));
}
/* the sprite list the screens build: entries from the front */
static volatile unsigned short *scr_o;
static short scr_n;
static void spr_begin(void)
{
    scr_o = obj_take();
    PRES_LIST(scr_o);
    scr_n = 0;
}
static void spr_put(short x, short y, unsigned short code, unsigned short attr)
{
    if (scr_n >= 255) return;
    *scr_o++ = (unsigned short)(x + OBJ_X0); *scr_o++ = (unsigned short)(y + OBJ_Y0); *scr_o++ = code; *scr_o++ = attr;
    scr_n++;
}
static void spr_end(void)
{
    obj_end(scr_o);
    obj_ready = 1;
}
/* a sprite palette's 16 words into the sprite page */
static void spr_pal(short n, const unsigned short *w)
{
    short i;
    unsigned short *d = &pal_src[0][n * 16];
    for (i = 0; i < 16; i++) d[i] = w[i];
}

enum { SCR_NONE, SCR_ATTRACT, SCR_SELECT, SCR_GAME, SCR_DEMO, SCR_CONT, SCR_SCORES };
static short screen_mode;
static short game_running;
/* A screen's tilemaps, layers and palette are seen from the vblank after it writes them, its sprite list from the
 * vblank after that (the list's base is written at the first, the chips take the list at the second). So a switch
 * between the screens runs black until the new list is seen: the old screen black for a frame where the new one
 * writes cells into a tilemap shown (scores_wait, att_dark 3), the new screen built at level 0, lit with its second
 * list (scores_dark, att_dark 1; a screen's palette goes up with a list's base, a vblank before that list is seen) */
static short scores_dark, scores_wait, att_dark;
#ifndef AUTO_START
/* ---- the title (docs/re/title.md, option C) and the attract loop ----
 * The title: FF2's logo widened and centred, FINAL FIGHT on scroll3, the 2
 * and the flame 2 as sprites; after the boot and every other loop the
 * intro (title2_script: FF2's flame 2, its fade-in under the flames, the
 * crossfade, the slide with its bounce, the glint, a step per FF2 frame),
 * else the steady logo. ARCADE EDITION under it (FF2's stage-name font in
 * the logo's fire colours), INSERT COIN blinking as arcade Final Fight's
 * (25 frames on, 12 off), the copyright and the port's lines at the bottom
 * (lines 200, 208, always shown); once there are credits PUSH START and
 * CREDIT n (line 184), FREE PLAY in free play. The loop: CAPCOM and FF2's story (intro_frame), the title with the
 * flame 2's intro (FF2: after the story only), 10 s, a fade, the demo play
 * (DEMO_STEPS game steps of a recorded bot game replayed through the
 * engine, tools/convert/build_demo.py: two players, demo2, with the Players
 * DIP C5 Off; three, demo, with C5 On), a fade, the steady title 10 s, a
 * fade, CAPCOM again; the boot and a game's end start it at CAPCOM. A coin
 * leaves the story or the demo for the steady title; Start (the shell) the
 * select. */
enum { ATT_INTRO, ATT_HOLD, ATT_FADE, ATT_DEMO, ATT_DEMO_FADE, ATT_STORY, ATT_TABLE };
static __attribute__((noinline)) void scores_enter(short entry);   /* the score table / the initials entry */
static void scores_frame(unsigned long boot);
#define SCORES_TABLE_TIME 480                   /* frames the attract shows the table */
static short att_phase, att_loops;
static short att_after_demo;                /* the steady title after the demo: CAPCOM and the story next */
static unsigned short att_t;
static short title_key = -1;               /* the text drawn (message, credits, blink) */
static short title_ae;                     /* ARCADE EDITION and the TM drawn */
#define TITLE_HOLD 600                      /* frames the steady title stays before the demo */
#define ATT_FADE_TIME 16
#define TITLE_MSG_ROW 21                     /* line 168 */
#define TITLE_CREDIT_ROW 23                  /* line 184 */
#define TITLE_BOT_ROW 25                     /* lines 200, 208: the copyright and the port's line */
#define SPR_TWO_PAL 1                        /* the title's sprite palettes: the flame 0, the 2 1 */
static short title_shown_step = -1;

static void title_draw_logo(short step)
{
    const TitleStep *st = &title2_script[step < TITLE2_SCRIPT ? step : TITLE2_SCRIPT - 1];
    short i, x0 = TITLE2_X, ff_x = (short)(st->ff_x * 3 / 2);
    unsigned char two_pal = step < TITLE2_SCRIPT ? st->two_pal : TITLE2_STEADY_TWO_PAL;
    short flame = (short)(step < TITLE2_SCRIPT && st->cel != 255), behind = (short)(flame && st->behind);
    spr_begin();
    if (behind)                                  /* the dying flames: the 2 first in the list, in front */
        for (i = 0; i < TITLE2_TWO_PIECES; i++) spr_put((short)(x0 + title2_two[i].dx), title2_two[i].dy, title2_two[i].code, SPR_TWO_PAL);
    if (flame) {
        const TitlePiece *q = &title2_cel_piece[title2_cel_first[st->cel]], *e = &title2_cel_piece[title2_cel_first[st->cel + 1]];
        for (; q < e; q++) spr_put((short)(x0 + q->dx), q->dy, q->code, 0);
        spr_pal(0, title2_flame_pal[st->flame_pal]);
    }
    if (!behind)
        for (i = 0; i < TITLE2_TWO_PIECES; i++) spr_put((short)(x0 + title2_two[i].dx), title2_two[i].dy, title2_two[i].code, SPR_TWO_PAL);
    spr_pal(SPR_TWO_PAL, title2_two_pal[two_pal]);
    spr_end();
    pal_ver[0]++;
    scr_sx3 = (unsigned short)(-(x0 - ff_x) - OBJ_X0);
}
/* the coin message of the title and the demo: INSERT COIN, PUSH START with credits, FREE PLAY,
   shown 25 frames of every 37 (arcade Final Fight's blink) */
static const char *const coin_msg[] = { "INSERT COIN", "PUSH START", "FREE PLAY" };
static short coin_msg_index(void)
{
    int t = shell_panel_text(&sh, 0);
    return (short)(t == SHT_FREE_PLAY ? 2 : t == SHT_PUSH_START ? 1 : 0);
}
#define COIN_MSG_ON(boot) ((short)(((boot) % 37) < 25))
static void title_msg(unsigned long boot)
{
    short m = coin_msg_index();
    short on = COIN_MSG_ON(boot), steady = att_phase != ATT_INTRO, key;
    const char *const *msg = coin_msg;
    key = (short)(m | (sh.credits << 2) | (on << 6) | (steady << 7));
    if (key == title_key) return;
    if (steady && !title_ae) {               /* ARCADE EDITION and the TM with the text (FF2's TM, menu, copyright) */
        short c;
        title_ae = 1;
        for (c = 0; c < 14; c++) {
            char ch = TITLE2_AE_TEXT[c];
            short k = 0;
            if (ch == ' ') continue;
            while (TITLE2_AE_LETTERS[k] != ch) k++;
            scr_put1((short)(TITLE2_AE_Y / 8 + 2), (short)(TITLE2_AE_X / 8 + c + 8), title2_ae_code[2 * k], TITLE2_AE_PAL);
            scr_put1((short)(TITLE2_AE_Y / 8 + 3), (short)(TITLE2_AE_X / 8 + c + 8), title2_ae_code[2 * k + 1], TITLE2_AE_PAL + 1);
        }
        scr_put1(TITLE2_TM_Y / 8 + 2, (short)(TITLE2_TM_X / 8 + 8), TITLE2_TM_CODE0, 2);
        scr_put1(TITLE2_TM_Y / 8 + 2, (short)(TITLE2_TM_X / 8 + 9), TITLE2_TM_CODE1, 2);
        scr_text(TITLE_BOT_ROW, (short)((48 - 20) >> 1), "CAPCOM CO., LTD 1993");
        scr_text(TITLE_BOT_ROW + 1, (short)((48 - 22) >> 1), "CPS1 PORT BY AMMO 2026");
    }
    title_key = key;
    scr_clear_row(TITLE_MSG_ROW, 0, 48);
    scr_clear_row(TITLE_CREDIT_ROW, 0, 48);
    if (!steady) return;                     /* FF2: the text once the glint is done */
    if (on) scr_text(TITLE_MSG_ROW, (short)((48 - text_len(msg[m])) >> 1), msg[m]);
    if (!sh.dip.free_play && sh.credits) {
        char b[10] = "CREDIT 0";
        b[7] = (char)('0' + sh.credits);
        scr_text(TITLE_CREDIT_ROW, (short)((48 - 8) >> 1), b);
    }
}
/* the power-on disclaimer (not in the attract loop): before CAPCOM, on black, FF2's 8 x 8 ASCII font
 * with lowercase (the ending credits' glyphs, ending_code at character base 4) in their palette with the
 * letters orange (the navy edge kept), as scroll1 palette 26 (the intro text's, loaded again by the
 * story); DISC_TIME frames, or until a button, a Start or a coin. Left out of the check builds, whose
 * replays and scripts are keyed by the boot frame (kept in -DBOT_TAKEOVER, whose shell runs on the hardware's inputs) */
#if defined(ENDING_TEXT) && !defined(PRES_HASH) && (!defined(BOT) || defined(BOT_TAKEOVER)) && !defined(AUTO_START)
#define DISCLAIMER
#define DISC_TIME 480
#define DISC_PAL 26
static const struct { unsigned char row; char text[37]; } disc_lines[] = {
    { 5, "DISCLAIMER" },
    { 8, "This work is neither official" }, { 10, "nor licensed by CAPCOM." },
    { 13, "This is a free fan game." },
    { 16, "AMMO does not hold any copyright" }, { 18, "over the assets and the Final Fight" },
    { 20, "trademark, as these are all" }, { 22, "properties of CAPCOM." },
};
static short disc_t;                       /* frames shown; -1 gone */
static unsigned long disc_prev;            /* the buttons and starts held last frame */
static __attribute__((noinline)) void disc_enter(void)
{
    short i, k;
    const unsigned short *q = &ending_pal[2 * 16];  /* the credits' palette (FF2 BG3 palette 2) */
    screen_mode = SCR_NONE;
    hud_off();
    scr_enter(LAYERS_TITLE);
    spr_begin();
    spr_end();
    for (k = 0; k < 16; k++)                   /* the light letter pen orange, the edge and the rest as they are */
        pal_src[1][DISC_PAL * 16 + k] = (unsigned short)((q[k] >> 4 & 15) >= 12 ? 0xFF91 : q[k]);
    if (pal_words[1] < (DISC_PAL + 1) * 16) pal_words[1] = (DISC_PAL + 1) * 16;
    pal_ver[1]++;
    for (i = 0; i < (short)(sizeof disc_lines / sizeof disc_lines[0]); i++) {
        const char *s = disc_lines[i].text;
        short n = text_len(s), c0 = (short)((48 - n) >> 1);
        for (k = 0; k < n; k++)
            if (s[k] != ' ') scr_put1((short)(disc_lines[i].row + 2), (short)(c0 + k + 8), ending_code[1024 + (unsigned char)s[k]], DISC_PAL);
    }
    pal_level = 15;
}
/* one frame while it may show: 1 shown, 0 gone (the attract goes on) */
static int disc_frame(void)
{
    unsigned long held = (unsigned long)(f_p12 & ((HW_PAD_BUTTON1 | HW_PAD_BUTTON2) * 0x0101)) |
                         (unsigned long)(f_sys & (HW_SYS_START1 | HW_SYS_START2)) |
                         (unsigned long)(f_p3 & (HW_PAD_BUTTON1 | HW_PAD_BUTTON2 | HW_P3_START3)) << 16;
    unsigned long pressed = held & ~disc_prev;
    if (disc_t < 0) return 0;
    disc_prev = held;
    if (disc_t && (pressed || sh.credits || sh.mode != SHM_ATTRACT || disc_t >= DISC_TIME)) { disc_t = -1; return 0; }
    if (!disc_t) disc_enter();
    disc_t++;
    return 1;
}
#endif
static __attribute__((noinline)) void title_enter(short intro)
{
    short r, c;
    screen_mode = SCR_ATTRACT;
    eng_sound(0xF2);                                   /* music off (FF2 $80:A915 / $80:A91E send $F0; $F2 leaves a coin's effect playing) */
    area = 0;
    title_reset();
    hud_off();
    scr_enter(LAYERS_TITLE);
    for (r = 0; r < TITLE2_FF_H; r++)                  /* FINAL FIGHT: scroll3 blocks, palette 0 */
        for (c = 0; c < TITLE2_FF_W; c++) {
            volatile unsigned short *t = (volatile unsigned short *)(SCR_SC3 + (unsigned long)(TITLE2_FF_BX + c) * 32 +
                                                                   (unsigned long)((TITLE2_FF_BY + r) >> 3) * 0x800 + ((TITLE2_FF_BY + r) & 7) * 4);
            t[0] = title2_ff_code[r][c];
            t[1] = 0;
        }
    sprite_palettes();
    pal_source_n(3, title2_ff_pal, 0, (short)(sizeof title2_ff_pal / 32));   /* (its one palette: the rest 0, not the
                                                                                   ROM after it) */
    pal_level = 15;
    att_phase = intro ? ATT_INTRO : ATT_HOLD;
    att_t = 0;
    title_key = -1;
    title_ae = 0;
    title_shown_step = -1;
    title_draw_logo(intro ? 0 : TITLE2_SCRIPT);
}
/* the demo play: the recorded game's players and lives, the engine's start */
static __attribute__((noinline)) void game_enter(void);
static short demo_entering;                              /* game_enter for the demo: the recorded game's difficulty */
static __attribute__((noinline)) void demo_start(void)
{
    short k;
    const unsigned char *joined = demo_joined, *chr = demo_chr, *variant = demo_variant;
    unsigned char lives = DEMO_LIVES;
    demo_pads_of = demo_pad; demo_steps_of = DEMO_STEPS; demo_digest_of = DEMO_DIGEST;
#ifdef DEMO2_STEPS
    if (sh.dip.two_players) {
        joined = demo2_joined; chr = demo2_chr; variant = demo2_variant; lives = DEMO2_LIVES;
        demo_pads_of = demo2_pad; demo_steps_of = DEMO2_STEPS; demo_digest_of = DEMO2_DIGEST;
    }
#endif
    for (k = 0; k < 3; k++) {
        sg.joined[k] = joined[k];
        sg.chr[k] = chr[k];
        sg.variant[k] = variant[k];
        sg.lives[k] = lives;
        sg.pending[k] = 0;
    }
    sg.start = 1;                                       /* (shell_game_started clears it) */
    demo_entering = 1;
    game_enter();
    demo_entering = 0;
    eng_m4_off = 1;                                     /* the recording is FF2's rules with three players */
    game_running = 0;
    screen_mode = SCR_DEMO;
    demo_on = 1;
    demo_step = 0;
    att_phase = ATT_DEMO;
    att_t = 0;
}
static void demo_stop(void)
{
    demo_on = 0;
    eng_m4_off = 0;
    sg.start = 0;
    world.shell = 0;
}
static __attribute__((noinline)) void intro_enter(void);
static __attribute__((noinline)) void intro_leave(short cut);
static int intro_frame(void);
static int intro_cut_step(void);
/* one attract frame: 0 the title or the story, 3 a demo game step (its recorded pads), 1 the demo shown without one */
static __attribute__((noinline)) int attract_frame(unsigned long boot)
{
    short credited = (short)(sh.credits != 0);
    if (att_dark == 1) { att_dark = 0; pal_level = 15; }   /* the title lit with its second frame (title_enter: one list) */
    if (screen_mode == SCR_ATTRACT && att_phase == ATT_STORY) {
        if (!credited) {
            if (!intro_frame()) return 0;
            intro_leave(0);                            /* the story's end: the title with the flame 2's intro */
            title_enter(1);
            att_after_demo = 0;
        } else if (intro_cut_step()) return 0;              /* a coin: the story's cells blanked, black; */
        else title_enter(0);                           /* the steady title the next frame */
    }
    if (screen_mode == SCR_SCORES && att_phase == ATT_TABLE) {   /* the score table (a coin: the title) */
        if (att_dark == 3) { title_enter(0); pal_level = 0; att_dark = 1; return 0; }   /* the title, built black */
        if (credited || ++att_t >= SCORES_TABLE_TIME - 1) { pal_level = 0; att_dark = 3; }   /* the table black a frame */
        scores_frame(boot);
        return 0;
    }
    if (screen_mode == SCR_DEMO) {
        if (credited) { demo_stop(); title_enter(0); return 0; }
        if (att_phase == ATT_DEMO) {
            if (demo_step >= demo_steps_of) {
                STATS->demo_digest = world_digest(&world);
                STATS->demo_ok = (unsigned short)(STATS->demo_digest == demo_digest_of ? 1 : 2);
                att_phase = ATT_DEMO_FADE;
                att_t = 0;
                return 1;
            }
            {                                           /* the coin message on one line under the play */
                /* the title's message and blink, on scroll1 row 26, columns 26-36 (sc1_text adds 2
                   rows, 8 columns). Row 26 is also the lower half of the title card's name (rows
                   25-26): while the card or the stage clear is up the key holds one value, so the
                   cells are blanked once at its start (before a letter is typed) and not written
                   again until it is gone */
                short m = coin_msg_index();
                short key = (short)(title_on || clear_on ? -2 : (m << 1) | COIN_MSG_ON(boot));
                if (key != title_key) {
                    short c, n = (short)text_len(coin_msg[m]);
                    title_key = key;
                    for (c = 0; c < 11; c++) sc1_put(26, (short)(8 + 18 + c), 0x4bff, 0);
                    if (key >= 0 && (key & 1)) sc1_text(24, (short)(18 + ((11 - n) >> 1)), coin_msg[m]);
                }
            }
            return 3;
        }
        if (++att_t < ATT_FADE_TIME) { pal_level = (short)(15 - att_t); return 1; }
        demo_stop();
        att_loops++;
        scores_enter(0);                                /* the score table, the steady title, then CAPCOM */
        att_phase = ATT_TABLE;
        att_t = 0;
        att_after_demo = 1;
        return 0;
    }
    if (credited) {                                     /* coins: the steady title until Start */
        if (att_phase != ATT_HOLD) { att_phase = ATT_HOLD; title_key = -1; title_draw_logo(TITLE2_SCRIPT); }
        att_t = 0;
        pal_level = 15;
    }
    switch (att_phase) {
    case ATT_INTRO:
        if (att_t == TITLE2_SCRIPT - 78) eng_sound(0x46);   /* (sound: milestone 5) before the glint, $80:B848 */
        title_draw_logo((short)att_t);
        if (++att_t >= TITLE2_SCRIPT) { att_phase = ATT_HOLD; att_t = 0; }
        break;
    case ATT_HOLD:
        if (title_shown_step != TITLE2_SCRIPT) { title_shown_step = TITLE2_SCRIPT; title_draw_logo(TITLE2_SCRIPT); }
        if (++att_t >= TITLE_HOLD) { att_phase = ATT_FADE; att_t = 0; }
        break;
    case ATT_FADE:
        if (!att_after_demo) {                         /* FF2 cuts from its title to the demo's load, no fade: */
            if (!att_t++) { pal_level = 0; break; }    /* the title black first (its layers go a vblank or two */
            scr_leave();                               /* after the palette); the demo's start (its area switch the next frame) */
            demo_start();
            return 0;
        }
        /* black on the fade's last two frames, before intro_enter (FF2: its fade reaches 0 and holds two frames,
         * then the screen blanks before CAPCOM) */
        pal_level = (short)(att_t < ATT_FADE_TIME - 2 ? ATT_FADE_TIME - 2 - att_t : 0);
        if (++att_t >= ATT_FADE_TIME) { intro_enter(); return 0; }   /* after the demo: CAPCOM and the story */
        break;
    }
    title_msg(boot);
    return 0;
}

/* ---- the continue screen (docs/re/continue.md; shell_engine.c runs it) ----
 * The players shown left to right (ShellGame.cs_order): one, FF2's
 * one-player picture of that character; two, its two-player picture (the
 * left art of the first, the right art of the second, one character
 * twice included); three, layout A: left, right, left art edge to edge
 * with a waterfall over each join. Each figure, head and its palettes in
 * the player's colour set; the wall on scroll3, the water on scroll2 (in
 * front of the sprites: the crest opaque, the body under it every other
 * pixel, FF2 adds it at half), the waterfalls moving with it (their foot
 * CONTW_FOOT lines under its top line, behind the opaque crest), rising a
 * line every 10 frames while the count runs; the heads struggle with a frame
 * delay of the count (BCD) + 4 and play the relief animation on a
 * continue; CONTINUE nn / PLAYER SELECT n and the portrait per player,
 * CREDIT n (FREE PLAY) bottom right; nobody counting: grey (each colour
 * to (R + 2G + B) / 4 in 64 steps over 134 frames), GAME OVER, fade-out. */
#define CS_PIC_Y 32
#define CS_TEXT_ROW 2                       /* screen rows 2-3: lines 16-31 */
#define CS_WATER_START 164                  /* the water's top line when the count starts (FF2 BG2 at $FF60) */
#define CS_WATER_RISE 80                    /* lines it rises at most ($FFB0) */
#define CS_PAL_HEAD 24                      /* sprite palettes: figures 8 per slot, heads 24-26, waterfall 27, portraits 28-30 */
#define CS_PAL_FALL 27
#define CS_PAL_PORTRAIT 28
#define CS_PORT_DY 2                        /* PLAYER SELECT's portrait: lines under the picture's top (2 clear lines under the text's black cells, lines 16-31) */
/* the continue screen's state and the attract story's share their memory (never on screen together) */
typedef struct {
    unsigned short t;                    /* the FF2 frame drawn next (INTRO_T0 .. INTRO_T_END) */
    unsigned short ev;                   /* the next event (intro_ev) */
    unsigned short cel[3];               /* each sprite slot's cel (0xFFFF none): 0 the bars, 1 the circle, 2 the flames */
    unsigned short sc1_words;            /* pal_words[1] before the story's text palettes */
    unsigned short scene;                /* the scene (intro_scene_t0) */
    short cutting;                       /* a coin's cut: the regions blanked so far (1-3) */
} IntroState;
static union {
    IntroState i;
    struct {
    short n, art[3], x[3], player[3];
    short falls, fall_x[2];
    short cel[3], cel_t[3], cel_i[3], relief[3];
    short water, water_t, water_rows;
    short text_key[3], credit_key, over_drawn, grey;
    short fall_pal, fall_pal_t, t, count_was[3], text_col[3], grey_part, port_chr[3];
    unsigned char grey_l[16][16];        /* the grey step's component table: [component][grey] */
    } c;
} scr_u;

/* ---- FF2's CAPCOM logo and story in the attract (docs/re/intro.md) ----
 * tools/convert/build_intro.py turns FF2's frames 368-6611 into an event
 * script (intro_ev, by FF2 frame): brightness, layer order, rectangles of
 * cells written or blanked, cell patches (mouths), each layer's scroll,
 * palette loads (FF2's colour states through the CPS-1 fit), the photo's
 * sepia blend steps, BG3's text cells (mirrored: scroll1 rows r and r + 32),
 * sprite cels (the bars over the text's hidden lines, Maki's circle, the eye
 * flames) and sound calls. One FF2 frame a frame; the screens' own tilemaps. */
#define IN (scr_u.i)
static unsigned long intro_cell(short region, short c, short r)
{
    if (region == 1) return SCR_SC1 + ((unsigned long)(c & 63) << 7) + ((r & 31) << 2) + ((unsigned long)(r & 32) << 8);
    if (region == 2) return SCR_SC2 + ((unsigned long)(c & 63) << 6) + ((unsigned long)(r >> 4) << 12) + ((r & 15) << 2);
    return SCR_SC3 + ((unsigned long)(c & 63) << 5) + ((unsigned long)(r >> 3) << 11) + ((r & 7) << 2);
}
/* the ending's text layer (FF2's BG3 through $80:D0C8, eng_ending_text): each word's tile in the font
 * build_ending.py converted, unwidened, at scroll1 column ENDING_COL0 + BG3 column (FF2's 256 pixels
 * centred), rows r and r + 32 (scroll1's 512 lines repeat BG3's 256), in the screens' own tilemap
 * (SCR_SC1: the HUD's, its black rows and the clear text stay as they are for the next game);
 * scroll1's y from the text layer's (World.bg3_y) while the ending runs. BG3 palettes 2, 4, 7 and 3 (the credits, the typed text,
 * the 2x2-tile characters, the end words) take scroll1 palettes 16-19, the others 26-27 (the cards' and
 * the intro text's, which load theirs again when they show) */
#ifdef ENDING_TEXT
#define ENDING_COL0 16
static const unsigned char ending_slot[8] = { 26, 27, 16, 19, 17, 26, 27, 18 };
static void text_layer_on(void)       /* the screens' own tilemap, blank, shown instead of the HUD's */
{
    short p, k;
    fill_block((volatile void *)SCR_SC1, 0x4bffUL << 16, 4096);
    CPSA_Q(CPSA_SC1_BASE, SCR_SC1 >> 8);
    for (p = 0; p < 8; p++)
        for (k = 0; k < 16; k++) pal_src[1][ending_slot[p] * 16 + k] = ending_pal[p * 16 + k];
    if (pal_words[1] < 28 * 16) pal_words[1] = 28 * 16;
    pal_ver[1]++;
    ending_on = 1;
}
/* after the ending: the cells ending_text and port_line_frame can write (columns ENDING_COL0 to ENDING_COL0 + 31,
 * rows 0-63) blank again in the screens' scroll1 map; the screens after it (scr_enter, the initials, the table, the
 * story) write only their own cells, rows 2-29, and take the rest as blank, so the last words' copies in rows
 * 32-63 would show when the story scrolls scroll1 */
static __attribute__((noinline)) void ending_text_clear(void)
{
    fill_block((volatile void *)intro_cell(1, ENDING_COL0, 0), 0x4bffUL << 16, 32 * 32);
    fill_block((volatile void *)intro_cell(1, ENDING_COL0, 32), 0x4bffUL << 16, 32 * 32);
}
static void ending_text(uint16_t vram, uint16_t words, const uint16_t *tiles)
{
    uint16_t i;
    if (!ending_on) text_layer_on();
    for (i = 0; i < words; i++) {
        uint16_t v = (uint16_t)(vram + i), w = tiles[i], code = 0x4bff, attr = 0;
        unsigned long cell;
        short r, c;
        if (v < 0x4C00 || v >= 0x5000) continue;
        r = (short)((v >> 5) & 31);
        c = (short)(v & 31);
        if (ending_code[ending_font + (w & 0x3FF)]) {
            code = ending_code[ending_font + (w & 0x3FF)];
            attr = (uint16_t)(ending_slot[(w >> 10) & 7] | ((w >> 14) & 1) << 5 | ((w >> 15) & 1) << 6);
        }
        cell = ((unsigned long)code << 16) | attr;
        *(volatile unsigned long *)intro_cell(1, (short)(c + ENDING_COL0), r) = cell;
        *(volatile unsigned long *)intro_cell(1, (short)(c + ENDING_COL0), (short)(r + 32)) = cell;
    }
}
#ifdef ENDING_PICS
/* the ending's pictures (scenes $20 and $21, areas 32 and 33; build_ending_pics.py): FF2's BG1 on scroll2,
 * BG2 on scroll3, unwidened as the text (FF2's x 0 at screen x 64), in the screens' own tilemaps (rows
 * 0-15 of scroll2, 0-7 of scroll3), each 512-pixel map repeated across the tilemap as FF2's layers wrap;
 * scrolled from FF2's cameras by ending_scroll. FF2 clears the screen ($80:8FE4) at each scene's load and
 * before the credits: the pictures go then, and the next scene's load draws its own. */
static short endpic_on, endpic_drawn, endpic_s, endpic_dim = -1;
static void endpic_hide(void)
{
    if (!endpic_on) return;
    endpic_on = 0;
    CPSA_Q(CPSA_SC2_BASE, SC2_BLANK_RAM >> 8);
    CPSA_Q(CPSA_SC3_BASE, SC3_BLANK_RAM >> 8);
}
static void endpic_switch(short a)
{
    short s = (short)(a - 32), c, r;
#ifdef ENDPIC_SCENES
    for (s = 0; s < ENDPIC_SCENES && endpic_area[s] != a; s++) ;   /* the scene of the area (the harder endings' too) */
    if (world.lv.loop_phase != AREA_ENDING || s == ENDPIC_SCENES) return;
#else
    if (world.lv.loop_phase != AREA_ENDING || s < 0 || s > 1) return;
#endif
    CPSA_Q(CPSA_SC2_BASE, SCR_SC2 >> 8);              /* (a scene can follow the screen's clear in the same frame: */
    CPSA_Q(CPSA_SC3_BASE, SCR_SC3 >> 8);              /* the bases the vblank applies are the last asked for) */
#ifdef ENDPIC_SCENES
    {                                                  /* each map's rectangle of cells, repeated across the tilemap */
        const unsigned short *q2 = endpic_rect2[s], *q3 = endpic_rect3[s];
        const unsigned long *m2 = (const unsigned long *)endpic_cells2 + q2[4], *m3 = (const unsigned long *)endpic_cells3 + q3[4];
        unsigned long b2 = (unsigned long)ENDPIC_SC2_BLANK << 16, b3 = (unsigned long)ENDPIC_SC3_BLANK << 16;
        for (c = 0; c < 64; c++) {
            volatile unsigned long *t2 = (volatile unsigned long *)(SCR_SC2 + (unsigned long)c * 64);
            volatile unsigned long *t3 = (volatile unsigned long *)(SCR_SC3 + (unsigned long)c * 32);
            short c2 = (short)((c & 31) - q2[2]), c3 = (short)((c & 15) - q3[2]);
            for (r = 0; r < 16; r++)
                t2[r] = c2 >= 0 && c2 < (short)q2[3] && r >= (short)q2[0] && r < (short)(q2[0] + q2[1]) ? m2[(r - q2[0]) * q2[3] + c2] : b2;
            for (r = 0; r < 8; r++)
                t3[r] = c3 >= 0 && c3 < (short)q3[3] && r >= (short)q3[0] && r < (short)(q3[0] + q3[1]) ? m3[(r - q3[0]) * q3[3] + c3] : b3;
        }
        for (r = 0; r < (short)endpic_pals[s][0]; r++) pal_src[2][r] = endpic_palw[endpic_palat[s][0] + r];
        for (r = 0; r < (short)endpic_pals[s][1]; r++) pal_src[3][r] = endpic_palw[endpic_palat[s][1] + r];
    }
#else
    for (c = 0; c < 64; c++) {
        volatile unsigned long *t2 = (volatile unsigned long *)(SCR_SC2 + (unsigned long)c * 64);
        volatile unsigned long *t3 = (volatile unsigned long *)(SCR_SC3 + (unsigned long)c * 32);
        const unsigned long *m2 = (const unsigned long *)&endpic_sc2[s][(c & 31) * 2];
        const unsigned long *m3 = (const unsigned long *)&endpic_sc3[s][(c & 15) * 2];
        for (r = 0; r < 16; r++) t2[r] = m2[r * 32];
        for (r = 0; r < 8; r++) t3[r] = m3[r * 16];
    }
    for (r = 0; r < 512; r++) { pal_src[2][r] = endpic_pal2[s][r]; pal_src[3][r] = endpic_pal3[s][r]; }
#endif
    pal_words[2] = endpic_pals[s][0]; pal_words[3] = endpic_pals[s][1];
    pal_ver[2]++; pal_ver[3]++;
    CPSB_Q(CPSB_LAYER_CTRL, LAYERS_GAME);
    endpic_on = endpic_drawn = 1;
    endpic_s = s;
    endpic_dim = -1;
}
#ifdef ENDPIC_SCENES
/* scene $23 (area 35): FF2 darkens its BG2 (the letter, colours $60-$6F, scroll3 here) by the level
 * $201F (World.scratch_201f, $80:C780: 31 dark), then lifts it under the credits ($80:C926): each 4-bit
 * channel of the converted colours less the level / 2, as FF2's 5-bit channels less the level */
static void endpic_dim_frame(void)
{
    short l, i;
    if (endpic_area[endpic_s] != 35) return;
    l = (short)((world.scratch_201f & 0x1F) >> 1);
    if (l == endpic_dim) return;
    endpic_dim = l;
    for (i = 0; i < (short)endpic_pals[endpic_s][1]; i++) {
        unsigned short c = endpic_palw[endpic_palat[endpic_s][1] + i];
        short r = (short)((c >> 8 & 15) - l), g = (short)((c >> 4 & 15) - l), b = (short)((c & 15) - l);
        pal_src[3][i] = (unsigned short)((c & 0xF000) | (r > 0 ? r << 8 : 0) | (g > 0 ? g << 4 : 0) | (b > 0 ? b : 0));
    }
    pal_ver[3]++;
}
#endif
/* while shown: the layers at FF2's cameras; after the ending, the cells it wrote blanked (the title and
 * continue screens blank only the cells they use) */
static void endpic_scroll(void)
{
    if (endpic_on) {
#ifdef ENDPIC_SCENES
        endpic_dim_frame();
#endif
        CPSA_Q(CPSA_SC2_X, world.cam_x - 128); CPSA_Q(CPSA_SC2_Y, world.cam_y - OBJ_Y0);
        CPSA_Q(CPSA_SC3_X, world.lv.cam2_x - 128); CPSA_Q(CPSA_SC3_Y, world.lv.cam2_y - OBJ_Y0);
    }
    if (endpic_drawn && world.lv.loop_phase != AREA_ENDING) {
        endpic_hide();
        fill_block((volatile void *)SCR_SC2, (unsigned long)BLANK_SC2 << 16, 1024);
        fill_block((volatile void *)SCR_SC3, (unsigned long)BLANK_SC3 << 16, 512);
        endpic_drawn = 0;
    }
}
#else
static void endpic_scroll(void) { }
#endif
/* FF2 shows the credits on screen lines 16-207 only (its shots f307200-f308700: the text rows cut at
 * lines 16 and 207); its rows are written and overwritten in the lines hidden above and below. While the
 * credits' characters are BG3's (ending_font), scroll2 lies over scroll1 with an opaque black row of
 * 16 x 16 tiles over lines 0-15 and another over lines 208-223 (scroll2 y = -16: line L shows its y L) */
#if defined(ENDING_PICS) && defined(ENDPIC_SC2_SOLID)
#define LAYERS_CREDITS 0x24ce                    /* scroll3, sprites, scroll1, scroll2 */
#define LAYERS_MASKED 0x06ce                     /* scroll3, scroll2, scroll1, sprites */
static short credit_mask;
/* scroll2 rows 0 and 13 (lines 0-15, 208-223) opaque black in the screens' own scroll2 tilemap over scroll1
 * (on), or that tilemap blank again (off) */
static void mask_rows(short on)
{
    short c;
    fill_block((volatile void *)SCR_SC2, (unsigned long)BLANK_SC2 << 16, 1024);
    if (!on) return;
    for (c = 0; c < 64; c++) {                       /* rows 0 and 13: cell (row & 15) + (column << 4) */
        volatile unsigned long *t = (volatile unsigned long *)(SCR_SC2 + (unsigned long)c * 64);
        t[0] = ((unsigned long)ENDPIC_SC2_SOLID << 16) | 31;
        t[13] = ((unsigned long)ENDPIC_SC2_SOLID << 16) | 31;
    }
    pal_src[2][31 * 16] = 0;                         /* scroll2 palette 31's pen 0: black */
    if (pal_words[2] < 32 * 16) pal_words[2] = 32 * 16;
    pal_ver[2]++;
    CPSA_Q(CPSA_SC2_BASE, SCR_SC2 >> 8);
    CPSA_Q(CPSA_SC2_X, 0); CPSA_Q(CPSA_SC2_Y, 0x3F0);
    CPSB_Q(CPSB_LAYER_CTRL, LAYERS_CREDITS);
}
static void credits_mask(void)
{
    short want = world.lv.loop_phase == AREA_ENDING && ending_font == 1024 && !endpic_on && !port_line_on;   /* (not over
                                                     a picture, nor over the last screen's port line) */
#if defined(ENDPIC_SPR_SOLID) && defined(ENDPIC_SCENES)
    short sprites = (short)(world.lv.loop_phase == AREA_ENDING && ending_font == 1024 && endpic_on && endpic_area[endpic_s] == 35);
    if (sprites != endpic_mask) {                    /* over a picture (scene $23's credits): the sprite rows */
        endpic_mask = sprites;
        if (sprites) { pal_src[0][31 * 16] = 0; pal_ver[0]++; }
        CPSB_Q(CPSB_LAYER_CTRL, sprites ? LAYERS_MASKED : LAYERS_GAME);
    }
#endif
    if (want == credit_mask) return;
    credit_mask = want;
    mask_rows(want);
    if (!want) {
        CPSA_Q(CPSA_SC2_BASE, SC2_BLANK_RAM >> 8);
        CPSB_Q(CPSB_LAYER_CTRL, LAYERS_GAME);
    }
}
#else
static void credits_mask(void) { }
#endif
/* the port's line on the ending's last screen (every version), as on the title: FF2's ASCII font cream with
 * a navy edge (the credits' glyphs and palette, BG3 palette 2: the title's colours), centred on scroll1 row 26
 * of the text layer's map (BG3 row 26: lines 207-208 at the last screens' text scroll 0 / -1, under the
 * figures and the words) */
#define PORT_LINE "CPS1 PORT BY AMMO 2026"
static void port_line_frame(void)
{
    short want = (short)ending_last_screen(&world), i;
    if (want == port_line_on) return;
    port_line_on = want;
    for (i = 0; i < (short)(sizeof PORT_LINE - 1); i++) {
        uint16_t code = 0x4bff, attr = 0;
        unsigned long cell;
        if (want && PORT_LINE[i] != ' ') { code = ending_code[1024 + (uint8_t)PORT_LINE[i]]; attr = ending_slot[2]; }
        cell = ((unsigned long)code << 16) | attr;
        *(volatile unsigned long *)intro_cell(1, (short)(8 + 13 + i), 26) = cell;
        *(volatile unsigned long *)intro_cell(1, (short)(8 + 13 + i), 26 + 32) = cell;
    }
}
/* the step that ends the ending (game_step's result 4): the text layer off and cleared, and no sprites in this step's
 * list (FF2's screen is off; the players and figures, built again once the phase left AREA_ENDING, would show under
 * the next screen's palette) */
static __attribute__((noinline)) void ending_leave(void)
{
    ending_on = 0;
    list_blank = 1;
    ending_text_clear();
    CPSA_Q(CPSA_SC1_Y, 0);
    CPSA_Q(CPSA_SC1_BASE, SC1_RAM >> 8);
}
/* after a game step: scroll1's y follows the text layer while the ending runs, 0 (the HUD's) after it */
static void ending_scroll(void)
{
    endpic_scroll();
    credits_mask();
    if (world.lv.loop_phase == AREA_ENDING || port_line_on) port_line_frame();
    if (world.lv.loop_phase == AREA_ENDING) CPSA_Q(CPSA_SC1_Y, (world.bg3_y - 15) & 0x1FF);
    else if (ending_on && !scene_on) ending_leave();
}
/* ---- the scene between stages ($80:D160, AREA_SCENE: ending.c scene_*) ----
 * FF2's story over black on lines 16-207 (its shots of segment 1, f110556-f110989): BG3's text through the
 * ending's text layer (ending_text: the 8 x 16 font, BG3 palette 4 as scroll1 palette 17) on the screens' own
 * scroll1 tilemap, scroll1's y from World.bg3_y; with ENDPIC_SC2_SOLID an opaque black scroll2 row over lines
 * 0-15 and 208-223 above scroll1 (as the credits'); scroll3 blank, no sprites (the main loop), no streaming of
 * the area's layers (bg_ready 0). Set up after the scene's first step (shown black) and put back a step after
 * its last (the next area's load, black): the screens' tilemaps blank again, the next area's layer order, the
 * HUD's scroll1 */
#if __has_include("scenefig_assets.h")
#include "scenefig_assets.h"
/* The port's picture for a scene (not FF2's: FF2 shows the text on black): the characters in the game's own
 * frames, composed by tools/convert/build_scene_figs.py into a scroll3 picture on the screens' own scroll3
 * tilemap (scroll3 lies under scroll1 in LAYERS_CREDITS: the text rolls up over it), its palettes scroll3's
 * 0..npal-1. Such a scene runs: the figures fade in from black (SFIG_FADE frames, held before the text's
 * first step: the screen lit, no text yet), the text as FF2's, and once its last real line has left the top
 * the figures fade out and the scene ends (FF2's blank lines after it cut short); Start does not skip it.
 * The fades step the palettes' colours (pal_build's tables: round(n * b / 15)) by pal_poke, no page rebuild; the
 * text's palette is FF2's. The next area's load puts its own scroll3 palettes and base back (area_switch). */
#define SFIG_FADE 31                             /* level 0 to 15, a level every 2 frames */
static const SceneFig *sfig;                     /* the scene's figures (0: none) */
static short sfig_in, sfig_out, sfig_level;     /* frames of the fade in / out so far (-1: not begun), the level */
static unsigned short sfig_gone;                 /* BG3 y steps from the first line's read to the last real line's
                                                    leaving the top: 16 per entry, then 208 (its 16 lines up through
                                                    lines 207-16 and 15-0, $80:D23B's rows two a line from row 0) */
static unsigned char sfig_hold;                  /* the fade-in's hold is set */
static const SceneFig *sfig_of(unsigned char area)
{
    short i;
    for (i = 0; i < SCENEFIG_N; i++) if (scenefig[i].area == area) return &scenefig[i];
    return 0;
}
static void sfig_set(short level)
{
    short i;
    if (level == sfig_level) return;
    sfig_level = level;
    for (i = 0; i < sfig->npal * 16; i++) {
        unsigned short w = sfig->pal[i], v = (unsigned short)((pal_th[level][w >> 8] << 8) | pal_tl[level][w & 0xFF]);
        if (pal_src[3][i] != v) pal_poke(3, (unsigned short)i, v);
    }
}
static void scene_figs_on(void)
{
    short r, c, k, last = 0;
    unsigned short line;
    sfig = sfig_of(world.adc6);
    if (!sfig) return;
    for (k = 0; (line = data16((world.adc6 == 2 ? 0x83E36Au : 0x83E4C2u) + 2u * k)) != 0xFFFF; k++)   /* (scenery.c
                                                    text_update's table) the last real line, $0994 a blank one */
        if (line != 0x0994) last = k;
    sfig_gone = (unsigned short)(16 * last + 208);
    sfig_in = sfig_out = -1;
    sfig_hold = 0;
    fill_block((volatile void *)SCR_SC3, (unsigned long)BLANK_SC3 << 16, 512);   /* rows 0-7 of every column */
    for (r = 0; r < sfig->rows; r++)
        for (c = 0; c < sfig->cols; c++) {
            unsigned long v = sfig->cells[r * sfig->cols + c];
            if (v) *(volatile unsigned long *)(SCR_SC3 + ((unsigned long)c << 5) + (r << 2)) = v;
        }
    if (pal_words[3] < sfig->npal * 16) { pal_words[3] = (unsigned short)(sfig->npal * 16); pal_ver[3]++; }
    sfig_level = -1;
    sfig_set(0);
    CPSA_Q(CPSA_SC3_BASE, SCR_SC3 >> 8);
    CPSA_Q(CPSA_SC3_X, -OBJ_X0 - sfig->x0);     /* tilemap x = screen x + scroll + 64, y = line + scroll + 16 */
    CPSA_Q(CPSA_SC3_Y, -OBJ_Y0 - sfig->y0);
}
/* after a step of the scene: the step that lit the screen (text_update's sub 0) starts the fade-in's hold;
 * from the last real line's leaving the top the fade-out, a level every 2 steps */
static void scene_figs_step(void)
{
    if (!sfig || (world.brightness & 0x80) || !(world.brightness & 15) || scene_text_done(&world)) return;
    if (!sfig_hold) { sfig_hold = 1; sfig_in = 0; load_hold = SFIG_FADE; return; }
    if (sfig_out < 0 && (unsigned short)((world.bg3_y - 0x7F2F) & 0x7FFF) >= sfig_gone)   /* (BG3 y: $80:D23B's count / 2, 15 bits) */
        sfig_out = 0;
    if (sfig_out >= 0 && sfig_out < SFIG_FADE) { sfig_out++; sfig_set((short)((SFIG_FADE - sfig_out) >> 1)); }
}
/* a held frame of the scene (no game step): the fade-in, a level every 2 frames */
static void scene_figs_frame(void)
{
    if (!sfig || sfig_in < 0 || sfig_in >= SFIG_FADE) return;
    sfig_in++;
    sfig_set((short)(sfig_in >> 1));
}
/* the scene's end once the figures are black (the engine's Start exit, $80:D1A3: scene_finish follows) */
static uint8_t scene_figs_end(void)
{
    return (uint8_t)(sfig && sfig_out >= SFIG_FADE);
}
static void scene_figs_off(void)
{
    if (!sfig) return;
    fill_block((volatile void *)SCR_SC3, (unsigned long)BLANK_SC3 << 16, 512);
    sfig = 0;
}
#define SFIG_SCENE(a) (sfig_of(a) != 0)
#else
static void scene_figs_on(void) { }
static void scene_figs_step(void) { }
static void scene_figs_frame(void) { }
static uint8_t scene_figs_end(void) { return 0; }
static void scene_figs_off(void) { }
#define SFIG_SCENE(a) 0
#endif
static unsigned char scene_starts;               /* the Start buttons down at the scene's last step (scene_start_edge) */
static unsigned char starts_down(void)
{
    return (unsigned char)((f_sys & HW_SYS_START1 ? 1 : 0) | (f_sys & HW_SYS_START2 ? 2 : 0) | (f_p3 & HW_P3_START3 ? 4 : 0));
}
/* before a step of the scene: 1 when a Start went down since its last step (any player's; FF2: pads 1 and 2);
 * a scene with figures takes no Start (it plays through) and ends after their fade-out (scene_figs_end) */
static __attribute__((noinline)) uint8_t scene_start_edge(void)
{
    unsigned char st = starts_down(), was = scene_starts;
    scene_starts = st;
    if (SFIG_SCENE(world.adc6)) return scene_figs_end();
    return (uint8_t)((st & ~was) != 0);
}
static __attribute__((noinline)) void scene_draw(void)
{
    if (world.lv.loop_phase == AREA_SCENE) {
        if (!scene_on) {
            scene_on = 1;
            list_blank = 1;
            load_hold = SCENE_HOLD;
            scene_starts = starts_down();            /* (a Start held from before is no press) */
            bg_ready = 0;
            CPSA_Q(CPSA_SC3_BASE, SC3_BLANK_RAM >> 8);
            CPSA_Q(CPSA_SC2_BASE, SC2_BLANK_RAM >> 8);
            ending_font = 0;                         /* BG3's characters from base 2 ($80:D160's $210C) */
            text_layer_on();
#if defined(ENDING_PICS) && defined(ENDPIC_SC2_SOLID)
            mask_rows(1);
#endif
            scene_figs_on();
        } else
            scene_figs_step();
        CPSA_Q(CPSA_SC1_Y, (world.bg3_y - 15) & 0x1FF);
        return;
    }
    if (!scene_on) return;
    if (scene_on == 1) { scene_on = 2; return; }    /* the loop's last step: its frame and the next are black */
    scene_on = 0;
    list_blank = 0;
    scene_figs_off();
#if defined(ENDING_PICS) && defined(ENDPIC_SC2_SOLID)
    mask_rows(0);
#endif
    CPSB_Q(CPSB_LAYER_CTRL, later_layers(LAYERS_GAME));   /* (area_switch left it to this) */
    fill_block((volatile void *)SCR_SC1, 0x4bffUL << 16, 4096);
    ending_on = 0;
    CPSA_Q(CPSA_SC1_Y, 0);
    CPSA_Q(CPSA_SC1_BASE, SC1_RAM >> 8);
}
#else
static void ending_scroll(void) { }
static void scene_draw(void) { }
static void scene_figs_frame(void) { }
static uint8_t scene_start_edge(void) { return 0; }
#endif
static void intro_put(const IntroRect *q)
{
    static const unsigned short blank[4] = { 0, 0x4bff, 0x3fff, 0x0bff };
    static const unsigned char run[4] = { 0, 31, 15, 7 };   /* rows a tilemap block holds, less one */
    short c, r, m = run[q->region];
    const ulong_alias *src = q->first == 0xFFFF ? 0 : (const ulong_alias *)&intro_cells[2 * (unsigned long)q->first];
    unsigned long b = (unsigned long)blank[q->region] << 16;
    for (c = q->col; c < q->col + q->w; c++) {
        volatile unsigned long *t = 0;
        for (r = q->row; r < q->row + q->h; r++) {
            if (!t || !(r & m)) t = (volatile unsigned long *)intro_cell(q->region, c, r);
            *t++ = src ? *src++ : b;
        }
    }
}
static void intro_pal_words(short page, short slot, const unsigned short *w)
{
    short i;
    unsigned short *d = &pal_src[page][slot * 16];
    for (i = 0; i < 16; i++) d[i] = w[i];
    if (pal_words[page] < (slot + 1) * 16) pal_words[page] = (unsigned short)((slot + 1) * 16);
    pal_ver[page]++;
}
/* B's photo: each palette's colours k / 16 of the way to its sepia colours
 * (intro_mix[k][x << 4 | y] = (x (16 - k) + y k) / 16, constant tables in ROM) */
#define MIX1(k, i) (unsigned char)(((((i) >> 4) * (16 - (k)) + ((i) & 15) * (k)) >> 4))
#define MIX_ROW(k) { PAL_R16(MIX1_, k, 0), PAL_R16(MIX1_, k, 1), PAL_R16(MIX1_, k, 2), PAL_R16(MIX1_, k, 3), \
    PAL_R16(MIX1_, k, 4), PAL_R16(MIX1_, k, 5), PAL_R16(MIX1_, k, 6), PAL_R16(MIX1_, k, 7), PAL_R16(MIX1_, k, 8), \
    PAL_R16(MIX1_, k, 9), PAL_R16(MIX1_, k, 10), PAL_R16(MIX1_, k, 11), PAL_R16(MIX1_, k, 12), PAL_R16(MIX1_, k, 13), \
    PAL_R16(MIX1_, k, 14), PAL_R16(MIX1_, k, 15) }
#define MIX1_(k, i) MIX1(k, i)
static const unsigned char intro_mix[17][256] = { MIX_ROW(0), MIX_ROW(1), MIX_ROW(2), MIX_ROW(3), MIX_ROW(4), MIX_ROW(5),
    MIX_ROW(6), MIX_ROW(7), MIX_ROW(8), MIX_ROW(9), MIX_ROW(10), MIX_ROW(11), MIX_ROW(12), MIX_ROW(13), MIX_ROW(14),
    MIX_ROW(15), MIX_ROW(16) };
static void intro_blend(const IntroSepia *q, short k)
{
    short i;
    const unsigned short *a = intro_pal[q->colour], *b = intro_pal[q->sepia];
    const unsigned char *t = intro_mix[k];
    unsigned short *d = &pal_src[q->page][q->slot * 16];
    for (i = (short)(q->n * 16); i > 0; i--) {             /* the photo's palettes are consecutive in intro_pal */
        unsigned short x = *a++, y = *b++;
        *d++ = (x | y) ? (unsigned short)(0xF000 | (t[((x >> 4) & 0xF0) | ((y >> 8) & 15)] << 8) |
                                          (t[(x & 0xF0) | ((y >> 4) & 15)] << 4) | t[((x << 4) & 0xF0) | (y & 15)]) : 0;
    }
    pal_ver[q->page]++;
}
static void intro_sprites(void)
{
    short k;
    spr_begin();
    for (k = 0; k < 3; k++) {
        const IntroPiece *q, *e;
        if (IN.cel[k] == 0xFFFF) continue;
        q = &intro_piece[intro_cel_first[IN.cel[k]]];
        e = &intro_piece[intro_cel_first[IN.cel[k] + 1]];
        for (; q < e; q++) spr_put(q->x, q->y, q->code, q->attr);
    }
    spr_end();
}
static void intro_pal_clear(short page)
{
    fill_block(pal_src[page], 0, 256);
    pal_words[page] = 0;
    pal_ver[page]++;
}
static __attribute__((noinline)) void intro_enter(void)
{
    short c;
    list_blank = 0;                                    /* (after the ending's last step) */
    screen_mode = SCR_ATTRACT;
    att_phase = ATT_STORY;
    snd_music(0);                                      /* the CAPCOM logo's music: $80:BA2F, upload $10 (song block 0), FF2 frame 367 */
    area = 0;
    title_reset();
    hud_off();
    scr_enter(LAYERS_TITLE);
    for (c = 8; c < 56; c++)                           /* scroll1 rows 2-3 (scr_enter's black lines): the text scrolls over them */
        *(volatile unsigned long *)(SCR_SC1 + (unsigned long)(2 + (c << 5)) * 4) =
        *(volatile unsigned long *)(SCR_SC1 + (unsigned long)(3 + (c << 5)) * 4) = 0x4bffUL << 16;
    scr_sy1 = 0;
    intro_pal_clear(0);
    intro_pal_clear(2);
    intro_pal_clear(3);
    for (c = 0; c < 2; c++) {                          /* those pages black in both palette sets too: pal_build writes only
                                                          pal_words (0 now), and the set flipped to with the first list
                                                          would show the title's colours of two frames before */
        fill_block((volatile void *)pal_set_ram[c], 0, 256);
        fill_block((volatile void *)(pal_set_ram[c] + 0x800), 0, 512);
    }
    IN.sc1_words = pal_words[1];
    IN.t = INTRO_T0;
    IN.ev = 0;
    IN.cel[0] = IN.cel[1] = IN.cel[2] = 0xFFFF;
    IN.scene = 0;
    IN.cutting = 0;
    intro_sprites();
    pal_level = 0;
}
/* a cut: every cell the scene wrote blanked (intro_cut), in one region (1-3) or all (0);
 * in a scene's first three frames the previous scene's too (its clears run over them) */
static void intro_cut_rects(short region)
{
    unsigned short i;
    short k = (short)IN.scene;
    if (k && IN.t < intro_scene_t0[k] + 3) k--;
    for (; k <= (short)IN.scene; k++)
        for (i = intro_cut_first[k]; i < intro_cut_first[k + 1]; i++)
            if (!region || intro_rect[intro_cut[i]].region == region) intro_put(&intro_rect[intro_cut[i]]);
}
/* the story's end (its script blanked its cells) or a cut (cut: the cells blanked
 * unless intro_cut_step did); scroll1's y, the text palettes and the pages back */
static __attribute__((noinline)) void intro_leave(short cut)
{
    short k;
    if (cut && !IN.cutting) intro_cut_rects(0);
    scr_sy1 = 0;
    CPSA_Q(CPSA_SC1_Y, 0);
    for (k = INTRO_SC1_PAL0 * 16; k < INTRO_SC1_PAL_END * 16; k++) pal_src[1][k] = 0;
    pal_words[1] = IN.sc1_words;
    pal_ver[1]++;
    intro_pal_clear(2);
    if (cut) sprite_palettes();
    STATS->intro_frame = 0;
}
/* a coin during the story: three black frames blanking its cells (scroll1, scroll2,
 * scroll3: 1), then (0) the title */
static int intro_cut_step(void)
{
    if (IN.t == 0xFFFF) return 0;
    pal_level = 0;
    intro_cut_rects(++IN.cutting);
    if (IN.cutting < 3) return 1;
    intro_leave(1);
    IN.t = 0xFFFF;
    return 1;
}
#define INTRO_T_SONG18 2676                    /* FF2 frame of the story's second music start ($80:AF2A) */
/* one frame of the story: its events, then the next FF2 frame; 1 once it has ended */
static int intro_frame(void)
{
    
    STATS->intro_frame = IN.t;
    while (IN.ev < INTRO_EVS && intro_ev[IN.ev].t == IN.t) {
        const IntroEv *e = &intro_ev[IN.ev++];
        switch (e->op) {
        case IOP_END: return 1;
        case IOP_BRIGHT: pal_level = e->a; break;
        case IOP_LAYERS: CPSB_Q(CPSB_LAYER_CTRL, e->b); break;
        case IOP_RECT: intro_put(&intro_rect[e->b]); break;
        case IOP_PATCH: {
            const IntroCell *q = &intro_patch[intro_patch_first[e->b]], *z = &intro_patch[intro_patch_first[e->b + 1]];
            for (; q < z; q++) {
                volatile unsigned short *t = (volatile unsigned short *)intro_cell(q->region, q->col, q->row);
                t[0] = q->code; t[1] = q->attr;
            }
            break;
        }
        case IOP_SX:
            if (e->a == 2) scr_sx2 = e->b; else if (e->a == 3) scr_sx3 = e->b;
            break;
        case IOP_SY:
            if (e->a == 1) scr_sy1 = e->b; else if (e->a == 2) scr_sy2 = e->b; else scr_sy3 = e->b;
            break;
        case IOP_PAL: intro_pal_words((short)(e->a >> 5), (short)(e->a & 31), intro_pal[e->b]); break;
        case IOP_SEPIA: intro_blend(&intro_sepia[e->b], e->a); break;
        case IOP_TEXT: {
            const IntroText *q = &intro_text[e->b], *z = q + e->a;
            for (; q < z; q++) {
                unsigned long w = ((unsigned long)q->code << 16) | q->attr;
                *(volatile unsigned long *)intro_cell(1, (short)(q->col + INTRO_TEXT_COL0), q->row) = w;
                *(volatile unsigned long *)intro_cell(1, (short)(q->col + INTRO_TEXT_COL0), (short)(q->row + 32)) = w;
            }
            break;
        }
        case IOP_SPR: IN.cel[e->a] = e->b; break;
        case IOP_SOUND: if (e->a == 0x19) snd_music(9); else if (e->a != 0x25) eng_sound(e->a); break;   /* FF2's calls; C's thunder on each flash; $19 the music ($80:ABBE: upload $19, song block 9), $25 a voice-set upload ($80:AE1D), no sound */
        case IOP_SCENE: STATS->intro_scene = IN.scene = e->a; break;
        }
    }
    if (IN.t == INTRO_T_SONG18)
        snd_music(18);                                 /* scene D's music: FF2's $80:AF2A uploads $22 (song block 18) at frame 2676; it plays on to the title's $F2 */
    intro_sprites();                                   /* every frame: the vblank latches the palette set with a new sprite list */
    IN.t++;
    return 0;
}
static unsigned char bcd_of(unsigned char n) { return (unsigned char)(((n / 10) << 4) | (n % 10)); }
/* the screen's palettes in the sprite, scroll2 and scroll3 pages; grey 1-64: each
 * colour that far (of 64) to (R + 2G + B) / 4 ($80:E7A8) */
#define CS_SPR_WORDS ((CS_PAL_PORTRAIT + 3) * 16)
/* the screen's palettes in the sprite, scroll2 and scroll3 pages; grey 1-64: each
 * colour that far (of 64) to (R + 2G + B) / 4 ($80:E7A8), in two halves on two frames
 * (part 0: the sources and the sprite page's first 256 words, part 1: the rest and the
 * pages taken); part -1: all at once */
static void cs_grey_words(unsigned short *q, short n)
{
    for (; n > 0; n--, q++) {
        unsigned short w = *q;
        short r = (short)((w >> 8) & 15), g = (short)((w >> 4) & 15), b = (short)(w & 15), y;
        if (!w) continue;
        y = (short)((r + 2 * g + b) >> 2);
        *q = (unsigned short)((w & 0xF000) | (scr_u.c.grey_l[r][y] << 8) | (scr_u.c.grey_l[g][y] << 4) | scr_u.c.grey_l[b][y]);
    }
}
static void cs_palettes(short grey, short part)
{
    short k, i, c, y;
    if (part <= 0) {
        for (k = 0; k < scr_u.c.n; k++) {
            short pl = scr_u.c.player[k], a = scr_u.c.art[k];
            for (i = 0; i < CONT_ART_PALS * 16; i++) pal_src[0][k * 8 * 16 + i] = cont_art_pal[a][sg.variant[pl]][i];
            spr_pal((short)(CS_PAL_HEAD + k), cont_head_pal[sg.chr[pl]][sg.variant[pl]]);
            spr_pal((short)(CS_PAL_PORTRAIT + k), cont_portrait_pal[sh.p[pl].sel.chr]);
        }
        spr_pal(CS_PAL_FALL, cont_fall_pal[scr_u.c.fall_pal]);
        for (i = 0; i < 16; i++) pal_src[2][i] = contw_water_pal[i];
        for (i = 0; i < CONT_WALL_PALS * 16; i++) pal_src[3][i] = cont_wall_pal[i];
        if (grey) {
            for (c = 0; c < 16; c++)
                for (y = 0; y < 16; y++) scr_u.c.grey_l[c][y] = (unsigned char)(c + (((y - c) * grey) >> 6));
            cs_grey_words(pal_src[0], part < 0 ? CS_SPR_WORDS : 256);
        }
        if (part == 0) return;
    }
    if (grey) {
        if (part > 0) cs_grey_words(&pal_src[0][256], CS_SPR_WORDS - 256);
        cs_grey_words(pal_src[2], 16);
        cs_grey_words(pal_src[3], CONT_WALL_PALS * 16);
    }
    pal_words[0] = CS_SPR_WORDS; pal_words[2] = 16; pal_words[3] = (unsigned short)(CONT_WALL_PALS * 16);
    pal_ver[0]++; pal_ver[2]++; pal_ver[3]++;
}
static void cs_water_rows(void)
{
    short rows = (short)((176 - (CS_WATER_START - scr_u.c.water) + 15) >> 4), r, c, w = scr_u.c.n == 3 ? 23 : CONT_WATER_W;
    if (rows < 1) rows = 1;
    if (rows > CONT_WATER_H) rows = CONT_WATER_H;
    if (rows == scr_u.c.water_rows) return;
    for (r = 0; r < CONT_WATER_H; r++)
        for (c = 0; c < w; c++) {
            volatile unsigned short *t = (volatile unsigned short *)(SCR_SC2 + (unsigned long)c * 64 + (r & 15) * 4);
            t[0] = r >= rows ? BLANK_SC2 : c == 22 ? contw_water_end[r]   /* 3 players: to the wall's end */
                 : contw_water_code[r * CONT_WATER_W + c % CONT_WATER_W];
            t[1] = 0;
        }
    scr_u.c.water_rows = rows;
}
static __attribute__((noinline)) void cont_enter(void)
{
    short k, r, c, k3;
    screen_mode = SCR_CONT;
    memset(&scr_u.c, 0, sizeof scr_u.c);
    scr_u.c.n = sg.cs_n;
    for (k = 0; k < scr_u.c.n; k++) scr_u.c.player[k] = sg.cs_order[k];
    if (scr_u.c.n == 1) {
        scr_u.c.art[0] = (short)(6 + sg.chr[scr_u.c.player[0]]); scr_u.c.x[0] = 72;
        scr_u.c.falls = 2; scr_u.c.fall_x[0] = 84; scr_u.c.fall_x[1] = 252;
    } else if (scr_u.c.n == 2) {
        scr_u.c.art[0] = (short)(sg.chr[scr_u.c.player[0]] * 2); scr_u.c.x[0] = 72;
        scr_u.c.art[1] = (short)(sg.chr[scr_u.c.player[1]] * 2 + 1); scr_u.c.x[1] = 192;
        scr_u.c.falls = 1; scr_u.c.fall_x[0] = 168;
    } else {
        for (k = 0; k < 3; k++) { scr_u.c.art[k] = (short)(sg.chr[scr_u.c.player[k]] * 2 + (k == 1)); scr_u.c.x[k] = (short)(12 + 120 * k); }
        scr_u.c.falls = 2; scr_u.c.fall_x[0] = 108; scr_u.c.fall_x[1] = 228;
    }
    for (k = 0; k < 3; k++) { scr_u.c.text_key[k] = -1; scr_u.c.cel_t[k] = 20; scr_u.c.count_was[k] = 99; scr_u.c.port_chr[k] = -1; }
    scr_u.c.credit_key = -1;
    scr_u.c.water_rows = -1;
    hud_off();
    title_reset();
    scr_enter(LAYERS_CONT);
    k3 = scr_u.c.n == 3;
    for (r = 0; r < 4; r++)                             /* the wall: scroll3 blocks from tilemap x 0 */
        for (c = 0; c < 12; c++) {
            volatile unsigned short *t = (volatile unsigned short *)(SCR_SC3 + (unsigned long)c * 32 + (unsigned long)((r + 1) >> 3) * 0x800 + ((r + 1) & 7) * 4);
            t[0] = cont_wall_code[k3][r][c];
            t[1] = cont_wall_attr[k3][r][c];
        }
    scr_sx3 = (unsigned short)(-(scr_u.c.n == 3 ? 12 : 72) - OBJ_X0);
    scr_sy3 = (unsigned short)(32 - CS_PIC_Y - OBJ_Y0);
    scr_sx2 = (unsigned short)(-(scr_u.c.n == 3 ? 12 : 72) - OBJ_X0);
    for (r = 20; r < 28; r++)                           /* lines 160-223 black (the water's rows below the picture) */
        for (c = 0; c < 48; c++) scr_put1((short)(r + 2), (short)(c + 8), SC1_BLACK, 0);
    cs_water_rows();
    scr_sy2 = (unsigned short)(-CS_WATER_START - OBJ_Y0);
    cs_palettes(0, -1);
    pal_level = 0;                                      /* black until it comes on (FF2: 28 frames) */
}
static void cs_leave(void)
{
    scr_leave();
    sprite_palettes();
    pt_forget();
}
/* after the continue in place (no area switch: the area's tilemaps stayed under the
 * screen's): the layers' palettes from the area's sources again (the screen wrote pages 2-3) in
 * colour state 0, from which layer_state_frame moves to the state wanted, and the streaming on */
static __attribute__((noinline)) void cont_resume_area(void)
{
    if (!area) return;
    pal_source_ix(2, area->pal_sc2, later_pal_ix(0));
    win_half[0] = 0; win_half[1] = 1;
    pal_source_ix(3, area->pal_sc3, later_pal_ix(1));
    layer_state = 0;
    layer_cyc = 0;
    n_cyc_pens = -1;
    layer_cam = 0;
    state_want = -1;
    bg_ready = 1;
}
static void cs_text(short k)
{
    short pl = scr_u.c.player[k], st = sh.p[pl].state, key, col, w;
    short x = (short)(scr_u.c.x[k] + (cont_art_w[scr_u.c.art[k]] >> 1));   /* over the figure's middle */
    if (sg.cs == CS_OVER || sg.cs == CS_FADE || sg.cs == CS_GREY) key = 0;
    else if (st == SH_CONTINUE && sg.cs != CS_BUILD) key = (short)(0x100 | sh.p[pl].count);
    else if (st == SH_SELECT) key = (short)(0x200 | sh.p[pl].count);
    else key = 0;
    if (key == scr_u.c.text_key[k]) return;
    scr_u.c.text_key[k] = key;
    w = key & 0x200 ? 14 : 10;
    col = (short)((x >> 3) - (w >> 1));
    scr_u.c.text_col[k] = col;
    {
        short c;
        for (c = (short)((x >> 3) - 7); c <= (x >> 3) + 6; c++) {   /* either text's cells */
            if (c < 0 || c > 47) continue;
            scr_put1(CS_TEXT_ROW + 2, (short)(c + 8), 0x4bff, 0);
            scr_put1(CS_TEXT_ROW + 3, (short)(c + 8), 0x4bff, 0);
        }
    }
    if (!key) return;
    {
        const char *t = key & 0x200 ? "PLAYER SELECT" : "CONTINUE";
        char d[3];
        short c = col, i;
        unsigned char n = (unsigned char)(key & 0xFF);
        if (key & 0x200) { d[0] = (char)('0' + n); d[1] = 0; }
        else { d[0] = (char)('0' + n / 10); d[1] = (char)('0' + n % 10); d[2] = 0; }
        if (!(key & 0x200)) {                          /* CONTINUE: the kerned word's cells */
            for (i = 0; i < 8; i++) {
                scr_put1(CS_TEXT_ROW + 2, (short)(c + i + 8), cont_word_continue[i], CONT_SC1_PAL);
                scr_put1(CS_TEXT_ROW + 3, (short)(c + i + 8), cont_word_continue[8 + i], CONT_SC1_PAL);
            }
        }
        if (!(key & 0x200)) c = (short)(c + 8);
        for (i = key & 0x200 ? 0 : 8;; i++) {
            char ch;
            short n8 = (short)(key & 0x200 ? 13 : 8);
            if (i < n8) ch = t[i];
            else if (d[i - n8]) ch = d[i - n8];
            else break;
            if (ch != ' ') {
                short g = 0;
                while (CONT_FONT_CHARS[g] && CONT_FONT_CHARS[g] != ch) g++;
                scr_put1(CS_TEXT_ROW + 2, (short)(c + 8), cont_font_code[2 * g], CONT_SC1_PAL);
                scr_put1(CS_TEXT_ROW + 3, (short)(c + 8), cont_font_code[2 * g + 1], CONT_SC1_PAL);
            }
            c++;
        }
    }
}
static void cs_credit(void)
{
    short key = (short)(sh.dip.free_play ? 99 : sh.credits);
    if (key == scr_u.c.credit_key) return;
    scr_u.c.credit_key = key;
    {
        char b[10] = "CREDIT 0";
        if (sh.dip.free_play) scr_text(25, 37, "FREE PLAY");
        else { b[7] = (char)('0' + sh.credits); scr_text(25, 38, b); }
    }
}
static void cs_sprites(void)
{
    short k, i;
    spr_begin();
    for (k = 0; k < scr_u.c.n; k++) {                         /* PLAYER SELECT's portrait */
        short pl = scr_u.c.player[k], x;
        if (sh.p[pl].state != SH_SELECT || sg.cs >= CS_GREY) continue;
        if (scr_u.c.port_chr[k] != sh.p[pl].sel.chr) {        /* the cursor's character: its palette */
            scr_u.c.port_chr[k] = sh.p[pl].sel.chr;
            spr_pal((short)(CS_PAL_PORTRAIT + k), cont_portrait_pal[scr_u.c.port_chr[k]]);
            pal_ver[0]++;
        }
        x = (short)(scr_u.c.text_col[k] * 8);                    /* under PLAYER SELECT's first letters */
        for (i = 0; i < 6; i++) {
            const ContPiece *q = &cont_portrait[sh.p[pl].sel.chr][i];
            spr_put((short)(x + q->dx), (short)(CS_PIC_Y + CS_PORT_DY + q->dy), q->code, (unsigned short)(CS_PAL_PORTRAIT + k));
        }
    }
    for (k = 0; k < scr_u.c.falls; k++) {                     /* the waterfalls: rows up from the foot, the splash under it */
        short ft = (short)(CS_WATER_START - scr_u.c.water + CONTW_FOOT + 1), x = scr_u.c.fall_x[k], y = (short)(ft - 16), r = 0, top;
        while (y >= CS_PIC_Y + 128) { y -= 16; r = r < CONTW_ROWS - 1 ? r + 1 : 0; }   /* rows under the picture: none */
        top = (short)(y - 16 * ((y - CS_PIC_Y + 15) >> 4));   /* the top row's line: over the picture's top by 0-15 */
        if (top < CS_PIC_Y)                                    /* black over the top row's lines above the picture */
            for (i = 0; i < 3; i++) spr_put((short)(x + 16 * i), (short)(CS_PIC_Y - 16), CONTW_BLACK, CS_PAL_FALL);
        for (; y > CS_PIC_Y - 16; y -= 16) {
            for (i = 0; i < 3; i++) spr_put((short)(x + 16 * i), y, contw_fall[r][i], CS_PAL_FALL);
            r = r < CONTW_ROWS - 1 ? r + 1 : 0;
        }
        if (ft < CS_PIC_Y + 128) {
            short cel = (short)((scr_u.c.fall_pal_t / 9) % 3);
            for (i = 0; i < contw_splash_n[cel]; i++)
                spr_put((short)(x + contw_splash[cel][i][0]), (short)(ft + contw_splash[cel][i][1]), (unsigned short)contw_splash[cel][i][2], CS_PAL_FALL);
        }
    }
    for (k = 0; k < scr_u.c.n; k++) {                         /* the heads */
        short pl = scr_u.c.player[k], a = scr_u.c.art[k], ch = sg.chr[pl], par = cont_head_par[a];
        unsigned short f = cont_head_first[ch][par * (CONT_HEAD_CELS + 1) + scr_u.c.cel[k]];
        unsigned short e = cont_head_first[ch][par * (CONT_HEAD_CELS + 1) + scr_u.c.cel[k] + 1];
        short ox = (short)(scr_u.c.x[k] + cont_head_x[a]), oy = (short)(CS_PIC_Y + cont_head_y[a]);
        for (; f < e; f++) {
            const ContPiece *q = &cont_head_piece[f];
            spr_put((short)(ox + q->dx), (short)(oy + q->dy), q->code, (unsigned short)(CS_PAL_HEAD + k));
        }
    }
    for (k = 0; k < scr_u.c.n; k++) {                         /* the figures */
        short a = scr_u.c.art[k];
        unsigned short f = cont_art_first[a], e = cont_art_first[a + 1];
        for (; f < e; f++) {
            const ContPiece *q = &cont_piece[f];
            spr_put((short)(scr_u.c.x[k] + q->dx), (short)(CS_PIC_Y + q->dy), q->code, (unsigned short)(k * 8 + q->pal));
        }
    }
    spr_end();
}
/* FF2's heads (objects $37 sub 0 / 1, $80:E678): the first update ($80:E68A) sets the delay (the count + 4,
 * $80:E6C5) 4 frames before $244A = 15, the next ($80:E694) counts it down from 2 frames before (captures cont_1p,
 * cont_2p: $244A = 15 at the build + 28, the delay set at + 24, counted from + 26, record 1 at + 45). FF2's
 * brightness reaches the screen 2 frames after its $244A write and a new head 3 frames after its game frame, so
 * record 0 is on screen for the screen's first 18 frames (Mesen, every frame shown: lit at 1685, record 1 at 1703). Here
 * pal_level and the sprite list of one frame show together, so the count starts a frame later than FF2's */
#define CS_HEAD_AT (CS_SHOW_AT - 1)
static void cs_heads(void)
{
    short k;
    for (k = 0; k < scr_u.c.n; k++) {
        short pl = scr_u.c.player[k], ch = sg.chr[pl];
        if (sh.p[pl].state == SH_SELECT || sh.p[pl].state == SH_PLAYING) {   /* the relief, 9 frames a cel, the last held */
            if (!scr_u.c.relief[k]) { scr_u.c.relief[k] = 1; scr_u.c.cel_i[k] = 0; scr_u.c.cel_t[k] = 9; scr_u.c.cel[k] = cont_head_relief[ch][0]; }
            else if (--scr_u.c.cel_t[k] <= 0 && scr_u.c.cel_i[k] + 1 < cont_head_relief_n[ch]) {
                scr_u.c.cel_i[k]++;
                scr_u.c.cel_t[k] = 9;
                scr_u.c.cel[k] = cont_head_relief[ch][scr_u.c.cel_i[k]];
            }
            continue;
        }
        if (scr_u.c.t < CS_HEAD_AT) continue;               /* the idle counts from CS_HEAD_AT (FF2's head objects) */
        if (--scr_u.c.cel_t[k] > 0) continue;               /* the idle: a frame delay of the count (BCD) + 4 */
        scr_u.c.cel_i[k] = (short)((scr_u.c.cel_i[k] + 1) % cont_head_idle_n[ch]);
        scr_u.c.cel[k] = cont_head_idle[ch][scr_u.c.cel_i[k]];
        scr_u.c.cel_t[k] = (short)(bcd_of(sh.p[pl].state == SH_CONTINUE ? sh.p[pl].count : 0) + 4);
    }
}
/* one frame of the continue screen after shell_screen_frame */
static __attribute__((noinline)) void cont_frame(void)
{
    short k;
    if (++scr_u.c.t == CS_SHOW_AT) {                         /* FF2: on 28 frames after the build */
        pal_level = 15;
        { extern void snd_music(unsigned char); snd_music(0x1F - 0x10); }   /* the continue music, $81:80DA upload $1F (song block 15) */
    }
    for (k = 0; k < scr_u.c.n; k++) {                        /* (sound) each count $41, a count out $3E ($80:E2E8) */
        const ShellPlayer *q = &sh.p[scr_u.c.player[k]];
        short c = (short)(q->state == SH_CONTINUE ? q->count : q->state == SH_GAME_OVER ? -1 : 99);
        if (c != scr_u.c.count_was[k] && scr_u.c.count_was[k] != 99 && sg.cs == CS_COUNT) eng_sound(c < 0 ? 0x3E : 0x41);
        scr_u.c.count_was[k] = c;
    }
    if (sg.cs == CS_COUNT && ++scr_u.c.water_t >= 10) {       /* the water rises while the count runs */
        scr_u.c.water_t = 0;
        if (scr_u.c.water < CS_WATER_RISE) scr_u.c.water++;
        scr_sy2 = (unsigned short)(-(CS_WATER_START - scr_u.c.water) - OBJ_Y0);
        cs_water_rows();
    }
    if (++scr_u.c.fall_pal_t % 8 == 0) {                      /* the waterfall's six palettes in turn */
        scr_u.c.fall_pal = (short)((scr_u.c.fall_pal + 1) % CONT_FALL_PALS);
        if (!scr_u.c.grey) { spr_pal(CS_PAL_FALL, cont_fall_pal[scr_u.c.fall_pal]); pal_ver[0]++; }
    }
    if (scr_u.c.grey_part) {                                  /* the grey step's second half */
        cs_palettes(scr_u.c.grey, 1);
        scr_u.c.grey_part = 0;
    } else if (sg.cs == CS_GREY) {
        short g = (short)((sg.cs_t * 64) / CS_GREY_TIME);
        if (g > 64) g = 64;
        if (g != scr_u.c.grey) { scr_u.c.grey = g; cs_palettes(g, 0); scr_u.c.grey_part = 1; }
    }
    if (sg.cs == CS_OVER && !scr_u.c.over_drawn) {          /* GAME OVER over the grey picture */
        static const char word[] = "GAME OVER";
        short c, i;
        scr_u.c.over_drawn = 1;
        for (i = 0, c = 15; word[i]; i++, c += 2) {
            short g = 0;
            if (word[i] == ' ') continue;
            while (CONT_OVER_CHARS[g] != word[i]) g++;
            scr_put1(16, (short)(c + 8), cont_over_code[4 * g], CONT_SC1_PAL + 1);
            scr_put1(16, (short)(c + 9), cont_over_code[4 * g + 1], CONT_SC1_PAL + 1);
            scr_put1(17, (short)(c + 8), cont_over_code[4 * g + 2], CONT_SC1_PAL + 1);
            scr_put1(17, (short)(c + 9), cont_over_code[4 * g + 3], CONT_SC1_PAL + 1);
        }
    }
    if (sg.cs == CS_FADE) pal_level = (short)(15 - (sg.cs_t * 15) / CS_FADE_TIME);
    for (k = 0; k < scr_u.c.n; k++) cs_text(k);
    cs_credit();
    cs_heads();
    cs_sprites();
}

#else
/* AUTO_START (the check builds: a game from the boot, no attract, continue or ending screens): the
 * ending's text and pictures are not drawn */
#ifdef ENDING_TEXT
static void ending_text(uint16_t vram, uint16_t words, const uint16_t *tiles) { (void)vram; (void)words; (void)tiles; }
#endif
#ifdef ENDING_PICS
static void endpic_switch(short a) { (void)a; }
static void endpic_hide(void) { }
#endif
static void ending_scroll(void) { }
static void scene_draw(void) { }
static void scene_figs_frame(void) { }
static uint8_t scene_start_edge(void) { return 0; }
#endif

/* the select screen through SelectDraw: scroll2 cells, sprites, scroll1 cells */
static volatile unsigned short *sel_o;
static short sel_n;
static void sel_sc2(void *c, int bx, int by, uint16_t code, uint16_t pal)
{
    volatile unsigned short *t = (volatile unsigned short *)(SC2_RAM + (unsigned long)bx * 64 + (unsigned long)(by >> 4) * 0x1000 + (by & 15) * 4);
    (void)c;
    t[0] = code; t[1] = pal;
}
static void sel_spr(void *c, int x, int y, uint16_t code, uint16_t pal)
{
    (void)c;
    if (sel_n >= OBJ_PIECES) return;
    *sel_o++ = (unsigned short)(x + OBJ_X0); *sel_o++ = (unsigned short)(y + OBJ_Y0); *sel_o++ = code; *sel_o++ = pal;
    sel_n++;
}
static void sel_sc1(void *c, int col, int row, uint16_t code, uint16_t pal)
{
    (void)c;
    if (row + 2 < sel_box[0]) sel_box[0] = (short)(row + 2);
    if (row + 2 > sel_box[1]) sel_box[1] = (short)(row + 2);
    if (col + 8 < sel_box[2]) sel_box[2] = (short)(col + 8);
    if (col + 8 > sel_box[3]) sel_box[3] = (short)(col + 8);
    sc1_put((short)(row + 2), (short)(col + 8), code, pal);
}
static const SelectDraw sel_draw = { 0, sel_sc2, sel_spr, sel_sc1 };

/* ---- the score table (table C: a framed row per place, rank, score in the
 * stage-name font, initials in the entry's colour set, the character's name, its HUD portrait
 * at the end) and the initials entry (entry A: a column per entering player, its three letters
 * and cursor, one clock; shell.h SHM_ENTRY). Sprites over scroll2's row frames (scores_assets.h) */
#define SP_SET0 SCORES_SP_N                     /* sprite palettes: the rows' colour sets */
static short scores_entry;                      /* the screen shows the entry (else the table) */
static const char *const scores_names[3] = { "MAKI", "HAGGAR", "CARLOS" };
static void spr_tall(short x, short y, const char *t, unsigned short pal)
{
    for (; *t; t++, x += 8) {
        short g;
        for (g = 0; SCORES_TALL_CHARS[g] && SCORES_TALL_CHARS[g] != *t; g++) ;
        if (SCORES_TALL_CHARS[g]) spr_put(x, y, scores_tall_code[g], pal);
    }
}
static void spr_small(short x, short y, const char *t, unsigned short pal)
{
    for (; *t; t++, x += 8) {
        short g;
        for (g = 0; SCORES_SMALL_CHARS[g] && SCORES_SMALL_CHARS[g] != *t; g++) ;
        if (SCORES_SMALL_CHARS[g]) spr_put(x, y, scores_small_code[g], pal);
    }
}
static void bcd7(char *d, uint32_t v)
{
    short k;
    for (k = 0; k < 7; k++) d[k] = (char)('0' + ((v >> (4 * (6 - k))) & 15));
    d[7] = 0;
}
static void set_pal(unsigned short *d, uint8_t look)
{
    short i, c = (short)(look >> 4), v = (short)(look & 15);
    if (c > 2) c = 2;
    if (v > 2) v = 2;
    for (i = 0; i < 16; i++) d[i] = 0xF000;
    for (i = 0; i < 4; i++) d[1 + i] = scores_set_pal[c][v][i];
}
/* the rows' colour sets into sprite palettes SP_SET0 + row and scroll2 palettes 0-4 */
static void scores_palettes(void)
{
    short i, r;
    for (i = 0; i < SCORES_SP_N; i++) spr_pal(i, scores_sp_pal[i]);
    for (r = 0; r < SHELL_TABLE; r++) {
        set_pal(&pal_src[0][(SP_SET0 + r) * 16], sh.table.row[r].look);
        set_pal(&pal_src[2][r * 16], sh.table.row[r].look);
    }
    if (pal_words[0] < (SP_SET0 + SHELL_TABLE) * 16) pal_words[0] = (unsigned short)((SP_SET0 + SHELL_TABLE) * 16);
    if (pal_words[2] < SHELL_TABLE * 16) pal_words[2] = SHELL_TABLE * 16;
    pal_ver[0]++;
    pal_ver[2]++;
}
static void sc2_cell(short col, short row, unsigned short code, unsigned short attr)
{
    volatile unsigned short *t = (volatile unsigned short *)(SCR_SC2 + (unsigned long)col * 64 + (unsigned long)row * 4);
    t[0] = code;
    t[1] = attr;
}
static __attribute__((noinline)) void scores_enter(short entry)
{
    short r, c;
    list_blank = 0;                                    /* (after the ending's last step) */
    if (!entry && screen_mode == SCR_SCORES && scores_entry) {   /* the initials done: their screen black a frame, the
                                                                    table built by scores_frame the frame after */
        scores_entry = 0;
        scores_wait = 2;
        pal_level = 0;
        return;
    }
    screen_mode = SCR_SCORES;
    scores_entry = entry;
    scores_wait = 0;                                   /* (a coin took the initials to the title) */
    hud_off();
    title_reset();
    scr_enter(LAYERS_GAME);
    for (c = 0; c < 24; c++)                            /* the frames' rows (tile rows 3-12) blank */
        for (r = 3; r < 13; r++) sc2_cell(c, r, BLANK_SC2, 0);
    if (!entry)
        for (r = 0; r < SHELL_TABLE; r++)
            for (c = 2; c < 22; c++) {
                short part = (short)(c == 2 ? 0 : c == 21 ? 2 : 1);
                sc2_cell(c, (short)(3 + 2 * r), scores_row_code[part], (unsigned short)r);
                sc2_cell(c, (short)(4 + 2 * r), scores_row_code[3 + part], (unsigned short)r);
            }
    scores_palettes();
    pal_level = 0;
    scores_dark = 2;
}
static void scores_table_sprites(void)
{
    static const char rank[SHELL_TABLE][4] = { "1ST", "2ND", "3RD", "4TH", "5TH" };
    short i, k;
    spr_tall(152, 16, "TOP SCORES", SCORES_SP_TALL_FIRE);
    for (i = 0; i < SHELL_TABLE; i++) {
        const uint8_t *nm = sh.table.row[i].name;
        short y = (short)(48 + 32 * i), ch = (short)(sh.table.row[i].look >> 4);
        char t[8];
        spr_small(44, (short)(y + 12), rank[i], (unsigned short)(SP_SET0 + i));   /* the row's colour set (scheme b) */
        bcd7(t, shell_table_score(&sh, i));
        spr_tall(92, (short)(y + 8), t, SCORES_SP_TALL_FIRE);
        for (k = 0; k < 3; k++) t[k] = shell_letter(nm[k]);
        t[3] = 0;
        spr_small(180, (short)(y + 12), t, (unsigned short)(SP_SET0 + i));
        spr_small(232, (short)(y + 12), scores_names[ch > 2 ? 2 : ch], (unsigned short)(SP_SET0 + i));
        spr_put(308, (short)(y + 8), scores_face_code[ch > 2 ? 2 : ch], SCORES_SP_FACE);
        for (k = 0; k < 4; k++)
            spr_put((short)(306 + (k & 1) * 16), (short)(y + 6 + (k >> 1) * 16), scores_frame_code[k], (unsigned short)(SP_SET0 + i));
    }
}
static void scores_entry_sprites(unsigned long boot)
{
    static const char rank[SHELL_TABLE][4] = { "1ST", "2ND", "3RD", "4TH", "5TH" };
    short k, j;
    char t[12];
    spr_tall(116, 16, "ENTER YOUR INITIALS", SCORES_SP_TALL_FIRE);
    for (k = 0; k < SHELL_PLAYERS; k++) {
        short row = (short)shell_entry_row(&sh, k), x = (short)(16 + 120 * k);
        const ShellEntry *e = &sh.entry[k];
        if (row < 0) continue;
        t[0] = 'P'; t[1] = 'L'; t[2] = 'A'; t[3] = 'Y'; t[4] = 'E'; t[5] = 'R'; t[6] = ' '; t[7] = (char)('1' + k); t[8] = 0;
        spr_small((short)(x + 28), 56, t, (unsigned short)(SCORES_SP_P1 + k));
        bcd7(t, shell_table_score(&sh, row));
        spr_small((short)(x + 28), 72, t, SCORES_SP_MENU);
        spr_small((short)(x + 44), 84, rank[row], (unsigned short)(SP_SET0 + row));
        for (j = 0; j < 3; j++) {
            uint8_t v = sh.table.row[row].name[j];
            t[0] = v == 27 && j > e->pos ? '.' : shell_letter(v);
            t[1] = 0;
            spr_tall((short)(x + 36 + 16 * j), 104, t, j == e->pos ? SCORES_SP_TALL_FIRE : SCORES_SP_TALL_COOL);
            if (j == e->pos && (boot & 16)) spr_put((short)(x + 36 + 16 * j), 122, SCORES_CURSOR_CODE, SCORES_SP_FIRE);
        }
    }
    spr_small(64, 152, "UP . DOWN  CHOOSE   ATTACK  ENTER", SCORES_SP_MENU);
    spr_small(152, 168, "JUMP  BACK", SCORES_SP_MENU);
    t[0] = 'T'; t[1] = 'I'; t[2] = 'M'; t[3] = 'E'; t[4] = ' ';
    t[5] = (char)('0' + sh.entry_count / 10); t[6] = (char)('0' + sh.entry_count % 10); t[7] = 0;
    spr_small(164, 192, t, SCORES_SP_MENU);
}
static void scores_frame(unsigned long boot)
{
    if (scores_wait) {
        if (--scores_wait) { spr_begin(); spr_end(); return; }   /* the initials' screen black */
        scores_enter(0);                                       /* the table, built black */
        scores_dark = 3;                                       /* lit with its third list: this frame also builds the
                                                                  first, so it can end after the vblank that list was
                                                                  meant for (the table's frames: 800-1000 per mille) */
    }
    spr_begin();
    if (scores_entry) scores_entry_sprites(boot);
    else scores_table_sprites();
    spr_end();
    if (scores_dark && !--scores_dark && !att_dark) pal_level = 15;   /* lit with the screen's second list */
}

static __attribute__((noinline)) void select_enter(void)
{
    short i;
    scr_leave();
    screen_mode = SCR_SELECT;
    snd_music(12);                                     /* the select screen's music: $80:DC42, upload $1C (song block 12) */
    bg_ready = 0;
    if (sc2_state == SC2_CLEAN) layer_forget(&sc2);   /* (the boot's, or a game's start cleared it) */
    else clear_layer(&sc2, BLANK_SC2);
    {                                                  /* select_draw_screen's cells, a column at a time */
        short bx, by;
        for (bx = 0; bx < SELECT_BG_W; bx++) {
            volatile unsigned long *t = (volatile unsigned long *)(SC2_RAM + (unsigned long)bx * 64);
            const unsigned short *c = &select_bg_code[bx];
            const unsigned char *a = &select_bg_pal[bx];
            for (by = 0; by < SELECT_BG_H; by++, c += SELECT_BG_W, a += SELECT_BG_W) t[by] = ((unsigned long)*c << 16) | *a;
        }
    }
    sc2_state = SC2_SELECT;
    CPSA_Q(CPSA_SC2_BASE, SC2_RAM >> 8);
    CPSA_Q(CPSA_SC3_BASE, SC3_BLANK_RAM >> 8);
    CPSA_Q(CPSA_SC2_X, -OBJ_X0);
    CPSA_Q(CPSA_SC2_Y, -OBJ_Y0);
    pal_source(2, select_sc2_pal);
    for (i = 0; i < 16; i++) pal_src[0][i] = select_obj_pal[i];   /* sprite palette 0: the frames' */
    pal_ver[0]++;
    hud_off();
    sc1_blank_screen(0);
    sc1_select = 1;                                    /* (sel_sc1 marks what it writes) */
    sel_box[0] = sel_box[2] = 0x7FFF; sel_box[1] = sel_box[3] = -1;
    pal_level = 15;
}

static void select_screen_frame(unsigned long boot)
{
    SelectCursor cur[3];
    short k;
    for (k = 0; k < 3; k++) {
        cur[k] = sh.p[k].sel;
        cur[k].active = (uint8_t)(sh.p[k].state == SH_SELECT);
    }
    sel_o = obj_take();
    PRES_LIST(sel_o);
    pt_forget();
    sel_n = 0;
    select_draw_cursors(&sel_draw, cur, sh.select_count, (uint8_t)boot);
    obj_end(sel_o);
    obj_ready = 1;
}

/* the game's start: the slots from the shell's picks, stage 1 */
static __attribute__((noinline)) void game_enter(void)
{
    scr_leave();
    screen_mode = SCR_GAME;
    pal_level = 0;                                     /* the start frame black (FF2's screen is off for the load) */
#ifndef AUTO_START
    hud_wait = 1;                                      /* the select's palette set is still shown on the start frame */
#endif
    if (sc2_state == SC2_SELECT) {                     /* only the select screen's tiles to blank */
        short bx, by;
        for (bx = 0; bx < SELECT_BG_W; bx++)
            for (by = 0; by < SELECT_BG_H; by++) sel_sc2(0, bx, by, BLANK_SC2, 0);
        layer_forget(&sc2);
        sc2_state = SC2_CLEAN;
    } else clear_layer(&sc2, BLANK_SC2);
    CPSA_Q(CPSA_SC2_BASE, SC2_BLANK_RAM >> 8);
    CPSA_Q(CPSA_SC3_BASE, SC3_BLANK_RAM >> 8);
    bg_hidden = 1;
    sprite_palettes();
    sg.looks = 0;
    title_reset();
    hud_off();
    sc1_blank_screen(1);
    game_init();
    {                                                  /* no frame seen yet in any slot: an object spawned
                                                          with the anim record, serial and timer the slot's
                                                          last object of an earlier game ended on would keep
                                                          its +5B at 0 (drawn_pal), in palette 0 */
        short i;
        for (i = 0; i <= P3_SLOT; i++) { seen_anim[i].ptr = seen_anim[i].serial = 0; seen_anim[i].timer = 0; }
    }
#ifndef AUTO_START
    if (!demo_entering) shell_game_difficulty(&sh, &world);   /* the DIP's; the demo keeps its game's */
#endif
#ifdef ENDING_OPTIONS
    world.options = ENDING_OPTIONS;                    /* a check build: the ending's version (1 bad, 2 OK, 3 good) */
#endif
    game_start();
#ifndef AUTO_START
    load_hold = demo_entering ? LOAD_DEMO : LOAD_SELECT;   /* FF2's first area load (sandbox_trace) */
#else
    load_hold = 0;                                     /* no select screen before it: no first-load hold */
#endif
    title_frame(AREA_STOPPED, 0, 0);
#ifndef AUTO_START
    shell_game_started(&sg);
#endif
#ifdef BOT
    bot_steps = 0;
#endif
    game_running = 1;
}

#include "test_mode.inc"                      /* the test / service menu (milestone 6) */

/* one frame of the shell (frame: frames since the boot's calibration); 0: no
 * game on screen, 1: the game shown without a game step (its start frame,
 * nobody in play), 2: a game step */
static inline __attribute__((always_inline)) int coinop_frame(unsigned long boot)   /* (one call, in the frame loop) */
{
    volatile Stats *s = STATS;
    int run;
#ifdef AUTO_START
    if (boot == 0) {                                  /* the milestone 1 start: PLAYERS players, the start state's characters */
        short k;
        for (k = 0; k < 3; k++) sg.joined[k] = (uint8_t)(k < PLAYERS);
        sg.chr[0] = start_player[0].chr; sg.chr[1] = start_player[1].chr; sg.chr[2] = P3_CHR;
        sg.variant[0] = 0; sg.variant[1] = (uint8_t)(sg.chr[1] == sg.chr[0]); sg.variant[2] = P3_VARIANT;
        game_enter();
        s->game_starts++;
        return 1;
    }
    return game_running ? 2 : 0;
#else
    {
        ShellInput in;
        ShellEngineState es;
        unsigned short sys = f_sys;
        unsigned char p3 = f_p3;
        unsigned short p12 = f_p12;
        short k;
        in.coin = (uint8_t)((sys & HW_SYS_COIN1 ? 1 : 0) | (sys & HW_SYS_COIN2 ? 2 : 0) | (p3 & HW_P3_COIN3 ? 4 : 0));
        in.service = (uint8_t)!!(sys & HW_SYS_SERVICE1);
        in.start = (uint8_t)((sys & HW_SYS_START1 ? 1 : 0) | (sys & HW_SYS_START2 ? 2 : 0) | (p3 & HW_P3_START3 ? 4 : 0));
        in.pad[0] = (uint8_t)(p12 & 0x3F);
        in.pad[1] = (uint8_t)((p12 >> 8) & 0x3F);
        in.pad[2] = (uint8_t)(p3 & 0x3F);
        in.dsw[0] = f_dsw[0];
        in.dsw[1] = f_dsw[1];
        in.dsw[2] = f_dsw[2];
        if (test_mode_check(boot, sys, in.dsw)) return 0;   /* test mode ran (C8 at the boot, the test button) */
#ifdef BOT
        if (s->bot_ctl & 0x8000) {
            bot_mask = (unsigned char)(s->bot_ctl & 7);
            bot_passive = (unsigned char)((s->bot_ctl >> 4) & 7);
            bot_shell_on = (unsigned char)((s->bot_ctl >> 8) & 1);
        }
        bot_shell_input(&in, &sh, boot, PLAYERS);
        {
            volatile unsigned char *r = INPUT_RING + (boot & 127) * 8;
            r[0] = in.coin; r[1] = in.start; r[2] = in.pad[0]; r[3] = in.pad[1]; r[4] = in.pad[2];
            r[5] = r[6] = r[7] = 0;
        }
#endif
        shell_game_state(&sg, &es);
        shell_quiet = (short)shell_frame(&sh, &in, &es, &se);
        REG16(HW_COINCTRL) = (unsigned short)(HW_COINCTRL_UNLOCK | ((unsigned short)sh.counter_pulse << 8));
        if (!shell_quiet) {                           /* (a quiet frame changes none of these) */
        { extern void snd_shell(const Shell *, unsigned char); snd_shell(&sh, (unsigned char)(in.coin | in.service << 3)); }   /* game/sandbox/sound.c: coins, cursors, Demo Sounds */
        s->dsw_ab = (unsigned short)((in.dsw[0] << 8) | in.dsw[1]);
        s->dsw_c = in.dsw[2];
        s->dips = (unsigned short)(sh.dip.lives | (sh.dip.free_play << 4) | (sh.dip.infinite_time << 5) |
                                   (sh.dip.friendly_fire << 6) | (sh.dip.allow_continue << 7));
        s->shell_mode = sh.mode;
        s->hud_layout = hud_layout;
        s->credits = sh.credits;
        for (k = 0; k < 3; k++) {
            s->pstate[k] = (unsigned short)((sh.p[k].state << 8) | sh.p[k].count);
            s->pchr[k] = (unsigned short)((sh.p[k].character << 8) | sh.p[k].variant);
        }
        }
    }
    if (game_running && sg.cs == CS_OFF && screen_mode == SCR_GAME && !(sg.over | sg.start | sg.looks)) {
        run = shell_game_frame(&sg, &sh) ? 2 : 1;      /* a game's frame (the common case first) */
        if (run == 1) s->paused++;
        return run;
    }
    s->screen = (unsigned short)((screen_mode << 8) | att_phase);
    if (sg.over) {                                    /* the continue screen's GAME OVER done: the attract */
        sg.over = 0;
        game_running = 0;
        s->game_overs++;
        cs_leave();
        if (sh.mode == SHM_ENTRY) scores_enter(1);      /* the initials first */
        else intro_enter();
    }
    if (sg.start && !demo_on) {
        game_enter();
        s->game_starts++;
        return 1;
    }
    if (!game_running) {
#ifdef DISCLAIMER
        if (disc_frame()) return 0;           /* the power-on disclaimer */
#endif
        if (sh.mode == SHM_ENTRY) {                     /* a game's end: the initials (the shell's clock) */
            if (screen_mode != SCR_SCORES || !scores_entry) scores_enter(1);
            scores_frame(boot);
            return 0;
        }
        if (screen_mode == SCR_SCORES && scores_entry) {  /* the initials done: the table, then CAPCOM */
            scores_enter(0);
            att_phase = ATT_TABLE;
            att_t = 0;
            att_after_demo = 1;
        }
        if (sh.mode == SHM_SELECT) {
            if (screen_mode != SCR_SELECT) {
                if (demo_on) demo_stop();
                if (screen_mode == SCR_ATTRACT && att_phase == ATT_STORY) intro_leave(1);
                select_enter();
            }
            select_screen_frame(boot);
            return 0;
        }
        if (screen_mode != SCR_ATTRACT && screen_mode != SCR_DEMO && !(screen_mode == SCR_SCORES && att_phase == ATT_TABLE))
            intro_enter();                                /* the boot, a game's end */
        return attract_frame(boot);
    }
    if (sg.cs != CS_OFF && screen_mode != SCR_CONT) {   /* the screen (FF2 $80:E006): after the area's end for a game over, or in place */
        if (sg.in_place) s->cont_screens++;           /* (the area's end counts it after game_step) */
        cont_enter();
    }
    if (screen_mode == SCR_CONT) {                    /* the continue screen: no game step */
        short in_place = sg.in_place;
        shell_game_frame(&sg, &sh);
        if (sh.mode == SHM_SELECT) {                   /* a new game's Start during its GAME OVER */
            sg.cs = CS_OFF;
            sg.over = 0;
            game_running = 0;
            s->game_overs++;
            cs_leave();
            select_enter();
            select_screen_frame(boot);
            return 0;
        }
        shell_screen_frame(&sg, &sh);
        s->cont_phase = (unsigned short)((sg.cs << 8) | sg.cs_shown);
        if (sg.cs == CS_OFF) {
            if (sg.over) return 0;
            cs_leave();                                /* a pick: the area again (area_restart ran) */
            if (in_place) cont_resume_area();          /* or the area as it stood (area_resume) */
            /* the screen off ($80:800C: pal_level 0) with the layers' switch: scr_leave's bases and layer
             * control go out with the next vblank's queue, a game list's palette two vblanks later (vblank:
             * pend_pal), so the black set goes in the same queue; else the game's layers and the screen's
             * sprites show for two frames in the screen's palette */
            pal_frame();
            CPSA_Q(CPSA_PAL_BASE, pal_set_ram[pal_shown] >> 8);
            screen_mode = SCR_GAME;
            return 1;
        }
        cont_frame();
        return 0;
    }
    if (sg.looks) { sg.looks = 0; player_looks(); }
    run = shell_game_frame(&sg, &sh) ? 2 : 1;
    if (run == 1) s->paused++;
    return run;
#endif
}

#ifdef PRES_HASH
/* a check build (not FF2): each boot frame's presentation as the main loop
 * leaves it for the vblank (the sprite list with the portraits, the HUD's
 * cells wanted, the palettes' sources, words and level, the layers' colour
 * state and scroll, the title card's and stage clear's rows wanted) hashed
 * into a ring by boot frame & 255 (tools/mame/sandbox.lua PRES_LOG=<file>),
 * so two builds replaying one game compare frame by frame; Stats.pres_bad
 * counts the play frames with nothing left to draw whose scroll1 HUD rows
 * differ from hud_want */
#define PRES_RING ((volatile unsigned long *)0xFFF000)
static unsigned long pres_mix(unsigned long h, const void *p, unsigned short n)
{
    const unsigned short *w = p;
    for (n >>= 1; n; n--) h = ((h << 5) | (h >> 27)) + *w++;
    return h;
}
static void pres_hash(unsigned long boot)
{
    unsigned long h = 0x5052u;
    volatile unsigned short *o = pres_list;
    short k, r, c;
    for (k = 0; o && k < 256; k++, o += 4) {
        h = ((h << 5) | (h >> 27)) + o[3];
        if (o[3] == 0xFF00) break;
        h = ((h << 5) | (h >> 27)) + o[0];
        h = ((h << 5) | (h >> 27)) + o[1];
        h = ((h << 5) | (h >> 27)) + o[2];
    }
    h = pres_mix(h, &hud_layout, sizeof hud_layout);
    if (hud_layout) h = pres_mix(h, hud_want, sizeof hud_want);
    {                                                  /* the title's and continue screen's scroll1 palettes (constants
                                                          since the boot) hashed as the zeros they replaced, so the hash
                                                          compares with builds before them */
        static const unsigned short none[(CONT_SC1_PAL_END - TITLE2_AE_PAL) * 16];
        unsigned short pw[4];
        h = pres_mix(h, pal_src[0], sizeof pal_src[0]);
        h = pres_mix(h, pal_src[1], TITLE2_AE_PAL * 32);
        h = pres_mix(h, none, sizeof none);
        h = pres_mix(h, &pal_src[1][CONT_SC1_PAL_END * 16], (512 - CONT_SC1_PAL_END * 16) * 2);
        h = pres_mix(h, pal_src[2], sizeof pal_src[2] * 2);
        pw[0] = pal_words[0]; pw[1] = pal_words[1]; pw[2] = pal_words[2]; pw[3] = pal_words[3];
        if (pw[1] == CONT_SC1_PAL_END * 16) pw[1] = TITLE2_AE_PAL * 16;
        h = pres_mix(h, pw, sizeof pw);
    }
    h = pres_mix(h, &pal_level, sizeof pal_level);
    h = pres_mix(h, &layer_state, sizeof layer_state);
    h = pres_mix(h, &sc2.sx, 4);
    h = pres_mix(h, &sc3.sx, 4);
    h = pres_mix(h, &wob_want, sizeof wob_want);
    h = pres_mix(h, title_want, sizeof title_want);
    h = pres_mix(h, &hud_top, sizeof hud_top);
    h = pres_mix(h, &text_want, sizeof text_want);
    h = pres_mix(h, &clear_text_want, sizeof clear_text_want);
    h = pres_mix(h, &title_on, sizeof title_on);
    h = pres_mix(h, &clear_on, sizeof clear_on);
    if (go_screen != 0xFFFF) h = pres_mix(h, &go_screen, sizeof go_screen);   /* frames without the GO sign as before it */
#if defined(PRES_LATER) && defined(LATER_CELLS_MAX)
    if (later) {   /* -DPRES_LATER: a later area's cell states (the block copies' work, later_copy), kept ones too */
        unsigned short nb = (unsigned short)((later->ncells + 1) & ~1u);
        h = pres_mix(h, (const void *)(unsigned long)LATER_VSTATE, nb);
        h = pres_mix(h, (const void *)(unsigned long)LATER_MSTATE, nb);
    }
#endif
    PRES_RING[boot & 255] = h;
    if (hud_layout && !hud_ready && !hud_top && !hud_top_shown && !title_on && !clear_on && world.lv.loop_phase == AREA_PLAY)
        for (r = 0; r < HUD_ROWS; r++)
            for (c = 0; c < 48; c++) {
                volatile unsigned short *t = (volatile unsigned short *)(SC1_RAM + (unsigned long)(4 + r + ((8 + c) << 5)) * 4);
                if (t[0] != (unsigned short)(hud_want[r][c] >> 16) || t[1] != (unsigned short)hud_want[r][c]) {
                    STATS->pres_bad++;
                    r = HUD_ROWS;
                    break;
                }
            }
}
#endif

int main(void)
{
    unsigned long frame = 0;
    short after_switch = 0;
    volatile Stats *s = STATS;
#ifdef POWERON_FILL
    {   /* a check build: graphics RAM, the CPS-A and the CPS-B registers as a real board may hold them at power-on (not
         * zero, as MAME starts them): a pattern in all of them before anything else writes them */
        volatile unsigned short *p;
        for (p = (volatile unsigned short *)0x900000UL; p < (volatile unsigned short *)0x930000UL; p++)
            *p = (unsigned short)(0xA55A ^ (unsigned short)((unsigned long)p >> 1) * 0x9E37u);
        for (p = (volatile unsigned short *)0x800100UL; p < (volatile unsigned short *)0x800180UL; p++)
            *p = (unsigned short)(0x5AA5 ^ (unsigned short)((unsigned long)p * 0x3B1Du));
    }
#endif
    memset((void *)s, 0, sizeof(Stats));
    hardware_init();
    hardware_palettes();
    hud_index_init();
    msg_init();
    hpc_init();
    wc_init();
    c3_rng_init();
#ifdef __mc68000__
    c2_init();
#endif
    {                                        /* the caches warmed with the HUD template's cells (before the calibration) */
        short r, c;
        hud3_init(&hud3, hud_template);
        hud_init(&hud, hud_template);
        for (r = 0; r < HUD_ROWS; r++) {
            for (c = 0; c < HUD3_COLS; c++) word_cell(hud3.w[r][c], col_panel[c], -1);
            for (c = 0; c < 16; c++) hud_pair(((unsigned long)hud.w[r][2 * c] << 16) | hud.w[r][2 * c + 1]);
        }
        memset(&hud3, 0, sizeof hud3);
        memset(&hud, 0, sizeof hud);
    }
    frame_index_init();
    frame_ext_init();
    {
        PlayerObj *slots[3] = { &players[0], &players[1], &players[2] };
        uint8_t d[3];
        d[0] = HW_DSW_ON(HW_DSW_A); d[1] = HW_DSW_ON(HW_DSW_B); d[2] = HW_DSW_ON(HW_DSW_C);
        shell_init(&sh, d);
        shell_game_init(&sg, &world, slots);
        shell_game_engine(&se, &sg);
    }
    hud_off();
    __asm__ volatile("move.w #0x2000, %sr");
    s->magic = 0x46463253UL;                 /* 'FF2S' */
    for (;;) {
        unsigned long v0 = vbl_count, idle = 0;
        __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
        f_sys = in_sys; f_p12 = in_p12; f_p3 = in_p3;
        f_dsw[0] = in_dsw[0]; f_dsw[1] = in_dsw[1]; f_dsw[2] = in_dsw[2];
        __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
        int i, thugs = 0, switched = 0, run = 0;
#ifdef END_AREA_AFTER
        static unsigned short play_frames;
#endif
        if (frame >= 30) {                   /* frames 0-29: calibrate the idle loop */
            run = coinop_frame(s->boot_frame);
            s->boot_frame++;
            if (run >= 2 && load_hold > 0) {   /* FF2's area load: no game frame */
                load_hold--; run = 1;
                if (scene_on) scene_figs_frame();   /* (a scene's figures fading in before its text) */
            }
            if (!run) { pal_frame(); scr_pal = pal_flip; }   /* the attract's and the select screen's palettes */
        }
        if (run) {
            if (run >= 2) {
#ifdef BOT
                if (s->kill_req) {                       /* (a check) the last life, the next hit ends it */
                    for (i = 0; i < 3; i++)
                        if ((s->kill_req & (1 << i)) && players[i].fab >= 3) { players[i].lives = 0; players[i].health = 1; }
                    if (s->kill_req & 8) { world.lv.time = 0; world.lv.time_frames = 1; }
                    s->kill_req = 0;
                }
#endif
                read_pads(run);
                frame_player_views(&world);   /* the views the thug AI reads */
                player_unported = react_unported = glue_unported = level_unported = 0;
#ifdef BOSS_CHECK
                /* a check, not FF2: in area 2 every fighting enemy but the
                 * boss (type $0A) is removed (+00 bit 6, FF2's own removal
                 * at $80:F309) 120 frames after it appears, so the scenery
                 * script reaches the boss */
                {
                    static unsigned char alive[14];
                    for (i = 0; i < 14; i++) {
                        Enemy *e = &enemies[i];
                        if (!(e->flags & 0x80) || e->type < 3 || e->type > 0x0F || e->type == 0x0A) { alive[i] = 0; continue; }
                        if (world.adc6 == 2 && ++alive[i] >= 120) { e->flags |= 0x40; alive[i] = 0; }
                    }
                }
#endif
                {
                    short phase0 = (short)world.lv.loop_phase, step0 = (short)world.lv.fx_step;
                    unsigned short n0 = (unsigned short)(world.lv.fx_count | (world.lv.fx_round << 8));
                    panel_step();
                    if (world.lv.loop_phase == AREA_SCENE) eng_start_pressed = scene_start_edge();   /* (read only there) */
                    s->result = (unsigned short)game_step(&world, pads);
                    ending_scroll();
                    if (scene_on || world.lv.loop_phase == AREA_SCENE) scene_draw();
                    if (title_on || phase0 != (short)world.lv.loop_phase) title_frame(phase0, step0, n0);
                    clear_frame();
                }
                s->game_steps++;
#ifdef BOT
                bot_steps++;
#endif
#ifndef AUTO_START
                if (world.lv.loop_phase == AREA_STOPPED && game_running && shell_game_stepped(&sg, &sh)) {   /* the screen is built next frame */
                    s->cont_screens++;
                    s->cont_phase = (unsigned short)((sg.cs << 8) | sg.cs_shown);
                }
#endif
#ifdef END_AREA_AFTER
                if (world.lv.loop_phase != AREA_PLAY) play_frames = 0;
                else if (++play_frames >= END_AREA_AFTER) world.lv.area_end = 0xFF;
#endif
            }
            if (area_pending >= 0) { area_switch(area_pending); area_pending = -1; switched = 1; }
            if (player_unported || react_unported || glue_unported || level_unported || area_unported) s->unported++;
            cam_x = (short)world.cam_x;
            /* $82:E2B6's sprite origin $DC8A = $AB41 + $AB4D + $AD68: the camera, the bob / jolt, the shake */
            cam_y = (short)(world.cam_y + world.lv.ab4d + world.lv.shake_y);
#ifdef SCROLL_CHECK
            /* a check of the streaming, not FF2: once in play the background
             * scroll copies pan right 0.5 px a frame from x 256 to 1024, and
             * between x 512 and 768 down as far as right (256 lines: area 1's
             * slope); the second layer at the street's offset when it moves
             * with it (mode 2), else where FF2 put it */
            if (world.lv.loop_phase == AREA_PLAY) {
                static unsigned short t;
                unsigned short x = (unsigned short)(256 + (t >> 1)), y = 8;
                Level *l = &world.lv;
                if (x > 768) y = 264; else if (x > 512) y = (unsigned short)(8 + (x - 512));
                if (x > 1024) { x = 1024; } else t++;
                if (l->parallax == 2) {
                    l->cam_copy[2] = x;
                    l->cam_copy[3] = (unsigned short)(l->cam_copy[3] + y - 1 - l->cam_copy[1]);
                }
                l->cam_copy[0] = x; l->cam_copy[1] = (unsigned short)(y - 1);
            }
#endif
            scroll_from_camera();
            wob_frame();
            win_frame();
            layer_state_frame();
            later_sprite_priority();                 /* FF2's sprite priority 3: the masks cleared */
            later_pal48();                           /* palette id $48's colours from FF2's RAM palette */
            if (switched && area) bg_ready = 1;  /* vblank streams the new area's screen */
            {
                int hu = hud_shell_frame();        /* the layout and the panels by the shell */
                hu |= hud_parts();                 /* hud_frame, part by part */
                hu = panels_frame(hu);
#ifdef CAR_WRECK
                /* a check build: the car wrecked 5 s into the stage, by player 1, so its bonuses, WINNER and count-down run */
                if (world.adc6 == 6 && world.no_effects && world.lv.time <= 0x25)
                    for (i = 0; i < 14; i++)
                        if ((enemies[i].flags & 0x80) && enemies[i].type == 0x10 && enemies[i].health) { enemies[i].health = 0; enemies[i].hit_by = P1_BASE; }
#endif
#ifdef CAR_P3_WINS
                /* a check build: player 3's car tally starts at 90000, so the car's end shows its centre WINNER */
                if (world.adc6 == 6 && world.player_count == 3 && world.no_effects && !world.p3_bonus[2]) world.p3_bonus[2] = 0x09;
#endif
                if (later) hu |= car_hud_frame();  /* the bonus stages' tallies */
                hu |= hud_carry; hud_carry = 0;
                if (hud_wait) { hud_carry = hu; hu = 0; hud_wait = 0; }   /* the game's start frame: the HUD's cells a frame
                                                                             later, with the black palette (the select's set
                                                                             is still shown on this frame's vblank) */
                if (hu) {
                    uint8_t rows = hud_layout == HUD_LAYOUT_3P ? hud_compose3() : hud_compose2();
                    if (hud_split_st && hud_layout != HUD_LAYOUT_3P) hud_carry |= hu;   /* a split compose: the rest next frame */
                    if (rows) { hud_span_post(hud_layout == HUD_LAYOUT_3P ? hud3_whole : rows); hud_dirty |= rows; hud_ready = 1; }
                }
#ifdef HUDFACE_SC1_FIRST
                if (face_pending) face_post(hu);  /* the portraits' cells (a frame after a compose) */
#endif
            }
            LATER_SPREAD_NOW();                  /* a break's waiting cells (later.c), with this frame's list */
#ifndef SKIP_DRAW
            s->objects = build_objects();
            thugs = frame_thugs;
            s->boss_hp = frame_boss_hp;
#else
            s->boss_hp = 0xFFFF;
            for (i = 0; i < 14; i++)
                if (enemies[i].flags & 0x80) {
                    if (enemies[i].desc == 0x89E3) thugs++;
                    if (enemies[i].type == 0x0A) s->boss_hp = enemies[i].health;
                }
#endif
#ifdef CHECK_HASH
            {
                unsigned long h = s->check_hash;
                volatile unsigned short *o = obj_built;
                unsigned short k;
                h = check_mix_objs(h, players, PLAYERS, sizeof players[0], __builtin_offsetof(PlayerObj, an));
                h = check_mix_objs(h, enemies, 14, sizeof enemies[0], __builtin_offsetof(Enemy, an));
                for (k = 0; k < 14; k++) {     /* the Bodies as the game reads them after the enemy loop (as sandbox_host:
                                                 * an active solid one whole, any other its base and flags) */
                    const Body *b = &bodies[k];
                    if ((b->flags & 0x88) == 0x88) h = check_mix(h, b, sizeof *b);
                    else { h = check_mix(h, &b->base, sizeof b->base); h = check_mix(h, &b->flags, sizeof b->flags); }
                }
                h = check_mix(h, &world, (unsigned long)((char *)&world.phys - (char *)&world));
                h = check_mix(h, &world.lv, sizeof world.lv);
                if (PLAYERS == 3) h = check_mix(h, &world.player_count, (unsigned long)((char *)&world.shell - (char *)&world.player_count));
                h = check_mix(h, &phys.result, (unsigned long)((char *)&phys.cell_set - (char *)&phys.result));
                h = check_mix(h, &anim_serial, sizeof anim_serial);
                h = check_mix(h, &hud, sizeof hud);
                h = check_mix(h, patch_at, sizeof patch_at);
                h = check_mix(h, patch_val, sizeof patch_val);
                h = check_mix(h, &n_patches, sizeof n_patches);
                h = check_mix(h, &sc2.sx, 4);
                h = check_mix(h, &sc3.sx, 4);
                for (k = 0; k < (unsigned short)(s->objects * 4); k++) h = ((h << 5) | (h >> 27)) + o[k];
                h = ((h << 5) | (h >> 27)) + o[k + 3];      /* the end mark (the entry's other words are stale) */
                s->check_hash = h;
                CHECK_RING[game_frames & 63] = h;
                s->check_frame = game_frames;
            }
            game_frames++;
#endif
#ifndef SKIP_DRAW
            portrait_sprites(obj_built - 4 * OBJ_FRONT);     /* ahead of the frame's list (not in the check's hash) */
#endif
            if (list_blank) {                            /* no sprites (list_blank; the end mark over the */
                obj_end((volatile unsigned short *)obj_ram[obj_back]);   /* portraits' first entry: written again after) */
                pt_forget();
            }
            pal_frame();
            if (title_on || clear_on || hud_top != hud_top_shown || text_want != text_shown || title_left ||
                clear_text_want != clear_text_shown) title_ready = 1;
#ifdef SNAP_BG
            obj_end((volatile unsigned short *)obj_ram[obj_back]);   /* a check (not FF2): no sprites, the layers alone */
#endif
#ifdef LINE_STRESS
            line_stress((volatile unsigned short *)obj_ram[obj_back]);
#endif
            /* the list is whole: the next vblank writes its base, the one after shows its frame (vblank) */
            __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
            list_scroll[0] = (unsigned short)(sc2.sx - OBJ_X0); list_scroll[1] = (unsigned short)(sc2.sy - OBJ_Y0);
            list_scroll[2] = (unsigned short)(sc3.sx - OBJ_X0); list_scroll[3] = (unsigned short)(sc3.sy - OBJ_Y0);
            bg_qready = n_queued;                /* stage 1's copies so far: drawn with this list */
            later_ready();                       /* the copied cells so far: drawn with this list */
            go_ready();                          /* the GO sign's writes so far: drawn with it too */
            obj_early = 1;
            obj_ready = 1;
            __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
            s->time = world.lv.time; s->level = world.level_default;
            s->cam_x = world.cam_x; s->cam_y = world.cam_y; s->scenery = world.lv.scenery;
            s->cam_copy[0] = world.lv.cam_copy[0]; s->cam_copy[1] = world.lv.cam_copy[1];
            s->cam_copy[2] = world.lv.cam_copy[2]; s->cam_copy[3] = world.lv.cam_copy[3];
            s->adc6 = world.adc6; s->phase = world.lv.loop_phase;
            if (level_unported) s->unported_line = (unsigned short)level_unported;
            else if (glue_unported) s->unported_line = (unsigned short)(0x8000 | glue_unported);
            else if (area_unported) s->unported_line = (unsigned short)(0x4000 | (area_unported & 0x3FFF));
            s->p1_x = players[0].x; s->p1_hp = players[0].health; s->thugs = (unsigned short)thugs;
            s->p1_state = (unsigned short)((players[0].state << 8) | players[0].sub); s->p1_hold = players[0].holding;
            s->p2_state = (unsigned short)((players[1].state << 8) | players[1].sub); s->p2_hold = players[1].holding;
            for (i = 0; i < 2 && s->want_targets; i++) {   /* for tools/mame/sandbox.lua's hunt play (not FF2) */
                short bx = 0x7FFF, by = 0, k;
                long best = 0x7FFFFFFFL;
                for (k = 0; k < 14; k++) {
                    const Enemy *e = &enemies[k];
                    short dx, dy;
                    long dist;
                    if (!(e->flags & 0x80) || (e->flags & 0x40) || e->type < 3 || e->type > 0x0F || !e->health) continue;
                    dx = (short)(e->x - players[i].x); dy = (short)(e->y - players[i].y);
                    dist = (long)(dx < 0 ? -dx : dx) + 2L * (dy < 0 ? -dy : dy);
                    if (dist < best) { best = dist; bx = dx; by = dy; }
                }
                if (i == 0) { s->p1_tdx = bx; s->p1_tdy = by; } else { s->p2_tdx = bx; s->p2_tdy = by; }
            }
            s->score = ((unsigned long)players[0].score << 16) | players[0].score_lo;
            s->lives = (unsigned short)((players[0].lives << 8) | players[1].lives);
            s->p2_x = players[1].x; s->p2_hp = players[1].health;
            s->players = (unsigned short)world_players(&world);
            s->hud_layout = hud_layout;
            s->layer_state = (unsigned short)layer_state;
            s->p3_x = players[2].x; s->p3_hp = players[2].health; s->p3_lives = players[2].lives;
            s->p3_state = (unsigned short)((players[2].state << 8) | players[2].sub);
        }
#ifdef PRES_HASH
        if (frame >= 30) pres_hash(s->boot_frame - 1);
#endif
        idle = wait_vblank(v0);
        if (vbl_count - v0 > 1) s->dropped += vbl_count - v0 - 1;
        if (frame < 30) {
            if (idle > s->idle_max) s->idle_max = idle;
        } else {
            unsigned long load;
            if (idle >= s->idle_max) load = 0;
            else if (s->idle_max <= 0xFFFF) {                /* divu.w: the quotient is under 1000 (idle < idle_max) */
                unsigned long q = idle * 1000;
                __asm__("divu.w %1,%0" : "+d"(q) : "d"((unsigned short)s->idle_max) : "cc");
                load = 1000 - (q & 0xFFFF);
            } else load = 1000 - (idle * 1000) / s->idle_max;
            s->load_last = (unsigned short)load;
#ifdef LOAD_SHOW
            load_show((unsigned short)frame, (unsigned short)load);
#endif
            if (load > s->load_max) { s->load_max = (unsigned short)load; s->load_max_frame = frame; }
            s->load_sum += load;
            if (switched) after_switch = 2;  /* the switch frame and the next (vblank streams a screen of columns) */
            if (!run) ;                      /* the attract, the select screen: no area or phase */
            else if (after_switch) after_switch--;
            else {
                short ph = (short)world.lv.loop_phase;
                if (ph < 6) {
                    s->phase_load_sum[ph] += load;
                    s->phase_frames[ph]++;
                    if (load > s->phase_load_max[ph]) s->phase_load_max[ph] = (unsigned short)load;
                }
                if (world.adc6 < 3) {
                    s->area_load_sum[world.adc6] += load;
                    s->area_frames[world.adc6]++;
                    if (load > s->area_load_max[world.adc6]) s->area_load_max[world.adc6] = (unsigned short)load;
                }
            }
        }
        s->frame = ++frame;
    }
    return 0;
}
