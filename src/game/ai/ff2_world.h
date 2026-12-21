/*
 * FF2 object and world state used by enemy AI.
 *
 * Field names follow the FF2 object slot layout documented in
 * docs/re/ff2_engine_notes.md; the slot offset of each field is noted so the
 * frame-by-frame check can load and compare FF2 memory directly.
 * State, sub-state and step keep FF2's encoding (value = 2 x number).
 */
#ifndef FF2_WORLD_H
#define FF2_WORLD_H

#include <stdint.h>

#include "../engine/anim.h"

#define P1_BASE 0x1000
#define P2_BASE 0x10B8
/* the arcade edition's third player (docs/re/three_players.md): a slot
 * address outside FF2's object area ($1000-$1B71), so no FF2 recording or
 * check ever maps it and world_enemy() never takes it for an enemy */
#define P3_BASE 0x0F48

typedef struct {
    uint16_t base;       /* the slot's own address (not stored in the slot) */
    uint8_t flags;       /* +00: bit 7 active, bit 6 off screen, bit 5 engageable, bit 4 down */
    uint8_t f08;         /* +08 (kept in the alignment gap before desc: the layout is unchanged) */
    uint16_t desc;       /* +01: type descriptor (bank $81) */
    uint8_t type;        /* +03 */
    uint8_t f04;         /* +04 */
    uint8_t f0a;         /* +0A */
    uint8_t state;       /* +05 */
    uint8_t sub;         /* +06 */
    uint8_t step;        /* +07 */
    uint8_t hitstop;     /* +09 */
    uint8_t facing;      /* +0E: 1 = target is to the left */
    uint16_t xfrac;      /* +0F */
    uint16_t x;          /* +11 */
    uint16_t yfrac;      /* +13 */
    uint16_t y;          /* +15: depth */
    uint16_t hfrac;      /* +17 */
    uint16_t height;     /* +19 */
    uint16_t vxfrac;     /* +1B */
    uint16_t vx;         /* +1D */
    uint16_t vyfrac;     /* +1F */
    uint16_t vy;         /* +21 */
    uint16_t vzfrac;     /* +23: vertical speed (16.16, up is positive) */
    uint16_t vz;         /* +25 */
    uint16_t draw;       /* +29 */
    uint8_t f2b;         /* +2B */
    uint8_t f2c, f2d;    /* +2C graphics set, +2D palette id */
    uint8_t fa5;         /* +A5 (with fa6: a score, when a hit's points go to an enemy; in an alignment gap) */
    Anim an;             /* +2E-+38, +86, +8C: animation (game/engine/anim.c) */
    uint8_t f34;         /* +34: draw flags (bit 0 blink, bit 1 overlay) */
    uint8_t ov_pal;      /* +39 overlay graphics set */
    uint8_t ov_prio;     /* +3A overlay palette id */
    uint8_t ov_frame;    /* +3B */
    uint16_t ov_table;   /* +3C (bank +3E) */
    uint8_t ov_bank;     /* +3E */
    uint16_t ov_entry;   /* +3F (bank +41) */
    uint8_t ov_entry_bank; /* +41 */
    uint16_t ox, oy, oz; /* +44, +48, +4C: overlay position */
    uint16_t oxfrac, oyfrac, ozfrac; /* +42, +46, +4A */
    uint8_t f4e;         /* +4E */
    uint8_t box;         /* +53: collision box id */
    uint8_t f54;         /* +54 */
    uint8_t kind;        /* +64: attack kind */
    uint8_t mode;        /* +65 */
    uint16_t box_table;  /* +66: box table (bank $83) */
    uint16_t attack_table; /* +68: attack box table (bank $83) */
    uint8_t half_depth;  /* +6A */
    uint16_t health_max; /* +6B */
    uint16_t health;     /* +6D */
    uint16_t prev_health; /* +6F: health shown on the HUD bar */
    uint16_t hit_by;     /* +71: last attacker */
    uint16_t held_by;    /* +73: object holding this one */
    uint16_t fa6;        /* +A6 (in an alignment gap) */
    uint32_t reactions;  /* +75: reaction table (24-bit) */
    uint32_t dmg_table;  /* +78: damage / stats table (24-bit; bank $FF = none) */
    uint8_t f7b, f7c;    /* +7B, +7C (defence) */
    uint8_t aggression;  /* +7D */
    uint8_t timer;       /* +7E */
    uint8_t delay;       /* +7F */
    uint8_t f80;         /* +80 */
    uint8_t f81;         /* +81 */
    uint8_t variant;     /* +8D */
    uint16_t hit_serial[2]; /* +88, +8A: last attack serial that hit this, per player */
    uint8_t f8e;         /* +8E */
    uint8_t f91;         /* +91 */
    uint16_t target;     /* +8F: P1_BASE or P2_BASE (P3_BASE: player 3) */
    uint8_t pos;         /* +92: surround position */
    uint16_t px;         /* +93: walk-to x */
    uint16_t py;         /* +95: walk-to depth */
    uint16_t script;     /* +97: attack script address (bank +99) */
    uint8_t script_bank; /* +99 */
    uint8_t f9a;         /* +9A */
    uint8_t f9b;         /* +9B */
    uint8_t fa0;         /* +A0 */
    uint8_t f5b;         /* +5B: palette id drawn (+2D, or a flash) */
    uint8_t f82, f83;    /* +82, +83 */
    uint8_t f9c;         /* +9C */
    uint8_t heading;     /* +0B: direction of travel, 256 to a turn */
    uint16_t speed;      /* +0C */
    uint8_t f9d, f9e;    /* +9D, +9E */
    uint8_t f9f;         /* +9F (type $04 reads +9F/+A0 as one word) */
    uint8_t fa1, fa2;    /* +A1, +A2 */
    uint8_t f84;         /* +84 */
    uint8_t f85;         /* +85 */
    uint8_t fa8;         /* +A8 (in an alignment gap: the ending's talking-face timer) */
    uint16_t fa3;        /* +A3 */
} Enemy;

