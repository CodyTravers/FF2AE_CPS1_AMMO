/*
 * Stage 6's area objects (docs/re/stage6.md).
 *
 * Type $32 ($81:F765, area 17): every 4 frames the next of five 32-byte
 * colour sets ($7F:9660 + 32 n) goes into the palette buffer at $7E:211E;
 * each completed round flips +80, whose bit 0 puts the second layer a page
 * ($100) right of the camera.
 *
 * Type $30 ($81:F5D4, area 19, the house): an HDMA channel on the second
 * layer's x ($84:F390 tables by sub-type and frame parity); each frame the
 * second layer's x and a line offset that follows the scroll copy $2036 at
 * half speed go into the table words of this frame's parity ($DC6F / $DC71
 * on even frames, $DC73 / $DC75 on odd). State (from $84:F3C6 by sub-type)
 * 0: offset ($2036 - $300) / 2 + $300 until $2036 reaches $500, then the
 * 32x10-tile BG2 block at ($400, $200) is copied to ($500, $200) and the
 * object goes; 2 and 4: offset $3D0 (or $300) - ($3D0 (or $300) - $2036) / 2
 * until $2036 passes it, then it goes.
 *
 * Type $31 ($81:F6FB, areas 20-21): a palette cycle. When +7E runs out, the
 * next pair of $84:F3C9 (an offset, a frame count; 10 pairs) picks 64 bytes
 * at $7F:9980 (sub-type 0) or $7F:9C80 (else) + offset for the palette
 * buffer's $7E:20BE and $7E:211E; +7E counts the frames down.
 *
 * Type $33 ($81:F7CB, areas 21-22): +7E starts at its descriptor's low byte
 * and counts frames; every 8th frame ($18 and over: back to 0) a block from
 * the map's top rows, x = (+7E & $78) x 4, is copied over itself: 3x2 tiles
 * of BG1 (sub-type 0) or 4x4 tiles of BG2 from row $20 (else).
 */
#include "scenery6.h"
#include "scenery.h"
#include "venice.h"
#include "glue.h"
#include "../ai/engine.h"

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }

/* $80:8026 (venice.h's eng_hdma_alloc: FF2's answer where a host compares with
 * it, else channel 4): the bit in +97, the register offset in +98 / +99 */
static uint8_t hdma_take(Enemy *e)
{
    uint16_t r = eng_hdma_alloc ? eng_hdma_alloc(e->base) : 0x0010;
    uint16_t off = (uint16_t)(r >> 8);
    hook(0x808026, 0);
    e->script = (uint16_t)((uint8_t)r | (off << 8));             /* +97 the bit, +98 / +99 the offset */
    e->script_bank = (uint8_t)(off >> 8);
    return (uint8_t)r;
}

/* $80:804D: the channel bit in +97 back */
static void hdma_give(Enemy *e) { hook(0x80804D, (uint8_t)e->script); }

void torch_init(Enemy *e)                                         /* $81:F781 */
{
    e->timer = 0;
    e->delay = 0;
    e->f80 = 0;
}

void torch_update(Enemy *e, World *w)                             /* $81:F78A */
{
    if (++e->timer >= 4) {
        uint8_t n = (uint8_t)(e->delay + 1);
        e->timer = 0;
        if (n >= 5) { n = 0; e->f80++; }
        e->delay = n;
        eng_palette_copy((uint16_t)(0x9660 + (uint8_t)(n << 5)), 0x211E, 0x20);   /* MVN $7F -> $7E */
    }
    w->lv.cam2_x = (uint16_t)(((e->f80 << 8) & 0x0100) + w->cam_x);   /* $AB45 */
}

/* $DC6F + y (y = 0 or 4): $DC6F is the Level's wobble_y, the rest stage 5's water_lines */
static void line_word(World *w, uint8_t y, uint16_t v)
{
    if (y == 0) w->lv.wobble_y = v;
    else water_lines.line[y / 2] = v;
}

