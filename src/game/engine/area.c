/*
 * FF2's area transitions, rewritten from the game-mode loop ($80:D67C-$80:D816)
 * and the routines it calls (docs/re/level.md, "Area transitions"): the end
 * of an area (the stage-clear effect, the fade-out, the teardown), the next
 * area's load (scripts, collision blocks, map pages, music) and setup (camera,
 * level script, enemy level, clock, objects, players), the fade-in and the
 * title card. Game frames keep running through the effects and fades. The
 * screen effects (HDMA tables, palette copies, the DMA queue, brightness), the
 * decompression of the graphics and maps and the HUD tile writes are SNES
 * work: they go to engine hooks (eng_trace).
 */
#include "area.h"
#include "glue.h"
#include "level.h"
#include "react.h"
#include "stage.h"
#include "ending.h"
#include "../ai/engine.h"
#include "../player/player.h"

AreaMaps area_maps;
int area_unported;

#define AREAS 0x84C000u          /* 8 bytes per $ADC6: page table, blocks, area list, - */
#define AREA_FLAGS 0x84C128u     /* bit 7 a stage's first area, 6 its last, 5 a bonus stage, 4-0 the stage */
#define AREA_MUSIC 0x84C13Fu     /* bit 7: keep the music playing */

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }
static void music(uint8_t id) { hook(0x8180DA, id); }
/* $81:80F0: the music fades out (sound command $F6) */
static void music_fade(void) { hook(0x8180F0, 0); eng_sound(0xF6); }

/* $80:D581: the stage's enemy level and ramp from the settings */
void area_ramp_init(World *w)
{
    Level *l = &w->lv;
    w->level_default = l->add2 = data8(0x83D872u + w->level_base * 2u);
    l->level_max = data8(0x83D873u + w->level_base * 2u);
    l->ramp_period = data16(0x83D87Au + l->add1 * 4u);
    l->ramp_count = 0;
    l->time_reload = 0x1A4;
}

/* $80:915C, $80:9178: scroll fractions cleared, the background copies */
static void camera_copies(World *w)
{
    Level *l = &w->lv;
    l->cam_xfrac = l->cam_yfrac = 0;
    l->cam_copy[0] = w->cam_x;
    l->cam_copy[1] = (uint16_t)(w->cam_y - 1);
    l->ab4b = l->ab4d = 0;
    l->cam2_xfrac = l->cam2_yfrac = 0;
    l->cam_copy[2] = l->cam2_x;
    l->cam_copy[3] = (uint16_t)(l->cam2_y - 1);
}

/* $80:8D85: the screen cleared, camera and layers at 0, no shake */
static void screen_reset(World *w)
{
    Level *l = &w->lv;
    hook(0x808FE4, 0);                                  /* VRAM and HUD buffer cleared */
    l->shake = 0; l->shake_y = 0;                       /* $80:918E */
    w->draw_reset = 0x2000;
    w->cam_x = w->cam_y = 0;
    l->cam2_x = l->cam2_y = 0;
    if (w->phys) { w->phys->cam_x = 0; w->phys->cam_y = 0; }
    w->bg3_x = 0; w->bg3_y = 0xFFEF;
    camera_copies(w);
}

/* $82:95EF: the area list entry ($ADC7) gives the area header (draw word,
 * both players' positions, the scenery script after it) and the enemy script */
