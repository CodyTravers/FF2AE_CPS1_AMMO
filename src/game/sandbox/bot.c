/*
 * Play bot (a check, not FF2; bot.h). Each player, every frame:
 * - target: the nearest fighting enemy (x + 2 * depth distance), the other
 *   players' targets and enemies off screen last; two on one enemy, player 1
 *   takes its left side and player 2 its right (player 3: the side player 1
 *   leaves, or with player 2 alone the left), or the other side when that
 *   one is outside the players' screen limits (32 px in);
 * - approach to bot_reach px beside it, bot_offline px off its line in depth
 *   until close (FF2's enemies start an attack on a player within 12 in
 *   depth), then onto its line, face it and press attack every bot_press
 *   frames (walking into an enemy grabs it in FF2; held, attack knees);
 *   a punch that would hit no enemy is held back when the partner is on the
 *   line (FF2's players hit each other);
 * - the special (attack and jump together) when an attacking enemy
 *   (+65 < 3, not in a reaction) is within bot_special px on its line;
 * - below bot_food health with no enemy near, walk onto a food, points or
 *   life item on screen and press attack (weapons are left, except below);
 * - bot_weapons (bit k: player k): holding no weapon and with no enemy within
 *   64 (x + 2 * depth), walk onto the nearest weapon lying on screen and press
 *   attack (the pickup); holding one, attack from 30 px, at once when an
 *   enemy on its line is within 40 px in front (walking into an enemy would grab it; FF2 swings the
 *   weapon, or throws the knife);
 * - hurt, down or getting up: press attack (it ends the getting-up frames);
 * - nothing to fight: walk right, and down near the screen's right side
 *   (area 1's slope); walking but not moving for 40 frames: punch, then step
 *   up or down (alternately);
 * - the only player in play, beside a target whose health has not dropped for
 *   120 frames of attacking it, its special or stepping onto its line (the
 *   stick's hold can repeat the special there) while the camera can still
 *   scroll (a boss waiting for the camera before its entrance, as area 10's
 *   $0D at progress $800):
 *   walk on as with nothing to fight, off its line in depth (walking into an
 *   enemy grabs it) and without the special (a waiting boss counts as an
 *   attacking enemy), until the target's state changes (120 frames at most),
 *   then count again.
 * The stick, in every build and every player (the no-jitter rule): it moves as a
 * person moves it (human_dirs, applied in bot_input to every decision above): on
 * each axis a new direction (or a press after none) is taken only after BOT_REACT
 * frames of wanting it, and once taken it is held at least BOT_STICK_HOLD frames
 * before a reversal or a release, so there are no one-frame taps and no rapid
 * left-right or up-down alternation (the shortest reversal is BOT_STICK_HOLD +
 * BOT_REACT - 1 frames; tools/bot/jitter_check.py checks a run's pads for it);
 * attack and jump are pressed every BOT_PRESS_HUMAN frames at the most. Walking at
 * an item or weapon without moving (it lies deeper than the floor lets the player
 * go, as area 18's after the climb at y 212 with the floor's edge at 207): after
 * BOT_ITEM_TRY frames the attack button (the pickup box reaches 5 px in depth),
 * after BOT_ITEM_SKIP the item is passed over while it lies there.
 * -DBOT_HUMAN is accepted and changes nothing (the rule above is the default).
 * -DBOT_TAKEOVER (a test build): the shell runs on the hardware's inputs (the
 * attract, coins, starts and the select as a player gives them), the bot plays
 * player 1 in the game and pays its continues.
 */
#include "bot.h"
#include "../ai/engine.h"

BotView bot_view;
#ifndef BOT_THROW
#define BOT_THROW 0
#endif
unsigned char bot_throw = BOT_THROW;
#ifndef BOT_WEAPONS
#define BOT_WEAPONS 0
#endif
unsigned char bot_weapons = BOT_WEAPONS;
/* tuning, settable by the host program */
short bot_reach = 18;          /* x distance to stand at for punching */
#ifndef BOT_PRESS_HUMAN
#define BOT_PRESS_HUMAN 8
#endif
short bot_press = BOT_PRESS_HUMAN;   /* frames between attack presses */
short bot_hit = 36;            /* at the screen edge: punch an enemy this near */
short bot_offline = 20;        /* approach this far off the enemy's line in depth until close (0: on it) */
short bot_jump = 0;            /* jump kick in from this x distance on the enemy's line (0: never) */
short bot_special = 48;        /* special move when an attacking enemy is this near (0: never) */
short bot_food = 130;          /* pick up food, points and lives below this health (0: never; weapons never) */

