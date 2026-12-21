/* FF2's camera programs (camera modes $ADDB != 0): the scripted area ends and
 * arena entrances (docs/re/level.md). */
#ifndef CAMPROG_H
#define CAMPROG_H

#include "../ai/ff2_world.h"

/* one frame of the program for the current mode ($80:D938); 0 when the mode
 * has no program here (not ported) */
int camera_program(World *w);

#endif
