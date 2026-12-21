/* FF2 shared reactions (state 0), rewritten from $80:F783-$80:FAE9. */
#ifndef REACT_H
#define REACT_H

#include "../ai/ff2_world.h"

/* What the combat resolver knows about a hit ($AD95-$AD9F and the attacker). */
typedef struct {
    uint16_t attacker;     /* the object that hit (A on entry) */
    uint8_t att_kind;      /* attacker +64: attack kind (sound) */
    /* damage comes from the object in the victim's +71 (the attacker, or the
     * player who threw the object that hit) */
    uint32_t att_table;    /* that object's +78: damage table (24-bit) */
    uint8_t att_level;     /* that object's +7B */
    uint8_t direction;     /* $AD95: the victim's new facing */
    uint8_t type;          /* $AD96: damage type (bit 7 a flag) */
    uint8_t index;         /* $AD97: damage table index */
    uint8_t mode;          /* $AD98: how the table is read (0, 2, 4) */
    uint16_t spark_x, spark_z; /* $AD9D, $AD9F: hit point x and height */
    uint8_t no_effects;    /* $ADCB */
} HitInfo;

/* every field 0, one by one: after memset(&h, 0, sizeof h) and stores to its first fields
 * GCC's dead-store pass may start the memset at an odd byte and still clear it with long
 * stores (an address error on the 68000; seen in thrown_hits and knife_update) */
static inline void hit_clear(HitInfo *h)
{
    h->attacker = 0; h->att_kind = 0; h->att_table = 0; h->att_level = 0; h->direction = 0;
    h->type = 0; h->index = 0; h->mode = 0; h->spark_x = 0; h->spark_z = 0; h->no_effects = 0;
}

void react_update(Enemy *e, World *w);              /* $80:F79A */
void obj_overlay_load(Enemy *e);                     /* $82:E07A: the overlay's entry from its table */
/* $81:8325: the overlay ($83:C3FC, frame +8E) loaded, hidden */
void obj_overlay_stars(Enemy *e, World *w);
/* $81:834A: the overlay on the ground under the object, shown every other frame */
void obj_overlay_follow(Enemy *e);
void obj_overlay_off(Enemy *e);                      /* $81:835F */
/* the 16-bit record at offset y of the object's reaction table (+75) */
uint16_t reaction_anim(const Enemy *e, uint16_t y);
uint8_t reaction_byte(const Enemy *e, uint8_t y);
void getup_flag(Enemy *e);                          /* $80:FA77 */
void react_enter(Enemy *e, World *w, uint8_t sub);  /* $80:F783 */
void obj_award_hit(Enemy *e, World *w);             /* $80:FABF: the score for the last hit */

uint16_t obj_damage(const Enemy *e, const HitInfo *h);  /* $80:F46D */
uint16_t hit_damage(uint8_t defence, const HitInfo *h);
/* $80:F45C on any health word: 1 when the damage was 0 or health is now 0 */
uint8_t health_take(uint16_t *health, uint16_t damage);
/* $80:F45C: returns 1 when the damage was 0 or health is now 0 */
uint8_t obj_take_damage(Enemy *e, uint16_t damage);
void obj_release(Enemy *e, World *w);                  /* $81:8366 */

/* engine hooks the reactions call */
void eng_sound(uint8_t id);                          /* $81:80B1 */
extern int react_unported;                           /* set on an unported path */

#endif
