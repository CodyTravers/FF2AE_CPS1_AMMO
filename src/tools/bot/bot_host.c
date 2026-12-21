/*
 * The sandbox's game on the PC with the play bot (game/sandbox/bot.c; a
 * check, not FF2): the same fresh two-player game as game/sandbox/main.c
 * (the start state, FF2's area start, game_step every frame, each area's
 * collision cells switched in on FF2's area load hook), input from the bot,
 * so a -DBOT CPS-1 build plays the same game (compare by game step).
 * Prints what blocks progress: every phase / area change, lives, unported
 * paths, and every n frames (LOG=n; FROM=a TO=b: every frame from a to b) a
 * line of the players, the camera, the level script and every active enemy.
 * EN=1: enemies' arrivals and departures; HP=1: each player's health change
 * and who caused it; EHP=1: enemies' health lost to the players; WPN=1: each player's held
 * weapon as it changes, and the flying knives and thrown items (types $17, $16) in and out. HASH=n: a
 * state hash every n frames. START=n: start in area n. PLAYERS=3: the third
 * player joins (docs/re/three_players.md; P3_CHR=n its character, default 0,
 * player 1's buttons), the logs and the hash take it in. The bot's tuning:
 * REACH, PRESS, BHIT, BOFF, BJUMP, BSPEC, BFOOD (bot.c). Built without
 * FF2_FLAT_DATA (run_bot_host.sh DATA_FLAGS=) it reads rom/ff2.sfc and lists
 * every read outside the ROM banks the CPS-1 build carries. BGCOPY=1 / PALCOPY=1: every background
 * block copy / palette copy as a line (see eng_bg_copy, eng_palette_copy).
 * ARCADE=1: the game goes through the coin-op shell as the CPS-1 sandbox's
 * does (game/arcade/shell.c, shell_engine.c): from the boot the bot inserts
 * coins and presses start for PLAYERS players (2 or 3), takes the select
 * (player 3 steps onto Maki), and pays a continue for any player counting
 * down (bot_shell_input); frames counts game steps (the step a hash or log
 * line names is the game step, as without ARCADE), and each shell event is
 * printed with its boot frame. DSW=a,b,c: the DIP banks as On = 1 bytes (hex;
 * default 00,00,00: every switch Off, the factory settings, a 2-player cabinet; with
 * PLAYERS=3 or P3JOIN the default is 00,00,10: C5 On, the 3-player cabinet). BOTMASK=n: the players
 * the bot plays (bit k). BOTWEAPON=n: the players (bit k) who pick up weapons and fight with them
 * (bot.c bot_weapons). BOTPICK=a,b,c: the character each player's cursor takes
 * (0 Maki, 1 Haggar, 2 Carlos; -1 the default). BOTTHROW=n: the players (bit k) who throw
 * what they hold instead of kneeing it. PCCOUNT=1: at the end, how often each
 * FF2 address the engine traces (eng_trace) was reached (PCCOUNT=2: by address and A's low
 * byte, e.g. $80:F783's reaction). MISSCHECK=1: every part build_objects would draw looked up
 * in the converted frames (assets.c), the missing keys listed. P3JOIN=n: player 3 (the bot) joins the running game at
 * boot frame n (a coin and start 3, its select in the HUD panel). BOTPASSIVE=n:
 * the players (bit k) whose buttons stay released. KILL=boot:mask (a check): at that boot
 * frame those players' lives 0 and health 1 (their next hit ends the game for them);
 * TIMEOUT=boot:mask (a check): at that boot frame those players' lives 0 and the clock run
 * out at the next game step (time 0, its frame count 1: FF2's time out, $82:BF29);
 * DEMO_OUT=file DEMO_STEPS=n: the pads of the game's first n steps and a digest of the state
 * after them (world_digest), for the attract's demo (tools/convert/build_demo.py).
 * PADS_OUT=file: the bot's pads at each game step they or the area change ("step, area, pads 1-3"),
 * for tools/bot/jitter_check.py (the stick's reversals); the game is not changed.
 * BOTCONT=mask[:boot]: the players the bot pays continues for (default 7), from that
 * boot frame on (none before it). FF2_RULES=1 (a check, not the arcade's rules): FF2's
 * lives (+A2 = 4) and its own extends, the shell's extends off: with two
 * players the game is FF2's own, so its HASH lines equal the run without
 * ARCADE. Checks, off by default: KEEPLIVES=mask: those players' lives kept at 1 or more
 * before each game step (a lone bot loses a life and plays on where it fell, no continue
 * restarting the area); BONUSCHEAT=k: as tools/capture/bonus_cheat.lua, with player k (1-3)
 * credited: 60 steps into the car stage (area 6) every car object's health 0 and +71 that
 * player, 300 steps into bonus 2 (area 11) the count left ($D8D9) 1; BONUSLOG=1: in the
 * bonus stages, each player's bonus as it changes and the bonus controller's choice (+9E the
 * player counted down to, +A1 the message's column, +9F/+A0 the message); BOTMASK_AT=boot:mask:
 * from that boot frame the bot plays only those players (the others stand, and are not
 * joined again once out). OCC=file: every game step a line of the step, the boot frame, the area,
 * the loop phase, the wave and enemy script cursors, $D73A, $D73B, $D73D, the players and each
 * active slot's type (the boss's as type:health), then World.m4_extra (the running wave's extra entries spawned),
 * for the pool's occupancy (milestone 4).
 * usage: bot_host [frames]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "assets.h"
#include "../../game/sandbox/start_state.h"
#if __has_include("later_assets.h")   /* tools/convert/build_later_areas.py: compile with HOST_CFLAGS=<assets>/later_assets.c */
#include "later_assets.h"
#define HAVE_LATER 1
#else
#define FRAMES2 0
#endif
#include "../../game/ai/engine.h"
#include "../../game/engine/frame.h"
#include "../../game/engine/glue.h"
#include "../../game/engine/level.h"
#include "../../game/engine/area.h"
#include "../../game/engine/physics.h"
#include "../../game/engine/react.h"
#include "../../game/engine/slots.h"
#include "../../game/engine/scenery.h"
#include "../../game/engine/car.h"
#include "../../game/player/player.h"
#include "../../game/sandbox/bot.h"
#include "../../game/arcade/shell.h"
#include "../../game/arcade/shell_engine.h"

extern short bot_reach, bot_press, bot_hit, bot_offline, bot_jump, bot_special, bot_food;
#ifndef FF2_FLAT_DATA
/* -UFF2_FLAT_DATA (HOST_CFLAGS): data reads from rom/ff2.sfc, and every
 * read outside the banks the CPS-1 build carries is counted and listed */
static unsigned char *rom;
static long rom_size;
static unsigned long bank_reads[256];
static int listed;
uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    unsigned bank = (addr >> 16) & 0xFF;
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) { fprintf(stderr, "data read outside ROM: %06x\n", (unsigned)addr); exit(2); }
    if (bank < 0x82 || bank > 0x85) {
        if (!bank_reads[bank]++ || listed < 40) { listed++; printf("data read outside the carried banks: $%06x\n", (unsigned)addr); }
    }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }
static void rom_load(void)
{
    FILE *f = fopen("rom/ff2.sfc", "rb");
    if (!f) { fprintf(stderr, "rom/ff2.sfc\n"); exit(1); }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc((size_t)rom_size);
    if (fread(rom, 1, (size_t)rom_size, f) != (size_t)rom_size) exit(1);
    fclose(f);
}
#endif
static PlayerObj players[3];
static Enemy enemies[14];
static Body bodies[14];
static World world;
static PhysWorld phys;
static PhysCellCache cell_cache;   /* phys.cell_cache */
static Pad pads[3];
static unsigned long prev_in;
static int np = 2;                     /* players: 2, or 3 (PLAYERS=3) */
static int arcade;                     /* ARCADE=1: through the coin-op shell */
static Shell sh;
static ShellGame sg;
static ShellEngine se;

void eng_sound(uint8_t id) { (void)id; }
void eng_score_hud(PlayerObj *p) { (void)p; }
void eng_lives_hud(PlayerObj *p) { (void)p; }
void phys_offscreen_block(uint16_t o) { (void)o; }
static int stub_calls;
uint8_t eng_object_flags(uint16_t b) { (void)b; stub_calls++; return 0; }
uint8_t eng_object_type(uint16_t b) { (void)b; stub_calls++; return 0; }
uint16_t eng_object_x(uint16_t b) { (void)b; stub_calls++; return 0; }
uint16_t eng_object_y(uint16_t b) { (void)b; stub_calls++; return 0; }
void eng_hit_area(uint8_t f, uint16_t x, uint16_t w) { (void)f; (void)x; (void)w; stub_calls++; }
void eng_object_event(uint16_t b, uint16_t s) { (void)b; (void)s; stub_calls++; }
static int gfx_misses;
uint8_t eng_gfx_alloc(uint16_t key, uint8_t key_hi, uint16_t who)
{
    unsigned long a = ((unsigned long)key_hi << 16) | key;
    int lo = 0, hi = GFX_KEYS - 1;
    (void)who;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        if (gfx_keys[mid] == a) return (uint8_t)mid;
        if (gfx_keys[mid] < a) lo = mid + 1; else hi = mid - 1;
    }
#ifdef HAVE_LATER
    for (lo = 0; lo < GFX_KEYS2; lo++) if (gfx_keys2[lo] == a) return (uint8_t)(GFX_KEYS + lo);
#endif
    gfx_misses++;
    return 0xFF;
}
void eng_gfx_free(uint8_t set) { (void)set; }
/* BGCOPY=1: every background block copy ($80:A340) as a line "bgcopy <area> <src x> <src y>
 * <dst x> <dst y> <width> <rows> <keep> <layer> <game step>" (tools/convert/build_bg_patches.py) */
static long bg_step;
static int miss_on;
static long copy_miss_total;
void eng_bg_copy(const BgCopy *c)
{
    if (getenv("BGCOPY"))
        printf("bgcopy %d %d %d %d %d %d %d %d %d %ld\n", world.adc6, c->src_x, c->src_y, c->dst_x, c->dst_y,
               c->width, c->rows, c->keep, c->layer, bg_step);
#ifdef HAVE_LATER
    if (miss_on && world.adc6 >= LATER_FIRST && world.adc6 < LATER_FIRST + LATER_AREAS) {   /* MISSCHECK: a copy later.c has no entry for */
        const LaterArea *la = &later_areas[world.adc6 - LATER_FIRST];
        int j;
        for (j = 0; j < la->ncopies; j++) {
            const LaterCopy *p = &la->copies[j];
            if (p->dst_x == c->dst_x && p->dst_y == c->dst_y && p->src_x == c->src_x && p->src_y == c->src_y &&
                p->width == c->width && p->rows == c->rows && p->layer == c->layer) break;
        }
        if (j == la->ncopies && copy_miss_total++ < 20)
            printf("MISSING copy area %d %d %d %d %d %d %d keep %d layer %d (step %ld)\n", world.adc6, c->src_x, c->src_y,
                   c->dst_x, c->dst_y, c->width, c->rows, c->keep, c->layer, bg_step);
    }
#endif
}
/* PALCOPY=1: every palette copy of the palette objects (types $25, $26) as a line "palcopy <area>
 * <source> <destination> <bytes> <camera x> <game step>" (hex addresses) */
void eng_palette_copy(uint16_t src, uint16_t dst, uint16_t len)
{
    if (getenv("PALCOPY"))
        printf("palcopy %d %04x %04x %d %d %ld\n", world.adc6, src, dst, len, world.cam_x, bg_step);
}
static uint8_t blk(uint16_t i) { return i < sizeof area_maps.blocks ? area_maps.blocks[i] : 0xFF; }
/* cells as game/sandbox/main.c: the area's, with a patch table */
#define CELL_PATCHES 64
static uint16_t patch_at[CELL_PATCHES], patch_val[CELL_PATCHES];
static int n_patches;
static const unsigned char *cells;
static unsigned short cells_len;
/* CELLS_FROM=<area>:<FF2 work-RAM dump>[,...]: an area no asset folder covers takes its collision
 * cells ($7E:E000, 8 KB) from a dump of FF2 in that area (logic runs of the later stages) */
static unsigned char *dump_cells[32];
static const unsigned char *cells_from(int area)
{
    static int loaded;
    if (!loaded && getenv("CELLS_FROM")) {
        char spec[4096], *t, *next;
        loaded = 1;
        snprintf(spec, sizeof spec, "%s", getenv("CELLS_FROM"));
        for (t = spec; t; t = next) {
            char *c;
            FILE *f;
            int a;
            next = strchr(t, ',');
            if (next) *next++ = 0;
            if (!(c = strchr(t, ':'))) continue;
            *c = 0; a = atoi(t);
            if (a < 0 || a >= 32 || !(f = fopen(c + 1, "rb"))) { fprintf(stderr, "CELLS_FROM: %s\n", c + 1); continue; }
            dump_cells[a] = malloc(0x2000);
            if (fseek(f, 0xE000, SEEK_SET) || fread(dump_cells[a], 1, 0x2000, f) != 0x2000) { free(dump_cells[a]); dump_cells[a] = 0; }
            fclose(f);
        }
    }
    return area >= 0 && area < 32 ? dump_cells[area] : 0;
}
static uint16_t cell(uint16_t o)
{
    int i;
    for (i = 0; i < n_patches; i++) if (patch_at[i] == o) return patch_val[i];
    if ((unsigned long)o + 1 >= cells_len) return 0;
    return (uint16_t)(cells[o] | (cells[o + 1] << 8));
}
static void cell_set(uint16_t o, uint16_t v)
{
    int i;
    for (i = 0; i < n_patches && patch_at[i] != o; i++) ;
    if (i == CELL_PATCHES) return;
    if (i == n_patches) n_patches++;
    patch_at[i] = o; patch_val[i] = v;
}
static int area_loads;
/* MISSCHECK=1: each game step, every part build_objects would draw (players, enemies; held
 * objects whatever their +34 bit 7) looked up in the converted frames; the keys not found are
 * listed once each with the object and the step, and counted */
