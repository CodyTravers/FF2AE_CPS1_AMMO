/* Stage 1's type $08 enemy (descriptor $81:ACDE), a stand-off fighter
 * (docs/re/stalker.md). */
#ifndef STALKER_H
#define STALKER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define STALKER_DESC 0xACDE

void stalker_init(Enemy *e, World *w);                          /* +00 $81:AD91 */
void stalker_remove(Enemy *e, World *w);                        /* +04 $81:AD88 */
void stalker_update(Enemy *e, World *w);                        /* +02 $81:ADFD */
void stalker_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:B1AF */

#endif
