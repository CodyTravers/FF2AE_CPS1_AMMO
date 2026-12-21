/* FF2's per-frame stage routines outside the object passes (docs/re/level.md):
 * stage time, the enemy level ramp, screen shake, the GO reminder and the
 * players' wall probes. */
#ifndef STAGE_H
#define STAGE_H

#include "../ai/ff2_world.h"

/* $82:C923: one frame of stage time; 1 when it runs out */
int stage_time_tick(World *w);
/* $80:DAD5's time-out path: $82:BF29 (every player in play loses), $82:C8FA */
void stage_time_out(World *w);
void stage_time_reset(World *w);   /* $82:C8FA: 99 again */
void stage_ramp(World *w);         /* $80:D5B2 */
void stage_shake_start(World *w);  /* $80:9199 */
void stage_shake(World *w);        /* $80:91A1 */
void stage_go_reminder(World *w);  /* $82:9A85 */
void stage_wall_probe(World *w);   /* $81:85BD */
/* the frame's result ($80:DB30): 0 play on, 1 end of the area, 3 game over */
int stage_result(const World *w);

#endif
