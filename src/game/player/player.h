/* FF2 player characters (docs/re/player.md). */
#ifndef PLAYER_H
#define PLAYER_H

#include <stdint.h>

#include "../ai/ff2_world.h"
#include "../engine/anim.h"
#include "../engine/react.h"
#include "../engine/physics.h"

/* A pad record ($243E player 1, $2444 player 2). */
typedef struct {
    uint16_t held;     /* +0: high byte bits 3-0 = up, down, left, right */
    uint16_t now;      /* +2 */
    uint16_t pressed;  /* +4 */
} Pad;

/* Player slot ($1000 / $10B8); slot offsets noted. */
typedef struct PlayerObj {
    uint16_t base;
    uint8_t flags;        /* +00: bit 7 active, bit 5 can be engaged */
    uint16_t desc;        /* +01: type descriptor */
    uint8_t chr;          /* +03: character */
    uint8_t index;        /* +04: player number */
    uint8_t state, sub, step; /* +05-+07 */
    uint8_t f08;          /* +08: settle counter */
    uint8_t hitstop;      /* +09 */
    uint8_t invuln;       /* +0A */
    uint8_t dir;          /* +0B: direction held (8 = none); heading in scripted walks */
    uint16_t speed;       /* +0C: scripted walk speed */
    uint8_t facing;       /* +0E */
    uint16_t xfrac, x;    /* +0F, +11 */
    uint16_t yfrac, y;    /* +13, +15 */
    uint16_t hfrac, height; /* +17, +19 */
    uint16_t vxfrac, vx;  /* +1B, +1D */
    uint16_t vyfrac, vy;  /* +1F, +21 */
    uint16_t vzfrac, vz;  /* +23, +25 */
    uint16_t draw;        /* +29 */
    uint8_t f2b;          /* +2B */
    uint8_t f2c;          /* +2C: graphics set */
    Anim an;              /* +2E-+38, +86, +8C */
    uint8_t f2d;          /* +2D: palette id */
    uint8_t f34;          /* +34: draw flags */
    uint8_t f5b;          /* +5B: the palette id drawn (+2D, or a flash) */
    uint8_t ov_pal, ov_prio, ov_frame; /* +39, +3A, +3B: overlay (held weapon): graphics set, palette id, frame */
    uint16_t tx, ty;      /* +42, +46: scripted walk target */
    uint16_t ov_table;    /* +3C (bank +3E) */
    uint8_t ov_bank;      /* +3E */
    uint16_t ov_entry;    /* +3F (bank +41): the overlay's frame */
    uint8_t ov_entry_bank; /* +41 */
    uint16_t ox, oy, oz;  /* +44, +48, +4C: the overlay's position */
    uint8_t f4e;          /* +4E: weapon just taken */
    uint8_t box;          /* +53 */
    uint8_t attack;       /* +54: attack id from the frame */
    uint8_t kind;         /* +64: attack kind */
    uint8_t mode;         /* +65 */
    uint16_t box_table;   /* +66 */
    uint16_t attack_table; /* +68 */
    uint8_t half_depth;   /* +6A */
    uint16_t health_max;  /* +6B */
    uint16_t health;      /* +6D */
    uint16_t prev_health; /* +6F */
    uint16_t hit_by;      /* +71 */
    uint16_t holding;     /* +73: grabbed object */
    uint32_t dmg_table;   /* +78 (24-bit) */
    uint8_t level;        /* +7B */
    uint8_t defence;      /* +7C */
    uint8_t timer;        /* +7E */
    uint8_t f7f;          /* +7F */
    uint8_t knees;        /* +82: knee hits on the held enemy */
    uint16_t hit_serial[2]; /* +88, +8A: last attack serial that hit this, per player */
    uint16_t pad_addr;    /* +8D */
    Pad pad_last;         /* the pad record at +8D this frame (read by $82:FB3B) */
    uint16_t walk_clock;  /* +8F */
    uint8_t combo_window; /* +91 */
    uint8_t combo_landed; /* +92 */
    uint8_t combo;        /* +93 */
    uint8_t air_kick;     /* +94 */
    uint8_t air_attack;   /* +95 */
    uint8_t wall;         /* +96 */
    uint8_t special;      /* +97 */
    uint8_t special_wait; /* +98 */
    uint8_t hold_time;    /* +99: grab hold time left */
    uint8_t lives;        /* +A2 (BCD) */
    uint8_t fa3;          /* +A3: bit 0 score changed */
    uint16_t score_lo;    /* +A4: score, low four BCD digits */
    uint16_t score;       /* +A6: score, high BCD digits */
    uint16_t extend_at;   /* +A8 (BCD) */
    uint8_t faa, fab;     /* +AA, +AB */
    uint8_t on_object;    /* +AC: standing on a solid object */
    uint16_t fad;         /* +AD */
    uint8_t weapon;       /* +B1: $FF none */
    uint16_t btn_attack;  /* +B2 */
    uint16_t btn_jump;    /* +B4 */
    uint16_t btn_third;   /* +B6 */
} PlayerObj;

