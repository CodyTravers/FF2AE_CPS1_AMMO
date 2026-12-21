/* Stage 1 mohawk thug AI (see thug.c and docs/re/thug_ai.md). */
#ifndef THUG_H
#define THUG_H

#include "ff2_world.h"
#include "../engine/react.h"

/* $81:8A8A: type descriptor +00, set a spawned thug up */
void thug_init(Enemy *e, World *w);
/* $81:8A81: type descriptor +04, removed */
void thug_remove(Enemy *e, World *w);
/* One frame of the thug's AI, up to (not including) the animation step. */
void thug_update(Enemy *e, World *w);
/* FF2's game-wide random generator ($80:8D4D). */
uint8_t ff2_random(World *w);
/* type descriptor +06: hit by an attack */
void thug_was_hit(Enemy *e, World *w, const HitInfo *h);
/* type descriptor +0C: a shared reaction finished */
void thug_reaction_done(Enemy *e, World *w, uint8_t which);

#endif
