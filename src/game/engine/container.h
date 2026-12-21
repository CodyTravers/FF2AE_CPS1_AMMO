/* FF2's breakable containers (type $12, descriptor $81:E920): solid objects
 * that break when hit and drop an item (docs/re/objects.md). */
#ifndef CONTAINER_H
#define CONTAINER_H

#include "../ai/ff2_world.h"
#include "react.h"

#define CONTAINER_DESC 0xE920

void container_init(Enemy *e, World *w);                        /* +00 $82:D1FE */
void container_update(Enemy *e, World *w);                      /* +02 $82:D239 */
void container_remove(World *w);                                /* +04 $82:D462 */
void container_was_hit(Enemy *e, World *w, const HitInfo *h, int thrown); /* +06 $82:D4BE, +0E $82:D4C4 */
void container_blocked(Enemy *e);                               /* +0C $82:D4D8 */
/* the frame's parts bonus 2's breakables (type $13) share */
void container_idle(Enemy *e, World *w);                        /* $82:D323 */
void container_break(Enemy *e, World *w);                       /* $82:D36A */
void container_halves(Enemy *e, World *w);                      /* $82:D3D3 */

/* Crates (type $14, descriptor $81:E970): shatter into debris after the drop;
 * hits, removal and the thrown-body hit are the container's (+06 $82:D617,
 * +04 $82:D611, +0E $82:D61D), the fuse in +97 ($82:D631). */
#define CRATE_DESC 0xE970
void crate_init(Enemy *e, World *w);
void crate_update(Enemy *e, World *w);
void crate_blocked(Enemy *e);

#endif