void area_level_init(World *w)
{
    Level *l = &w->lv;
    uint16_t e = (uint16_t)(l->area_list + l->adc7 * 4 + 1), hx = data16(0x840000u | e);
    uint32_t h = AREAS + hx;
    int i;
    l->enemies = data16(0x840000u | (uint16_t)(e + 2));
    w->draw_reset = data16(h);
    for (i = 0; i < 2; i++) {
        PlayerObj *p = w->players[i];
        p->x = data16(h + 2 + i * 4);
        p->y = data16(h + 4 + i * 4);
        p->height = 0;
        p->xfrac = p->yfrac = p->hfrac = 0;
    }
    if (w->player_count == 3) {                         /* player 3: between players 1 and 2 (the header holds two) */
        PlayerObj *p = w->players[2];
        p->x = (uint16_t)((w->players[0]->x + w->players[1]->x) >> 1);
        p->y = (uint16_t)((w->players[0]->y + w->players[1]->y) >> 1);
        p->height = 0;
        p->xfrac = p->yfrac = p->hfrac = 0;
    }
    l->scenery = (uint16_t)(hx + 10);
    l->wave = 0;
    l->progress_frac = l->progress = 0;
    l->area_end = 0;
    l->end_count = 0;
    l->d623 = 0; w->wall_kick_any = 0;
    l->parallax = 0;                                    /* $80:9FF8 */
    level_section(w, 0);                                /* $AB54 = $201F as earlier code left it */
}

/* $80:F280: the enemy-area slots free, the spawn state cleared; $81:859E:
 * the players' surround positions all taken */
void area_objects_init(World *w)
{
    int i, k;
    w->lv.spawn_hold = 0;
    w->no_getup = 0;
    w->boss = 0;
    for (i = 0; i < world_players(w); i++) for (k = 0; k < 8; k++) player_view(w, i)->occ[k] = 0xFF;
    for (i = 0; i < 14; i++) {                          /* a word: +00 and +01 */
        w->enemies[i]->flags = 0;
        w->enemies[i]->desc &= 0xFF00;
    }
    w->spawn_next = 0x1170;
    w->enemies_active = w->enemies_b = 0;
}

/* $82:9F81: a character's graphics set, tables and defence */
static void char_setup(World *w, PlayerObj *p)
{
    uint8_t c = p->chr, set;
    w->lv.chr_count[c]++;
    set = eng_gfx_alloc(data16(0x82E80Bu + c * 3u), data8(0x82E80Du + c * 3u), p->base);
    p->f2c = p->faa = set;
    p->f2d = data8(0x82E814u + c);       /* $82:9FB8: palette id ($ADCD set: player 2 takes + 3; $ADCD not kept) */
    p->fad = data16(0x82E832u + c * 2u);
    p->attack_table = data16(0x82E838u + c * 2u);
    p->box_table = data16(0x82E83Eu + c * 2u);
    p->dmg_table = 0x820000u | data16(0x82E81Au + c * 2u);
    p->defence = (uint8_t)(0x20 - data8(p->dmg_table + 2));
}

/* $82:A1C4: a player's object init (descriptor $81:8218 +00) */
static void player_init(World *w, PlayerObj *p)
{
    p->desc = 0x8218;
    p->invuln = 0;
    player_reset(p, w);                                 /* $80:F426 */
    if (w->adc6 == 6 && p->index) p->facing = 1;
    p->f4e = 1;
    p->weapon = 0xFF;
    if (p->fab < 4) {                                   /* not in the game */
        p->flags = 0;
        if (p->fab == 2) { p->state = 4; p->sub = 0; }                  /* $82:A4A1 */
        else if (p->fab == 3) { p->state = 0; p->sub = 2; }             /* $82:A34F */
        else { p->fab = 0; p->state = 0; p->sub = 0; }                  /* $82:A342 */
        return;
    }
    char_setup(w, p);
    if (p->fab != 5) { reset_fields(p); p->lives = 4; }
    if (w->lv.area_kind) { p->health = p->health_max; p->prev_health = 0; }
    p->state = 2;                                       /* enter play ($82:A487) */
    p->sub = p->step = 0;
}

/* a player entering a running area (the arcade shell's join and continue;
 * FF2's own, player state 0, $82:A335, is not ported): $82:A1C4 as for a
 * player joining the game (+AB = 4: the character set up, moves cleared),
 * then the respawn's entry ($82:A6F9: the first open spot around the
 * camera, dropping in, invulnerable, full health). The platform sets the
 * slot's character, index, buttons and, after this, the lives. */
void area_player_join(World *w, PlayerObj *p)
{
    p->fab = 4;
    player_init(w, p);
    player_respawn(p, w);
}

