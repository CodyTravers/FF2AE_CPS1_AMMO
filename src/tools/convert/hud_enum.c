/*
 * Every tile pair FF2's HUD can show, for the widened CPS-1 HUD
 * (tools/convert/build_hud.py): runs game/engine/hud.c over every health bar
 * (maximum and current health), score digit pattern, lives and clock value,
 * one element at a time over FF2's HUD template (its object panels cleared,
 * $82:D000), then every object panel ($82:CEAF): each name record
 * (`hud_records`) and each of its bar states, and prints each pair of
 * neighbouring words at even columns (columns 2k, 2k + 1 of a row) once:
 * "pair <A> <B>" (hex FF2 tilemap words); and each name's row 3:
 * "name <record> <player> <32 words>"; and each word that stands at column 3
 * of rows 1-2 (player 1's bar and object bar start at that odd column), once:
 * "col3 <W>".
 * With a third argument "x" (build_hud_extra.py): also the hazards' and the
 * grenade's name records, and each pair holding an object panel's portrait or
 * knock-out word (its own bar and its object bar beside it, rows 1-2), once:
 * "fpair <A> <B>" (the portrait's cells are the portraits' own, hud_faces).
 * build_hud.py's run leaves them out, so the chain's tables and codes stay as
 * they were; build_hud_extra.py adds what they lack after them.
 * With a third argument "3": the 3-player layout instead (hud3_*, CPS-1
 * pixels, one cell a word): every word any cell can show, once, as
 * "word3 <W>" (build_hud3.py converts each).
 * usage: hud_enum <ff2 rom> <template hex file: 128 words> [3 | x]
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

#define MAXP 200000
static uint32_t pairs[MAXP];
static int npairs;

static uint16_t col3[4096];
static int ncol3;

static uint32_t fpairs[MAXP];
static int nfpairs;
/* the pairs of rows 1-2 holding a portrait or knock-out word (tiles $18-$1F, $0C-$0F of the object panels'
 * portrait columns, $05 + 11 / + 12) */
static int face_word(uint16_t w) { uint16_t t = (uint16_t)(w & 0x3FF); return (w & 0xFC00) == 0x2C00 ? t >= 0x18 && t <= 0x1F : (w & 0xFC00) == 0x2400 && t >= 0x0C && t <= 0x0F; }
static void collect_face(const HudMap *h)
{
    int r, k, i;
    for (r = 1; r <= 2; r++)
        for (k = 0; k < HUD_COLS / 2; k++) {
            uint32_t key = ((uint32_t)h->w[r][2 * k] << 16) | h->w[r][2 * k + 1];
            if (!face_word(h->w[r][2 * k]) && !face_word(h->w[r][2 * k + 1])) continue;
            for (i = 0; i < nfpairs && fpairs[i] != key; i++) ;
            if (i == nfpairs) { if (nfpairs == MAXP) { fprintf(stderr, "too many face pairs\n"); exit(2); } fpairs[nfpairs++] = key; }
        }
}

static void collect(const HudMap *h)
{
    int r, k, i;
    for (r = 1; r <= 2; r++) {
        for (i = 0; i < ncol3 && col3[i] != h->w[r][3]; i++) ;
        if (i == ncol3) { if (ncol3 == 4096) { fprintf(stderr, "too many col3 words\n"); exit(2); } col3[ncol3++] = h->w[r][3]; }
    }
    for (r = 0; r < HUD_ROWS; r++)
        for (k = 0; k < HUD_COLS / 2; k++) {
            uint32_t key = ((uint32_t)h->w[r][2 * k] << 16) | h->w[r][2 * k + 1];
            for (i = 0; i < npairs && pairs[i] != key; i++) ;
            if (i == npairs) { if (npairs == MAXP) { fprintf(stderr, "too many pairs\n"); exit(2); } pairs[npairs++] = key; }
        }
}

/* the name records the object panel can show (bank $82): the enemy and player
 * table from $EA4B (12 bytes each), the items' ($82:FBAC + 2 x item) and the
 * containers', crates', hazards' and the thrown grenade's reaction tables
 * (word at + $20); a record is a portrait id, an attribute byte and 10
 * characters */