typedef struct {
    uint8_t flags;   /* +00 */
    uint16_t x;      /* +11 */
    uint16_t y;      /* +15 */
    uint16_t height; /* +19 */
    uint8_t occ[16]; /* +9A: surround position taken (positions 0-15) */
} Player;

/* Level flow state (docs/re/level.md) */
typedef struct {
    uint16_t scenery, enemies, wave; /* $D61A, $D61C, $D61E: script cursors (bank $84 from $C000) */
    uint16_t delay;          /* $D620: timed-script delay */
    uint8_t end_count;       /* $D622 */
    uint8_t d612_lo;         /* $D612 (with d612_hi): a camera program's object; both bytes in alignment gaps */
    uint16_t op;             /* $D624: cursor of the command running */
    uint16_t progress_frac, progress; /* $D616, $D618: scroll progress */
    uint8_t spawn_hold;      /* $D73C */
    uint8_t d612_hi;         /* $D613 */
    uint16_t cam_xfrac, cam_yfrac;    /* $AB3B, $AB3F */
    uint16_t cam2_xfrac, cam2_x, cam2_yfrac, cam2_y; /* $AB43-$AB49: second layer */
    uint16_t ab4b, ab4d;
    uint16_t speed_frac, speed;       /* $AB50, $AB52 */
    uint16_t section_end;    /* $AB54 */
    uint16_t ab56, ab58;     /* $AB56, $AB58: the section start against the progress */
    uint16_t arena_l, arena_r; /* $AB5A, $AB5C: section 9's camera limits */
    uint16_t stream[4];      /* $AB5F, $AB61, $AB63, $AB65: background streaming counters */
    uint8_t parallax;        /* $AB5E: second layer speed mode */
    uint8_t cam_mode;        /* $ADDB */
    uint8_t addc, addd;
    uint8_t area_end;        /* $ADCA */
    uint16_t cam_copy[4];    /* $2032, $2034, $2036, $2038 */
    uint8_t d623;            /* $D623 */
    uint16_t d626;           /* $D626 */
    uint8_t go_timer;        /* $D628: GO arrow */
    uint16_t go_count, go_pos; /* $D629, $D62B */
    uint16_t time_frames;    /* $D862: frames left in this time unit */
    uint8_t time;            /* $D864: stage time, BCD */
    uint16_t time_reload;    /* $ADD9: frames per time unit */
    uint8_t infinite_time;   /* arcade DIP: the stage time never runs out */
    uint16_t ramp_count, ramp_period; /* $ADD6, $ADD4: enemy level ramp */
    uint8_t level_max;       /* $ADD3: the ramp's ceiling */
    uint16_t d60e;           /* $D60E: camera program counter / parameter */
    uint8_t d610;            /* $D610: camera program parameter */
    uint8_t shake;           /* $AD67: screen shake frames left */
    uint16_t shake_y;        /* $AD68: screen shake offset */
    uint16_t wobble_y;       /* $DC6F: the back layer's wobble (type $21, an HDMA line offset on the SNES) */
    /* bonus stage (type $10, docs/re/car.md) */
    uint8_t bonus_tally[10]; /* $D8CF-$D8D8: each player's bonus (BCD, 3 bytes at +0 / +3), the count-down */
    uint8_t bonus_flags;     /* $D8D9 */
    uint8_t bonus_part[3];   /* $D8DA-$D8DC: the car parts' damage ($FF: gone) */
    uint16_t bonus_car;      /* $D8DD: the car's slot */
    uint8_t bonus_shake[16]; /* $D8DF-$D8EE: shake timers ($FF: free) */
    /* area transitions (game/engine/area.c, docs/re/level.md) */
    uint8_t adc7;            /* $ADC7: entry in the area list */
    uint8_t area_kind;       /* $ADCC: 0 next area, 1 a stage's first, 2 after a continue, 4 bonus stage */
    uint8_t demo;            /* $ADCE: attract-mode demo */
    uint8_t add1, add2;      /* $ADD1: ramp period setting, $ADD2: the stage's first enemy level */
    uint8_t chr_count[3];    /* $ADC3-$ADC5: players using each character */
    uint16_t area_list;      /* $0108: the area list (bank $84) */
    uint8_t fx_step;         /* $D744: stage-clear / title-card step x 2 */
    uint8_t fx_count, fx_round; /* $D745, $D746 (one word in the sweeps) */
    uint8_t hdma;            /* $D74B: nonzero while the effect holds an HDMA channel (SNES) */
    uint8_t text_timer, text_pos; /* $010B, $010C: title text typing */
    uint16_t text_ptr, text_vram;  /* $010D (bank $82), $0110 */
    uint8_t loop_phase;      /* the game-mode loop's phase (C only) */
    uint8_t loop_result;     /* the frame result that ended the area (C only; 4: the ending done) */
} Level;

