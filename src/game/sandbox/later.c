/*
 * FF2's areas after stage 1 in the sandbox (included by main.c, which owns
 * the layers, the palettes and the vblank): stage 2 (areas 3-5) and the car
 * bonus stage (area 6), converted by tools/convert/build_later_areas.py
 * into later_assets (the megaman board's extension ranges).
 *
 * - stage_area(a): an area's backgrounds, palettes and collision cells,
 *   stage 1's (stage_areas) or a later one's (later_areas[].s), 0 none;
 * - each later area has its CPS-B layer order (the car: scroll3 above
 *   scroll2) and its sprite palette map: FF2's ids the area draws in CPS-1
 *   palettes 0-25 (later_area_sprites);
 * - graphics addresses stage 1 has no index for get one from GFX_KEYS on
 *   (gfx_keys2) and their frames are in frames2;
 * - block copies ($80:A340): every cell a copy changes has a small state
 *   machine (its states are the writers of the FF2 tiles under it: which
 *   copy wrote each last), so copies in any order and copies overlapping in
 *   a cell show as FF2's VRAM does. later_vstate holds each cell's state as
 *   the tilemap shows it, later_mstate as the stage map holds it (kept
 *   copies only): a column streamed in again shows the map's. The states
 *   live in GFX RAM the video hardware does not read ($92C000 on).
 */

/* a stage's title card and stage clear art: stage 1's (build_title.py, build_clear.py) or a later
 * stage's (build_stage_cards.py, cards_assets): the patterns' columns, the name, the palettes */
typedef struct {
    short col0, cols;                   /* the card's patterns: scroll1 columns */
    const unsigned short *rows;
    const unsigned short *text;
    short text_len, text_row, text_col0, text_cols;
    const unsigned short *pal;
    short pals, pal0;
    short ccol0, ccols;                 /* the clear's */
    const unsigned short *ckeys;
    short cnkeys;
    const unsigned char *cstates;
    const unsigned short *crows, *ctext;
    short ctext_row, ctext_col0, ctext_cols;
    const unsigned short *cpal;
    short cpals, cpal0;
} CardArt;
static const CardArt card1 = {
    TITLE_COL0, TITLE_COLS, title_rows, title_text, TITLE_TEXT_LEN, TITLE_TEXT_ROW, TITLE_TEXT_COL0, TITLE_TEXT_COLS,
    title_pal, TITLE_PALS, TITLE_PAL0, CLEAR_COL0, CLEAR_COLS, clear_keys, CLEAR_KEYS, clear_states, clear_rows,
    clear_text, CLEAR_TEXT_ROW, CLEAR_TEXT_COL0, CLEAR_TEXT_COLS, clear_pal, CLEAR_PALS, CLEAR_PAL0
};
#if __has_include("cards_assets.h")
#include "cards_assets.h"
static CardArt card_n;
#endif
/* the art for FF2's stage text index ($84:C128[area] & $1F: 0 stage 1, 1 stage 2, ...), 0 none */
static const CardArt *card_for(short index)
{
    if (index == TITLE_STAGE) return &card1;
#if __has_include("cards_assets.h")
    {
        short i;
        for (i = 0; i < STAGE_CARDS; i++) {
            const StageCard *k = &stage_cards[i];
            if (k->stage != index + 1) continue;
            card_n.col0 = k->card_col0; card_n.cols = k->card_cols; card_n.rows = k->card_rows; card_n.text = k->card_text;
            card_n.text_len = k->text_len; card_n.text_row = k->text_row; card_n.text_col0 = k->text_col0;
            card_n.text_cols = k->text_cols; card_n.pal = k->card_pal; card_n.pals = k->card_pals; card_n.pal0 = CARDS_PAL0;
            card_n.ccol0 = k->clear_col0; card_n.ccols = k->clear_cols; card_n.ckeys = k->clear_keys;
            card_n.cnkeys = k->clear_nkeys; card_n.cstates = k->clear_states; card_n.crows = k->clear_rows;
            card_n.ctext = k->clear_text; card_n.ctext_row = CLEAR_TEXT_ROW; card_n.ctext_col0 = k->clear_text_col0;
            card_n.ctext_cols = k->clear_text_cols; card_n.cpal = k->clear_pal; card_n.cpals = k->clear_pals;
            card_n.cpal0 = CARDS_PAL0;
            return &card_n;
        }
    }
#endif
    return 0;
}

#if __has_include("later_assets.h")
static short occ_pal_state = -1;         /* the colour state sprite palette LATER_OCC_PAL holds (-1: none) */
static unsigned char band_gone;          /* the band's groups a block copy took away (bit per group) */
static short band_pal_on;                /* the band's palette is in sprite palette LATER_OCC_PAL */
static short occ_ndef;                   /* priority-2 objects held back for later_occlude */
#include "later_assets.h"
#if __has_include("later_fast_assets.h")
#include "later_fast_assets.h"               /* the copies' cells and the occluders per state (build_later_fast.py) */
#define LATER_FAST
#define LATER_FAST_MIN 4                     /* the records' set-up and the one locked append win from this many cells */
_Static_assert(sizeof(LaterCell) == 20, "later_fast_assets.h: LaterRec.off is the cell's index x 20");
#endif
#include "../engine/fade.h"

typedef unsigned long __attribute__((may_alias)) later_ulong;
static const LaterArea *later;          /* the later area loaded, 0: a stage 1 area */
static const unsigned char *cur_pal_map = pal_map;   /* FF2 sprite palette id -> CPS-1 palette */
#define LATER_VSTATE ((volatile unsigned char *)0x92C000UL)
#define LATER_MSTATE ((volatile unsigned char *)0x92D000UL)
_Static_assert(LATER_CELLS_MAX <= 0x1000, "copy cell states: one byte each in a 4 KB block");
#define LATER_QUEUE 256
static unsigned short later_q[LATER_QUEUE];
static unsigned char later_qs[LATER_QUEUE];   /* the state each queued cell is drawn in */
static volatile short later_qn;          /* cells queued for the vblank; > LATER_QUEUE: draw them all */
static volatile short later_qready;      /* the first later_qready of them belong to the last finished list */
static short later_qdraw;                /* the first later_qdraw: the list whose base the last vblank wrote */
/* area 9's departure band (later_depart): shown from the vblank that shows the list it was made with */
static short dep_on;                     /* the band is in the tilemap, row scroll on */
static volatile short dep_pend = -1;     /* the band's widened x for the next shown list (-1: off) */
static volatile short dep_pend_off;      /* its row scroll offset from scroll2's x */
static short dep_x = -1, dep_off;        /* the band of the list whose base the last vblank wrote */
static short dep_loaded[64];             /* each tilemap slot's band rows: the column they hold (-1 none) */
static short dep_r;                      /* the band's column c sits in tilemap slot (c + dep_r) & 63 */
#define DEP_WIN 368                      /* later_depart_vblank: the row scroll window, the move in tiles, */
#define DEP_JUMP 36                      /* the pixels before a move when its slots are written ahead */
#define DEP_PRE 96
static short dep_d_shown = 0x7FFF;
static unsigned char water_state;        /* stage 5's water cells' state (later_water) */
#ifndef WATER_QUEUE                      /* -DWATER_QUEUE: the water cells through the copy cells' queue (the check) */
/* the water cells' scroll3 offsets and looks (made at the area's switch), and the pattern a change wants drawn
 * as the queue would: water_q since the last finished list, water_ready at later_ready, water_draw at
 * later_stash, drawn by the vblank after (0xFF none) */
#define WATER_FAST
#define WATER_MAX 64                     /* the tables in GFX RAM after the cells' states (work RAM is full) */
#define water_off ((volatile unsigned short *)0x92C800UL)
#define water_col ((volatile short *)0x92C880UL)
#define water_look ((const later_ulong *volatile *)0x92C900UL)
_Static_assert(LATER_CELLS_MAX <= 0x800, "copy cell states below the water tables");
static short water_n;
static unsigned char water_q = 0xFF, water_ready = 0xFF, water_draw = 0xFF;
#endif
static unsigned char dep_touched[64];
static volatile unsigned long *copy_longs(volatile unsigned long *d, const later_ulong *q, short n);
static volatile unsigned long *fill_longs(volatile unsigned long *d, unsigned long v, short n);
static unsigned short pal_src[4][512];   /* main.c's (tentative definitions, the same objects) */
static unsigned short pal_ver[4];
static short win_half[2];
/* the tilemap slot that holds a cell's column + 1, 0 none: the band's rows while the departure shows them
 * (slot column + dep_r), the street's otherwise */
static short cell_slot(const Layer *l, const LaterCell *cl)
{
    short s;
    if (cl->layer == 4) {                                                   /* the band's own cells */
        if (!dep_on) return 0;
        s = (short)((cl->col + dep_r) & 63);
        return dep_loaded[s] == (short)cl->col ? (short)(s + 1) : 0;
    }
    if (dep_on && l == &sc2 && cl->row < later->dep_rows) {
        if ((short)cl->col >= (short)later->dep_c0 && (short)cl->col < (short)(later->dep_c0 + later->dep_n)) return 0;
        s = (short)((cl->col + dep_r) & 63);
        return dep_loaded[s] == (short)cl->col ? (short)(s + 1) : 0;
    }
    s = (short)(cl->col & 63);
    return l->loaded[s] == (short)cl->col ? (short)(s + 1) : 0;
}

/* the occluder of each street cell the tilemap holds (later_occlude): OCC_TAB[(column & 63) * 32 + row]
 * is its occ_key index + 1 with the cell's flips in bits 13-14, 0 none; kept as columns stream in and
 * as block copies change cells */
#define OCC_TAB ((volatile unsigned short *)0x92E000UL)
#define OCC_TAB_ROWS 32
/* per street code from occ_code0 (per 2^occ_sh codes when the area's codes span more than OCC_FIRST_MAX) the index
 * of the first occ_key at or after it (0xFF: none), made at the area's switch when the area has fewer than 255
 * keys, else the keys are searched */
#define OCC_FIRST ((volatile unsigned char *)0x92F000UL)
#define OCC_FIRST_MAX 4096
static short occ_first_on, occ_sh;
static void occ_first_build(void)
{
    short k;
    unsigned short n;
    occ_first_on = later && later->nocc && later->nocc < 255 && later->occ_span;
    if (!occ_first_on) return;
    for (occ_sh = 0; ((later->occ_span - 1) >> occ_sh) >= OCC_FIRST_MAX; occ_sh++) ;
    n = (unsigned short)(((later->occ_span - 1) >> occ_sh) + 1);
    fill_longs((volatile unsigned long *)OCC_FIRST, 0xFFFFFFFFUL, (short)((n + 3) >> 2));
    for (k = (short)(later->nocc - 1); k >= 0; k--) {          /* downwards: the first key of a code (a bucket) stays */
        unsigned short c = (unsigned short)((later->occ_key[k] >> 16) - later->occ_code0);
        if (c < later->occ_span) OCC_FIRST[c >> occ_sh] = (unsigned char)k;
    }
}
static unsigned short occ_entry(unsigned long look)
{
    unsigned short code, k, a, lo, hi;
    const unsigned long *key;
    if (!(look & 0x180)) return 0;
    code = (unsigned short)(look >> 16);
    if ((unsigned short)(code - later->occ_code0) >= later->occ_span) return 0;
    if (occ_first_on) {                                  /* the code's (bucket's) first key from occ_first */
        k = OCC_FIRST[(unsigned short)(code - later->occ_code0) >> occ_sh];
        if (k == 0xFF) return 0;
        if (occ_sh)                                      /* past the bucket's lower codes */
            for (key = &later->occ_key[k]; k < later->nocc && (unsigned short)(*key >> 16) < code; k++, key++) ;
    } else {
        for (lo = 0, hi = later->nocc; lo < hi; ) {      /* the code's first key (occ_key is sorted) */
            unsigned short mid = (unsigned short)((lo + hi) >> 1);
            if ((unsigned short)(later->occ_key[mid] >> 16) < code) lo = (unsigned short)(mid + 1); else hi = mid;
        }
        k = lo;
    }
    a = (unsigned short)(look & 0x19F);
    for (key = &later->occ_key[k]; k < later->nocc && (unsigned short)(*key >> 16) == code; k++, key++)
        if ((unsigned short)*key == a) return (unsigned short)((k + 1) | ((look & 0x60) << 8));
    return 0;
}
static void occ_cell(short col, short row, unsigned long look)
{
    if (row < OCC_TAB_ROWS) OCC_TAB[((col & 63) << 5) + row] = occ_entry(look);
}

