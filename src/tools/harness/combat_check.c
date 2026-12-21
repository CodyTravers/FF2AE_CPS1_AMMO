/*
 * Frame-by-frame check of game/engine/combat.c against FF2's resolver.
 *
 * usage: combat_check <ff2 rom> <calls_828017.txt> [max to print]
 * built with -DPLAYER_FIGHTERS (the resolver's players as Fighters, as this check makes them), e.g.
 * gcc -O2 -DPLAYER_FIGHTERS tools/harness/combat_check.c game/engine/combat.c
 *
 * Recorded with session.lua CALL_ENTRY=828017 CALL_EXITS=82806a CALL_SLOT=2
 * CALL_GLOBALS=1000:B72,AD60:50,201F:12,D60D:1
 * CALL_HOOKS=818259,818260,82cdf3,82d021. Compares the hit-handler calls (which
 * handler, FF2's D and A, and the combat scratch at that moment) and every
 * fighter's hit-once fields after the call. The handlers' own effects are not
 * modelled, so a frame with two hits whose second test reads state the first
 * handler changed can differ; such frames are counted separately.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/engine/combat.h"

static unsigned char *rom;
static long rom_size;
uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) { fprintf(stderr, "data read outside ROM: %06x\n", (unsigned)addr); exit(2); }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }

typedef struct { unsigned pc, d, a; unsigned char scratch[0x30]; } Hook;
static Hook got[16], want[16];
static int n_got, n_want;
static Combat *cur;

static void snap(unsigned char *s)
{
    Combat *c = cur;
    memset(s, 0, 0x30);
#define W8(addr, v) s[(addr) - 0xAD80] = (unsigned char)(v)
#define W16(addr, v) do { W8(addr, (v) & 0xFF); W8((addr) + 1, (v) >> 8); } while (0)
    W16(0xAD87, c->attacker); W16(0xAD89, c->ax); W16(0xAD8B, c->ay); W16(0xAD8D, c->az);
    W8(0xAD8F, c->aw); W8(0xAD90, c->ah); W8(0xAD91, c->ahalf); W8(0xAD92, c->who); W16(0xAD93, c->aserial);
    W8(0xAD95, c->direction); W8(0xAD96, c->damage_lo); W8(0xAD97, c->damage_hi); W8(0xAD98, c->marker_flag);
    W8(0xAD99, c->param); W16(0xAD9A, c->attacker_x); W16(0xAD9D, c->hit_x); W16(0xAD9F, c->hit_z);
    W8(0xADA1, c->vw); W8(0xADA2, c->vh);
}
static void hook(unsigned pc, unsigned d, unsigned a)
{
    if (n_got < 16) { got[n_got].pc = pc; got[n_got].d = d; got[n_got].a = a; snap(got[n_got].scratch); n_got++; }
}
void combat_victim_hit(Combat *c, Fighter *v) { (void)c; hook(0x818259, v->base, 0); }
void combat_attacker_landed(Combat *c, Fighter *a) { (void)c; hook(0x818260, a->base, 0); }
void combat_spark(Combat *c, uint16_t d, uint16_t a) { (void)c; hook(0x82CDF3, d, a); }
void combat_sound(Combat *c, Fighter *a) { (void)c; hook(0x82D021, a->base, 0); }

/* scratch bytes compared at each hook: those the resolver sets for the handlers */
static const int checked[] = { 0xAD87, 0xAD88, 0xAD95, 0xAD96, 0xAD97, 0xAD9D, 0xAD9E, 0xAD9F, 0xADA0 };