/* $82:A197 */
void area_players_init(World *w)
{
    w->lv.chr_count[0] = w->lv.chr_count[1] = w->lv.chr_count[2] = 0;
    w->no_friendly_fire = 0;
    player_init(w, w->players[0]);
    player_init(w, w->players[1]);
    if (w->player_count == 3) player_init(w, w->players[2]);
}

/* $82:C893: the HUD drawn again (tiles: the platform's); each player in play
 * has its score drawn ($82:CCC7), which clears its "score changed" bit */
void area_hud_redraw(World *w)
{
    int i;
    hook(0x82C893, 0);
    hook(0x82C94F, 0);                                  /* the clock */
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if (!(p->flags & 0x80)) continue;
        eng_lives_hud(p);
        eng_score_hud(p);
        p->fa3 &= (uint8_t)~1;
    }
}

/* $80:DA77 */
void area_setup(World *w)
{
    Level *l = &w->lv;
    area_ramp_init(w);
    screen_reset(w);
    stage_time_reset(w);                                /* $82:C8FA */
    w->tick_a = 0;
    area_level_init(w);
    area_objects_init(w);
    area_players_init(w);
    l->go_timer = 0; l->d626 = 0;                       /* $82:9A32 */
    area_hud_redraw(w);
    hook(0x82CE3D, 0);                                  /* HUD health bars */
    w->cutscene = 0;
    l->area_end = 0;
    l->cam_mode = 0;
    w->overlay_pal = eng_gfx_alloc(0xB400, 0x99, 0);  /* the key stays in $201F ($2021 = $99) */
    w->scratch_201f = 0x00; w->scratch_2020 = 0xB4;
    if (w->phys) w->phys->push_x = (uint16_t)((w->phys->push_x & 0xFF00) | 0x99);
    hook(0x808C71, 0);
}

/* $80:E977: collision blocks (a word each, $00FF: none), rows of 32 bytes
 * from the list at $84:C002 */
static void load_blocks(const World *w, uint8_t *b)
{
    uint16_t list = data16(AREAS + 2 + w->adc6 * 8u), y = 2, row = 0;
    uint8_t rows = data8(0x840000u | (uint16_t)(list + 1)), n, k;
    int i;
    for (i = 0; i < 256; i++) b[i] = (i & 1) ? 0 : 0xFF;   /* words $00FF */
    if (rows) {
        for (; rows; rows--, row = (uint16_t)(row + 0x20)) {
            uint16_t x = row;
            n = data8(0x840000u | list);
            for (k = 0; k < n; k++) {
                b[x++ & 0xFF] = data8(0x840000u | (uint16_t)(list + y)); y++;
                b[x++ & 0xFF] = data8(0x840000u | (uint16_t)(list + y)); y++;
            }
        }
    }
    hook(0x80A620, 0);                                  /* the cells, decompressed to $E000 */
    if (w->phys) physics_cells_changed(w->phys);        /* (not FF2) the blocks and cells are new: no cached square */
}

/* $80:9031: stage map pages ($FF: none, else page x $800), rows of 32 */
static void load_pages(const World *w, uint16_t *pg)
{
    uint16_t list = data16(AREAS + w->adc6 * 8u), y = 2, row = 0;
    int i;
    for (i = 0; i < 256; i++) pg[i] = 0xFFFF;
    if (list) {
        uint8_t rows = data8(0x840000u | (uint16_t)(list + 1)), n, k;
        for (; rows; rows--, row = (uint16_t)(row + 0x20)) {
            uint16_t x = row;
            n = data8(0x840000u | list);
            for (k = 0; k < n; k++) {
                uint8_t v = data8(0x840000u | (uint16_t)(list + y++));
                pg[x++ & 0xFF] = v == 0xFF ? 0xFFFF : (uint16_t)(v << 11);
            }
        }
    }
    hook(0x80A5F7, 0);                                  /* the map, decompressed to bank $7F */
}