static const StageArea *stage_area(short a)
{
    if (a >= 0 && a < STAGE_AREAS) return &stage_areas[a];
    if (a >= LATER_FIRST && a < LATER_FIRST + LATER_AREAS) return &later_areas[a - LATER_FIRST].s;
    return 0;
}

static const LaterArea *later_of(short a)
{
    return a >= LATER_FIRST && a < LATER_FIRST + LATER_AREAS ? &later_areas[a - LATER_FIRST] : 0;
}

/* the later areas' palettes are one pool (later_pals, each distinct palette once): n palettes into d by
 * their indexes */
static void later_pals_copy(unsigned short *d, const unsigned short *ix, short n)
{
    later_ulong *dl = (later_ulong *)d;
    while (n-- > 0) {
        const later_ulong *q = (const later_ulong *)&later_pals[(unsigned long)*ix++ << 4];
        short k;
        for (k = 0; k < 8; k++) *dl++ = q[k];
    }
}

/* the loaded later area's palette indexes: 0 the scroll2 page (32 palettes), 1 the scroll3 page, 2 the
 * street window pages (16 each); 0 for a stage 1 area */
static const unsigned short *later_pal_ix(short k)
{
    if (!later) return 0;
    return k == 0 ? later->pal_ix2 : k == 1 ? later->pal_ix3 : later->win_ix;
}

/* area a's collision cells as 16-byte blocks: per 16 bytes its block in *blk (0 for a stage 1 area) */
static const unsigned char *later_cells_bix(short a, const unsigned char **blk)
{
    const LaterArea *la = later_of(a);
    *blk = later_cell_blk;
    return la ? la->cells_bix : 0;
}

/* a graphics address stage 1's table misses: its index from GFX_KEYS on */
static uint8_t later_gfx_alloc(unsigned long a)
{
    int lo = 0, hi = GFX_KEYS2 - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        if (gfx_keys2[mid] == a) return (uint8_t)(GFX_KEYS + mid);
        if (gfx_keys2[mid] < a) lo = mid + 1; else hi = mid - 1;
    }
    STATS->gfx_misses++;
    return 0xFF;
}

/* frame i of frames then frames2 */
static inline const Frame *frame_at(unsigned short i)
{
    return i < FRAME_COUNT ? &frames[i] : &frames2[i - FRAME_COUNT];
}

/* the area's states cleared (FF2 loads the stage map again with the area); true when the
 * layer order changes */
static int later_switch(short a)
{
    unsigned short i, was = later ? later->layers : 0;
    later = later_of(a);
    later_qn = later_qready = later_qdraw = 0;
#ifdef LATER_SPREAD
    sp_n = 0;                                          /* (the map loaded again: what waits is gone) */
#endif
    occ_first_build();
#ifndef WATER_QUEUE
    water_q = water_ready = water_draw = 0xFF;
    water_n = 0;
    if (later)
        for (i = 0; i < later->nwater && i < WATER_MAX; i++) {   /* scroll3 cells (32 rows, 8 a chunk) */
            const LaterCell *cl = &later->cells[later->water_cells[i]];
            water_off[i] = (unsigned short)(mulu16((unsigned short)(cl->col & 63), sc3.col_bytes) +
                                            mulu16((unsigned short)(cl->row >> 3), sc3.chunk_bytes) + ((cl->row & 7) << 2));
            water_col[i] = (short)cl->col;
            water_look[i] = (const later_ulong *)cl->look;
            water_n++;
        }
#endif
    occ_pal_state = -1;
    occ_ndef = 0;
    band_gone = 0;
    band_pal_on = 0;
    dep_pend = dep_x = -1;                       /* the departure's band ends with its area */
    if (later) {
        for (i = 0; i < later->ncells; i++) LATER_VSTATE[i] = LATER_MSTATE[i] = 0;
        water_state = 0;
    }
    return (later ? later->layers : 0) != was;
}

/* the area's sprite palettes 0-25 into page `d` and its palette map; true when they changed. A later
 * area's map is a copy in RAM (later_pmap), so an id it has no palette for takes one as it is first
 * drawn (later_pal_slot), as FF2's cache ($80:80E2) takes CGRAM palettes */
static unsigned char later_pmap[256];
static const LaterArea *pmap_for;        /* the area later_pmap was made for */
static unsigned long pal_used;           /* the frame's parts' CPS-1 palettes (bits 0-25) */
static unsigned char pal_victim;         /* the last palette taken (0: none); the next search starts after it.
                                          * Slot 0 is never taken: it holds $00, the palette of Maki's hair
                                          * pieces (hair_pal), which pal_used does not record */
static int later_area_sprites(unsigned short *d)
{
    /* the ending (no later area): the last area's ids and slots kept, new ids by later_pal_slot */
    const unsigned char *m = later || world.lv.loop_phase == AREA_ENDING ? later_pmap : pal_map;
    short i;
    if (m == cur_pal_map && (!later || pmap_for == later)) return 0;
    if (later) { for (i = 0; i < 256; i++) later_pmap[i] = later->pal_map[i]; pmap_for = later; }
    occ_pal_state = -1;                         /* the occluders' palette written again as they are drawn */
    cur_pal_map = m;
    if (later) later_pals_copy(d, later->obj_ix, 26);
    else for (i = 0; i < 26 * 16; i++) d[i] = palette_obj[i];
    return 1;
}

static void pal_poke(short p, unsigned short i, unsigned short w);
/* a later area's sprite palette id without a CPS-1 palette (FF2's ids $00-$47 from $83:F560 + id x 32):
 * the first palette 1-25 no part of this frame uses so far, searched from after the last one taken (0
 * keeps $00, Maki's hair), takes it; 0xFF for an id outside the table */
/* id $48 is not in the ROM table: FF2 copies it from RAM $7E:25BD, the palette $80:8159 builds (fade.c
 * ff2_spr_pal; area 21's figure, the ending), so its slot follows that buffer (later_pal48) */
static short pal48_slot = -1;
static unsigned short pal48_shown[15];
static unsigned short pal48_colour(short i) { return ff2_spr_pal[i + 1]; }   /* pen i: colour i + 1 */
static void later_pal48(void)
{
    short i;
    if (pal48_slot < 0 || later_pmap[0x48] != pal48_slot) { pal48_slot = -1; return; }
    for (i = 0; i < 15; i++) {
        unsigned short c = pal48_colour(i);
        if (c == pal48_shown[i]) continue;
        pal48_shown[i] = c;
        pal_poke(0, (unsigned short)(pal48_slot * 16 + i),
                 (unsigned short)(0xF000 | (((c & 31) >> 1) << 8) | ((((c >> 5) & 31) >> 1) << 4) | (((c >> 10) & 31) >> 1)));
    }
}
static uint8_t later_pal_slot(uint8_t id)
{
    short k, s, i, old;
    if ((!later && world.lv.loop_phase != AREA_ENDING) || id > 0x48) return 0xFF;
    for (k = 0, s = (short)(pal_victim % 25 + 1); k < 25; k++, s = (short)(s % 25 + 1))
        if (!(pal_used & (1UL << s))) break;
    if (k == 25) return 0xFF;
    pal_victim = (unsigned char)s;
    for (old = 0; old < 256 && later_pmap[old] != s; old++) ;
    if (old < 256) later_pmap[old] = 0xFF;
    later_pmap[id] = (unsigned char)s;
    if (id == 0x48) {
        pal48_slot = s;
        for (i = 0; i < 15; i++) pal48_shown[i] = (unsigned short)~pal48_colour(i);
        later_pal48();
        STATS->pal_loads++;
        return (uint8_t)s;
    }
    for (i = 0; i < 15; i++) {                  /* SNES BGR555 -> CPS-1 nibbles (c >> 1) */
        unsigned short c = data16(0x83F560u + (uint32_t)id * 32 + 2 + 2 * i);
        pal_poke(0, (unsigned short)(s * 16 + i),
                 (unsigned short)(0xF000 | (((c & 31) >> 1) << 8) | ((((c >> 5) & 31) >> 1) << 4) | (((c >> 10) & 31) >> 1)));
    }
    STATS->pal_loads++;
    return (uint8_t)s;
}

static const unsigned short *later_col_ix(short layer)
{
    return !later ? 0 : layer == 2 ? later->sc2_ix : later->sc3_ix;
}
static unsigned short later_layers(unsigned short normal)
{
    return later ? later->layers : normal;
}
/* the back layer's columns repeat every n columns (area 10's city): n, 0 none */
static short later_back_wrap(void) { return later ? (short)later->back_wrap : 0; }
#if __has_include("../engine/venice.h")
#include "../engine/venice.h"
#endif
/* the back layer's x: FF2's second layer's (cam2), or $DC6F while the area's band object lives (area 9:
 * type $2D shows BG2's skyline lines at half the second layer's x; scroll3 has one x for all its lines).
 * Stage 5's water (type $22) makes its line offsets ($DC6F-$DC7D) from the second layer's x copy before the
 * frame's camera moves it (venice.c water_update), and FF2's HDMA shows them on every water line; in areas
 * 13-14 BG2 shows on the water lines only, so the back layer takes that x (the line offset less its sway)
 * while the water lives, and the water cells' patterns (later_water) add the sways */
static unsigned short later_back_x(unsigned short cam2)
{
    short i;
    if (!later || (!later->back_desc && !later->nwater)) return cam2;
    for (i = 0; i < 14; i++) {
        if (!(enemies[i].flags & 0x80)) continue;
        if (enemies[i].desc == later->back_desc) return world.lv.wobble_y;
#ifdef WATER_DESC
        if (later->nwater && enemies[i].desc == WATER_DESC)
            return (unsigned short)(world.lv.wobble_y - data16(0x84F265u + 2u * water_lines.phase));
#endif
    }
    return cam2;
}

/* a later area whose street windows come in each colour state: the states (1: one page a window) */
static unsigned short later_win_states(void) { return later && later->win_states ? later->win_states : 1; }
/* the page in win_pal of window w in colour state st */
static unsigned short later_win_page(short w, short st)
{
    return later && later->win_states ? later->win_page[mulu16((unsigned short)w, later->win_states) + st] : (unsigned short)w;
}
/* a later area keyed by FF2's palette copies (area 4's palette object): the state a copy starts */
static void later_palette_copy(uint16_t src, uint16_t dst, short *want)
{
    if (!later || !later->pc_dst || dst != later->pc_dst || src < later->pc_src) return;
    if ((src - later->pc_src) % later->pc_step) return;
    *want = (short)((src - later->pc_src) / later->pc_step + 1);
}

static __attribute__((unused)) void later_queue(unsigned short ci, unsigned char st)
{
    __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");   /* the vblank takes queued cells */
    if (later_qn < LATER_QUEUE) { later_q[later_qn] = ci; later_qs[later_qn] = st; }
    if (later_qn <= LATER_QUEUE) later_qn++;
    __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
}

/* a sprite list is finished: the cells queued so far are drawn by the vblank that shows it */
static void later_ready(void)
{
    __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
    later_qready = later_qn;
    __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
#ifndef WATER_QUEUE
    if (water_q != 0xFF) { water_ready = water_q; water_q = 0xFF; }
#endif
}

/* a block copy in a later area: each cell it touches takes its next state */
#if defined(LATER_FAST) && !defined(LATER_COPY_C) && !defined(BREAK_ONE_FRAME)
/* A break's copies spread over frames: a broken wall's copy (LaterFast.kind bit 0,
 * build_later_fast.py) past this frame's LATER_SPREAD_CELLS of breaks' cells, or any break's while one waits, and a
 * copy sharing a break's cells (bit 1) while a break waits, are queued as records in sp_q; every other copy is applied
 * at once, as before. later_spread, once a frame before the frame's list is built, applies at most LATER_SPREAD_CELLS
 * waiting records in the copies' order, and all those of a copy LATER_SPREAD_LATE frames old (a copy of
 * LATER_SPREAD_LONG cells or more; a smaller one a frame sooner): each cell's state stepped, queued for the vblank
 * with that frame's list, its occluder with it, so tiles and occluders show together. A column streamed in after a
 * copy was queued (stream_columns: col_stamp) keeps the copy's kept cells (their map state, which the column took,
 * steps as the copy would have) and loses its other cells, as FF2's VRAM copy is lost when its column is streamed
 * again; an area switch drops what waits (the map is loaded again, the layers blank until it is).
 * (-DBREAK_ONE_FRAME: every copy in its own frame, as FF2; an asset folder without the kinds spreads nothing.) */
