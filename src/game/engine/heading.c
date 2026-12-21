/* See heading.h. */
#include "heading.h"
#include "../ai/engine.h"

/* $80:8D32: 8 steps of restoring division of a by d, quotient bits rotated
 * into q (FF2's $2023) */
static uint8_t div8(uint16_t a, uint16_t d, uint16_t q)
{
    int i;
    for (i = 0; i < 8; i++) {
        int carry = (a & 0x8000) != 0, bit = 0;
        a = (uint16_t)(a << 1);
        if (carry || a >= d) { bit = a >= d; a = (uint16_t)(a - d); }
        q = (uint16_t)((q << 1) | bit);
    }
    return (uint8_t)q;
}

uint8_t heading_between(uint16_t x, uint16_t y, uint16_t px, uint16_t py)
{
    uint8_t bits, q, idx, base, off;
    uint16_t dy = (uint16_t)(py - y), dx = (uint16_t)(px - x), a;
    int c;
    c = !(dy & 0x8000); if (!c) dy = (uint16_t)-dy;
    bits = (uint8_t)c;
    dy = (uint16_t)(dy << 1);
    c = !(dx & 0x8000); if (!c) dx = (uint16_t)-dx;
    bits = (uint8_t)((bits << 1) | c);
    if (dx < dy) { a = dx; c = 0; } else { a = dy; c = 1; }
    bits = (uint8_t)((bits << 1) | c);
    q = div8(a, px, py);
    idx = (uint8_t)(((q >> 1) + 1) >> 1);
    base = data8(0x83DBE7u + bits);
    off = data8(0x83DBEFu + idx);
    return (base & 0x80) ? (uint8_t)((uint8_t)(base << 1) - off) : (uint8_t)((uint8_t)(base << 1) + off);
}

uint8_t heading_turn(uint8_t heading, uint8_t target, uint8_t max)
{
    uint8_t d = (uint8_t)(target - heading);
    if (d & 0x80) {
        uint8_t m = (uint8_t)-d;
        if (m >= max) m = max;
        d = (uint8_t)-m;
    } else if (d >= max) {
        d = max;
    }
    return (uint8_t)(heading + d);
}

void heading_speeds(uint8_t heading, uint16_t speed, uint16_t *vxfrac, uint16_t *vx,
                    uint16_t *vyfrac, uint16_t *vy)
{
    uint8_t i = (uint8_t)(((uint8_t)(heading + 4) & 0xF8) >> 2);
    int32_t s = (int16_t)(uint16_t)(speed << 1), r;
    r = s * (int8_t)data8(0x83DC30u + i);
    *vxfrac = (uint16_t)r; *vx = (uint16_t)(int16_t)(int8_t)(uint8_t)(r >> 16);
    r = s * (int8_t)data8(0x83DC31u + i);
    *vyfrac = (uint16_t)r; *vy = (uint16_t)(int16_t)(int8_t)(uint8_t)(r >> 16);
}
