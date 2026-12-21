/* Host test of game/sandbox/sound.c: replays FF2's logged sound calls (out/m5/sfxlog/sfx.tsv:
 * frame, routine, value) through snd_send / snd_music and one snd_vblank a frame, with the
 * latch as a variable; writes each frame's latch value as "frame<TAB>value" (every frame,
 * from the first call to the last send) and checks that every call comes out once, in
 * order, with $FF in the frame after each command.
 * usage: sound_host <sfx.tsv> <out.tsv> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned short latch_word = 0xFF;
#define SND_LATCH latch_word
#define M5_SOUND 1
#include "../../../game/sandbox/sound.c"

int main(int argc, char **argv)
{
    static int fr[4096], val[4096], want[4096];
    int n = 0, nw = 0, got = 0, f, i = 0, maxlat = 0, sent_at[4096];
    char line[256], kind[64];
    FILE *in, *out;
    if (argc < 3 || !(in = fopen(argv[1], "r")) || !(out = fopen(argv[2], "w")))
        return 2;
    while (fgets(line, sizeof line, in) && n < 4096) {
        unsigned v;
        if (sscanf(line, "%d %63s %x", &f, kind, &v) != 3)
            continue;
        if (!strcmp(kind, "sound")) {
            fr[n] = f; val[n] = (int)v; n++;
        } else if (!strcmp(kind, "music")) {
            fr[n] = f; val[n] = 0x100 | (int)v; n++;      /* upload number $10-$24 */
        }
    }
    for (i = 0; i < n; i++) {
        int v = val[i];
        if (v & 0x100) want[nw++] = ((v & 0xFF) - 0x10) + 1;
        else if (v >= 0xF0 && v != 0xFF) want[nw++] = v;
        else if (v && v < 0x70) want[nw++] = 0x80 | v;
    }
    i = 0;
    {
        int last = 0xFF, prev_cmd = 0, k = 0, first = fr[0];
        for (f = first; i < n || got < nw; f++) {
            while (i < n && fr[i] == f) {
                if (val[i] & 0x100) snd_music((unsigned char)((val[i] & 0xFF) - 0x10));
                else snd_send((unsigned char)val[i]);
                sent_at[i] = f;
                i++;
            }
            snd_vblank();
            fprintf(out, "%d\t%02X\n", f, latch_word & 0xFF);
            if ((latch_word & 0xFF) != last) {
                last = latch_word & 0xFF;
                if (last != 0xFF) {
                    if (prev_cmd) { printf("frame %d: two commands without $FF between\n", f); return 1; }
                    if (got >= nw || want[got] != last) { printf("frame %d: got %02X, want %02X\n", f, last, got < nw ? want[got] : -1); return 1; }
                    while (k < n && !(val[k] & 0x100 ? 1 : ((val[k] >= 0xF0 && val[k] != 0xFF) || (val[k] && val[k] < 0x70)))) k++;
                    if (f - sent_at[k] > maxlat) maxlat = f - sent_at[k];
                    k++;
                    got++;
                    prev_cmd = 1;
                } else {
                    prev_cmd = 0;
                }
            } else if (last != 0xFF) {
                printf("frame %d: a command held two frames\n", f); return 1;
            }
            if (f > first + 100000) { printf("runaway\n"); return 1; }
        }
    }
    fclose(out);
    printf("%d calls, %d commands sent in order, latest %d frames after its call\n", n, got, maxlat);
    return got == nw ? 0 : 1;
}
