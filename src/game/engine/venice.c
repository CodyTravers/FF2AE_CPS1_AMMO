/*
 * Stage 5's area objects (venice.h). The water (type $22) and the bob (type
 * $23) feed the SNES's HDMA: the water's line table scrolls each line below
 * its y by one of eight offsets ($DC6F-$DC7D) that sway with the frame clock;
 * the bob moves both layers up and down ($AB4B, $AB4D). The gate (type $2E)
 * lifts the second layer a quarter pixel a frame, redrawing each new row, and
 * type $2F switches a 2x3-tile block between two sources every 16 frames.
 */
#include "venice.h"
#include "glue.h"
#include "scenery.h"
#include "../ai/engine.h"

WaterLines water_lines;
uint16_t (*eng_hdma_alloc)(uint16_t who);

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

/* $80:8026: a free HDMA channel ($244B): A its bit ($10-$80, 0 when none is
 * free), X its register offset (0, 8, ...); the caller keeps A at +97 and X at
 * +98 / +99. The channel is the SNES's: a host without one (eng_hdma_alloc
 * null) answers channel 4 */
static uint8_t hdma_alloc(Enemy *e)
{
    uint16_t r = eng_hdma_alloc ? eng_hdma_alloc(e->base) : 0x0010;
    uint8_t bit = (uint8_t)r;
    uint16_t off = (uint16_t)(r >> 8);
    hook(0x808026, 0);
    e->script = (uint16_t)(bit | (off << 8));                     /* +97, +98 */
    e->script_bank = (uint8_t)(off >> 8);                          /* +99 */
    if (!bit) e->flags = 0;                                        /* none free: the slot is cleared */
    return bit;
}

/* Type $22. Init: a channel, then the line table at $7E:D8EF (SNES): the
 * lines above the object's y at the second layer's x copy ($2036; two
 * entries when y is $80 or more), then one line each from y to $D8, each at
 * the next of the eight offsets $DC6F-$DC7D in turn; channel mode $42, B-bus
 * $0F (BG2's x scroll) */
void water_init(Enemy *e, World *w)
{
    (void)w;
    hdma_alloc(e);
}

/* +02: the offsets, each $2036 plus a sway from $84:F265 (32 words), eight
 * apart in the table, the first picked by the frame clock */
void water_update(Enemy *e, World *w)
{
    uint16_t x = (uint16_t)(w->tick_a & 0x3E);
    int k;
    (void)e;
    water_lines.phase = (uint8_t)(x >> 1);
    for (k = 0; k < 8; k++) {
        uint16_t v = (uint16_t)(w->lv.cam_copy[2] + data16(0x84F265u + x));
        if (k == 0) w->lv.wobble_y = v;
        water_lines.line[k] = v;
        x = (uint16_t)((x + 8) & 0x3E);
    }
}

void water_remove(Enemy *e)                                       /* the channel back */
{
    hook(0x80804D, (uint8_t)e->script);
}

/* Type $23. Sub-type 0 also takes a channel (table $84:F2A5, mode $42, B-bus
 * $0E: BG1's y scroll) from $DC7F = $2034; the scripts spawn sub-type 1 only */
void bob_init(Enemy *e, World *w)
{
    if (e->f04) return;
    water_lines.dc7f = w->lv.cam_copy[1];
    hdma_alloc(e);
}

/* +02: an offset of -7..0 / 1..8 from the frame clock's bits 4-6 into $AB4B,
 * and into $AB4D for sub-type 1, or sub-type 0 while $D612 is 0 */
void bob_update(Enemy *e, World *w)
{
    uint16_t v = (uint16_t)(0xFFF8 | ((w->tick_a >> 4) & 7));
    if (!(v & 4)) v ^= 7;
    v++;
    w->lv.ab4b = v;
    if (e->f04 || !w->lv.d612_lo) w->lv.ab4d = v;
}

void bob_remove(Enemy *e)
{
    if (!e->f04) hook(0x80804D, (uint8_t)e->script);
}

/* Type $2E */
void gate_init(Enemy *e)
{
    e->state = 0;
}

static void next_state(Enemy *e)                                  /* $81:F01C */
{
    e->state += 2;
    e->sub = 0;
    e->step = 0;
}

/* +02: 60 frames, then the second layer rises $4000 / 65536 px a frame; each
 * time its y reaches a multiple of 8 the 32x1-tile row at ($300, y) is drawn
 * from itself; gone at y 0, or when the camera program's bit 5 is set */
void gate_update(Enemy *e, World *w)
{
    Level *l = &w->lv;
    BgCopy c;
    switch (e->state) {
    case 0:
        e->timer = 0x3C;
        next_state(e);
        return;
    case 2:
        if (--e->timer == 0) next_state(e);
        return;
    default:
        break;
    }
    if (w->cutscene & 0x20) { e->flags |= 0x40; return; }
    if (l->cam2_yfrac >= 0x4000) { l->cam2_yfrac = (uint16_t)(l->cam2_yfrac - 0x4000); return; }
    l->cam2_yfrac = (uint16_t)(l->cam2_yfrac - 0x4000);
    l->cam2_y--;
    if (l->cam2_y & 7) return;
    c.src_x = c.dst_x = 0x300;
    c.src_y = c.dst_y = l->cam2_y;
    c.width = 0x20; c.rows = 0x01;
    c.keep = 0; c.layer = 1;
    hook(0x80A340, 1);
    eng_bg_copy(&c);
    if (!l->cam2_y) e->flags |= 0x40;
}

/* Type $2F */
void blink2f_init(Enemy *e)
{
    e->timer = 0;
}

/* +02: removed once 32 px left of the camera ($81:EAE4); every 16 frames the
 * block at its position is copied from one of the two sources at $84:F388 */
void blink2f_update(Enemy *e, World *w)
{
    BgCopy c;
    uint8_t k;
    if ((uint16_t)(e->x + 0x20) < w->cam_x) e->flags |= 0x40;
    e->timer++;
    if (e->timer & 0x0F) return;
    k = (uint8_t)((e->timer & 0x10) >> 2);
    c.src_x = data16(0x84F388u + k);
    c.src_y = data16(0x84F38Au + k);
    c.dst_x = e->x; c.dst_y = e->y;
    c.width = 2; c.rows = 3;
    c.keep = 0; c.layer = 0;
    hook(0x80A340, 0);
    eng_bg_copy(&c);
}
