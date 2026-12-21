/* FF2 per-frame combat resolver (docs/re/ff2_engine_notes.md, "Combat"). */
#ifndef COMBAT_H
#define COMBAT_H

#include <stdint.h>

typedef struct {
    uint16_t base;        /* slot address */
    uint8_t type;         /* +03 (type and index a word at an even offset, as a PlayerObj's chr and index) */
    uint8_t index;        /* +04: player number (0/1; 2: the third player) */
    uint8_t flags;        /* +00: bit 7 active */
    uint8_t f0a;          /* +0A */
    uint8_t facing;       /* +0E */
    uint16_t x, y, height;/* +11, +15, +19 */
    uint8_t anim_flags;   /* +33: bit 0 frame, bit 2 attack frame */
    uint8_t box;          /* +53: hurt box id */
    uint8_t attack;       /* +54: attack id (0 = none) */
    uint8_t mode;         /* +65 */
    uint16_t box_table;   /* +66 */
    uint16_t attack_table;/* +68 */
    uint8_t half_depth;   /* +6A */
    uint16_t hit_by;      /* +71: last attacker */
    uint16_t marker;      /* +78 */
    uint16_t serial;      /* +86: animation serial of the current attack */
    uint16_t hit_serial[3]; /* +88, +8A: last attack serial that hit this, per player; [2]: player 3's (World.p3_serial) */
    uint8_t hit_once;     /* +8C: players already hit by this attack (bit per player: 1 << index) */
    uint8_t f97;          /* +97 */
    /* a player's held weapon (the second attack-box path, +54 bit 7) */
    uint8_t weapon;       /* +B1: $FF none */
    uint32_t ov_entry;    /* +3F-+41: the overlay's frame entry (long) */
    uint16_t ox, oz;      /* +44, +4C: the overlay's x and height */
    uint16_t weapon_table;/* +AF: the weapon's attack box table (bank $83) */
    uint8_t slot;         /* (the host's) which fighter this is: no copy from an object writes it */
} Fighter;

/* an attacker's attack box as enemies_vs_player tests it (-DEVP_FIGHTER: the old tests on the fighter). att_box
 * fills state and the raw fields from the attacker's object; the resolver then turns them into the box in place. */
typedef struct {
    uint8_t state;        /* 0: no attack frame (+33 bit 2) or no attack id (+54); 1: a box; 2: no enemy slot (find()) */
    uint8_t hit_once;     /* +8C */
    uint8_t marker;       /* marker_flag with this attacker: 4 when +78 is $F871, else 0 */
    uint8_t facing;       /* +0E (raw) */
    uint8_t attack;       /* +54 (raw) */
    uint8_t half;         /* +6A */
    uint8_t w, h;         /* the attack box's +2, +3 */
    uint8_t dmg_lo, dmg_hi; /* its +4, +5 */
    uint16_t table;       /* +68 (raw) */
    uint16_t x, y, z;     /* raw: +11, +15, +19; then the box centre (hit_x, the depth, hit_z) */
} AttBox;

#define ATT_BOXES 16

/* The players as the resolver reads and writes them: their objects (struct PlayerObj, game/player/player.h), no
 * player fighter; -DPLAYER_FIGHTERS (and tools/harness/combat_check.c): Fighters, as the enemies */
#ifndef PLAYER_FIGHTERS
struct PlayerObj;
typedef struct PlayerObj CombatPlayer;
#else
typedef Fighter CombatPlayer;
#endif

