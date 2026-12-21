/*
 * The test / service menu's logic (test_menu.h; docs/m6_test_menu.md). The
 * controls are Mega Man: The Power Battle's, read in MAME: player 1's stick up
 * and down and button 1 in the menu; 1P START with 2P START leaves a screen; the
 * sound test's code by player 1's stick, button 1 sends it, button 2 stops; the
 * output test's buttons toggle the coin lockouts and drive the counters; the DIP
 * guide's values by player 1's stick and buttons, leaving it only when the
 * switches are set as the guide shows (C8, Game Mode, not checked).
 */
#include "test_menu.h"
#include "hw_inputs.h"

#define START_BOTH (HW_SYS_START1 | HW_SYS_START2)
#define PAD3_BUTTON3 0x40

/* the DIP items (pack_mister.py's DIPS: name, first bit, bits; a value is the switches' bits, Off = 1, as
 * the MRA numbers its ids) */
typedef struct {
    const char *name;
    uint8_t bit, bits;
    const char *const *text;
} DipItem;

static const char *const t_coin[8] = { "4 COINS 1 CREDIT", "3 COINS 1 CREDIT", "2 COINS 1 CREDIT", "1 COIN 6 CREDITS",
                                       "1 COIN 4 CREDITS", "1 COIN 3 CREDITS", "1 COIN 2 CREDITS", "1 COIN 1 CREDIT" };
static const char *const t_on_off[2] = { "ON", "OFF" };
static const char *const t_off_on[2] = { "OFF", "ON" };
static const char *const t_no_yes[2] = { "NO", "YES" };
static const char *const t_diff[8] = { "5 MEDIUM", "6 HARD", "7 HARDER", "8 HARDEST", "1 EASIEST", "2 EASIER", "3 EASY",
                                       "4 NORMAL" };
static const char *const t_diff2[4] = { "3 HARD", "4 HARDEST", "1 EASY", "2 NORMAL" };
static const char *const t_life[4] = { "NONE", "100K EVERY 200K", "200K", "100K" };
static const char *const t_lives[4] = { "1", "4", "3", "2" };
static const char *const t_players[2] = { "3", "2" };

static const DipItem dip_items[TM_DIP_ITEMS] = {
    { "COIN A", 0, 3, t_coin },
    { "COIN B", 3, 3, t_coin },
    { "2 CREDITS TO START", 6, 1, t_on_off },
    { "INFINITE TIME", 7, 1, t_on_off },
    { "DIFFICULTY", 8, 3, t_diff },
    { "DIFFICULTY 2", 11, 2, t_diff2 },
    { "EXTRA LIFE", 13, 2, t_life },
    { "PLAYERS HIT EACH OTHER", 15, 1, t_no_yes },
    { "LIVES", 16, 2, t_lives },
    { "FREE PLAY", 18, 1, t_on_off },
    { "FREEZE", 19, 1, t_on_off },
    { "PLAYERS", 20, 1, t_players },
    { "DEMO SOUNDS", 21, 1, t_off_on },
    { "ALLOW CONTINUE", 22, 1, t_no_yes },
};

const char *tm_dip_name(int item) { return dip_items[item].name; }
const char *tm_dip_text(int item, int value) { return dip_items[item].text[value]; }

int tm_dip_live(int item, const uint8_t dsw[3])
{
    const DipItem *d = &dip_items[item];
    return (uint8_t)~dsw[d->bit >> 3] >> (d->bit & 7) & ((1 << d->bits) - 1);
}

void tm_dip_want(const TestMenu *t, const uint8_t dsw[3], uint8_t want[3])
{
    int k;
    want[0] = dsw[0]; want[1] = dsw[1]; want[2] = dsw[2];
    for (k = 0; k < TM_DIP_ITEMS; k++) {
        const DipItem *d = &dip_items[k];
        uint8_t m = (uint8_t)(((1 << d->bits) - 1) << (d->bit & 7));
        uint8_t on = (uint8_t)((uint8_t)(~t->guide[k] << (d->bit & 7)) & m);
        want[d->bit >> 3] = (uint8_t)((want[d->bit >> 3] & ~m) | on);
    }
}

