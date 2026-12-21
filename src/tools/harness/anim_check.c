/*
 * Call-by-call check of game/engine/anim.c against FF2.
 *
 * usage: anim_check <ff2 rom> <calls_82e043.txt | calls_82e067.txt> [max to print]
 *
 * Records come from tools/capture/session.lua's generic call recorder
 * (CALL_GLOBALS=DC81:2). One field table drives loading and comparing; slot
 * bytes that change but are not in the table (or the excluded draw-list links)
 * are reported, so a missing field shows up.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/engine/anim.h"

static unsigned char *rom;
static long rom_size;

uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) {
        fprintf(stderr, "data read outside ROM: %06x\n", (unsigned)addr);
        exit(2);
    }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }

typedef struct { const char *name; int offset, size; size_t field; int fsize; } Field;
#define F(n, o, s) { #n, o, s, offsetof(Anim, n), (int)sizeof(((Anim *)0)->n) }
#include <stddef.h>
static const Field fields[] = {
    F(ptr, 0x2E, 2), F(bank, 0x30, 1), F(timer, 0x31, 1), F(flags, 0x32, 1), F(flags33, 0x33, 1),
    F(prio, 0x35, 1), F(frame, 0x36, 2), F(frame_bank, 0x38, 1), F(serial, 0x86, 2), F(f8c, 0x8C, 1),
};
#define NFIELDS (int)(sizeof fields / sizeof fields[0])
/* bytes FF2 changes that the C deliberately does not model: draw-list links */
static int excluded(int o) { return o >= 0x4F && o <= 0x51; }

static unsigned rd(const unsigned char *m, int o, int s) { return s == 1 ? m[o] : (unsigned)(m[o] | (m[o + 1] << 8)); }
static void load(Anim *a, const unsigned char *m)
{
    int i;
    memset(a, 0, sizeof *a);
    for (i = 0; i < NFIELDS; i++) {
        unsigned v = rd(m, fields[i].offset, fields[i].size);
        if (fields[i].fsize == 1) *((uint8_t *)a + fields[i].field) = (uint8_t)v;
        else *(uint16_t *)((char *)a + fields[i].field) = (uint16_t)v;
    }
}
static unsigned get(const Anim *a, int i)
{
    return fields[i].fsize == 1 ? *((const uint8_t *)a + fields[i].field) : *(const uint16_t *)((const char *)a + fields[i].field);
}
static int mapped(int o)
{
    int i;
    for (i = 0; i < NFIELDS; i++) if (o >= fields[i].offset && o < fields[i].offset + fields[i].size) return 1;
    return 0;
}
static int unhex(const char *s, unsigned char *out, int max)
{
    int n = 0; unsigned v;
    while (s[0] && s[1] && n < max && sscanf(s, "%2x", &v) == 1) { out[n++] = (unsigned char)v; s += 2; }
    return n;
}

int main(int argc, char **argv)
{
    static char line[4096];
    static unsigned char pre[0xC0], post[0xC0], g[8], gp[8];
    unsigned frame = 0, pc = 0, d = 0, a = 0, x, y;
    long calls = 0, match = 0, printed = 0, max_print = argc > 3 ? atol(argv[3]) : 10;
    long unmapped[0xC0] = {0};
    int slot_len = 0, i;
    FILE *f = fopen(argv[1], "rb");
    if (argc < 3 || !f) { fprintf(stderr, "usage: %s <rom> <calls> [max]\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size);
    if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1;
    fclose(f);
    f = fopen(argv[2], "r");
    if (!f) { perror(argv[2]); return 1; }
    while (fgets(line, sizeof line, f)) {
        char sh[512], gh[64];
        if (line[0] == 'C' && sscanf(line, "C %u %x %x %x %x %x %511s %63s", &frame, &pc, &d, &a, &x, &y, sh, gh) == 8) {
            slot_len = unhex(sh, pre, 0xC0); unhex(gh, g, 8);
        } else if (line[0] == 'P' && sscanf(line, "P %511s %63s", sh, gh) == 2) {
            Anim got, want;
            int bad = 0;
            unhex(sh, post, 0xC0); unhex(gh, gp, 8);
            calls++;
            load(&got, pre); load(&want, post);
            anim_serial = (uint16_t)(g[0] | (g[1] << 8));
            if (pc == 0x82E043) anim_start(&got, (uint16_t)a); else anim_advance(&got);
            for (i = 0; i < NFIELDS; i++) if (get(&got, i) != get(&want, i)) bad = 1;
            if (anim_serial != (uint16_t)(gp[0] | (gp[1] << 8))) bad = 1;
            for (i = 0; i < slot_len; i++)
                if (pre[i] != post[i] && !mapped(i) && !excluded(i)) unmapped[i]++;
            if (!bad) { match++; continue; }
            if (printed++ < max_print) {
                printf("frame %u object %04x %s A=%04x\n", frame, d, pc == 0x82E043 ? "start" : "advance", a);
                for (i = 0; i < NFIELDS; i++)
                    if (get(&got, i) != get(&want, i)) printf("    %-10s C %04x  FF2 %04x\n", fields[i].name, get(&got, i), get(&want, i));
            }
        }
    }
    printf("%ld calls, %ld match (%.2f%%)\n", calls, match, calls ? 100.0 * match / calls : 0.0);
    for (i = 0; i < 0xC0; i++) if (unmapped[i]) printf("  slot byte +%02X changed in %ld calls but is not in the field table\n", i, unmapped[i]);
    return calls == match ? 0 : 3;
}
