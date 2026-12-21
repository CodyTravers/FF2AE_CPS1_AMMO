/*
 * FF2's background animators ($81:F0FB type $27, $81:F184 type $28,
 * $81:F209 type $29). Each
 * counts frames in +7E and, at fixed counts, copies a block of the stage map
 * over the background at its own position ($80:A340): type $27 cycles three
 * 2x5-tile frames picked by its sub-type (+04); types $28 and $29 switch a
 * 1x1- or 2x1-tile block on and off in an irregular blink. All are removed once
 * they are 16 pixels left of the camera.
 */
#include "scenery.h"
#include "glue.h"
#include "ending.h"
#include "../ai/engine.h"

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

void scenery_init(Enemy *e)
{
    if (e->desc == SCENERY2A_DESC) { anim2a_init(e); return; }
    e->timer = 0;
}

static void copy_from(const Enemy *e, uint32_t entry, uint16_t size)
{
    BgCopy c;
    c.src_x = data16(entry);
    c.src_y = data16(entry + 2);
    c.dst_x = e->x;
    c.dst_y = e->y;
    c.width = (uint8_t)size;
    c.rows = (uint8_t)(size >> 8);
    c.keep = 0;
    c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}

/* frame counts at which each animator copies, the table offset each picks
 * (0 = back to the start), and the count that restarts the cycle */
typedef struct { uint16_t desc; uint32_t table; uint16_t size; uint8_t n; uint8_t at[6], pick[6]; } Animator;
static const Animator animators[] = {
    { SCENERY27_DESC, 0x84F2BE, 0x0502, 3, { 0x0A, 0x15, 0x21 }, { 4, 8, 0 } },                     /* $81:F11C */
    { SCENERY28_DESC, 0x84F306, 0x0101, 6, { 0x08, 0x18, 0x51, 0x10, 0x22, 0x6D }, { 4, 4, 4, 0, 0, 0 } }, /* $81:F1A5 */
    { SCENERY29_DESC, 0x84F30E, 0x0201, 6, { 0x1C, 0x4C, 0x90, 0x42, 0x60, 0xA4 }, { 4, 4, 4, 0, 0, 0 } }, /* $81:F22A */
};

static const Animator *animator(const Enemy *e)
{
    unsigned i;
    for (i = 0; i < sizeof animators / sizeof animators[0]; i++)
        if (animators[i].desc == e->desc) return &animators[i];
    return 0;
}

int is_scenery(const Enemy *e) { return animator(e) != 0 || e->desc == SCENERY2A_DESC || e->desc == PALCYCLE_DESC; }

/* an animator's frame (types $27-$29) */
static inline __attribute__((always_inline)) void animator_update(Enemy *e, World *w, const Animator *a)
{
    uint8_t t, i;
    if ((uint16_t)(e->x + 0x10) < w->cam_x) { e->flags |= 0x40; return; }
    t = ++e->timer;
    for (i = 0; i < a->n && a->at[i] != t; i++) ;
    if (i == a->n) return;
    if (i == a->n - 1) e->timer = 0;               /* the last count restarts the cycle */
    /* type $27 has three frames per sub-type (+04) */
    copy_from(e, a->table + (uint8_t)((a->desc == SCENERY27_DESC ? e->f04 * 12 : 0) + a->pick[i]), a->size);
}

void scenery_update(Enemy *e, World *w)
{
    if (e->desc == SCENERY2A_DESC) { anim2a_update(e, w); return; }
    if (e->desc == PALCYCLE_DESC) { palcycle_update(e); return; }
    animator_update(e, w, animator(e));
}

/* scenery_update for each animator's type, its entry known (enemy_update's list names these) */
void scenery27_update(Enemy *e, World *w) { animator_update(e, w, &animators[0]); }
void scenery28_update(Enemy *e, World *w) { animator_update(e, w, &animators[1]); }
void scenery29_update(Enemy *e, World *w) { animator_update(e, w, &animators[2]); }

