/*
 * A play bot for the sandbox (a check, not FF2): it reads the game objects
 * and returns joystick bits for every player (two, or three with the third
 * player in: World.player_count), as the CPS-1 input ports give them (active
 * high): player k's byte in bits 8k..8k+7, bit 0 right, 1 left, 2 down, 3
 * up, 4 button 1 (attack), 5 button 2 (jump), 6 button 3. Built into the
 * CPS-1 sandbox with -DBOT and run on the PC by tools/bot/bot_host.c.
 */
#ifndef BOT_H
#define BOT_H

#include "../ai/ff2_world.h"
#include "../player/player.h"

typedef struct {
    short tdx[3], tdy[3];          /* the chosen target from each player (0x7FFF: none) */
    unsigned char target[3];       /* its enemy index + 1 (0: none) */
    unsigned char mode[3];         /* what the bot is doing (bot.c BOT_*) */
} BotView;

extern BotView bot_view;
/* the players (bit k) who throw what they hold (attack with the stick forward) instead of
 * kneeing it; default none (-DBOT_THROW=n in a build) */
extern unsigned char bot_throw;
/* the players (bit k) who pick up weapons and fight with them; default none (-DBOT_WEAPONS=n) */
extern unsigned char bot_weapons;

/* one frame of input; `frame` counts game frames from the game's start */
unsigned long bot_input(const World *w, unsigned long frame);

/* the coin-op shell's inputs of a bot game (game/arcade/shell.h): in the
 * attract a coin and a start for each of `players` players (coin slot k
 * for player k), on the select screen each cursor taken (stepped off Carlos onto
 * Maki, or onto bot_pick), and for a player counting
 * down a coin and a start (a paid continue) and its pick. `frame` counts
 * frames from the boot. bot_mask: the players the bot plays (bit k), also
 * through the shell; bot_shell_on 0: the shell's inputs come from the
 * hardware only. */
#include "../arcade/shell.h"
#include "../arcade/hw_inputs.h"
extern unsigned char bot_mask, bot_shell_on;
/* the character the bot's cursor takes for player k (0 Maki, 1 Haggar, 2 Carlos; stepped left to
 * it), -1: the default (off Carlos onto Maki); -DBOT_PICK={a,b,c} sets it in a build */
extern signed char bot_pick[3];
/* the players (bit k) for whom the bot pays a continue (default all) */
extern unsigned char bot_cont_mask;
void bot_shell_input(ShellInput *in, const Shell *sh, unsigned long frame, int players);

#endif