enum { BOT_IDLE, BOT_WALK, BOT_APPROACH, BOT_ATTACK, BOT_BUSY, BOT_TURN, BOT_UNSTICK, BOT_PARTNER, BOT_SPECIAL, BOT_HOLD, BOT_EDGE, BOT_ITEM };

#define B_RIGHT 0x01
#define B_LEFT 0x02
#define B_DOWN 0x04
#define B_UP 0x08
#define B_ATTACK 0x10
#define B_JUMP 0x20

#define ST_IDLE 0x06
#define ST_WALK 0x12
#define ST_STOP 0x14
#define ST_ATTACK 0x1A
#define ST_HOLD 0x1C
#define ST_LAND 0x18
#define ST_JUMP 0x16

static short sabs(short v) { return v < 0 ? (short)-v : v; }

/* an item lying still that is not a weapon ($82:FB6A[item]: kind bit 7 with amount 3 or 4 is a
 * life or invincibility, else a weapon) */
static int wanted_item(const World *w, const Enemy *e)
{
    uint8_t k, amount, kind;
    if (!(e->flags & 0x80) || (e->flags & 0x40) || e->type != 0x15 || e->state < 4) return 0;
    if ((short)(e->x - w->cam_x) < 24 || (short)(e->x - w->cam_x) > 232) return 0;
    k = (uint8_t)(e->f04 << 2); amount = data8(0x82FB6Au + k); kind = data8(0x82FB6Bu + k);
    return !(kind & 0x80) || amount == 3 || amount == 4;
}

/* an item lying still on screen that is a weapon (kind bit 7, amount 0-2) */
static int weapon_item(const World *w, const Enemy *e)
{
    uint8_t k, amount, kind;
    if (!(e->flags & 0x80) || (e->flags & 0x40) || e->type != 0x15 || e->state < 4) return 0;
    if ((short)(e->x - w->cam_x) < 24 || (short)(e->x - w->cam_x) > 232) return 0;
    k = (uint8_t)(e->f04 << 2); amount = data8(0x82FB6Au + k); kind = data8(0x82FB6Bu + k);
    return (kind & 0x80) && amount != 3 && amount != 4;
}

static int fighter(const Enemy *e)
{
    return (e->flags & 0x80) && !(e->flags & 0x40) && e->type >= 3 && e->type <= 0x0F && e->health;
}

static unsigned char last[3];
/* the frame's fighting enemies and wanted items (slot order), found once for both players */
static short n_fight, n_items;
static unsigned char fight_k[14], item_k[14], wpn_k[14];
static short n_wpn;
static uint16_t fight_x[14], fight_y[14];  /* the fighting enemies' x and depth */
static short fight_off[14];               /* 256 for one off screen (taken last), else 0 */
static unsigned char press_now;           /* the frame is a multiple of bot_press */
static unsigned short stuck[3], was_x[3], was_y[3], unstick[3], unstick_n[3];
static short np;                          /* players: world_players() */
/* the lone player's wait rule: frames beside target nh_k - 1 at health nh_hp (wait_frame); frames left
 * walking on, and the target's state when that began */
static unsigned short noharm[3], pass[3];
static unsigned char nh_k[3], pass_st[3];
static uint16_t nh_hp[3];
/* an item or weapon a player walked at without moving (lying deeper than the floor lets it go): its
 * slot + 1, passed over while that slot holds an item on screen */
static unsigned char skip_k[3];
#ifndef BOT_ITEM_TRY
#define BOT_ITEM_TRY 12                   /* blocked this many frames short of it: the attack button (the pickup box may reach it) */
#endif
#ifndef BOT_ITEM_SKIP
#define BOT_ITEM_SKIP 36                  /* and this many: passed over (below 41, where stuck[] restarts) */
#endif
/* walking at item slot k: 1 to pass it over (blocked too long; it is remembered), else 0 with the
 * attack button added once blocked a while */
