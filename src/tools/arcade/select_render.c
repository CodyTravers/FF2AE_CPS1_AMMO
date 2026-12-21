/*
 * The character select screen on the PC: runs game/arcade/select.c (cursor
 * logic) and select_draw.c through SelectDraw callbacks that print what the
 * platform would draw ("sc2 <bx> <by> <code> <pal>", "sc1 <col> <row> <code>
 * <pal>", "spr <x> <y> <code> <pal>", "scene <name>"), for
 * tools/arcade/select_render.py to draw with the converted tiles.
 * usage: select_render <ff2 rom>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/arcade/hw_inputs.h"
#include "../../game/arcade/select.h"

static unsigned char *rom;
static long rom_size;
uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) { fprintf(stderr, "bad read %06x\n", (unsigned)addr); exit(2); }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }

static void sc2(void *c, int bx, int by, uint16_t code, uint16_t pal) { (void)c; printf("sc2 %d %d %d %d\n", bx, by, code, pal); }
static void spr(void *c, int x, int y, uint16_t code, uint16_t pal) { (void)c; printf("spr %d %d %d %d\n", x, y, code, pal); }
static void sc1(void *c, int col, int row, uint16_t code, uint16_t pal) { (void)c; printf("sc1 %d %d %d %d\n", col, row, code, pal); }
static const SelectDraw draw = { 0, sc2, spr, sc1 };

int main(int argc, char **argv)
{
    SelectCursor cur[3];
    FILE *f;
    if (argc < 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: %s <rom>\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size); if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1; fclose(f);
    /* three players join: each cursor on its own portrait */
    select_begin(&cur[0], select_order[0]);
    select_begin(&cur[1], select_order[1]);
    select_begin(&cur[2], select_order[2]);
    printf("scene start\n");
    select_draw_screen(&draw);
    select_draw_cursors(&draw, cur, SELECT_TIME, 0);
    /* player 2 takes Maki; player 3 moves to Haggar with player 1 (the
     * frame shows each in turn: here player 3's) */
    select_input(&cur[1], 0, 1);
    select_input(&cur[2], HW_PAD_RIGHT, 0);
    printf("scene moved\n");
    select_draw_screen(&draw);
    select_draw_cursors(&draw, cur, 7, 32);
    printf("scene moved_p1\n");
    select_draw_screen(&draw);
    select_draw_cursors(&draw, cur, 7, 0);
    return 0;
}
