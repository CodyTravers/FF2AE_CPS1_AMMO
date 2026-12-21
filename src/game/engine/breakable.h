/* Breakable walls and doors (type $3D), their debris (type $19) and the
 * breakable obstacle (type $24) (docs/re/objects.md). */
#ifndef BREAKABLE_H
#define BREAKABLE_H

#include "../ai/ff2_world.h"

#define WALL_DESC 0xF9A2
#define DEBRIS_DESC 0xEA18

void wall_init(Enemy *e);                    /* +00 $81:F9C2 */
extern uint8_t wall_seen;                    /* set by wall_init, obstacle_init: one has lived since the flag was cleared */
void wall_update(Enemy *e, World *w);        /* +02 $81:F9F0 */
void wall_was_hit(Enemy *e);                 /* +06 $81:FA3F */
void debris_init(Enemy *e, World *w);        /* +00 $82:DA2B */
void debris_update(Enemy *e, World *w);      /* +02 $82:DC04 (also type $1A's) */
#define PARTS_DESC 0xEA50
void parts_init(Enemy *e, World *w);         /* +00 $82:DB3E */
#define OBSTACLE_DESC 0xEF5D
void obstacle_init(Enemy *e);                /* +00 $81:EF7D */
void obstacle_update(Enemy *e, World *w);    /* +02 $81:EFAD */
void obstacle_was_hit(Enemy *e);             /* +06 $81:F063 */
/* $80:F211: `cols` x `rows` collision cells from (x, y) made flat floor (1) */
void stage_cells_floor(World *w, uint16_t x, uint16_t y, uint8_t cols, uint8_t rows);

/* $81:FA48: wall `k` broken ($84:F401): its block copy, kept, and debris */
void obj_break_wall(World *w, uint8_t k);

#endif
