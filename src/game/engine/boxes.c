/* See boxes.h. */
#include "boxes.h"
#include "../ai/engine.h"

static uint8_t t83(uint16_t t, int i) { return data8(0x830000u + (uint16_t)(t + i)); }
static uint16_t sx8(uint8_t v) { return (v & 0x80) ? (uint16_t)(0xFF00 | v) : v; }
static uint16_t abs16(uint16_t v) { return (v & 0x8000) ? (uint16_t)-v : v; }

int box_of(const Body *b, Box *out)
{
    uint16_t t;
    uint8_t m;
    if (!(b->anim_flags & 1) || !b->box) return 0;
    t = (uint16_t)(b->box * 4 + b->box_table);
    m = b->facing ? (uint8_t)(0 - t83(t, 0)) : t83(t, 0);
    out->ax = (uint16_t)(sx8(m) + b->x);
    out->ay = b->y;
    out->az = (uint16_t)(sx8((uint8_t)(0 - t83(t, 1))) + b->height);
    out->aw = t83(t, 2); out->ah = t83(t, 3); out->ahalf = b->half_depth;
    return 1;
}

int box_touch_xz(const Box *a, uint8_t facing, uint16_t x, uint16_t height, uint8_t box, uint16_t box_table,
                 uint16_t *hit_x, uint16_t *hit_z)
{
    uint16_t t = (uint16_t)(box * 4 + box_table), d;
    uint8_t m = facing ? (uint8_t)(0 - t83(t, 0)) : t83(t, 0), v;
    *hit_x = (uint16_t)(sx8(m) + x);
    d = abs16((uint16_t)(*hit_x - a->ax));
    if (d >= 0x80 || !((uint8_t)((uint8_t)d - a->aw - t83(t, 2)) & 0x80)) return 0;
    *hit_z = (uint16_t)(sx8((uint8_t)(0 - t83(t, 1))) + height);
    d = abs16((uint16_t)(*hit_z - a->az));
    if (d >= 0x80) return 0;
    v = (uint8_t)((uint8_t)d - a->ah - t83(t, 3));
    if (v & 0x80) return 1;
    return v == 0 ? 2 : 0;
}

int box_touch(const Box *a, const Body *b, uint8_t min_mode, uint16_t *hit_x, uint16_t *hit_z)
{
    uint16_t t, d;
    uint8_t m, v;
    if ((b->flags & 0xC0) != 0x80 || b->f0a || b->mode < min_mode) return 0;
    if (!(b->anim_flags & 1) || !b->box) return 0;
    t = (uint16_t)(b->box * 4 + b->box_table);
    d = abs16((uint16_t)(b->y - a->ay));                                    /* $82:81E4 */
    if (d >= 0x80 || !((uint8_t)((uint8_t)d - a->ahalf - b->half_depth) & 0x80)) return 0;
    m = b->facing ? (uint8_t)(0 - t83(t, 0)) : t83(t, 0);                    /* $82:8205 */
    *hit_x = (uint16_t)(sx8(m) + b->x);
    d = abs16((uint16_t)(*hit_x - a->ax));
    if (d >= 0x80 || !((uint8_t)((uint8_t)d - a->aw - t83(t, 2)) & 0x80)) return 0;
    *hit_z = (uint16_t)(sx8((uint8_t)(0 - t83(t, 1))) + b->height);         /* $82:824E */
    d = abs16((uint16_t)(*hit_z - a->az));
    if (d >= 0x80) return 0;
    v = (uint8_t)((uint8_t)d - a->ah - t83(t, 3));
    if (v & 0x80) return 1;
    return v == 0 ? 2 : 0;
}
