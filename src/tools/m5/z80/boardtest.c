/*
 * Real-board test for the milestone 5 sound board checks R1-R3 (docs/m5_sound.md, "Real-board
 * checks"; docs/real_hardware_audit.md checklist step 9). Runs on the CPS-1 sound Z80 at
 * power-on with no command from the 68000 (any 68000 program may run; the latch is not read).
 * Built by tools/m5/board_test.sh with its own OKI ROM (tools/m5/board_test.py: phrase 1 a
 * 1000 Hz sine, 1.2 s; phrase 2 a 20 ms click), at 7575.76 Hz (pin 7 high).
 *
 * One pass (about 14 s), repeated forever:
 *   R1 OKI pin 7 ($F006 = 1): the OKI's 1000 Hz phrase (1.2 s), the YM2151's 1000 Hz sine
 *      (1.2 s), then both together (1.2 s). Pin 7 high: both 1000 Hz, one steady tone together.
 *      Pin 7 low: the OKI plays at 1 MHz / 165 = 6060.6 Hz, i.e. 800 Hz, a major third under
 *      the FM tone, and the pair beats.
 *   R2 Z80 bank latch ($F004): $00, then the byte at $8000 is the key code of a tone (0.5 s);
 *      $FF, then the byte at $8000 again (0.5 s). The ROM holds a low tone's code (C4) at file
 *      $8000 (bank 0) and a high tone's (C6) at file $C000 (bank 1): low then high = as MAME's
 *      PAL listing; low low or high high = the latch does nothing; high then low = inverted.
 *   R3 OKI status read and restart: (a) with every channel stopped the status ($F002 read)
 *      must read 0 in bits 0-3, and bit 0 must read 1 16 ms after a start on channel 0; two
 *      short high beeps = both true, one long low tone = not (no status read on the board, or
 *      another sense). (b) the 1000 Hz phrase plays 0.3 s on channel 0, is stopped, and the
 *      status is read until bit 0 clears, at most 250 reads (56 Z80 cycles each in sdcc's
 *      output, 15.6 us; one OKI sample period, 132 us, is 8.4 reads): the count is played as
 *      beeps, a long one per ten and a short one per unit (none = 0); 250 (25 long beeps) = the
 *      busy bit never cleared. The driver's restart poll (40 reads of 40 cycles, 447 us) covers
 *      a count up to 28. (c) the click is
 *      started 16 times, 50 ms apart, each time as the driver does (stop, poll the status until
 *      idle or 40 reads, start): 16 clicks must be heard.
 */
#include <stdint.h>

volatile __at(0xF000) uint8_t YM_ADR;
volatile __at(0xF001) uint8_t YM_DAT;
volatile __at(0xF002) uint8_t OKI;
volatile __at(0xF004) uint8_t BANK;
volatile __at(0xF006) uint8_t OKI_PIN7;
volatile __at(0x8000) uint8_t BANKED;

/* YM2151 at 3.579545 MHz (A4 = key code $4A = 440 Hz): key code octave 5, note code 13 = B5,
   987.8 Hz; key fraction 14/64 semitone up (21.9 cents): 1000.3 Hz */
#define KC_1K 0x5D
#define KF_1K (14 << 2)
#define KC_BEEP_HI 0x6E   /* C7 (code 14 is the C above the octave's B) */
#define KC_BEEP_LO 0x3E   /* C4 */
#define TIMER_A 131       /* 15.966 ms, as the driver */

static void ym(uint8_t reg, uint8_t val)
{
    while (YM_DAT & 0x80)
        ;
    YM_ADR = reg;
    YM_DAT = val;
}

/* n periods of timer A (15.966 ms each) */
static void wait(uint16_t n)
{
    while (n--) {
        while (!(YM_DAT & 0x01))
            ;
        ym(0x14, 0x15);
    }
}

/* channel 0: one sine carrier (CON 7, only C2 sounding), instant attack, full sustain */
static void fm_init(void)
{
    uint8_t op;
    ym(0x20, 0xC7);                         /* L+R, FB 0, CON 7 */
    for (op = 0; op < 4; op++) {
        ym(0x40 + 8 * op, 0x01);            /* DT1 0, MUL 1 */
        ym(0x60 + 8 * op, op == 3 ? 0x08 : 0x7F);   /* only C2 at TL 8 */
        ym(0x80 + 8 * op, 0x1F);            /* AR 31 */
        ym(0xA0 + 8 * op, 0x00);            /* D1R 0 */
        ym(0xC0 + 8 * op, 0x00);            /* D2R 0 */
        ym(0xE0 + 8 * op, 0x0F);            /* D1L 0, RR 15 */
    }
    ym(0x38, 0x00);
}

static void fm_on(uint8_t kc, uint8_t kf)
{
    ym(0x08, 0x00);
    ym(0x28, kc);
    ym(0x30, kf);
    ym(0x08, 0x78);
}

static void fm_off(void)
{
    ym(0x08, 0x00);
}

static void tone(uint8_t kc, uint16_t on, uint16_t off)
{
    fm_on(kc, 0);
    wait(on);
    fm_off();
    wait(off);
}

/* the driver's restart: stop, poll (bounded) until the status shows the stop, start */
static void oki_start(uint8_t phrase)
{
    uint8_t n = 40;
    OKI = 0x08;
    while ((OKI & 0x01) && --n)
        ;
    OKI = 0x80 | phrase;
    OKI = 0x10;                             /* channel 0, attenuation 0 */
}

static void oki_stop_all(void)
{
    OKI = 0x78;
}

static void r1_pin7(void)
{
    oki_start(1);
    wait(75);
    oki_stop_all();
    wait(30);
    fm_on(KC_1K, KF_1K);
    wait(75);
    fm_off();
    wait(30);
    oki_start(1);
    fm_on(KC_1K, KF_1K);
    wait(75);
    fm_off();
    oki_stop_all();
    wait(60);
}

static void r2_bank(void)
{
    uint8_t lo, hi;
    BANK = 0x00;
    lo = BANKED;
    BANK = 0xFF;
    hi = BANKED;
    BANK = 0x00;
    tone(lo, 31, 15);
    tone(hi, 31, 60);
}

static void r3_status(void)
{
    uint8_t idle, busy, n;
    oki_stop_all();
    wait(2);
    idle = OKI & 0x0F;
    oki_start(1);
    wait(1);
    busy = OKI & 0x01;
    oki_stop_all();
    wait(4);
    if (idle == 0 && busy) {
        tone(KC_BEEP_HI, 6, 6);
        tone(KC_BEEP_HI, 6, 40);
    } else {
        tone(KC_BEEP_LO, 60, 40);
    }

    oki_start(1);
    wait(19);
    OKI = 0x08;
    n = 0;
    while ((OKI & 0x01) && n < 250)
        n++;
    wait(30);
    while (n >= 10) {
        tone(KC_BEEP_HI, 25, 10);
        n -= 10;
    }
    while (n--)
        tone(KC_BEEP_HI, 5, 10);
    wait(40);

    for (n = 0; n < 16; n++) {
        oki_start(2);
        wait(3);
    }
    wait(60);
}

void main(void)
{
    BANK = 0x00;
    OKI_PIN7 = 1;
    ym(0x14, 0x30);
    ym(0x01, 0x00);
    ym(0x0F, 0x00);
    fm_init();
    ym(0x10, TIMER_A >> 2);
    ym(0x11, TIMER_A & 3);
    ym(0x14, 0x15);
    oki_stop_all();
    wait(30);
    for (;;) {
        r1_pin7();
        r2_bank();
        r3_status();
    }
}
