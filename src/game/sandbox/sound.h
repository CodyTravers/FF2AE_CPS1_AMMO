/* 68000 side of the milestone 5 sound driver (tools/m5/z80/driver.c): a queue of sound
   commands sent to the sound latch one a frame from the vblank. */
#ifndef SOUND_H
#define SOUND_H

void snd_send(unsigned char id);      /* FF2's sound number: effect 1-$6F, command $F0-$FE */
void snd_music(unsigned char block);  /* FF2's song block 0-$3E */
void snd_area_music(unsigned char block); /* the engine's music start: $F2 instead in the attract (the demo play) */
void snd_raw(unsigned char v);        /* a latch value as it is (the test menu's sound test) */
void snd_vblank(void);                /* from the vblank handler, once a frame */
/* snd_shell(const Shell *, coins): sound.c, after shell_frame (coin 1-3 bits, service bit 3) */

#endif