#define LATER_SPREAD
static const LaterArea *lf_area;                         /* the area lf_now is for (later - later_areas divides by the */
static const LaterFast *lf_now;                          /* struct's size: once an area) */
#ifndef LATER_SPREAD_CELLS
#define LATER_SPREAD_CELLS 20
#endif
#define SP_Q 32
typedef struct { unsigned short r, e, stamp; unsigned char j, keep, fr; } SpCopy;
static SpCopy sp_q[SP_Q];
static short sp_head, sp_n;
static unsigned short col_stamp[2][64], col_stamp_n = 1;   /* per layer (2, 3) and tilemap slot: the last stream's */
static short sp_budget;                                 /* frame sp_bfr's cells left before copies wait */
static unsigned short sp_bfr = 0xFFFF;                  /* (STATS->frame: a game frame's budget starts at its first use) */
static unsigned char sp_frame;                          /* later_spread's frames (SpCopy.fr: the copy's; counted only
                                                           while copies wait, so only their differences count) */
#ifndef LATER_SPREAD_LATE
#define LATER_SPREAD_LATE 3                             /* the most frames a cell is late (a long copy's) */
#endif
#ifndef LATER_SPREAD_LONG
#define LATER_SPREAD_LONG 60                            /* a copy of this many cells or more: LATER_SPREAD_LATE */
#endif
static __attribute__((noinline)) void later_apply(const LaterFast *lf, SpCopy *q, short n)
{
    const LaterRec *r = lf->rec + q->r, *const e = r + n;
    const char *const cells = (const char *)later->cells;
    const unsigned short *const occ0 = later->nocc ? lf->occ0 : 0, *const occv = lf->occv;
    const unsigned char keep = q->keep;
    const unsigned short stamp = q->stamp, lost = (unsigned short)(!keep && col_stamp_n != stamp);
    unsigned short q_ci[LATER_SPREAD_CELLS];
    unsigned char q_s[LATER_SPREAD_CELLS];
    short nq = 0;
    for (; r < e; r++) {
        const LaterCell *const cl = (const LaterCell *)(cells + r->off);
        const unsigned char *const nx = cl->next + r->pos;
        const unsigned short ci = r->ci, nc = r->nc;
        unsigned char s, s2;
        const unsigned short cs = col_stamp[cl->layer == 3][cl->col & 63];
        if (lost && (unsigned short)(cs - stamp) < 0x8000U && cs != stamp)
            continue;                                   /* its column streamed again since: the copy lost there */
        s = LATER_VSTATE[ci]; s2 = nx[mulu16(s, nc)];
        if (s2 != s) {
            LATER_VSTATE[ci] = s2;
            q_ci[nq] = ci; q_s[nq] = s2; nq++;
#ifndef OCC_RAM
            if (occ0 && cl->layer == 2 && sc2.loaded[cl->col & 63] == (short)cl->col && cl->row < OCC_TAB_ROWS)
                OCC_TAB[((cl->col & 63) << 5) + cl->row] = occv[occ0[ci] + s2];
#endif
        }
        if (keep) { s = LATER_MSTATE[ci]; LATER_MSTATE[ci] = nx[mulu16(s, nc)]; }
    }
    q->r = (unsigned short)(q->r + n);
    if (nq) {
        short qn, i;
        __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
        qn = later_qn;
        for (i = 0; i < nq; i++) {
            if (qn < LATER_QUEUE) { later_q[qn] = q_ci[i]; later_qs[qn] = q_s[i]; }
            if (qn <= LATER_QUEUE) qn++;
        }
        later_qn = qn;
        __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
    }
}
/* each frame copies wait (main.c, before build_objects; the frame's test is LATER_SPREAD_NOW's alone): the waiting
 * copies' records, the frame's LATER_SPREAD_CELLS at most less the breaks' cells applied at once this frame */
#ifdef SPREAD_LOG
/* a check build: per frame with copies waiting, the boot frame, the records applied and those still waiting */
typedef struct { unsigned long boot; unsigned short applied, left; } SpLog;
SpLog sp_log[128] __attribute__((used));
unsigned short sp_log_n __attribute__((used));
#endif
#define LATER_SPREAD_NOW() do { if (sp_n) later_spread(); } while (0)
static __attribute__((noinline)) void later_spread(void)
{
    const unsigned short fr = (unsigned short)STATS->frame;
    short budget = sp_bfr == fr ? sp_budget : LATER_SPREAD_CELLS;   /* what this frame's copies left */
    const LaterFast *lf = lf_now;                       /* (the area's: a copy waits) */
    sp_bfr = fr; sp_budget = LATER_SPREAD_CELLS;        /* (a copy after this in the frame: a fresh budget, as before) */
#ifdef SPREAD_LOG
    {
        SpLog *g = &sp_log[sp_log_n & 127];
        short k, w0 = 0, w1 = 0;
        for (k = 0; k < sp_n; k++) { const SpCopy *q = &sp_q[(sp_head + k) & (SP_Q - 1)]; w0 = (short)(w0 + q->e - q->r); }
        while (sp_n && (unsigned char)(sp_frame - sp_q[sp_head].fr) >= LATER_SPREAD_LATE) {   /* a copy LATER_SPREAD_LATE frames old: all of it now */
            SpCopy *q = &sp_q[sp_head];
            while (q->r < q->e) later_apply(lf, q, (short)(q->e - q->r > LATER_SPREAD_CELLS ? LATER_SPREAD_CELLS : q->e - q->r));
            sp_head = (short)((sp_head + 1) & (SP_Q - 1)); sp_n--;
        }
        while (sp_n && budget > 0) {
            SpCopy *q = &sp_q[sp_head];
            short n = (short)(q->e - q->r);
            if (n > budget) n = budget;
            later_apply(lf, q, n);
            budget = (short)(budget - n);
            if (q->r == q->e) { sp_head = (short)((sp_head + 1) & (SP_Q - 1)); sp_n--; }
        }
        for (k = 0; k < sp_n; k++) { const SpCopy *q = &sp_q[(sp_head + k) & (SP_Q - 1)]; w1 = (short)(w1 + q->e - q->r); }
        g->boot = STATS->boot_frame; g->applied = (unsigned short)(w0 - w1); g->left = (unsigned short)w1;
        sp_log_n++;
        sp_frame++;
        return;
    }
#endif
    while (sp_n && (unsigned char)(sp_frame - sp_q[sp_head].fr) >= LATER_SPREAD_LATE) {      /* a copy LATER_SPREAD_LATE frames old: all of it now */
        SpCopy *q = &sp_q[sp_head];
        while (q->r < q->e) later_apply(lf, q, (short)(q->e - q->r > LATER_SPREAD_CELLS ? LATER_SPREAD_CELLS : q->e - q->r));
        sp_head = (short)((sp_head + 1) & (SP_Q - 1)); sp_n--;
    }
    while (sp_n && budget > 0) {
        SpCopy *q = &sp_q[sp_head];
        short n = (short)(q->e - q->r);
        if (n > budget) n = budget;
        later_apply(lf, q, n);
        budget = (short)(budget - n);
        if (q->r == q->e) { sp_head = (short)((sp_head + 1) & (SP_Q - 1)); sp_n--; }
    }
    sp_frame++;
}
/* stream_columns' columns first..last of layer l, before it streams them (max at most), while copies wait: each one
 * it will stream (not loaded) stamped, so later_apply loses a waiting copy's other cells there (once a call, not a
 * column: the frames that stream many columns, a camera jump's or an area's start, take nothing more) */
#define LATER_STREAM_MARK(l, first, last, max) do { if (sp_n) later_stream_mark(l, first, last, max); } while (0)
static __attribute__((noinline)) void later_stream_mark(const Layer *l, short first, short last, short max)
{
    unsigned short *const st = col_stamp[l == &sc3];
    short c;
    ++col_stamp_n;
    for (c = first; c <= last && max; c++)
        if (l->loaded[c & 63] != c) { st[c & 63] = col_stamp_n; max--; }
}
/* later_copy's break copy j (kind set): queued in sp_q (1) when it is a break's past this frame's cells, or behind a
 * waiting break (a copy sharing its cells); a break's within this frame's cells counted and applied at once (0) */
