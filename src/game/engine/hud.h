/* FF2's HUD contents (docs/re/hud.md): four rows of 32 tiles in FF2's own
 * tilemap words (tile | palette << 10 | priority << 13 | flips << 14), which
 * the platform layer draws with FF2's converted HUD tiles. */
#ifndef HUD_H
#define HUD_H

#include "../ai/ff2_world.h"

#define HUD_ROWS 4
#define HUD_COLS 32

typedef struct { uint16_t w[HUD_ROWS][HUD_COLS]; } HudMap;

/* Start from FF2's layout (names, labels, portraits). */
void hud_init(HudMap *h, const uint16_t template_words[HUD_ROWS * HUD_COLS]);
/* This frame's scores, lives, health bars and time. */
void hud_frame(HudMap *h, const World *w);
/* hud_frame's parts, each writing its own cells only (none shared): a player's
 * health bar ($82:CB93), lives ($82:CC98), score ($82:CC31), and the clock
 * ($82:C94F); hud_frame runs the three for each player in play, then the clock. */
struct PlayerObj;
void hud_bar(HudMap *h, const struct PlayerObj *p);
void hud_lives(HudMap *h, const struct PlayerObj *p);
void hud_score(HudMap *h, const struct PlayerObj *p);
void hud_clock(HudMap *h, uint8_t time);
/* the same in 2-player panel `slot` (0, 1) whatever the player's number: with
 * two players in play the 2-player HUD shows them in player order
 * (shell_hud_layout), so player 3 may take slot 1; hud_bar(h, p) is
 * hud_bar_at(h, p->index, p). The object panel functions take the slot as
 * their index. */
void hud_bar_at(HudMap *h, int slot, const struct PlayerObj *p);
void hud_lives_at(HudMap *h, int slot, const struct PlayerObj *p);
void hud_score_at(HudMap *h, int slot, const struct PlayerObj *p);

/* $82:CB0E: a health bar's colour 2 (SNES BGR555) for health h:
 * $82:E9E7[$82:E9F7[min(h / 8, 63)]] */
uint16_t hud_bar_colour(uint16_t h);

/* The other half of a player's panel ($82:CEAF / $82:CEB4, state at $0112 /
 * $012D): the last object the player hit, was hit by ($82:CDF3 queues it),
 * holds, or the stage's boss: its portrait (two by two tiles, $2C18 + 4 x
 * player, the graphics $7F:D800 + id x 64), its name and its health bar
 * (h-flipped, palette 6 + player), cleared 60 frames after the last
 * change; a portrait blinks with tiles $0C-$0F once the health is 0. */
typedef struct { uint16_t now, shown, obj; } HudHit;
typedef struct {
    uint8_t busy, state, sub, timer, portrait;   /* $01, $02, $03, $04, $06 */
    uint16_t obj, own;                           /* $0A: shown object, $0C: own +6F seen */
    uint16_t max, shown, now;                    /* $0E, $10, $12 */
    uint16_t record;                             /* $14: name record (bank $82) */
    HudHit q[8];                                 /* $D86F / $D89F */
    uint8_t wr, rd;                              /* $19, $1A (entries) */
    uint16_t colour;                             /* the bar colour last set (CD0A: $2072 + 8 x player) */
    uint8_t colour_set;                          /* 1 after a bar colour change, for the platform */
    uint8_t drawn;                               /* 1 after the bar or name cells were written, for the platform */
    uint8_t face;                                /* 1 after the portrait cells were written */
    uint16_t name;                               /* the record whose name the cells hold, 0 when cleared */
} HudPanel;
/* what the panel reads of an object: +6B, +6D, +6F, the name record
 * (word at [+75] + $20) */
typedef struct { uint16_t max, health, shown, record; } HudObj;
typedef int (*HudObjGet)(uint16_t obj, HudObj *o);
void hud_panel_init(HudPanel *pp);                                   /* $82:CE3D */
void hud_panel_hit(HudPanel *pp, uint16_t obj, uint16_t now, uint16_t shown);   /* $82:CDF3 */
/* one frame for player `index`: active = its +00 bit 7, held = its +73,
 * boss = $D73D, tick = $ADC8 */
void hud_panel_frame(HudPanel *pp, HudMap *h, int index, int active, uint16_t held, uint16_t boss,
                     uint8_t tick, HudObjGet get);
/* the panel's cells as $82:CDD0 + $82:CD4A leave them (portrait, bar, name cleared) */
void hud_panel_clear(HudMap *h, int index);
/* a name ($82:CDB1) and a bar ($82:CD0A's tiles) in player index's panel, for the
 * asset enumeration too */
void hud_panel_name(HudMap *h, int index, uint16_t record);
void hud_panel_bar(HudMap *h, int index, uint16_t max, uint16_t health);