static unsigned long *miss_sorted, miss_n, miss_seen[256];
static int miss_kinds;
static long miss_total;
static int key_cmp(const void *a, const void *b)
{
    unsigned long x = *(const unsigned long *)a, y = *(const unsigned long *)b;
    return x < y ? -1 : x > y;
}
/* MISSCHECK also checks the palette ids drawn (+5B, the overlay's +63) against the area's map (main.c
 * cur_pal_map): a player's main sprite in its own +2D takes its own palette */
static long pal_miss_total;
static int pal_miss_kinds;
static uint16_t pal_miss_seen[64];
static const unsigned char *area_pal_map(void)
{
#ifdef HAVE_LATER
    if (world.adc6 >= LATER_FIRST && world.adc6 < LATER_FIRST + LATER_AREAS) return later_areas[world.adc6 - LATER_FIRST].pal_map;
#endif
    return pal_map;
}
static void pal_check(uint8_t id, long f, uint16_t base)
{
    int i;
    uint16_t k = (uint16_t)(world.adc6 << 8 | id);
    if (area_pal_map()[id] != 0xFF) return;
#ifdef HAVE_LATER
    if (id <= 0x48 && ((world.adc6 >= LATER_FIRST && world.adc6 < LATER_FIRST + LATER_AREAS) ||
                       world.lv.loop_phase == AREA_ENDING)) return;   /* the sandbox's cache (later_pal_slot: the ending too) */
#endif
    pal_miss_total++;
    for (i = 0; i < pal_miss_kinds; i++) if (pal_miss_seen[i] == k) return;
    if (pal_miss_kinds < 64) pal_miss_seen[pal_miss_kinds++] = k;
    printf("f%ld MISSING palette id %02x in area %d (object $%04x)\n", f, id, world.adc6, base);
}
static void miss_key(unsigned long key, long f, uint16_t base, uint8_t state, uint8_t sub, uint8_t chr)
{
    unsigned long i;
    if (bsearch(&key, miss_sorted, miss_n, sizeof key, key_cmp)) return;
    miss_total++;
    for (i = 0; i < (unsigned long)miss_kinds; i++) if (miss_seen[i] == key) return;
    if (miss_kinds < 256) miss_seen[miss_kinds++] = key;
    printf("f%ld MISSING frame key %08lx (object $%04x state %02x/%02x chr %d)\n", f, key, base, state, sub, chr);
}
#define MISS_PARTS(O, HELD)                                                                                    \
    do {                                                                                                       \
        uint8_t af_ = (uint8_t)(O->an.flags & O->f34);                                                         \
        if (!(O->flags & 0x80)) break;                                                                         \
        if (!(HELD) && ((O->flags & 0x40) || (O->f34 & 0x80))) break;                                          \
        if (af_ & 2) miss_key(((unsigned long)(unsigned short)((O->ov_pal << 8) | O->ov_entry_bank) << 16) | O->ov_entry, f, O->base, O->state, O->sub, CHR); \
        if (af_ & 1) miss_key(((unsigned long)(unsigned short)((O->f2c << 8) | O->an.frame_bank) << 16) | O->an.frame, f, O->base, O->state, O->sub, CHR); \
        if (af_ & 2) pal_check(O->ov_prio, f, O->base);                                                      \
        if ((af_ & 1) && (CHR < 0 || O->f5b != O->f2d)) pal_check(O->f5b, f, O->base);                       \
        if ((af_ & 1) && CHR < 0) pal_check(O->f2d, f, O->base);                                             \
    } while (0)
static int miss_held(uint16_t base, int np)
{
    int k;
    for (k = 0; k < np; k++) {
        const PlayerObj *p = &players[k];
        if (p->holding == base && (p->flags & 0xC0) == 0x80 && !(p->f34 & 0x80)) return 1;
    }
    for (k = 0; k < 14; k++) {
        const Enemy *e = &enemies[k];
        if (e->held_by == base && (e->flags & 0xC0) == 0x80 && !(e->f34 & 0x80)) return 1;
    }
    return 0;
}
/* the types FF2 never links into its draw list (game/sandbox/main.c never_linked): $20-$34, $3A, $3B, $3D */
static const unsigned char miss_never_linked[8] = { 0, 0, 0, 0, 0xFF, 0xFF, 0x1F, 0x2C };
static void miss_check(long f, int np)
{
    int k;
    for (k = 0; k < np; k++) {
        const PlayerObj *O = &players[k];
#define CHR O->chr
        if (O->base) MISS_PARTS(O, miss_held(O->base, np));
#undef CHR
    }
    for (k = 0; k < 14; k++) {
        const Enemy *O = &enemies[k];
        unsigned t_ = O->type & 63u;
        if (miss_never_linked[t_ >> 3] & (1u << (t_ & 7))) continue;   /* never drawn (build_objects passes them over) */
#define CHR -1
        MISS_PARTS(O, miss_held(O->base, np));
#undef CHR
    }
}
/* LINKCHECK=1: each game step, every enemy slot build_objects would draw (main or overlay bits) whose type
 * FF2's per-frame routine never links into its draw list ($82:E29B is unreachable from the type's +02
 * entry: $20-$34, $3A, $3B, $3D); FF2 never draws them. Printed once per type with the step, counted;
 * $3D (the breakable wall) is left out by build_objects' unwall pass and counted apart */
static int link_on;
static long link_total, link_walls;
static unsigned char link_seen[64];
static void link_check(long f)
{
    int k;
    for (k = 0; k < 14; k++) {
        const Enemy *O = &enemies[k];
        uint8_t t = O->type, af = (uint8_t)(O->an.flags & O->f34);
        if (!(O->flags & 0x80) || (O->flags & 0x40) || (O->f34 & 0x80) || !(af & 3)) continue;
        if (!((t >= 0x20 && t <= 0x34) || t == 0x3A || t == 0x3B || t == 0x3D)) continue;
        if (t == 0x3D) link_walls++;
        else link_total++;
        if (link_seen[t & 63]) continue;
        link_seen[t & 63] = 1;
        printf("f%ld UNLINKED type %02x drawn (slot %d frame %02x:%04x bits %x x %u y %u) in area %d\n", f, t, k,
               O->an.frame_bank, O->an.frame, af, O->x, O->y, world.adc6);
    }
}
/* PCCOUNT=1: how often each FF2 address the engine traces was reached (printed at the end) */
static int pc_count_on, pc_n;
static uint32_t pc_seen[512];
static long pc_hits[512];
static void trace(uint32_t pc, uint16_t a)
{
    if (pc_count_on) {
        int k;
        uint32_t key = pc_count_on == 2 ? pc | (uint32_t)(a & 0xFF) << 24 : pc;   /* PCCOUNT=2: by address and A's low byte */
        for (k = 0; k < pc_n && pc_seen[k] != key; k++) ;
        if (k == pc_n && pc_n < 512) pc_seen[pc_n++] = key;
        if (k < 512) pc_hits[k]++;
    }
    if (pc == 0x80A56F) area_loads++;
    else if (pc == 0x80A620) {
        n_patches = 0;
        if (world.adc6 < STAGE_AREAS) { cells = stage_areas[world.adc6].cells; cells_len = stage_areas[world.adc6].cells_len; }
#ifdef HAVE_LATER
        else if (world.adc6 >= LATER_FIRST && world.adc6 < LATER_FIRST + LATER_AREAS) {
            const LaterArea *la = &later_areas[world.adc6 - LATER_FIRST];
            static unsigned char later_cells[0x2002];       /* the area's 16-byte blocks laid out */
            unsigned o;
            cells_len = la->s.cells_len;
            for (o = 0; o < cells_len && o < sizeof later_cells; o++)
                later_cells[o] = later_cell_blk[((unsigned)la->cells_bix[o >> 4] << 4) | (o & 15)];
            cells = later_cells;
        }
#endif
        else cells_len = 0;
        if (!cells_len && cells_from(world.adc6)) { cells = cells_from(world.adc6); cells_len = 0x2000; }
    }
}