static __attribute__((noinline)) short later_spread_take(const LaterFast *lf, short j, unsigned char keep)
{
    SpCopy *q;
    const short nr = (short)(lf->rec0[j + 1] - lf->rec0[j]);
    if (!lf->rec || lf->ncopies != later->ncopies || lf->ncells != later->ncells) return 0;
    if (lf->kind[j] & 1) {
        const unsigned short fr = (unsigned short)STATS->frame;
        if (sp_bfr != fr) { sp_bfr = fr; sp_budget = LATER_SPREAD_CELLS; }   /* the frame's first break */
        if (!sp_n && nr <= sp_budget) { sp_budget = (short)(sp_budget - nr); return 0; }
    } else if (!sp_n || !(lf->kind[j] & 2)) return 0;
    if (sp_n == SP_Q) {                                 /* (full: the oldest applied whole first) */
        SpCopy *o = &sp_q[sp_head];
        while (o->r < o->e)
            later_apply(lf, o, (short)(o->e - o->r > LATER_SPREAD_CELLS ? LATER_SPREAD_CELLS : o->e - o->r));
        sp_head = (short)((sp_head + 1) & (SP_Q - 1)); sp_n--;
    }
    q = &sp_q[(sp_head + sp_n) & (SP_Q - 1)];
    q->r = lf->rec0[j]; q->e = lf->rec0[j + 1]; q->j = (unsigned char)j; q->keep = keep; q->stamp = col_stamp_n;
    q->fr = (unsigned char)(nr >= LATER_SPREAD_LONG ? sp_frame : sp_frame - 1);   /* (a shorter one: a frame sooner) */
    if (q->r < q->e) sp_n++;
    return 1;
}
#else
static __attribute__((unused)) const LaterArea *lf_area;   /* (as above) */
static __attribute__((unused)) const LaterFast *lf_now;
#define LATER_SPREAD_NOW() ((void)0)
#define LATER_STREAM_MARK(l, first, last, max) ((void)0)
#endif
static void later_copy(const BgCopy *c)
{
    const LaterCopy *p = later->copies;
    short j, n = (short)later->ncopies, k;
    for (j = 0; j < n; j++, p++)
        if (p->dst_x == c->dst_x && p->dst_y == c->dst_y && p->src_x == c->src_x && p->src_y == c->src_y &&
            p->width == c->width && p->rows == c->rows && p->layer == c->layer) break;
    if (j == n) { STATS->bg_misses++; return; }
    STATS->bg_copies++;
    for (k = 0; k < 8 && later->nband; k++)             /* a copy taking a band group away */
        if (later->band_erase[k] == j) band_gone |= (unsigned char)(1u << k);
#if defined(LATER_FAST) && !defined(LATER_COPY_C)
    {   /* the copy's cells from its records (build_later_fast.py: no search of the cell's copy list, the cell's
         * place by its offset), each state stepped and its occluder from the table, as the loop below; the changes
         * queued for the vblank together, with the interrupts off once (the vblank takes only the cells of a
         * finished list, later_ready) */
        const LaterFast *lf;
        if (later != lf_area) { lf_area = later; lf_now = &later_fast[later - later_areas]; }
        lf = lf_now;
#ifdef LATER_SPREAD
        if (lf->kind && j < 256) {                     /* a break's, or one sharing its cells while copies wait: */
            const unsigned char k_ = lf->kind[j];       /* later_spread_take (no call for the others) */
            if (k_ && (sp_n || (k_ & 1)) && later_spread_take(lf, j, c->keep)) return;
        }
#endif
        if (lf->rec && lf->ncopies == later->ncopies && lf->ncells == later->ncells &&
            (j >= 256 || lf->rec0[j + 1] - lf->rec0[j] >= LATER_FAST_MIN)) {   /* (a copy of fewer cells: the loop below) */
            unsigned short q_ci[LATER_FAST_MAX];
            unsigned char q_s[LATER_FAST_MAX];
            short nq = 0;
            if (j < 256) {
                const LaterRec *r = lf->rec + lf->rec0[j], *const e = lf->rec + lf->rec0[j + 1];
                const char *const cells = (const char *)later->cells;
                const unsigned short *const occ0 = later->nocc ? lf->occ0 : 0, *const occv = lf->occv;
                const unsigned char keep = c->keep;
                for (; r < e; r++) {
                    const LaterCell *const cl = (const LaterCell *)(cells + r->off);
                    const unsigned char *const nx = cl->next + r->pos;
                    const unsigned short ci = r->ci, nc = r->nc;
                    unsigned char s = LATER_VSTATE[ci], s2 = nx[mulu16(s, nc)];
#ifdef LATER_FAST_CHECK   /* a check build: each record as the search finds it, each occluder as occ_entry makes it (hud_misses + 1000) */
                    if (cl != &later->cells[ci] || cl->ncopies != nc || cl->copies[r->pos] != (unsigned char)j) STATS->hud_misses += 1000;
                    else { unsigned short p_; for (p_ = 0; p_ < r->pos; p_++) if (cl->copies[p_] == (unsigned char)j) STATS->hud_misses += 1000; }
                    if (occ0 && cl->layer == 2) {
                        unsigned short st_;
                        for (st_ = 0; st_ < cl->nstates; st_++)
                            if (occv[occ0[ci] + st_] != occ_entry(*(const later_ulong *)&cl->look[st_ * 2])) STATS->hud_misses += 1000;
                    }
#endif
                    if (s2 != s) {
                        LATER_VSTATE[ci] = s2;
                        q_ci[nq] = ci; q_s[nq] = s2; nq++;
#ifndef OCC_RAM
                        if (occ0 && cl->layer == 2 && sc2.loaded[cl->col & 63] == (short)cl->col && cl->row < OCC_TAB_ROWS)
                            OCC_TAB[((cl->col & 63) << 5) + cl->row] = occv[occ0[ci] + s2];
#endif
                    }
                    if (keep) { s = LATER_MSTATE[ci]; LATER_MSTATE[ci] = nx[mulu16(s, nc)]; }
                }
            }
            if (nq) {
                short qn, i;
                __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
                qn = later_qn;
                for (i = 0; i < nq; i++) {
                    if (qn < LATER_QUEUE) { later_q[qn] = q_ci[i]; later_qs[qn] = q_s[i]; }
                    if (qn <= LATER_QUEUE) qn++;
                }
                later_qn = qn;
                __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
            }
            return;
        }
    }
#endif
#ifndef LATER_COPY_C
    {   /* each cell: its position in its own copy list, its state stepped, a change queued for the vblank (the
         * queue's count read and written once with the interrupts off) and its occluder; the area's tables
         * and the copy's index in registers, not reloaded from later after each volatile store
         * (-DLATER_COPY_C: the loop as written first) */
        const LaterCell *const cells = later->cells;
        const unsigned short *ix = later->cell_ix + p->cell0;
        const unsigned char jj = (unsigned char)j, keep = c->keep;
        const short occ_on = later->nocc != 0;
        for (k = j < 256 ? (short)p->ncells : 0; k > 0; k--) {   /* the cells' copy lists are bytes */
            const unsigned short ci = *ix++;
            const LaterCell *const cl = &cells[ci];
            const unsigned char *cp = cl->copies;
            const unsigned short nc = cl->ncopies;
            const unsigned char *nx;
            unsigned short pos;
            unsigned char s, s2;
            for (pos = 0; pos < nc && cp[pos] != jj; pos++) ;
            if (pos == nc) continue;
            nx = cl->next + pos;
            s = LATER_VSTATE[ci];
            s2 = nx[mulu16(s, nc)];
            if (s2 != s) {
                short qn;
                LATER_VSTATE[ci] = s2;
                __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");   /* the vblank takes queued cells */
                qn = later_qn;
                if (qn < LATER_QUEUE) { later_q[qn] = ci; later_qs[qn] = s2; }
                if (qn <= LATER_QUEUE) later_qn = (short)(qn + 1);
                __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
#ifndef OCC_RAM
                if (cl->layer == 2 && occ_on && sc2.loaded[cl->col & 63] == (short)cl->col)
                    occ_cell((short)cl->col, (short)cl->row, *(const later_ulong *)&cl->look[s2 * 2]);
#endif
            }
            if (keep) { s = LATER_MSTATE[ci]; LATER_MSTATE[ci] = nx[mulu16(s, nc)]; }
        }
    }
#else
    for (k = 0; k < (short)p->ncells; k++) {
        unsigned short ci = later->cell_ix[p->cell0 + k];
        const LaterCell *cl = &later->cells[ci];
        short pos;
        unsigned char s, s2;
        for (pos = 0; pos < cl->ncopies && cl->copies[pos] != j; pos++) ;
        if (pos == cl->ncopies) continue;
        s = LATER_VSTATE[ci];
        s2 = cl->next[mulu16(s, cl->ncopies) + pos];
        if (s2 != s) {
            LATER_VSTATE[ci] = s2;
            later_queue(ci, s2);
#ifndef OCC_RAM                                  /* the occluder as the vblank that shows this frame's list draws the cell */
            if (cl->layer == 2 && later->nocc && sc2.loaded[cl->col & 63] == (short)cl->col)
                occ_cell((short)cl->col, (short)cl->row, *(const later_ulong *)&cl->look[s2 * 2]);
#endif
        }
        if (c->keep) { s = LATER_MSTATE[ci]; LATER_MSTATE[ci] = cl->next[mulu16(s, cl->ncopies) + pos]; }
    }
#endif
}

/* stage 5's water (type $22): FF2 scrolls BG2's lines below the object's y by sways that follow the frame
 * clock (venice.c); its back-layer cells come in 17 states, 0 the map's own and 1 + q the lines in sway
 * pattern q = (p >> 2) * 2 + (p & 3 != 0) of phase p (water_lines.phase). Each list: the pattern while the
 * object lives (else 0); a change sets every water cell's state and queues those whose columns are loaded
 * (the rest take it as they stream in, later_column) */
#if __has_include("../engine/venice.h")
#include "../engine/venice.h"
#endif
#if defined(WATER_DESC) && !defined(WATER_QUEUE) && defined(__mc68000__)
/* every water cell's state (both copies) s, by one dbra loop out of build_objects (nwater > 0; cell indexes
 * below 32768) */
static __attribute__((noinline)) void water_set(unsigned char s)
{
    const unsigned short *wc = later->water_cells;
    short k = (short)(later->nwater - 1);
    __asm__ volatile("1:\tmove.w (%0)+,%%d0\n\tmove.b %2,0(%3,%%d0.w)\n\tmove.b %2,0(%4,%%d0.w)\n\tdbra %1,1b"
                     : "+&a"(wc), "+&d"(k) : "d"(s), "a"(LATER_MSTATE), "a"(LATER_VSTATE) : "d0", "cc", "memory");
}
#endif
static void later_water(void)
{
#ifdef WATER_DESC
    short i;
    unsigned char s = 0;
    if (!later->nwater) return;
    for (i = 0; i < 14; i++)
        if ((enemies[i].flags & 0x80) && enemies[i].desc == WATER_DESC) {
            unsigned char p = water_lines.phase;
            s = (unsigned char)(((p >> 2) << 1) + ((p & 3) ? 2 : 1));
            break;
        }
    if (s == water_state) return;
    water_state = s;
#if !defined(WATER_QUEUE) && defined(__mc68000__)
    water_set(s);
#else
    for (i = 0; i < (short)later->nwater; i++) {
        unsigned short ci = later->water_cells[i];
        const LaterCell *cl = &later->cells[ci];
        LATER_VSTATE[ci] = LATER_MSTATE[ci] = s;
#ifdef WATER_QUEUE
        if (sc3.loaded[cl->col & 63] == (short)cl->col) later_queue(ci, s);
#else
        (void)cl;
#endif
    }
#endif
#ifndef WATER_QUEUE
    water_q = s;                                 /* drawn whole by the vblank that shows this list (water_vblank) */
#endif
#endif
}
#ifndef WATER_QUEUE
/* the water cells whose columns scroll3 holds, in the pattern drawn, as later_draw draws queued cells */
static void water_vblank(void)
{
    volatile unsigned char *t = (volatile unsigned char *)sc3.ram;
    unsigned char s = water_draw;
    short i;
    short c = 0, ok = 0;
    const volatile short *col = water_col;
    const volatile unsigned short *off = water_off;
    const later_ulong *const volatile *look = water_look;
    for (i = 0; i < water_n; i++, col++, off++, look++) {   /* the loaded test once per run of one column */
        if (!i || *col != c) { c = *col; ok = sc3.loaded[c & 63] == c; }
        if (ok) *(volatile unsigned long *)(t + *off) = (*look)[s];
    }
    water_draw = 0xFF;
}
#endif

static void later_put(Layer *l, const LaterCell *cl, unsigned char s, short slot);
/* a band cell's column also written ahead into the slots of the band's next move (later_depart_vblank) */
static void dep_put_ahead(const Layer *l, const LaterCell *cl, unsigned char st)
{
    short k, s;
    if (l != &sc2 || cl->layer == 3) return;
    if (cl->layer == 2 && (cl->row >= later->dep_rows ||
        ((short)cl->col >= (short)later->dep_c0 && (short)cl->col < (short)(later->dep_c0 + later->dep_n)))) return;
    for (k = 64 - DEP_JUMP; k <= DEP_JUMP; k += 2 * DEP_JUMP - 64) {   /* dep_r - DEP_JUMP, dep_r + DEP_JUMP */
        s = (short)((cl->col + dep_r + k) & 63);
        if (dep_loaded[s] == (short)cl->col) later_put(&sc2, cl, st, s);
    }
}
/* one cell of a layer's tilemap in the slot that holds its column (cell_slot) */
static inline unsigned long later_at(const Layer *l, const LaterCell *cl, short slot)
{
    short sh = l->rows_per_chunk == 16 ? 4 : 3;   /* rows kept together: 16 (scroll2) or 8 (scroll3) */
    return l->ram + mulu16((unsigned short)slot, l->col_bytes) + mulu16((unsigned short)(cl->row >> sh), l->chunk_bytes) +
           ((cl->row & (l->rows_per_chunk - 1)) << 2);
}
static void later_put(Layer *l, const LaterCell *cl, unsigned char s, short slot)
{
    unsigned long at = later_at(l, cl, slot);
    *(volatile unsigned long *)at = *(const later_ulong *)&cl->look[s * 2];
#ifdef OCC_RAM                                   /* a check: the occluder as the tilemap is written */
    if (l == &sc2 && later->nocc) occ_cell((short)cl->col, (short)cl->row, *(const later_ulong *)&cl->look[s * 2]);
#endif
}

/* in the vblank that shows a finished list: the cells queued up to it whose columns the tilemaps hold
 * (cells queued by the next game frame, begun before this vblank, wait for its list) */
static void later_draw(void)
{
    short i, n = later_qdraw, k;
    if (!later) { later_qn = later_qready = later_qdraw = 0; return; }
    if (later_qn > LATER_QUEUE) {
#ifndef WATER_QUEUE
        water_q = water_ready = water_draw = 0xFF;   /* every cell in its newest state below, as the queue's drop */
#endif
        for (i = 0; i < (short)later->ncells; i++) {
            const LaterCell *cl = &later->cells[i];
            Layer *l = cl->layer == 3 ? &sc3 : &sc2;
            short k = cell_slot(l, cl);
            if (k) later_put(l, cl, LATER_VSTATE[i], (short)(k - 1));
            if (dep_on) dep_put_ahead(l, cl, LATER_VSTATE[i]);
        }
        later_qn = later_qready = later_qdraw = 0;
        return;
    }
    if (!dep_on && sc2.col_bytes == 64 && sc2.chunk_bytes == 0x1000 && sc2.rows_per_chunk == 16 &&
        sc3.col_bytes == 32 && sc3.chunk_bytes == 0x800 && sc3.rows_per_chunk == 8) {
        /* no departure band (cell_slot: the column's own slot, the band's cells none) and the tilemaps' usual
         * layout: each cell's address by shifts (later_put's sums), the tables in registers */
        const LaterCell *const cells = later->cells;
        const unsigned long ram2 = sc2.ram, ram3 = sc3.ram;
        for (i = 0; i < n; i++) {
            const LaterCell *const cl = &cells[later_q[i]];
            const unsigned short col = cl->col, row = cl->row, s = col & 63;
            unsigned long at;
#ifdef PRES_LATER   /* a check: the cell's slot and address as cell_slot / later_at give them (pres_bad counts misses) */
            const Layer *const l_ = cl->layer == 3 ? &sc3 : &sc2;
            const short k_ = cell_slot(l_, cl);
#define LATER_DRAW_SKIP { if (k_) STATS->pres_bad++; continue; }
#else
#define LATER_DRAW_SKIP continue;
#endif
            if (cl->layer == 3) {
                if (sc3.loaded[s] != (short)col) LATER_DRAW_SKIP
                at = ram3 + (s << 5) + ((unsigned long)(row >> 3) << 11) + ((row & 7) << 2);
            } else {
                if (cl->layer == 4 || sc2.loaded[s] != (short)col) LATER_DRAW_SKIP
                at = ram2 + (s << 6) + ((unsigned long)(row >> 4) << 12) + ((row & 15) << 2);
            }
#undef LATER_DRAW_SKIP
#ifdef PRES_LATER
            if (!k_ || later_at(l_, cl, (short)(k_ - 1)) != at) STATS->pres_bad++;
#endif
            *(volatile unsigned long *)at = *(const later_ulong *)&cl->look[later_qs[i] * 2];
#ifdef OCC_RAM
            if (cl->layer != 3 && later->nocc) occ_cell((short)col, (short)row, *(const later_ulong *)&cl->look[later_qs[i] * 2]);
#endif
        }
    } else
    for (i = 0; i < n; i++) {
        const LaterCell *cl = &later->cells[later_q[i]];
        Layer *l = cl->layer == 3 ? &sc3 : &sc2;
        short k = cell_slot(l, cl);
        if (k) later_put(l, cl, later_qs[i], (short)(k - 1));
        if (dep_on) dep_put_ahead(l, cl, later_qs[i]);
    }
    for (k = 0; i < later_qn; i++, k++) { later_q[k] = later_q[i]; later_qs[k] = later_qs[i]; }
    later_qn = k;
    later_qready = (short)(later_qready > n ? later_qready - n : 0);
    later_qdraw = 0;
}

