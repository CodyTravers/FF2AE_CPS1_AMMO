/* 68000 side of the milestone 5 sound driver: commands go into a ring queue and the vblank
 * sends them to the sound latch ($800180, low byte; the Z80 reads it at $F008), one value a
 * frame: a command, then $FF in the next frame, then the next command. The Z80 driver polls
 * the latch while it waits for its timer and takes a value when it differs from the last
 * one, so the $FF frame lets equal commands in a row through; at most 30 commands a second.
 * The CPS-1 has no path back from the Z80 to the 68000 (MAME cps1.cpp: no 68000 read in
 * $800180-$80018F, no Z80 write besides the YM2151, OKI and its two latches), so the pacing
 * is the handshake.
 *
 * Latch values (driver.c): $01-$3F song table entry + 1 (FF2's song block + 1), $80 + n
 * FF2's effect n, $F0-$FE FF2's commands ($F2 music off, $F6 fade), $FF none.
 *
 * Without M5_SOUND (the build whose Z80 ROM is still the stand-in, which plays the latch
 * value as an OKI phrase) nothing is queued or sent.
 *
 * The shell's sounds (snd_shell, once a frame after shell_frame): a coin, the select
 * cursors and the initials entry; the attract's Demo Sounds switch (C6 Off: no sound in
 * the attract until a credit); the area music of an engine game run in the attract (the
 * demo play) becomes $F2, as FF2's area load sends for its demos ($80:DBE9). */
#include "sound.h"
#include "../arcade/shell.h"

#ifndef SND_LATCH
#define SND_LATCH (*(volatile unsigned short *)0x800180)
#endif
#define SND_QUEUE 16                  /* a power of 2 */
#define SND_NONE 0xFF
#define SND_STOP_ALL 0xF0             /* FF2's $F0: music and effects off */
#define SND_MUSIC_OFF 0xF2            /* FF2's $F2: music off */
#define SND_FX_COIN 0x40              /* a coin: FF2's item pick-up chime ($82:D717) */
#define SND_FX_MOVE 0x0D              /* a select cursor or initials letter moved: FF2's menu cursor ($80:A8E9, $80:DD61) */
#define SND_FX_PICK 0x0E              /* a pick or a letter entered: FF2's menu confirm ($80:A8F4, $80:DD6F) */

#ifdef M5_SOUND
static volatile unsigned char snd_q[SND_QUEUE];
static volatile unsigned char snd_head;  /* written by the game only */
static volatile unsigned char snd_tail;  /* written by the vblank only */
static unsigned char snd_held;           /* the latch holds a command (not $FF) */
#endif

static void snd_put(unsigned char v)
{
#ifdef M5_SOUND
    unsigned char h = snd_head, n = (unsigned char)((h + 1) & (SND_QUEUE - 1));
    if (n == snd_tail)
        return;                           /* full: 16 commands waiting (32 frames) */
    snd_q[h] = v;
    snd_head = n;
#else
    (void)v;
#endif
}

static unsigned char snd_mode;          /* SND_QUIET, SND_ATTRACT (snd_shell) */
#define SND_QUIET 1                      /* the attract with Demo Sounds off and no credit */
#define SND_ATTRACT 2                    /* the shell is in its attract */

void snd_send(unsigned char id)
{
    if (id >= 0xF0 && id != SND_NONE)
        snd_put(id);
    else if (id && id < 0x70 && !(snd_mode & SND_QUIET))
        snd_put((unsigned char)(0x80 | id));
}

void snd_raw(unsigned char v)
{
    snd_put(v);
}

void snd_music(unsigned char block)
{
    if (block < 0x3F && !(snd_mode & SND_QUIET))
        snd_put((unsigned char)(block + 1));
}

void snd_area_music(unsigned char block)
{
    if (snd_mode & SND_ATTRACT)
        snd_put(SND_MUSIC_OFF);
    else
        snd_music(block);
}

/* the previous frame's shell state the sounds are found from */
static unsigned char snd_coins;                          /* coin 1-3, service (bit 3) */
static unsigned char snd_sel[SHELL_PLAYERS];             /* select cursor: pos + 1, | $80 picked; 0 not selecting */
static unsigned char snd_ent[SHELL_PLAYERS];             /* initials: pos << 5 | letter + 1; 0 not entering */

void snd_shell(const Shell *sh, unsigned char coins)
{
    unsigned char k, play = 0, mode;
    mode = (unsigned char)(sh->mode == SHM_ATTRACT ? (sh->credits || sh->dip.demo_sounds ? SND_ATTRACT : SND_ATTRACT | SND_QUIET) : 0);
    if ((mode & SND_QUIET) && !(snd_mode & SND_QUIET))
        snd_put(SND_STOP_ALL);
    snd_mode = mode;
    if (coins & ~snd_coins)
        play |= 1;
    snd_coins = coins;
    for (k = 0; k < SHELL_PLAYERS; k++) {
        const ShellPlayer *p = &sh->p[k];
        const ShellEntry *e = &sh->entry[k];
        unsigned char s = 0, n = 0;
        if (p->state == SH_SELECT)
            s = (unsigned char)((p->sel.pos + 1) | (p->sel.done ? 0x80 : 0));
        if (s && snd_sel[k] && s != snd_sel[k])
            play |= (s & 0x80) && !(snd_sel[k] & 0x80) ? 4 : 2;
        snd_sel[k] = s;
        if (sh->mode == SHM_ENTRY && e->active && e->row >= 0 && e->row < SHELL_TABLE)
            n = (unsigned char)((e->pos << 5) | ((e->pos < 3 ? sh->table.row[e->row].name[e->pos] : 0) + 1));
        if (n && snd_ent[k] && n != snd_ent[k])
            play |= n >> 5 > snd_ent[k] >> 5 ? 4 : 2;
        snd_ent[k] = n;
    }
    if (play & 1)
        snd_put((unsigned char)(0x80 | SND_FX_COIN));      /* also while quiet */
    if (mode & SND_QUIET)
        return;
    if (play & 2)
        snd_put((unsigned char)(0x80 | SND_FX_MOVE));
    if (play & 4)
        snd_put((unsigned char)(0x80 | SND_FX_PICK));
}

void snd_vblank(void)
{
#ifdef M5_SOUND
    unsigned char t;
    if (snd_held) {
        SND_LATCH = SND_NONE;
        snd_held = 0;
        return;
    }
    t = snd_tail;
    if (t != snd_head) {
        SND_LATCH = snd_q[t];
        snd_tail = (unsigned char)((t + 1) & (SND_QUEUE - 1));
        snd_held = 1;
    }
#endif
}
