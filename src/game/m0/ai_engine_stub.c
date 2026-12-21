/*
 * Stub engine for measuring the thug AI's cost on the 68000 (milestone 1
 * planning). Data reads come from bank $83 only; other banks read as $80. The real
 * animation, physics and reaction code runs, with no stage collision maps and
 * no solid objects.
 */
#include "../ai/engine.h"
#include "../engine/physics.h"
#include "../engine/react.h"

extern const unsigned char bank83[32768];

uint8_t data8(uint32_t addr)
{
    if ((addr >> 16) == 0x83 && (addr & 0xFFFF) >= 0x8000) return bank83[(addr & 0xFFFF) - 0x8000];
    return 0x80;
}

uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }

/* no stage collision, no solid objects */
static uint8_t no_block(uint16_t i) { (void)i; return 0; }
static uint16_t no_cell(uint16_t o) { (void)o; return 0; }
PhysWorld m0_phys = { .block = no_block, .cell = no_cell };

uint8_t eng_object_flags(uint16_t base) { (void)base; return 0; }
uint8_t eng_object_type(uint16_t base) { (void)base; return 0; }
void eng_hit_check(Enemy *e) { (void)e; }
uint16_t eng_object_x(uint16_t base) { (void)base; return 0; }
uint16_t eng_object_y(uint16_t base) { (void)base; return 0; }
void eng_hit_area(uint8_t f, uint16_t x, uint16_t w) { (void)f; (void)x; (void)w; }
void eng_object_event(uint16_t base, uint16_t self) { (void)base; (void)self; }
void eng_sound(uint8_t id) { (void)id; }
void eng_award(uint16_t attacker, uint8_t index) { (void)attacker; (void)index; }
void phys_offscreen_block(uint16_t other) { (void)other; }
void eng_hit_spark(uint16_t x, uint16_t y, uint16_t depth) { (void)x; (void)y; (void)depth; }