/* a column just streamed in (the stage map's look): its cells as the map holds them */
static void later_column(Layer *l, short c)
{
    short layer = l == &sc2 ? 2 : 3, lo = 0, hi = (short)later->ncells - 1, i;
    if (layer == 2) dep_loaded[c & 63] = -1;     /* the slot's band rows written over */
    while (lo <= hi) {                         /* the first cell at (layer, c) or after */
        short mid = (short)((lo + hi) >> 1);
        const LaterCell *cl = &later->cells[mid];
        if (cl->layer < layer || (cl->layer == layer && (short)cl->col < c)) lo = (short)(mid + 1);
        else hi = (short)(mid - 1);
    }
    for (i = lo; i < (short)later->ncells; i++) {
        const LaterCell *cl = &later->cells[i];
        unsigned char s;
        if (cl->layer != layer || (short)cl->col != c) break;
        s = LATER_MSTATE[i];
        LATER_VSTATE[i] = s;
        if (s) later_put(l, cl, s, (short)(c & 63));
    }
    if (layer == 2 && later->nocc) {           /* the column's occluders */
        unsigned long at = sc2.ram + mulu16((unsigned short)(c & 63), sc2.col_bytes);
        short r;
        for (r = 0; r < sc2.rows && r < OCC_TAB_ROWS; r++)
            occ_cell(c, r, *(volatile unsigned long *)(at + ((r >> 4) ? mulu16((unsigned short)(r >> 4), sc2.chunk_bytes) : 0)
                                                     + ((r & 15) << 2)));
    }
}
#else
/* an asset folder without the later areas: stage 1 alone, as before them */
#define FRAMES2 0
static void later_water(void) { }
static const void *const later = 0;
static const unsigned char *cur_pal_map = pal_map;
static volatile short later_qn, later_qready;
static short later_qdraw;
static const StageArea *stage_area(short a) { return a >= 0 && a < STAGE_AREAS ? &stage_areas[a] : 0; }
static uint8_t later_gfx_alloc(unsigned long a) { (void)a; STATS->gfx_misses++; return 0xFF; }
static inline const Frame *frame_at(unsigned short i) { return &frames[i]; }
static int later_switch(short a) { (void)a; return 0; }
static int later_area_sprites(unsigned short *d) { (void)d; return 0; }
static void later_pals_copy(unsigned short *d, const unsigned short *ix, short n) { (void)d; (void)ix; (void)n; }
static const unsigned short *later_pal_ix(short k) { (void)k; return 0; }
static const unsigned char *later_cells_bix(short a, const unsigned char **blk) { (void)a; *blk = 0; return 0; }
static unsigned long pal_used;
static uint8_t later_pal_slot(uint8_t id) { (void)id; return 0xFF; }
static void later_pal48(void) { }
static unsigned short later_layers(unsigned short normal) { return normal; }
static const unsigned short *later_col_ix(short layer) { (void)layer; return 0; }
static short later_back_wrap(void) { return 0; }
static unsigned short later_back_x(unsigned short cam2) { return cam2; }
static unsigned short later_win_states(void) { return 1; }
static unsigned short later_win_page(short w, short st) { (void)st; return (unsigned short)w; }
static void later_palette_copy(uint16_t src, uint16_t dst, short *want) { (void)src; (void)dst; (void)want; }
static void later_copy(const BgCopy *c) { (void)c; }
static void later_draw(void) { }
static void later_ready(void) { }
static void later_column(Layer *l, short c) { (void)l; (void)c; }
#define LATER_STREAM_MARK(l, first, last, max) ((void)0)
#define LATER_SPREAD_NOW() ((void)0)
#endif

/* the bonus stages' messages ($82:C9B8 clears FF2's buffer, $82:C9CC writes a string into it, $82:C991
 * sends it to BG3 rows 7-8): the variant (string, column, attribute) the car's code writes is looked up
 * in car_text (build_stage_cards.py --car) and drawn on scroll1 rows 11-12 in the vblank after the send.
 * The column and attribute are the car's code's: BREAK CAR! / BREAK DRUM! blink between attributes
 * $20 and $30 by the parity of the object's +97, the winner's message is at its +A1. */
#if __has_include("cards_assets.h")
#define CAR_TEXT_ROW 11
#ifndef RESCUE_TEXTS                            /* cards built without --rescue */
#define RESCUE_TEXTS 0
#define RESCUE_PALS 0
#define RESCUE_ROW 14
static const unsigned short rescue_cells[1], rescue_pal[1];
#endif
static short car_pend = -1, car_want = -1, car_shown = -1;   /* variant: written, sent, drawn (-1 blank) */
/* the winner's count-down ($82:D08F: the five digits of $D8D7-$D8D5 at the message buffer's byte offset
 * $D8D8, rows 2-3, i.e. BG3 rows 9-10, palette $10): written, then sent with the message ($82:C991);
 * cnt_want is what the vblank draws (car_count_cells), cnt_seq counts its changes */
static uint8_t cnt_pend[6], cnt_want[6];        /* FF2 column (0xFF none), five digits */
static volatile short cnt_seq, cnt_seq_shown;
static void car_count_cells(void);
/* FF2's GO sign: $82:9AD5 queues three BG3 rows of an entry of $82:E5BA (a = X: 0 the letters GO, $18 /
 * $30 / $48 the right / down / up arrow, $60 blank) at the VRAM word $D62B for the next NMI. Each call is
 * queued with the position it was made at ($82:9A3D blanks the old position before it sets a new one)
 * and drawn by the vblank that shows the list of its game frame: scroll1 row 4 + BG3 row, column
 * 8 + 3 x BG3 column / 2 (build_stage_cards.py --go). go_screen is the sign as the frame leaves it
 * (the check build's presentation hash). */
#if GO_ENTRIES
#define GO_QUEUE 4
static unsigned short go_q[GO_QUEUE];           /* entry << 12 | BG3 word offset */
static volatile short go_qn, go_qready;
static unsigned short go_screen = 0xFFFF;       /* entry << 12 | offset of the sign shown, 0xFFFF none */
static void go_write(unsigned short v)
{
    short e = (short)(v >> 12), r, c;
    unsigned short o = v & 0x3FF;
    const unsigned short *q = &go_cells[mulu16((unsigned short)e, 3 * 6 * 2)];
    unsigned long at = 0x900000UL + (unsigned long)((4 + (o >> 5)) + ((8 + ((o & 31) >> 1) * 3) << 5)) * 4;
    for (r = 0; r < 3; r++, at += 4)
        for (c = 0; c < 6; c++, q += 2) {
            volatile unsigned short *t = (volatile unsigned short *)(at + ((unsigned long)c << 7));
            t[0] = q[0]; t[1] = q[1];
        }
}
static void go_trace(uint16_t a)
{
    unsigned short v = (unsigned short)(((a / 0x18) << 12) | ((world.lv.go_pos - 0x4C00) & 0x3FF));
    go_screen = (a >> 3) == 0x60 >> 3 ? 0xFFFF : v;
    __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
    if (go_qn < GO_QUEUE) go_q[go_qn++] = v;
    __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
}
static short go_qdraw;
static void go_ready(void) { go_qready = go_qn; }   /* with the list: its base by the next vblank */
static void go_stash(void) { go_qdraw = go_qready; }
static void go_vblank(void)
{
    short i, n = go_qdraw;
    if (!n) return;
    for (i = 0; i < n; i++) go_write(go_q[i]);
    for (i = n; i < go_qn; i++) go_q[i - n] = go_q[i];
    go_qn = (short)(go_qn - n);
    go_qready = (short)(go_qready > n ? go_qready - n : 0);
    go_qdraw = 0;
}
/* an area's switch: the sign blanked where it shows (FF2's $82:9A32 stops the timer; its screen is off and
 * the area's load ends with the sign gone, as its blink always ends) and anything queued dropped */
static void go_reset(void)
{
    __asm__ volatile("move.w #0x2700,%%sr" : : : "memory");
    go_qn = go_qready = go_qdraw = 0;
    __asm__ volatile("move.w #0x2000,%%sr" : : : "memory");
    if (go_screen != 0xFFFF) go_write((unsigned short)(4 << 12 | (go_screen & 0x3FF)));
    go_screen = 0xFFFF;
}
#else
static const unsigned short go_screen = 0xFFFF;
static void go_trace(uint16_t a) { (void)a; }
static void go_ready(void) { }
static void go_stash(void) { }
static void go_vblank(void) { }
static void go_reset(void) { }
#endif
static void later_trace(uint32_t pc, uint16_t a)
{
    short i, k;
    if (pc == 0x829AD5) { go_trace(a); return; }
    if (pc == 0x82C9B8) { car_pend = -1; cnt_pend[0] = 0xFF; if (car_want >= CAR_TEXTS) car_want = -1; return; }
    if (pc == 0x82D08F) {
        cnt_pend[0] = (uint8_t)((world.lv.bonus_tally[9] >> 1) & 31);
        for (i = 0; i < 5; i++) cnt_pend[1 + i] = hud_car_digit(&world.lv.bonus_tally[6], i);
        return;
    }
    if (pc == 0x82C718) {                          /* area 22's clear text, sent: attribute $24 / $28 by $ADC8 bit 4 */
        if (RESCUE_TEXTS) car_want = (short)(CAR_TEXTS + ((world.tick_a & 0x10) ? 1 : 0));
        return;
    }
    if (pc == 0x82C991) {
        car_want = car_pend;
        for (i = 0; i < 6 && cnt_pend[i] == cnt_want[i]; i++) ;
        if (i < 6) { for (i = 0; i < 6; i++) cnt_want[i] = cnt_pend[i]; cnt_seq++; }
        return;
    }
    if (pc != 0x82C9CC || !CAR_TEXTS) return;
    {
        const Enemy *e = 0;
        unsigned short x = 0, y = 0x20;
        for (i = 0; i < 14; i++)
            if ((enemies[i].flags & 0x80) && enemies[i].type == 0x10) { e = &enemies[i]; break; }
        switch (a) {
        case 0xFA36: x = 0x0C; break;
        case 0xFA42: x = 0x10; y = e && (e->script & 1) ? 0x30 : 0x20; break;
        case 0xFA72: x = 0x0E; y = e && (e->script & 1) ? 0x30 : 0x20; break;
        case 0xFA4D: x = 0x16; break;
        case 0xFA53: x = 0x16; y = 0x28; break;
        case 0xFA59: x = 0x10; y = 0x30; break;
        default: x = e ? e->fa1 : 0; break;                /* $FA63, $FA6B: the winner's */
        }
        for (k = 0; k < CAR_TEXTS; k++)
            if (car_text_key[k] == (((unsigned long)a << 8) | x) && car_text_attr[k] == y) break;
        car_pend = k < CAR_TEXTS ? k : -1;
    }
}
/* the messages' palettes into the scroll1 page `d` (palettes CARDS_PAL0 on) when area a is a bonus
 * stage; the words now in use, 0 when nothing was loaded */
