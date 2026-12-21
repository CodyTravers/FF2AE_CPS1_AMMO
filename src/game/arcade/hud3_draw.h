/*
 * The 3-player HUD's cells as CPS-1 scroll1 cells and sprites
 * (game/engine/hud.h: HudMap3; tiles from tools/convert/build_hud3.py,
 * hud3_assets.h). Each HudMap3 cell is one scroll1 cell at screen column
 * col (scroll1 column col + 8) and HUD row r (scroll1 row r + 4, screen lines
 * 16 + 8r). The object panels' portraits are sprites (16 x 16, unwidened).
 */
#ifndef HUD3_DRAW_H
#define HUD3_DRAW_H

#include <stdint.h>

#include "../engine/hud.h"

/* scroll1 palettes of each panel's own bar and object bar (FF2 palettes 4
 * and 6 in the map's words); colour 2 of each is the bar colour the
 * platform sets (hud_bar_colour) as for the 2-player HUD's 4 + i, 6 + i */
extern const uint8_t hud3_pal_own[3], hud3_pal_obj[3];

/* the panel a screen column belongs to (0-2), -1 for the clock and the gaps */
int hud3_panel_of(int col);
/* an FF2 HUD word in panel k (-1: the clock) -> scroll1 code and attribute
 * (palette; the tiles have their flips baked in). chr: for the panel's own
 * name cells (row 0, panel columns 0-3) and portrait cells (rows 1-2,
 * columns 0-1) the panel's character, whose tiles $04-$07 / $10-$13 then
 * stand for; -1 elsewhere (an object panel naming a player keeps FF2's
 * tiles: Haggar $04-$07, Maki $00-$03, Carlos $08-$0B) */
void hud3_word_cell(uint16_t w, int k, int chr, uint16_t *code, uint16_t *attr);
/* cell (r, col) of the map; chr[k] is panel k's character (the player's, or
 * the select cursor's while it picks) */
void hud3_cell(const HudMap3 *h, int r, int col, const uint8_t chr[3], uint16_t *code, uint16_t *attr);
/* panel k's object portrait: 1 when one shows, with its sprite (code,
 * palette, screen x, y of the top left); portrait = HudPanel.portrait */
int hud3_portrait(const HudMap3 *h, int k, uint8_t portrait, uint16_t *code, uint16_t *pal, int *x, int *y);

#endif
