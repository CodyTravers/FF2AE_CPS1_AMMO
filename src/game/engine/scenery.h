/* FF2's background animators: invisible objects that copy blocks of the
 * background tilemap on a frame cycle (types $27-$29, docs/re/level.md). */
#ifndef SCENERY_H
#define SCENERY_H

#include "../ai/ff2_world.h"

#define SCENERY27_DESC 0xF0FB
#define SCENERY28_DESC 0xF184
#define SCENERY29_DESC 0xF209
#define SCENERY2A_DESC 0xF28E   /* block animator with its own table entry */
#define PALCYCLE_DESC 0xF0A6    /* type $26: palette cycling */

/* $80:A340's parameters: copy a block of the stage map (source in map pixels)
 * to the screen tilemap at the object's position. */
typedef struct {
    uint16_t src_x, src_y;   /* $201F, $2021 */
    uint16_t dst_x, dst_y;   /* $2023, $2025 */
    uint8_t width, rows;     /* $2027, $2028 (8x8 tiles) */
    uint8_t keep;            /* $2029: also write the block into the stage map */
    uint8_t layer;           /* A: 0 = BG1 ($5000), else BG2 ($5800) */
} BgCopy;

/* the CPS-1 build draws the block; the checks record it */
void eng_bg_copy(const BgCopy *c);
/* type $26: copy `len` bytes of FF2's colour store ($7E:src) into its palette
 * buffer ($7F:dst); the CPS-1 build maps them to its palettes */
void eng_palette_copy(uint16_t src, uint16_t dst, uint16_t len);

void scenery_init(Enemy *e);                 /* descriptor +00 ($81:F117, $81:F1A0, $81:F225) */
void scenery_update(Enemy *e, World *w);     /* descriptor +02 ($81:F11C, $81:F1A5, $81:F22A) */
void scenery27_update(Enemy *e, World *w);   /* scenery_update for type $27 ($81:F11C), $28 ($81:F1A5), $29 ($81:F22A) */
void scenery28_update(Enemy *e, World *w);
void scenery29_update(Enemy *e, World *w);
int is_scenery(const Enemy *e);
void anim2a_init(Enemy *e);                  /* $81:F2AA */
void anim2a_update(Enemy *e, World *w);      /* $81:F2C3 */
void palcycle_update(Enemy *e);              /* $81:F0C7 (init $81:F0C2: +7E = 0) */

#define ANIM2B_DESC 0xF326      /* type $2B: a 2x3-tile block switched by a list of frame counts */
void anim2b_init(Enemy *e, World *w);        /* +00 $81:F342 */
void anim2b_update(Enemy *e, World *w);      /* +02 $81:F378 */

#define WOBBLE_DESC 0xEC9F      /* type $21: a wobbling line offset until the progress reaches $1A0 */
void wobble_init(Enemy *e);                  /* +00 $81:ECBF */
void wobble_update(Enemy *e, World *w);      /* +02 $81:ECFE */
void wobble_remove(Enemy *e);                /* +04 $81:ECF5 */
#define PALSET_DESC 0xF06E      /* type $25: one 32-byte colour set, then gone */
#define SHUTTER_DESC 0xF3DE     /* type $2C: BG2 blocks replaced row by row */
#define TEXT_DESC 0x81B8        /* type $3A: scrolling text on BG3 */
void palset_init(Enemy *e);                  /* +00 $81:F086 (+02 nothing) */
void shutter_init(Enemy *e);                 /* +00 $81:F3FA */
void shutter_update(Enemy *e);               /* +02 $81:F401 */
void text_init(Enemy *e);                    /* +00 $80:D1E4 */
void text_update(Enemy *e, World *w);        /* +02 $80:D1EC */

#endif
