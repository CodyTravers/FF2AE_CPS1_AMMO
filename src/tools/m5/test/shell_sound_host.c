/* Host test of game/sandbox/sound.c's shell side (snd_shell, snd_area_music, the Demo Sounds
 * mute): a Shell set by hand frame by frame, the latch values checked after each vblank.
 * usage: shell_sound_host (exit 0: every case passes) */
#include <stdio.h>
#include <string.h>

static unsigned short latch_word = 0xFF;
#define SND_LATCH latch_word
#define M5_SOUND 1
#include "../../../game/sandbox/sound.c"

static int fails;
static unsigned char got[64];
static int ngot;

/* run vblanks until the queue is empty; the commands sent (not $FF) into got[] */
static void drain(void)
{
    int f;
    ngot = 0;
    for (f = 0; f < 80; f++) {
        unsigned char before = (unsigned char)latch_word;
        snd_vblank();
        if ((unsigned char)latch_word != 0xFF && ((unsigned char)latch_word != before || f == 0) && ngot < 64)
            got[ngot++] = (unsigned char)latch_word;
        if (snd_head == snd_tail && !snd_held)
            break;
    }
}

static void expect(const char *what, const unsigned char *want, int n)
{
    int i, ok = ngot == n;
    for (i = 0; ok && i < n; i++)
        ok = got[i] == want[i];
    printf("%-44s %s:", what, ok ? "ok" : "FAIL");
    for (i = 0; i < ngot; i++)
        printf(" %02X", got[i]);
    printf("\n");
    if (!ok)
        fails++;
}

int main(void)
{
    static Shell sh;
    memset(&sh, 0, sizeof sh);
    sh.mode = SHM_ATTRACT;
    sh.dip.demo_sounds = 1;
    snd_shell(&sh, 0);
    snd_music(0);
    snd_send(0x0C);
    drain();
    { const unsigned char w[] = { 0x01, 0x8C }; expect("attract, Demo Sounds on: song 0, effect 12", w, 2); }
    snd_area_music(1);
    drain();
    { const unsigned char w[] = { 0xF2 }; expect("demo play: area music -> $F2", w, 1); }
    sh.dip.demo_sounds = 0;
    snd_shell(&sh, 0);
    snd_music(9);
    snd_send(0x48);
    drain();
    { const unsigned char w[] = { 0xF0 }; expect("Demo Sounds off: $F0 once, then nothing", w, 1); }
    snd_shell(&sh, 1);
    drain();
    { const unsigned char w[] = { 0xC0 }; expect("coin (no credit yet): the coin sound", w, 1); }
    snd_shell(&sh, 1);
    drain();
    expect("coin held: nothing", 0, 0);
    sh.credits = 1;
    snd_shell(&sh, 0);
    snd_send(0x46);
    drain();
    { const unsigned char w[] = { 0xC6 }; expect("credit: sound back on", w, 1); }
    snd_shell(&sh, 8);
    drain();
    { const unsigned char w[] = { 0xC0 }; expect("service credit: the coin sound", w, 1); }
    sh.mode = SHM_SELECT;
    sh.p[0].state = SH_SELECT;
    sh.p[0].sel.pos = 1;
    snd_shell(&sh, 0);
    drain();
    expect("select cursor appears: nothing", 0, 0);
    sh.p[0].sel.pos = 2;
    snd_shell(&sh, 0);
    drain();
    { const unsigned char w[] = { 0x8D }; expect("cursor moves: $0D", w, 1); }
    sh.p[0].sel.done = 1;
    snd_shell(&sh, 0);
    drain();
    { const unsigned char w[] = { 0x8E }; expect("pick: $0E", w, 1); }
    sh.mode = SHM_GAME;
    sh.p[0].state = SH_PLAYING;
    snd_shell(&sh, 0);
    snd_area_music(1);
    drain();
    { const unsigned char w[] = { 0x02 }; expect("game: area music plays", w, 1); }
    sh.mode = SHM_ENTRY;
    sh.p[0].state = SH_IDLE;
    sh.entry[0].active = 1;
    sh.entry[0].row = 2;
    sh.entry[0].pos = 0;
    sh.table.row[2].name[0] = 0;
    snd_shell(&sh, 0);
    drain();
    expect("entry starts: nothing", 0, 0);
    sh.table.row[2].name[0] = 1;
    snd_shell(&sh, 0);
    drain();
    { const unsigned char w[] = { 0x8D }; expect("letter changes: $0D", w, 1); }
    sh.entry[0].pos = 1;
    snd_shell(&sh, 0);
    drain();
    { const unsigned char w[] = { 0x8E }; expect("letter entered: $0E", w, 1); }
    sh.entry[0].pos = 0;
    snd_shell(&sh, 0);
    drain();
    { const unsigned char w[] = { 0x8D }; expect("back a letter: $0D", w, 1); }
    printf("%s\n", fails ? "FAILED" : "all pass");
    return fails ? 1 : 0;
}
