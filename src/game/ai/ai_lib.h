/* Enemy AI helpers in FF2's bank $81 that several enemy types share
 * (docs/re/thug_ai.md); implemented in thug.c. */
#ifndef AI_LIB_H
#define AI_LIB_H

#include "ff2_world.h"

void ai_face_target(Enemy *e, World *w);                 /* $81:84F0 */
void ai_choose_target(Enemy *e, World *w);               /* $81:8502 */
void ai_set_position(Enemy *e, World *w, uint8_t p);     /* $81:86A1 */
void ai_pick_position(Enemy *e, World *w);               /* $81:8604 */
int ai_repick_position(Enemy *e, World *w);              /* $81:867D: 0 if taken */
int ai_script_position(Enemy *e, World *w);              /* $81:86E6: 0 if taken */
int ai_target_moved(Enemy *e, World *w);                 /* $81:86C2 */
int ai_point_valid(Enemy *e, World *w);                  /* $81:8797 */
int ai_aim(Enemy *e);                                    /* $81:8725: carry out = point not above */
int ai_set_speed(Enemy *e, uint16_t vxfrac, uint16_t vx, uint16_t vyfrac, uint16_t vy);
uint8_t ai_move_to_point(Enemy *e, World *w);            /* $81:8752 */
int ai_in_range(Enemy *e, World *w, uint16_t range);     /* $81:83A5 */
int ai_met_object(Enemy *e, World *w);                   /* $81:8A07 */
int ai_player_near(Enemy *e, World *w, uint16_t range);  /* $81:84B3 */

/* heading movement (+0B heading, 256 to a turn; +0C speed) toward a side
 * point beside the target (+92 = point, $83:DBDF offsets) */
void ai_side_point(Enemy *e, World *w, uint8_t base);    /* $81:87EC */
void ai_point(const Enemy *e, World *w, uint16_t *px, uint16_t *py); /* $81:882F */
int ai_at_point(const Enemy *e, World *w);               /* $81:87FE */
uint8_t ai_heading_to(const Enemy *e, uint16_t px, uint16_t py); /* $81:884B */
void ai_turn(Enemy *e, World *w, uint8_t max);           /* $81:882F, $81:88AA */
void ai_turn_to(Enemy *e, uint16_t px, uint16_t py, uint8_t max);   /* $81:88AA */
void ai_velocity(Enemy *e);                              /* $81:88F3 */

/* a boss's starting health (+6B, +6D, +6F) with three players: 4/3 of FF2's, rounded down; FF2's own with one or two
 * (player_count not 3: no store) */
static inline void ai_boss_health3(Enemy *e, const World *w)
{
    if (w->player_count == 3)
        e->health_max = e->health = e->prev_health = (uint16_t)(((uint32_t)e->health << 2) / 3u);
}

#endif
