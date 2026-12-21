/*
 * The test / service menu's logic (docs/m6_test_menu.md): Mega Man: The Power
 * Battle's test mode (CPS-1), with this game's three players, three coin slots
 * and DIP sheet. It holds no hardware: each frame the platform passes the
 * inputs, sends `sound` to the sound latch, writes the coin control words and
 * draws the screen (redraw: the whole screen is to be drawn again). The memory
 * check and the power-on RAM check are the platform's (TM_MEMORY, TM_BOOT): it
 * calls tm_back when one is done. Freestanding C (no library calls).
 */
#ifndef TEST_MENU_H
#define TEST_MENU_H

#include <stdint.h>

/* screens: the menu's items 1-7 in order after TM_MENU; 8 EXIT is not a screen */
enum { TM_BOOT, TM_MENU, TM_INPUT, TM_OUTPUT, TM_SOUND, TM_COLOR, TM_DOT, TM_DIP, TM_MEMORY };
#define TM_ITEMS 8
#define TM_DIP_ITEMS 14
#define TM_REFUSE_TIME 180        /* frames "Undifined dip_switch!!" shows after a refused exit */
#define TM_COUNTER_TIME 7         /* frames a counter is driven (Mega Man's output test) */
#define TM_REPEAT_FIRST 20        /* a held direction repeats after this many frames, */
#define TM_REPEAT_EVERY 4         /* then every this many */

/* one frame of inputs, active high */
typedef struct {
    uint16_t sys;                 /* $800018's bits (hw_inputs.h HW_SYS_*) */
    uint8_t pad[3];               /* players 1-2: HW_PAD_* and button 3 ($40); player 3: its byte (coin 3 $40, start 3 $80) */
    uint8_t dsw[3];               /* DIP banks A, B, C, On = 1 */
} TestInput;

typedef struct {
    uint8_t screen;               /* TM_* */
    uint8_t cursor;               /* the menu's item, 0-7 */
    uint8_t dip_cur;              /* the DIP guide's item */
    uint8_t guide[TM_DIP_ITEMS];  /* the guide's value of each item (its switch value, Off = 1) */
    uint8_t refuse;               /* frames of the refused exit's message left */
    uint8_t code;                 /* the sound test's code */
    uint8_t lock;                 /* output test: bit k coin slot k + 1 locked */
    uint8_t ctr[2];               /* output test: frames counter 1 / 2 is still driven */
    uint8_t held;                 /* frames the direction in `held_dir` has been held */
    uint8_t held_dir;
    uint8_t redraw;               /* the whole screen is to be drawn (set on every change of screen) */
    uint8_t exit;                 /* leave test mode */
    int16_t sound;                /* a sound latch value to send this frame, -1 none */
    uint16_t prev_sys;
    uint8_t prev_pad[3];
} TestMenu;

void tm_init(TestMenu *t, const uint8_t dsw[3], int boot);
void tm_frame(TestMenu *t, const TestInput *in);
/* the platform's check is done: the menu again */
void tm_back(TestMenu *t);
/* the coin control word ($800030: lockouts released 1-2 at bits 10-11, counters 1-2 at bits 8-9) and
 * the coin 3 lockout word ($800174: bit 1 released, bit 3 coin 4 released) for this frame: coins locked
 * on every screen but the input test (released, so the coin switches read on every model) and the
 * output test (released unless its COIN LOCK items lock them) */
uint16_t tm_coinctrl(const TestMenu *t);
uint16_t tm_coin3ctrl(const TestMenu *t);

/* the DIP guide: the items' names and value texts (pack_mister.py's MRA, Mega Man's wording) */
const char *tm_dip_name(int item);
const char *tm_dip_text(int item, int value);
int tm_dip_live(int item, const uint8_t dsw[3]);           /* the item's value as the switches stand */
/* the banks (On = 1) the guide wants: the live banks with every item's switches as the guide has them */
void tm_dip_want(const TestMenu *t, const uint8_t dsw[3], uint8_t want[3]);
/* switch k of bank b in item order: which item holds it, -1 none (C8, Game Mode) */
int tm_dip_item_of(int bank, int sw);

#endif
