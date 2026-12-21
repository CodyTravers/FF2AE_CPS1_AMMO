/*
 * Check game/engine/hud.c against FF2's own HUD buffer: for every work-RAM
 * dump given, load the players and the clock, rebuild the HUD from the dump's
 * buffer ($7E:223E, 4 rows of 32 words) and count the cells that differ. In a
 * bonus stage ($ADCB set) the tallies' digits ($82:D060) are blanked in the
 * template and drawn from $D8CF.
 * usage: hud_check <ff2 rom> <wram dump>...
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/engine/hud.h"
#include "../../game/engine/slots.h"
#include "../../game/player/player.h"

static unsigned char *rom;
static long rom_size;
uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) { fprintf(stderr, "bad read %06x\n", (unsigned)addr); exit(2); }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }

int main(int argc, char **argv)
{
    static unsigned char wram[131072];
    static PlayerObj pl[2];
    long cells = 0, bad = 0, dumps = 0;
    int i;
    FILE *f = fopen(argv[1], "rb");
    if (argc < 3 || !f) { fprintf(stderr, "usage: %s <rom> <wram>...\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size); if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1; fclose(f);
    for (i = 2; i < argc; i++) {
        World w; HudMap h, want; uint16_t tmpl[HUD_ROWS * HUD_COLS]; int k, r, c, n = 0;
        f = fopen(argv[i], "rb");
        if (!f || fread(wram, 1, sizeof wram, f) != sizeof wram) { fprintf(stderr, "%s: short\n", argv[i]); return 1; }
        fclose(f);
        memset(&w, 0, sizeof w);
        for (k = 0; k < 2; k++) {
            memset(&pl[k], 0, sizeof pl[k]);
            pl[k].base = (uint16_t)(0x1000 + k * 0xB8);
            slot_load(&pl[k], player_fields, n_player_fields, wram + pl[k].base);
            w.players[k] = &pl[k];
        }
        w.lv.time = wram[0xD864];
        for (k = 0; k < HUD_ROWS * HUD_COLS; k++) tmpl[k] = (uint16_t)(wram[0x223E + k * 2] | (wram[0x223F + k * 2] << 8));
        hud_init(&want, tmpl);
        if (wram[0xADCB]) {                                       /* a bonus stage: the tallies' digits ($82:D060) */
            for (k = 0; k < 2; k++)
                for (r = 2; r < 4; r++)
                    for (c = 0; c < 10; c++) tmpl[r * HUD_COLS + (k ? 20 : 3) + c] = 0x0020;
        }
        hud_init(&h, tmpl);
        hud_frame(&h, &w);
        if (wram[0xADCB])
            for (k = 0; k < 2; k++) hud_car_digits(&h, k, &wram[0xD8CF + data8(0x82F905u + k)]);
        for (r = 0; r < HUD_ROWS; r++)
            for (c = 0; c < HUD_COLS; c++) {
                cells++;
                if (h.w[r][c] != want.w[r][c]) {
                    static long kind[3][4];
                    bad++;
                    kind[0][r]++;
                    (void)kind;
                    if (n++ < 4) printf("%s row %d col %2d: C %04x FF2 %04x\n", argv[i], r, c, h.w[r][c], want.w[r][c]);
                }
            }
        dumps++;
    }
    printf("%ld dumps, %ld cells, %ld differ\n", dumps, cells, bad);
    return bad != 0;
}
