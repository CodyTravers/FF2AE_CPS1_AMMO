/*
 * PC unit test of the test / service menu's logic (game/arcade/test_menu.c): the menu's moves and
 * items, leaving a screen, EXIT with C8 On and Off, the sound test's codes and repeat, the output
 * test's lockouts and counters, the DIP guide's values, wanted switches and refused exit.
 * usage: tools/arcade/run_shell_test.sh
 */
#include <stdio.h>
#include <string.h>

#include "../../game/arcade/test_menu.h"
#include "../../game/arcade/hw_inputs.h"

static int fails, checks;
#define CHECK(cond, what) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)

static TestMenu t;
static TestInput in;
static int16_t last_sound;

static void frame(void) { tm_frame(&t, &in); if (t.sound >= 0) last_sound = t.sound; }
static void frames(int n) { while (n--) frame(); }
static void tap(uint8_t *f, uint8_t bit) { *f |= bit; frame(); *f &= (uint8_t)~bit; frame(); }
static void tap_sys(uint16_t bits) { in.sys |= bits; frame(); in.sys &= (uint16_t)~bits; frame(); }
static void leave(void) { tap_sys(HW_SYS_START1 | HW_SYS_START2); }

static void start(const uint8_t dsw[3], int boot)
{
    memset(&in, 0, sizeof in);
    memcpy(in.dsw, dsw, 3);
    tm_init(&t, dsw, boot);
    frame();
    last_sound = -1;
}