typedef struct {
    Player player[2];    /* P1_BASE, P2_BASE */
    uint16_t seed;       /* $AB39 */
    uint8_t move_result; /* $202B: last physics result */
    uint16_t hit_obj;    /* $202D: object met by the last physics step */
    uint16_t draw_reset; /* $2030 */
    uint8_t section;     /* $AB4F */
    uint16_t cam_x;      /* $AB3D */
    uint16_t cam_y;      /* $AB41 */
    uint8_t tick_a;      /* $ADC8 */
    uint8_t tick_b;      /* $D739 */
    uint8_t overlay_pal; /* $ADDE */
    uint8_t no_getup;    /* $D73F */
    uint8_t scratch_201f; /* $201F: scratch */
    uint8_t scratch_2020; /* $2020: $201F's high byte, set by word writes */
    uint16_t scratch_2023, scratch_2027; /* $2023, $2027: scratch words (level script, spawns) */
    uint8_t cutscene;    /* $D60D: input blocked */
    uint8_t no_effects;  /* $ADCB */
    uint8_t no_friendly_fire; /* $AD9C */
    uint8_t adc6;        /* $ADC6 */
    uint8_t enemies_active; /* $D73A: enemies counted against the spawn limit */
    uint8_t enemies_b;   /* $D73B */
    uint16_t boss;       /* $D73D: the stage boss's slot */
    uint16_t spawn_next; /* $D737: where the next free-slot search starts */
    uint8_t level_default; /* $ADD8 */
    uint8_t level_base;  /* $ADD0 */
    uint8_t wall_kick_any; /* $D623: wall kick also off a pushed step */
    uint16_t bg3_x, bg3_y; /* $203A, $203C: BG3 (text layer) scroll */
    struct PhysWorld *phys; /* collision maps, bodies, physics scratch */
    Level lv;
    /* every object, for code that acts on another object (grabs, throws);
     * players[2] is player 3, set only with player_count 3 */
    struct PlayerObj *players[3];
    Enemy *enemies[14];     /* $1170 + n * $B7 */
    /* the ending (game/engine/ending.c) */
    uint16_t pads_any;      /* $2440 | $2446: both pads' buttons this frame (the ending waits for one) */
    uint8_t brightness;     /* $244A: the screen's brightness shadow (0-15), the ending's fades */
    uint8_t options;        /* $2000: the options' difficulty, kept from the boot ($80:C02B); picks the ending's scenes */
    /* these 16 bytes keep player_count 8-aligned as before, so the third player's state (hashed
     * from player_count on) is laid out as it was */
    uint16_t ending_wait;   /* frames the ending's closing words have waited for a button (the arcade shell's timeout) */
    uint8_t spare_m3[10];
    /* The third player (docs/re/three_players.md). Everything here follows
     * `phys`, so the state before it keeps FF2's layout; with player_count
     * 0 or 2 none of it is read and FF2's two-player code runs as it is. */
    uint8_t player_count;   /* player slots in the game: 0 or 2 = FF2's two, 3 = with player 3 (P3_BASE) */
    Player player3;         /* player 3's view, as player[0] and player[1] */
    /* the last attack serial of player 3 that hit each object (FF2 keeps
     * one per player at +88 / +8A): [0], [1] players 1 and 2, [2 + n]
     * enemy slot n */
    uint16_t p3_serial[16];
    /* the arcade shell runs the game (game/arcade/shell_engine.c): FF2's
     * out-of-game player states (0: join, 4: continue) idle, a player out of
     * lives leaves play ($82:A604) and a frame ends the game (result 3, then
     * the continue screen) only with bit 1 set, which the shell sets while
     * nobody is playing, selecting or entering. 0 for FF2's own rules */
    uint8_t shell;
    /* player 3's bonus in a bonus stage (car.c): BCD, laid out as FF2's two at $D8CF / $D8D2
     * (four digits as a word, then the two high digits); cleared with them on a bonus stage's load */
    uint8_t p3_bonus[3];
    /* three players only (game/engine/level.c): the extra entries the running timed wave has spawned, set to 0 when
     * a wave starts */
    uint8_t m4_extra;
} World;