static int record_ok(uint16_t r)
{
    int i;
    if (r < 0x8000 || r > 0xFFF0) return 0;
    for (i = 2; i < 12; i++) {
        uint8_t c = data8(0x820000u | (uint16_t)(r + i));
        if (!(c < 0x10 || (c >= 0x20 && c < 0x7F))) return 0;
    }
    return 1;
}
static int extended;                                              /* "x": build_hud_extra.py's run */
static int hud_records(uint16_t *out)
{
    int n = 0, i, k;
    uint16_t r;
    for (r = 0xEA4B; record_ok(r); r = (uint16_t)(r + 12)) out[n++] = r;
    for (i = 0; i < 40; i++) {
        r = data16(0x82FBAC + 2 * i + 0x20);
        if (!record_ok(r)) continue;
        for (k = 0; k < n && out[k] != r; k++) ;
        if (k == n) out[n++] = r;
    }
    {
        /* $82:FA8D, $82:FB3A (container.c); the hazards' $82:FD40, $82:FD68, $82:FD76 (props.c: MINE, BOTTLE,
         * FLAME); the acrobat's grenade $82:FD58 (acrobat.c) */
        static const uint32_t tab[] = { 0x82FA8D, 0x82FB3A, 0x82FD40, 0x82FD68, 0x82FD76, 0x82FD58 };
        for (i = 0; i < (extended ? (int)(sizeof tab / sizeof tab[0]) : 2); i++) {
            r = data16(tab[i] + 0x20);
            for (k = 0; k < n && out[k] != r; k++) ;
            if (k == n && record_ok(r)) out[n++] = r;
        }
    }
    return n;
}

static uint16_t words3[4096];
static int nwords3;
static void collect3(const HudMap3 *h)
{
    int r, c, i;
    for (r = 0; r < HUD_ROWS; r++)
        for (c = 0; c < HUD3_COLS; c++) {
            for (i = 0; i < nwords3 && words3[i] != h->w[r][c]; i++) ;
            if (i == nwords3) { if (nwords3 == 4096) { fprintf(stderr, "too many words\n"); exit(2); } words3[nwords3++] = h->w[r][c]; }
        }
}

static uint16_t bcd(int v) { return (uint16_t)(((v / 10) << 4) | (v % 10)); }

