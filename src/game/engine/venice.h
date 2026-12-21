/* Stage 5's area objects (areas 12-15): the water's line scroll (type $22),
 * the layers' bob (type $23), the gate's rise (type $2E) and a blinking
 * block (type $2F). See venice.c. */
#ifndef VENICE_H
#define VENICE_H

#include "../ai/ff2_world.h"

#define WATER_DESC 0xED2A     /* type $22: an HDMA line scroll below its y (areas 13, 14) */
#define BOB_DESC 0xEEC5       /* type $23: both layers bob (areas 12, 13) */
#define GATE_DESC 0xF4E3      /* type $2E: the second layer rises a row at a time (area 15) */
#define BLINK2F_DESC 0xF575   /* type $2F: a 2x3-tile block switched every 16 frames (area 13) */

/* FF2's line offsets for the water ($DC6F-$DC7D: [0] is Level.wobble_y, $DC6F;
 * [1]-[7] here) and $DC7F (type $23 sub-type 0's start, the HDMA table's base);
 * the SNES feeds them to its HDMA table, the CPS-1 build to its row scroll */
typedef struct { uint16_t line[8]; uint16_t dc7f; uint8_t phase; } WaterLines;   /* phase: the sway table's first word index (tick & $3E) / 2 */
extern WaterLines water_lines;
/* $80:8026's answer for `who` (channel bit | register offset << 8), set by a
 * host that compares with FF2; null: channel $10 at offset 0 */
extern uint16_t (*eng_hdma_alloc)(uint16_t who);

void water_init(Enemy *e, World *w);                            /* +00 $81:ED4A */
void water_update(Enemy *e, World *w);                          /* +02 $81:EE79 */
void water_remove(Enemy *e);                                    /* +04 $81:EE70 */
void bob_init(Enemy *e, World *w);                              /* +00 $81:EEE5 */
void bob_update(Enemy *e, World *w);                            /* +02 $81:EF36 */
void bob_remove(Enemy *e);                                      /* +04 $81:EF29 */
void gate_init(Enemy *e);                                       /* +00 $81:F4FF */
void gate_update(Enemy *e, World *w);                           /* +02 $81:F504 */
void blink2f_init(Enemy *e);                                    /* +00 $81:F591 */
void blink2f_update(Enemy *e, World *w);                        /* +02 $81:F596 */

#endif
