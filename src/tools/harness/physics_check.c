/*
 * Call-by-call check of game/engine/physics.c against FF2's physics step.
 *
 * usage: physics_check <ff2 rom> <capture dir> [max to print]
 *
 * <capture dir>/calls_80f058.txt comes from tools/capture/session.lua with
 * CALL_ENTRY=80f058 CALL_EXITS=80f1a5
 * CALL_GLOBALS=1000:B28,AB3D:2,AB41:2,201F:12,D72D:8 CALL_WRAM_EVERY=600;
 * the collision maps come from the latest wram_<frame>.bin at or before each
 * call. Compares the moving object's position and FF2's result globals.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/engine/physics.h"

static unsigned char *rom;
static long rom_size;
uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) { fprintf(stderr, "data read outside ROM: %06x\n", (unsigned)addr); exit(2); }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }

static long offscreen_events;
void phys_offscreen_block(uint16_t other) { (void)other; offscreen_events++; }

static unsigned char wram[131072];
static uint8_t blk(uint16_t i) { return wram[0xD62D + i]; }
static uint16_t cell(uint16_t o) { return (uint16_t)(wram[0xE000 + o] | (wram[0xE000 + o + 1] << 8)); }

static unsigned r16(const unsigned char *m, int o) { return (unsigned)(m[o] | (m[o + 1] << 8)); }
static void load_body(Body *b, const unsigned char *m, uint16_t base)
{
    memset(b, 0, sizeof *b);
    b->base = base; b->flags = m[0x00]; b->f0a = m[0x0A]; b->facing = m[0x0E];
    b->xfrac = (uint16_t)r16(m, 0x0F); b->x = (uint16_t)r16(m, 0x11); b->yfrac = (uint16_t)r16(m, 0x13);
    b->y = (uint16_t)r16(m, 0x15); b->height = (uint16_t)r16(m, 0x19);
    b->vxfrac = (uint16_t)r16(m, 0x1B); b->vx = (uint16_t)r16(m, 0x1D); b->vyfrac = (uint16_t)r16(m, 0x1F); b->vy = (uint16_t)r16(m, 0x21);
    b->anim_flags = m[0x33]; b->box = m[0x53]; b->mode = m[0x65]; b->box_table = (uint16_t)r16(m, 0x66); b->half_depth = m[0x6A];
}
static int unhex(const char *s, unsigned char *out, int max)
{
    int n = 0; unsigned v;
    while (s[0] && s[1] && n < max && sscanf(s, "%2x", &v) == 1) { out[n++] = (unsigned char)v; s += 2; }
    return n;
}

/* globals: objects 1000:B28 | AB3D:2 | AB41:2 | 201F:12 | D72D:8 */
#define G_OBJ 0
#define G_CAMX 0xB28
#define G_CAMY (G_CAMX + 2)
#define G_2000 (G_CAMY + 2)   /* $201F.. */
#define G_D72D (G_2000 + 0x12)
#define G_LEN (G_D72D + 8)
#define S(addr) (G_2000 + ((addr) - 0x201F))