static int item_blocked(int i, unsigned char k, unsigned char *b)
{
    if (stuck[i] >= BOT_ITEM_SKIP) { skip_k[i] = (unsigned char)(k + 1); stuck[i] = 0; return 1; }
    if (stuck[i] >= BOT_ITEM_TRY && !(last[i] & B_ATTACK) && press_now) *b |= B_ATTACK;
    return 0;
}

/* a partner in front within punching distance, on about the same line
 * (FF2's players hit each other), the first in player order; 0: none */
static const PlayerObj *partner_in_line(const World *w, int i)
{
    const PlayerObj *p = w->players[i];
    short k;
    for (k = 0; k < np; k++) {
        const PlayerObj *q = w->players[k];
        short dx, dy;
        if (k == i || !(q->flags & 0x80)) continue;
        dx = (short)(q->x - p->x); dy = (short)(q->y - p->y);
        if (sabs(dy) >= 12 || sabs(dx) > 48) continue;
        if (p->facing ? dx <= 16 : dx >= -16) return q;
    }
    return 0;
}

/* exactly one player in play */
static int lone_player(const World *w)
{
    short k, n = 0;
    for (k = 0; k < np; k++) if (w->players[k]->flags & 0x80) n++;
    return n == 1;
}

/* the lone player's wait rule, one frame beside target k (attacking it, or its special or
 * stepping onto its line, which the stick's hold can repeat without end: area 10's waiting
 * $0D within the special's reach): 120 such frames without its health dropping while the
 * camera can still scroll start the walk on */
static void wait_frame(const World *w, int i, short k)
{
    const Enemy *e = w->enemies[k];
    if (nh_k[i] != k + 1 || nh_hp[i] != e->health) { nh_k[i] = (unsigned char)(k + 1); nh_hp[i] = e->health; noharm[i] = 0; }
    else if (++noharm[i] >= 120 && w->lv.progress < w->lv.section_end) { noharm[i] = 0; pass[i] = 120; pass_st[i] = e->state; }
}

