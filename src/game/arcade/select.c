/*
 * Character select logic (select.h); the drawing is select_draw.c.
 */
#include "select.h"
#include "hw_inputs.h"

const uint8_t select_order[SELECT_CHARS] = { 1, 0, 2 };

void select_begin(SelectCursor *c, int chr)
{
    uint8_t p;
    for (p = 0; p < SELECT_CHARS - 1 && select_order[p] != chr; p++) ;
    c->active = 1;
    c->done = 0;
    c->pos = p;
    c->chr = select_order[p];
    c->variant = 0;
    c->blink = 0;
}

int select_input(SelectCursor *c, uint8_t pressed, int confirm)
{
    if (!c->active || c->done) return 0;
    c->blink++;
    if (confirm) { c->done = 1; c->blink = 0; return 1; }
    if (pressed & HW_PAD_LEFT) c->pos = (uint8_t)(c->pos ? c->pos - 1 : SELECT_CHARS - 1);
    else if (pressed & HW_PAD_RIGHT) c->pos = (uint8_t)(c->pos + 1 < SELECT_CHARS ? c->pos + 1 : 0);
    else return 0;
    c->chr = select_order[c->pos];
    c->blink = 0;
    return 0;
}

void select_force(SelectCursor *c)
{
    c->done = 1;
    c->blink = 0;
}

int select_variant(uint8_t used)
{
    int v;
    for (v = 0; v < SELECT_VARIANTS; v++)
        if (!(used & (1 << v))) return v;
    return 0;
}