static void game_init(int start_area_n)
{
    int i;
    memset(&world, 0, sizeof world);
    memset(&phys, 0, sizeof phys);
    for (i = 0; i < 2; i++) {
        const StartPlayer *m = &start_player[i];
        PlayerObj *p = &players[i];
        memset(p, 0, sizeof *p);
        p->base = (uint16_t)(0x1000 + i * 0xB8);
        p->chr = m->chr;
        p->index = (uint8_t)i;
        p->fab = 4;
        p->extend_at = m->extend_at;
        p->btn_attack = m->btn_attack;
        p->btn_jump = m->btn_jump;
        p->btn_third = m->btn_third;
        world.players[i] = p;
    }
    if (np == 3 || arcade) {           /* as game/sandbox/main.c's third slot */
        PlayerObj *p = &players[2];
        memset(p, 0, sizeof *p);
        p->base = P3_BASE;
        p->chr = (uint8_t)(getenv("P3_CHR") ? atoi(getenv("P3_CHR")) : 0);
        p->index = 2;
        p->fab = 4;
        p->extend_at = players[0].extend_at;
        p->btn_attack = players[0].btn_attack; p->btn_jump = players[0].btn_jump; p->btn_third = players[0].btn_third;
        world.players[2] = p;
        world.player_count = arcade ? 2 : 3;
    }
    if (arcade) {                      /* the shell's picks: characters, who is in (+AB 4) and who is out (0) */
        for (i = 0; i < 3; i++) {
            players[i].chr = sg.chr[i];
            players[i].fab = (uint8_t)(sg.joined[i] ? 4 : 0);
        }
        if (sg.joined[2]) world.player_count = 3;
    }
    for (i = 0; i < 14; i++) {
        memset(&enemies[i], 0, sizeof enemies[i]);
        enemies[i].base = (uint16_t)(0x1170 + i * 0xB7);
        world.enemies[i] = &enemies[i];
    }
    phys.block = blk; phys.cell = cell; phys.cell_set = cell_set; phys.bodies = bodies; phys.body_count = 14;
    phys.blocks = area_maps.blocks; phys.blocks_len = sizeof area_maps.blocks;   /* as the sandbox (blk() unused then) */
    phys.screen_w = 256;
    phys.cell_cache = &cell_cache; physics_cells_changed(&phys);   /* the cells by square (cell_collide) */
    world.phys = &phys;
    world.seed = START_SEED;
    world.level_base = START_LEVEL_BASE;
    world.options = START_OPTIONS;                             /* the options' difficulty (the ending's scenes) */
    world.lv.add1 = START_LEVEL_ADD1;
    world.adc6 = (uint8_t)start_area_n;
    anim_serial = START_ANIM_SERIAL;
    eng_trace = trace;
}

static void read_pads(unsigned long in)
{
    unsigned long now_new = in & ~prev_in;
    int i;
    prev_in = in;
    for (i = 0; i < np; i++) {
        unsigned short b = (unsigned short)((in >> (i * 8)) & 0xFF);
        unsigned short nb = (unsigned short)((now_new >> (i * 8)) & 0xFF);
        PlayerObj *p = &players[i];
        unsigned short held = 0, pressed = 0;
        if (b & 0x01) held |= 0x0100;
        if (b & 0x02) held |= 0x0200;
        if (b & 0x04) held |= 0x0400;
        if (b & 0x08) held |= 0x0800;
        if (b & 0x10) held |= p->btn_attack;
        if (b & 0x20) held |= p->btn_jump;
        if (nb & 0x10) pressed |= p->btn_attack;
        if (nb & 0x20) pressed |= p->btn_jump;
        if ((nb & 0x40) && p->btn_third) pressed |= p->btn_third;
        pads[i].held = held;
        pads[i].now = pressed;
        pads[i].pressed = pressed;
    }
}

static unsigned long fnv(unsigned long h, const void *p, size_t n)
{
    const unsigned char *b = p;
    while (n--) h = (h ^ *b++) * 16777619UL & 0xFFFFFFFFUL;
    return h;
}

/* fnv over n objects of sz bytes, each Anim's fbox / fatt (at offset an) taken as 0: C-only values derived from the
 * frame, kept in what was alignment padding, so the hash stays that of the FF2 state */
static unsigned long fnv_objs(unsigned long h, const void *p, size_t n, size_t sz, size_t an)
{
    const unsigned char *b = p;
    size_t i, k, o1 = an + offsetof(Anim, fbox), o2 = an + offsetof(Anim, fatt);
    for (i = 0; i < n; i++)
        for (k = 0; k < sz; k++, b++) h = (h ^ (k == o1 || k == o2 ? 0 : *b)) * 16777619UL & 0xFFFFFFFFUL;
    return h;
}

static void print_enemies(void)
{
    int i;
    for (i = 0; i < 14; i++) {
        const Enemy *e = &enemies[i];
        if (!(e->flags & 0x80)) continue;
        printf(" [%d %02x/%04x f%02x s%02x/%02x fc%u x%u y%u h%u hp%u", i, e->type, e->desc, e->flags, e->state, e->sub, e->facing, e->x, e->y, e->height, e->health);
        if (e->held_by) printf(" heldby%04x", e->held_by);
        printf("]");
    }
}

/* ARCADE=1: shell frames from the boot until one in which a game step runs
 * (the attract, the select, the game's start frame, frames where nobody is
 * in play); 0 when the game is over */