static __attribute__((noinline)) unsigned char player_bits(const World *w, int i, unsigned long f)
{
    const PlayerObj *p = w->players[i], *q;
    short bx = 0x7FFF, by = 0, k, best_k = -1, j;
    long best = 0x7FFFFFFFL;
    unsigned char b = 0;
    int fighting = 0;
    short m;
    unsigned char t1 = 0, t2 = 0;                  /* the other players' targets (0: none) */
    short others = 0;
    for (j = 0; j < np; j++)
        if (j != i) { if (others++) t2 = bot_view.target[j]; else t1 = bot_view.target[j]; }
    for (m = 0; m < n_fight; m++) {
        short dx, dy;
        long d;
        k = fight_k[m];
        dx = (short)(fight_x[m] - p->x); dy = (short)(fight_y[m] - p->y);
        d = (long)sabs(dx) + 2L * sabs(dy) + fight_off[m];   /* off screen: last */
        if (t1 == k + 1) d += 48;                  /* rather one each */
        if (t2 == k + 1) d += 48;
        if (d < best) { best = d; bx = dx; by = dy; best_k = k; }
    }
    fighting = best_k >= 0;
    bot_view.tdx[i] = bx; bot_view.tdy[i] = by; bot_view.target[i] = (unsigned char)(best_k + 1);
    /* walking without moving: blocked (a solid object, a wall, the screen edge) */
    if (p->state == ST_WALK && (last[i] & (B_LEFT | B_RIGHT | B_UP | B_DOWN)) && p->x == was_x[i] && p->y == was_y[i]) {
        if (++stuck[i] > 40) { stuck[i] = 0; unstick[i] = 48; unstick_n[i]++; }
    } else if (p->x != was_x[i] || p->y != was_y[i]) stuck[i] = 0;
    was_x[i] = p->x; was_y[i] = p->y;
    if (skip_k[i]) {                               /* the passed-over item gone: forgotten */
        for (m = 0; m < n_items; m++) if (item_k[m] + 1 == skip_k[i]) break;
        if (m == n_items) {
            for (m = 0; m < n_wpn; m++) if (wpn_k[m] + 1 == skip_k[i]) break;
            if (m == n_wpn) skip_k[i] = 0;
        }
    }
    if (f < 30 || !(p->flags & 0x80)) { bot_view.mode[i] = BOT_IDLE; return 0; }
    if (p->state == ST_HOLD) {                     /* holding: knee (bot_throw: the stick forward, a throw) */
        bot_view.mode[i] = BOT_HOLD;
        if (!(last[i] & B_ATTACK) && press_now) {
            b |= B_ATTACK;
            if (bot_throw & (1 << i)) b |= p->facing ? B_LEFT : B_RIGHT;
        }
        return b;
    }
    if (p->state == ST_JUMP) {                     /* in the air: kick once near, keep the direction */
        bot_view.mode[i] = BOT_ATTACK;
        b |= last[i] & (B_LEFT | B_RIGHT);
        if (bx != 0x7FFF && sabs(bx) < 44 && !(last[i] & B_ATTACK)) b |= B_ATTACK;
        return b;
    }
    if (p->state != ST_IDLE && p->state != ST_WALK && p->state != ST_STOP && p->state != ST_ATTACK && p->state != ST_LAND) {
        bot_view.mode[i] = BOT_BUSY;               /* hurt, down, getting up: a button speeds getting up */
        if (!(last[i] & B_ATTACK) && f % 4 == 0) b |= B_ATTACK;
        return b;
    }
    if (pass[i]) {                                 /* walking on past a waiting target */
        if (best_k < 0 || w->enemies[best_k]->state != pass_st[i]) pass[i] = 0;
        else pass[i]--;
    }
    if (bot_special && !pass[i] && p->health > 20 && !(last[i] & (B_ATTACK | B_JUMP))
        && (p->state == ST_IDLE || p->state == ST_WALK || p->state == ST_STOP)) {
        for (m = 0; m < n_fight; m++) {            /* an enemy about to hit: the special (FF2's costs health) */
            const Enemy *e = w->enemies[fight_k[m]];
            if (e->state == 0 || e->mode >= 3) continue;
            if (sabs((short)(e->x - p->x)) <= bot_special && sabs((short)(e->y - p->y)) < 12) {
                bot_view.mode[i] = BOT_SPECIAL;
                if (fighting && lone_player(w)) wait_frame(w, i, best_k);
                return B_ATTACK | B_JUMP;
            }
        }
    }
    if ((bot_weapons & (1 << i)) && (p->weapon & 0x80) && n_wpn && (best_k < 0 || best > 64)) {
        short wk = -1, wb = 0x7FFF, dx, dy;        /* no weapon held: the nearest weapon lying on screen */
        for (m = 0; m < n_wpn; m++) {
            const Enemy *e = w->enemies[wpn_k[m]];
            short d = (short)(sabs((short)(e->x - p->x)) + 2 * sabs((short)(e->y - p->y)));
            if (skip_k[i] == wpn_k[m] + 1) continue;
            if (d < wb) { wb = d; wk = wpn_k[m]; }
        }
        if (wk >= 0) {
            dx = (short)(w->enemies[wk]->x - p->x); dy = (short)(w->enemies[wk]->y - p->y);
            bot_view.mode[i] = BOT_ITEM;
            if (sabs(dx) > 4) b |= dx > 0 ? B_RIGHT : B_LEFT;
            if (sabs(dy) > 2) b |= dy > 0 ? B_DOWN : B_UP;
            if (!b && !(last[i] & B_ATTACK) && press_now) b |= B_ATTACK;   /* on it: the attack button picks it up */
            if (!b || !item_blocked(i, (unsigned char)wk, &b))
                return b;
            b = 0;
        }
    }
    if (bot_food && p->health < bot_food && (best_k < 0 || best > 96)) {
        for (m = 0; m < n_items; m++) {            /* nothing near to fight: an item to pick up */
            const Enemy *e = w->enemies[item_k[m]];
            short dx, dy;
            if (skip_k[i] == item_k[m] + 1) continue;
            dx = (short)(e->x - p->x); dy = (short)(e->y - p->y);
            bot_view.mode[i] = BOT_ITEM;
            if (sabs(dx) > 4) b |= dx > 0 ? B_RIGHT : B_LEFT;
            if (sabs(dy) > 2) b |= dy > 0 ? B_DOWN : B_UP;
            if (!b && !(last[i] & B_ATTACK) && press_now) b |= B_ATTACK;   /* on it: the attack button picks it up */
            if (b && item_blocked(i, item_k[m], &b)) { b = 0; continue; }
            return b;
        }
    }
    if (unstick[i]) {                              /* blocked: punch what is there, then step up or down */
        unstick[i]--;
        bot_view.mode[i] = BOT_UNSTICK;
        if (unstick[i] >= 24) { if (!(last[i] & B_ATTACK) && press_now && !partner_in_line(w, i)) b |= B_ATTACK; }
        else b |= (unstick_n[i] & 1) ? B_UP : B_DOWN;
        return b;
    }
    if (bx == 0x7FFF || pass[i]) {                /* nothing to fight: on to the right (and down: area 1's slope) */
        bot_view.mode[i] = BOT_WALK;
        if (w->section == 4 || w->section == 8) {  /* the scroll goes up (area 18): up, a step right now and then */
            b |= B_UP;
            if (((f >> 5) & 3) == 1) b |= B_RIGHT;
            return b;
        }
        if (pass[i] && sabs(by) < 16)              /* off the waiting target's line first (walking into it grabs it) */
            return by > 0 ? B_UP : B_DOWN;
        b |= B_RIGHT;
        if ((short)(p->x - w->cam_x) > 160) b |= B_DOWN;
        return b;
    } else {
        short side = bx > 0 ? -1 : 1;             /* stand on the player's side of the target */
        short reach = bot_reach, reach_w = (bot_weapons & (1 << i)) && p->weapon < 0x80 ? 30 : 0;   /* a weapon: off a grab's reach */
        short wx, ax, ay, tx, ex = (short)(p->x + bx), lo = (short)(w->cam_x + 34), hi = (short)(w->cam_x + 221);
        int face_left, want_left, edge = 0, hittable;
        unsigned char share = 0;                   /* the other active players on this target */
        for (j = 0; j < np; j++)
            if (j != i && fighting && best_k + 1 == bot_view.target[j] && (w->players[j]->flags & 0x80)) share |= (unsigned char)(1 << j);
        if (share) side = i < 2 ? (i ? 1 : -1) : (share & 1) ? 1 : -1;   /* player 1 left of it, player 2 right; player 3 the other side from player 1 */
        if (reach_w) reach = reach_w;
        tx = (short)(ex + side * reach);
        if (tx < lo || tx > hi) {                  /* players stay 32 px inside the screen: the other side, or the edge */
            side = (short)-side;
            tx = (short)(ex + side * reach);
            if (tx < lo || tx > hi) { tx = tx < lo ? lo : hi; edge = 1; }
        }
        wx = (short)(tx - p->x);                   /* where to go, from the player */
        ax = sabs(wx); ay = sabs(by);
        face_left = p->facing != 0; want_left = bx < 0;
        hittable = fighting && !(w->enemies[best_k]->flags & 0x10) && !w->enemies[best_k]->f0a;
        if (edge && ax <= 3 && sabs(bx) > bot_hit + 6) {   /* at the screen edge, out of reach */
            bot_view.mode[i] = BOT_EDGE;
            if (sabs(bx) <= bot_hit + 14 && ay <= 3) {      /* near enough to try */
                if (face_left != want_left) b |= want_left ? B_LEFT : B_RIGHT;
                else if (!(last[i] & B_ATTACK) && press_now) b |= B_ATTACK;
            } else if (bot_offline && ay < bot_offline) b |= by > 0 ? B_UP : B_DOWN;   /* off its line meanwhile */
            else if (face_left != want_left) b |= want_left ? B_LEFT : B_RIGHT;
            return b;
        }
        if (fighting && bot_jump && ay <= 3 && sabs(bx) <= bot_jump && sabs(bx) > 40 && face_left == (bx < 0) && !partner_in_line(w, i)
            && (p->state == ST_IDLE || p->state == ST_WALK || p->state == ST_STOP) && !(last[i] & B_JUMP)) {
            bot_view.mode[i] = BOT_ATTACK;         /* jump kick in */
            return (unsigned char)(B_JUMP | (bx < 0 ? B_LEFT : B_RIGHT));
        }
        if (reach_w && hittable && ay <= 4 && sabs(bx) <= 40 && face_left == want_left) {   /* in a swing's reach: swing */
            bot_view.mode[i] = BOT_ATTACK;
            if (!(last[i] & B_ATTACK) && press_now) b |= B_ATTACK;
            return b;
        }
        if (ax > 3 || ay > 2) {
            short ty = by;                         /* the enemy's line, or off it until close (enemies start an attack within 12 in depth) */
            if (bot_offline && fighting && ax > 6) ty = (short)(by + (by > 0 || (by == 0 && (p->y & 16)) ? -bot_offline : bot_offline));
            bot_view.mode[i] = BOT_APPROACH;
            if (fighting && ax <= 3 && lone_player(w)) wait_frame(w, i, best_k);   /* beside it, onto its line */
            if (ax > 3) b |= wx > 0 ? B_RIGHT : B_LEFT;
            if (sabs(ty) > 2) b |= ty > 0 ? B_DOWN : B_UP;
        } else if (face_left != want_left) {
            bot_view.mode[i] = BOT_TURN;
            b |= want_left ? B_LEFT : B_RIGHT;
        } else if (!hittable && (q = partner_in_line(w, i)) != 0) {   /* a punch that hits no enemy can hit the partner */
            bot_view.mode[i] = BOT_PARTNER;
            b |= q->y > p->y ? B_UP : B_DOWN;
        } else {
            bot_view.mode[i] = BOT_ATTACK;
            if (!(last[i] & B_ATTACK) && press_now) b |= B_ATTACK;
            if (fighting && lone_player(w)) wait_frame(w, i, best_k);   /* the lone player's wait rule */
            else noharm[i] = 0;
        }
    }
    return b;
}