/* ---- the 3-player layout (docs/re/hud.md "Three players") ----
 * With a third player the HUD is one row of three panels and the clock at
 * CPS-1 pixels (not widened): 48 screen columns, each cell one FF2 HUD word
 * drawn as one scroll1 cell. Each panel is FF2's player 1 panel (FF2 columns
 * 1-13: name, score, portrait, health bar, lives, and the object panel below
 * the bar: its bar on row 2, its name on row 3, its portrait right of the bar)
 * at its own column, in player 1's tiles and palettes; the platform draws
 * panel k's own bar in HUD3_PAL_OWN[k], its object bar in HUD3_PAL_OBJ[k],
 * and the name and portrait tiles ($04-$07, $10-$13) of panel k's character
 * (tools/convert/build_hud3.py). */
#define HUD3_COLS 48
#define HUD3_PANEL_COLS 13
#define HUD3_TIME_COL 15               /* FF2 columns 14-17 (TIME, the clock) */
extern const uint8_t hud3_panel_col[3];  /* screen column of each panel's FF2 column 1: 1, 20, 34 */
typedef struct { uint16_t w[HUD_ROWS][HUD3_COLS]; } HudMap3;

/* from FF2's template (as hud_init takes it): the clock block and three
 * panels, their object panels cleared ($82:D000) */
void hud3_init(HudMap3 *h, const uint16_t template_words[HUD_ROWS * HUD_COLS]);
/* panel k's own parts, as hud_bar, hud_lives, hud_score for player 1 */
void hud3_bar(HudMap3 *h, int k, const struct PlayerObj *p);
void hud3_lives(HudMap3 *h, int k, const struct PlayerObj *p);
void hud3_score(HudMap3 *h, int k, const struct PlayerObj *p);
void hud3_clock(HudMap3 *h, uint8_t time);
/* the panels of the players in play (pl[k] null or +00 bit 7 clear: left
 * as they are), then the clock */
void hud3_frame(HudMap3 *h, const struct PlayerObj *const pl[3], uint8_t time);
/* panel k's object panel, as hud_panel_frame for player 1's (its portrait
 * words are $2C18-$2C1B, the platform's sprite) */
void hud3_panel_frame(HudPanel *pp, HudMap3 *h, int k, int active, uint16_t held, uint16_t boss,
                      uint8_t tick, HudObjGet get);
void hud3_panel_clear(HudMap3 *h, int k);
void hud3_panel_name(HudMap3 *h, int k, uint16_t record);
void hud3_panel_bar(HudMap3 *h, int k, uint16_t max, uint16_t health);

/* a panel whose player is not in play: the arcade shell's message in place of
 * the player's parts (both layouts draw these cells natively, CPS-1 pixels).
 * msg: HUD_MSG_*; digit: the countdown for CONTINUE and SELECT. In SELECT the
 * panel shows the name and portrait tiles of character chr (the platform
 * draws panel k's character tiles from chr). */
enum { HUD_MSG_NONE, HUD_MSG_INSERT_COIN, HUD_MSG_PUSH_START, HUD_MSG_FREE_PLAY, HUD_MSG_CONTINUE,
       HUD_MSG_GAME_OVER, HUD_MSG_SELECT };
void hud3_message(HudMap3 *h, int k, int msg, int digit);
/* the message's cells alone: HUD_ROWS rows of HUD3_PANEL_COLS FF2 words, for
 * a 2-player panel too (the platform draws them at that panel's screen
 * columns, unwidened) */
void hud_message_cells(uint16_t out[HUD_ROWS][HUD3_PANEL_COLS], int msg, int digit);
/* the template's panel words (player 1's columns 1-13) for a panel back in
 * play after a message */
void hud3_panel_restore(HudMap3 *h, int k, const uint16_t template_words[HUD_ROWS * HUD_COLS]);

/* the clock's big digit d ($82:C94F's tiles): words top left, top right,
 * bottom left, bottom right (the select screen's clock too) */
void hud_big_digit(uint8_t d, uint16_t w[4]);

/* the bonus stages' tallies ($82:D060): a player's tally t (3 BCD bytes, low first; FF2's at
 * $D8CF / $D8D2) as five big digits (palette $1C: words ($1C00 | $82:E967[d]) << 1, + 1, + $10,
 * + $11) over HUD rows 2-3: in 2-player panel `slot` from buffer offset $82:F907[slot] ($86, $A8),
 * in 3-player panel k from player 1's offset in that panel. hud_car_digit: digit i (0 the
 * ten-thousands) of t as $82:D0B5 takes it. */
void hud_car_digits(HudMap *h, int slot, const uint8_t t[3]);
void hud3_car_digits(HudMap3 *h, int k, const uint8_t t[3]);
uint8_t hud_car_digit(const uint8_t t[3], int i);

/* which layout: 2 (the widened 2-player HUD) or 3 */
#define HUD_LAYOUT_2P 2
#define HUD_LAYOUT_3P 3

#endif
