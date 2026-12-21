/* Stage 6's area objects (areas 17-22): palette cycles, block copies and the
 * house's bands (scenery6.c, docs/re/stage6.md). */
#ifndef SCENERY6_H
#define SCENERY6_H

#include "../ai/ff2_world.h"

#define TORCH_DESC 0xF765       /* type $32: area 17's colour cycle, the second layer's page */
void torch_init(Enemy *e);                   /* +00 $81:F781 */
void torch_update(Enemy *e, World *w);       /* +02 $81:F78A */

#define BANDS6_DESC 0xF5D4      /* type $30: area 19's HDMA bands on the second layer */
void bands6_init(Enemy *e, World *w);        /* +00 $81:F5F4 */
void bands6_update(Enemy *e, World *w);      /* +02 $81:F639 */
void bands6_remove(Enemy *e, World *w);      /* +04 $81:F630 */

#define CYCLE6_DESC 0xF6FB      /* type $31: areas 20-21's palette cycle */
void cycle6_init(Enemy *e);                  /* +00 $81:F717 */
void cycle6_update(Enemy *e);                /* +02 $81:F71E */
#define BLOCKS6_DESC 0xF7CB     /* type $33: areas 21-22's block animation */
void blocks6_init(Enemy *e);                 /* +00 $81:F7E7 */
void blocks6_update(Enemy *e);               /* +02 $81:F7EC */

int scenery6_init(Enemy *e, World *w);       /* 1 when the type is one of these */
int scenery6_update(Enemy *e, World *w);
int scenery6_remove(Enemy *e, World *w);     /* descriptor +04 */
/* the types that also write the level flow's state (the checks compare it) */
int scenery6_level(uint16_t desc);

#endif
