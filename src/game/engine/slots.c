/* See slots.h. */
#include "slots.h"

#define FE(n, o, s) { #n, o, s, offsetof(Enemy, n), (int)sizeof(((Enemy *)0)->n) }
const SlotField enemy_fields[] = {
    FE(flags, 0x00, 1), FE(desc, 0x01, 2), FE(type, 0x03, 1), FE(f04, 0x04, 1), FE(state, 0x05, 1),
    FE(sub, 0x06, 1), FE(step, 0x07, 1), FE(f08, 0x08, 1), FE(hitstop, 0x09, 1), FE(f0a, 0x0A, 1), FE(facing, 0x0E, 1),
    FE(xfrac, 0x0F, 2), FE(x, 0x11, 2), FE(yfrac, 0x13, 2), FE(y, 0x15, 2), FE(hfrac, 0x17, 2),
    FE(height, 0x19, 2), FE(vxfrac, 0x1B, 2), FE(vx, 0x1D, 2), FE(vyfrac, 0x1F, 2), FE(vy, 0x21, 2),
    FE(vzfrac, 0x23, 2), FE(vz, 0x25, 2), FE(draw, 0x29, 2), FE(f2b, 0x2B, 1), FE(f2c, 0x2C, 1), FE(f2d, 0x2D, 1),
    FE(an.ptr, 0x2E, 2), FE(an.bank, 0x30, 1), FE(an.timer, 0x31, 1), FE(an.flags, 0x32, 1),
    FE(an.flags33, 0x33, 1), FE(f34, 0x34, 1), FE(an.prio, 0x35, 1), FE(an.frame, 0x36, 2),
    FE(an.frame_bank, 0x38, 1), FE(ov_pal, 0x39, 1), FE(ov_prio, 0x3A, 1), FE(ov_frame, 0x3B, 1),
    FE(ov_table, 0x3C, 2), FE(ov_bank, 0x3E, 1), FE(ov_entry, 0x3F, 2), FE(ov_entry_bank, 0x41, 1),
    FE(ox, 0x44, 2), FE(oy, 0x48, 2), FE(oz, 0x4C, 2), FE(f4e, 0x4E, 1), FE(box, 0x53, 1),
    FE(f54, 0x54, 1), FE(kind, 0x64, 1), FE(mode, 0x65, 1), FE(box_table, 0x66, 2), FE(attack_table, 0x68, 2),
    FE(half_depth, 0x6A, 1), FE(health_max, 0x6B, 2), FE(health, 0x6D, 2), FE(prev_health, 0x6F, 2), FE(hit_by, 0x71, 2),
    FE(held_by, 0x73, 2), FE(reactions, 0x75, 3), FE(dmg_table, 0x78, 3), FE(f7b, 0x7B, 1), FE(f7c, 0x7C, 1),
    FE(aggression, 0x7D, 1), FE(timer, 0x7E, 1), FE(delay, 0x7F, 1), FE(f80, 0x80, 1), FE(f81, 0x81, 1),
    FE(an.serial, 0x86, 2), FE(hit_serial[0], 0x88, 2), FE(hit_serial[1], 0x8A, 2), FE(an.f8c, 0x8C, 1), FE(variant, 0x8D, 1), FE(f8e, 0x8E, 1), FE(f91, 0x91, 1),
    FE(target, 0x8F, 2), FE(pos, 0x92, 1), FE(px, 0x93, 2), FE(py, 0x95, 2), FE(script, 0x97, 2),
    FE(script_bank, 0x99, 1), FE(f9a, 0x9A, 1), FE(f9b, 0x9B, 1), FE(fa0, 0xA0, 1),
    FE(oxfrac, 0x42, 2), FE(oyfrac, 0x46, 2), FE(ozfrac, 0x4A, 2),
    FE(f5b, 0x5B, 1), FE(f82, 0x82, 1), FE(f83, 0x83, 1), FE(f9c, 0x9C, 1),
    FE(heading, 0x0B, 1), FE(speed, 0x0C, 2), FE(f9d, 0x9D, 1), FE(f9e, 0x9E, 1), FE(f9f, 0x9F, 1),
    FE(fa1, 0xA1, 1), FE(fa2, 0xA2, 1), FE(f84, 0x84, 1), FE(f85, 0x85, 1), FE(fa3, 0xA3, 2), FE(fa5, 0xA5, 1), FE(fa6, 0xA6, 2),
    FE(fa8, 0xA8, 1),
};

