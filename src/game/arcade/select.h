/*
 * Character select: each joining player picks Haggar, Maki or Carlos with a
 * cursor of its own (left / right, button 1 or Start to take it); a timer
 * picks the character under the cursor when it runs out. Two or three
 * players on one character get palette variants 0, 1, 2 in the order they
 * picked (0: FF2's colours, 1: FF2's second-player colours, 2: the third
 * set; tools/convert/build_palettes3.py).
 *
 * The full screen (before a game) is drawn from FF2's own select screen
 * (tools/convert/build_select.py: select_assets.h) through SelectDraw, so the
 * same code draws into the CPS-1 tilemaps or, on the PC, into a picture
 * (tools/arcade/select_render.c).
 */
#ifndef SELECT_H
#define SELECT_H

#include <stdint.h>

#define SELECT_CHARS 3
/* FF2's character numbers (player +03): 0 Maki, 1 Haggar, 2 Carlos; the
 * screen shows Haggar, Maki, Carlos from the left: the character at screen
 * position 0-2 */
extern const uint8_t select_order[SELECT_CHARS];
#define SELECT_VARIANTS 3
#define SELECT_TIME 15                /* seconds on the full screen's clock */
#define SELECT_PANEL_TIME 10          /* seconds for a player joining a running game */

typedef struct {
    uint8_t active;                   /* the player is selecting */
    uint8_t done;                     /* picked */
    uint8_t pos;                      /* the cursor: screen position 0-2 */
    uint8_t chr;                      /* the character there (select_order[pos]) */
    uint8_t variant;                  /* set by the pick */
    uint8_t blink;                    /* frames since the last move (the frame's flash) */
} SelectCursor;

/* a new cursor starting on FF2 character chr */
void select_begin(SelectCursor *c, int chr);
/* one frame: pad bits newly pressed (HW_PAD_*), confirm = button 1 or Start
 * newly pressed; returns 1 on the frame the pick is taken */
int select_input(SelectCursor *c, uint8_t pressed, int confirm);
/* take the pick now (time out) */
void select_force(SelectCursor *c);
/* the palette variant for a pick of chr when `used` has bit v set for every
 * variant other players on chr hold: the lowest free one */
int select_variant(uint8_t used);

/* ---- drawing (select_draw.c; select_assets.h from build_select.py) ----
 * Positions are on the 384 x 224 picture; the platform turns them into its
 * tilemap and sprite coordinates and loads the screen's palettes
 * (select_sc2_pal as scroll2 palettes 0-31, select_obj_pal as sprite
 * palette 0) while the screen shows. */
typedef struct {
    void *ctx;
    /* a scroll2 16 x 16 cell at screen block (bx 0-23, by 0-13), palette 0-31 */
    void (*sc2)(void *ctx, int bx, int by, uint16_t code, uint16_t pal);
    /* a 16 x 16 sprite with its top left at screen (x, y), palette 0-31;
     * sprites given first are in front */
    void (*spr)(void *ctx, int x, int y, uint16_t code, uint16_t pal);
    /* a scroll1 8 x 8 cell at screen column 0-47, row 0-27 (the HUD's tiles
     * and palettes, hud3_draw.h) */
    void (*sc1)(void *ctx, int col, int row, uint16_t code, uint16_t pal);
} SelectDraw;
/* the screen's static parts: FF2's title, names, portraits, heights and weights */
void select_draw_screen(const SelectDraw *d);
/* each frame: the players' cursor frames ("1.PLAYER" .. "3.PLAYER"; a frame
 * still moving flashes, a picked one is steady; players on one portrait
 * take turns) and the clock (seconds, -1 none) */
void select_draw_cursors(const SelectDraw *d, const SelectCursor cur[3], int seconds, uint8_t tick);

#endif