#ifndef BOT_STICK_HOLD
#define BOT_STICK_HOLD 12
#endif
#ifndef BOT_REACT
#define BOT_REACT 4
#endif
/* one axis of player i's stick (bits lo, hi: right/left or down/up) as a person moves it */
static unsigned char ax_out[3][2], ax_want[3][2];
static unsigned short ax_held[3][2], ax_wait[3][2];
static unsigned char human_axis(int i, int a, unsigned char b, unsigned char m)
{
    unsigned char d = (unsigned char)(b & m);
    if (d == m) d = ax_out[i][a];                  /* both: keep what is held */
    if (d == ax_out[i][a]) { ax_wait[i][a] = 0; if (ax_held[i][a] < 0xFFFF) ax_held[i][a]++; return d; }
    if (d != ax_want[i][a]) { ax_want[i][a] = d; ax_wait[i][a] = 0; }
    if (ax_held[i][a] < 0xFFFF) ax_held[i][a]++;
    if (ax_out[i][a] && ax_held[i][a] < BOT_STICK_HOLD) return ax_out[i][a];   /* held too short to change */
    if (d && ++ax_wait[i][a] < BOT_REACT) return ax_out[i][a];          /* a new direction: the reaction time */
    ax_out[i][a] = d; ax_held[i][a] = 0; ax_wait[i][a] = 0;
    return d;
}
static unsigned char human_dirs(int i, unsigned char b)
{
    unsigned char h = human_axis(i, 0, b, B_RIGHT | B_LEFT), v = human_axis(i, 1, b, B_DOWN | B_UP);
    return (unsigned char)((b & ~(B_RIGHT | B_LEFT | B_DOWN | B_UP)) | h | v);
}

