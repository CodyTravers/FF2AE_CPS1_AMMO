/* FF2's ending (ending.c, docs/re/ending.md): the rescue's figures (type $3C),
 * the post-boss scene and the ending's director (type $39), the ending's
 * scenes ($38, $35, $36) and the ending's loop ($80:C26F). */
#ifndef ENDING_H
#define ENDING_H

#include "../ai/ff2_world.h"

#define FIGURE_DESC 0x8198      /* type $3C: a figure of the rescue / the ending, drawn only */
void figure_init(Enemy *e);                  /* +00 $80:CEE6 */
void figure_remove(Enemy *e);                /* +04 $80:CF37 */

#define DIRECTOR_DESC 0x8178    /* type $39: the ending's director */
#define SCENES_DESC 0x8118      /* type $38: the scenes after the credits (sub-type 1: a figure) */
#define END_DESC 0x8138         /* type $35: the end's director */
#define END_FIGURE_DESC 0x8158  /* type $36: the end's figure */

/* the text layer's writes (presentation): `words` tile words to VRAM word address `vram` */
extern void (*eng_ending_text)(uint16_t vram, uint16_t words, const uint16_t *tiles);
/* lines the platform adds to the credits ($80:C96B): n lines of 16 characters before list line `at` */
extern const char *const *eng_extra_credits;
extern uint8_t eng_extra_credits_n, eng_extra_credits_at;

/* graphics bytes to VRAM (presentation): the last picture's $7F:E000 to $3800 */
extern void (*eng_ending_gfx)(uint32_t src, uint16_t vram, uint16_t bytes);

int ending_init(Enemy *e, World *w);         /* 1 when the type is one of these */
int ending_update(Enemy *e, World *w);
int ending_remove(Enemy *e, World *w);

/* the ending's loop bodies, a frame ($80:C2BE-$80:C2D6, $80:AA69-$80:AA81;
 * $80:B743-$80:B757 with shake 0); 1 once $D60E is set */
int ending_frame(World *w, int shake);
/* 1 while the director waits for a button on either pad (the closing words, $80:CECC) */
/* the platform's text in place of FF2's: a closing-words block ($80:CDE8's $83:EBED blocks) whose characters
 * are eng_text_from is written as eng_text_to (the same length); null (the checks): FF2's */
extern const char *eng_text_from, *eng_text_to;
int ending_wants_button(World *w);
/* 1 from the ending's last screen's figures to its fade-out: the closing words' (state 16 from sub-state
 * $12, $80:CE60) or the last picture's (state 10 from its fade-in, sub-state $0A) */
int ending_last_screen(const World *w);
void ending_start(World *w);                 /* $80:C26F up to its loop */
void ending_finish(World *w);                /* after the loop ($80:F32F, $82:C2AD) */

/* $80:D066: a line of 24 characters ($83:DCB8 + x) into the text layer at row +84 (two rows), from the
 * slot's +84 / +98 / +9B transfer fields */
void ending_text_line(Enemy *e, uint16_t x);
/* the scene between stages ($80:D160, after areas 2 and $10; game_step's AREA_SCENE) */
void scene_start(World *w);                  /* $80:D160 up to its loop */
/* one pass of its loop ($80:D1A3): start, a Start newly pressed this frame; 1 when the loop ends */
int scene_frame(World *w, int start);
void scene_finish(World *w);                 /* after the loop ($80:D1D3: $80:F32F, the screen off) */
/* 1 once the story text has ended (type $3A at sub 6: the next pass sets $D60E and ends the loop) */
int scene_text_done(const World *w);

#endif