/* set whenever code takes a writable enemy (world_enemy, obj_spawn, the
 * player's item touch): game_frame copies the enemies' Bodies again before the
 * next player only then (game/engine/frame.c) */
extern unsigned char eng_enemy_touch;
/* set by game_frame while the players' Bodies are the live enemies (only the solid ones copied): the first enemy
 * taken writable then keeps what the player's later reads need of the enemies as they still are (game/engine/glue.c:
 * eng_grab's x and y; -DSNAPSHOT_FULL: the full copy) */
extern unsigned char eng_bodies_live;
/* while eng_bodies_live: bit n set when enemy n is active with +0A 0, +65 >= 3 and height under 4 (the enemies
 * player_grab_target can take), as game_frame left them live; after the first enemy taken writable (eng_grab_kept)
 * the same, with their x and y then in eng_grab_x / eng_grab_y */
extern uint16_t eng_grab;
#ifndef SNAPSHOT_FULL
extern unsigned char eng_grab_kept;
extern uint16_t eng_grab_x[14], eng_grab_y[14];
#endif
void eng_bodies_snapshot(World *w);
static inline void eng_touch(World *w)
{
    if (eng_bodies_live) eng_bodies_snapshot(w);
    eng_enemy_touch = 1;
}

/* the enemy slot n at address `base` ($1170 + $B7 n, n < 14), else 14 or more: i = base - $1170 (an address under
 * $1170 wraps above $B7 * 13); no 16-byte run of i holds two multiples of $B7, so eng_slot_of[i >> 4] names the only
 * n that can match and eng_slot_off[n] = $B7 n checks it (game/engine/glue.c; equal to the divide for all 65,536
 * addresses). -DWORLD_ENEMY_MUL: the multiply by 359 */
