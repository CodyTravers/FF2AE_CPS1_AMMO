/*
 * Host smoke test of the sandbox frame loop: start from a FF2 work-RAM dump,
 * run frames with scripted input, print what the objects do.
 * usage: [STEP=1] [FRESH=n] sandbox_host <ff2 rom> <wram dump> [frames]
 * STEP=1 runs FF2's game-mode loop (game_step); FRESH=n (with STEP=1) starts a
 * fresh two-player game at area n through FF2's area start, as the CPS-1
 * sandbox does (collision cells: the dump's); END_AFTER=n sets the area's end
 * flag n frames into each area's play. HASH=n prints a hash of the game state
 * (every object, the world but its pointers, the physics' scalars and bodies,
 * the animation serial) every n frames and at the end, so two builds can be
 * compared over a long run.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/engine/frame.h"
#include "../../game/engine/glue.h"
#include "../../game/engine/level.h"
#include "../../game/engine/area.h"
#include "../../game/engine/physics.h"
#include "../../game/engine/react.h"
#include "../../game/engine/slots.h"
#include "../../game/engine/scenery.h"
#include "../../game/player/player.h"

static unsigned char *rom, wram[131072];
static long rom_size;
uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) { fprintf(stderr, "data read outside ROM: %06x\n", (unsigned)addr); exit(2); }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }
static int sounds, unported_stub;
void eng_sound(uint8_t id) { (void)id; sounds++; }
void eng_score_hud(PlayerObj *p) { (void)p; }
void eng_lives_hud(PlayerObj *p) { (void)p; }
void phys_offscreen_block(uint16_t o) { (void)o; }
uint8_t eng_object_flags(uint16_t b) { (void)b; unported_stub++; return 0; }
uint8_t eng_object_type(uint16_t b) { (void)b; unported_stub++; return 0; }
uint16_t eng_object_x(uint16_t b) { (void)b; unported_stub++; return 0; }
uint16_t eng_object_y(uint16_t b) { (void)b; unported_stub++; return 0; }
void eng_hit_area(uint8_t f, uint16_t x, uint16_t w) { (void)f; (void)x; (void)w; unported_stub++; }
void eng_object_event(uint16_t b, uint16_t s) { (void)b; (void)s; unported_stub++; }
/* graphics sets: the dump's set holding that key ($A721+X reference count,
 * $A722+X key, X = 0-$3C step 4), else 0 */
uint8_t eng_gfx_alloc(uint16_t key, uint8_t key_hi, uint16_t who)
{
    int x;
    (void)who;
    for (x = 0; x <= 0x3C; x += 4)
        if (wram[0xA721 + x] && (unsigned)(wram[0xA722 + x] | (wram[0xA723 + x] << 8)) == key && wram[0xA724 + x] == key_hi)
            return (uint8_t)x;
    return 0;
}
void eng_gfx_free(uint8_t set) { (void)set; }
/* background animators: drawing the copied block needs FF2's stage map in the
 * converted assets (not yet); counted */
static unsigned long bg_copies;
void eng_bg_copy(const BgCopy *c) { (void)c; bg_copies++; }
void eng_palette_copy(uint16_t src, uint16_t dst, uint16_t len) { (void)src; (void)dst; (void)len; }
static int fresh;                    /* FRESH=n: a fresh game from area n's start */
static uint8_t blk(uint16_t i)
{
    if (fresh) return i < sizeof area_maps.blocks ? area_maps.blocks[i] : 0xFF;
    return wram[0xD62D + i];
}
static uint16_t cell(uint16_t o) { return (uint16_t)(wram[0xE000 + o] | (wram[0xE000 + o + 1] << 8)); }
static unsigned w16(unsigned a) { return wram[a] | (wram[a + 1] << 8); }
extern int glue_unported;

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

static unsigned long state_hash(const World *w, const PlayerObj *pl, const Enemy *en, const PhysWorld *pw)
{
    unsigned long h = 2166136261UL;
    h = fnv_objs(h, pl, 2, sizeof *pl, offsetof(PlayerObj, an));
    h = fnv_objs(h, en, 14, sizeof *en, offsetof(Enemy, an));
    h = fnv(h, w, offsetof(World, phys));
    h = fnv(h, &w->lv, sizeof w->lv);
    h = fnv(h, pw, offsetof(PhysWorld, block));
    {   /* the Bodies as the game reads them after the enemy loop: an active solid one (+00 $88) whole, any other its
         * base and flags (game/engine/frame.c keeps only those current there) */
        int k;
        for (k = 0; k < pw->body_count; k++) {
            const Body *b = &pw->bodies[k];
            if ((b->flags & 0x88) == 0x88) h = fnv(h, b, sizeof *b);
            else { h = fnv(h, &b->base, sizeof b->base); h = fnv(h, &b->flags, sizeof b->flags); }
        }
    }
    h = fnv(h, &pw->result, offsetof(PhysWorld, cell_set) - offsetof(PhysWorld, result));
    h = fnv(h, &anim_serial, sizeof anim_serial);
    return h;
}