int main(void)
{
    static const uint8_t factory[3] = { 0, 0, 0 }, test_on[3] = { 0, 0, 0x80 };
    uint8_t want[3];
    int i;

    start(test_on, 1);
    CHECK(t.screen == TM_BOOT, "C8 at power-on: the RAM check first");
    tm_back(&t);
    CHECK(t.screen == TM_MENU && t.cursor == 0, "then the menu on 1");
    tap(&in.pad[0], HW_PAD_UP);
    CHECK(t.cursor == 7, "up from 1 wraps to 8 EXIT");
    tap(&in.pad[0], HW_PAD_DOWN);
    CHECK(t.cursor == 0, "down from 8 wraps to 1");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(t.screen == TM_INPUT && tm_coinctrl(&t) == HW_COINCTRL_UNLOCK && tm_coin3ctrl(&t) == 0x000A,
          "1 INPUT: coins released");
    tap_sys(HW_SYS_START1);
    tap_sys(HW_SYS_START2);
    CHECK(t.screen == TM_INPUT, "one start at a time does not leave");
    leave();
    CHECK(t.screen == TM_MENU && t.cursor == 0 && tm_coinctrl(&t) == 0 && tm_coin3ctrl(&t) == 0x0008,
          "1P + 2P START: the menu, the cursor kept, coins locked");

    /* the output test */
    tap(&in.pad[0], HW_PAD_DOWN);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(t.screen == TM_OUTPUT && tm_coinctrl(&t) == 0x0C00 && tm_coin3ctrl(&t) == 0x000A, "2 OUTPUT: coins released");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(tm_coinctrl(&t) == 0x0800, "1P SHOT1: coin 1 locked");
    tap(&in.pad[1], HW_PAD_BUTTON1);
    tap(&in.pad[2], HW_PAD_BUTTON1);
    CHECK(tm_coinctrl(&t) == 0x0000 && tm_coin3ctrl(&t) == 0x0008, "2P / 3P SHOT1: coins 2 and 3 locked");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(tm_coinctrl(&t) == 0x0400, "1P SHOT1 again: coin 1 released");
    in.pad[0] = HW_PAD_BUTTON2; frame(); in.pad[0] = 0;
    for (i = 0; i < TM_COUNTER_TIME; i++) { CHECK(tm_coinctrl(&t) & HW_COINCTRL_CTR1, "counter 1 driven"); frame(); }
    CHECK(!(tm_coinctrl(&t) & HW_COINCTRL_CTR1), "counter 1 for 7 frames");
    tap(&in.pad[1], HW_PAD_BUTTON2);
    CHECK(tm_coinctrl(&t) & HW_COINCTRL_CTR2, "2P SHOT2: counter 2");
    leave();

    /* the sound test */
    tap(&in.pad[0], HW_PAD_DOWN);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(t.screen == TM_SOUND && t.code == 0, "3 SOUND & VOICE, code 0");
    tap(&in.pad[0], HW_PAD_UP);
    tap(&in.pad[0], HW_PAD_RIGHT);
    CHECK(t.code == 0x11, "up +1, right +$10");
    tap(&in.pad[0], HW_PAD_LEFT);
    tap(&in.pad[0], HW_PAD_DOWN);
    tap(&in.pad[0], HW_PAD_DOWN);
    CHECK(t.code == 0xFF, "left -$10, down -1 (wraps)");
    tap(&in.pad[0], HW_PAD_UP);
    tap(&in.pad[0], HW_PAD_UP);
    in.pad[0] = HW_PAD_RIGHT;
    frames(TM_REPEAT_FIRST + 2 * TM_REPEAT_EVERY);
    in.pad[0] = 0; frame();
    CHECK(t.code == 0x31, "right held: the press and two repeats");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(last_sound == 0x31, "REQUEST sends the code");
    tap(&in.pad[0], HW_PAD_BUTTON2);
    CHECK(last_sound == 0x00, "STOP sends $00");
    last_sound = -1;
    leave();
    CHECK(t.screen == TM_MENU && last_sound == 0x00, "leaving the sound test stops its sounds");

    /* the DIP guide */
    start(factory, 0);
    for (i = 0; i < 5; i++) tap(&in.pad[0], HW_PAD_DOWN);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(t.screen == TM_DIP && t.guide[0] == 7 && t.guide[11] == 1, "6 DIP SWITCH: the guide from the switches (1C1C, 2 players)");
    CHECK(!strcmp(tm_dip_text(11, t.guide[11]), "2") && !strcmp(tm_dip_name(11), "PLAYERS"), "C5 Off: PLAYERS 2");
    in.dsw[2] = 0x80; frame();                                    /* C8 On does not count */
    leave();
    CHECK(t.screen == TM_MENU, "unchanged: leaves (C8 not checked)");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    for (i = 0; i < 9; i++) tap(&in.pad[0], HW_PAD_DOWN);
    tap(&in.pad[0], HW_PAD_RIGHT);
    CHECK(t.dip_cur == 9 && !strcmp(tm_dip_text(9, t.guide[9]), "ON"), "10 FREE PLAY stepped to ON");
    leave();
    CHECK(t.screen == TM_DIP && t.refuse == TM_REFUSE_TIME - 1, "switches not set: refused");
    tm_dip_want(&t, in.dsw, want);
    CHECK(want[0] == 0 && want[1] == 0 && want[2] == 0x84, "wanted: C3 On, the rest as set");
    in.dsw[2] = 0x84; frame();
    leave();
    CHECK(t.screen == TM_MENU, "switches as the guide: leaves");
    tap(&in.pad[0], HW_PAD_BUTTON1);
    tap(&in.pad[0], HW_PAD_UP);
    tap(&in.pad[0], HW_PAD_UP);
    tap(&in.pad[0], HW_PAD_UP);
    tap(&in.pad[0], HW_PAD_BUTTON2);
    CHECK(t.dip_cur == 11 && !strcmp(tm_dip_text(11, t.guide[11]), "3"), "12 PLAYERS stepped to 3");
    tm_dip_want(&t, in.dsw, want);
    CHECK(want[2] == 0x94, "3 players: C5 On");
    CHECK(tm_dip_item_of(2, 7) == -1 && tm_dip_item_of(2, 4) == 11 && tm_dip_item_of(0, 5) == 1, "switch to item");

    /* 8 EXIT */
    start(test_on, 0);
    tap(&in.pad[0], HW_PAD_UP);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(!t.exit && t.screen == TM_MENU && t.cursor == 0, "EXIT with C8 On: the menu again on 1");
    start(factory, 0);
    tap(&in.pad[0], HW_PAD_UP);
    tap(&in.pad[0], HW_PAD_BUTTON1);
    CHECK(t.exit, "EXIT with C8 Off: test mode ends");
    /* inputs held on entry are not presses */
    in.pad[0] = HW_PAD_BUTTON1; in.sys = HW_SYS_START1 | HW_SYS_START2;
    tm_init(&t, in.dsw, 0);
    frame();
    CHECK(t.screen == TM_MENU, "held on entry: no press");

    printf("test_menu_test: %d of %d checks pass\n", checks - fails, checks);
    return fails != 0;
}
