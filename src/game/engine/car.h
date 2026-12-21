/* The bonus stage's car (type $10, descriptor $81:E08D): the car itself
 * (sub-type 0, which also runs the bonus stage), its three breakable parts
 * (sub-types 1-3) and the bonus stage without a car (sub-type 4)
 * (docs/re/car.md). */
#ifndef CAR_H
#define CAR_H

#include "../ai/ff2_world.h"
#include "react.h"

#define CAR_DESC 0xE08D

void car_init(Enemy *e, World *w);                       /* +00 $81:E0D3 */
void car_update(Enemy *e, World *w);                     /* +02 $81:E1C1 */
void car_remove(World *w);                               /* +04 $81:E0C9 */
void car_was_hit(Enemy *e, World *w, const HitInfo *h);  /* +06 $81:E84D */
void car_bonus_award(World *w, uint16_t base, uint8_t index);   /* $82:D0D0 with D = base */

#endif
