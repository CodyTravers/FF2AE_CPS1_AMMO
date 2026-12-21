/* FF2 level flow: the level script ($82:967D) and the camera ($80:A025). */
#ifndef LEVEL_H
#define LEVEL_H

#include "../ai/ff2_world.h"

void level_script(World *w);   /* $82:967D, once per frame before the players */
void level_camera(World *w);   /* $80:D938: camera by mode ($ADDB), after the players */
void level_scroll(World *w);
/* $80:91DE: the scroll progress and the camera move by speed.frac in a
 * direction (0 right, 1 left, 2 down, 3 up) */
void level_scroll_by(World *w, int dir, uint16_t frac, uint16_t speed);   /* $80:A025: camera mode 0, also run by camera programs 24 and 28 */
/* $80:91F2: the camera alone (no progress) */
void level_move_camera(World *w, int dir, uint16_t frac, uint16_t speed);
void level_section(World *w, uint8_t sec);   /* $80:9E9B: the end from $201F, an arena's width from $2023 */
extern int level_unported;
/* 1: the three-player spawns (the raised cap, the waves' extra entries) off, FF2's own rules with three players too;
 * the attract's demo plays its recording with it set (game/sandbox/main.c, tools/bot/bot_host.c DEMO_OUT) */
extern unsigned char eng_m4_off;

#endif
