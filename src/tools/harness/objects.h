/*
 * Shared by the frame-by-frame checks: every object in FF2's object area
 * ($1000-$1B71: two players, then 14 slots of $B7) loaded into the C structs
 * by one field table per kind, and compared back against FF2's memory after a
 * call, so effects on other objects (grabs, throws, hits) are checked too.
 */
#ifndef OBJECTS_H
#define OBJECTS_H

#include <stddef.h>

#include "../../game/ai/ff2_world.h"
#include "../../game/engine/physics.h"
#include "../../game/player/player.h"

#define AREA_BASE 0x1000
#define AREA_LEN 0xB72


typedef struct {
    PlayerObj pl[2];
    Enemy en[14];
    Body bodies[14];   /* the enemies as physics sees them (state before the call) */
} Objects;

/* Load every object from the area (`area` = bytes of $1000-$1B71) and point
 * w->players / w->enemies at them. */
void objects_load(Objects *o, const unsigned char *area, World *w);

/* Compare every object with FF2's area after the call. Appends one line per
 * differing field to msg (up to max bytes); returns the number of differences.
 * Bytes FF2 changed that no field covers are counted in unmapped[kind][offset]
 * (kind 0 player, 1 enemy). */
int objects_compare(const Objects *o, const unsigned char *pre, const unsigned char *post,
                    char *msg, int max, long unmapped[2][0xC0]);

/* names for the report */
const char *objects_unmapped_name(int kind);

#endif