static int wram_frames[512], n_wram;
static const char *dir;
static int cmpint(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static void load_wram_for(unsigned frame)
{
    static int loaded = -1;
    int i, pick = -1;
    for (i = 0; i < n_wram; i++) if (wram_frames[i] <= (int)frame) pick = wram_frames[i];
    if (pick < 0) pick = wram_frames[0];
    if (pick != loaded) {
        char path[1024];
        FILE *f;
        snprintf(path, sizeof path, "%s/wram_%06d.bin", dir, pick);
        f = fopen(path, "rb");
        if (!f || fread(wram, 1, sizeof wram, f) != sizeof wram) { perror(path); exit(1); }
        fclose(f);
        loaded = pick;
    }
}

int main(int argc, char **argv)
{
    static char line[16384];
    static unsigned char pre[0xC0], post[0xC0], g[G_LEN + 8], gp[G_LEN + 8];
    char path[1024];
    unsigned frame = 0, pc, d = 0, a = 0, x, y;
    long calls = 0, match = 0, printed = 0, unported = 0, max_print = argc > 3 ? atol(argv[3]) : 10;
    DIR *dd; struct dirent *de;
    FILE *f = fopen(argv[1], "rb");
    if (argc < 3 || !f) { fprintf(stderr, "usage: %s <rom> <capture dir> [max]\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size);
    if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1;
    fclose(f);
    dir = argv[2];
    dd = opendir(dir);
    while ((de = readdir(dd))) { int fr; if (sscanf(de->d_name, "wram_%d.bin", &fr) == 1 && n_wram < 512) wram_frames[n_wram++] = fr; }
    closedir(dd);
    qsort(wram_frames, n_wram, sizeof(int), cmpint);
    snprintf(path, sizeof path, "%s/calls_80f058.txt", dir);
    f = fopen(path, "r");
    if (!f) { perror(path); return 1; }
    while (fgets(line, sizeof line, f)) {
        static char sh[1024], gh[8192];
        if (line[0] == 'C' && sscanf(line, "C %u %x %x %x %x %x %1023s %8191s", &frame, &pc, &d, &a, &x, &y, sh, gh) == 8) {
            unhex(sh, pre, 0xC0); unhex(gh, g, G_LEN);
        } else if (line[0] == 'P' && sscanf(line, "P %1023s %8191s", sh, gh) == 2) {
            Body o, want, bodies[14];
            PhysWorld w;
            int i, bad = 0;
            unhex(sh, post, 0xC0); unhex(gh, gp, G_LEN);
            calls++;
            load_wram_for(frame);
            load_body(&o, pre, (uint16_t)d); load_body(&want, post, (uint16_t)d);
            for (i = 0; i < 14; i++) {
                int at = 0x1170 + i * 0xB7 - 0x1000;
                load_body(&bodies[i], g + G_OBJ + at, (uint16_t)(0x1170 + i * 0xB7));
            }
            memset(&w, 0, sizeof w);
            w.cam_x = (uint16_t)r16(g, G_CAMX); w.cam_y = (uint16_t)r16(g, G_CAMY);
            w.block = blk; w.cell = cell; w.bodies = bodies; w.body_count = 14;
            w.result = (uint16_t)r16(g, S(0x202B)); w.blocker = (uint16_t)r16(g, S(0x202D));
            w.push_x = (uint16_t)r16(g, S(0x2021)); w.push_y = (uint16_t)r16(g, S(0x2025));
            w.flags = (uint16_t)r16(g, G_D72D); w.old_x = (uint16_t)r16(g, G_D72D + 2); w.old_y = (uint16_t)r16(g, G_D72D + 4);
            w.iterations = g[G_D72D + 6]; w.pushed = g[G_D72D + 7];
            physics_step(&o, &w, (uint16_t)a);
            if (w.unported) { unported++; continue; }
#define CHK(name, got, exp) do { if ((unsigned)(got) != (unsigned)(exp)) { if (printed < max_print) printf("    %-10s C %04x  FF2 %04x\n", name, (unsigned)(got), (unsigned)(exp)); bad = 1; } } while (0)
            if (printed < max_print) { /* header printed lazily below */ }
            {
                long before = printed;
                CHK("xfrac", o.xfrac, want.xfrac); CHK("x", o.x, want.x); CHK("yfrac", o.yfrac, want.yfrac);
                CHK("y", o.y, want.y); CHK("height", o.height, want.height);
                CHK("$202B", w.result, r16(gp, S(0x202B))); CHK("$202D", w.blocker, r16(gp, S(0x202D)));
                CHK("$2021", w.push_x, r16(gp, S(0x2021))); CHK("$2025", w.push_y, r16(gp, S(0x2025)));
                CHK("$D72D", w.flags, r16(gp, G_D72D)); CHK("$D72F", w.old_x, r16(gp, G_D72D + 2));
                CHK("$D731", w.old_y, r16(gp, G_D72D + 4)); CHK("$D733", w.iterations, gp[G_D72D + 6]);
                CHK("$D734", w.pushed, gp[G_D72D + 7]);
                if (bad && printed == before && printed < max_print)
                    printf("  ^ frame %u object %04x mode %04x\n", frame, d, a);
                if (bad) printed++;
            }
            if (!bad) match++;
        }
    }
    printf("%ld calls: %ld compared, %ld match (%.2f%%), %ld met an unported collision shape, %ld off-screen block events\n",
           calls, calls - unported, match, calls - unported ? 100.0 * match / (calls - unported) : 0.0, unported, offscreen_events);
    return match == calls - unported ? 0 : 3;
}
