/* Type $0A enemy (descriptor $81:B47E), a heavy leaper that lands with a
 * screen shake (docs/re/stomper.md). */
#ifndef STOMPER_H
#define STOMPER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define STOMPER_DESC 0xB47E

void stomper_init(Enemy *e, World *w);                          /* +00 $81:B4AE */
void stomper_update(Enemy *e, World *w);                        /* +02 $81:B532 */
void stomper_remove(Enemy *e, World *w);                        /* +04 $81:B4A2 */
void stomper_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:BD1C */
/* $81:B8BF: past the walk-to point? bit 0 x, bit 1 depth (each snapped
 * to the point); the final boss uses it too */
uint8_t stomper_at_point(Enemy *e);

#endif