unsigned long bot_input(const World *w, unsigned long frame)
{
    unsigned long in = 0;
    short k;
    np = (short)world_players(w);
    n_fight = 0;
    n_items = 0;
    n_wpn = 0;
    for (k = 0; k < 14; k++) {
        const Enemy *e = w->enemies[k];
        if (fighter(e)) {
            fight_x[n_fight] = e->x; fight_y[n_fight] = e->y;
            fight_off[n_fight] = (short)(e->x - w->cam_x) < 16 || (short)(e->x - w->cam_x) > 240 ? 256 : 0;
            fight_k[n_fight++] = (unsigned char)k;
        }
        else if (wanted_item(w, e)) item_k[n_items++] = (unsigned char)k;
        else if (weapon_item(w, e)) wpn_k[n_wpn++] = (unsigned char)k;
    }
    {                                             /* frame % bot_press, counted on from the last frame */
        static unsigned long pf;
        static short pr, pp;                       /* the remainder and bot_press of frame pf (pp 0: none) */
        if (bot_press > 0) {
            if (pp == bot_press && frame == pf + 1) pr = (short)(pr + 1 == bot_press ? 0 : pr + 1);
            else pr = (short)(frame % (unsigned long)bot_press);
            pf = frame; pp = bot_press;
            press_now = pr == 0;
        } else {
            pp = 0;
            press_now = frame % bot_press == 0;
        }
    }
    for (k = 0; k < np; k++) {                    /* each in turn: a later player sees the earlier ones' targets */
        unsigned char b = human_dirs(k, player_bits(w, k, frame));   /* the no-jitter rule: every decision through the stick's hold */
        in |= (unsigned long)b << (8 * k);
    }
    for (k = 0; k < np; k++) last[k] = (unsigned char)(in >> (8 * k));
    return in;
}