/* Type $2A ($81:F28E): its sub-type picks an 8-byte entry at $84:F316 (source
 * x, source y, block size, two counts). At the first count it copies the
 * source block over itself, at the second its own block back, then starts
 * again; removed once $90 px left of the camera. */
void anim2a_init(Enemy *e)
{
    uint16_t p = (uint16_t)(0xF316 + (uint8_t)(e->f04 << 3));
    e->timer = (uint8_t)(e->f04 << 1);
    e->f82 = (uint8_t)p; e->f83 = (uint8_t)(p >> 8); e->f84 = 0x84;
}

#if defined(FF2_FLAT_DATA) && !defined(ANIM2A_READS)
/* the entry read through one address (data_at), the copy out of line, so a frame that only counts saves no
 * registers; -DANIM2A_READS: each field by data8 / data16 */
static __attribute__((noinline)) void anim2a_copy(const Enemy *e, const uint8_t *q, int back)
{
    BgCopy c;
    if (!back) { c.src_x = (uint16_t)(q[0] | (q[1] << 8)); c.src_y = (uint16_t)(q[2] | (q[3] << 8)); }
    else { c.src_x = e->x; c.src_y = e->y; }
    c.dst_x = e->x; c.dst_y = e->y;
    c.width = q[4]; c.rows = q[5];
    c.keep = 0; c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}

void anim2a_update(Enemy *e, World *w)
{
    const uint8_t *q;
    uint8_t n;
    if ((uint16_t)(e->x + 0x90) < w->cam_x) { e->flags |= 0x40; return; }
    n = ++e->timer;
    q = data_at(((uint32_t)e->f84 << 16) | (uint16_t)(e->f82 | (e->f83 << 8)));
    if (n == q[6]) anim2a_copy(e, q, 0);
    else if (n == q[7]) { e->timer = 0; anim2a_copy(e, q, 1); }
}
#else
void anim2a_update(Enemy *e, World *w)
{
    uint32_t t = ((uint32_t)e->f84 << 16) | (uint16_t)(e->f82 | (e->f83 << 8));
    BgCopy c;
    uint16_t size;
    if ((uint16_t)(e->x + 0x90) < w->cam_x) { e->flags |= 0x40; return; }
    e->timer++;
    if (e->timer == data8(t + 6)) {
        c.src_x = data16(t); c.src_y = data16(t + 2);
    } else if (e->timer == data8(t + 7)) {
        e->timer = 0;
        c.src_x = e->x; c.src_y = e->y;
    } else {
        return;
    }
    c.dst_x = e->x; c.dst_y = e->y;
    size = data16(t + 4);
    c.width = (uint8_t)size; c.rows = (uint8_t)(size >> 8);
    c.keep = 0; c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}

#endif

/* Type $2B ($81:F326): its sub-type picks a 5-byte entry at $84:F33E (the
 * source block's x and y, and a count list at $84:F361 indexed by the last
 * byte). +97 counts frames from the frame clock's low nibble; each time it
 * reaches the list's next count ($FF: back to the first) it starts again and
 * the 2x3-tile block at its position is copied, alternately from the source
 * and from its own position; removed once 16 px left of the camera. */
void anim2b_init(Enemy *e, World *w)
{
    uint32_t t = 0x84F33Eu + (uint8_t)(e->f04 * 5);
    uint16_t list;
    e->timer = (uint8_t)data16(t); e->delay = (uint8_t)(data16(t) >> 8);          /* +7E: source x */
    e->f80 = (uint8_t)data16(t + 2); e->f81 = (uint8_t)(data16(t + 2) >> 8);      /* +80: source y */
    list = data16(0x84F361u + data8(t + 4));
    e->f84 = 0x84;
    e->f82 = (uint8_t)list; e->f83 = (uint8_t)(list >> 8);
    e->script = (uint16_t)((e->script & 0xFF00) | (w->tick_b & 0x0F));            /* +97 */
    e->f85 = 0;
}

