/* Stage 4's boss, type $0D (descriptor $81:C4F8): roofboss.c. Hits (+06
 * $81:896D), landing (+08 $81:89DC), the knock-out (+10 $81:82AC) and +12 are
 * the shared ones. */
#ifndef ROOFBOSS_H
#define ROOFBOSS_H

#include "ff2_world.h"
#include "../engine/react.h"

#define ROOFBOSS_DESC 0xC4F8

void roofboss_init(Enemy *e, World *w);                          /* +00 $81:C528 */
void roofboss_update(Enemy *e, World *w);                        /* +02 $81:C599 */
void roofboss_remove(Enemy *e, World *w);                        /* +04 $81:C51C */
void roofboss_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:CAE3 */

#endif
