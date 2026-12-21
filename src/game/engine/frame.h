/* One FF2 game frame ($80:DAD5) on the C objects. */
#ifndef FRAME_H
#define FRAME_H

#include "../ai/ff2_world.h"
#include "../player/player.h"

/* the frame-entry fields the draw pass copies ($82:E211): +33 = +32, and with a
 * frame, the hurt box (+53) and attack id (+54) */
void frame_fields_enemy(Enemy *e);
void frame_fields_player(PlayerObj *p);

/* one game frame (pads: one per player slot, world_players); returns 0 to
 * play on, 1 at the end of the area, 3 when every player is out ($80:DB30) */
int game_frame(World *w, const Pad *pads);

/* one frame of FF2's game-mode loop: play, and between areas the end-of-area
 * effect, fades, the next area's setup and title card ($80:D67C); returns
 * game_frame's result in play, else 0 */
int game_step(World *w, const Pad *pads);
/* the platform's: 1 when a Start was newly pressed this frame on any player's controls (FF2's
 * $2440 | $2446 bit $1000, pads 1 and 2); the scene between stages (AREA_SCENE) ends on it */
extern uint8_t eng_start_pressed;

/* the enemy-area objects as the physics sees them (rebuilt before each object) */
void frame_bodies(World *w);
#ifdef BODY_CHECK
extern unsigned long body_check_n, body_check_bad;   /* the kept Bodies compared, those differing from a full copy */
#endif

/* the players' views the enemy AI reads (World.player, player3) from the
 * player objects: flags, x, depth, height */
static inline void frame_player_views(World *w)
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        Player *v = player_view(w, i);
        const PlayerObj *p = w->players[i];
        v->flags = p->flags; v->x = p->x; v->y = p->y; v->height = p->height;
    }
}

#endif