void anim2b_update(Enemy *e, World *w)
{
    uint32_t list = ((uint32_t)e->f84 << 16) | (uint16_t)(e->f82 | (e->f83 << 8));
    uint8_t y, n, count;
    BgCopy c;
    if ((uint16_t)(e->x + 0x10) < w->cam_x) { e->flags |= 0x40; return; }
    count = (uint8_t)(e->script + 1);
    e->script = (uint16_t)((e->script & 0xFF00) | count);
    y = e->f85;
    n = data8((list + y) & 0xFFFFFFu);
    if (n == 0xFF) { y = 0; e->f85 = 0; n = data8(list); }
    if (n != count) return;
    e->script &= 0xFF00;
    e->f85++;
    if (y & 1) { c.src_x = e->x; c.src_y = e->y; }
    else { c.src_x = (uint16_t)(e->timer | (e->delay << 8)); c.src_y = (uint16_t)(e->f80 | (e->f81 << 8)); }
    c.dst_x = e->x; c.dst_y = e->y;
    c.width = 2; c.rows = 3;
    c.keep = 0; c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}

/* Type $26 ($81:F0A6): every 8 frames one of three 64-byte colour sets
 * ($7E:8400, $7E:8440, $7E:83C0) goes into the palette buffer at $7F:207E
 * and $7F:20FE (32 bytes each). */
void palcycle_update(Enemy *e)
{
    uint16_t src;
    e->timer++;
    if (e->timer == 0x08) src = 0x8400;
    else if (e->timer == 0x10) src = 0x8440;
    else if (e->timer == 0x18) { e->timer = 0; src = 0x83C0; }
    else return;
    eng_palette_copy(src, 0x207E, 0x20);
    eng_palette_copy((uint16_t)(src + 0x20), 0x20FE, 0x20);
}

/* Type $25 ($81:F06E): its sub-type's 32-byte colour set ($7F:88E0 + sub-type
 * x 32) into the palette buffer at $7E:211E (colours $70-$7F), then removed;
 * its per-frame entry does nothing. */
void palset_init(Enemy *e)
{
    eng_palette_copy((uint16_t)(0x88E0 + (e->f04 << 5)), 0x211E, 0x20);
    e->flags |= 0x40;
}

/* Type $2C ($81:F3DE): over 76 frames, on every frame where +7E is a multiple
 * of 4, two BG2 blocks from entry $84:F371[sub-type x 8] (x, size; x, size)
 * are copied, kept in the stage map, from 256 px lower in the map onto a row
 * that climbs from $198 to $100; then removed. */
static void shutter_copy(uint32_t entry, uint16_t src_y, uint16_t dst_y)
{
    BgCopy c;
    uint16_t size = data16(entry + 2);
    c.src_x = c.dst_x = data16(entry);
    c.src_y = src_y;
    c.dst_y = dst_y;
    c.width = (uint8_t)size;
    c.rows = (uint8_t)(size >> 8);
    c.keep = 1;
    c.layer = 1;
    hook(0x80A340, 1);
    eng_bg_copy(&c);
}

void shutter_init(Enemy *e)
{
    e->timer = 0x4C;
}

void shutter_update(Enemy *e)
{
    if (!(e->timer & 3)) {
        uint8_t t = e->timer--;
        uint16_t dst_y = (uint16_t)(((t & 0x7C) << 1) + 0x100);
        uint32_t entry = 0x84F371u + (uint8_t)(e->f04 << 3);
        shutter_copy(entry, (uint16_t)(dst_y + 0x100), dst_y);
        shutter_copy(entry + 4, (uint16_t)(dst_y + 0x100), dst_y);
    }
    if (--e->timer == 0) e->flags |= 0x40;
}