static long boot;
static uint8_t dsw[3];
static uint8_t shell_state[3];
static int arcade_np;                  /* PLAYERS: the players the bot starts */
static long p3join;
static long kill_at;                   /* KILL=boot:mask (a check): those players' lives 0 and health 1 at that boot frame */
static int kill_mask;
static long timeout_at;                /* TIMEOUT=boot:mask (a check): those players' lives 0, the clock out at the next step */
static int timeout_mask;
/* the area as a continue in place finds and leaves it */
static void in_place_log(const char *what)
{
    int k;
    printf("boot %ld: %s: area %d phase %d cam %u,%u prog %u/%u sec %u scr %04x en %04x wave %04x time %02x", boot - 1, what,
           world.adc6, world.lv.loop_phase, world.cam_x, world.cam_y, world.lv.progress, world.lv.section_end, world.section,
           world.lv.scenery, world.lv.enemies, world.lv.wave, world.lv.time);
    for (k = 0; k < world_players(&world); k++)
        printf(" | P%d fab %u x%u y%u hp%u L%u", k + 1, players[k].fab, players[k].x, players[k].y, players[k].health, players[k].lives);
    for (k = 0; k < 14; k++)
        if (world.enemies[k]->flags & 0x80)
            printf(" [%d %02x x%u y%u hp%u]", k, world.enemies[k]->type, world.enemies[k]->x, world.enemies[k]->y, world.enemies[k]->health);
    printf("\n");
}
static int keep_lives;                 /* KEEPLIVES=mask (a check) */
static long mask_at;                   /* BOTMASK_AT=boot:mask: the players the bot plays from that boot frame */
static int mask_then;
static int bonus_cheat;                /* BONUSCHEAT=k (a check): player k credited */
static int bonus_log;                  /* BONUSLOG=1 */
/* BONUSCHEAT, BONUSLOG: before / after each game step */
static long bonus_t;
static int bonus_area = -1;
static void bonus_checks_before(void)
{
    int i;
    if (keep_lives)
        for (i = 0; i < 3; i++)
            if ((keep_lives & (1 << i)) && players[i].fab == 5 && !players[i].lives) players[i].lives = 1;
    if (world.adc6 != bonus_area) { bonus_area = world.adc6; bonus_t = 0; }
    bonus_t++;
    if (!bonus_cheat) return;
    if (world.adc6 == 6 && bonus_t == 60) {
        static const uint16_t base[3] = { P1_BASE, P2_BASE, P3_BASE };
        for (i = 0; i < 14; i++)
            if ((enemies[i].flags & 0x80) && enemies[i].desc == CAR_DESC) { enemies[i].health = 0; enemies[i].hit_by = base[bonus_cheat - 1]; }
        printf("BONUSCHEAT car objects at health 0, credited to P%d\n", bonus_cheat);
    }
    if (world.adc6 == 11 && bonus_t == 300 && world.lv.bonus_flags > 1) { world.lv.bonus_flags = 1; printf("BONUSCHEAT bonus 2's count left 1\n"); }
}
static void bonus_checks_after(long f)
{
    static uint8_t was[10], was3[3], ctl[4];
    const uint8_t *t = world.lv.bonus_tally;
    int i;
    if (!bonus_log || world.lv.area_kind != 4) return;
    if (memcmp(was, t, 6) || memcmp(was3, world.p3_bonus, 3)) {
        printf("f%ld BONUS P1 %02x%02x%02x P2 %02x%02x%02x P3 %02x%02x%02x\n", f, t[2], t[1], t[0], t[5], t[4], t[3],
               world.p3_bonus[2], world.p3_bonus[1], world.p3_bonus[0]);
        memcpy(was, t, 6); memcpy(was3, world.p3_bonus, 3);
    }
    for (i = 0; i < 14; i++) {
        const Enemy *e = &enemies[i];
        if (!(e->flags & 0x80) || e->type != 0x10 || (e->f04 != 0 && e->f04 != 4) || !e->f9f) continue;
        if (ctl[0] != e->f9e || ctl[1] != e->fa1 || ctl[2] != e->f9f || ctl[3] != e->fa0) {
            printf("f%ld BONUS choice +9E %d (count-down to P%d) message $%02x%02x column $%02x position $%02x\n", f, e->f9e, e->f9e, e->fa0, e->f9f, e->fa1, e->fa2);
            ctl[0] = e->f9e; ctl[1] = e->fa1; ctl[2] = e->f9f; ctl[3] = e->fa0;
        }
    }
}
static FILE *occ_out;                  /* OCC=file: per game step the area, the script cursors, $D73A / $D73B, the boss
                                          * ($D73D) and every active slot's type (the boss's with its health) */
static FILE *demo_out;                 /* DEMO_OUT=file DEMO_STEPS=n: the pads of the first n game steps (the attract's demo) */
static long demo_steps;
static FILE *pads_out;                 /* PADS_OUT=file: the bot's pads and the area at each change */
static long cont_at;                   /* BOTCONT=mask:boot: the bot's continues for mask from that boot frame */
static int cont_mask;
static int passive;                    /* BOTPASSIVE=n: players (bit k) the bot walks but never lets press a button */                    /* P3JOIN=n: player 3 joins the running game at boot frame n */
/* a game's end (the continue screen's GAME OVER done, or the ending): the players' initials
 * (the bot's), the table, then 600 frames of the attract; 0 (the run ends) */
static int game_end(void)
{
    ShellInput in;
    ShellEngineState es;
    int k;
    long until;
    printf("boot %ld: %s (shell mode %d)\n", boot - 1, world.lv.loop_result == 4 ? "the ending done" : "GAME OVER (the shell)", sh.mode);
    sg.over = 0;
    world.lv.loop_result = 0;
    if (sh.mode == SHM_ENTRY) {
        for (k = 0; k < 3; k++)
            if (shell_entry_row(&sh, k) >= 0) printf("boot %ld: P%d enters the table at %d\n", boot - 1, k + 1, shell_entry_row(&sh, k) + 1);
        while (sh.mode == SHM_ENTRY) {
            memset(&in, 0, sizeof in);
            memcpy(in.dsw, dsw, 3);
            bot_shell_input(&in, &sh, (unsigned long)boot, 3);
            shell_game_state(&sg, &es);
            shell_frame(&sh, &in, &es, &se);
            boot++;
        }
        printf("boot %ld: initials done (clock %d)\n", boot - 1, sh.entry_count);
    }
    for (k = 0; k < SHELL_TABLE; k++)
        printf("  table %d %07lx %c%c%c character %d set %d\n", k + 1, (unsigned long)shell_table_score(&sh, k), shell_letter(sh.table.row[k].name[0]),
               shell_letter(sh.table.row[k].name[1]), shell_letter(sh.table.row[k].name[2]), sh.table.row[k].look >> 4, sh.table.row[k].look & 15);
    until = boot + 600;
    while (boot < until && sh.mode == SHM_ATTRACT) {   /* the bot puts no coin in after the boot: the attract stays */
        memset(&in, 0, sizeof in);
        memcpy(in.dsw, dsw, 3);
        shell_game_state(&sg, &es);
        shell_frame(&sh, &in, &es, &se);
        boot++;
    }
    printf("boot %ld: %s\n", boot - 1, sh.mode == SHM_ATTRACT ? "600 frames of the attract: the run ends" : "the attract left");
    return 0;
}