/* $80:DB6D */
void area_load(World *w, AreaMaps *m)
{
    Level *l = &w->lv;
    uint8_t a = w->adc6, k;
    w->no_effects = 0;
    if (l->area_kind == 4) {                            /* bonus stage */
        w->no_effects = 0xFF;
        hook(0x82D0C4, 0);
        l->bonus_tally[0] = l->bonus_tally[1] = l->bonus_tally[2] = 0;  /* $82:D0C4 */
        l->bonus_tally[3] = l->bonus_tally[4] = l->bonus_tally[5] = 0;
        if (w->player_count == 3) w->p3_bonus[0] = w->p3_bonus[1] = w->p3_bonus[2] = 0;
    }
    l->area_list = data16(AREAS + 4 + a * 8u);
    hook(0x80A75A, 0);                                  /* HDMA (bonus stages) */
    hook(0x808C71, 0);
    hook(0x80A56F, 0);                                  /* graphics */
    hook(0x808C71, 0);
    load_blocks(w, m->blocks);
    load_pages(w, m->pages);
    if (l->demo) { eng_sound(0xF2); return; }
    if (a == 0x0A) hook(0x8180C4, 0x26);                /* $80:D561 */
    if (l->area_kind == 1) { eng_sound(0xF2); return; }
    k = data8(AREA_MUSIC + a);
    if (k == 0xFF) { eng_sound(0xF2); return; }
    if (!(k & 0x80)) music(k);
    else if (l->area_kind == 2) music((uint8_t)(k & 0x7F));
    if (a == 0x0A) eng_sound(0x44);                     /* $80:D571 */
}

/* $80:DB56: the players' and objects' descriptor +04 (removal) */
void area_teardown(World *w)
{
    int i;
    for (i = 0; i < world_players(w); i++) {
        PlayerObj *p = w->players[i];
        if (!(p->flags & 0x80)) continue;
        hook(0x818252, 0);                              /* $82:A28B */
        w->lv.chr_count[p->chr]--;
        eng_gfx_free(p->faa);
    }
    for (i = 0; i < 14; i++) {
        Enemy *e = w->enemies[i];
        if (!(e->flags & 0x80)) continue;
        hook(0x82E143, 0);                              /* out of the draw order */
        hook(0x818252, 0);
        obj_remove(e, w);
    }
    eng_gfx_free(w->overlay_pal);
}

/* ---- the stage-clear and title-card effects ($D744 steps) ---- */

static uint16_t fx_word(const Level *l) { return (uint16_t)(l->fx_count | (l->fx_round << 8)); }
static void fx_set(Level *l, uint16_t v) { l->fx_count = (uint8_t)v; l->fx_round = (uint8_t)(v >> 8); }
/* a sweep of the effect's window: +n a frame up to `to`, then the next step */
static void fx_sweep(Level *l, uint16_t n, uint16_t to)
{
    uint16_t v = (uint16_t)(fx_word(l) + n);
    fx_set(l, v);
    if (v >= to) l->fx_step += 2;
}
/* $82:C759: a palette blink every 11 frames, counted in $D746 */
static void fx_blink(Level *l)
{
    if (++l->fx_count == 0x0B) { l->fx_count = 0; l->fx_round++; }
}

/* $82:C5D4 */
void area_clear_start(World *w, uint8_t stage_end)
{
    Level *l = &w->lv;
    if (!stage_end) { l->hdma = 0; l->fx_step = 0x0C; return; }
    hook(0x82C81D, 0);                                  /* HDMA window */
    l->hdma = 1;
    w->cutscene |= 4;
    l->fx_step = 0;
    hook(0x82C9B8, 0);
}

void area_clear_step(World *w)
{
    Level *l = &w->lv;
    switch (l->fx_step) {
    case 0x00:                                          /* $82:C61B */
        music_fade();
        fx_set(l, 0);
        l->fx_step += 2;
        /* fall through */
    case 0x02: fx_sweep(l, 4, 0x40); return;           /* $82:C62C */
    case 0x04:                                          /* $82:C664: "stage clear" */
        music(0x1D);
        hook(0x82C7C2, 0);
        hook(0x82C7B3, 0);
        fx_set(l, 0);
        l->fx_step += 2;
        /* fall through */
    case 0x06: fx_sweep(l, 4, 0x4A); return;           /* $82:C6A7 */
    case 0x08:                                          /* $82:C6D7 */
        hook(0x82C9B8, 0);
        l->fx_count = l->fx_round = 0;                  /* $82:C750 */
        l->fx_step += 2;
        /* fall through */
    case 0x0A:                                          /* $82:C6E6 */
        fx_blink(l);
        if (l->fx_round >= 0x0A) w->cutscene &= (uint8_t)~4;
        return;
    default: return;                                    /* $82:C6FB */
    }
}

