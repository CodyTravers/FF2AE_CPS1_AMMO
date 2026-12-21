/*
 * FF2's HUD as it stands in stage 1 with two players, built from the ROM and
 * game/engine/hud.c (FF2's HUD routines, docs/re/hud.md): the 128 tilemap
 * words (4 rows x 32) that build_hud.py writes as hud_template and that the
 * HUD builders (build_hud3, build_hud_bar0, build_hud_own2, build_hud_faces,
 * build_hud_extra) and the game (hud_init, hud3_init, the car HUD's restore,
 * the boot's cache warm-up) start from.
 *
 * FF2 keeps no template in the ROM: its code fills the buffer $7E:223E.
 *   $80:9016   all 128 words $0020
 *   $82:C8A1   "TIME" (the string at $82:E962) at buffer offset $5C, attribute $28
 *   $82:C94F   the clock (hud_clock)
 *   $82:CCC7   per player in play: lives ($82:CC98, hud_lives_at), the own
 *              portrait and name ($82:CBD3, below), the score ($82:CC31,
 *              hud_score_at)
 *   $82:CB93   the health bar (hud_bar_at)
 *   $82:CE9E   the object panels (hud_panel_name / hud_panel_bar, the portrait
 *              words of $82:CD72 -> $82:CB61; a cleared panel $82:D000)
 *
 * The values the routines are given are a recorded measurement of one moment
 * of stage 1 with Haggar as player 1 and Maki as player 2 (the moment the HUD
 * template was first taken from, stage1_full frame 3400), not ROM data:
 * HUD_SHOWN below. They decide only what the template's live cells hold; the
 * game redraws those cells from its own state.
 *
 * usage: hud_template <ff2 rom>   (prints the 128 words, hex, space-separated)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/engine/hud.h"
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

/* the recorded moment (stage 1, two players) */
static const struct {
    uint8_t chr[2];                /* +03: Haggar (1), Maki (0) */
    uint16_t health_max[2], health[2];   /* +6B (every character's $8D), +6D (one of the values giving the
                                          recorded bar) */
    uint8_t lives[2];              /* +A2, BCD */
    uint16_t score_lo[2];          /* +A4, BCD (the high digits 0) */
    uint8_t time;                  /* $D864, BCD */
    uint16_t panel_record;         /* object panel 0: the name record (bank $82) of the thug BULL */
    uint16_t panel_max, panel_health;    /* its +6B, +6D (the bar shows health / 2 capped at 71: one of the
                                          values giving the recorded bar) */
} HUD_SHOWN = {
    { 1, 0 }, { 0x8D, 0x8D }, { 0x69, 0x69 }, { 0x04, 0x04 }, { 0x2400, 0x3700 }, 0x94,
    0xEA87, 0x4B, 0x25
};

static uint16_t *at(HudMap *h, uint16_t byte_off) { return &h->w[byte_off >> 6][(byte_off >> 1) & 31]; }

/* $82:C8D5: a zero-ended string from bank $82, one word a character (attribute << 8 | character) */
static void print_string(HudMap *h, uint16_t src, uint16_t pos, uint8_t attr)
{
    uint8_t c;
    while ((c = data8(0x820000u | src)) != 0) { *at(h, pos) = (uint16_t)((attr << 8) | c); pos = (uint16_t)(pos + 2); src++; }
}

/* $82:CBD3: player p's own portrait (2 x 2 words from tile $82:EA39[p], palette 3, h-flipped, written by
 * $82:CB71 at $82:EA3B[p]) and the last 4 characters of its character's name record ($82:EA3F[chr]: portrait
 * id, attribute, 10 characters) at $82:EA3D[p] */
static void own_panel(HudMap *h, int p, uint8_t chr)
{
    uint16_t rec = data16(0x82EA3Fu + 2u * chr), w = (uint16_t)(0x6C00 | data8(0x82EA39u + p)), pos = data8(0x82EA3Bu + p);
    uint8_t attr = data8(0x820000u | (uint16_t)(rec + 1));
    int y;
    *at(h, (uint16_t)(pos + 2)) = w;                  /* $82:CB71: $2240,X  $223E,X  $2280,X  $227E,X */
    *at(h, pos) = (uint16_t)(w + 1);
    *at(h, (uint16_t)(pos + 0x42)) = (uint16_t)(w + 2);
    *at(h, (uint16_t)(pos + 0x40)) = (uint16_t)(w + 3);
    pos = data8(0x82EA3Du + p);
    for (y = 8; y < 12; y++) { *at(h, pos) = (uint16_t)((attr << 8) | data8(0x820000u | (uint16_t)(rec + y))); pos = (uint16_t)(pos + 2); }
}

/* $82:CD72 -> $82:CB61: object panel `index`'s portrait words ($2C18 for panel 0, $2C1C for panel 1) at
 * buffer offset $56 + the panel's column ($02 / $24) */
static void panel_portrait(HudMap *h, int index)
{
    uint16_t pos = (uint16_t)((index ? 0x24 : 0x02) + 0x56), t = (uint16_t)(index ? 0x2C1C : 0x2C18);
    *at(h, pos) = t;
    *at(h, (uint16_t)(pos + 2)) = (uint16_t)(t + 1);
    *at(h, (uint16_t)(pos + 0x40)) = (uint16_t)(t + 2);
    *at(h, (uint16_t)(pos + 0x42)) = (uint16_t)(t + 3);
}

int main(int argc, char **argv)
{
    static PlayerObj pl[2];
    HudMap h;
    FILE *f;
    int i, r, c;
    if (argc < 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: %s <ff2 rom>\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size);
    if (!rom || fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1;
    fclose(f);
    for (r = 0; r < HUD_ROWS; r++)                    /* $80:9016 */
        for (c = 0; c < HUD_COLS; c++) h.w[r][c] = 0x0020;
    print_string(&h, 0xE962, 0x5C, 0x28);             /* $82:C8A1 */
    hud_clock(&h, HUD_SHOWN.time);                    /* $82:C94F */
    for (i = 0; i < 2; i++) {                         /* $82:CCC7, $82:CB93 */
        memset(&pl[i], 0, sizeof pl[i]);
        pl[i].flags = 0x80; pl[i].index = (uint8_t)i; pl[i].chr = HUD_SHOWN.chr[i];
        pl[i].health_max = HUD_SHOWN.health_max[i]; pl[i].health = HUD_SHOWN.health[i];
        pl[i].lives = HUD_SHOWN.lives[i]; pl[i].score_lo = HUD_SHOWN.score_lo[i];
        hud_lives_at(&h, i, &pl[i]);
        own_panel(&h, i, pl[i].chr);
        hud_score_at(&h, i, &pl[i]);
        hud_bar_at(&h, i, &pl[i]);
    }
    panel_portrait(&h, 0);                            /* $82:CE9E: panel 0 shows BULL, panel 1 is cleared */
    hud_panel_name(&h, 0, HUD_SHOWN.panel_record);
    hud_panel_bar(&h, 0, HUD_SHOWN.panel_max, HUD_SHOWN.panel_health);
    hud_panel_clear(&h, 1);
    for (r = 0; r < HUD_ROWS; r++)
        for (c = 0; c < HUD_COLS; c++) printf(r || c ? " %04x" : "%04x", h.w[r][c]);
    return 0;
}
