/*
 * FF2's per-frame stage routines outside the object passes ($80:DAD5):
 * stage time ($82:C923), the enemy level ramp ($80:D5B2), screen shake
 * ($80:91A1), the GO reminder ($82:9A85) and the players' wall probes
 * ($81:85BD). FF2's HUD tile writes ($82:C94F, $82:9AD5) are left out: the
 * CPS-1 build draws its HUD from these values.
 */
#include "stage.h"
#include "glue.h"
#include "physics.h"
#include "../ai/engine.h"
#include "../player/player.h"

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

static uint8_t bcd_dec(uint8_t v)
{
    return (uint8_t)((v & 0x0F) ? v - 1 : v - 7);
}

int stage_time_tick(World *w)
{
    Level *l = &w->lv;
    if (w->cutscene) return 0;
    if (--l->time_frames) return 0;
    l->time_frames = l->time_reload;
    if (l->time == 0) return !l->infinite_time;
    l->time = bcd_dec(l->time);
    hook(0x82C94F, 0);
    return 0;
}

/* $82:BF38 for one player */
static void time_out_player(PlayerObj *p)
{
    p->health = 0;
    if (((p->flags ^ 0x80) & 0x90) == 0) {      /* in play, not dying */
        p->invuln = 0;
        player_knock(p, 2);                      /* $82:A78E */
    }
}

void stage_time_reset(World *w)
{
    w->lv.time_frames = w->lv.time_reload;
    w->lv.time = 0x99;
    hook(0x82C94F, 0);
}

void stage_time_out(World *w)
{
    if (w->no_effects) { w->no_effects = 0xFF; return; }
    time_out_player(w->players[0]);
    time_out_player(w->players[1]);
    if (w->player_count == 3) time_out_player(w->players[2]);
    stage_time_reset(w);
}

void stage_ramp(World *w)
{
    Level *l = &w->lv;
    uint16_t n = (uint16_t)(l->ramp_count + 1);
    if (n >= l->ramp_period) {
        uint8_t v = (uint8_t)(w->level_default + 1);
        if (v >= l->level_max) v = l->level_max;
        w->level_default = v;
        n = 0;
    }
    l->ramp_count = n;
}

void stage_shake_start(World *w)
{
    w->lv.shake = 0x10;
}

void stage_shake(World *w)
{
    Level *l = &w->lv;
    if (l->shake) l->shake--;
    l->shake_y = data16(0x82E4AB + l->shake * 2);
    l->cam_copy[0] = w->cam_x;
    l->cam_copy[1] = (uint16_t)(w->cam_y + l->ab4b + l->shake_y - 1);
    l->cam_copy[2] = l->cam2_x;
    l->cam_copy[3] = (uint16_t)(l->cam2_y + l->shake_y - 1);
}

/* $82:9A3D */
static void go_show(World *w)
{
    Level *l = &w->lv;
    uint8_t s = w->section;
    if (l->go_timer) hook(0x829AD5, 0x60);
    if (s == 0) return;
    if (s == 1 || s == 5) { l->go_pos = 0x4D9A; l->go_count = 0x18; }
    else if (s == 3 || s == 7) { l->go_pos = 0x4E8E; l->go_count = 0x30; }
    else { l->go_pos = 0x4CAE; l->go_count = 0x48; }
    l->go_timer = 0x60;
}

void stage_go_reminder(World *w)
{
    Level *l = &w->lv;
    uint16_t n = 0;
    if (!w->cutscene && w->section != 0 && w->section < 9 && !l->wave) {
        n = (uint16_t)(l->d626 + 1);
        if (n >= 0x1A4) { go_show(w); n = 0; }
    }
    l->d626 = n;
    if (l->go_timer) {
        uint8_t was = l->go_timer;                  /* FF2 tests the value before the decrement */
        if (--l->go_timer == 0) hook(0x829AD5, 0x60);
        else if (!(was & 0x0F)) hook(0x829AD5, (uint8_t)((was & 0x10) ? l->go_count : 0));
    }
}

static inline __attribute__((always_inline)) void wall_probe(World *w, Player *v, const PlayerObj *p, uint8_t k)
{
    uint16_t x = (uint16_t)(p->x + data16(0x83DB81 + k * 4));
    uint16_t y = (uint16_t)(p->y + data16(0x83DB83 + k * 4));
    uint16_t sy = (uint16_t)(y - w->cam_y);
    uint8_t r;
    if (sy < 0x60 || sy >= 0xD8) r = 1;           /* $80:F012: off the walkable band */
    else r = physics_probe(w->phys, x, y, p->height);
    v->occ[k] = r == 1;
}

/* bit 0 of the tick picks the player, the next three the point; player 3
 * is probed with player 2, at the same point (docs/re/three_players.md) */
void stage_wall_probe(World *w)
{
    uint8_t t = w->tick_a, k = (t >> 1) & 7;
    wall_probe(w, &w->player[t & 1], w->players[t & 1], k);
    if (w->player_count == 3 && (t & 1)) wall_probe(w, &w->player3, w->players[2], k);
}

/* 3 when every player is out (+AB < 3); while the arcade shell runs the
 * game (World.shell) only when it says so (bit 1: nobody playing, selecting
 * or entering), so its countdowns run in the panels until then */
int stage_result(const World *w)
{
    if (w->lv.area_end) return 1;
    if (w->shell != 1 && w->players[0]->fab < 3 && w->players[1]->fab < 3 &&   /* (shell 0 or 3) */
        (w->player_count != 3 || w->players[2]->fab < 3)) return 3;
    return 0;
}
