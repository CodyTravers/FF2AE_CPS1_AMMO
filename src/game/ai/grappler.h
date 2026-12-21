/* Stage 1's second enemy type ($05, descriptor $81:94A9): a fighter built on
 * the thug's helpers that also guards, backsteps and grabs a player
 * (docs/re/grappler.md). */
#ifndef GRAPPLER_H
#define GRAPPLER_H

#include "ff2_world.h"
#include "../engine/react.h"

#define GRAPPLER_DESC 0x94A9

void grappler_init(Enemy *e, World *w);                         /* +00 $81:952D */
void grappler_remove(Enemy *e, World *w);                       /* +04 $81:9521 */
void grappler_update(Enemy *e, World *w);                       /* +02 $81:9567 */
void grappler_was_hit(Enemy *e, World *w, const HitInfo *h);    /* +06 $81:9BB1 */
void grappler_reaction_done(Enemy *e, World *w, uint8_t which); /* +0C $81:9C11 */

#endif