static unsigned r16(const unsigned char *m, int o) { return (unsigned)(m[o] | (m[o + 1] << 8)); }
static void load(Fighter *f, const unsigned char *m, uint16_t base)
{
    memset(f, 0, sizeof *f);
    f->base = base; f->flags = m[0]; f->type = m[3]; f->index = m[4]; f->f0a = m[0x0A]; f->facing = m[0x0E];
    f->x = (uint16_t)r16(m, 0x11); f->y = (uint16_t)r16(m, 0x15); f->height = (uint16_t)r16(m, 0x19);
    f->anim_flags = m[0x33]; f->box = m[0x53]; f->attack = m[0x54]; f->mode = m[0x65];
    f->box_table = (uint16_t)r16(m, 0x66); f->attack_table = (uint16_t)r16(m, 0x68); f->half_depth = m[0x6A];
    f->hit_by = (uint16_t)r16(m, 0x71); f->marker = (uint16_t)r16(m, 0x78); f->serial = (uint16_t)r16(m, 0x86);
    f->hit_serial[0] = (uint16_t)r16(m, 0x88); f->hit_serial[1] = (uint16_t)r16(m, 0x8A);
    f->hit_once = m[0x8C]; f->f97 = m[0x97];
    if (base < 0x1170) {                                     /* the players' held weapon */
        f->weapon = m[0xB1]; f->ov_entry = (uint32_t)(m[0x3F] | (m[0x40] << 8) | (m[0x41] << 16));
        f->ox = (uint16_t)r16(m, 0x44); f->oz = (uint16_t)r16(m, 0x4C); f->weapon_table = (uint16_t)r16(m, 0xAF);
    }
}
static int unhex(const char *s, unsigned char *out, int max)
{
    int n = 0; unsigned v;
    while (s[0] && s[1] && n < max && sscanf(s, "%2x", &v) == 1) { out[n++] = (unsigned char)v; s += 2; }
    return n;
}
#define G_OBJ 0
#define G_AD60 0xB72
#define G_LEN (G_AD60 + 0x50 + 0x12 + 1)