#define FP(n, o, s) { #n, o, s, offsetof(PlayerObj, n), (int)sizeof(((PlayerObj *)0)->n) }
const SlotField player_fields[] = {
    FP(flags, 0x00, 1), FP(desc, 0x01, 2), FP(chr, 0x03, 1), FP(index, 0x04, 1), FP(state, 0x05, 1),
    FP(sub, 0x06, 1), FP(step, 0x07, 1), FP(f08, 0x08, 1), FP(hitstop, 0x09, 1), FP(invuln, 0x0A, 1),
    FP(dir, 0x0B, 1), FP(speed, 0x0C, 2), FP(facing, 0x0E, 1),
    FP(xfrac, 0x0F, 2), FP(x, 0x11, 2), FP(yfrac, 0x13, 2), FP(y, 0x15, 2), FP(hfrac, 0x17, 2),
    FP(height, 0x19, 2), FP(vxfrac, 0x1B, 2), FP(vx, 0x1D, 2), FP(vyfrac, 0x1F, 2), FP(vy, 0x21, 2),
    FP(vzfrac, 0x23, 2), FP(vz, 0x25, 2), FP(draw, 0x29, 2), FP(f2b, 0x2B, 1), FP(f2c, 0x2C, 1), FP(f2d, 0x2D, 1), FP(f5b, 0x5B, 1),
    FP(an.ptr, 0x2E, 2), FP(an.bank, 0x30, 1), FP(an.timer, 0x31, 1), FP(an.flags, 0x32, 1),
    FP(an.flags33, 0x33, 1), FP(f34, 0x34, 1), FP(an.prio, 0x35, 1), FP(an.frame, 0x36, 2),
    FP(an.frame_bank, 0x38, 1), FP(ov_pal, 0x39, 1), FP(ov_prio, 0x3A, 1), FP(ov_frame, 0x3B, 1),
    FP(ov_table, 0x3C, 2), FP(ov_bank, 0x3E, 1), FP(ov_entry, 0x3F, 2), FP(ov_entry_bank, 0x41, 1),
    FP(tx, 0x42, 2), FP(ox, 0x44, 2), FP(ty, 0x46, 2), FP(oy, 0x48, 2), FP(oz, 0x4C, 2), FP(f4e, 0x4E, 1), FP(box, 0x53, 1), FP(attack, 0x54, 1),
    FP(kind, 0x64, 1), FP(mode, 0x65, 1), FP(box_table, 0x66, 2), FP(attack_table, 0x68, 2), FP(half_depth, 0x6A, 1),
    FP(health_max, 0x6B, 2), FP(health, 0x6D, 2), FP(prev_health, 0x6F, 2), FP(hit_by, 0x71, 2),
    FP(holding, 0x73, 2), FP(dmg_table, 0x78, 3), FP(level, 0x7B, 1), FP(defence, 0x7C, 1),
    FP(timer, 0x7E, 1), FP(f7f, 0x7F, 1), FP(knees, 0x82, 1), FP(an.serial, 0x86, 2),
    FP(hit_serial[0], 0x88, 2), FP(hit_serial[1], 0x8A, 2), FP(an.f8c, 0x8C, 1),
    FP(pad_addr, 0x8D, 2), FP(walk_clock, 0x8F, 2), FP(combo_window, 0x91, 1),
    FP(combo_landed, 0x92, 1), FP(combo, 0x93, 1), FP(air_kick, 0x94, 1), FP(air_attack, 0x95, 1),
    FP(wall, 0x96, 1), FP(special, 0x97, 1), FP(special_wait, 0x98, 1), FP(hold_time, 0x99, 1),
    FP(lives, 0xA2, 1), FP(fa3, 0xA3, 1), FP(score_lo, 0xA4, 2), FP(score, 0xA6, 2),
    FP(extend_at, 0xA8, 2), FP(faa, 0xAA, 1), FP(fab, 0xAB, 1), FP(on_object, 0xAC, 1),
    FP(fad, 0xAD, 2), FP(weapon, 0xB1, 1),
    FP(btn_attack, 0xB2, 2), FP(btn_jump, 0xB4, 2), FP(btn_third, 0xB6, 2),
};

const int n_enemy_fields = (int)(sizeof enemy_fields / sizeof enemy_fields[0]);
const int n_player_fields = (int)(sizeof player_fields / sizeof player_fields[0]);


unsigned slot_read(const uint8_t *m, int o, int s)
{
    return s == 1 ? m[o] : s == 2 ? (unsigned)(m[o] | (m[o + 1] << 8))
                                  : (unsigned)(m[o] | (m[o + 1] << 8) | ((unsigned long)m[o + 2] << 16));
}

unsigned slot_get(const void *obj, const SlotField *f)
{
    const char *p = (const char *)obj + f->field;
    switch (f->fsize) {
    case 1: return *(const uint8_t *)p;
    case 2: return *(const uint16_t *)p;
    default: return (unsigned)*(const uint32_t *)p;
    }
}

static void slot_set(void *obj, const SlotField *f, unsigned v)
{
    char *p = (char *)obj + f->field;
    switch (f->fsize) {
    case 1: *(uint8_t *)p = (uint8_t)v; break;
    case 2: *(uint16_t *)p = (uint16_t)v; break;
    default: *(uint32_t *)p = v; break;
    }
}

void slot_load(void *obj, const SlotField *t, int n, const uint8_t *m)
{
    int i;
    for (i = 0; i < n; i++) slot_set(obj, &t[i], slot_read(m, t[i].offset, t[i].size));
}