void bands6_update(Enemy *e, World *w)                            /* $81:F639 */
{
    uint8_t y = (uint8_t)((w->tick_a & 1) << 2);
    uint16_t c = w->lv.cam_copy[2], top;                          /* $2036 */
    water_lines.line[1 + y / 2] = w->lv.cam2_x;                   /* $DC71 + y: $AB45 (the table address is the SNES's) */
    switch (e->state) {
    case 0:
        if (c >= 0x500) {
            BgCopy b;
            b.src_x = 0x400; b.src_y = 0x200;
            b.dst_x = 0x500; b.dst_y = 0x200;
            b.width = 0x20; b.rows = 0x0A;
            b.keep = 0; b.layer = 1;
            hook(0x80A340, 1);
            eng_bg_copy(&b);
            e->flags |= 0x40;
            return;
        }
        line_word(w, y, (uint16_t)((uint16_t)((uint16_t)(c - 0x300) >> 1) + 0x300));
        return;
    default:
        top = e->state == 2 ? 0x3D0 : 0x300;
        if (c >= top) { e->flags |= 0x40; return; }
        line_word(w, y, (uint16_t)(top - (uint16_t)((uint16_t)(top - c) >> 1)));
        return;
    }
}

void bands6_init(Enemy *e, World *w)                              /* $81:F5F4 */
{
    if (!hdma_take(e)) { e->flags = 0; return; }
    e->state = data8(0x84F3C6u + e->f04);
    e->sub = 0;
    bands6_update(e, w);
}

void bands6_remove(Enemy *e, World *w) { (void)w; hdma_give(e); }       /* $81:F630 */

void cycle6_init(Enemy *e)                                         /* $81:F717 */
{
    e->timer = 0;
    e->delay = 0;
}

void cycle6_update(Enemy *e)                                      /* $81:F71E */
{
    if (!e->timer) {
        uint8_t x = e->delay;
        uint16_t src;
        if (x >= 0x14) x = 0;
        e->timer = data8(0x84F3CAu + x);
        src = (uint16_t)(data8(0x84F3C9u + x) + (e->f04 ? 0x9C80 : 0x9980));
        e->delay = (uint8_t)(x + 2);
        eng_palette_copy(src, 0x20BE, 0x20);                      /* MVN $7F -> $7E */
        eng_palette_copy((uint16_t)(src + 0x20), 0x211E, 0x20);
    }
    e->timer--;
}

void blocks6_init(Enemy *e)                                       /* $81:F7E7: +7E = A, the descriptor */
{
    e->timer = (uint8_t)e->desc;
}

void blocks6_update(Enemy *e)                                     /* $81:F7EC */
{
    uint8_t t = e->timer;
    if (!(t & 7)) {
        BgCopy b;
        if (t >= 0x18) { t = 0; e->timer = 0; }
        b.src_x = (uint16_t)((t & 0x78) << 2);
        b.src_y = e->f04 ? 0x20 : 0;
        b.dst_x = e->x; b.dst_y = e->y;
        b.width = e->f04 ? 4 : 3; b.rows = e->f04 ? 4 : 2;
        b.keep = 0;
        b.layer = e->f04;
        hook(0x80A340, e->f04);
        eng_bg_copy(&b);
    }
    e->timer++;
}

int scenery6_init(Enemy *e, World *w)
{
    if (e->desc == TORCH_DESC) torch_init(e);
    else if (e->desc == BANDS6_DESC) bands6_init(e, w);
    else if (e->desc == CYCLE6_DESC) cycle6_init(e);
    else if (e->desc == BLOCKS6_DESC) blocks6_init(e);
    else return 0;
    return 1;
}

int scenery6_update(Enemy *e, World *w)
{
    if (e->desc == TORCH_DESC) torch_update(e, w);
    else if (e->desc == BANDS6_DESC) bands6_update(e, w);
    else if (e->desc == CYCLE6_DESC) cycle6_update(e);
    else if (e->desc == BLOCKS6_DESC) blocks6_update(e);
    else return 0;
    return 1;
}

int scenery6_level(uint16_t desc)
{
    return desc == TORCH_DESC;
}

int scenery6_remove(Enemy *e, World *w)
{
    if (e->desc == BANDS6_DESC) bands6_remove(e, w);
    else return 0;
    return 1;
}