/* the coin-op inputs (bot.h) */
#ifdef BOT_TAKEOVER
unsigned char bot_mask = 1;
unsigned char bot_shell_on = 0;
#else
unsigned char bot_mask = 7;
unsigned char bot_shell_on = 1;
#endif
unsigned char bot_cont_mask = 7;
#ifndef BOT_PICK
#define BOT_PICK { -1, -1, -1 }
#endif
signed char bot_pick[3] = BOT_PICK;

static uint8_t tapped(unsigned long frame, unsigned long at) { return frame >= at && frame < at + 4; }

void bot_shell_input(ShellInput *in, const Shell *sh, unsigned long frame, int players)
{
    int k;
#ifdef BOT_TAKEOVER
    if (!bot_shell_on) {                          /* the bot's players' continues are paid by the bot */
        for (k = 0; k < players; k++) {
            if (!(bot_mask & (1 << k)) || sh->p[k].state != SH_CONTINUE || (frame & 7) >= 2 || !(bot_cont_mask & (1 << k))) continue;
            if (sh->credits || sh->dip.free_play) in->start |= (uint8_t)(1 << k);
            else in->coin |= (uint8_t)(1 << k);
        }
        return;
    }
#endif
    if (!bot_shell_on) return;
    if (sh->mode == SHM_ENTRY) {                  /* the initials: a letter up per player number, then taken */
        for (k = 0; k < players; k++) {
            uint8_t edge = (frame & 7) < 2;
            if (!sh->entry[k].active || sh->entry[k].pos >= 3 || !edge) continue;
            in->pad[k] |= (uint8_t)((frame & 8) && (frame >> 4) % 4 < (unsigned long)k ? HW_PAD_UP : HW_PAD_BUTTON1);
        }
        return;
    }
    for (k = 0; k < players; k++) {
        const ShellPlayer *p = &sh->p[k];
        uint8_t edge = (frame & 7) < 2;           /* presses with releases between */
        if (!(bot_mask & (1 << k))) continue;
        if (p->state == SH_IDLE && sh->mode == SHM_GAME) {   /* joining a running game: a coin, then a start */
            if (!edge) continue;
            if (sh->credits || sh->dip.free_play) in->start |= (uint8_t)(1 << k);
            else in->coin |= (uint8_t)(1 << k);
        } else if (p->state == SH_IDLE) {         /* from the boot: a coin and a start each, a few frames apart */
            if (tapped(frame, 10 + 10 * (unsigned long)k)) in->coin |= (uint8_t)(1 << k);
            if (tapped(frame, 40 + 10 * (unsigned long)k)) in->start |= (uint8_t)(1 << k);
        } else if (p->state == SH_SELECT && !p->sel.done) {
            if (bot_pick[k] >= 0 ? p->sel.chr != bot_pick[k] : p->sel.chr == 2) { if (edge) in->pad[k] |= HW_PAD_LEFT; }
            else if (edge && (sh->mode != SHM_SELECT || frame >= 80)) in->pad[k] |= HW_PAD_BUTTON1;
        } else if (p->state == SH_CONTINUE && edge && (bot_cont_mask & (1 << k))) {   /* a paid continue */
            if (sh->credits || sh->dip.free_play) in->start |= (uint8_t)(1 << k);
            else in->coin |= (uint8_t)(1 << k);
        }
    }
}
