/* Stage 6's boss, type $0F (descriptor $81:D5CF): shrineboss.c. Hits (+06
 * $81:896D), landing (+08), the knock-out (+10 $81:82AC) and +12 are the
 * shared ones; its reactions ($80:F783) go through $81:DF9F first. */
#ifndef SHRINEBOSS_H
#define SHRINEBOSS_H

#include "ff2_world.h"
#include "../engine/react.h"

#define SHRINEBOSS_DESC 0xD5CF

void shrineboss_init(Enemy *e, World *w);                          /* +00 $81:D5FF */
void shrineboss_update(Enemy *e, World *w);                        /* +02 $81:D671 */
void shrineboss_remove(Enemy *e, World *w);                        /* +04 $81:D5F3 */
void shrineboss_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:E070 */
/* $81:DF9F: its reactions; a knock-down at zero health once it has leapt
 * ends in its own fall off the shrine */
void shrineboss_reaction(Enemy *e, World *w);
/* $81:E05F: let go by a player (after the shared release) */
void shrineboss_released(Enemy *e);
/* $81:E051: how long a player holds it */
uint8_t shrineboss_hold_time(World *w);

#endif