static int arcade_frames(int start_n, unsigned char *lives, unsigned char *alive, uint16_t *hp_was)
{
    static int running;
    int k;
    for (;;) {
        ShellInput in;
        ShellEngineState es;
        memset(&in, 0, sizeof in);
        memcpy(in.dsw, dsw, 3);
        if (p3join && boot == p3join) { bot_mask |= 4; printf("boot %ld: player 3 to join\n", boot); }
        if (cont_at && boot == cont_at) bot_cont_mask = (unsigned char)cont_mask;
        if (mask_at && boot == mask_at) { bot_mask = (unsigned char)mask_then; printf("boot %ld: the bot plays players %x\n", boot, mask_then); }
        if (kill_at && boot == kill_at) {               /* KILL=boot:mask: their last life, next hit ends it */
            for (k = 0; k < 3; k++)
                if ((kill_mask & (1 << k)) && players[k].fab >= 3) { players[k].lives = 0; players[k].health = 1; }
            printf("boot %ld: players %x on their last life with 1 health\n", boot, kill_mask);
        }
        if (timeout_at && boot == timeout_at) {         /* TIMEOUT=boot:mask: their last life, the clock out */
            for (k = 0; k < 3; k++)
                if ((timeout_mask & (1 << k)) && players[k].fab >= 3) players[k].lives = 0;
            world.lv.time = 0;
            world.lv.time_frames = 1;
            printf("boot %ld: players %x on their last life, the clock out\n", boot, timeout_mask);
        }
        bot_shell_input(&in, &sh, (unsigned long)boot, p3join ? 3 : arcade_np);
        shell_game_state(&sg, &es);
        shell_frame(&sh, &in, &es, &se);
        boot++;
        for (k = 0; k < 3; k++)
            if (sh.p[k].state != shell_state[k]) {
                static const char *const names[] = { "idle", "select", "playing", "continue", "game over" };
                printf("boot %ld: P%d %s (chr %d variant %d, credits %d)\n", boot - 1, k + 1, names[sh.p[k].state],
                       sh.p[k].character, sh.p[k].variant, sh.credits);
                shell_state[k] = sh.p[k].state;
            }
        if (sg.over) { running = 0; return game_end(); }
        if (sg.start) {
            game_init(start_n);
            if (!sg.ff2_rules) shell_game_difficulty(&sh, &world);   /* the DIP's (FF2_RULES: the snapshot's, FF2's game) */
            area_start(&world);
            if (world.lv.area_kind != 1) for (k = 0; k < 3; k++) players[k].health = players[k].health_max;
            shell_game_started(&sg);
            np = world_players(&world);
            for (k = 0; k < np; k++) { lives[k] = players[k].lives; alive[k] = players[k].fab >= 3; hp_was[k] = players[k].health; }
            printf("boot %ld: game start, %d slots\n", boot - 1, np);
            running = 1;
            continue;                                   /* the start frame (the sandbox's game_start frame) */
        }
        if (!running) continue;
        {
            int was_off = sg.cs == CS_OFF;
            shell_game_frame(&sg, &sh);
            if (was_off && sg.in_place) in_place_log("continue in place, the screen over");
        }
        np = world_players(&world);
        if (sg.cs != CS_OFF) {                          /* the continue screen: no game step */
            static const char *const cs_names[] = { "off", "build", "count", "picked", "grey", "GAME OVER", "fade-out" };
            int was = sg.cs, now;
            if (sh.mode == SHM_SELECT) {                /* a new game's Start during its GAME OVER (as the sandbox) */
                printf("boot %ld: continue screen left for the select\n", boot - 1);
                sg.cs = CS_OFF;
                running = 0;
                continue;
            }
            {
                int in_place = sg.in_place;
                now = shell_screen_frame(&sg, &sh);
                if (now != was) printf("boot %ld: continue screen %s (shown %x)\n", boot - 1, cs_names[now], sg.cs_shown);
                if (in_place && now == CS_OFF) in_place_log("continue in place, back in");
            }
            if (sg.over) { running = 0; return game_end(); }
            continue;
        }
        if (shell_game_runs(&sg)) return 1;
    }
}

