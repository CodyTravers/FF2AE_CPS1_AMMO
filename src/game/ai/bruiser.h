/* Stage 3's boss, type $0C (descriptor $81:BD39): bruiser.c. Hits (+06
 * $81:896D), landing (+08), the knock-out (+10 $81:82AC) and +12 are the
 * shared ones. */
#ifndef BRUISER_H
#define BRUISER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define BRUISER_DESC 0xBD39

void bruiser_init(Enemy *e, World *w);                          /* +00 $81:BD69 */
void bruiser_update(Enemy *e, World *w);                        /* +02 $81:BDD8 */
void bruiser_remove(Enemy *e, World *w);                        /* +04 $81:BD5D */
void bruiser_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:C4DB */

#endif
