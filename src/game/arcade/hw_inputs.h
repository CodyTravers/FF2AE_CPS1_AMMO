/*
 * ffightae (CPS-1, CPS-B-21) input registers, as MAME's ffightae driver maps
 * them (docs/arcade_hw.md: each address and bit found by setting the input in
 * MAME and reading $800000-$8001FE). Every input and switch is active low: a
 * bit reads 0 while pressed / switched On.
 */
#ifndef HW_INPUTS_H
#define HW_INPUTS_H

#define HW_REG16(a) (*(volatile unsigned short *)(a))

/* players 1 and 2: word at $800000 (mirrored at $800002-$800006) */
#define HW_IN_P12        0x800000UL
#define HW_P1_SHIFT      0          /* player 1: low byte */
#define HW_P2_SHIFT      8          /* player 2: high byte */
/* player 3: low byte of the word at $800176 (CPS-B-21 register $36); its
 * high byte reads 0 */
#define HW_IN_P3         0x800176UL
#define HW_P3_SHIFT      0
/* a player's byte (after the shift): */
#define HW_PAD_RIGHT     0x01
#define HW_PAD_LEFT      0x02
#define HW_PAD_DOWN      0x04
#define HW_PAD_UP        0x08
#define HW_PAD_BUTTON1   0x10
#define HW_PAD_BUTTON2   0x20
/* player 3's byte also holds its coin and start (players 1-2 have theirs in
 * the system word) */
#define HW_P3_COIN3      0x40
#define HW_P3_START3     0x80

/* system word at $800018: the byte is in bits 8-15 */
#define HW_IN_SYSTEM     0x800018UL
#define HW_SYS_COIN1     0x0100
#define HW_SYS_COIN2     0x0200
#define HW_SYS_SERVICE1  0x0400     /* service coin */
#define HW_SYS_START1    0x1000
#define HW_SYS_START2    0x2000
#define HW_SYS_TEST      0x4000     /* "Service Mode" (the test switch) */

/* DIP switch banks: the switches are in bits 8-15 of each word (switch 1 =
 * bit 8 ... switch 8 = bit 15), On = 0 */
#define HW_DSW_A         0x80001AUL
#define HW_DSW_B         0x80001CUL
#define HW_DSW_C         0x80001EUL
#define HW_DSW_SHIFT     8
/* read a bank as a byte of switches with On = 1 (switch k = bit k - 1) */
#define HW_DSW_ON(addr)  ((unsigned char)(~HW_REG16(addr) >> HW_DSW_SHIFT))

/* coin control (write, word at $800030): bits 8-9 pulse the coin counters
 * of coins 1-2; bits 10-11 must be 1 or MAME locks coins 1-2 out (lockout =
 * ~data & bit): coin 1 and 2 inputs read released while locked. Coin 3 has
 * no lockout. */
#define HW_COINCTRL      0x800030UL
#define HW_COINCTRL_CTR1   0x0100
#define HW_COINCTRL_CTR2   0x0200
#define HW_COINCTRL_UNLOCK 0x0C00

/* the three players' pads as one word, active high: player k in bits
 * 8k..8k+7 for k = 0, 1 and player 3 in its own read */
#define HW_PADS12()      ((unsigned short)~HW_REG16(HW_IN_P12))
#define HW_PAD3()        ((unsigned char)~HW_REG16(HW_IN_P3))
#define HW_SYSTEM()      ((unsigned short)~HW_REG16(HW_IN_SYSTEM))

#endif
