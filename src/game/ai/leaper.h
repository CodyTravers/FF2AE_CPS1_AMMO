/* Stage 1's type $07 enemy (descriptor $81:A790), a leaper
 * (docs/re/leaper.md). */
#ifndef LEAPER_H
#define LEAPER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define LEAPER_DESC 0xA790

void leaper_init(Enemy *e, World *w);                          /* +00 $81:A7C0 */
void leaper_remove(Enemy *e, World *w);                        /* +04 $81:A7B4 */
void leaper_update(Enemy *e, World *w);                        /* +02 $81:A82C */
void leaper_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:ACA9 */

/* $81:A66A: curve toward the side point (+92) by heading (step table
 * $81:A671, +07), for at most 180 frames; sub-state + 2 when there, when a
 * player is in range or on timeout. Shared with type $06. */
void heading_walk(Enemy *e, World *w);

#endif
