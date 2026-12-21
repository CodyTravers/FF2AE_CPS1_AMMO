/*
 * FF2's palette loads and fades (fade.h). Each colour channel of a stored
 * set is darkened by a level (0-31: the channel minus it, 0 below) or two
 * sets are mixed by a level of 256: each channel (a x L + b x (256 - L)) /
 * 256, the products as the SNES multiplier gives them ($80:8D07).
 */
#include "fade.h"
#include "glue.h"
#include "../ai/engine.h"
#include "physics.h"

uint16_t ff2_pal[256];
uint16_t ff2_spr_pal[16];
uint16_t (*eng_pal_store)(uint16_t offset);

static inline __attribute__((always_inline)) void hook(uint32_t pc, uint8_t a) { ENG_TRACE(pc, a); }
static uint16_t store(uint16_t off) { return eng_pal_store ? eng_pal_store(off) : 0; }

/* the scratch the darkening leaves: $201F the level, $2023 / $2027 it shifted to green and blue */
static uint8_t dim_level(World *w)
{
    uint8_t l = (uint8_t)(w->scratch_201f & 0x1F);
    w->scratch_201f = l; w->scratch_2020 = 0;
    w->scratch_2023 = (uint16_t)(l << 5);
    w->scratch_2027 = (uint16_t)(l << 10);
    return l;
}

static uint16_t dim(uint16_t c, uint8_t l)
{
    uint16_t r = (uint16_t)(c & 0x001F), g = (uint16_t)(c & 0x03E0), b = (uint16_t)(c & 0x7C00);
    r = r >= l ? (uint16_t)(r - l) : 0;
    g = g >= (uint16_t)(l << 5) ? (uint16_t)(g - (l << 5)) : 0;
    b = b >= (uint16_t)(l << 10) ? (uint16_t)(b - (l << 10)) : 0;
    return (uint16_t)(r | g | b);
}

void pal_set_load(World *w, uint8_t n)                            /* $80:8E32 */
{
    int i;
    hook(0x808E32, n);
    w->scratch_201f = n;
    for (i = 0; i < 96; i++) ff2_pal[0x20 + i] = store((uint16_t)(n * 192 + i * 2));   /* MVN $7F -> $7E:207E */
}

void pal_store_dim(World *w, uint16_t src, uint8_t at, int n)
{
    uint8_t l = dim_level(w);
    int i;
    for (i = 0; i < n; i++) ff2_pal[at + i] = dim(store((uint16_t)(src + i * 2)), l);
}

void pal_store_level(World *w, uint16_t level, uint16_t src, uint8_t at, int n)
{
    uint16_t rg = 0;
    int i;
    w->scratch_201f = (uint8_t)level; w->scratch_2020 = (uint8_t)(level >> 8);
    w->scratch_2023 = (uint16_t)(level << 5);
    w->scratch_2027 = (uint16_t)(level << 10);
    for (i = 0; i < n; i++) {
        uint16_t s = store((uint16_t)(src + i * 2)), r = (uint16_t)(s & 0x001F), g = (uint16_t)(s & 0x03E0), b = (uint16_t)(s & 0x7C00);
        rg = (uint16_t)((r >= level ? r - level : 0) | (g >= w->scratch_2023 ? g - w->scratch_2023 : 0));
        ff2_pal[at + i] = (uint16_t)(rg | (b >= w->scratch_2027 ? b - w->scratch_2027 : 0));
    }
    if (w->phys) w->phys->result = rg;                            /* $202B: the last colour's red and green */
}

void pal_set_dim(World *w, uint8_t n)                             /* $80:8E4F */
{
    uint8_t l;
    int i;
    hook(0x808E4F, n);
    w->scratch_2020 = n;                                          /* $2020 = A (a byte) */
    l = (uint8_t)(w->scratch_201f & 0x1F);
    w->scratch_201f = l;                                          /* the word store leaves $2020 0 */
    w->scratch_2020 = 0;
    w->scratch_2023 = (uint16_t)(l << 5);
    w->scratch_2027 = (uint16_t)(l << 10);
    for (i = 0; i < 96; i++) ff2_pal[0x20 + i] = dim(store((uint16_t)(n * 192 + i * 2)), l);
}

/* $80:8F2B / $80:8F40: one channel of the mix */
static uint16_t mix_part(uint16_t c, uint16_t m, uint8_t f)
{
    return (uint16_t)(((uint32_t)(c & m) * f) >> 8);
}

void pal_set_mix(World *w, uint8_t a, uint8_t b)                  /* $80:8EC3 */
{
    uint8_t l = w->scratch_201f;
    static const uint16_t masks[3] = { 0x001F, 0x03E0, 0x7C00 };
    int i, k;
    hook(0x808EC3, a);
    if (w->scratch_2020) { pal_set_load(w, a); return; }
    if (!l) { pal_set_load(w, b); return; }
    for (i = 0; i < 96; i++) {
        uint16_t ca = store((uint16_t)(a * 192 + i * 2)), cb = store((uint16_t)(b * 192 + i * 2)), v = 0;
        for (k = 0; k < 3; k++)
            v |= (uint16_t)((mix_part(ca, masks[k], l) + mix_part(cb, masks[k], (uint8_t)(0 - l))) & masks[k]);
        ff2_pal[0x20 + i] = v;
    }
}

void pal_rom_dim(World *w, uint8_t id)                            /* $80:8159 */
{
    uint8_t l;
    int i;
    hook(0x808159, id);                                           /* (the platform: the sprite palette's cache entry dropped, $25BB) */
    l = dim_level(w);
    for (i = 0; i < 16; i++) ff2_spr_pal[i] = dim(data16(0x83F560u + (uint16_t)(id * 32 + i * 2)), l);
}