static unsigned short later_text_pals(short a, unsigned short *d)
{
    short i;
    car_pend = car_want = -1;                       /* the rows drawn are blanked by the vblank */
    cnt_pend[0] = 0xFF;
    if (cnt_want[0] != 0xFF) { cnt_want[0] = 0xFF; cnt_seq++; }
    if (a == 22 && RESCUE_PALS) {
        for (i = 0; i < RESCUE_PALS * 16; i++) d[CARDS_PAL0 * 16 + i] = rescue_pal[i];
        return (unsigned short)((CARDS_PAL0 + RESCUE_PALS) * 16);
    }
    if (!CAR_TEXT_PALS || (a != 6 && a != 11)) return 0;
    for (i = 0; i < CAR_TEXT_PALS * 16; i++) d[CARDS_PAL0 * 16 + i] = car_text_pal[i];
    return (unsigned short)((CARDS_PAL0 + CAR_TEXT_PALS) * 16);
}
static short car_row_shown = CAR_TEXT_ROW;      /* the scroll1 row the variant shown was drawn at */
static void car_text_draw(void)
{
    short r, c, row = CAR_TEXT_ROW;
    const unsigned short *q = 0;
    if (car_want >= CAR_TEXTS) {                  /* area 22's clear text */
        q = &rescue_cells[mulu16((unsigned short)(car_want - CAR_TEXTS), 2 * 48 * 2)];
        row = RESCUE_ROW;
    } else if (car_want >= 0) q = &car_text_cells[mulu16((unsigned short)car_want, 2 * 48 * 2)];
    if (car_shown >= 0 && car_row_shown != row) {  /* the rows shown before, blanked */
        for (r = 0; r < 2; r++)
            for (c = 0; c < 48; c++) {
                volatile unsigned short *t = (volatile unsigned short *)(0x900000UL + (unsigned long)(car_row_shown + r + ((8 + c) << 5)) * 4);
                t[0] = 0x4bff; t[1] = 0;
            }
    }
    car_shown = car_want;
    car_row_shown = row;
    for (r = 0; r < 2; r++)
        for (c = 0; c < 48; c++) {
            volatile unsigned short *t = (volatile unsigned short *)(0x900000UL + (unsigned long)(row + r + ((8 + c) << 5)) * 4);
            if (q) { t[0] = q[0]; t[1] = q[1]; q += 2; }
            else { t[0] = 0x4bff; t[1] = 0; }
        }
    if (cnt_seq != cnt_seq_shown) car_count_cells();
}
#else
static short car_want = -1, car_shown = -1;
static const short cnt_seq = 0, cnt_seq_shown = 0;
static const unsigned short go_screen = 0xFFFF;
static void go_ready(void) { }
static void go_stash(void) { }
static void go_vblank(void) { }
static void go_reset(void) { }
static void later_trace(uint32_t pc, uint16_t a) { (void)pc; (void)a; }
static unsigned short later_text_pals(short a, unsigned short *d) { (void)a; (void)d; return 0; }
static void car_text_draw(void) { }
#endif

/* the vblank's later-area work: copied cells (`fresh`: this vblank shows a finished game list), the
 * bonus stages' messages */
#if __has_include("later_assets.h")
/* Area 9's departure (type $34, desc dep_desc): FF2 shows BG1's lines 0-151 at the object's x ($DC71 /
 * $DC73) while it slides from the camera's x to $100, the columns it passes refreshed with the second
 * train (build_later_areas.py build_depart). Here: scroll2's row scroll for those lines (CPS-A video
 * control bit 0, the table in OTHER_RAM, raster line = FF2 line + 16), the band's rows 0..dep_rows-1 of
 * the columns it shows written into their tilemap slots (the camera's columns keep the rows below; the
 * camera does not move meanwhile), the band's palettes in scroll2 palettes 16-31 (the half the camera's
 * window at the area's end does not use). Made with the list (later_depart_frame), shown by its vblank. */
static void later_depart_frame(void)
{
    short i, x = -1;
    if (!later || !later->dep_desc) { dep_pend = -1; return; }   /* another area: the band off */
    for (i = 0; i < 14; i++)
        if ((enemies[i].flags & 0x80) && enemies[i].desc == later->dep_desc) { x = (short)(((unsigned long)enemies[i].x * 3) >> 1); break; }
    if (x >= 0 && dep_pend < 0) {                   /* its palettes, with the list that first shows it */
        for (i = 0; i < 256; i++) pal_src[2][256 + i] = later->dep_pal[i];
        pal_ver[2]++;
        win_half[1] = -1;                           /* the window palettes again once it is over */
    }
    dep_pend_off = (short)(x - sc2.sx);
    dep_pend = x;
}
static void later_depart_stash(void) { dep_x = dep_pend; dep_off = dep_pend_off; }
/* The band's rows of column c into tilemap slot s: the second train's columns, the street's own, blank
 * outside the map; then the copied cells in those rows */
static void dep_load(short c, short s)
{
    short n = (short)later->dep_rows, i;
    unsigned long at = sc2.ram + mulu16((unsigned short)s, sc2.col_bytes);
    if (c >= (short)later->dep_c0 && c < (short)(later->dep_c0 + later->dep_n))
        copy_longs((volatile unsigned long *)at, (const later_ulong *)(later->dep_cols + mulu16((unsigned short)(c - later->dep_c0), (unsigned short)(n * 2))), n);
    else if (c >= 0 && c < sc2.ncols) {
        if (dep_loaded[s] >= 0 || sc2.loaded[s] != c)
            copy_longs((volatile unsigned long *)at, (const later_ulong *)col_words(&sc2, c), n);
    } else
        fill_longs((volatile unsigned long *)at, (unsigned long)sc2.blank << 16, n);
    dep_loaded[s] = c;
    dep_touched[s] = 1;
    for (i = 0; i < (short)later->ncells; i++) {          /* the copied cells in the band's rows, into slot s */
        const LaterCell *cl = &later->cells[i];
        if ((cl->layer != 2 && cl->layer != 4) || (short)cl->col != c || !LATER_VSTATE[i]) continue;
        if (cl->layer == 4 || (cl->row < later->dep_rows && !(c >= (short)later->dep_c0 && c < (short)(later->dep_c0 + later->dep_n))))
            later_put(&sc2, cl, LATER_VSTATE[i], s);
        else if (cl->row >= later->dep_rows && sc2.loaded[c & 63] == c)
            later_put(&sc2, cl, LATER_VSTATE[i], (short)(c & 63));
    }
}
/* The CPS-A draws a scroll2 line from the 49 tiles it fetched for the line's row from scroll2's x (JTCPS1:
 * jtcps1_dma.v LAST_SCR2; jtcps1_tilemap.v starts the line at fetched tile ((x & 15) + row scroll) >> 4),
 * so (x & 15) + a line's row scroll offset, mod 1024, stays below 384. The band's lines and the street's
 * differ by d, the band's offset from the street in the tilemap: d in -DEP_WIN..0 puts scroll2's x on the
 * band (the street's lines at -d), d in 0..DEP_WIN keeps it on the street (the band's lines at d). Past
 * DEP_WIN the band's columns move to other slots (dep_r, d by DEP_JUMP tiles): 28 slots on, disjoint
 * from the 28 it shows, so the moved columns are written ahead (DEP_PRE) while the old ones show. MAME
 * adds x and the offset the same either way and shows the same pixels. */
static short dep_d;                       /* later_depart_regs: the band's offset this vblank shows */
/* the registers first (row scroll table, video control, sc2_x_add for scroll2's x): a model that draws line by
 * line applies a register from the next line on, so they are written at the vblank's start, before the cells */
static void later_depart_regs(void)
{
    short x = dep_x, i, d;
    if (x < 0) {
        if (!dep_on) return;
        CPSA(CPSA_VIDEOCONTROL) = 0x003e;
        sc2_x_add = 0;
        for (i = 0; i < 64; i++) {
            if (dep_touched[i]) { sc2.loaded[i] = NOT_LOADED; dep_touched[i] = 0; }
            dep_loaded[i] = -1;
        }
        sc2.ok_first = NOT_LOADED;
        dep_on = 0;
        dep_r = 0;
        dep_d_shown = 0x7FFF;
        return;
    }
    if (!dep_on) { for (i = 0; i < 64; i++) dep_loaded[i] = -1; dep_r = 0; dep_on = 1; }
    d = (short)(((dep_off + (dep_r << 4) + 512) & 1023) - 512);
    if (d < -DEP_WIN) { dep_r = (short)((dep_r + DEP_JUMP) & 63); d = (short)(d + (DEP_JUMP << 4)); }
    else if (d > DEP_WIN) { dep_r = (short)((dep_r - DEP_JUMP) & 63); d = (short)(d - (DEP_JUMP << 4)); }
    dep_d = d;
    if (d != dep_d_shown) {                          /* the row scroll table: raster lines 0-167 (FF2's 0-151) */
        volatile unsigned short *t = (volatile unsigned short *)OTHER_RAM;
        unsigned short band = d > 0 ? (unsigned short)d : 0, street = d < 0 ? (unsigned short)-d : 0;
        sc2_x_add = d < 0 ? d : 0;
        for (i = 0; i < 168; i++) t[i] = band;
        for (; i < 256; i++) t[i] = street;
        CPSA(0x20) = 0;
        CPSA(CPSA_VIDEOCONTROL) = 0x003f;
        dep_d_shown = d;
    }
}
/* then the band's columns: those shown at dep_r, and the slots after the next move */
static void later_depart_vblank(void)
{
    short x = dep_x, c, c0, c1, left = 4, d = dep_d;
    if (x < 0) return;
    c0 = (short)((x >> 4) - 1);
    c1 = (short)(((x + SCREEN_W) >> 4) + 1);
    for (c = c0; c <= c1 && left; c++) {
        short s = (short)((c + dep_r) & 63);
        if (dep_loaded[s] != c) { dep_load(c, s); left--; }
    }
    if (left && (d < DEP_PRE - DEP_WIN || d > DEP_WIN - DEP_PRE)) {    /* the slots after the next move */
        short r = (short)((d < 0 ? dep_r + DEP_JUMP : dep_r - DEP_JUMP) & 63);
        for (c = c0; c <= c1 && left; c++) {
            short s = (short)((c + r) & 63);
            if (dep_loaded[s] != c) { dep_load(c, s); left--; }
        }
    }
}
#else
static void later_depart_frame(void) { }
static void later_depart_stash(void) { }
static void later_depart_vblank(void) { }
static void later_depart_regs(void) { }
#endif

/* the vblank that writes a game list's base: what the list's frame queued, for the next vblank */
static void later_stash(void)
{
    later_qdraw = later_qready;
#ifdef WATER_FAST
    if (water_ready != 0xFF) { water_draw = water_ready; water_ready = 0xFF; }
#endif
    later_depart_stash();
    go_stash();
}
static void later_vblank(short fresh)
{
    if (fresh) later_depart_vblank();
    if (fresh && later_qdraw) later_draw();
#ifdef WATER_FAST
    if (fresh && water_draw != 0xFF) water_vblank();
#endif
    if (fresh) go_vblank();
    if (car_want != car_shown || cnt_seq != cnt_seq_shown) car_text_draw();
}

/* FF2's sprite priority: every object is drawn with the OAM priority bits of its +29 (draw word), set
 * for all objects by the area header and the level script's op $0A (`World.draw_reset`): $2000 (the
 * usual) puts the sprites behind BG1's and BG2's high-priority pixels, $3000 (area 5 from its shutter
 * on, the car, part of area 16) in front of them. CPS-1 draws scroll2's front pixels over every sprite
 * by the CPS-B priority masks, so with $3000 the masks are cleared (the sprites in front of all of
 * scroll2, as FF2's are) and set again with $2000. An object that keeps $2000 while the level is $3000
 * (an entrance from behind scenery, the stage 2 boss's) is drawn in front as the players are. */
