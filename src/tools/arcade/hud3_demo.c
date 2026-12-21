/*
 * The 3-player HUD (game/engine/hud.c hud3_*, game/arcade/hud3_draw.c) on
 * the PC: builds the layout in a few shell states and prints each scroll1
 * cell and portrait sprite the platform would draw ("cell <row> <col>
 * <code> <palette>", "spr <x> <y> <code> <palette>", "scene <name>"), for
 * tools/arcade/hud3_demo.py to draw with the converted tiles.
 * usage: hud3_demo <ff2 rom> <hud_template.txt>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/arcade/hud3_draw.h"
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

static uint16_t tmpl[HUD_ROWS * HUD_COLS];
static uint16_t rec_of[4];
static int get(uint16_t obj, HudObj *o)
{
    o->max = 0x60; o->health = (uint16_t)(obj & 0x7F); o->shown = 0x50;
    o->record = rec_of[obj >> 8 & 3];
    if ((obj & 0xFF) == 0x40) o->max = 0x80;
    return 1;
}

static void emit(const char *name, HudMap3 *m, const uint8_t chr[3], HudPanel pp[3])
{
    int r, c, k;
    printf("scene %s\n", name);
    for (r = 0; r < HUD_ROWS; r++)
        for (c = 0; c < HUD3_COLS; c++) {
            uint16_t code, attr;
            hud3_cell(m, r, c, chr, &code, &attr);
            printf("cell %d %d %d %d\n", r, c, code, attr);
        }
    for (k = 0; k < 3; k++) {
        uint16_t code, pal;
        int x, y;
        if (pp && hud3_portrait(m, k, pp[k].portrait, &code, &pal, &x, &y)) printf("spr %d %d %d %d\n", x, y, code, pal);
    }
}

int main(int argc, char **argv)
{
    static PlayerObj pl[3];
    const PlayerObj *pp3[3] = { &pl[0], &pl[1], &pl[2] };
    HudPanel pan[3];
    HudMap3 m;
    uint8_t chr[3] = { 1, 0, 2 };                             /* FF2 characters: Haggar, Maki, Carlos */
    FILE *f;
    int i, k;
    if (argc < 3 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: %s <rom> <template>\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size); if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1; fclose(f);
    f = fopen(argv[2], "r");
    for (i = 0; i < HUD_ROWS * HUD_COLS; i++) { unsigned v; if (!f || fscanf(f, "%x", &v) != 1) return 1; tmpl[i] = (uint16_t)v; }
    fclose(f);
    for (k = 0; k < 3; k++) {
        memset(&pl[k], 0, sizeof pl[k]);
        pl[k].flags = 0x80; pl[k].index = (uint8_t)k; pl[k].health_max = 0x80;
        hud_panel_init(&pan[k]);
    }
    pl[0].health = 0x50; pl[0].lives = 4; pl[0].score_lo = 0x2400;
    pl[1].health = 0x80; pl[1].lives = 2; pl[1].score_lo = 0x3700;
    pl[2].health = 0x20; pl[2].lives = 3; pl[2].score = 0x0001; pl[2].score_lo = 0x2050;
    rec_of[1] = 0xEA87; rec_of[2] = 0xEB5F;                  /* BULL, FREDDIE */
    /* three players in play, two object panels up */
    hud3_init(&m, tmpl);
    hud3_frame(&m, pp3, 0x94);
    hud_panel_hit(&pan[0], 0x0130, 0x28, 0x50);
    hud_panel_hit(&pan[2], 0x0260, 0x40, 0x50);
    for (i = 0; i < 3; i++)
        for (k = 0; k < 3; k++) hud3_panel_frame(&pan[k], &m, k, 1, 0, 0, (uint8_t)i, get);
    emit("three", &m, chr, pan);
    /* players hitting players (friendly fire): Haggar's panel names Maki,
     * Maki's names Carlos, Carlos's names Haggar */
    rec_of[1] = 0xEA4B; rec_of[2] = 0xEA63; rec_of[3] = 0xEA57;
    hud3_init(&m, tmpl);
    hud3_frame(&m, pp3, 0x94);
    for (k = 0; k < 3; k++) { hud_panel_init(&pan[k]); hud_panel_hit(&pan[k], (uint16_t)(0x0140 + (k << 8)), 0x30, 0x50); }
    for (i = 0; i < 3; i++)
        for (k = 0; k < 3; k++) hud3_panel_frame(&pan[k], &m, k, 1, 0, 0, (uint8_t)i, get);
    emit("players", &m, chr, pan);
    /* player 3 joining (select, cursor on Maki), player 2 counting down */
    chr[2] = 0;                                                   /* the cursor on Maki */
    hud3_message(&m, 2, HUD_MSG_SELECT, 7);
    hud3_message(&m, 1, HUD_MSG_CONTINUE, 5);
    emit("join", &m, chr, pan);
    /* player 1 GAME OVER, player 2 waiting for a coin, player 3 Carlos */
    chr[2] = 2;
    pl[0].flags = pl[1].flags = 0;                                /* not in play: their panels hold the messages */
    hud3_message(&m, 0, HUD_MSG_GAME_OVER, 0);
    hud3_message(&m, 1, HUD_MSG_INSERT_COIN, 0);
    hud3_panel_restore(&m, 2, tmpl);
    hud3_frame(&m, pp3, 0x31);
    emit("messages", &m, chr, NULL);
    /* free play */
    hud3_message(&m, 0, HUD_MSG_FREE_PLAY, 0);
    hud3_message(&m, 1, HUD_MSG_PUSH_START, 0);
    emit("free", &m, chr, NULL);
    return 0;
}
