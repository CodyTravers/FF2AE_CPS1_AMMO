/*
 * Engine services the enemy AI calls. The AI itself is in thug.c; these are
 * engine parts not ported yet and data access. The frame-by-frame check
 * supplies recorded versions; the CPS-1 game supplies its own.
 */
#ifndef ENGINE_H
#define ENGINE_H

#include "ff2_world.h"

/* Game data tables (extracted from the FF2 ROM at build time). */
#ifdef FF2_FLAT_DATA
/* banks $80-$87 in order (bank & 7 picks the 32 KB slot): inline reads, no
 * bank checks (the CPS-1 build). The type descriptors in bank $81 are read
 * too (the knee knock-out's descriptor +0E). */
extern const uint8_t ff2_data[0x40000];
#ifndef DATA_MASKED
/* LoROM offsets are $8000-$FFFF: with bit 15 set, as a signed 16-bit index they are -$8000..-1 from the end of their
 * bank's 32 KB, so a read is the bank's end plus a sign-extended word index ((An,Dn.w)); setting bit 15 maps an offset
 * under $8000 as the masked form does, so both read the same byte for every address. With a constant bank and a
 * 16-bit offset the end is a link-time constant. */
#define FF2_BANK_END(addr) (ff2_data + 0x8000 + (((addr) >> 1) & 0x38000UL))
static inline uint8_t data8(uint32_t addr)
{
    return FF2_BANK_END(addr)[(int16_t)(addr | 0x8000)];
}
/* the byte at addr, for reading it and its neighbours from one address (the byte after $xx:FFFF is the next bank's
 * first, as in the masked form below) */
static inline const uint8_t *data_at(uint32_t addr)
{
    return FF2_BANK_END(addr) + (int16_t)(addr | 0x8000);
}
static inline uint16_t data16(uint32_t addr)
{
    const uint8_t *p = data_at(addr);
    return (uint16_t)(p[0] | (p[1] << 8));
}
#else
/* the masked form (-DDATA_MASKED): the same byte as the form above for every address */
static inline uint8_t data8(uint32_t addr)
{
    return ff2_data[((addr >> 1) & 0x38000UL) | (addr & 0x7FFF)];
}
static inline const uint8_t *data_at(uint32_t addr)
{
    return &ff2_data[((addr >> 1) & 0x38000UL) | (addr & 0x7FFF)];
}
/* both bytes from one index: the image's next byte is data8(addr + 1) for every address in $8000-$FFFF but
 * $87:FFFF, the image's last (data8 maps $xx:FFFF + 1, the next bank's $0000, to the next 32 KB's first byte) */
static inline uint16_t data16(uint32_t addr)
{
    const uint8_t *p = &ff2_data[((addr >> 1) & 0x38000UL) | (addr & 0x7FFF)];
    return (uint16_t)(p[0] | (p[1] << 8));
}
#endif
#else
uint8_t data8(uint32_t addr);
uint16_t data16(uint32_t addr);
#endif

/* Flags (+00) and type (+03) of another object. */
uint8_t eng_object_flags(uint16_t base);
uint8_t eng_object_type(uint16_t base);
/* $80:823F: the graphics set for sprite data at key_hi:key (FF2's $2021:$201F),
 * shared by reference count; the result goes in +2C. `who` is the slot asking
 * (0: $ADDE). The platform keeps its own sets. */
uint8_t eng_gfx_alloc(uint16_t key, uint8_t key_hi, uint16_t who);
/* $80:8281: drop one reference to a set */
void eng_gfx_free(uint8_t set);
/* $82:8006: register the current attack frame with the combat resolver. Inline in the 68000 build (one store behind a
 * call there; game/engine/combat_glue.c keeps the list), a call elsewhere (the hosts' checks log it);
 * -DHIT_CHECK_CALL: the call */
#if defined(__m68k__) && !defined(HIT_CHECK_CALL)
extern uint16_t eng_attackers[32];
extern uint8_t eng_n_attackers;
static inline void eng_hit_check(Enemy *e)
{
    if (eng_n_attackers < 32) eng_attackers[eng_n_attackers++] = e->base;
}
#else
void eng_hit_check(Enemy *e);
#endif
/* State 1 helpers (object interaction, not yet verified). */
uint16_t eng_object_x(uint16_t base);
uint16_t eng_object_y(uint16_t base);
void eng_hit_area(uint8_t facing, uint16_t x, uint16_t width);
void eng_object_event(uint16_t base, uint16_t self);

#endif
