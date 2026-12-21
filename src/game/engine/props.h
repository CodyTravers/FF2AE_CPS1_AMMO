/* Stage 3's area objects and the thrown bomb with its bursts (props.c). */
#ifndef PROPS_H
#define PROPS_H

#include "../ai/ff2_world.h"
#include "react.h"

#define PROP18_DESC 0xE9F8    /* type $18: a sprite with an overlay (area 7) */
#define HAZARD_DESC 0xEA34    /* type $1B: hurts what touches it (areas 7, 17) */
#define BOMB_DESC 0xEAA8      /* type $1E: thrown by type $09 */
#define BURST_DESC 0xEAC8     /* type $1F: the bomb's bursts */

void prop18_init(Enemy *e);                                     /* +00 $82:D9CD (+02 draws only) */
void prop18_remove(Enemy *e);                                   /* +04 $82:DA22 */
void hazard_init(Enemy *e, World *w);                           /* +00 $82:DABA */
void hazard_update(Enemy *e, World *w);                         /* +02 $82:DAE2 */
void bomb_init(Enemy *e, World *w);                             /* +00 $82:DE4E */
void bomb_update(Enemy *e, World *w);                           /* +02 $82:DEB3 */
void bomb_was_hit(Enemy *e, World *w, const HitInfo *h);        /* +06 $82:DF5D */
void burst_init(Enemy *e, World *w);                            /* +00 $82:DFA6 */
void burst_update(Enemy *e, World *w);                          /* +02 $82:DFD2 */

#endif
