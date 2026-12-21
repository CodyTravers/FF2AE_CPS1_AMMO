/*
 * The character select screen's drawing (select.h; tiles from
 * tools/convert/build_select.py, select_assets.h): FF2's screen on scroll2,
 * the players' cursor frames as sprites, the clock in the HUD's big digits
 * on scroll1.
 */
#include "select.h"
#include "select_assets.h"
#include "hud3_draw.h"

#define CLOCK_COL 44                  /* screen columns 44-47, rows 1-2 (lines 8-23), right of the title */
#define CLOCK_ROW 1

void select_draw_screen(const SelectDraw *d)
{
    int bx, by;
    for (by = 0; by < SELECT_BG_H; by++)
        for (bx = 0; bx < SELECT_BG_W; bx++)
            d->sc2(d->ctx, bx, by, select_bg_code[by * SELECT_BG_W + bx], select_bg_pal[by * SELECT_BG_W + bx]);
}

static void frame(const SelectDraw *d, int pos, int player)
{
    const SelectTile *t = select_frame[player];
    int i;
    for (i = 0; i < SELECT_FRAME_TILES && t[i].code; i++)
        d->spr(d->ctx, select_frame_x[pos] + t[i].dx, SELECT_FRAME_Y + t[i].dy, t[i].code, 0);
}

void select_draw_cursors(const SelectDraw *d, const SelectCursor cur[3], int seconds, uint8_t tick)
{
    int pos, k, n, pick;
    for (pos = 0; pos < SELECT_CHARS; pos++) {
        int on[3];
        for (k = 0, n = 0; k < 3; k++)
            if (cur[k].active && cur[k].pos == pos) on[n++] = k;
        if (!n) continue;
        pick = on[0];
        if (n > 1) {                                              /* players on one portrait take turns, half a second each */
            uint8_t t = (uint8_t)(tick >> 5);
            while (t >= n) t = (uint8_t)(t - n);
            pick = on[t];
        }
        if (!cur[pick].done && (tick & 8)) continue;              /* a cursor still moving flashes */
        frame(d, pos, pick);
    }
    if (seconds >= 0) {
        uint16_t w[4], code, attr;
        uint8_t dig[2];
        int i;
        for (dig[0] = 0, dig[1] = (uint8_t)seconds; dig[1] >= 10; dig[1] = (uint8_t)(dig[1] - 10)) dig[0]++;
        for (i = 0; i < 2; i++) {
            hud_big_digit(dig[i], w);
            hud3_word_cell(w[0], -1, 0, &code, &attr); d->sc1(d->ctx, CLOCK_COL + 2 * i, CLOCK_ROW, code, attr);
            hud3_word_cell(w[1], -1, 0, &code, &attr); d->sc1(d->ctx, CLOCK_COL + 2 * i + 1, CLOCK_ROW, code, attr);
            hud3_word_cell(w[2], -1, 0, &code, &attr); d->sc1(d->ctx, CLOCK_COL + 2 * i, CLOCK_ROW + 1, code, attr);
            hud3_word_cell(w[3], -1, 0, &code, &attr); d->sc1(d->ctx, CLOCK_COL + 2 * i + 1, CLOCK_ROW + 1, code, attr);
        }
    }
}