/* Type $3A ($81:81B8, code in bank $80): text that scrolls up the BG3 layer.
 * Sub 0 blanks the screen and clears the video memory and the text layer
 * (SNES work: hooks $80:800C, $80:8FE4, $80:801E; $244A $8F, then $0F) and sets the BG3 scroll to
 * (0, $FF2F); sub 2 sets the transfer fields (+9A bank $7E, +9D length $30,
 * +84 the tilemap row, +82 the line index, +7E the scroll count $FE5D); sub 4
 * counts +7E up (BG3 y = +7E / 2: one pixel every other frame) and every 32
 * writes the next line of $83:E36A (when $ADC6 = 2) or $83:E4C2 ($FFFF ends
 * it): 24 characters from $83:DCB8 as two tilemap rows ($80:D066, ending.c's
 * ending_text_line: the rows to the text layer through eng_ending_text; the transfer fields +98 / +9B stay in the
 * slot); sub 6 writes $FF to $D60E every frame (the scene's loop, $80:D160, ends on it). */
static uint16_t w7e(const Enemy *e) { return (uint16_t)(e->timer | (e->delay << 8)); }
static void set_w7e(Enemy *e, uint16_t v) { e->timer = (uint8_t)v; e->delay = (uint8_t)(v >> 8); }
static void set_w84(Enemy *e, uint16_t v) { e->f84 = (uint8_t)v; e->f85 = (uint8_t)(v >> 8); }

void text_init(Enemy *e)
{
    e->state = 0;
    e->sub = 0;
}

void text_update(Enemy *e, World *w)
{
    uint16_t t, i, line;
    switch (e->sub) {
    case 0:                                                       /* $80:D203 */
        hook(0x80800C, 0);
        w->brightness = 0x8F;
        hook(0x808FE4, 0);
        w->bg3_x = 0;
        w->bg3_y = 0xFF2F;
        hook(0x80801E, 0);
        w->brightness = 0x0F;
        e->sub = 2;
        e->step = 0;
        return;
    case 2:                                                       /* $80:D21F */
        e->f9a = 0x7E;
        e->f82 = e->f83 = 0;
        set_w84(e, 4);
        e->f9d = 0x30; e->f9e = 0;
        set_w7e(e, 0xFE5D);
        e->sub = 4;
        e->step = 0;
        return;
    case 4:                                                       /* $80:D23B */
        t = (uint16_t)(w7e(e) + 1);
        set_w7e(e, t);
        w->bg3_y = (uint16_t)(t >> 1);
        if ((uint16_t)(t + 0x1A2) & 0x1F) return;
        i = (uint16_t)(e->f82 | (e->f83 << 8));
        e->f82 = (uint8_t)(i + 2); e->f83 = (uint8_t)((uint16_t)(i + 2) >> 8);
        line = data16((w->adc6 == 2 ? 0x83E36Au : 0x83E4C2u) + i);
        if (line == 0xFFFF) { e->sub = 6; e->step = 0; return; }
        hook(0x80D066, (uint8_t)line);
        ending_text_line(e, line);
        return;
    default:                                                      /* 6: $80:D277 */
        w->lv.d60e = (uint16_t)((w->lv.d60e & 0xFF00) | 0xFF);   /* 8-bit write */
        return;
    }
}

/* Type $21 ($81:EC9F): an HDMA channel ($80:8026; table $84:F25B, B-bus $42 /
 * mode $0E) offsets the layer's lines by $DC6F; none free: the object goes.
 * +97 holds the channel's bit, +98 its register offset. On CPS-1 the offset
 * is the platform's to draw (row scroll). */
void wobble_init(Enemy *e)
{
    hook(0x808026, 0);
    e->script = 0;                                                /* channel bit and offset: the SNES's */
}

void wobble_update(Enemy *e, World *w)
{
    uint16_t v;
    if (w->lv.progress >= 0x01A0) e->flags |= 0x40;
    v = (uint16_t)(0xFFF8 | ((w->tick_a >> 4) & 7));             /* $ADC8 >> 4, low 3 bits */
    if (!(v & 4)) v ^= 7;
    w->lv.wobble_y = (uint16_t)(v + w->lv.cam_copy[1] + 1);       /* SEC; ADC $2034 */
}

void wobble_remove(Enemy *e)
{
    hook(0x80804D, (uint8_t)e->script);                          /* the channel back */
}
