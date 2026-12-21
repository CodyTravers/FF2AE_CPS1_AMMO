/* FF2 box tests shared by the combat resolver's helpers ($82:85C4, $82:862E):
 * standing on objects, pickups, thrown bodies. */
#ifndef BOXES_H
#define BOXES_H

#include <stdint.h>
#include "physics.h"

typedef struct { uint16_t ax, ay, az; uint8_t aw, ah, ahalf; } Box;

/* $82:85C4: the object's current box ($AD89-$AD91); 0 when it has none */
int box_of(const Body *b, Box *out);
/* $82:862E: does `b`'s box meet `a`? 0 no, 1 overlap, 2 touching (only the
 * height edge meets). Objects must be active, on screen, not invulnerable and
 * in mode >= `min_mode` ($AD98). hit_x / hit_z get $AD9D / $AD9F (the centre
 * of b's box) as FF2 leaves them. */
int box_touch(const Box *a, const Body *b, uint8_t min_mode, uint16_t *hit_x, uint16_t *hit_z);
/* box_touch's x and height tests alone, on an object's own fields (the caller
 * has made its first tests: active, mode, a box, the depths within reach) */
int box_touch_xz(const Box *a, uint8_t facing, uint16_t x, uint16_t height, uint8_t box, uint16_t box_table,
                 uint16_t *hit_x, uint16_t *hit_z);

#endif
