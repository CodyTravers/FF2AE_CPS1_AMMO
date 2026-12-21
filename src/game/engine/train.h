/* Stage 4's area objects (areas 9-10: the station and the train roof) and the
 * level script's op $84 (train.c). */
#ifndef TRAIN_H
#define TRAIN_H

#include "../ai/ff2_world.h"

#define BANDS_DESC 0xF47C     /* type $2D: the station's back layer at half the second layer's x (area 9) */
#define DEPART_DESC 0xF83D    /* type $34: the station slides away at area 9's end */
#define ROOF_DESC 0xEAF7      /* type $20: the train roof's passing scenery and jolts (area 10) */

int train_obj(const Enemy *e);                                  /* one of the three */
void train_init(Enemy *e, World *w);                            /* +00 $81:F49C, $81:F85D, $81:EB17 */
void train_update(Enemy *e, World *w);                          /* +02 $81:F4D9, $81:F8AB, $81:EB79 */
void depart_update(Enemy *e, World *w);                         /* train_update's $81:F8AB and $81:EB79 */
void roof_update(Enemy *e, World *w);
void train_remove(Enemy *e, World *w);                          /* +04 $81:F4D0, $81:F8A2, $81:EB70 */

/* $80:A006 (level op $84): two bytes into the low bytes of a streaming pair:
 * $AB5F / $AB61 for 0, $AB63 / $AB65 otherwise; the bytes stay in $201F / $2023 */
void level_stream_bytes(World *w, uint8_t which, uint8_t a, uint8_t b);

#endif
