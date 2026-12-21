/* FF2's area transitions: what runs between one area's end ($ADCA, the game
 * frame's result 1) and the next area's first frame of play
 * (docs/re/level.md, "Area transitions"). */
#ifndef AREA_H
#define AREA_H

#include "../ai/ff2_world.h"

/* the stage maps an area load builds from bank $84 */
typedef struct {
    uint8_t blocks[256];     /* $D62D: collision block table ($80:E977) */
    uint16_t pages[256];     /* $AB67: stage map page table ($80:9031) */
} AreaMaps;
extern AreaMaps area_maps;

void area_ramp_init(World *w);                   /* $80:D581 */
void area_level_init(World *w);                  /* $82:95EF */
void area_objects_init(World *w);                /* $80:F280 */
void area_players_init(World *w);                /* $82:A197 */
struct PlayerObj;
void area_player_join(World *w, struct PlayerObj *p);   /* a player entering a running area (the arcade shell) */
void area_hud_redraw(World *w);                  /* $82:C893 */
void area_setup(World *w);                       /* $80:DA77 */
void area_load(World *w, AreaMaps *m);           /* $80:DB6D */
void area_teardown(World *w);                    /* $80:DB56 */
void area_clear_start(World *w, uint8_t stage_end); /* $82:C5D4 */
void area_clear_step(World *w);                  /* $82:C604, once per frame */
void area_title_start(World *w, uint8_t title);  /* $82:C306 */
void area_title_step(World *w);                  /* $82:C34C, once per frame */

/* the game-mode loop's phases (Level.loop_phase) */
enum { AREA_PLAY, AREA_CLEAR, AREA_FADE_OUT, AREA_FADE_IN, AREA_TITLE, AREA_STOPPED, AREA_ENDING, AREA_SCENE };

/* the end of the area, from the fade-out's last frame to the next area's
 * fade-in ($80:D7C1-$80:D6C2); 0 when the next area is set up, else the FF2
 * routine that takes over (game over and continue $80:D839: the arcade
 * shell's continue screen, shell_engine.c; the ending $80:C26F, ending.c; the scene
 * between stages $80:D160 after areas 2 and $10, set up by scene_start, ending.c, whose
 * loop game_step runs as AREA_SCENE before area_next_stage) */
uint32_t area_next(World *w);
/* area_next after the scene between stages: the next $ADC6 and its start ($80:D7FE-),
 * or the ending $80:C26F */
uint32_t area_next_stage(World *w);
/* the first area of the stage `w->adc6` (or any area): load, set up, fade in
 * and the title card follow through game_step ($80:D67C) */
void area_start(World *w);
/* after FF2's continue screen ($80:D839 -> $80:E006) with a player entering
 * (+AB 4): $ADCC = 2 and the area again from $80:D699 (the same $ADC6 /
 * $ADC7, no title card); load, set up and fade in follow through game_step */
void area_restart(World *w);
/* the arcade shell's continue in place (not FF2's: arcade Final Fight's): the area as the
 * last life left it, no load or set-up; the screen off, the area's music, the fade-in and the title
 * step as area_restart's (no title card), then play */
void area_resume(World *w);
/* the frame result that starts the end of an area ($80:D74C) */
void area_end(World *w, uint8_t result);
/* the effect is over ($D60D bit 2 clear): the fade-out's lock ($80:D781) */
void area_cleared(World *w);
/* fade-out frames left after this one (60 frames, $80:D7A6) */
int area_fading_out(const World *w);
/* fade-in frames left ($80:D6C5) and its end ($80:D6E0) */
int area_fading_in(const World *w);
void area_faded_in(World *w);

extern int area_unported;

/* graphics sets ($80:823F / $80:8281): the platform allocates its own; the
 * key is FF2's ($201F word, $2021 byte), `who` the slot asking (0: $ADDE) */
uint8_t eng_gfx_alloc(uint16_t key, uint8_t key_hi, uint16_t who);
void eng_gfx_free(uint8_t set);

#endif
