/* FF2 object slot layouts: one field table per kind, so a slot's bytes load
 * into the C structs (start states, the frame-by-frame checks). */
#ifndef SLOTS_H
#define SLOTS_H

#include <stddef.h>
#include <stdint.h>

#include "../ai/ff2_world.h"
#include "../player/player.h"

typedef struct { const char *name; int offset, size; size_t field; int fsize; } SlotField;

extern const SlotField enemy_fields[];
extern const SlotField player_fields[];
extern const int n_enemy_fields, n_player_fields;
extern const SlotField level_fields[];   /* Level; offset = RAM address */
extern const int n_level_fields;

/* load a slot's bytes into the struct through its field table */
void slot_load(void *obj, const SlotField *t, int n, const uint8_t *m);
unsigned slot_read(const uint8_t *m, int offset, int size);
unsigned slot_get(const void *obj, const SlotField *f);

#endif