int tm_dip_item_of(int bank, int sw)
{
    int k, b = bank * 8 + sw;
    for (k = 0; k < TM_DIP_ITEMS; k++)
        if (b >= dip_items[k].bit && b < dip_items[k].bit + dip_items[k].bits) return k;
    return -1;
}

static void guide_from(TestMenu *t, const uint8_t dsw[3])
{
    int k;
    for (k = 0; k < TM_DIP_ITEMS; k++) t->guide[k] = (uint8_t)tm_dip_live(k, dsw);
}

void tm_init(TestMenu *t, const uint8_t dsw[3], int boot)
{
    uint8_t *b = (uint8_t *)t;
    unsigned i;
    for (i = 0; i < sizeof *t; i++) b[i] = 0;
    t->screen = boot ? TM_BOOT : TM_MENU;
    t->redraw = 1;
    t->sound = -1;
    t->prev_sys = 0xFFFF;                     /* what is held on entry is not a press */
    t->prev_pad[0] = t->prev_pad[1] = t->prev_pad[2] = 0xFF;
    guide_from(t, dsw);
}

void tm_back(TestMenu *t)
{
    t->screen = TM_MENU;
    t->redraw = 1;
}

/* a direction's press, or its repeat while held (the sound code, the DIP values) */
static int dir_step(TestMenu *t, uint8_t held_dirs, uint8_t pressed, uint8_t dir)
{
    if (pressed & dir) { t->held_dir = dir; t->held = 0; return 1; }
    if (!(held_dirs & dir) || t->held_dir != dir) return 0;
    if (++t->held < TM_REPEAT_FIRST) return 0;
    if (t->held >= TM_REPEAT_FIRST + TM_REPEAT_EVERY) t->held = TM_REPEAT_FIRST;
    return t->held == TM_REPEAT_FIRST;
}

static void leave_screen(TestMenu *t)
{
    if (t->screen == TM_SOUND) t->sound = 0x00;               /* the sound test's sounds stopped */
    t->screen = TM_MENU;
    t->redraw = 1;
}

