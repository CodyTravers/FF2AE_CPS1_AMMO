/* Stage 5's boss, type $0E (descriptor $81:CB00), with its two afterimages
 * (the same type, sub-types 1 and 2) and the charges it drops (type $1C,
 * descriptor $81:EA6C): acrobat.c. Hits (+06 $81:896D), landing (+08), the
 * knock-out (+10 $81:82AC) and +12 are the shared ones. */
#ifndef ACROBAT_H
#define ACROBAT_H

#include "ff2_world.h"
#include "../engine/react.h"

#define ACROBAT_DESC 0xCB00
#define BLAST_DESC 0xEA6C

void acrobat_init(Enemy *e, World *w);                          /* +00 $81:CB30 */
void acrobat_update(Enemy *e, World *w);                        /* +02 $81:CC0D */
void acrobat_remove(Enemy *e, World *w);                        /* +04 $81:CB24 */
void acrobat_reaction_done(Enemy *e, World *w, uint8_t which);  /* +0C $81:D5B2 */

void blast_init(Enemy *e, World *w);                            /* +00 $82:DC32 */
void blast_update(Enemy *e, World *w);                          /* +02 $82:DC51 */
void blast_ko(Enemy *e);                                        /* +12 $82:DDD5 */

#endif