static short sprite_front = -1;           /* the masks cleared: 1, set: 0, not written yet: -1 */
static void later_sprite_priority(void)
{
    static const unsigned short masks[4] = PRIORITY_MASKS;
    short want = (world.draw_reset & 0x3000) == 0x3000, i;
    /* an object FF2 draws at 3 under a level at 2 (area 10's end: the players hopping off the train,
     * camera program 38) is in front of the high-priority pixels too: the masks are cleared and the
     * objects at 2 are held back behind the occluders, as under a level at 3. The 17 objects' draw
     * words are ored first (one unrolled pass; world.players[k] is &players[k] or 0): without a $1000
     * bit none is at 3, and the flags and pointers are read only when one is */
    if (!want) {
        unsigned short any = (unsigned short)(players[0].draw | players[1].draw | players[2].draw);
        for (i = 0; i < 14; i++) any |= enemies[i].draw;
        if (any & 0x1000) {
            const Enemy *e = enemies;
            for (i = 0; !want && i < 3; i++)
                if (world.players[i] && (world.players[i]->flags & 0x80) && (world.players[i]->draw & 0x3000) == 0x3000) want = 1;
            for (i = 0; !want && i < 14; i++, e++)   /* the priority first: it is rarely 3, the flags are read only then */
                if ((e->draw & 0x3000) == 0x3000 && (e->flags & 0x80)) want = 1;
        }
    }
#ifdef OCC_MARK
    want = 0;                            /* a check: the street's front pixels over the sprites (the occluders) */
#endif
    if (want == sprite_front || (sprite_front < 0 && !want)) { if (sprite_front < 0) sprite_front = 0; return; }
    sprite_front = want;
    for (i = 0; i < 4; i++) CPSB_Q(CPSB_PRIO0 + 2 * i, want ? 0 : masks[i]);   /* the next vblank's */
}

/* An object FF2 still draws with priority 2 while the level is at 3 (the enemies waiting behind area
 * 5's shutter before it opens, the stage 2 boss's entrance) belongs behind the high-priority pixels,
 * which the cleared masks no longer give. Such objects are held back (later_defer) and drawn whole
 * after everything else in the list, and before them, as sprites, the street's front pixels of every
 * cell their pieces touch (the occluders: build_later_areas.py makes a sprite tile of each street look
 * with front pixels, its front pens in sprite palette LATER_OCC_PAL, the others transparent). CPS-1
 * draws earlier list entries on top, so the players stay in front of the shutter, the shutter's front
 * pixels cover the held-back objects pixel for pixel, and the objects show through its gaps and below
 * its edge line by line, as FF2's do. The occluders show the cells as the vblank that shows the list
 * draws them (OCC_TAB: the copies' new states as they are made, later_ready / later_draw: a list's
 * copied cells drawn by the vblank that shows it, main.c: the list's base and scroll with it). An area
 * without occluders hides a held-back object's pieces whose top edge lies on a cell with front pixels
 * instead. */
#if __has_include("later_assets.h")
static volatile unsigned short *emit_culled(volatile unsigned short *o, const short *q, unsigned short cnt,
                                            short x0, short y0, unsigned short attr, short flip, unsigned short *max);
static short layer_state;                /* the layers' colour state (main.c) */
#define OCC_DEFER 17                      /* every slot: 14 enemies, 3 players */
typedef struct { const short *q; unsigned short body, hair, attr, hattr; short x0, y0, flip; } Deferred;
static Deferred occ_def[OCC_DEFER];

/* a priority-2 object under a level at 3: held back for later_occlude (0: draw it now, no room) */
static int later_defer(const short *q, unsigned short body, unsigned short hair, unsigned short attr,
                       unsigned short hattr, short x0, short y0, short flip)
{
    Deferred *d;
    if (occ_ndef >= OCC_DEFER) return 0;
    d = &occ_def[occ_ndef++];
    d->q = q; d->body = body; d->hair = hair; d->attr = attr; d->hattr = hattr; d->x0 = x0; d->y0 = y0; d->flip = flip;
    return 1;
}

/* the street's (code, attribute) at tilemap cell (c, r); 0 outside the loaded columns */
static unsigned long street_look(short c, short r)
{
    unsigned long at;
    if (sc2.loaded[c & 63] != c || r < 0 || r >= sc2.rows) return 0;
    at = sc2.ram + mulu16((unsigned short)(c & 63), sc2.col_bytes) + mulu16((unsigned short)(r >> 4), sc2.chunk_bytes)
         + ((r & 15) << 2);
    return *(volatile unsigned long *)at;
}

#define OCC_COLS 32                       /* screen cells marked: 25 columns, 15 rows on a 384 x 224 screen */
#define OCC_ROWS 16
/* the occluders of the marked cells (bit r of mark[c]: cell (c0 + c, r0 + r)), a column at a time */
static volatile unsigned short *occ_emit(volatile unsigned short *o, const unsigned short *mark, short c0, short r0,
                                         unsigned short *left, unsigned short *occ)
{
    short c, n = (short)*left;
    const unsigned short *oc = later->occ_code - 1;
    unsigned short x = (unsigned short)((c0 << 4) - sc2.sx + OBJ_X0), y0 = (unsigned short)((r0 << 4) - sc2.sy + OBJ_Y0);
    if (occ_pal_state != layer_state) {                     /* the palette of the layers' colour state */
        const unsigned short *w = later->occ_pal + ((layer_state > 0 && layer_state < (short)later->s.states) ? layer_state << 4 : 0);
#ifdef OCC_MARK
        static const unsigned short mark_pal[16] = { 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F,
                                                     0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F, 0xFF0F };
        w = mark_pal;
#endif
        for (c = 0; c < 15; c++) pal_poke(0, (unsigned short)(LATER_OCC_PAL * 16 + c), w[c]);
        occ_pal_state = layer_state;
    }
    for (c = 0; c < OCC_COLS && n; c++, x = (unsigned short)(x + 16)) {
        unsigned short m = mark[c], y = y0;
        short col = (short)(c0 + c), r = r0;
        volatile unsigned short *t;
        if (!m || sc2.loaded[col & 63] != col || col < 0 || col >= sc2.ncols) continue;
        if (r < 0) { m = (unsigned short)(m >> -r); y = (unsigned short)(y - (r << 4)); r = 0; }
        t = OCC_TAB + ((col & 63) << 5) + r;
#ifdef __mc68000__
        {   /* rows at or past min(sc2.rows, OCC_TAB_ROWS) masked off first (the C loop's break: every later bit is
             * past them too), then the bits walked by lsr (carry: marked), a marked row with an occluder written */
            short k = (short)((sc2.rows < OCC_TAB_ROWS ? sc2.rows : OCC_TAB_ROWS) - r);
            if (k <= 0) continue;
            if (k < 16) m &= (unsigned short)((1u << k) - 1);
            if (!m) continue;
            __asm__ volatile("1:\tlsr.w #1,%0\n\tbcc 2f\n\tmove.w (%1),%%d0\n\tbeq 2f\n"
                             "\tmove.w %5,(%2)+\n\tmove.w %4,(%2)+\n"
                             "\tmove.w %%d0,%%d1\n\tand.w #0x1FFF,%%d1\n\tadd.w %%d1,%%d1\n\tmove.w 0(%6,%%d1.w),(%2)+\n"
                             "\tlsr.w #8,%%d0\n\tand.w #0x60,%%d0\n\tor.w %7,%%d0\n\tmove.w %%d0,(%2)+\n"
                             "\tsubq.w #1,%3\n\tbeq 3f\n"
                             "2:\taddq.l #2,%1\n\tadd.w #16,%4\n\ttst.w %0\n\tbne 1b\n3:"
                             : "+&d"(m), "+&a"(t), "+&a"(o), "+&d"(n), "+&d"(y)
                             : "d"(x), "a"(oc), "i"(LATER_OCC_PAL) : "d0", "d1", "memory", "cc");
        }
#else
        for (; m && n; m >>= 1, r++, t++, y = (unsigned short)(y + 16)) {
            unsigned short e;
            if (!(m & 1) || !(e = *t)) continue;
            if (r >= sc2.rows || r >= OCC_TAB_ROWS) break;
            *o++ = x; *o++ = y; *o++ = oc[e & 0x1FFF];
            *o++ = (unsigned short)(LATER_OCC_PAL | ((e >> 8) & 0x60));
            n--;
        }
#endif
    }
    *occ = (unsigned short)(*occ + (*left - n));
    *left = (unsigned short)n;
    return o;
}

#ifdef OCC_ALL
/* a check (not FF2, -DOCC_ALL): the list holds only the occluders of the copy cells on screen (the
 * shutter's rows as they roll). With -DOCC_MARK the occluders' palette is magenta and the priority masks
 * stay set (the street's front pixels over the sprites), so a magenta pixel on screen is an occluder
 * pixel the street does not show as front in that frame: none means the occluders match the street in
 * place and in time. -DOCC_RAM takes the occluders from the tilemap as written instead of the copies'
 * new states (a frame late: the check's counter-test). */
static volatile unsigned short *later_occ_all(volatile unsigned short *o)
{
    unsigned short mark[OCC_COLS];
    unsigned short left = OBJ_PIECES, occ = 0;
    short r, c0 = (short)(sc2.sx >> 4), r0 = (short)(sc2.sy >> 4), i;
    if (!later || !later->nocc) return o;
    for (r = 0; r < OCC_COLS; r++) mark[r] = 0;
    {                                                        /* the first street cell at column c0 or after */
        short lo = 0, hi = (short)later->ncells - 1;
        while (lo <= hi) {
            short mid = (short)((lo + hi) >> 1);
            const LaterCell *cl = &later->cells[mid];
            if (cl->layer < 2 || (cl->layer == 2 && (short)cl->col < c0)) lo = (short)(mid + 1);
            else hi = (short)(mid - 1);
        }
        i = lo;
    }
    for (; i < (short)later->ncells; i++) {
        const LaterCell *cl = &later->cells[i];
        short c = (short)(cl->col - c0), rr = (short)(cl->row - r0);
        if (cl->layer != 2 || c >= 26) break;
        if (rr >= 0 && rr < OCC_ROWS) mark[c] |= (unsigned short)(1u << rr);
    }
    o = occ_emit(o, mark, c0, r0, &left, &occ);
    STATS->occ_last = occ;
    if (occ > STATS->occ_max) STATS->occ_max = occ;
    if (occ) STATS->occ_frames++;
    return o;
}
#endif

#ifdef __mc68000__
/* later_occlude's marks by table: for i = X + 15 + (sx & 15) (a piece's x on screen, -15..383, plus the screen's
 * offset in its first cell) the byte offsets in mark[] of the columns it covers, max((i - 15) >> 4, 0) and i >> 4;
 * for i = Y + 15 + (sy & 15) the bits of the rows it covers, the same way (rows 0..15) */
#define OCC_CX(i) (((i) < 15 ? 0 : ((i) - 15) >> 4) * 2), (((i) >> 4) * 2)
#define OCC_RY(i) ((1u << ((i) < 15 ? 0 : ((i) - 15) >> 4)) | (1u << ((i) >> 4)))
#define OCC_T4(F, b) F(b), F((b) + 1), F((b) + 2), F((b) + 3)
#define OCC_T16(F, b) OCC_T4(F, b), OCC_T4(F, (b) + 4), OCC_T4(F, (b) + 8), OCC_T4(F, (b) + 12)
#define OCC_T64(F, b) OCC_T16(F, b), OCC_T16(F, (b) + 16), OCC_T16(F, (b) + 32), OCC_T16(F, (b) + 48)
static const unsigned char occ_cx[416 * 2] = { OCC_T64(OCC_CX, 0), OCC_T64(OCC_CX, 64), OCC_T64(OCC_CX, 128),
    OCC_T64(OCC_CX, 192), OCC_T64(OCC_CX, 256), OCC_T64(OCC_CX, 320), OCC_T16(OCC_CX, 384), OCC_T16(OCC_CX, 400) };
static const unsigned short occ_ry[256] = { OCC_T64(OCC_RY, 0), OCC_T64(OCC_RY, 64), OCC_T64(OCC_RY, 128),
    OCC_T64(OCC_RY, 192) };
_Static_assert(SCREEN_W - 1 + 15 + 15 < 416 && 223 + 15 + 15 < 256, "occ_cx / occ_ry cover every piece on screen");
/* one object's pieces: X + 15 = fx (+ or -) dx, Y + 15 = fy + dy, kept when X + 15 <= SCREEN_W - 1 + 15 and
 * Y + 15 <= 223 + 15 (unsigned); the row bits ored into the two columns' words */
#define OCC_MARKS(NEG)                                                                                       \
    __asm__ volatile("\tmoveq #0,%%d2\n"                                                                    \
                     "1:\tmove.w %2,%%d0\n" NEG "\tcmp.w %7,%%d0\n\tbhi 3f\n"                             \
                     "\tmove.w (%0)+,%%d1\n\tadd.w %3,%%d1\n\tcmp.w %8,%%d1\n\tbhi 4f\n"                  \
                     "\tadd.w %%d1,%%d1\n\tmove.w 0(%4,%%d1.w),%%d1\n\tadd.w %%d0,%%d0\n"                  \
                     "\tmove.b 0(%5,%%d0.w),%%d2\n\tor.w %%d1,0(%6,%%d2.w)\n"                               \
                     "\tmove.b 1(%5,%%d0.w),%%d2\n\tor.w %%d1,0(%6,%%d2.w)\n"                               \
                     "4:\taddq.l #2,%0\n\tdbra %1,1b\n\tbra 5f\n"                                         \
                     "3:\taddq.l #4,%0\n\tdbra %1,1b\n5:"                                                   \
                     : "+&a"(q), "+&d"(n)                                                                    \
                     : "d"(fx), "d"(fy), "a"(ry), "a"(cx), "a"(mark),                                  \
                       "i"(SCREEN_W - 1 + 15), "i"(223 + 15) : "d0", "d1", "d2", "memory", "cc")
