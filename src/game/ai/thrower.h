/* Type $09 (descriptor $81:AD02): the bomb thrower (thrower.c). Its removal
 * (+04 $81:AD88) and +0C ($81:B1AF) are type $08's: stalker_remove,
 * stalker_reaction_done. */
#ifndef THROWER_H
#define THROWER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define THROWER_DESC 0xAD02

void thrower_init(Enemy *e, World *w);                          /* +00 $81:AD95 */
void thrower_update(Enemy *e, World *w);                        /* +02 $81:B1CC */
void thrower_was_hit(Enemy *e, World *w, const HitInfo *h);     /* +06 $81:B45E */
void thrower_ko(Enemy *e, World *w);                            /* +10 $81:B46E */

#endif
