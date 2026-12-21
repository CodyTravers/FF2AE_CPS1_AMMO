/* Stage 1's type $04 enemy (descriptor $81:8FA1), a charger
 * (docs/re/charger.md). */
#ifndef CHARGER_H
#define CHARGER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define CHARGER_DESC 0x8FA1

void charger_init(Enemy *e, World *w);                          /* +00 $81:8FD5 */
void charger_remove(Enemy *e, World *w);                        /* +04 $81:8FC9 */
void charger_update(Enemy *e, World *w);                        /* +02 $81:9033 */
/* +08 $81:9473: its attack landed; the first charge that lands knocks down
 * (rewrites the hit's type $AD96 and index $AD97 before the victim reads them) */
void charger_landed(Enemy *e, uint8_t *hit_type, uint8_t *hit_index);
void charger_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:948C */

#endif