int main(int argc, char **argv)
{
    static PlayerObj pl[2];
    static Enemy en[14];
    static Body bodies[14];
    World w;
    PhysWorld pw;
    Pad pads[2];
    FILE *f;
    int i, n = argc > 3 ? atoi(argv[3]) : 300, fr, phase = -1;
    int end_after = getenv("END_AFTER") ? atoi(getenv("END_AFTER")) : 0, played = 0;
    int hash_every = getenv("HASH") ? atoi(getenv("HASH")) : 0;
    const char *step = getenv("STEP");   /* STEP=1: FF2's game-mode loop (game_step), area changes included */
    if (argc < 3) { fprintf(stderr, "usage: %s <rom> <wram> [frames]\n", argv[0]); return 1; }
    f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size); if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1; fclose(f);
    f = fopen(argv[2], "rb"); if (!f || fread(wram, 1, sizeof wram, f) != sizeof wram) return 1; fclose(f);
    memset(&w, 0, sizeof w); memset(&pw, 0, sizeof pw);
    for (i = 0; i < 2; i++) { pl[i].base = (uint16_t)(0x1000 + i * 0xB8); slot_load(&pl[i], player_fields, n_player_fields, wram + pl[i].base); w.players[i] = &pl[i]; }
    for (i = 0; i < 14; i++) { en[i].base = (uint16_t)(0x1170 + i * 0xB7); slot_load(&en[i], enemy_fields, n_enemy_fields, wram + en[i].base); w.enemies[i] = &en[i]; }
    for (i = 0; i < 16; i++) {   /* the frame entry's ids, as load_frame sets them, where the frame fields would read it */
        Anim *a = i < 2 ? &pl[i].an : &en[i - 2].an;
        unsigned off = a->frame;
        long at = (long)(a->frame_bank & 0x7F) * 0x8000 + (long)off - 0x8000;
        if ((a->flags & 1) && off >= 0x8000 && off <= 0xFFFD && at + 2 < rom_size) anim_frame_ids(a);
    }
    pw.cam_x = (uint16_t)w16(0xAB3D); pw.cam_y = (uint16_t)w16(0xAB41); pw.block = blk; pw.cell = cell;
    pw.bodies = bodies; pw.body_count = 14; pw.screen_w = 256;
    w.phys = &pw; w.cam_x = pw.cam_x; w.cam_y = pw.cam_y; w.seed = (uint16_t)w16(0xAB39);
    w.tick_a = wram[0xADC8]; w.section = wram[0xAB4F]; w.overlay_pal = wram[0xADDE]; w.no_getup = wram[0xD73F];
    w.draw_reset = (uint16_t)w16(0x2030); w.spawn_next = (uint16_t)w16(0xD737); w.level_default = wram[0xADD8];
    w.level_base = wram[0xADD0]; w.wall_kick_any = wram[0xD623]; w.no_effects = wram[0xADCB]; w.no_friendly_fire = wram[0xAD9C];
    w.cutscene = wram[0xD60D]; w.enemies_active = wram[0xD73A]; w.enemies_b = wram[0xD73B]; w.adc6 = wram[0xADC6];
    for (i = 0; i < n_level_fields; i++) {
        const SlotField *lf = &level_fields[i];
        unsigned v = lf->size == 1 ? wram[lf->offset] : w16((unsigned)lf->offset);
        char *q = (char *)&w.lv + lf->field;
        if (lf->fsize == 1) *(uint8_t *)q = (uint8_t)v; else *(uint16_t *)q = (uint16_t)v;
    }
    for (i = 0; i < 2; i++) { int j; for (j = 0; j < 16; j++) w.player[i].occ[j] = wram[pl[i].base + 0x9A + j]; }
    anim_serial = (uint16_t)w16(0xDC81);
    if (getenv("FRESH")) {
        /* as game/sandbox/main.c: the dump's characters, buttons, extend
         * score, difficulty and seed, +AB = 4, then FF2's area start; the
         * collision cells stay the dump's */
        int a = atoi(getenv("FRESH"));
        uint16_t seed = w.seed;
        uint8_t base = w.level_base, add1 = w.lv.add1;
        fresh = 1;
        memset(&w, 0, sizeof w);
        for (i = 0; i < 2; i++) {
            PlayerObj q = pl[i];
            memset(&pl[i], 0, sizeof pl[i]);
            pl[i].base = q.base; pl[i].chr = q.chr; pl[i].index = (uint8_t)i; pl[i].fab = 4;
            pl[i].extend_at = q.extend_at;
            pl[i].btn_attack = q.btn_attack; pl[i].btn_jump = q.btn_jump; pl[i].btn_third = q.btn_third;
            w.players[i] = &pl[i];
        }
        for (i = 0; i < 14; i++) { uint16_t b = en[i].base; memset(&en[i], 0, sizeof en[i]); en[i].base = b; w.enemies[i] = &en[i]; }
        w.phys = &pw; w.seed = seed; w.level_base = base; w.lv.add1 = add1; w.adc6 = (uint8_t)a;
        area_start(&w);
        if (w.lv.area_kind != 1) for (i = 0; i < 2; i++) pl[i].health = pl[i].health_max;
        printf("fresh game, area %d: block table %s the dump's $D62D\n", a,
               memcmp(area_maps.blocks, wram + 0xD62D, sizeof area_maps.blocks) ? "DIFFERS from" : "matches");
    }
    for (fr = 0; fr < n; fr++) {
        int res;
        int k;
        memset(pads, 0, sizeof pads);
        /* player 1, as tools/mame/sandbox.lua's long play: 4 s cycles of 2.5 s
         * walking right and 1.5 s punching */
        if (fr % 240 < 150) pads[0].held = 0x0100;
        else if (fr % 16 == 0) { pads[0].pressed = pl[0].btn_attack; pads[0].now = pl[0].btn_attack; }
        if (fresh) {                     /* player 2 too, half a cycle later (sandbox.lua's long play) */
            if ((fr + 120) % 240 < 150) pads[1].held = 0x0100;
            else if (fr % 16 == 0) { pads[1].pressed = pl[1].btn_attack; pads[1].now = pl[1].btn_attack; }
        }
        for (k = 0; k < 2; k++) {        /* the Player views the thug AI reads */
            w.player[k].flags = pl[k].flags; w.player[k].x = pl[k].x; w.player[k].y = pl[k].y; w.player[k].height = pl[k].height;
        }
        react_unported = glue_unported = player_unported = level_unported = 0;
        res = step ? game_step(&w, pads) : game_frame(&w, pads);
        if (end_after) {                 /* END_AFTER=n: the area's end flag n frames into its play (the sandbox's END_AREA_AFTER) */
            if (w.lv.loop_phase != AREA_PLAY) played = 0;
            else if (++played >= end_after) w.lv.area_end = 0xFF;
        }
        if (step && w.lv.loop_phase != phase) {
            printf("frame %3d phase %d area $%02x tick %u cutscene %02x P1 x%u y%u hp%u P2 x%u y%u hp%u cam %u,%u%s\n", fr,
                   w.lv.loop_phase, w.adc6, w.tick_a, w.cutscene, pl[0].x, pl[0].y, pl[0].health, pl[1].x, pl[1].y,
                   pl[1].health, w.cam_x, w.cam_y, area_unported ? " [area unported]" : "");
            phase = w.lv.loop_phase;
        }
        if (fr % 20 == 0 || react_unported || glue_unported || level_unported || res) {
            printf("frame %3d cam %4u sec %u prog %4u/%4u scr %04x en %04x wave %04x act %u time %02x res %d%s | ", fr, w.cam_x, w.section,
                   w.lv.progress, w.lv.section_end, w.lv.scenery, w.lv.enemies, w.lv.wave, w.enemies_active, w.lv.time, res,
                   level_unported ? " [level unported]" : "");
            printf("P1 x%4u y%3u st%02x/%02x hp%3u score %04x%04x | P2 st%02x hp%3u |", pl[0].x, pl[0].y, pl[0].state, pl[0].sub,
                   pl[0].health, pl[0].score, pl[0].score_lo, pl[1].state, pl[1].health);
            for (i = 0; i < 14; i++) if (en[i].flags & 0x80) printf(" %02x:%02x/%02x hp%u", en[i].type, en[i].state, en[i].sub, en[i].health);
            if (player_unported || react_unported || glue_unported || level_unported)
                printf("  [unported p%d r%d g%d l%d]", player_unported, react_unported, glue_unported, level_unported);
            printf("\n");
        }
        if (hash_every > 0 && (fr % hash_every == 0 || fr == n - 1))
            printf("hash frame %d %08lx\n", fr, state_hash(&w, pl, en, &pw));
    }
    printf("sounds %d, unported AI object queries %d\n", sounds, unported_stub);
    return 0;
}