int main(int argc, char **argv)
{
    static char line[16384];
    static unsigned char g[G_LEN + 8], gp[G_LEN + 8];
    unsigned frame = 0, pc, d, a, x, y;
    long frames = 0, match = 0, multi = 0, hits = 0, printed = 0, max_print = argc > 3 ? atol(argv[3]) : 10;
    FILE *f = fopen(argv[1], "rb");
    if (argc < 3 || !f) { fprintf(stderr, "usage: %s <rom> <calls> [max]\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size);
    if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1;
    fclose(f);
    f = fopen(argv[2], "r");
    if (!f) { perror(argv[2]); return 1; }
    while (fgets(line, sizeof line, f)) {
        static char sh[64], gh[8192];
        if (line[0] == 'C' && sscanf(line, "C %u %x %x %x %x %x %63s %8191s", &frame, &pc, &d, &a, &x, &y, sh, gh) == 8) {
            unhex(gh, g, G_LEN); n_want = 0;
        } else if (line[0] == 'H') {
            char sc[128];
            if (n_want < 16 && sscanf(line, "H %x %x %x %*x %*x %127s", &want[n_want].pc, &want[n_want].d, &want[n_want].a, sc) == 4) {
                unhex(sc, want[n_want].scratch, 0x30);
                n_want++;
            }
        } else if (line[0] == 'P' && sscanf(line, "P %63s %8191s", sh, gh) == 2) {
            Fighter all[16], after[16];
            Combat c;
            int i, k, bad = 0;
            unhex(gh, gp, G_LEN);
            frames++;
            memset(&c, 0, sizeof c);
            load(&all[0], g + 0x000, 0x1000); load(&all[1], g + 0x0B8, 0x10B8);
            load(&after[0], gp + 0x000, 0x1000); load(&after[1], gp + 0x0B8, 0x10B8);
            c.player[0] = &all[0]; c.player[1] = &all[1];
            for (i = 0; i < 14; i++) {
                int o = 0x170 + i * 0xB7;
                load(&all[2 + i], g + o, (uint16_t)(0x1170 + i * 0xB7));
                load(&after[2 + i], gp + o, (uint16_t)(0x1170 + i * 0xB7));
                c.enemy[i] = &all[2 + i];
            }
            {   /* combat scratch as FF2 left it ($AD80-$ADAF) */
                const unsigned char *z = g + G_AD60 + 0x20;
#define R8(addr) z[(addr) - 0xAD80]
#define R16(addr) (uint16_t)(R8(addr) | (R8((addr) + 1) << 8))
                c.attacker = R16(0xAD87); c.ax = R16(0xAD89); c.ay = R16(0xAD8B); c.az = R16(0xAD8D);
                c.aw = R8(0xAD8F); c.ah = R8(0xAD90); c.ahalf = R8(0xAD91); c.who = R8(0xAD92); c.aserial = R16(0xAD93);
                c.direction = R8(0xAD95); c.damage_lo = R8(0xAD96); c.damage_hi = R8(0xAD97); c.marker_flag = R8(0xAD98);
                c.param = R8(0xAD99); c.attacker_x = R16(0xAD9A); c.hit_x = R16(0xAD9D); c.hit_z = R16(0xAD9F);
                c.vw = R8(0xADA1); c.vh = R8(0xADA2);
            }
            c.attacker_count = g[G_AD60 + 0x26];
            for (i = 0; i < c.attacker_count && i < 32; i++) c.attackers[i] = (uint16_t)r16(g, G_AD60 + 0x0A + i * 2);
            c.no_friendly_fire = g[G_AD60 + 0x3C];
            c.no_effects = g[G_AD60 + 0x6B < 0x50 ? G_AD60 + 0x6B : 0]; /* $ADCB is outside AD60:50 */
            c.no_effects = 0;
            c.no_sound = g[G_AD60 + 0x50 + 0x12];
            cur = &c; n_got = 0;
            combat_resolve(&c);
            hits += n_want;
            if (n_want > 4) multi++;
            if (n_got != n_want) bad = 1;
            for (k = 0; !bad && k < n_want; k++) {
                if (got[k].pc != want[k].pc || got[k].d != want[k].d || (got[k].pc == 0x82CDF3 && got[k].a != want[k].a)) bad = 1;
                for (i = 0; !bad && i < (int)(sizeof checked / sizeof checked[0]); i++)
                    if (got[k].scratch[checked[i] - 0xAD80] != want[k].scratch[checked[i] - 0xAD80]) bad = 2;
            }
            for (i = 0; !bad && i < 16; i++) {
                if (!(all[i].flags & 0x80)) continue; /* free slots: hit-spark spawns reuse them */
                /* handler effects can change these after the resolver; compare what the resolver owns */
                if (all[i].hit_serial[0] != after[i].hit_serial[0] || all[i].hit_serial[1] != after[i].hit_serial[1] ||
                    all[i].hit_once != after[i].hit_once) {
                    bad = 3;
                    if (printed < max_print)
                        printf("   fighter %04x: hit_serial C %04x,%04x FF2 %04x,%04x  hit_once C %02x FF2 %02x\n", all[i].base,
                               all[i].hit_serial[0], all[i].hit_serial[1], after[i].hit_serial[0], after[i].hit_serial[1], all[i].hit_once, after[i].hit_once);
                }
            }
            if (!bad) { match++; continue; }
            if (printed++ < max_print) {
                printf("frame %u: mismatch kind %d; hooks C %d FF2 %d\n", frame, bad, n_got, n_want);
                for (k = 0; k < n_want || k < n_got; k++) {
                    if (k < n_want) printf("   FF2 %06x D=%04x A=%04x hit %02x%02x,%02x%02x dir %02x dmg %02x%02x\n", want[k].pc, want[k].d, want[k].a,
                        want[k].scratch[0x1E], want[k].scratch[0x1D], want[k].scratch[0x20], want[k].scratch[0x1F], want[k].scratch[0x15], want[k].scratch[0x17], want[k].scratch[0x16]);
                    if (k < n_got) printf("   C   %06x D=%04x A=%04x hit %02x%02x,%02x%02x dir %02x dmg %02x%02x\n", got[k].pc, got[k].d, got[k].a,
                        got[k].scratch[0x1E], got[k].scratch[0x1D], got[k].scratch[0x20], got[k].scratch[0x1F], got[k].scratch[0x15], got[k].scratch[0x17], got[k].scratch[0x16]);
                }
            }
        }
    }
    printf("%ld frames, %ld match (%.2f%%); %ld handler calls recorded; %ld frames with more than one hit\n",
           frames, match, frames ? 100.0 * match / frames : 0.0, hits, multi);
    return frames == match ? 0 : 3;
}
