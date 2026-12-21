/* The game's start state: what FF2's work RAM holds, as the character select leaves it before the
 * first area start ($80:D67C), in the fields the port reads at game_init (main.c, tools/bot/bot_host.c).
 * The port sets every other field itself (the area start, the shell's picks). The values are a
 * recorded measurement of a two-player run of FF2 (stage 1, Haggar and Maki):
 * - per player slot ($1000 + $B8 n): +03 the character (only the milestone 1 start, -DAUTO_START,
 *   uses it: the shell's select picks the characters), +A8 the extend score,
 *   +B2 / +B4 / +B6 the attack / jump / third buttons (SNES pad bits: Y $4000, B $8000, none);
 *   player 3 takes player 1's;
 * - $AB39 the random seed at the first area start (FF2's generator, world.seed);
 * - $ADD0 / $ADD1 the difficulty's level base and its second byte (world.level_base, world.lv.add1),
 *   $2000 the options' difficulty (world.options);
 * - $DC81 the animation serial counter (anim_serial). */
#ifndef START_STATE_H
#define START_STATE_H

#include <stdint.h>

typedef struct { uint8_t chr; uint16_t extend_at, btn_attack, btn_jump, btn_third; } StartPlayer;
static const StartPlayer start_player[2] = {
    { 1, 0x0010, 0x4000, 0x8000, 0x0000 },
    { 0, 0x0010, 0x4000, 0x8000, 0x0000 },
};
#define START_SEED 0x5273          /* $AB39 */
#define START_LEVEL_BASE 0x01      /* $ADD0 */
#define START_LEVEL_ADD1 0x01      /* $ADD1 */
#define START_OPTIONS 0x01         /* $2000 */
#define START_ANIM_SERIAL 0x4AC1   /* $DC81 */

#endif
