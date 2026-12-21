/* FF2's heading movement ($81:884B, $81:88AA, $81:88F3): directions of 256 to
 * a turn and speeds from the SNES multiplier, shared by enemies and the
 * players' scripted walks. */
#ifndef HEADING_H
#define HEADING_H

#include <stdint.h>

/* $81:884B: heading from (x, y) to (px, py). FF2's ratio divides the smaller
 * distance by px ($201F holds the point's x there). */
uint8_t heading_between(uint16_t x, uint16_t y, uint16_t px, uint16_t py);
/* $81:88AA: `heading` turned toward `target` by at most `max` */
uint8_t heading_turn(uint8_t heading, uint8_t target, uint8_t max);
/* $81:88F3: speeds for a heading and speed (speed * 2 times $83:DC30
 * cosine / sine bytes, signed) */
void heading_speeds(uint8_t heading, uint16_t speed, uint16_t *vxfrac, uint16_t *vx,
                    uint16_t *vyfrac, uint16_t *vy);

#endif