extern const unsigned char eng_slot_of[149];
extern const unsigned short eng_slot_off[14];
static inline unsigned eng_slot(uint16_t base)
{
#ifndef WORLD_ENEMY_MUL
    uint16_t i = (uint16_t)(base - 0x1170);
    unsigned n;
    if (i > 0xB7 * 13) return 14;
    n = eng_slot_of[i >> 4];
    return n < 14 && eng_slot_off[n] == i ? n : 14;
#else
    uint16_t i = (uint16_t)(base - 0x1170), n;
    if (base < 0x1170) return 14;
    n = (uint16_t)(((uint32_t)i * 359u) >> 16);
    return n < 14 && (uint16_t)(n * 0xB7) == i ? n : 14;
#endif
}

/* the enemy at slot address `base` ($1170 + $B7 n, n < 14), taken writable; 0 for any other address */
#if defined(WORLD_ENEMY_CALL)
Enemy *world_enemy(World *w, uint16_t base);             /* game/engine/glue.c */
#elif !defined(WORLD_ENEMY_DIV)
/* -DWORLD_ENEMY_CALL: out of line (game/engine/glue.c) */
static inline Enemy *world_enemy(World *w, uint16_t base)
{
    unsigned n = eng_slot(base);
    if (n >= 14) return 0;
    eng_touch(w);
    return w->enemies[n];
}
#else
static inline Enemy *world_enemy(World *w, uint16_t base)
{
    uint16_t i = (uint16_t)(base - 0x1170);
    if (base < 0x1170 || i % 0xB7 || i / 0xB7 >= 14) return 0;
    eng_touch(w);
    return w->enemies[i / 0xB7];
}
#endif

/* player slots in play order: 2 (FF2), or 3 with the third player */
static inline int world_players(const World *w) { return w->player_count == 3 ? 3 : 2; }

/* 0, 1, 2 for the players' slot addresses, -1 for any other */
static inline int player_index(uint16_t base)
{
    return base == P1_BASE ? 0 : base == P2_BASE ? 1 : base == P3_BASE ? 2 : -1;
}

/* FF2's lookup of a player by slot address: P2_BASE gives player 2, any
 * other address player 1 (P3_BASE: player 3) */
static inline Player *player_at(World *w, uint16_t base)
{
    return base == P2_BASE ? &w->player[1] : base == P3_BASE ? &w->player3 : &w->player[0];
}
static inline struct PlayerObj *player_obj(World *w, uint16_t base)
{
    return w->players[base == P2_BASE ? 1 : base == P3_BASE ? 2 : 0];
}

/* player i's view (0-2) */
static inline Player *player_view(World *w, int i) { return i < 2 ? &w->player[i] : &w->player3; }

#endif
