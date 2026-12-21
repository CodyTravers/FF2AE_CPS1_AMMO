/*
 * FF2's ending (docs/re/ending.md).
 *
 * Type $3C ($81:8198, code in bank $80): a figure. Its sub-type's low bits
 * pick a graphics set ($82:E53A), a palette ($82:E543) and an animation
 * ($82:E546); bit 7 faces it left. It only draws ($80:CF46).
 */
#include "ending.h"
#include "venice.h"
#include "fade.h"
#include "glue.h"
#include "stage.h"
#include "scenery.h"
#include "../ai/engine.h"
#include "../player/player.h"
#include "area.h"

static inline __attribute__((always_inline)) void hook_ending(uint32_t pc) { ENG_TRACE(pc, 0); }
static inline __attribute__((always_inline)) void hook_a(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

void (*eng_ending_text)(uint16_t vram, uint16_t words, const uint16_t *tiles);
const char *const *eng_extra_credits;
const char *eng_text_from, *eng_text_to;
uint8_t eng_extra_credits_n, eng_extra_credits_at;

/* slot words the ending's objects use */
static uint16_t w7e(const Enemy *e) { return (uint16_t)(e->timer | (e->delay << 8)); }
static void set_w7e(Enemy *e, uint16_t v) { e->timer = (uint8_t)v; e->delay = (uint8_t)(v >> 8); }
static uint16_t w82(const Enemy *e) { return (uint16_t)(e->f82 | (e->f83 << 8)); }
static void set_w82(Enemy *e, uint16_t v) { e->f82 = (uint8_t)v; e->f83 = (uint8_t)(v >> 8); }
static uint16_t w84(const Enemy *e) { return (uint16_t)(e->f84 | (e->f85 << 8)); }
static void set_w84(Enemy *e, uint16_t v) { e->f84 = (uint8_t)v; e->f85 = (uint8_t)(v >> 8); }
static uint16_t w98(const Enemy *e) { return (uint16_t)((e->script >> 8) | (e->script_bank << 8)); }
static void set_w98(Enemy *e, uint16_t v) { e->script = (uint16_t)((e->script & 0xFF) | (v << 8)); e->script_bank = (uint8_t)(v >> 8); }
static uint16_t w9b(const Enemy *e) { return (uint16_t)(e->f9b | (e->f9c << 8)); }
static void set_w9b(Enemy *e, uint16_t v) { e->f9b = (uint8_t)v; e->f9c = (uint8_t)(v >> 8); }
static uint16_t w9d(const Enemy *e) { return (uint16_t)(e->f9d | (e->f9e << 8)); }
static void set_w9d(Enemy *e, uint16_t v) { e->f9d = (uint8_t)v; e->f9e = (uint8_t)(v >> 8); }
static uint8_t n97(const Enemy *e) { return (uint8_t)e->script; }

/* the text layer's staging buffer ($7E:233E, 128 words): the C keeps it for the
 * presentation (eng_ending_text) */
static uint16_t text_buf[0x80];
static uint16_t *text_at(uint16_t addr) { return &text_buf[((uint16_t)(addr - 0x233E) >> 1) & 0x7F]; }

/* $80:D0C8: queue the transfer of +9D bytes of the buffer at +98 to the text
 * layer at +9B (the SNES's VRAM queue $246E) */
static void text_queue(Enemy *e)
{
    hook_ending(0x80D0C8);
    if (eng_ending_text) eng_ending_text(w9b(e), (uint16_t)(w9d(e) >> 1), text_at(w98(e)));
}

static void screen_off(World *w) { hook_ending(0x80800C); w->brightness = 0x8F; }   /* $80:800C */
static void screen_on(World *w) { hook_ending(0x80801E); w->brightness = 0x0F; }    /* $80:801E */

static void next_sub(Enemy *e) { e->sub += 2; e->step = 0; }           /* $80:AB9C */

/* $80:B267: the text buffer cleared (tile $2000) and sent over 8 rows from $4C00 */
static void text_clear(Enemy *e)
{
    int i;
    hook_ending(0x80B267);
    for (i = 0; i < 0x80; i++) text_buf[i] = 0x2000;
    set_w98(e, 0x233E);
    set_w9b(e, 0x4C00);
    set_w9d(e, 0x0100);
    for (i = 0; i < 8; i++) { text_queue(e); set_w9b(e, (uint16_t)(w9b(e) + 0x80)); }
}

/* $80:915C / $80:9178: the cameras' fractions cleared and their scroll copies set */
static void cam_reset(World *w)
{
    Level *l = &w->lv;
    hook_ending(0x80915C);
    l->cam_xfrac = l->cam_yfrac = 0;
    l->cam_copy[0] = w->cam_x;
    l->cam_copy[1] = (uint16_t)(w->cam_y - 1);
    l->ab4b = l->ab4d = 0;
    if (w->phys) { w->phys->cam_x = w->cam_x; w->phys->cam_y = w->cam_y; }
}
static void cam2_reset(World *w)
{
    Level *l = &w->lv;
    hook_ending(0x809178);
    l->cam2_xfrac = l->cam2_yfrac = 0;
    l->cam_copy[2] = l->cam2_x;
    l->cam_copy[3] = (uint16_t)(l->cam2_y - 1);
}
static void palette_set(World *w, uint8_t n) { pal_set_load(w, n); }   /* $80:8E32 */

/* ---- the shared steps ($80:CF4B-$80:D05E) ---- */

static void scene_ids(Enemy *e, uint8_t scene, uint8_t pal) { e->timer = scene; e->delay = pal; next_sub(e); }   /* $80:CF4B, $80:CF58 */

static void scene_load(Enemy *e, World *w)                        /* $80:CF65 */
{
    w->adc6 = (uint8_t)(e->timer + n97(e));
    screen_off(w);
    hook_ending(0x808FE4);
    hook_ending(0x80A56F);                                        /* the scene's graphics */
    next_sub(e);
}

/* $80:CF80: the scene's map and palettes, both cameras at the origin (the
 * second layer a page right), the text layer at 0, both screens drawn */
static void scene_screen(Enemy *e, World *w, int second)
{
    hook_ending(0x809031);
    palette_set(w, (uint8_t)(e->delay + n97(e)));
    w->cam_x = 0; w->cam_y = 0;
    w->lv.cam2_x = 0x100; w->lv.cam2_y = 0;
    w->bg3_x = 0; w->bg3_y = 0;
    cam_reset(w);
    cam2_reset(w);
    hook_ending(0x8090B1);
    hook_ending(0x8090DE);
    if (second) {                                                 /* $80:C382 */
        w->lv.cam2_x = 0x200;
        cam2_reset(w);
        hook_ending(0x8090DE);
    }
    next_sub(e);
}

static void dark(Enemy *e, World *w) { w->brightness = 0; next_sub(e); }   /* $80:CFBB */

static void fade_in(Enemy *e, uint8_t rate)                       /* $80:CFC3 */
{
    e->delay = e->f80 = rate;
    e->timer = 0;
    e->f82 = 1; e->f83 = 0x0F;
    next_sub(e);
}
static void fade_out(Enemy *e, uint8_t rate)                      /* $80:CFD6 */
{
    e->delay = e->f80 = rate;
    e->timer = 0x0F;
    e->f82 = 0xFF; e->f83 = 0;
    next_sub(e);
}
static void fade(Enemy *e, World *w)                              /* $80:CFEB: a step every +7F frames */
{
    if (--e->f80) return;
    e->f80 = e->delay;
    e->timer = (uint8_t)(e->timer + e->f82);
    w->brightness = e->timer;
    if (e->timer == e->f83) next_sub(e);
}
static void wait_from(Enemy *e, uint32_t table) { set_w7e(e, data16(table + (uint8_t)(n97(e) * 2))); next_sub(e); }   /* $80:D007, $80:D025 */
static void wait(Enemy *e) { uint16_t t = (uint16_t)(w7e(e) - 1); set_w7e(e, t); if (!t) next_sub(e); }   /* $80:D049 */
static void next_state(Enemy *e) { e->script = (uint16_t)((e->script & 0xFF00) | (uint8_t)(n97(e) + 1)); e->state += 2; e->sub = 0; }   /* $80:D053 */
static void ending_done(World *w) { w->lv.d60e = (uint16_t)((w->lv.d60e & 0xFF00) | 0xFF); }   /* $80:D05E */

void figure_init(Enemy *e)                                        /* $80:CEE6 */
{
    uint8_t s = e->f04;
    e->facing = (s & 0x80) ? 1 : 0;
    s &= 0x7F;
    e->f04 = s;
    e->f2c = eng_gfx_alloc(data16(0x82E53Au + (uint8_t)(s * 3)), data8(0x82E53Cu + (uint8_t)(s * 3)), e->base);
    e->f2d = data8(0x82E543u + s);
    anim_start(&e->an, data16(0x82E546u + (uint8_t)(s * 2)));
    e->f34 |= 0x01;
    e->state = 0;
    e->sub = 0;
}

void figure_remove(Enemy *e)                                      /* $80:CF37 */
{
    eng_gfx_free(e->f2c);
    e->f34 &= (uint8_t)~0x01;
}



/* ---- the scenes' shared pieces ---- */

/* $80:8026: an HDMA channel (venice.h's eng_hdma_alloc: FF2's answer where a host
 * compares with it, else channel 4): its bit, *offset its register offset */
static uint8_t hdma_take(Enemy *e, uint16_t *offset)
{
    uint16_t r = eng_hdma_alloc ? eng_hdma_alloc(e->base) : 0x0010;
    hook_ending(0x808026);
    *offset = (uint16_t)(r >> 8);
    return (uint8_t)r;
}

/* $80:D0F0 (with $80:D144): a channel for the window's table $7E:D8EF
 * (+9F its registers, +A1 its bit, +A2 set while held); the table and the
 * window registers are the SNES's */
static void window_on(Enemy *e, World *w)
{
    uint16_t x;
    uint8_t bit = hdma_take(e, &x);
    (void)w;
    e->f9f = (uint8_t)x; e->fa0 = (uint8_t)(x >> 8);
    e->fa1 = bit;
    e->fa2 = 0xFF;
    hook_ending(0x80D0F0);
}

static void window_off(Enemy *e, World *w)                        /* $80:D130 */
{
    (void)w;
    if (e->fa2) {
        e->fa2 = 0;
        hook_a(0x80804D, e->fa1);                                 /* the channel back */
    }
    hook_ending(0x80D130);
}

/* $80:D066: a line of 24 characters ($83:DCB8 + x; tile $30xx - $20 over
 * $30xx + $20) into the text layer at row +84 (two rows); also the scene
 * between stages' text (type $3A, scenery.c) */
void ending_text_line(Enemy *e, uint16_t x)
{
    int i;
    for (i = 0; i < 0x18; i++) {
        uint16_t t = (uint16_t)(0x3000 | (uint8_t)(data8(0x83DCB8u + (uint16_t)(x + i)) - 0x20));
        text_buf[i] = t;
        text_buf[0x18 + i] = (uint16_t)(t + 0x40);
    }
    set_w98(e, 0x233E);
    set_w9b(e, (uint16_t)(w84(e) + 0x4C00));
    text_queue(e);
    set_w84(e, (uint16_t)((w84(e) + 0x20) & 0x03FF));
    set_w9b(e, (uint16_t)(w84(e) + 0x4C00));
    set_w98(e, 0x236E);
    text_queue(e);
    set_w84(e, (uint16_t)((w84(e) + 0x20) & 0x03FF));
}

/* the scroll of a text scene ($80:AC49's / $80:AF51's): the text layer up a
 * pixel every other frame, a line from `list` every 16 px */
static void text_scroll(Enemy *e, World *w, uint32_t list)
{
    uint16_t at;
    set_w7e(e, (uint16_t)(w7e(e) + 1));
    w->bg3_y = (uint16_t)(w7e(e) >> 1);
    if ((uint16_t)(w7e(e) + 0x1A2) & 0x1F) return;
    at = data16(list + w82(e));
    set_w82(e, (uint16_t)(w82(e) + 2));
    if (at == 0xFFFF) { next_sub(e); return; }
    ending_text_line(e, at);
}

static void text_scroll_start(Enemy *e)                           /* $80:AC27, $80:AF35 */
{
    e->f9a = 0x7E;
    set_w82(e, 0);
    set_w84(e, 4);
    set_w9d(e, 0x30);
    set_w7e(e, 0xFE5D);
    next_sub(e);
}

/* $80:B306: a 4x3-tile block of a face ($80:B33D: source, destination, layer) */
static void face_block(uint16_t i)
{
    BgCopy c;
    uint32_t t = 0x80B33Du + i;
    c.src_x = data16(t); c.src_y = data16(t + 2);
    c.dst_x = data16(t + 4); c.dst_y = data16(t + 6);
    c.width = 4; c.rows = 3;
    c.keep = 0;
    c.layer = data8(t + 8);
    hook_a(0x80A340, c.layer);
    eng_bg_copy(&c);
}

static uint8_t a6(const Enemy *e) { return (uint8_t)e->fa6; }
static void set_a6(Enemy *e, uint8_t v) { e->fa6 = (uint16_t)((e->fa6 & 0xFF00) | v); }
static uint8_t a7(const Enemy *e) { return (uint8_t)(e->fa6 >> 8); }
static void set_a7(Enemy *e, uint8_t v) { e->fa6 = (uint16_t)((e->fa6 & 0x00FF) | (v << 8)); }
static uint8_t speaker(const Enemy *e) { return (uint8_t)e->fa3; }   /* +A3 */

/* $80:B2EE: the speaker's face (+A3 $FD: the first, else the second),
 * the mouth open (+A6 set) or shut */
static void face(Enemy *e)
{
    uint16_t i = speaker(e) == 0xFD ? 0 : 0x1B;
    if (!a6(e)) i = (uint16_t)(i + 9);
    face_block(i);
}

/* $80:B2A2: the character at +82 (tile $38xx for speaker $FD, else $34xx) */
static void talk_char(Enemy *e)
{
    uint16_t t = (uint16_t)((speaker(e) == 0xFD ? 0x3800 : 0x3400) |
                            (uint8_t)(data8(((uint32_t)e->f84 << 16) | w82(e)) - 0x20));
    text_buf[0] = t;
    text_buf[1] = (uint16_t)(t + 0x40);
    set_w98(e, 0x233E);
    text_queue(e);
    set_w9b(e, (uint16_t)(w9b(e) + 0x20));
    set_w98(e, 0x2340);
    text_queue(e);
    set_w9b(e, (uint16_t)(w9b(e) - 0x1F));
    set_w82(e, (uint16_t)(w82(e) + 1));
}

/* $80:B060 / $80:B412: after +80 frames the text cleared; 3 lines of 24 from $4E84 */
static void talk_page(Enemy *e, int faces)
{
    if (--e->f80) return;
    text_clear(e);
    set_w9b(e, 0x4E84);
    set_w9d(e, 2);
    if (faces) { set_a6(e, 0); set_a7(e, 0); e->fa8 = 1; }
    e->timer = 3; e->delay = 0x18;
    e->f80 = 1;
    next_sub(e);
}

/* $80:B10D / $80:B46E: the next page after $38 frames (the step before
 * clears the text) */
static void talk_new_page(Enemy *e, int faces)
{
    if (faces) { set_a6(e, 0); face(e); }
    set_w82(e, (uint16_t)(w82(e) + 1));
    e->f80 = 0x38;
    e->sub -= 2;
}

/* $FA: a new line, after the rest of this one's room */
static int talk_skip_line(Enemy *e)
{
    set_w9b(e, (uint16_t)(e->delay + 0x28 + w9b(e)));
    set_w82(e, (uint16_t)(w82(e) + 1));
    e->delay = 0x18;
    return --e->timer == 0;
}

/* a character typed: 24 a line, 3 lines a page; 1 at the page's end */
static int talk_typed(Enemy *e)
{
    talk_char(e);
    if (--e->delay) return 0;
    e->delay = 0x18;
    set_w9b(e, (uint16_t)(w9b(e) + 0x28));
    return --e->timer == 0;
}

/* $80:B08F: the conversation: the mouth moves (+A8 frames from $80:B175 by
 * the speaker, +A7 the step), a character every 4 frames; $FA a new line,
 * $FE a new page, $FF the end, $FC the second face's other block, any other
 * $8x-$Fx the speaker */
static void talk(Enemy *e)
{
    uint8_t c;
    if (--e->fa8 == 0) {
        uint8_t x = (uint8_t)(a7(e) + 1), a;
        if (speaker(e) == 0xFB) {
            if ((int8_t)(x - 8) >= 0) x = 0;
            a = 0x18;
        } else {
            if ((int8_t)(x - 0x0C) >= 0) x = 0;
            a = e->fa5 ? 0x0C : 0;
        }
        set_a7(e, x);
        e->fa8 = data8(0x80B175u + (uint8_t)(a + x));
        set_a6(e, (uint8_t)~a6(e));
        face(e);
    }
    if (--e->f80) return;
    e->f80 = 4;
    c = data8(((uint32_t)e->f84 << 16) | w82(e));
    if (c == 0xFA) { if (talk_skip_line(e)) talk_new_page(e, 1); return; }
    if (c == 0xFF) { face_block(9); set_w82(e, (uint16_t)(w82(e) + 1)); next_sub(e); return; }   /* $80:B166 */
    if (c == 0xFE) { talk_new_page(e, 1); return; }
    if (c & 0x80) {                                               /* $80:B142 */
        if (c == 0xFC) { face_block(0x12); set_a6(e, 0xFF); }
        else { set_a6(e, 0); face(e); e->fa3 = (uint16_t)((e->fa3 & 0xFF00) | c); }
        set_w82(e, (uint16_t)(w82(e) + 1));
        return;
    }
    if (talk_typed(e)) talk_new_page(e, 1);
}

/* $80:B439: the same without faces */
static void talk_plain(Enemy *e)
{
    uint8_t c;
    if (--e->f80) return;
    e->f80 = 4;
    c = data8(((uint32_t)e->f84 << 16) | w82(e));
    if (c == 0xFA) { if (talk_skip_line(e)) talk_new_page(e, 0); return; }
    if (c == 0xFE) { talk_new_page(e, 0); return; }
    if (c == 0xFF) { set_w82(e, (uint16_t)(w82(e) + 1)); next_sub(e); return; }   /* $80:B49D */
    if (talk_typed(e)) talk_new_page(e, 0);
}

/* ---- type $39: the ending's director ($81:8178, code at $80:C2EE) ----
 * +97 counts the scenes, +7E / +7F a scene's ids or a wait (word), +80 a
 * counter, +82 / +83 a fade's step and end or a text pointer (bank +84),
 * +84 the second layer's x x 2 or the text row, +0C the first camera's
 * x / 2 or the text layer's scroll, +98 / +9A / +9B / +9D the text transfer
 * (buffer, bank, destination, length). */

static void director_init(Enemy *e, World *w)                    /* $80:C2EE */
{
    e->script &= 0xFF00;                                          /* +97 */
    e->state = w->options ? 0 : 0x0E;                             /* $2000 */
    e->sub = 0;
}

static void layer2_left(Enemy *e, World *w)                       /* $80:C407 */
{
    set_w84(e, (uint16_t)(w84(e) - 1));
    w->lv.cam2_x = (uint16_t)(w84(e) >> 1);
}

static void blink(Enemy *e)                                       /* $80:C832 */
{
    uint8_t c = (uint8_t)(e->vx - 1);
    e->vx = (uint16_t)((e->vx & 0xFF00) | c);
    if (c) return;
    e->vx = (uint16_t)((e->vx & 0xFF00) | 0x0A);
    e->f34 ^= 0x01;
}

static void figure_in(Enemy *e)                                   /* $80:C418 */
{
    if ((uint16_t)(e->speed - 0xFFC0) & 0x8000) return;
    e->x = 0x40;
    blink(e);
}

static void cam_right(Enemy *e, World *w)                         /* $80:C44F */
{
    e->speed++;
    w->cam_x = (uint16_t)(e->speed << 1);
    if (w->phys) w->phys->cam_x = w->cam_x;
}

/* $80:C4C3: two rows of 7 characters ($83:E664) into the text layer at $4EC4 */
static void title_text(Enemy *e)
{
    uint16_t src = 0xE664;
    int r, c;
    static const uint16_t dst[4] = { 0x4EC4, 0x4EE4, 0x4F04, 0x4F24 };
    e->f9a = 0x7E;
    e->f80 = 0x83;
    set_w9d(e, 0x0E);
    for (r = 0; r < 2; r++)
        for (c = 0; c < 7; c++) {
            uint16_t t = (uint16_t)(0x3000 | (uint8_t)(data8(0x830000u | src++) - 0x20));
            text_buf[r * 14 + c] = t;
            text_buf[7 + r * 14 + c] = (uint16_t)(t + 0x40);
        }
    set_w7e(e, src);
    for (r = 0; r < 4; r++) {
        set_w98(e, (uint16_t)(0x233E + r * 14));
        set_w9b(e, dst[r]);
        text_queue(e);
    }
}

static void state0(Enemy *e, World *w)                           /* $80:C31F: scene $20 */
{
    switch (e->sub) {
    case 0: scene_ids(e, 0x20, 0x42); return;                    /* $80:CF58 */
    case 2: scene_load(e, w); return;
    case 4: scene_screen(e, w, 1); return;                        /* $80:C34A */
    case 6:                                                       /* $80:C395 */
        hook_a(0x8180DA, 0x1A);
        e->speed = 0xFF80;
        w->cam_x = 0xFF00;
        if (w->phys) w->phys->cam_x = w->cam_x;
        set_w84(e, 0x300);
        w->lv.cam2_x = 0x180;
        dark(e, w);
        return;
    case 8:                                                       /* $80:C3B4 */
        e->f2c = eng_gfx_alloc(0xB400, 0x99, e->base);
        e->f2d = 0x3F;
        e->x = 0x38; e->y = 0x70; e->height = 0;
        e->facing = 0;
        anim_start(&e->an, 0xC9CE);
        e->f34 &= (uint8_t)~0x01;
        e->vx = (uint16_t)((e->vx & 0xFF00) | 0x01);
        next_sub(e);
        return;
    case 0x0A: fade_in(e, 2); return;
    case 0x0C: layer2_left(e, w); fade(e, w); return;
    case 0x0E: layer2_left(e, w); wait_from(e, 0x80D037u); return;
    case 0x10: layer2_left(e, w); figure_in(e); wait(e); return;
    case 0x12: layer2_left(e, w); figure_in(e); set_w7e(e, 0x20); next_sub(e); return;
    case 0x14: case 0x18: cam_right(e, w); layer2_left(e, w); figure_in(e); wait(e); return;
    case 0x16:                                                    /* $80:C45A */
        title_text(e);
        layer2_left(e, w); cam_right(e, w); figure_in(e);
        set_w7e(e, 0x10); next_sub(e);
        return;
    case 0x1A: layer2_left(e, w); cam_right(e, w); figure_in(e); set_w7e(e, 0x88); next_sub(e); return;
    case 0x1C:                                                    /* $80:C483 */
        layer2_left(e, w); cam_right(e, w); figure_in(e);
        wait(e);
        return;
    case 0x1E: layer2_left(e, w); cam_right(e, w); figure_in(e); fade_out(e, 4); return;
    case 0x20: layer2_left(e, w); cam_right(e, w); figure_in(e); fade(e, w); return;
    case 0x22:                                                    /* $80:C4B2 */
        eng_gfx_free(e->f2c);
        e->f34 &= (uint8_t)~0x01;
        next_sub(e);
        return;
    default: next_state(e); return;                               /* $80:D053 */
    }
}

/* $80:C5FF: one typed character (tile $30xx - $20 over $30xx + $20) at
 * column +7E, row +7F (2 rows of 32 a line) from +0C */
static void type_char(Enemy *e, uint16_t a)
{
    uint16_t t = (uint16_t)(a - 0x20);
    text_buf[0] = t;
    text_buf[1] = (uint16_t)(t + 0x40);
    set_w9b(e, (uint16_t)(((e->delay << 6) & 0xFFFF) + e->timer + e->speed));
    set_w98(e, 0x233E);
    text_queue(e);
    set_w9b(e, (uint16_t)(w9b(e) + 0x20));
    set_w98(e, 0x2340);
    text_queue(e);
    set_w9b(e, (uint16_t)(w9b(e) - 0x1F));
}

/* $80:C653: one 2x2-tile character (a, a + 1 over a + $10, a + $11) at
 * column +7E x 2, row +7F */
static void big_char(Enemy *e, uint16_t a)
{
    text_buf[0] = a; text_buf[1] = (uint16_t)(a + 1);
    text_buf[2] = (uint16_t)(a + 0x10); text_buf[3] = (uint16_t)(a + 0x11);
    set_w9b(e, (uint16_t)(((e->delay << 6) & 0xFFFF) + (uint16_t)(e->timer << 1) + e->speed));
    set_w98(e, 0x233E);
    text_queue(e);
    set_w9b(e, (uint16_t)(w9b(e) + 0x20));
    set_w98(e, 0x2342);
    text_queue(e);
    set_w9b(e, (uint16_t)(w9b(e) - 0x1E));
}

/* a text from $83:at (+82, bank +84), its first page after a frame
 * ($80:C573, $80:C6E6, $80:C855, $80:C9E4, $80:CA87) */
static void text_from(Enemy *e, uint16_t at)
{
    e->f9a = 0x7E; e->f84 = 0x83;
    set_w82(e, at);
    e->f80 = 1;
    next_sub(e);
}

/* a page: when +80 runs out the text layer cleared, the characters from
 * `at` in the text layer, `len` bytes a transfer ($80:C58D, $80:C700,
 * $80:C872, $80:C89E, $80:CAA4, $80:CADD) */
static void page_start(Enemy *e, uint16_t at, uint16_t len)
{
    if (--e->f80) return;
    text_clear(e);
    e->speed = at;
    set_w9d(e, len);
    e->timer = e->delay = 0;
    e->f80 = 1;
    next_sub(e);
}

/* $80:C5B0: a character every 4 frames ($FF the end, $FE a page: back a
 * step after $3C frames, the clear and on; another byte with bit 7 a new line) */
static void type_step(Enemy *e)
{
    uint8_t c;
    if (--e->f80) return;
    e->f80 = 4;
    c = data8(((uint32_t)e->f84 << 16) | w82(e));
    set_w82(e, (uint16_t)(w82(e) + 1));
    if (!(c & 0x80)) { type_char(e, (uint16_t)(0x3000 | c)); e->timer++; return; }
    if (c == 0xFF) { next_sub(e); return; }
    if (c == 0xFE) { e->f80 = 0x3C; e->sub -= 2; return; }
    e->timer = 0; e->delay++;
}

static void state1(Enemy *e, World *w)                           /* $80:C547: scene $21, the typed text */
{
    switch (e->sub) {
    case 0: scene_ids(e, 0x20, 0x42); return;
    case 2: scene_load(e, w); return;
    case 4: scene_screen(e, w, 0); return;
    case 6: dark(e, w); return;
    case 8: fade_in(e, 4); return;                                /* $80:C56C */
    case 0x0A: fade(e, w); return;
    case 0x0C: wait_from(e, 0x80D037u); return;
    case 0x0E: case 0x18: wait(e); return;
    case 0x10: text_from(e, 0xE672); return;                     /* $80:C573 */
    case 0x12: page_start(e, 0x4CCE, 2); return;                 /* $80:C58D */
    case 0x14: type_step(e); return;                              /* $80:C5B0 */
    case 0x16: set_w7e(e, 0x88); next_sub(e); return;            /* $80:C5EE */
    case 0x1A: fade_out(e, 4); return;                            /* $80:C5F8 */
    case 0x1C: fade(e, w); return;
    default:                                                      /* $80:C6AC */
        if (w->options > 1) { next_state(e); return; }
        e->state = 0x0E; e->sub = 0;
        return;
    }
}

/* $80:C96B: the credits scroll up the text layer a pixel every other frame;
 * every 16 px a line of 16 characters ($83:E8EB: offsets into $83:DCB8). With eng_extra_credits
 * (the platform's, 16 characters each), eng_extra_credits_n lines go before list line
 * eng_extra_credits_at, the list's later lines after them */
static void credits(Enemy *e, World *w)
{
    uint16_t at;
    int i;
    uint16_t n = (uint16_t)(w82(e) >> 1), x = eng_extra_credits_at, k = eng_extra_credits_n;
    e->speed++;
    w->bg3_y = (uint16_t)(e->speed >> 1);
    if ((uint16_t)(e->speed + 0x1A2) & 0x1F) return;
    if (eng_extra_credits && n >= x && n < x + k) {               /* lines inserted before line x of the list */
        for (i = 0; i < 16; i++) text_buf[i] = (uint16_t)(0x2800 | (uint8_t)eng_extra_credits[n - x][i]);
    } else {
        at = data16(0x83E8EBu + (uint16_t)(2 * (eng_extra_credits && n >= x ? n - k : n)));
        if (at == 0xFFFF) { next_sub(e); return; }
        for (i = 0; i < 16; i++) text_buf[i] = (uint16_t)(0x2800 | data8(0x83DCB8u + (uint16_t)(at + i)));
    }
    set_w98(e, 0x233E);
    set_w9b(e, (uint16_t)(w84(e) + 0x4C00));
    text_queue(e);
    set_w84(e, (uint16_t)((w84(e) + 0x40) & 0x03FF));
    set_w82(e, (uint16_t)(w82(e) + 2));
}

static void credits_start(Enemy *e)                               /* $80:C90A */
{
    e->f9a = 0x7E;
    set_w82(e, 0);
    set_w84(e, 8);
    set_w9d(e, 0x20);
    e->speed = 0xFE5D;
    next_sub(e);
}

static void state14(Enemy *e, World *w)                          /* $80:CCE8: the credits */
{
    switch (e->sub) {
    case 0:                                                       /* $80:D203 */
        screen_off(w);
        hook_ending(0x808FE4);
        w->bg3_x = 0; w->bg3_y = 0xFF2F;
        screen_on(w);
        next_sub(e);
        return;
    case 2: hook_a(0x80210C, 4); credits_start(e); return;       /* $80:CCF5 ($210C: the text layer's characters) */
    case 4: credits(e, w); return;
    default:                                                      /* $80:CD00 */
        text_clear(e);
        e->state = 0x10; e->sub = 0;
        return;
    }
}

/* blocks of characters from $83:src (+7E, bank +80): each a destination
 * (from $4C00), a length in bytes and the characters (tile $28xx), one
 * transfer a block from the buffer's next free word ($80:CDE8, $80:CC84) */
static void text_blocks(Enemy *e, uint16_t src, int blocks)
{
    uint16_t y = 0;
    int k;
    e->f9a = 0x7E; e->f80 = 0x83;
    set_w98(e, 0x233E);
    for (k = 0; k < blocks; k++) {
        uint16_t n, i;
        set_w9b(e, (uint16_t)(data16(0x830000u | src) + 0x4C00)); src = (uint16_t)(src + 2);
        set_w9d(e, data16(0x830000u | src)); src = (uint16_t)(src + 2);
        n = (uint16_t)(w9d(e) >> 1);
        {
            const char *to = 0;                                   /* the platform's line in place of FF2's */
            if (eng_text_from) {
                for (i = 0; i < n && eng_text_from[i] && data8(0x830000u | (uint16_t)(src + i)) == (uint8_t)eng_text_from[i]; i++) ;
                if (i == n && !eng_text_from[n]) to = eng_text_to;
            }
            for (i = 0; i < n; i++) {
                text_buf[(y >> 1) & 0x7F] = (uint16_t)(0x2800 | (to ? (uint8_t)to[i] : data8(0x830000u | src)));
                src++; y = (uint16_t)(y + 2);
            }
        }
        text_queue(e);
        set_w98(e, (uint16_t)(y + 0x233E));
    }
    set_w7e(e, src);
}

/* $80:C8D7: the figure's graphics freed, its blink bit cleared */
static void figure_drop(Enemy *e)
{
    eng_gfx_free(e->f2c);
    e->f34 &= (uint8_t)~0x01;
    next_sub(e);
}

static void blink_hard(Enemy *e, World *w) { if (w->options >= 2) blink(e); }   /* $80:CD48 */

static void state16(Enemy *e, World *w)                          /* $80:CD0C: the closing words */
{
    switch (e->sub) {
    case 0:                                                       /* $80:CD35 */
        blink_hard(e, w);
        w->bg3_y = 0;
        hook_a(0x80210C, 2);
        next_sub(e);
        return;
    case 2:                                                       /* $80:CD55 */
        blink_hard(e, w);
        e->f9a = 0x7E; e->f84 = 0x83;
        set_w82(e, 0xE8CD);
        e->speed = 0x4F18;
        set_w9d(e, 4);
        e->timer = e->delay = 0;
        e->f80 = 1;
        next_sub(e);
        return;
    case 4: {                                                     /* $80:CD83: a big character every 30 frames */
        uint16_t a;
        blink_hard(e, w);
        if (--e->f80) return;
        e->f80 = 0x1E;
        a = data16(((uint32_t)e->f84 << 16) | w82(e));
        set_w82(e, (uint16_t)(w82(e) + 2));
        if (!(a & 0x8000)) { big_char(e, a); e->timer++; return; }
        if (a == 0xFFFF) { next_sub(e); return; }
        e->timer = 0; e->delay++;
        return;
    }
    case 6: blink_hard(e, w); set_w7e(e, 0xB4); next_sub(e); return;
    case 8: blink_hard(e, w); wait(e); return;
    case 0x0A: blink_hard(e, w); fade_out(e, 4); return;
    case 0x0C: blink_hard(e, w); fade(e, w); return;
    case 0x0E:                                                    /* $80:CDD2 */
        text_clear(e);
        if (w->options >= 2) { screen_off(w); figure_drop(e); return; }   /* $80:CDE1: state 6's figure */
        next_sub(e);
        return;
    case 0x10: {                                                  /* $80:CDE8: the last words, 4 blocks from $83:EBED */
        hook_ending(0x808FE4);
        w->cam_x = w->cam_y = 0;
        w->lv.cam2_x = w->lv.cam2_y = 0;
        if (w->phys) { w->phys->cam_x = 0; w->phys->cam_y = 0; }
        hook_a(0x80210C, 4);
        text_blocks(e, 0xEBED, 4);
        next_sub(e);
        return;
    }
    case 0x12: {                                                  /* $80:CE60: the figures by the options ($82:E516) */
        uint8_t x = data8(0x82E516u + w->options), n = data8(0x82E516u + x);
        x++;
        while (n--) {
            uint16_t fx = data16(0x82E516u + x), fy = data16(0x82E518u + x);
            uint8_t sub = data8(0x82E51Au + x);
            x = (uint8_t)(x + 5);
            w->scratch_201f = (uint8_t)fx; w->scratch_2020 = (uint8_t)(fx >> 8);
            if (w->phys) w->phys->push_x = fy;
            w->scratch_2023 = 0;
            w->scratch_2027 = (uint16_t)(0x3C | (sub << 8));
            obj_spawn(w, 0x3C, sub, 0, fx, fy, 0);
        }
        hook_ending(0x80808B);                                    /* colour math ($2130, $212D, $2131) */
        next_sub(e);
        return;
    }
    case 0x14: fade_in(e, 4); return;
    case 0x16: case 0x20: fade(e, w); return;
    case 0x18: set_w7e(e, 0xB4); next_sub(e); return;             /* $80:CEC2 */
    case 0x1A: wait(e); return;
    case 0x1C:                                                    /* $80:CECC: a button on either pad */
        if (w->pads_any & 0xF0C0) next_sub(e);
        return;
    case 0x1E: fade_out(e, 4); return;
    default: e->state = 0x0C; e->sub = 0; return;                 /* $80:CEDD */
    }
}

/* ---- the harder endings' scenes (options 2 and 3) ---- */

static void state4(Enemy *e, World *w)                           /* $80:C6C1: scene $22, typed text */
{
    switch (e->sub) {
    case 0: scene_ids(e, 0x20, 0x42); return;
    case 2: scene_load(e, w); return;
    case 4: scene_screen(e, w, 0); return;
    case 6: dark(e, w); return;
    case 8: fade_in(e, 4); return;                                /* $80:C56C */
    case 0x0A: case 0x1C: fade(e, w); return;
    case 0x0C: wait_from(e, 0x80D037u); return;
    case 0x0E: case 0x18: wait(e); return;
    case 0x10: text_from(e, 0xE6BE); return;                     /* $80:C6E6 */
    case 0x12: page_start(e, 0x4CC2, 2); return;                 /* $80:C700 */
    case 0x14: type_step(e); return;
    case 0x16: set_w7e(e, 0x88); next_sub(e); return;            /* $80:C5EE */
    case 0x1A: fade_out(e, 4); return;                            /* $80:C5F8 */
    default: next_state(e); return;
    }
}

/* $80:C766: the second layer at $E0, colours $60-$6F darkened fully, dark */
static void figure_scene_dark(Enemy *e, World *w)
{
    w->lv.cam2_x = 0xE0;
    w->scratch_201f = 0x1F;
    pal_store_dim(w, 0x3440, 0x60, 16);                           /* $80:C780 */
    dark(e, w);
}

/* $80:C926: the credits over the scene, colours $60-$6F brightened as the
 * scroll (+0C + $76) / 4 goes from 0 to $1F; after them (options 2 and
 * less) the closing words */
static void credits_over(Enemy *e, World *w)
{
    uint16_t v = (uint16_t)(e->speed + 0x76);
    if (!(v & 0x8000) && (v >> 2) < 0x20) {
        w->scratch_201f = (uint8_t)(0x1F - (v >> 2));
        pal_store_dim(w, 0x3440, 0x60, 16);
    }
    credits(e, w);
    if (e->sub == 0x26 || w->options > 2) return;
    text_clear(e);
    e->state = 0x10; e->sub = 0;
}

static void state6(Enemy *e, World *w)                           /* $80:C723: the figure, the credits */
{
    switch (e->sub) {
    case 0: scene_ids(e, 0x20, 0x42); return;
    case 2: scene_load(e, w); return;
    case 4: scene_screen(e, w, 0); return;
    case 6: figure_scene_dark(e, w); return;
    case 8:                                                       /* $80:C7EA */
        e->f2c = eng_gfx_alloc(0xB400, 0x99, e->base);
        e->f2d = 0x31;
        e->x = 0x38; e->y = 0x58; e->height = 0;
        e->facing = 0;
        anim_start(&e->an, 0xC9C7);
        e->vx = (uint16_t)((e->vx & 0xFF00) | 0x01);
        next_sub(e);
        return;
    case 0x32: set_w7e(e, 0x78); next_sub(e); return;            /* $80:CA01 */
    case 0x3A: figure_drop(e); return;
    case 0x3C: next_state(e); return;
    }
    blink(e);                                                     /* $80:C832 */
    switch (e->sub) {
    case 0x0A: fade_in(e, 4); return;
    case 0x0C: case 0x38: fade(e, w); return;
    case 0x0E: wait_from(e, 0x80D037u); return;
    case 0x10: case 0x1E: case 0x34: wait(e); return;
    case 0x12: text_from(e, 0xE737); return;
    case 0x14: page_start(e, 0x4CCE, 2); return;
    case 0x16: case 0x1A: case 0x30: type_step(e); return;
    case 0x18: case 0x2E: page_start(e, 0x4C8E, 2); return;
    case 0x1C: set_w7e(e, 0x88); next_sub(e); return;
    case 0x20: case 0x28: text_clear(e); next_sub(e); return;    /* $80:C8E8 */
    case 0x22:                                                    /* $80:C8F1 */
        w->bg3_y = 0xFF2F;
        hook_a(0x80210C, 4);
        next_sub(e);
        return;
    case 0x24: credits_start(e); return;
    case 0x26: credits_over(e, w); return;
    case 0x2A:                                                    /* $80:C9D1 */
        w->bg3_y = 0;
        hook_a(0x80210C, 2);
        next_sub(e);
        return;
    case 0x2C: text_from(e, 0xE7B7); return;
    case 0x36: fade_out(e, 4); return;
    default: glue_unported = __LINE__; return;
    }
}

/* $80:CA67: every 12 frames the second layer a pixel on (+1B) */
static void layer2_step(Enemy *e, World *w)
{
    uint8_t c = (uint8_t)(e->vx - 1);
    e->vx = (uint16_t)((e->vx & 0xFF00) | c);
    if (c) return;
    e->vx = (uint16_t)((e->vx & 0xFF00) | 0x0C);
    e->vxfrac++;
    w->lv.cam2_x = e->vxfrac;
}

/* $80:CB03: a big character every 30 frames from [+82] ($FFFF the end,
 * $FFFE a page: back a step after $3C frames, another negative word a new line) */
static void big_step(Enemy *e)
{
    uint16_t a;
    if (--e->f80) return;
    e->f80 = 0x1E;
    a = data16(((uint32_t)e->f84 << 16) | w82(e));
    set_w82(e, (uint16_t)(w82(e) + 2));
    if (!(a & 0x8000)) { big_char(e, a); e->timer++; return; }
    if (a == 0xFFFF) { next_sub(e); return; }
    if (a == 0xFFFE) { e->f80 = 0x3C; e->sub -= 2; return; }
    e->timer = 0; e->delay++;
}

static void state8(Enemy *e, World *w)                           /* $80:CA0B: the second layer moving, typed and big text */
{
    switch (e->sub) {
    case 0: scene_ids(e, 0x20, 0x42); return;
    case 2: scene_load(e, w); return;
    case 4:                                                       /* $80:CA38: past the dark step */
        scene_screen(e, w, 1);
        next_sub(e);
        return;
    case 6: dark(e, w); return;
    case 8:                                                       /* $80:CA51 */
        e->vxfrac = 0x100;
        e->vx = (uint16_t)((e->vx & 0xFF00) | 0x01);
        fade_in(e, 4);
        return;
    case 0x26: next_state(e); return;
    }
    layer2_step(e, w);
    switch (e->sub) {
    case 0x0A: case 0x24: fade(e, w); return;
    case 0x0C: wait_from(e, 0x80D037u); return;
    case 0x0E: case 0x18: case 0x20: wait(e); return;
    case 0x10: text_from(e, 0xE885); return;
    case 0x12: page_start(e, 0x4EC4, 2); return;
    case 0x14: type_step(e); return;
    case 0x16: set_w7e(e, 0xF0); next_sub(e); return;            /* $80:CAD0 */
    case 0x1A: page_start(e, 0x4F18, 4); return;                 /* $80:CADD */
    case 0x1C: big_step(e); return;
    case 0x1E: set_w7e(e, 0x88); next_sub(e); return;
    case 0x22: fade_out(e, 4); return;
    default: glue_unported = __LINE__; return;
    }
}

/* the platform's part of $80:CC14: $480 bytes of the scene's graphics
 * ($7F:E000) to VRAM $3800 */
void (*eng_ending_gfx)(uint32_t src, uint16_t vram, uint16_t bytes);

static void stateA(Enemy *e, World *w)                           /* $80:CB4E: the last picture */
{
    switch (e->sub) {
    case 0:                                                       /* $80:CB69 */
        w->adc6 = 0x18;
        screen_off(w);
        hook_ending(0x808FE4);
        hook_ending(0x80A56F);
        next_sub(e);
        return;
    case 2:                                                       /* $80:CB81 */
        hook_ending(0x809031);
        palette_set(w, 0x35);
        w->cam_x = w->cam_y = 0;
        w->lv.cam2_x = w->lv.cam2_y = 0;
        w->bg3_x = 0; w->bg3_y = 0xFFFF;
        cam_reset(w);
        cam2_reset(w);
        next_sub(e);
        return;
    case 4: {                                                     /* $80:CBB1: three 8x12-tile blocks of BG1 drawn ($80:D3AC) */
        int k;
        for (k = 0; k < 3; k++) {
            BgCopy c;
            c.src_x = c.dst_x = data16(0x80D3ACu + (uint16_t)(k * 4));
            c.src_y = c.dst_y = data16(0x80D3AEu + (uint16_t)(k * 4));
            c.width = 8; c.rows = 0x0C; c.keep = 0; c.layer = 0;
            hook_a(0x80A340, 0);
            eng_bg_copy(&c);
        }
        hook_a(0x80210C, 4);
        hook_ending(0x80808B);                                    /* colour math ($2130, $212D, $2131) */
        next_sub(e);
        return;
    }
    case 6: {                                                     /* $80:CC14 */
        uint16_t row[12];
        int k, i;
        if (eng_ending_gfx) eng_ending_gfx(0x7FE000u, 0x3800, 0x480);
        for (k = 0; k < 3; k++) {                                 /* rows of 12 tiles: $83:D82A + $18 k to $5ACA + $20 k */
            for (i = 0; i < 12; i++) row[i] = data16(0x83D82Au + (uint16_t)(k * 0x18 + i * 2));
            if (eng_ending_text) eng_ending_text((uint16_t)(0x5ACA + k * 0x20), 12, row);
        }
        hook_a(0x80BB0A, 0);
        pal_store_level(w, 0, 0x6480, 0x10, 16);                  /* $80:BB0A: colours $10-$1F */
        next_sub(e);
        return;
    }
    case 8: hook_a(0x80210C, 4); text_blocks(e, 0xEC38, 3); next_sub(e); return;   /* $80:CC84 */
    case 0x0A: fade_in(e, 4); return;
    case 0x0C: case 0x12: fade(e, w); return;
    case 0x0E: if (w->pads_any & 0xF0C0) next_sub(e); return;     /* $80:CECC */
    case 0x10: fade_out(e, 4); return;
    default: next_state(e); return;
    }
}

/* ---- type $38: the scenes after the credits ($81:8118, code at $80:AAA8):
 * sub-type 0 the scenes' director (+97 the scene), 1 a figure ---- */

static void scenes_init(Enemy *e, World *w)                       /* $80:AAA8 */
{
    (void)w;
    e->fa2 = 0;
    if (!e->f04) {
        e->script &= 0xFF00;
        e->state = 0;
    } else {
        e->f2c = eng_gfx_alloc(0xB400, 0x99, e->base);
        e->f2d = 0x48;
        anim_start(&e->an, 0xC631);
        e->state = 0x0E;
    }
    e->sub = 0;
}

static void scenes_remove(Enemy *e, World *w)                     /* $80:AAE1 */
{
    if (!e->f04) window_off(e, w);
    else eng_gfx_free(e->f2c);
}

/* the cameras at (x, 0) and (x2, 0), the text layer at the origin; both drawn */
static void scene_cams(Enemy *e, World *w, uint16_t x, uint16_t x2, int layer2)
{
    hook_ending(0x809031);
    palette_set(w, (uint8_t)(e->delay + n97(e)));
    w->cam_x = x; w->cam_y = 0;
    if (layer2) { w->lv.cam2_x = x2; w->lv.cam2_y = 0; }
    w->bg3_x = 0; w->bg3_y = 0;
    cam_reset(w);
    if (layer2) cam2_reset(w);
    hook_ending(0x8090B1);
    if (layer2) hook_ending(0x8090DE);
    next_sub(e);
}

/* $80:ACD6: every 8 frames the 32x12-tile BG2 block at ($100, $70) from the
 * next of three frames (+0E counts 0-2, as a word over +0E / +0F) */
static void waves(Enemy *e)
{
    e->speed++;
    if (e->speed & 7) return;
    {
        uint16_t v = (uint16_t)((e->facing | ((e->xfrac & 0xFF) << 8)) + 1);
        BgCopy c;
        if (v >= 3) v = 0;
        e->facing = (uint8_t)v;
        e->xfrac = (uint16_t)((e->xfrac & 0xFF00) | (v >> 8));
        c.src_x = (uint16_t)(((v << 8) & 0x0300) + 0x100); c.src_y = 0x70;
        c.dst_x = 0x100; c.dst_y = 0x70;
        c.width = 0x20; c.rows = 0x0C;
        c.keep = 0; c.layer = 1;
        hook_a(0x80A340, 1);
        eng_bg_copy(&c);
    }
}

static void darken(World *w, uint8_t level) { w->scratch_201f = level; pal_store_dim(w, 0x3140, 0x60, 16); }   /* $80:AD23: colours $60-$6F darkened */

/* $80:AEEA: 32 bytes of colours ($7F:ADC0 + 32 (a & 3)) into the palette buffer at $7E:207E */
static void heart_colours(uint8_t a)
{
    int i;
    for (i = 0; i < 16; i++) ff2_pal[0x20 + i] = eng_pal_store ? eng_pal_store((uint16_t)(0x2DC0 + ((a & 3) << 5) + i * 2)) : 0;
    eng_palette_copy((uint16_t)(0xADC0 + ((a & 3) << 5)), 0x207E, 0x20);   /* (the platform's notice) */
}

/* $80:AE8D: every 8 frames the next beat ($80:AECA; 0: sound $48) */
static void beat(Enemy *e)
{
    uint16_t n;
    set_w82(e, (uint16_t)(w82(e) + 1));
    if (w82(e) & 7) return;
    n = (uint16_t)((w82(e) & 0xF8) >> 3);
    if (n == 0x0F) hook_a(0x8180C4, 0x27);
    {
        uint8_t a = data8(0x80AECAu + n);
        if (!a) eng_sound(0x48);
        heart_colours(a);
    }
}

/* $80:B19F: the window's circle (+42 its radius, +7E / +80 / +82 / +84 the
 * midpoint walk; the table $7E:D8F0 is the SNES's) */
static void circle(Enemy *e)
{
    uint16_t r = e->oxfrac, x = 0, y = r, d = (uint16_t)(3 - r - r);
    do {
        set_w84(e, (uint16_t)(y * 3));
        set_w84(e, (uint16_t)(x * 3));
        if (d & 0x8000) d = (uint16_t)(d + x * 4 + 6);
        else { d = (uint16_t)(d + (uint16_t)(x - y) * 4 + 6); y--; }
        x++;
    } while (y >= x);
    set_w7e(e, x);
    e->f80 = (uint8_t)y; e->f81 = (uint8_t)(y >> 8);
    set_w82(e, d);
    hook_ending(0x80B19F);
    e->oxfrac++;
    if (e->oxfrac >= 0x38) next_sub(e);
}

static void scenes_update(Enemy *e, World *w)                     /* $80:AAF3 */
{
    if (e->state == 0x0E) { anim_advance(&e->an); return; }       /* $80:B5B6 */
    if (e->state == 0x0C) { ending_done(w); return; }
    switch (e->state) {
    case 0:                                                       /* $80:AB0B: scene $1A */
        switch (e->sub) {
        case 0: scene_ids(e, 0x1A, 0x3B); return;
        case 2: scene_load(e, w); return;
        case 4: scene_screen(e, w, 0); return;
        case 6: dark(e, w); return;
        case 8: eng_sound(0x0C); fade_in(e, 2); return;          /* $80:AB26 */
        case 0x0A: case 0x12: fade(e, w); return;
        case 0x0C: wait_from(e, 0x80D019u); return;
        case 0x0E: wait(e); return;
        case 0x10: fade_out(e, 2); return;                        /* $80:AB35 */
        default: next_state(e); return;
        }
    case 2:                                                       /* $80:AB3C: scene $1B, the sea */
        switch (e->sub) {
        case 0: scene_ids(e, 0x1A, 0x3B); return;
        case 2: scene_load(e, w); return;
        case 4:                                                   /* $80:AB67 */
            hook_ending(0x809031);
            palette_set(w, (uint8_t)(e->delay + n97(e)));
            w->cam_x = w->cam_y = 0; w->lv.cam2_x = w->lv.cam2_y = 0;
            w->bg3_x = 0; w->bg3_y = 0;
            cam_reset(w); cam2_reset(w);
            hook_ending(0x8090B1); hook_ending(0x8090DE);
            next_sub(e);
            return;
        case 6:                                                   /* $80:ABA5 */
            w->lv.cam2_x = 0x100;
            w->bg3_x &= 0xFF00;
            w->bg3_y = (uint16_t)((w->bg3_y & 0xFF00) | 0x2F);
            dark(e, w);
            return;
        case 8: hook_a(0x8180DA, 0x19); fade_in(e, 2); return;   /* $80:ABBA */
        case 0x0A: fade(e, w); return;
        case 0x0C: wait_from(e, 0x80D019u); return;
        case 0x0E: wait(e); return;
        case 0x10:                                                /* $80:ABC9 */
            e->timer = 0x3C; e->delay = 0x41;
            set_w82(e, 0x100);
            e->f80 = 1;
            next_sub(e);
            return;
        case 0x12: {                                              /* $80:ABE2: a palette fade in 16 steps */
            uint16_t v;
            if (--e->f80) return;
            e->f80 = 3;
            v = (uint16_t)(w82(e) - 0x10);
            if (v & 0x8000) { next_sub(e); return; }
            set_w82(e, v);
            w->scratch_201f = (uint8_t)v; w->scratch_2020 = (uint8_t)(v >> 8);
            pal_set_mix(w, e->timer, e->delay);                       /* sets +7E and +7F mixed by v */
            return;
        }
        case 0x14:                                                /* $80:AC02 */
            darken(w, 0x1F);
            hook_ending(0x80808B);
            next_sub(e);
            return;
        case 0x16: text_scroll_start(e); e->speed = 0; e->facing = 0; return;   /* $80:AC27 */
        case 0x18: {                                              /* $80:AC49 */
            uint16_t v = (uint16_t)(w7e(e) + 0xEE);
            if (!(v & 0x8000)) {
                v >>= 2;
                if (v < 0x20) darken(w, (uint8_t)(0x1F - (uint8_t)v));
            }
            waves(e);
            text_scroll(e, w, 0x83DCB8u);
            return;
        }
        case 0x1A: waves(e); set_w7e(e, 0x3C); next_sub(e); return;
        case 0x1C: waves(e); wait(e); return;
        case 0x1E: waves(e); fade_out(e, 2); return;
        case 0x20: waves(e); fade(e, w); return;
        case 0x22: hook_a(0x808082, 0x17); next_sub(e); return;   /* $80:ACBC */
        default: next_state(e); return;
        }
    case 4:                                                       /* $80:AD8D: scene $1C, the heart */
        switch (e->sub) {
        case 0: scene_ids(e, 0x1A, 0x3B); return;
        case 2: scene_load(e, w); return;
        case 4: scene_cams(e, w, 0, 0, 0); return;                /* $80:ADB0 */
        case 6: dark(e, w); return;
        case 8:                                                   /* $80:ADDA */
            window_on(e, w);
            heart_colours(2);
            w->brightness = 0x0F;
            next_sub(e);
            return;
        case 0x0A: wait_from(e, 0x80D019u); return;
        case 0x0C: wait(e); return;
        case 0x14: beat(e); wait(e); return;                      /* $80:AE76 */
        case 0x0E:                                                /* $80:AE12 */
            set_w7e(e, 0x165);
            hook_a(0x8180C4, 0x25);
            eng_sound(0x31);
            e->f80 = 2;
            set_w82(e, 0);
            next_sub(e);
            return;
        case 0x10:                                                /* $80:AE34: the window closes in */
            beat(e);
            if (--e->f80) return;
            e->f80 = 2;
            hook_ending(0x80AE34);
            if (w7e(e) == 0x60) { next_sub(e); return; }
            set_w7e(e, (uint16_t)(w7e(e) - 3));
            return;
        case 0x12: beat(e); set_w7e(e, 0xB4); next_sub(e); return;
        case 0x16: fade_out(e, 2); return;
        case 0x18: fade(e, w); return;
        case 0x1A: window_off(e, w); next_sub(e); return;         /* $80:AE7C */
        default: hook_a(0x8180C4, 0x25); next_state(e); return;  /* $80:AE82 */
        }
    case 6:                                                       /* $80:AF03: scene $1D, the text */
        switch (e->sub) {
        case 0: scene_ids(e, 0x1A, 0x3B); return;
        case 2: scene_load(e, w); return;
        case 4: scene_screen(e, w, 0); return;
        case 6: dark(e, w); return;
        case 8: hook_a(0x8180DA, 0x22); fade_in(e, 2); return;   /* $80:AF26 */
        case 0x0A: case 0x1A: fade(e, w); return;
        case 0x0C: wait_from(e, 0x80D019u); return;
        case 0x0E: case 0x16: wait(e); return;
        case 0x10: text_scroll_start(e); return;                  /* $80:AF35 */
        case 0x12: text_scroll(e, w, 0x83DE44u); return;          /* $80:AF51 */
        case 0x14: set_w7e(e, 0x3C); next_sub(e); return;
        case 0x18: fade_out(e, 2); return;
        default: next_state(e); return;
        }
    case 8:                                                       /* $80:AF86: scene $1E, the conversation */
        switch (e->sub) {
        case 0: scene_ids(e, 0x1A, 0x3B); return;
        case 2: scene_load(e, w); return;
        case 4: scene_cams(e, w, 0x100, 0x200, 1); return;        /* $80:AFB9 */
        case 6:                                                   /* $80:AFF7 */
            e->fa3 = 0; e->fa5 = 0; e->fa6 = 0; e->fa8 = 0;
            dark(e, w);
            return;
        case 8: window_on(e, w); w->brightness = 0; next_sub(e); return;   /* $80:B008 */
        case 0x0A: eng_sound(0x47); fade_in(e, 2); return;       /* $80:B037 */
        case 0x0C: case 0x28: fade(e, w); return;
        case 0x0E: wait_from(e, 0x80D019u); return;
        case 0x10: case 0x24: wait(e); return;
        case 0x12: case 0x1C:                                     /* $80:B046, $80:B243 */
            e->f9a = 0x7E; e->f84 = 0x83;
            set_w82(e, e->sub == 0x12 ? 0xDF80 : 0xDFA3);
            e->f80 = 8;
            next_sub(e);
            return;
        case 0x14: case 0x1E: talk_page(e, 1); return;            /* $80:B060 */
        case 0x16: case 0x20: talk(e); return;                    /* $80:B08F */
        case 0x18: e->oxfrac = 1; next_sub(e); return;            /* $80:B195 */
        case 0x1A: circle(e); return;
        case 0x22: set_w7e(e, 0x78); next_sub(e); return;         /* $80:B25D */
        case 0x26: fade_out(e, 2); return;
        case 0x2A: window_off(e, w); next_sub(e); return;
        default: next_state(e); return;
        }
    case 0x0A:                                                    /* $80:B36A: scene $1F, the parting */
        switch (e->sub) {
        case 0: scene_ids(e, 0x1A, 0x3B); return;
        case 2: scene_load(e, w); return;
        case 4: scene_cams(e, w, 0, 0x200, 1); return;            /* $80:B39B */
        case 6:                                                   /* $80:B3D6 */
            w->cam_x = 0x60;
            if (w->phys) w->phys->cam_x = w->cam_x;
            w->lv.cam2_x = 0x100;
            cam2_reset(w);
            hook_ending(0x8090DE);
            dark(e, w);
            return;
        case 8: fade_in(e, 2); return;
        case 0x0A: fade(e, w); return;
        case 0x0C: set_w7e(e, 0); next_sub(e); return;            /* $80:B4A4 */
        case 0x0E: {                                              /* $80:B4AE: the camera pans */
            uint16_t v;
            set_w7e(e, (uint16_t)(w7e(e) + 1));
            v = (uint16_t)(0x70 - w7e(e));
            if (!(v & 0x8000) && ((uint16_t)(v - 0x60) & 0x8000)) {
                w->cam_x = v;
                if (w->phys) w->phys->cam_x = v;
            }
            w->lv.cam2_x = (uint16_t)((w7e(e) << 1) + 0x100);
            if (!((uint16_t)(w->lv.cam2_x - 0x1FC) & 0x8000)) {
                set_w82(e, 0xE0E1);
                e->f80 = 0x1E;
                next_sub(e);
            }
            return;
        }
        case 0x10:                                                /* $80:B3F8 */
            e->f9a = 0x7E; e->f84 = 0x83;
            set_w82(e, 0xE0E1);
            e->f80 = 8;
            next_sub(e);
            return;
        case 0x12: talk_page(e, 0); return;                       /* $80:B412 */
        case 0x14: talk_plain(e); return;                         /* $80:B439 */
        case 0x16: {                                              /* $80:B4E2: the two figures */
            Enemy *f = 0;
            e->timer = 0x40;
            w->scratch_201f = 0x1F;
            pal_rom_dim(w, 0x1C);
            hook_ending(0x80808B);
            {
                static const uint16_t fx[2] = { 0xA8, 0xB8 };
                int i;
                for (i = 0; i < 2; i++) {
                    w->scratch_201f = (uint8_t)fx[i]; w->scratch_2020 = 0;
                    if (w->phys) w->phys->push_x = 0x50;
                    w->scratch_2023 = 0;
                    w->scratch_2027 = 0x0138;
                    f = obj_spawn(w, 0x38, 1, 0, fx[i], 0x50, 0);
                }
            }
            set_w82(e, f ? f->base : 0);
            next_sub(e);
            return;
        }
        case 0x18:                                                /* $80:B53F */
            if (!e->timer) { next_sub(e); return; }
            e->timer--;
            w->scratch_201f = (uint8_t)(e->timer >> 1);
            pal_rom_dim(w, 0x1C);
            return;
        case 0x1A: set_w7e(e, 0x3C); text_clear(e); next_sub(e); return;   /* $80:B556 */
        case 0x1C: case 0x24: wait(e); return;
        case 0x1E: e->timer = 0x20; next_sub(e); return;          /* $80:B563 */
        case 0x20:                                                /* $80:B56C */
            e->timer--;
            w->scratch_201f = (uint8_t)(0x1F - e->timer);
            pal_set_dim(w, 0x40);
            if (!e->timer || (e->timer & 0x80)) next_sub(e);
            return;
        case 0x22: set_w7e(e, 0x32); next_sub(e); return;         /* $80:B58D */
        case 0x26: set_w7e(e, 0x20); next_sub(e); return;         /* $80:B597 */
        case 0x28: {                                              /* $80:B5A1: the second figure walks */
            Enemy *f = world_enemy(w, w82(e));
            if (f) f->x = (uint16_t)((w7e(e) >> 1) + 0xA8);
            wait(e);
            return;
        }
        default: next_state(e); return;
        }
    default: glue_unported = __LINE__; return;
    }
}

/* ---- type $35: the end's director ($81:8138, code at $80:B778) ---- */

static void end_update(Enemy *e, World *w)                        /* $80:B782 (state 0 only) */
{
    switch (e->sub) {
    case 0:                                                       /* $80:B79F */
        if (!e->step) { e->timer = 0x50; e->step = 2; return; }
        if (!--e->timer) next_sub(e);
        return;
    case 2:                                                       /* $80:B7BD */
        if (e->step == 0) { e->timer = 0x1E; e->step = 2; return; }
        if (e->step == 2) { if (!--e->timer) e->step = 4; return; }
        if (e->timer == 0x80) { w->lv.d60e = (uint16_t)((w->lv.d60e & 0xFF00) | (uint8_t)(w->lv.d60e + 1)); next_sub(e); }
        else if (!(e->timer & 3)) { w->scratch_201f = (uint8_t)((e->timer >> 2) ^ 0x1F); pal_set_dim(w, 0x27); }
        e->timer++;
        return;
    case 4:                                                       /* $80:B80A */
        if (!e->step) { e->timer = 0; e->step = 2; return; }
        if (++e->timer & 3) return;
        if ((e->timer >> 2) >= 8) { next_sub(e); return; }
        palette_set(w, (uint8_t)((e->timer >> 2) + 0x27));
        return;
    case 6:                                                       /* $80:B837 */
        switch (e->step) {
        case 0: e->timer = 0x3C; e->step = 2;
            /* fall through */
        case 2:
            if (!--e->timer) { e->step = 4; return; }
            if (e->timer == 0x10) eng_sound(0x46);
            return;
        case 4: {                                                 /* $2032 down to 9, 9 a frame */
            uint16_t v = (uint16_t)(w->lv.cam_copy[0] - 9);
            if (v == 0 || w->lv.cam_copy[0] < 9) { e->step = 6; v = 0; }
            w->lv.cam_copy[0] = v;
            return;
        }
        case 6: {
            uint8_t b = (uint8_t)(w->lv.cam_copy[0] + 1);
            w->lv.cam_copy[0] = (uint16_t)((w->lv.cam_copy[0] & 0xFF00) | b);
            if (b >= 4) e->step = 8;
            return;
        }
        case 8: {
            uint8_t b = (uint8_t)(w->lv.cam_copy[0] - 1);
            w->lv.cam_copy[0] = (uint16_t)((w->lv.cam_copy[0] & 0xFF00) | b);
            if (!b) e->step = 0x0A;
            return;
        }
        default: next_sub(e); return;
        }
    case 8:                                                       /* $80:B8A5: the last palettes $83:D812 / $83:D81E */
        if (e->step == 0) { e->timer = e->delay = 0; e->step = 2; return; }
        if (e->step == 2) {
            e->timer = data8(0x83D812u + e->delay);
            palette_set(w, data8(0x83D81Eu + e->delay));
            if ((int8_t)--e->timer < 0) {
                w->lv.d60e = (uint16_t)((w->lv.d60e & 0xFF00) | (uint8_t)(w->lv.d60e + 1));
                e->flags |= 0x40;
                return;
            }
            e->delay++;
            e->step = 4;
            return;
        }
        if (!--e->timer) e->step = 2;
        return;
    default: glue_unported = __LINE__; return;
    }
}

/* ---- type $36: the end's figure ($81:8158, code at $80:B8F0) ---- */

static void end_figure_init(Enemy *e, World *w)                   /* $80:B8F0 */
{
    (void)w;
    e->f2c = eng_gfx_alloc(0xB400, 0x99, e->base);
    e->f2d = 0x48;
    e->state = 0;
}

static void end_figure_update(Enemy *e, World *w)                 /* $80:B915 */
{
    switch (e->state) {
    case 0:                                                       /* $80:B927 */
        anim_start(&e->an, 0xC4D2);
        w->scratch_201f = 0;
        pal_rom_dim(w, 0x2B);
        e->timer = 0x20;
        e->state += 2;
        return;
    case 2: set_w7e(e, 0x140); e->state += 2; break;              /* $80:B95E */
    case 4: { uint16_t t = (uint16_t)(w7e(e) - 1); set_w7e(e, t); if (!t) e->state += 2; break; }
    case 6: e->timer = 0; e->state += 2; break;                   /* $80:B97B */
    default:                                                      /* $80:B985: fades in */
        w->scratch_201f = e->timer;
        pal_rom_dim(w, 0x2B);
        if (++e->timer >= 0x20) e->flags |= 0x40;
        break;
    }
    anim_advance(&e->an);
}

static void director_update(Enemy *e, World *w)                  /* $80:C301 */
{
    switch (e->state) {
    case 0: state0(e, w); return;
    case 2: state1(e, w); return;
    case 4: state4(e, w); return;
    case 6: state6(e, w); return;
    case 8: state8(e, w); return;
    case 0x0A: stateA(e, w); return;
    case 0x0C: ending_done(w); return;
    case 0x0E: state14(e, w); return;
    case 0x10: state16(e, w); return;
    default: glue_unported = __LINE__; return;
    }
}

int ending_init(Enemy *e, World *w)
{
    (void)w;
    if (e->desc == FIGURE_DESC) figure_init(e);
    else if (e->desc == DIRECTOR_DESC) director_init(e, w);
    else if (e->desc == SCENES_DESC) scenes_init(e, w);
    else if (e->desc == END_DESC) { e->state = e->sub = e->step = 0; }   /* $80:B778 */
    else if (e->desc == END_FIGURE_DESC) end_figure_init(e, w);
    else return 0;
    return 1;
}

int ending_update(Enemy *e, World *w)
{
    (void)w;
    if (e->desc == FIGURE_DESC) return 1;                          /* $80:CF46: draws only */
    if (e->desc == DIRECTOR_DESC) { director_update(e, w); return 1; }
    if (e->desc == SCENES_DESC) { scenes_update(e, w); return 1; }
    if (e->desc == END_DESC) { end_update(e, w); return 1; }
    if (e->desc == END_FIGURE_DESC) { end_figure_update(e, w); return 1; }
    return 0;
}

int ending_remove(Enemy *e, World *w)
{
    (void)w;
    if (e->desc == FIGURE_DESC) figure_remove(e);
    else if (e->desc == DIRECTOR_DESC) return 1;                   /* $80:C300 */
    else if (e->desc == SCENES_DESC) scenes_remove(e, w);
    else if (e->desc == END_DESC) return 1;                        /* $80:B781 */
    else if (e->desc == END_FIGURE_DESC) eng_gfx_free(e->f2c);     /* $80:B90C */
    else return 0;
    return 1;
}

/* $82:E161's frame fields (as frame.c's, which the checks do not link) */
static void fields(Anim *a, uint8_t *box, uint8_t *attack, uint8_t *pal_drawn, uint8_t pal)
{
    uint32_t f;
    a->flags33 = a->flags;
    if (!(a->flags & 1)) return;
    *pal_drawn = pal;                                             /* +5B = +2D */
    f = ((uint32_t)a->frame_bank << 16) | a->frame;
    *box = data8(f + 1);
    *attack = data8(f + 2);
}

/* the ending's loop bodies ($80:C2BE-$80:C2D6, the scenes' $80:AA69-$80:AA81,
 * the end's $80:B743-$80:B757 without the shake), once a frame: the draw list
 * reset ($82:E28A), the objects ($80:F2B2: the players' wall probes, then
 * every enemy-area slot), the shake ($80:91A1), the draw pass's frame fields
 * ($82:E161; $82:E2B0's held objects: none here) and the removals
 * ($80:F309); 1 once $D60E is set (the loop's end) */
int ending_frame(World *w, int shake)
{
    int i;
    hook_ending(0x82E28A);
    stage_wall_probe(w);                                          /* $81:85BD */
    for (i = 0; i < 14; i++) {
        Enemy *e = w->enemies[i];
        w->tick_b = (uint8_t)i;
        if (!(e->flags & 0x80)) continue;
        if (e->f0a && (w->tick_a & 1)) e->f0a--;
        enemy_update(e, w);
    }
    w->tick_b = 14;
    if (shake) stage_shake(w);                                    /* (not in the end's loop, $80:B743) */
    for (i = 0; i < world_players(w); i++)
        if (w->players[i]->flags & 0x80) fields(&w->players[i]->an, &w->players[i]->box, &w->players[i]->attack, &w->players[i]->f5b, w->players[i]->f2d);
    for (i = 0; i < 14; i++)
        if (w->enemies[i]->flags & 0x80) fields(&w->enemies[i]->an, &w->enemies[i]->box, &w->enemies[i]->f54, &w->enemies[i]->f5b, w->enemies[i]->f2d);
#ifndef BOXED_ALL
    eng_boxed = 0x3FFF;                                           /* (these frame fields keep no mask) */
#endif
    for (i = 0; i < 14; i++) {                                    /* $80:F309 */
        Enemy *e = w->enemies[i];
        if (!(e->flags & 0x40)) continue;
        obj_remove(e, w);
        e->flags = 0;
    }
    return (uint8_t)w->lv.d60e != 0;
}

/* $80:F280: the objects cleared for a sequence: spawns free, no boss, the
 * players' surround positions free ($81:859E), every enemy-area slot off */
static void objects_cleared(World *w)
{
    int i, k;
    w->lv.spawn_hold = 0;
    w->no_getup = 0;
    w->boss = 0;
    for (i = 0; i < 2; i++) for (k = 0; k < 8; k++) w->player[i].occ[k] = 0xFF;
    if (w->player_count == 3) for (k = 0; k < 8; k++) w->player3.occ[k] = 0xFF;
    for (i = 0; i < 14; i++) w->enemies[i]->flags = 0;
    w->spawn_next = 0x1170;
    w->enemies_active = 0;
    w->enemies_b = 0;
}

/* $80:C26F up to its loop: the screen off, the ending's graphics and
 * palette set up (SNES), the objects cleared, the director (type $39) at
 * ($80, $80) */
int ending_wants_button(World *w)
{
    int i;
    for (i = 0; i < 14; i++) {
        const Enemy *e = w->enemies[i];
        if ((e->flags & 0x80) && e->desc == DIRECTOR_DESC && ((e->state == 0x10 && e->sub == 0x1C) || (e->state == 0x0A && e->sub == 0x0E))) return 1;
    }
    return 0;
}

int ending_last_screen(const World *w)
{
    int i;
    for (i = 0; i < 14; i++) {
        const Enemy *e = w->enemies[i];
        if ((e->flags & 0x80) && e->desc == DIRECTOR_DESC &&
            ((e->state == 0x10 && e->sub >= 0x12) || (e->state == 0x0A && e->sub >= 0x0A))) return 1;
    }
    return 0;
}

void ending_start(World *w)
{
    screen_off(w);
    hook_ending(0x808D85);
    hook_ending(0x80A674);
    hook_ending(0x80A6BC);
    { int i; for (i = 0; i < 16; i++) ff2_pal[0x10 + i] = data16(0x82E4EAu + (uint16_t)(i * 2)); }   /* $80:AA99: 16 colours $82:E4EA (MVN) */
    objects_cleared(w);
    hook_ending(0x82E0E0);
    w->scratch_201f = 0x80; w->scratch_2020 = 0;
    if (w->phys) w->phys->push_x = 0x80;
    w->scratch_2023 = 0;
    w->scratch_2027 = 0x39;
    obj_spawn(w, 0x39, 0, 0, 0x80, 0x80, 0);
    w->lv.d60e &= 0xFF00;
}

/* ---- the scene between stages ($80:D160, after areas 2 and $10) ----
 * area_next ($80:D7C1) runs it when the stage's area list ends in area 2 or $10, before
 * $ADC6 goes on: the screen off, BG3's characters from base 2 ($210C), the SNES set-ups
 * ($80:8D85 the screen cleared, $80:A674), a frame, the text palette ($80:AA99), the
 * objects cleared ($80:F280), $82:E0E0, the story text (type $3A, scenery.c) at
 * ($80, $80); then a loop a frame until a Start on pad 1 or 2 ($2440 | $2446 bit $1000)
 * or $D60E set (the text's end), and the objects' removal ($80:F32F), the screen off,
 * BG3's characters from base 4. */
void scene_start(World *w)
{
    screen_off(w);
    hook_a(0x80210C, 2);
    hook_ending(0x808D85);
    hook_ending(0x80A674);
    { int i; for (i = 0; i < 16; i++) ff2_pal[0x10 + i] = data16(0x82E4EAu + (uint16_t)(i * 2)); }   /* $80:AA99 */
    area_objects_init(w);                                         /* $80:F280 */
    hook_ending(0x82E0E0);
    w->scratch_201f = 0x80; w->scratch_2020 = 0;
    if (w->phys) w->phys->push_x = 0x80;                          /* $2021 */
    w->scratch_2023 = 0;
    w->scratch_2027 = 0x3A;
    obj_spawn(w, 0x3A, 0, 0, 0x80, 0x80, 0);
    w->lv.d60e &= 0xFF00;                                         /* 8-bit STZ */
}

int scene_frame(World *w, int start)                              /* $80:D1A3 */
{
    if (start) return 1;
    return ending_frame(w, 1);
}

void scene_finish(World *w)                                       /* $80:D1D3 */
{
    int i;
    for (i = 0; i < 14; i++) if (w->enemies[i]->flags & 0x80) obj_remove(w->enemies[i], w);   /* $80:F32F */
    screen_off(w);
    hook_a(0x80210C, 4);
}

int scene_text_done(const World *w)
{
    int i;
    for (i = 0; i < 14; i++) {
        const Enemy *e = w->enemies[i];
        if ((e->flags & 0x80) && e->desc == TEXT_DESC && e->sub >= 6) return 1;
    }
    return 0;
}

/* after the loop: every object's removal ($80:F32F), the screen off, and
 * each player in the game ($AB = 5) offered to the score table ($82:C2AD) */
void ending_finish(World *w)
{
    int i;
    for (i = 0; i < 14; i++) if (w->enemies[i]->flags & 0x80) obj_remove(w->enemies[i], w);
    screen_off(w);
    for (i = 0; i < world_players(w); i++) if (w->players[i]->fab == 5) hook_ending(0x82C2AD);
}
