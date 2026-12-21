/* FF2's items on the ground (type $15, descriptor $81:E99C): food, points,
 * extra life, invincibility and weapons (docs/re/objects.md). */
#ifndef ITEM_H
#define ITEM_H

#include "../ai/ff2_world.h"
#include "react.h"

#define ITEM_DESC 0xE99C

void item_init(Enemy *e, World *w);      /* +00 $82:D63C */
void item_update(Enemy *e, World *w);    /* +02 $82:D696 */
void item_picked(Enemy *e, World *w);    /* +06 $82:D714: picked up by +71 */

/* A thrown item (type $16, descriptor $81:E9BC): flies off, lands, and becomes
 * an item (type $15) or blinks away */
#define THROWN_ITEM_DESC 0xE9BC
void thrown_item_init(Enemy *e, World *w);    /* +00 $82:D7AB */
void thrown_item_update(Enemy *e, World *w);  /* +02 $82:D805 */

/* A thrown knife (type $17, descriptor $81:E9D8): flies straight on at 3.5
 * px/frame until it leaves the screen, meets a wall or another object, or
 * hits a fighter; anything but a hit drops it as a thrown item (type $16) */
#define KNIFE_DESC 0xE9D8
void knife_init(Enemy *e, World *w);                   /* +00 $82:D8B0 */
void knife_update(Enemy *e, World *w);                 /* +02 $82:D908 */
void knife_was_hit(Enemy *e, World *w, const HitInfo *h);   /* +06 $82:D9C5 */

#endif