/* $82:C306 */
void area_title_start(World *w, uint8_t title)
{
    Level *l = &w->lv;
    if (!title) { l->fx_step = 0x18; return; }
    w->cutscene |= 4;
    l->fx_step = 0;
    hook(0x82C7C2, 0);
    hook(0x82C81D, 0);
    l->hdma = 1;
}

/* $82:C4EE: the stage's title text */
static void text_start(World *w)
{
    Level *l = &w->lv;
    uint8_t s = (uint8_t)(data8(AREA_FLAGS + w->adc6) & 0x1F);
    l->text_timer = l->text_pos = 0;
    l->text_ptr = data16(0x82E8DAu + s * 4u);
    l->text_vram = data16(0x82E8DCu + s * 4u);
}

/* $82:C525: one letter every 8 frames, with a sound unless a space */
static void text_type(World *w)
{
    Level *l = &w->lv;
    if (++l->text_timer < 8) return;
    l->text_timer = 0;
    if (l->text_pos >= data8(0x820000u | l->text_ptr)) return;
    if (data8(0x820000u | (uint16_t)(l->text_ptr + l->text_pos + 1)) != 0x20) eng_sound(5);
    l->text_pos++;
    l->text_vram++;
}

void area_title_step(World *w)
{
    Level *l = &w->lv;
    switch (l->fx_step) {
    case 0x00:                                          /* $82:C36F */
        hook(0x82C7B3, 0);
        fx_set(l, 0);
        l->fx_step += 2;
        return;
    case 0x02: fx_sweep(l, 4, 0x48); text_start(w); return;   /* $82:C380 */
    case 0x04:                                          /* $82:C3B9 */
        fx_set(l, 0);
        l->fx_step += 2;
        /* fall through */
    case 0x06: fx_sweep(l, 1, 0x42); text_type(w); return;    /* $82:C3C6 */
    case 0x08:                                          /* $82:C40A */
        l->fx_count = l->fx_round = 0;
        l->fx_step += 2;
        /* fall through */
    case 0x0A:                                          /* $82:C415 */
        fx_blink(l);
        if (l->fx_round >= 0x10) l->fx_step += 2;
        text_type(w);
        return;
    case 0x0C:                                          /* $82:C42B */
        if (w->adc6 == 0) music(0x11);
        fx_set(l, 0);
        l->fx_step += 2;
        return;
    case 0x0E: fx_sweep(l, 4, 0x4A); return;           /* $82:C44B */
    case 0x10:                                          /* $82:C48C */
        hook(0x82C80C, 0);
        hook(0x82C9B8, 0);
        l->fx_step += 2;
        return;
    case 0x12:                                          /* $82:C498 */
        hook(0x80A6E7, 0);
        area_hud_redraw(w);
        fx_set(l, 0);
        l->fx_step += 2;
        /* fall through */
    case 0x14: fx_sweep(l, 4, 0x40); return;           /* $82:C4AD */
    case 0x16:                                          /* $82:C4DD */
        hook(0x80804D, l->hdma);
        /* fall through */
    default:                                            /* $82:C4E6 */
        w->cutscene &= (uint8_t)~4;
        return;
    }
}

/* ---- the game-mode loop ---- */

static uint8_t area_flags(const World *w) { return data8(AREA_FLAGS + w->adc6); }

void area_end(World *w, uint8_t result)                 /* $80:D74C */
{
    w->lv.loop_result = result;
    area_clear_start(w, result == 1 ? (uint8_t)(area_flags(w) & 0x40) : 0);
    w->lv.loop_phase = AREA_CLEAR;
}