/* level flow state (Level): offset = the RAM address */
#define FL(n, a, s) { #n, a, s, offsetof(Level, n), (int)sizeof(((Level *)0)->n) }
const SlotField level_fields[] = {
    FL(scenery, 0xD61A, 2), FL(enemies, 0xD61C, 2), FL(wave, 0xD61E, 2), FL(delay, 0xD620, 2),
    FL(end_count, 0xD622, 1), FL(op, 0xD624, 2), FL(progress_frac, 0xD616, 2), FL(progress, 0xD618, 2),
    FL(spawn_hold, 0xD73C, 1), FL(d612_lo, 0xD612, 1), FL(d612_hi, 0xD613, 1), FL(cam_xfrac, 0xAB3B, 2), FL(cam_yfrac, 0xAB3F, 2),
    FL(cam2_xfrac, 0xAB43, 2), FL(cam2_x, 0xAB45, 2), FL(cam2_yfrac, 0xAB47, 2), FL(cam2_y, 0xAB49, 2),
    FL(ab4b, 0xAB4B, 2), FL(ab4d, 0xAB4D, 2), FL(speed_frac, 0xAB50, 2), FL(speed, 0xAB52, 2),
    FL(section_end, 0xAB54, 2), FL(ab56, 0xAB56, 2), FL(ab58, 0xAB58, 2),
    FL(arena_l, 0xAB5A, 2), FL(arena_r, 0xAB5C, 2), FL(stream[0], 0xAB5F, 2), FL(stream[1], 0xAB61, 2),
    FL(stream[2], 0xAB63, 2), FL(stream[3], 0xAB65, 2), FL(parallax, 0xAB5E, 1), FL(cam_mode, 0xADDB, 1), FL(addc, 0xADDC, 1),
    FL(addd, 0xADDD, 1), FL(area_end, 0xADCA, 1), FL(cam_copy[0], 0x2032, 2), FL(cam_copy[1], 0x2034, 2),
    FL(cam_copy[2], 0x2036, 2), FL(cam_copy[3], 0x2038, 2), FL(d623, 0xD623, 1), FL(d626, 0xD626, 2),
    FL(go_timer, 0xD628, 1), FL(go_count, 0xD629, 2), FL(go_pos, 0xD62B, 2),
    FL(time_frames, 0xD862, 2), FL(time, 0xD864, 1), FL(time_reload, 0xADD9, 2),
    FL(ramp_count, 0xADD6, 2), FL(ramp_period, 0xADD4, 2), FL(level_max, 0xADD3, 1),
    FL(shake, 0xAD67, 1), FL(shake_y, 0xAD68, 2), FL(d60e, 0xD60E, 2), FL(d610, 0xD610, 1), FL(wobble_y, 0xDC6F, 2),
    FL(bonus_tally[0], 0xD8CF, 1), FL(bonus_tally[1], 0xD8D0, 1), FL(bonus_tally[2], 0xD8D1, 1),
    FL(bonus_tally[3], 0xD8D2, 1), FL(bonus_tally[4], 0xD8D3, 1), FL(bonus_tally[5], 0xD8D4, 1),
    FL(bonus_tally[6], 0xD8D5, 1), FL(bonus_tally[7], 0xD8D6, 1), FL(bonus_tally[8], 0xD8D7, 1),
    FL(bonus_tally[9], 0xD8D8, 1), FL(bonus_flags, 0xD8D9, 1), FL(bonus_part[0], 0xD8DA, 1),
    FL(bonus_part[1], 0xD8DB, 1), FL(bonus_part[2], 0xD8DC, 1), FL(bonus_car, 0xD8DD, 2),
    FL(bonus_shake[0], 0xD8DF, 1), FL(bonus_shake[1], 0xD8E0, 1), FL(bonus_shake[2], 0xD8E1, 1),
    FL(bonus_shake[3], 0xD8E2, 1), FL(bonus_shake[4], 0xD8E3, 1), FL(bonus_shake[5], 0xD8E4, 1),
    FL(bonus_shake[6], 0xD8E5, 1), FL(bonus_shake[7], 0xD8E6, 1), FL(bonus_shake[8], 0xD8E7, 1),
    FL(bonus_shake[9], 0xD8E8, 1), FL(bonus_shake[10], 0xD8E9, 1), FL(bonus_shake[11], 0xD8EA, 1),
    FL(bonus_shake[12], 0xD8EB, 1), FL(bonus_shake[13], 0xD8EC, 1), FL(bonus_shake[14], 0xD8ED, 1),
    FL(bonus_shake[15], 0xD8EE, 1),
    FL(adc7, 0xADC7, 1), FL(area_kind, 0xADCC, 1), FL(demo, 0xADCE, 1), FL(add1, 0xADD1, 1), FL(add2, 0xADD2, 1),
    FL(chr_count[0], 0xADC3, 1), FL(chr_count[1], 0xADC4, 1), FL(chr_count[2], 0xADC5, 1),
    FL(area_list, 0x0108, 2), FL(fx_step, 0xD744, 1), FL(fx_count, 0xD745, 1), FL(fx_round, 0xD746, 1),
    FL(text_timer, 0x010B, 1), FL(text_pos, 0x010C, 1), FL(text_ptr, 0x010D, 2), FL(text_vram, 0x0110, 2),
};
const int n_level_fields = (int)(sizeof level_fields / sizeof level_fields[0]);