#endif

static volatile unsigned short *later_occlude(volatile unsigned short *o, unsigned short *pieces)
{
    unsigned short mark[OCC_COLS];
    short c0 = (short)(sc2.sx >> 4), r0 = (short)(sc2.sy >> 4), k, r;
    unsigned short left = (unsigned short)(OBJ_PIECES - *pieces), occ = 0;
    const Deferred *d;
    for (r = 0; r < OCC_COLS; r++) mark[r] = 0;
#if defined(__mc68000__) && !defined(OCC_MARK_C)
    {   /* the cells under the objects' pieces, by occ_cx / occ_ry (the P1 loop below for other targets) */
        const unsigned short *ry = occ_ry + (sc2.sy & 15);
        const unsigned char *cx = occ_cx + 2 * (sc2.sx & 15);
        for (k = 0, d = occ_def; k < occ_ndef; k++, d++) {
            const short *q = d->q;
            short n = (short)(d->body + d->hair - 1);
            const short fx = (short)(d->x0 - OBJ_X0 + 15), fy = (short)(d->y0 - OBJ_Y0 + 15);
            if (n < 0) continue;
            if (d->flip) OCC_MARKS("\tsub.w (%0)+,%%d0\n");
            else OCC_MARKS("\tadd.w (%0)+,%%d0\n");
        }
    }
#elif !defined(OCC_MARK_C)
    {   /* the cells under the objects' pieces: a piece on screen (X -15..SCREEN_W - 1, Y -15..223, one unsigned
         * compare each) covers the cells of its top left (A >> 4, B >> 4) and, unless it is aligned, the next ones
         * ((A + 15) >> 4 is A >> 4 plus 1 when A & 15); the row bits from a table, not 1u << n; x and y relative to
         * the screen's first cell from one subtraction per object (-DOCC_MARK_C: the loop as written first) */
        static const unsigned short rbit[16] = { 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800,
                                                 0x1000, 0x2000, 0x4000, 0x8000 };
        const short sx = sc2.sx, sy = sc2.sy, cbase = (short)(c0 << 4), rbase = (short)(r0 << 4);
        for (k = 0, d = occ_def; k < occ_ndef; k++, d++) {
            const short *q = d->q;
            unsigned short n = (unsigned short)(d->body + d->hair);
            const short fx = (short)(d->x0 - OBJ_X0), fy = (short)(d->y0 - OBJ_Y0);
            const short step = d->flip ? -1 : 1;
            for (; n; n--, q += 3) {
                short X = (short)(fx + (step < 0 ? -q[0] : q[0])), Y = (short)(fy + q[1]);
                short a, b, cx0, cx1, cy0, cy1;
                unsigned short bits;
                if ((unsigned short)(X + 15) > SCREEN_W - 1 + 15 || (unsigned short)(Y + 15) > 223 + 15) continue;
                a = (short)(sx + X - cbase); b = (short)(sy + Y - rbase);   /* -15.. from the first cell's corner */
                cx0 = (short)(a >> 4); cx1 = (short)(cx0 + ((a & 15) != 0));
                cy0 = (short)(b >> 4); cy1 = (short)(cy0 + ((b & 15) != 0));
                if (cx0 < 0) cx0 = 0;
                if (cy0 < 0) cy0 = 0;
                if (cx1 >= OCC_COLS) cx1 = OCC_COLS - 1;
                if (cy1 >= OCC_ROWS) cy1 = OCC_ROWS - 1;
                if (cx0 > cx1 || cy0 > cy1) continue;
                bits = (unsigned short)(rbit[cy0] | rbit[cy1]);
                mark[cx0] |= bits;
                mark[cx1] |= bits;
            }
        }
    }
#else
    for (k = 0, d = occ_def; k < occ_ndef; k++, d++) {          /* the cells under the objects' pieces */
        const short *q = d->q;
        unsigned short n = (unsigned short)(d->body + d->hair);
        for (; n; n--, q += 3) {
            short X = (short)((d->flip ? d->x0 - q[0] : d->x0 + q[0]) - OBJ_X0), Y = (short)(d->y0 + q[1] - OBJ_Y0);
            short cx0, cx1, cy0, cy1;
            unsigned short bits;
            if (X < -15 || X > SCREEN_W - 1 || Y < -15 || Y > 223) continue;
            cx0 = (short)(((sc2.sx + X) >> 4) - c0); cx1 = (short)(((sc2.sx + X + 15) >> 4) - c0);
            cy0 = (short)(((sc2.sy + Y) >> 4) - r0); cy1 = (short)(((sc2.sy + Y + 15) >> 4) - r0);
            if (cx0 < 0) cx0 = 0;
            if (cy0 < 0) cy0 = 0;
            if (cx1 >= OCC_COLS) cx1 = OCC_COLS - 1;
            if (cy1 >= OCC_ROWS) cy1 = OCC_ROWS - 1;
            if (cx0 > cx1 || cy0 > cy1) continue;
            bits = (unsigned short)((1u << cy0) | (1u << cy1));
            mark[cx0] |= bits;
            mark[cx1] |= bits;
        }
    }
#endif
    if (later->nocc) {
        o = occ_emit(o, mark, c0, r0, &left, &occ);        /* the occluders, before the held-back objects */
        for (k = 0, d = occ_def; k < occ_ndef && left; k++, d++) {   /* the objects whole */
            o = emit_culled(o, d->q, d->body, d->x0, d->y0, d->attr, d->flip, &left);
            if (d->hair) o = emit_culled(o, d->q + 3 * d->body, d->hair, d->x0, d->y0, d->hattr, d->flip, &left);
        }
    } else
        for (k = 0, d = occ_def; k < occ_ndef && left; k++, d++) {   /* no occluders: pieces on front cells hidden */
            const short *q = d->q;
            unsigned short n = (unsigned short)(d->body + d->hair), i;
            for (i = 0; i < n && left; i++, q += 3) {
                short sx = (short)(d->flip ? d->x0 - q[0] : d->x0 + q[0]), sy = (short)(d->y0 + q[1]);
                short X = (short)(sx - OBJ_X0), Y = (short)(sy - OBJ_Y0);
                if (X < -48 || X > 431 || Y < -32 || Y > 215) continue;
                if ((street_look((short)((sc2.sx + X) >> 4), (short)((sc2.sy + Y) >> 4)) & 0x180) ||
                    (street_look((short)((sc2.sx + X + 15) >> 4), (short)((sc2.sy + Y) >> 4)) & 0x180)) continue;
                *o++ = (unsigned short)sx; *o++ = (unsigned short)sy; *o++ = (unsigned short)q[2];
                *o++ = i < d->body ? d->attr : d->hattr;
                left--;
            }
        }
    *pieces = (unsigned short)(OBJ_PIECES - left);
    occ_ndef = 0;
    STATS->occ_last = occ;
    if (occ > STATS->occ_max) STATS->occ_max = occ;
    if (occ) STATS->occ_frames++;
    return o;
}
/* FF2's BG1 band at $DC6F (area 10: the posts passing over the train, tilemap rows 0-16 shown at the
 * line offset on lines 0-135 while the rest follows the camera). The band's period is FF2's tilemap
 * width (512) and its bottom splits a scroll2 row, so it is drawn as sprites (build_later_areas.py
 * build_band), the last entries of the list (behind every game sprite, as BG1's low-priority pixels
 * are), at the widened offset; the street's own rows there are blank. Type $20 writes the offset into
 * $DC6F on even frames and $DC71 on odd ones (the SNES's two HDMA tables); without the object the band
 * shows the tilemap at the camera's x. */
#if __has_include("../engine/venice.h")
#include "../engine/venice.h"
#define BAND_ODD (water_lines.line[1])
#else
#define BAND_ODD (world.lv.wobble_y)
#endif
static volatile unsigned short *later_band(volatile unsigned short *o, unsigned short *pieces)
{
    const short *b;
    unsigned short x, left = (unsigned short)(OBJ_PIECES - *pieces), n, period;
    short i, yy;
    if (!later || !later->nband || !left) return o;
    x = world.lv.cam_copy[0];
    for (i = 0; i < 14; i++)
        if ((enemies[i].flags & 0x80) && enemies[i].desc == 0xEAF7) { x = (world.tick_a & 1) ? BAND_ODD : world.lv.wobble_y; break; }
    if (!band_pal_on) {
        for (i = 0; i < 15; i++) pal_poke(0, (unsigned short)(LATER_OCC_PAL * 16 + i), later->band_pal[i]);
        band_pal_on = 1;
        occ_pal_state = -1;
    }
    period = later->band_period;
#ifdef __mc68000__
    {   /* (x * 3 >> 1) % period by divu.w (the quotient fits a word: x * 3 >> 1 < 98,304, period >= 2) */
        unsigned long v = (unsigned long)x * 3 >> 1;
        __asm__("divu.w %1,%0" : "+d"(v) : "d"(period) : "cc");
        x = (unsigned short)(v >> 16);
    }
    yy = (short)(OBJ_Y0 - sc2.sy);                          /* the street's image line 0 on screen */
    {   /* the pieces in the table's order: a group a copy took away skipped (btst: groups 0-7, band_gone's bits),
         * X = x - offset, plus the period when left of -15, kept up to SCREEN_W - 1 */
        unsigned long gone = band_gone;
        short xo = (short)x, k = (short)(later->nband - 1);
        b = later->band; (void)n;
        __asm__ volatile("1:\tmove.w 6(%1),%%d0\n\tbtst %%d0,%4\n\tbne 3f\n"
                         "\tmove.w (%1),%%d0\n\tsub.w %5,%%d0\n\tcmp.w #-15,%%d0\n\tbge 2f\n\tadd.w %6,%%d0\n"
                         "2:\tcmp.w %8,%%d0\n\tbgt 3f\n"
                         "\tadd.w %9,%%d0\n\tmove.w %%d0,(%0)+\n\tmove.w 2(%1),%%d0\n\tadd.w %7,%%d0\n\tmove.w %%d0,(%0)+\n"
                         "\tmove.w 4(%1),(%0)+\n\tmove.w %10,(%0)+\n\tsubq.w #1,%3\n\tbeq 4f\n"
                         "3:\taddq.l #8,%1\n\tdbra %2,1b\n4:"
                         : "+&a"(o), "+&a"(b), "+&d"(k), "+&d"(left)
                         : "d"(gone), "d"(xo), "d"(period), "d"(yy), "i"(SCREEN_W - 1), "i"(OBJ_X0),
                           "i"(LATER_OCC_PAL) : "d0", "memory", "cc");
    }
#else
    x = (unsigned short)(((unsigned long)x * 3 >> 1) % period);
    yy = (short)(OBJ_Y0 - sc2.sy);                          /* the street's image line 0 on screen */
    for (n = later->nband, b = later->band; n && left; n--, b += 4) {
        short X;
        if (band_gone & (1u << b[3])) continue;
        X = (short)(b[0] - (short)x);
        if (X < -15) X = (short)(X + period);
        if (X > SCREEN_W - 1) continue;
        *o++ = (unsigned short)(X + OBJ_X0); *o++ = (unsigned short)(b[1] + yy);
        *o++ = (unsigned short)b[2]; *o++ = LATER_OCC_PAL;
        left--;
    }
#endif
    *pieces = (unsigned short)(OBJ_PIECES - left);
    return o;
}
#else
static volatile unsigned short *later_band(volatile unsigned short *o, unsigned short *pieces) { (void)pieces; return o; }
static short occ_ndef;
static int later_defer(const short *q, unsigned short body, unsigned short hair, unsigned short attr,
                       unsigned short hattr, short x0, short y0, short flip)
{ (void)q; (void)body; (void)hair; (void)attr; (void)hattr; (void)x0; (void)y0; (void)flip; return 0; }
static volatile unsigned short *later_occlude(volatile unsigned short *o, unsigned short *pieces) { (void)pieces; return o; }
#endif