void area_cleared(World *w)                             /* $80:D781 */
{
    Level *l = &w->lv;
    w->cutscene |= 2;
    w->tick_a = 0;
    if (l->loop_result == 3 || (data8(AREA_MUSIC + w->adc6) | 0x80) != data8(AREA_MUSIC + 1 + w->adc6))
        music_fade();
    l->loop_phase = AREA_FADE_OUT;
}

int area_fading_out(const World *w)                     /* $80:D7A6 */
{
    uint8_t b = (uint8_t)((w->tick_a ^ 0x3F) >> 2);
    hook(0x80D7AF, b);                                  /* brightness ($244A) */
    return b;
}

int area_fading_in(const World *w)                      /* $80:D6C5 */
{
    uint8_t b = (uint8_t)(w->tick_a >> 2);
    if (b >= 0x10) return 0;
    hook(0x80D6D0, b);
    return 1;
}

void area_faded_in(World *w)                            /* $80:D6E0 */
{
    Level *l = &w->lv;
    uint8_t k = data8(AREA_MUSIC + w->adc6);
    w->cutscene &= (uint8_t)~2;
    if (w->adc6 == 0 && l->area_kind == 1) music(0x1B);
    else if (l->area_kind == 1 && !(k & 0x80)) music(k);
    l->loop_phase = AREA_TITLE;
}

/* $80:D6A3: the setup, the title card's start, the fade-in's lock */
static void area_begin(World *w)
{
    Level *l = &w->lv;
    area_setup(w);
    area_title_start(w, l->area_kind == 1 ? (uint8_t)(area_flags(w) & 0x80) : 0);
    w->cutscene |= 2;
    l->loop_phase = AREA_FADE_IN;
}

uint32_t area_next(World *w)                            /* $80:D7C1 */
{
    Level *l = &w->lv;
    hook(0x80A6E7, 0);                                  /* $82:C5F4 */
    if (l->hdma) hook(0x80804D, l->hdma);
    hook(0x80800C, 0);                                  /* screen off */
    w->cutscene &= (uint8_t)~2;
    eng_sound(0xF1);
    hook(0x80800C, 0);
    area_teardown(w);
    if (l->loop_result == 3) return 0x80D839;           /* game over, continue */
    if ((uint8_t)(l->adc7 + 1) < data8(0x840000u | l->area_list)) {
        l->adc7++;
        area_begin(w);
        return 0;
    }
    if (w->adc6 == 0x02 || w->adc6 == 0x10) {           /* the scene between stages */
        hook(0x80D160, 0);
        scene_start(w);
        return 0x80D160;
    }
    return area_next_stage(w);
}

uint32_t area_next_stage(World *w)
{
    if (++w->adc6 >= 0x17) return 0x80C26F;             /* the ending */
    area_start(w);
    return 0;
}

void area_restart(World *w)                               /* $80:D869 -> $80:D699 */
{
    w->lv.area_kind = 2;
    hook(0x80800C, 0);
    hook(0x80DE91, 0);
    area_load(w, &area_maps);
    area_begin(w);
}

void area_resume(World *w)
{
    Level *l = &w->lv;
    uint8_t k = data8(AREA_MUSIC + w->adc6);
    hook(0x80800C, 0);                                  /* screen off */
    l->loop_result = 0;
    if (k != 0xFF && l->area_kind != 1) music((uint8_t)(k & 0x7F));   /* (a stage's first area: area_faded_in's) */
    area_title_start(w, 0);
    w->cutscene |= 2;
    w->tick_a = 0;
    l->loop_phase = AREA_FADE_IN;
}

void area_start(World *w)                                 /* $80:D67C */
{
    Level *l = &w->lv;
    uint8_t f;
    l->adc7 = 0;
    f = area_flags(w);
    l->area_kind = (f & 0xA0) ? ((f & 0x20) ? 4 : 1) : 0;
    hook(0x80800C, 0);
    hook(0x80DE91, 0);                                  /* the demo's start record */
    area_load(w, &area_maps);
    area_begin(w);
}