typedef struct Combat {
    CombatPlayer *player[3];  /* $1000, $10B8; [2]: player 3 when player_count is 3 */
    Fighter *enemy[14];       /* $1170 + n * $B7 */
    uint16_t attackers[32];   /* $AD6A: attackers registered this frame */
    uint8_t attacker_count;   /* $AD86 */
    uint8_t no_friendly_fire; /* $AD9C: player-vs-player test off when non-zero */
    uint8_t player_count;     /* 0 or 2: FF2's two players; 3: player[2] too (docs/re/three_players.md) */
    uint8_t no_effects;       /* $ADCB: hit spark/sound off */
    uint8_t no_sound;         /* $D60D */
    /* scratch FF2 leaves in globals ($AD87-$ADA2) for the hit handlers */
    uint16_t attacker;        /* $AD87 */
    uint16_t ax, ay, az;      /* $AD89, $AD8B, $AD8D: box centre of the tested attack/hurt box */
    uint8_t aw, ah, ahalf;    /* $AD8F, $AD90, $AD91 */
    uint8_t who;              /* $AD92 */
    uint16_t aserial;         /* $AD93 */
    uint8_t direction;        /* $AD95: knock-back direction */
    uint8_t damage_lo, damage_hi; /* $AD96, $AD97 */
    uint8_t marker_flag;      /* $AD98 */
    uint8_t param;            /* $AD99 */
    uint16_t attacker_x;      /* $AD9A */
    uint16_t hit_x, hit_z;    /* $AD9D, $AD9F: hit point */
    uint8_t vw, vh;           /* $ADA1, $ADA2: victim box size */
    /* enemy fighters older than their objects (bit n: enemy[n]), copied again
     * by fresh(c, n) on their next use; 0 when every fighter is current */
    uint16_t stale;
    void (*fresh)(struct Combat *c, int n);
    /* 0 when stale enemy n's fighter, copied now, would surely fail the scan's
     * tests (active, +0A, the serial, mode, a box, the depths): the scan then
     * leaves it stale. 0 (no function): every enemy is copied */
    int (*peek)(struct Combat *c, int n);
    /* 1 when stale enemy n's fighter, copied now, would fail enemies_vs_player's first tests (+8C against who, +33
     * bit 2, the attack id); it sets marker_flag from the object as that copy would. 0 (no function): copied */
    int (*peek_attacker)(struct Combat *c, int n);
    /* attackers[i]'s box from its object (state 2: none, the fighter path); bit i of att_valid: att_boxes[i] made
     * since the host last changed an object (the host clears it at each refresh). 0 (no function): the fighters */
    void (*att_box)(struct Combat *c, uint16_t base, AttBox *b);
    uint16_t att_valid;
    /* bit n: enemy n's fighter, copied now, would fail the scan's first tests (active, +0A, +65 >= 2, a frame and a
     * box) until the host next changes an object; 0: not known (-DSCAN_PEEK: not used) */
    uint16_t unhittable;
    AttBox *att_boxes;    /* [ATT_BOXES]: the first attackers' (any after them: the fighter path) */
#ifndef PLAYER_FIGHTERS
    uint16_t *p3_serial;  /* World.p3_serial: [0] / [1] player 3's last serial on players 1 / 2 (a player's +88 / +8A
                           * hold players 1 and 2's) */
#endif
    /* the first enemy n in mask m (in order) whose fighter, copied now, would pass scan_enemies' tests (active, +0A,
     * try_victim's: the serial, mode, a frame, a box, the depths, x and z), from its object; -1: none. 0 (no
     * function): the scan copies and tests each enemy (c->peek) */
    int (*scan_first)(struct Combat *c, uint16_t m);
} Combat;

/* hit handlers FF2 calls (implemented by the reactions code); an enemy's (a Fighter) and a player's */
void combat_victim_hit(Combat *c, Fighter *victim);              /* $81:8259 */
void combat_attacker_landed(Combat *c, Fighter *attacker);       /* $81:8260 */
void combat_spark(Combat *c, uint16_t d, uint16_t a);           /* $82:CDF3, FF2's D and A */
void combat_sound(Combat *c, Fighter *attacker);                 /* $82:8671 -> $82:D021 */
#ifndef PLAYER_FIGHTERS
void combat_player_hit(Combat *c, CombatPlayer *victim);         /* $81:8259 on a player */
void combat_player_landed(Combat *c, CombatPlayer *attacker);    /* $81:8260 for a player */
void combat_player_sound(Combat *c, CombatPlayer *attacker);     /* $82:8671 for a player */
#else
#define combat_player_hit combat_victim_hit
#define combat_player_landed combat_attacker_landed
#define combat_player_sound combat_sound
#endif

void combat_resolve(Combat *c);                                  /* $82:8017 */

#endif
