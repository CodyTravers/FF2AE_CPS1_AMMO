/* Stage 1's type $06 enemy (descriptor $81:9C33), a wrestler
 * (docs/re/wrestler.md). */
#ifndef WRESTLER_H
#define WRESTLER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define WRESTLER_DESC 0x9C33
#define WRESTLER_BOSS_DESC 0x9C5B   /* type $0B, the stage 2 boss */

void wrestler_init(Enemy *e, World *w);                          /* +00 $81:9C8B */
void wrestler_remove(Enemy *e, World *w);                        /* +04 $81:9C7F */
void wrestler_update(Enemy *e, World *w);                        /* +02 $81:9D61 */
void wrestler_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:A731 */

/* type $0B (descriptor $81:9C5B): +00 init $81:9CB5, +02 per frame $81:9D6E
 * (no off-screen check), +04 / +06 / +08 / +0C / +0E as type $06; +10
 * $81:82AC (knocked out for good) is its own */
void wrestler_boss_init(Enemy *e, World *w);
void wrestler_boss_update(Enemy *e, World *w);

#endif
