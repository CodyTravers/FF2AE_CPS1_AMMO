/*
 * The 3-player HUD's cells (hud3_draw.h).
 */
#include "hud3_draw.h"
#include "hud3_assets.h"
#include "hud_assets.h"

const uint8_t hud3_pal_own[3] = { 4, 5, HUD3_PAL_OWN3 };
const uint8_t hud3_pal_obj[3] = { 6, 7, HUD3_PAL_OBJ3 };

int hud3_panel_of(int col)
{
    int k;
    for (k = 0; k < 3; k++)
        if (col >= hud3_panel_col[k] && col < hud3_panel_col[k] + HUD3_PANEL_COLS) return k;
    return -1;
}

void hud3_word_cell(uint16_t w, int k, int chr, uint16_t *code, uint16_t *attr)
{
    uint16_t t = (uint16_t)(w & 0x3FF), pal = (uint16_t)((w >> 10) & 7);
    if ((t >= 0x18 && t <= 0x1B) || (t >= 0x0C && t <= 0x0F)) {  /* the object portrait: a sprite over a blank cell */
        w = 0x2C20;
        t = 0x20;
        pal = 3;
    }
    if (chr >= 0 && t >= 0x04 && t <= 0x07) *code = hud3_char_code[chr][t - 0x04];
    else if (chr >= 0 && t >= 0x10 && t <= 0x13) *code = hud3_char_code[chr][4 + t - 0x10];
    else *code = hud3_code[t | ((w >> 4) & 0xC00)];
    if (!*code) *code = 0x4BFF;                                   /* not converted: blank */
    if (k >= 0 && pal == 4) pal = hud3_pal_own[k];
    else if (k >= 0 && pal == 6) pal = hud3_pal_obj[k];
    *attr = pal;
}

void hud3_cell(const HudMap3 *h, int r, int col, const uint8_t chr[3], uint16_t *code, uint16_t *attr)
{
    int k = hud3_panel_of(col), rel = k >= 0 ? col - hud3_panel_col[k] : 99;
    int own = (r == 0 && rel < 4) || ((r == 1 || r == 2) && rel < 2);   /* the player's name and portrait cells */
    hud3_word_cell(h->w[r][col], k, own ? chr[k] : -1, code, attr);
}

int hud3_portrait(const HudMap3 *h, int k, uint8_t portrait, uint16_t *code, uint16_t *pal, int *x, int *y)
{
    uint16_t t = (uint16_t)(h->w[1][hud3_panel_col[k] + 11] & 0x3FC);
    int id = t == 0x18 ? portrait : t == 0x0C ? 32 : -1;
    if (id < 0 || id > 32) return 0;
    *code = (uint16_t)(HUD3_PORTRAIT_CODE + id);
    *pal = (uint16_t)(HUD_PORTRAIT_PAL + (id == 32));
    *x = (hud3_panel_col[k] + 11) * 8;
    *y = 16 + 8;
    return 1;
}