void tm_frame(TestMenu *t, const TestInput *in)
{
    uint16_t sys_new = (uint16_t)(in->sys & ~t->prev_sys);
    uint8_t p1 = (uint8_t)(in->pad[0] & ~t->prev_pad[0]), p2 = (uint8_t)(in->pad[1] & ~t->prev_pad[1]);
    uint8_t p3 = (uint8_t)(in->pad[2] & ~t->prev_pad[2]);
    int both = (in->sys & START_BOTH) == START_BOTH && (sys_new & START_BOTH);
    t->sound = -1;
    if (t->ctr[0]) t->ctr[0]--;
    if (t->ctr[1]) t->ctr[1]--;
    if (t->refuse) t->refuse--;
    switch (t->screen) {
    case TM_MENU:
        if (p1 & HW_PAD_UP) { t->cursor = (uint8_t)(t->cursor ? t->cursor - 1 : TM_ITEMS - 1); t->redraw |= 2; }
        if (p1 & HW_PAD_DOWN) { t->cursor = (uint8_t)(t->cursor == TM_ITEMS - 1 ? 0 : t->cursor + 1); t->redraw |= 2; }
        if (p1 & HW_PAD_BUTTON1) {
            if (t->cursor == TM_ITEMS - 1) {                  /* 8 EXIT: with C8 On the menu again (Mega Man) */
                if (in->dsw[2] & 0x80) { t->cursor = 0; t->redraw = 1; }
                else t->exit = 1;
                break;
            }
            t->screen = (uint8_t)(TM_INPUT + t->cursor);
            t->redraw = 1;
            if (t->screen == TM_OUTPUT) { t->lock = 0; t->ctr[0] = t->ctr[1] = 0; }
            if (t->screen == TM_DIP) { guide_from(t, in->dsw); t->dip_cur = 0; t->refuse = 0; }
        }
        break;
    case TM_INPUT:
    case TM_COLOR:
    case TM_DOT:
        if (both) leave_screen(t);
        break;
    case TM_OUTPUT:
        if (p1 & HW_PAD_BUTTON1) t->lock ^= 1;
        if (p2 & HW_PAD_BUTTON1) t->lock ^= 2;
        if (p3 & HW_PAD_BUTTON1) t->lock ^= 4;
        if (p1 & HW_PAD_BUTTON2) t->ctr[0] = TM_COUNTER_TIME;
        if (p2 & HW_PAD_BUTTON2) t->ctr[1] = TM_COUNTER_TIME;
        if (both) leave_screen(t);
        break;
    case TM_SOUND: {
        uint8_t h = in->pad[0];
        if (dir_step(t, h, p1, HW_PAD_UP)) t->code = (uint8_t)(t->code + 0x01);
        if (dir_step(t, h, p1, HW_PAD_DOWN)) t->code = (uint8_t)(t->code - 0x01);
        if (dir_step(t, h, p1, HW_PAD_RIGHT)) t->code = (uint8_t)(t->code + 0x10);
        if (dir_step(t, h, p1, HW_PAD_LEFT)) t->code = (uint8_t)(t->code - 0x10);
        if (p1 & HW_PAD_BUTTON1) t->sound = t->code;          /* REQUEST */
        if (p1 & HW_PAD_BUTTON2) t->sound = 0x00;             /* STOP: the driver's stop all */
        if (both) leave_screen(t);
        break;
    }
    case TM_DIP: {
        int k = t->dip_cur, n = 1 << dip_items[k].bits;
        if (p1 & HW_PAD_UP) t->dip_cur = (uint8_t)(k ? k - 1 : TM_DIP_ITEMS - 1);
        if (p1 & HW_PAD_DOWN) t->dip_cur = (uint8_t)(k == TM_DIP_ITEMS - 1 ? 0 : k + 1);
        if (p1 & (HW_PAD_RIGHT | HW_PAD_BUTTON1)) t->guide[k] = (uint8_t)((t->guide[k] + 1) & (n - 1));
        if (p1 & (HW_PAD_LEFT | HW_PAD_BUTTON2)) t->guide[k] = (uint8_t)((t->guide[k] + n - 1) & (n - 1));
        if (both) {
            uint8_t want[3];
            tm_dip_want(t, in->dsw, want);
            if (want[0] == in->dsw[0] && want[1] == in->dsw[1] && want[2] == in->dsw[2]) leave_screen(t);
            else t->refuse = TM_REFUSE_TIME;
        }
        break;
    }
    default:                                                  /* TM_BOOT, TM_MEMORY: the platform's */
        break;
    }
    t->prev_sys = in->sys;
    t->prev_pad[0] = in->pad[0]; t->prev_pad[1] = in->pad[1]; t->prev_pad[2] = in->pad[2];
}

uint16_t tm_coinctrl(const TestMenu *t)
{
    uint16_t w;
    if (t->screen == TM_INPUT) return HW_COINCTRL_UNLOCK;
    if (t->screen != TM_OUTPUT) return 0;
    w = (uint16_t)(HW_COINCTRL_UNLOCK & ~((t->lock & 3) << 10));
    if (t->ctr[0]) w |= HW_COINCTRL_CTR1;
    if (t->ctr[1]) w |= HW_COINCTRL_CTR2;
    return w;
}

uint16_t tm_coin3ctrl(const TestMenu *t)
{
    if (t->screen == TM_INPUT || (t->screen == TM_OUTPUT && !(t->lock & 4))) return 0x000A;
    return 0x0008;
}