int main(int argc, char **argv)
{
    long n = argc > 1 ? atol(argv[1]) : 3600, f;
    int log_every = getenv("LOG") ? atoi(getenv("LOG")) : 120;
    pc_count_on = getenv("PCCOUNT") ? atoi(getenv("PCCOUNT")) : 0;
    link_on = getenv("LINKCHECK") ? atoi(getenv("LINKCHECK")) : 0;
    if (getenv("MISSCHECK") && atoi(getenv("MISSCHECK"))) {
        miss_on = 1;
        miss_n = atoi(getenv("MISSCHECK")) == 2 ? FRAME_COUNT / 2 : FRAME_COUNT + FRAMES2;   /* 2: half the keys (a check of the check) */
        miss_sorted = malloc(sizeof *miss_sorted * (FRAME_COUNT + FRAMES2));
        for (miss_kinds = 0; miss_kinds < FRAME_COUNT; miss_kinds++) miss_sorted[miss_kinds] = frames[miss_kinds].key;
#ifdef HAVE_LATER
        for (; miss_kinds < FRAME_COUNT + FRAMES2; miss_kinds++) miss_sorted[miss_kinds] = frames2[miss_kinds - FRAME_COUNT].key;
#endif
        miss_kinds = 0;
        qsort(miss_sorted, miss_n, sizeof *miss_sorted, key_cmp);
    }
    int hash_every = getenv("HASH") ? atoi(getenv("HASH")) : 0;
    int start_n = getenv("START") ? atoi(getenv("START")) : 0;
    long from = getenv("FROM") ? atol(getenv("FROM")) : -1, to = getenv("TO") ? atol(getenv("TO")) : -2;
    int i, phase = -1, adc6 = -1, unported_lines = 0;
    unsigned char was_active[14] = {0}, was_type[14] = {0};
    uint16_t ehp_was[14] = {0};
    uint8_t wpn_was[3] = { 0xFF, 0xFF, 0xFF };
    unsigned char lives[3], alive[3];
    uint16_t hp_was[3];
    unsigned long in = 0;
    if (getenv("REACH")) bot_reach = (short)atoi(getenv("REACH"));
    if (getenv("PRESS")) bot_press = (short)atoi(getenv("PRESS"));
    if (getenv("BHIT")) bot_hit = (short)atoi(getenv("BHIT"));
    if (getenv("BOFF")) bot_offline = (short)atoi(getenv("BOFF"));
    if (getenv("BJUMP")) bot_jump = (short)atoi(getenv("BJUMP"));
    if (getenv("BSPEC")) bot_special = (short)atoi(getenv("BSPEC"));
    if (getenv("BFOOD")) bot_food = (short)atoi(getenv("BFOOD"));
    if (getenv("PLAYERS") && atoi(getenv("PLAYERS")) == 3) np = 3;
    if (getenv("OCC")) occ_out = fopen(getenv("OCC"), "w");
    if (getenv("PADS_OUT") && (pads_out = fopen(getenv("PADS_OUT"), "w")) != 0)
        fprintf(pads_out, "# pads by game step (bot_host PADS_OUT): step, area, pads 1-3, a line at each change\n");
    arcade = getenv("ARCADE") && atoi(getenv("ARCADE"));
    if (getenv("KEEPLIVES")) keep_lives = atoi(getenv("KEEPLIVES"));
    if (getenv("BOTMASK_AT")) sscanf(getenv("BOTMASK_AT"), "%ld:%d", &mask_at, &mask_then);
    if (getenv("BONUSCHEAT")) bonus_cheat = atoi(getenv("BONUSCHEAT")) & 3;
    bonus_log = getenv("BONUSLOG") && atoi(getenv("BONUSLOG"));
#ifndef FF2_FLAT_DATA
    rom_load();
#endif
    if (arcade) {
        PlayerObj *slots[3] = { &players[0], &players[1], &players[2] };
        unsigned a = 0x00, b = 0x00, c = 0x00;
        if (np == 3 || getenv("P3JOIN")) c = 0x10;      /* a third player: C5 On, the 3-player cabinet */
        if (getenv("DSW")) sscanf(getenv("DSW"), "%x,%x,%x", &a, &b, &c);
        dsw[0] = (uint8_t)a; dsw[1] = (uint8_t)b; dsw[2] = (uint8_t)c;
        if (getenv("BOTMASK")) bot_mask = (unsigned char)atoi(getenv("BOTMASK"));
        if (getenv("BOTTHROW")) bot_throw = (unsigned char)atoi(getenv("BOTTHROW"));
        if (getenv("BOTWEAPON")) bot_weapons = (unsigned char)atoi(getenv("BOTWEAPON"));
        if (getenv("BOTPICK")) {                        /* BOTPICK=a,b,c: each player's character (-1: the default) */
            int q[3] = { -1, -1, -1 };
            sscanf(getenv("BOTPICK"), "%d,%d,%d", &q[0], &q[1], &q[2]);
            for (i = 0; i < 3; i++) bot_pick[i] = (signed char)q[i];
        }
        if (getenv("BOTPASSIVE")) passive = atoi(getenv("BOTPASSIVE"));
        if (getenv("P3JOIN")) { p3join = atol(getenv("P3JOIN")); bot_mask &= 3; }
        if (getenv("DEMO_OUT")) {                       /* the attract plays it with the three-player spawns off */
            demo_out = fopen(getenv("DEMO_OUT"), "w"); demo_steps = getenv("DEMO_STEPS") ? atol(getenv("DEMO_STEPS")) : 2400;
            eng_m4_off = 1;
        }
        if (getenv("KILL")) sscanf(getenv("KILL"), "%ld:%d", &kill_at, &kill_mask);
        if (getenv("TIMEOUT")) sscanf(getenv("TIMEOUT"), "%ld:%d", &timeout_at, &timeout_mask);
        if (getenv("BOTCONT")) {                        /* BOTCONT=mask[:boot]: from that boot frame (before it none) */
            int m = 7;
            sscanf(getenv("BOTCONT"), "%d:%ld", &m, &cont_at);
            cont_mask = m;
            bot_cont_mask = cont_at ? 0 : (unsigned char)m;
        }
        shell_init(&sh, dsw);
        shell_game_init(&sg, &world, slots);
        shell_game_engine(&se, &sg);
        sg.ff2_rules = getenv("FF2_RULES") && atoi(getenv("FF2_RULES"));
        arcade_np = np;
    } else {
        game_init(start_n);
        area_start(&world);
        if (world.lv.area_kind != 1) for (i = 0; i < np; i++) players[i].health = players[i].health_max;
    }
    for (i = 0; i < np; i++) { lives[i] = players[i].lives; alive[i] = 1; hp_was[i] = players[i].health; }
    for (f = 0; f < n; f++) {
        int r;
        if (arcade && !arcade_frames(start_n, lives, alive, hp_was)) break;
        in = bot_input(&world, (unsigned long)f) & ((unsigned long)(bot_mask & 1 ? 0xFF : 0) | (bot_mask & 2 ? 0xFF00 : 0) | (bot_mask & 4 ? 0xFF0000UL : 0));
        if (passive) in &= ~((passive & 1 ? 0x70UL : 0) | (passive & 2 ? 0x7000UL : 0) | (passive & 4 ? 0x700000UL : 0));
        if (demo_out && f < demo_steps) {               /* DEMO_OUT: each step's pads, then the digest after the last */
            if (f == 0) {
                fprintf(demo_out, "players");
                for (i = 0; i < 3; i++) fprintf(demo_out, " %d:%d:%d", sg.joined[i] || players[i].fab >= 3, players[i].chr, sg.variant[i]);
                fprintf(demo_out, " lives %d\n", sh.dip.lives);
            }
            fprintf(demo_out, "%06lx\n", in & 0xFFFFFFUL);
        }
        if (pads_out) {                                 /* PADS_OUT: a line when the pads or the area change */
            static unsigned long pads_was = 0xFFFFFFFFUL;
            static int area_was = -1;
            if ((in & 0xFFFFFFUL) != pads_was || world.adc6 != area_was) {
                pads_was = in & 0xFFFFFFUL; area_was = world.adc6;
                fprintf(pads_out, "%ld\t%d\t%lu\t%lu\t%lu\n", f, area_was, pads_was & 0xFF, (pads_was >> 8) & 0xFF, pads_was >> 16);
            }
        }
        read_pads(in);
        frame_player_views(&world);
        player_unported = react_unported = glue_unported = level_unported = 0;
        bg_step = f;
        bonus_checks_before();
        r = game_step(&world, pads);
        bonus_checks_after(f);
        if (miss_on) miss_check(f, np);
        if (link_on) link_check(f);
        if (player_unported || react_unported || glue_unported || level_unported || area_unported) {
            if (unported_lines++ < 20)
                printf("f%ld UNPORTED p%d r%d g%d l%d a%x\n", f, player_unported, react_unported, glue_unported, level_unported, area_unported);
        }
        if (world.lv.loop_phase != phase || world.adc6 != adc6) {
            printf("f%ld phase %d area %d result %d cam %u,%u P1 x%u y%u hp%u lives%x P2 x%u y%u hp%u lives%x", f, world.lv.loop_phase,
                   world.adc6, r, world.cam_x, world.cam_y, players[0].x, players[0].y, players[0].health, players[0].lives,
                   players[1].x, players[1].y, players[1].health, players[1].lives);
            if (np == 3) printf(" P3 x%u y%u hp%u lives%x", players[2].x, players[2].y, players[2].health, players[2].lives);
            printf("\n");
            phase = world.lv.loop_phase; adc6 = world.adc6;
        }
        if (r == 3 && !arcade) { printf("f%ld GAME OVER\n", f); break; }
        if (arcade) np = world_players(&world);
        if (arcade && shell_game_stepped(&sg, &sh)) printf("f%ld boot %ld: the area's end for the continue screen (shown %x)\n", f, boot - 1, sg.cs_shown);
        else if (arcade && sg.over) printf("f%ld boot %ld: the ending done: game over, the attract\n", f, boot - 1);
        else if (world.lv.loop_phase == AREA_STOPPED) { printf("f%ld STOPPED (area_next unported $%04x)\n", f, area_unported); break; }
        for (i = 0; i < np; i++) {
            const PlayerObj *p = &players[i];
            if (p->lives != lives[i]) { printf("f%ld P%d lives %x -> %x (hp %u)\n", f, i + 1, lives[i], p->lives, p->health); lives[i] = p->lives; }
            if (!!(p->flags & 0x80) != alive[i]) { printf("f%ld P%d %s\n", f, i + 1, (p->flags & 0x80) ? "active" : "INACTIVE"); alive[i] = !!(p->flags & 0x80); }
            if (getenv("HP") && p->health != hp_was[i]) {
                const Enemy *a = world_enemy(&world, p->hit_by);
                printf("f%ld P%d hp %u -> %u by %04x type %02x state %02x/%02x, bot mode %d target %d,%d\n", f, i + 1, hp_was[i], p->health,
                       p->hit_by, a ? a->type : 0, a ? a->state : 0, a ? a->sub : 0, bot_view.mode[i], bot_view.tdx[i], bot_view.tdy[i]);
            }
            hp_was[i] = p->health;
            if (getenv("WPN") && p->weapon != wpn_was[i]) {   /* WPN=1: each player's held weapon (+B1) as it changes */
                printf("f%ld P%d weapon %02x -> %02x st%02x/%02x x%u y%u\n", f, i + 1, wpn_was[i], p->weapon, p->state, p->sub, p->x, p->y);
                wpn_was[i] = p->weapon;
            }
        }
        for (i = 0; i < 14; i++) {
            const Enemy *e = &enemies[i];
            int a = !!(e->flags & 0x80);
            if (getenv("EHP") && a && e->health < ehp_was[i] && player_index(e->hit_by) >= 0 && player_index(e->hit_by) < np) {
                const PlayerObj *q = &players[player_index(e->hit_by)];
                printf("f%ld enemy %d type %02x hp %u -> %u by P%d st%02x/%02x dx %d dy %d\n", f, i, e->type, ehp_was[i], e->health,
                       1 + player_index(e->hit_by), q->state, q->sub, (short)(e->x - q->x), (short)(e->y - q->y));
            }
            ehp_was[i] = a ? e->health : 0;
            if (a != was_active[i] || (a && e->type != was_type[i])) {
                if (getenv("EN") || (getenv("WPN") && ((a ? e->type : was_type[i]) == 0x16 || (a ? e->type : was_type[i]) == 0x17)))
                    printf("f%ld enemy %d %s type %02x x%u y%u hp%u\n", f, i, a ? "in" : "out", a ? e->type : was_type[i], e->x, e->y, e->health);
                was_active[i] = (unsigned char)a; was_type[i] = e->type;
            }
        }
        if (occ_out) {                                  /* OCC=file: the enemy pool's occupancy every game step */
            int k;
            fprintf(occ_out, "%ld\t%ld\t%d\t%d\t%04x\t%04x\t%d\t%d\t%04x\t%d\t", f, boot - 1, world.adc6, world.lv.loop_phase,
                    world.lv.wave, world.lv.enemies, world.enemies_active, world.enemies_b, world.boss, np);
            for (i = 0, k = 0; i < 14; i++)
                if (enemies[i].flags & 0x80) {
                    fprintf(occ_out, "%s%02x", k++ ? "," : "", enemies[i].type);
                    if (enemies[i].base == world.boss) fprintf(occ_out, ":%u", enemies[i].health);
                }
            fprintf(occ_out, "\t%d\n", world.m4_extra);
        }
        if ((log_every && f % log_every == 0) || (f >= from && f <= to)) {
            printf("f%ld in%04lx ph%d a%d cam %u,%u prog %u/%u sec %u scr %04x en %04x wave %04x act %u time %02x | P1 x%u y%u st%02x/%02x/%02x fc%u hp%u L%x m%d t%d,%d hold%04x | P2 x%u y%u st%02x/%02x/%02x fc%u hp%u L%x m%d t%d,%d hold%04x |",
                   f, in, world.lv.loop_phase, world.adc6, world.cam_x, world.cam_y, world.lv.progress, world.lv.section_end, world.section,
                   world.lv.scenery, world.lv.enemies, world.lv.wave, world.enemies_active, world.lv.time,
                   players[0].x, players[0].y, players[0].state, players[0].sub, players[0].step, players[0].facing, players[0].health, players[0].lives, bot_view.mode[0], bot_view.tdx[0], bot_view.tdy[0], players[0].holding,
                   players[1].x, players[1].y, players[1].state, players[1].sub, players[1].step, players[1].facing, players[1].health, players[1].lives, bot_view.mode[1], bot_view.tdx[1], bot_view.tdy[1], players[1].holding);
            if (np == 3)
                printf(" P3 x%u y%u st%02x/%02x/%02x fc%u hp%u L%x m%d t%d,%d hold%04x |", players[2].x, players[2].y, players[2].state, players[2].sub,
                       players[2].step, players[2].facing, players[2].health, players[2].lives, bot_view.mode[2], bot_view.tdx[2], bot_view.tdy[2], players[2].holding);
            print_enemies();
            printf("\n");
        }
        if (demo_out && f == demo_steps - 1) { fprintf(demo_out, "digest %08lx\n", (unsigned long)world_digest(&world)); fclose(demo_out); demo_out = 0; }
        if (hash_every && f % hash_every == 0) {
            unsigned long h = 2166136261UL;
            h = fnv_objs(h, players, (size_t)np, sizeof players[0], offsetof(PlayerObj, an)); h = fnv_objs(h, enemies, 14, sizeof enemies[0], offsetof(Enemy, an));
            h = fnv(h, &world, offsetof(World, phys)); h = fnv(h, &world.lv, sizeof world.lv);
            if (np == 3) h = fnv(h, &world.player_count, sizeof world - offsetof(World, player_count));   /* the third player's state */
            printf("hash f%ld %08lx\n", f, h);
        }
    }
#ifndef FF2_FLAT_DATA
    for (i = 0; i < 256; i++) if (bank_reads[i]) printf("reads in bank $%02x: %lu\n", i, bank_reads[i]);
#endif
    printf("end f%ld area %d phase %d; AI object stubs called %d; gfx misses %d; area loads %d\n", f, world.adc6, world.lv.loop_phase, stub_calls, gfx_misses, area_loads);
#ifdef BODY_CHECK
    printf("body check: %lu kept copies compared, %lu differ\n", body_check_n, body_check_bad);
#endif
#ifdef FRAME_CACHE_CHECK
    {
        extern unsigned long frame_cache_n, frame_cache_bad;
        printf("frame cache check: %lu frame fields compared, %lu differ\n", frame_cache_n, frame_cache_bad);
    }
#endif
#ifdef BODY_STALE_CHECK
    printf("body stale check: %lu Body reads, %lu of a stale Body\n", body_stale_checked, body_stale_reads);
#endif
    if (miss_on) printf("missing frame keys: %ld parts, %d keys; palette ids without a palette: %ld parts, %d ids; "
                        "block copies without an entry: %ld\n", miss_total, miss_kinds, pal_miss_total, pal_miss_kinds,
                        copy_miss_total);
    if (link_on) printf("unlinked types drawn: %ld parts (walls left out by unwall: %ld)\n", link_total, link_walls);
    for (i = 0; i < pc_n; i++) printf("pc %06lx a %02lx %ld\n", (unsigned long)(pc_seen[i] & 0xFFFFFF), (unsigned long)(pc_seen[i] >> 24), pc_hits[i]);
    return 0;
}