/* BCD add of two 4-digit words with a carry in and out (SED; ADC) */
uint16_t bcd_add16c(uint16_t a, uint16_t b, unsigned *carry_io);
/* $82:A78E: into the hurt state with `kind` (+7E); 2 = knocked down */
void player_knock(PlayerObj *p, uint8_t kind);
/* $82:A61A, $82:A646: grabbed by an enemy (state $20: the holder moves it) */
void player_grabbed(PlayerObj *p, World *w, uint16_t holder);
void player_anim(PlayerObj *p, uint8_t id);   /* $82:9CA5 alone ($82:A63D: $90, $82:A646: $66) */
/* $82:A61A, then animation `anim` (`$82:A63D` $90, `$82:A646` $66, `$82:A64F` 0) */
void player_held(PlayerObj *p, World *w, uint8_t anim, uint16_t holder);
/* scripted actions for the camera programs (state $20 + 2..8, FF2's 17-20) */
void player_walk_to(PlayerObj *p, uint16_t x, uint16_t y, uint8_t kind);   /* $82:BFE4 */
void player_hop(PlayerObj *p);                                            /* $82:C17A */
void player_pose(PlayerObj *p);                                           /* $82:C206 */
void player_leap(PlayerObj *p);                                           /* $82:C23D */
void player_release_script(PlayerObj *p, World *w);                       /* $82:A658 */
void player_let_go(PlayerObj *p, World *w);                               /* $82:9C90 */
/* $80:F426: object reset (flags $80, draw and fight state) */
void player_reset(PlayerObj *p, World *w);
/* $82:A23B: in play (+AB = 5), full health maximum, moves and weapon cleared */
void reset_fields(PlayerObj *p);
/* $82:A040: drop the held weapon (a thrown item, type $16) */
void player_drop_weapon(PlayerObj *p, World *w);
/* $82:A6F9: back into play at the first open spot around the camera,
 * dropping in, invulnerable for 60 frames, full health */
void player_respawn(PlayerObj *p, World *w);
/* $82:A17F: one more life */
void player_add_life(PlayerObj *p);
/* $82:D04E: heal by table entry `index` up to the maximum */
void player_heal(PlayerObj *p, uint8_t index);

/* $82:A2B2: one frame of a player. */
void player_update(PlayerObj *p, World *w, const Pad *pad);
/* $82:9BD7: type descriptor +06, the player was hit */
void player_was_hit(PlayerObj *p, World *w, const HitInfo *h);
/* $80:F54D: nearest enemy in front within `reach` that can be grabbed, or 0 */
uint16_t player_grab_target(const PlayerObj *p, const World *w, uint16_t reach);

/* $82:D021: add score table entry `index` ($82:F873) */
void player_award(PlayerObj *p, uint8_t index);

/* the player as the physics and box tests see it */
void player_body(const PlayerObj *p, Body *b);

/* set when a path not ported yet is reached */
extern int player_unported;

/* engine hooks */
void eng_score_hud(PlayerObj *p);    /* $82:CC31 */
void eng_lives_hud(PlayerObj *p);    /* $82:CC98 */

#endif