int main(int argc, char **argv)
{
    static PlayerObj pl[2];
    uint16_t tmpl[HUD_ROWS * HUD_COLS];
    World w;
    HudMap h;
    FILE *f;
    int i, a, b, L, x, y;
    if (argc < 3 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: %s <rom> <template>\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size); if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1; fclose(f);
    f = fopen(argv[2], "r");
    for (i = 0; i < HUD_ROWS * HUD_COLS; i++) { unsigned v; if (!f || fscanf(f, "%x", &v) != 1) return 1; tmpl[i] = (uint16_t)v; }
    fclose(f);
    extended = argc > 3 && argv[3][0] == 'x';
    if (argc > 3 && argv[3][0] == '3') {
        static PlayerObj q[3];
        const PlayerObj *qp[3] = { &q[0], &q[1], &q[2] };
        static uint16_t rec[256];
        HudMap3 m;
        int n, r, k, d;
        memset(q, 0, sizeof q);
        q[0].flags = 0x80; q[0].health_max = q[0].health = 0x80; q[0].lives = 3;
        hud3_init(&m, tmpl);
        collect3(&m);
        for (a = 0; a <= 0xA0; a++)                               /* bars */
            for (b = 0; b <= a; b++) { q[0].health_max = (uint16_t)a; q[0].health = (uint16_t)b; hud3_bar(&m, 0, &q[0]); collect3(&m); }
        for (a = 0; a < 100; a++) { q[0].lives = (uint8_t)bcd(a); hud3_lives(&m, 0, &q[0]); collect3(&m); }
        for (a = 0; a < 7; a++)                                   /* every digit at every place */
            for (x = 0; x < 10; x++) {
                uint32_t s = 0;
                for (d = 0; d <= a; d++) s = (s << 4) | (uint32_t)(d == a ? x : 1);
                q[0].score = (uint16_t)(s >> 16); q[0].score_lo = (uint16_t)s;
                hud3_score(&m, 0, &q[0]); collect3(&m);
            }
        for (a = 0; a < 100; a++) { hud3_clock(&m, (uint8_t)bcd(a)); collect3(&m); }
        for (a = 0; a <= 0xA0; a++)                               /* object panels */
            for (b = 0; b <= a; b++) { hud3_panel_bar(&m, 0, (uint16_t)a, (uint16_t)b); collect3(&m); }
        n = hud_records(rec);
        for (r = 0; r < n; r++) { hud3_panel_name(&m, 0, rec[r]); collect3(&m); }
        for (k = HUD_MSG_NONE; k <= HUD_MSG_SELECT; k++)          /* the shell's messages */
            for (d = 0; d < 10; d++) { hud3_message(&m, 0, k, d); collect3(&m); }
        {                                                         /* the object panel's portrait and knock-out words */
            static const uint16_t extra[] = { 0x2C18, 0x2C19, 0x2C1A, 0x2C1B, 0x2C20, 0x240C, 0x240D, 0x240E, 0x240F };
            for (i = 0; i < (int)(sizeof extra / sizeof extra[0]); i++) { m.w[0][0] = extra[i]; collect3(&m); }
        }
        (void)qp;
        for (i = 0; i < nwords3; i++) printf("word3 %04x\n", words3[i]);
        return 0;
    }
    {                                                             /* the object panels as $82:D000 leaves them */
        HudMap c;
        hud_init(&c, tmpl);
        hud_panel_clear(&c, 0); hud_panel_clear(&c, 1);
        for (i = 0; i < HUD_ROWS * HUD_COLS; i++) tmpl[i] = c.w[i / HUD_COLS][i % HUD_COLS];
    }
    memset(&w, 0, sizeof w);
    for (i = 0; i < 2; i++) {
        memset(&pl[i], 0, sizeof pl[i]);
        pl[i].flags = 0x80; pl[i].index = (uint8_t)i;
        pl[i].health_max = pl[i].health = 0x80; pl[i].lives = 3;
        w.players[i] = &pl[i];
    }
    w.lv.time = 0x99;
#define RUN() do { hud_init(&h, tmpl); hud_frame(&h, &w); collect(&h); } while (0)
    for (i = 0; i < 2; i++) {
        for (a = 0; a <= 0xA0; a++)                               /* bars */
            for (b = 0; b <= a; b++) { pl[i].health_max = (uint16_t)a; pl[i].health = (uint16_t)b; RUN(); }
        pl[i].health_max = pl[i].health = 0x80;
        for (a = 0; a < 100; a++) { pl[i].lives = (uint8_t)bcd(a); RUN(); }
        pl[i].lives = 3;
        for (L = 1; L <= 7; L++)                                  /* scores: every two neighbouring digits */
            for (a = 0; a < L; a++)                               /* at every place, after 1s */
                for (x = 0; x < 10; x++)
                    for (y = 0; y < 10; y++) {
                        uint32_t s = 0;
                        int d;
                        for (d = 0; d < L; d++) s = (s << 4) | (uint32_t)(d == a ? x : d == a + 1 ? y : 1);
                        pl[i].score = (uint16_t)(s >> 16); pl[i].score_lo = (uint16_t)s;
                        RUN();
                    }
        pl[i].score = pl[i].score_lo = 0;
    }
    for (a = 0; a < 100; a++) { w.lv.time = (uint8_t)bcd(a); RUN(); }
    {
        static uint16_t rec[256];
        int n = hud_records(rec), r;
        fprintf(stderr, "hud_enum: %d name records\n", n);
        for (i = 0; i < 2; i++) {
            for (a = 0; a <= 0xA0; a++)                           /* object bars */
                for (b = 0; b <= a; b++) { hud_init(&h, tmpl); hud_frame(&h, &w); hud_panel_bar(&h, i, (uint16_t)a, (uint16_t)b); collect(&h); }
            for (r = 0; r < n; r++) {
                int c;
                hud_init(&h, tmpl); hud_frame(&h, &w); hud_panel_name(&h, i, rec[r]); collect(&h);
                printf("name %04x %d", rec[r], i);                /* row 3 with the name, for build_hud's name rows */
                for (c = 0; c < HUD_COLS; c++) printf(" %04x", h.w[3][c]);
                printf("\n");
            }
        }
    }
    for (i = 0; i < (extended ? 2 : 0); i++) {                    /* the portraits ($82:CD72: 2C18 / 2C1C) and knock-out icon */
        static const uint16_t base[3] = { 0x2C18, 0x2C1C, 0x240C };   /* ($82:CD62) in panel i's columns 11-12, rows 1-2 */
        int s;
        for (s = 0; s < 3; s++) {
            uint16_t t = s == 2 ? base[2] : base[i];
            int c0 = (i ? 0x24 : 0x02) / 2 + 11;                  /* panel_col(i) >> 1 */
#define FACE() do { h.w[1][c0] = t; h.w[1][c0 + 1] = (uint16_t)(t + 1); h.w[2][c0] = (uint16_t)(t + 2); h.w[2][c0 + 1] = (uint16_t)(t + 3); collect_face(&h); } while (0)
            for (a = 0; a <= 0xA0; a++)                           /* beside its own bar (row 1) */
                for (b = 0; b <= a; b++) { pl[i].health_max = (uint16_t)a; pl[i].health = (uint16_t)b; hud_init(&h, tmpl); hud_frame(&h, &w); FACE(); }
            pl[i].health_max = pl[i].health = 0x80;
            for (a = 0; a <= 0xA0; a++)                           /* beside its object bar (row 2) */
                for (b = 0; b <= a; b++) { hud_init(&h, tmpl); hud_frame(&h, &w); hud_panel_bar(&h, i, (uint16_t)a, (uint16_t)b); FACE(); }
#undef FACE
        }
    }
    for (i = 0; i < npairs; i++) printf("pair %04x %04x\n", pairs[i] >> 16, pairs[i] & 0xFFFF);
    for (i = 0; i < nfpairs; i++) printf("fpair %04x %04x\n", fpairs[i] >> 16, fpairs[i] & 0xFFFF);
    for (i = 0; i < ncol3; i++) printf("col3 %04x\n", col3[i]);
    return 0;
}
