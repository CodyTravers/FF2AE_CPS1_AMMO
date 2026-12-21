/* Bonus stage 2's (area 11) breakables and their sparks (bonus2.c). */
#ifndef BONUS2_H
#define BONUS2_H

#include "../ai/ff2_world.h"
#include "react.h"

#define BOX13_DESC 0xE94C     /* type $13: a breakable that sparks (the container's init, removal and hit) */
#define SPARK1D_DESC 0xEA8C   /* type $1D: a type $13's spark (sub-type 0 hurts) */

void box13_update(Enemy *e, World *w);                          /* +02 $82:D247 */
void box13_was_hit(Enemy *e, World *w, const HitInfo *h);       /* +06 $82:D468 */
void spark1d_init(Enemy *e, World *w);                          /* +00 $82:DDE4 */
void spark1d_update(Enemy *e, World *w);                        /* +02 $82:DE05 */

#endif
