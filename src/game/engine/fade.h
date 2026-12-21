/* FF2's palette loads and fades into its palette buffer ($7E:203E, the
 * image of CGRAM it sends each frame): fade.c. The sets come from the
 * scene's palette store ($7F:8000, loaded with its graphics), which the
 * platform supplies through eng_pal_store. */
#ifndef FADE_H
#define FADE_H

#include "../ai/ff2_world.h"

extern uint16_t ff2_pal[256];        /* $7E:203E-$7E:223D: 16 palettes of 16 colours (BGR555) */
extern uint16_t ff2_spr_pal[16];     /* $7E:25BD: the sprite palette $80:8159 builds */
/* the word at $7F:8000 + offset; null: 0 */
extern uint16_t (*eng_pal_store)(uint16_t offset);

void pal_set_load(World *w, uint8_t n);              /* $80:8E32: set n (192 bytes) into colours $20-$7F */
void pal_set_dim(World *w, uint8_t n);               /* $80:8E4F: set n darkened by $201F (0-31) */
/* $80:8EC3: sets a and b mixed by the level $201F / 256 (a's share; $2020
 * nonzero: a alone, level 0: b alone) */
void pal_set_mix(World *w, uint8_t a, uint8_t b);
/* n colours from $7F:8000 + src darkened by $201F into the buffer from colour `at` */
void pal_store_dim(World *w, uint16_t src, uint8_t at, int n);
/* $80:BB0A: the same with the level a word (not masked), the last colour's red and green left in $202B */
void pal_store_level(World *w, uint16_t level, uint16_t src, uint8_t at, int n);
void pal_rom_dim(World *w, uint8_t id);              /* $80:8159: palette id of $83:F560 darkened into $25BD */

#endif
