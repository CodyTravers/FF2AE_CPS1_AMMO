/*
 * FF2 shared reactions (state 0): hit recoil, knockdown, getting up, dying,
 * stun. Rewritten from $80:F783-$80:FAE9 and the helpers they call.
 * Sub-states 2, 4, 6, 8 are the held / thrown ones (bank $82).
 */
#include "react.h"
#include "../ai/shrineboss.h"
#include <string.h>
#include "anim.h"
#include "glue.h"
#include "../ai/engine.h"
#include "../ai/thug.h"
#include "../ai/ai_lib.h"
#include "boxes.h"
#include "../player/player.h"

int react_unported;

uint16_t reaction_anim(const Enemy *e, uint16_t y)
{
    return data16((e->reactions & 0xFF0000u) | (uint16_t)((e->reactions & 0xFFFF) + y));
}

uint8_t reaction_byte(const Enemy *e, uint8_t y)
{
    return data8((e->reactions & 0xFF0000u) | (uint16_t)((e->reactions & 0xFFFF) + y));
}

/* $81:8366: let go of the object held in +73: $80:F660 places it at the
 * holder (x offset +0F mirrored by the holder's facing, height offset +17),
 * then with D = the held object $82:A658 releases it (a player: idle, or
 * falling when the probe finds no ground) and +73 = 0. Enemies hold only
 * players; any other +73 is not ported. */
void obj_release(Enemy *e, World *w)
{
    PlayerObj *p;
    ENG_TRACE(0x80F660, 0);   /* $80:F660 returns at once when +73 is clear */
    if (!e->held_by) return;
    if (player_index(e->held_by) < 0) { react_unported = __LINE__; return; }
    p = player_obj(w, e->held_by);
    obj_place_held(w, e->x, e->y, e->height, e->facing, p->xfrac, p->hfrac, &p->x, &p->y, &p->height);
    ENG_TRACE(0x82A658, 0);
    player_release_script(p, w);
    e->held_by = 0;
}
#define release_position obj_release

uint16_t obj_damage(const Enemy *e, const HitInfo *h)
{
    return hit_damage(e->f7c, h);
}

uint16_t hit_damage(uint8_t defence, const HitInfo *h)
{
    uint16_t y;
    uint8_t raw;
    switch (h->mode) {
    case 0: y = (uint16_t)((h->index << 5) + (h->att_level & 0x1F) + 0x80); break;
    case 2: y = (uint8_t)(h->index + 3); break;
    case 4: y = h->index; break;
    default: react_unported = __LINE__; return 0;
    }
    raw = data8((h->att_table + y) & 0xFFFFFFu);
    return (uint16_t)((uint16_t)(raw * defence) >> 5);
}

uint8_t health_take(uint16_t *health, uint16_t damage)
{
    if (damage == 0) return 1;
    if (*health >= damage) *health = (uint16_t)(*health - damage);
    else *health = 0;
    return *health == 0;
}

uint8_t obj_take_damage(Enemy *e, uint16_t damage)
{
    return health_take(&e->health, damage);
}

void obj_overlay_load(Enemy *e)                       /* $82:E07A */
{
    uint8_t y = (uint8_t)(e->ov_frame << 2);
    e->ov_entry = data16(((uint32_t)e->ov_bank << 16) | (uint16_t)(e->ov_table + y));
    e->ov_entry_bank = e->ov_bank;
    e->an.flags |= 0x02;
}

void obj_overlay_stars(Enemy *e, World *w)            /* $81:8325 */
{
    e->ov_pal = w->overlay_pal;
    e->ov_prio = 0x32;
    e->ov_table = 0xC3FC;
    e->ov_bank = 0x83;
    e->ov_frame = e->f8e;
    obj_overlay_load(e);
    e->f34 &= (uint8_t)~0x02;
}

void obj_overlay_follow(Enemy *e)                     /* $81:834A */
{
    e->ox = e->x;
    e->oy = e->y;
    e->oz = 0;
    e->f34 ^= 0x02;
}

void obj_overlay_off(Enemy *e)                        /* $81:835F */
{
    e->f34 &= (uint8_t)~0x02;
}

static void zero_speed(Enemy *e)
{
    e->vxfrac = e->vx = e->vyfrac = e->vy = e->vzfrac = e->vz = 0;
}

static void knock_back(Enemy *e)                      /* $80:F706 */
{
    e->vxfrac = 0x8000;
    e->vx = e->facing ? 0x0002 : 0xFFFD;
    e->vyfrac = 0; e->vy = 0;
    e->vzfrac = 0; e->vz = 3;
}

static void bounce(Enemy *e)                          /* $80:F730 */
{
    e->vxfrac = 0;
    if (e->health) e->vx = e->facing ? 0x0001 : 0xFFFF;
    else e->vx = e->facing ? 0x0002 : 0xFFFE;
    e->vyfrac = 0; e->vy = 0;
    e->vzfrac = 0x4000; e->vz = 2;
}

static uint8_t lie_time(Enemy *e, World *w)           /* $80:FA00 */
{
    uint8_t i = 0;
    if (e->health) i = (uint8_t)(ff2_random(w) & 0x0F);
    return data8(0x83DB0Bu + i);
}

void getup_flag(Enemy *e)                             /* $80:FA77 */
{
    uint8_t t = (uint8_t)(e->type - 0x0A);
    if (t & 0x80 || t >= 6) return;
    e->f0a = data8(0x83DB1Bu + t);
}

/* $80:FABF: score for the object that dealt the last hit */
static void award(Enemy *e, World *w)
{
    uint8_t i;
    if (!e->hit_by) return;
    w->scratch_201f = data8(0x83DB21u + (uint8_t)(e->type - 3));
    i = (uint8_t)((e->f04 & 0x0F) + w->scratch_201f);
    obj_award(w, e->hit_by, data8(0x83DB21u + i));
}

void obj_award_hit(Enemy *e, World *w) { award(e, w); }

static void next_step(Enemy *e) { e->step += 2; }

void react_enter(Enemy *e, World *w, uint8_t sub)
{
    ENG_TRACE(0x80F783, sub);
    e->state = 0;
    e->sub = sub;
    e->step = 0;
    if (e->type == 0x0F) { shrineboss_reaction(e, w); return; }     /* $81:DF9F */
    react_update(e, w);
}

/* 14, 16: recoil from a light hit */
static void st_recoil(Enemy *e, World *w, uint8_t anim_y)
{
    if (e->step == 0) {
        anim_start(&e->an, reaction_anim(e, anim_y));
        e->f2b = reaction_byte(e, 0x1E);
        e->timer = 0x16;
        e->mode = 3;
        next_step(e);
        return;
    }
    anim_advance(&e->an);
    if (--e->timer == 0) { obj_done(e, w, 0); return; }
    eng_hit_check(e);
}

/* 18: knocked down */
static void st_knockdown(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:
        release_position(e, w);
        e->height = (uint16_t)(e->height + 0x10);
        anim_start(&e->an, reaction_anim(e, 0x18));
        e->f34 &= (uint8_t)~0x02;
        e->mode = 0;
        e->flags |= 0x10;
        knock_back(e);
        if (e->health == 0) eng_sound(reaction_byte(e, 0x1F));  /* $82:B03C */
        next_step(e);
        return;
    case 2:
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        eng_sound(4);
        anim_start(&e->an, reaction_anim(e, 0x1A));
        next_step(e);
        return;
    case 4:
        bounce(e);
        next_step(e);
        return;
    case 6:
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        e->timer = lie_time(e, w);
        next_step(e);
        return;
    default: /* 8: lying */
        anim_advance(&e->an);
        if (--e->timer) return;
        if (w->no_getup == 0 && e->health != 0) {
            e->flags &= (uint8_t)~0x10;
            react_enter(e, w, 0x16);
            return;
        }
        obj_ko(e, w);
        return;
    }
}

/* 22: getting up */
static void st_getup(Enemy *e, World *w)
{
    if (e->step == 0) {
        anim_start(&e->an, reaction_anim(e, 0x1C));
        next_step(e);
        return;
    }
    anim_advance(&e->an);
    if (anim_last_frame(&e->an)) {
        getup_flag(e);
        obj_done(e, w, 0);
    }
}

/* 24: dying (blinking) */
static void st_dying(Enemy *e, World *w)
{
    if (e->step == 0) {
        release_position(e, w);
        e->mode = 0;
        e->timer = 0x3C;
        next_step(e);
        return;
    }
    if (--e->timer == 0) {
        e->flags |= 0x40;
        award(e, w);
    }
    e->f34 ^= 0x01;
}

/* $82:B01A: damage when a thrown body lands ($AD97 = 7, mode 2, the thrower's
 * table), the knock-out voice, and the thrower's HUD health bar */
static void thrown_landing(Enemy *e, World *w)
{
    HitInfo h;
    hit_clear(&h);
    h.index = 7; h.mode = 2;
    obj_stats(w, e->hit_by, &h.att_table, &h.att_level);
    health_take(&e->health, hit_damage(e->f7c, &h));          /* $81:89D3 */
    if (e->health == 0) eng_sound(reaction_byte(e, 0x1F));      /* $82:B03C */
    obj_health_bar(w, e->hit_by, e->base);
}

/* $82:BEC7: a thrown body hits the first object its box meets ($82:84A2,
 * mode >= 2: players first, then enemies); not the thrower. Returns 1 on a hit. */
static int thrown_hits(Enemy *e, World *w)
{
    Body me;
    uint16_t hx = 0, hz = 0, other;
    enemy_body(e, &me);
    other = obj_first_hit(w, &me, 2, &hx, &hz);
    if (!other || other == e->hit_by) return 0;
    {
        HitInfo h;
        hit_clear(&h);
        h.attacker = e->base;
        h.att_kind = e->kind;
        obj_stats(w, e->hit_by, &h.att_table, &h.att_level);
        h.direction = (uint8_t)(e->facing ^ 1);          /* D is still the thrown body here */
        h.type = 2; h.index = 8; h.mode = 2;
        h.spark_x = hx; h.spark_z = hz;
        h.no_effects = w->no_effects;
        if (player_index(other) >= 0) {
            PlayerObj *p = player_obj(w, other);
            p->hit_by = e->hit_by;
            obj_was_hit(w, other, &h);
            p->prev_health = p->health;
        } else {
            Enemy *o = world_enemy(w, other);
            o->hit_by = e->hit_by;
            obj_was_hit(w, other, &h);
            o->prev_health = o->health;
        }
    }
    return 1;
}

/* 2: thrown ($82:AF04); the thrower moves it from step 2 to 4 on release */
static void st_thrown(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:
        anim_start(&e->an, reaction_anim(e, 0x0A));
        e->kind = 2;
        e->f34 |= 0x80;
        next_step(e);
        return;
    case 2:
        return;
    case 4:
        e->vxfrac = 0x8000;
        e->vx = e->facing ? 0xFFFD : 0x0002;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0xC000; e->vz = 4;
        e->f34 &= (uint8_t)~0x80;
        next_step(e);
        return;
    case 6:
        anim_advance(&e->an);
        if (obj_fall(e, w, 0x20) != 2) {
            obj_land(e, w);
            thrown_landing(e, w);
            eng_sound(4);
            next_step(e);
        }
        if (thrown_hits(e, w)) e->hitstop = 6;
        return;
    case 8:
        anim_start(&e->an, reaction_anim(e, 0x1A));
        e->vxfrac = 0x8000;
        e->vx = e->facing ? 0xFFFE : 0x0001;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0; e->vz = 2;
        next_step(e);
        return;
    case 10:
        anim_advance(&e->an);
        if (obj_fall(e, w, 0x20) == 2) return;
        obj_land(e, w);
        e->timer = lie_time(e, w);
        next_step(e);
        return;
    default:
        anim_advance(&e->an);
        if (--e->timer) return;
        e->f34 &= (uint8_t)~0x80;
        if (e->health) react_enter(e, w, 0x16);
        else obj_ko(e, w);
        return;
    }
}

/* 4: swung over and slammed ($82:B145) */
static void st_slammed(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:
        anim_start(&e->an, reaction_anim(e, 0x0C));
        e->kind = 2;
        e->f34 |= 0x80;
        next_step(e);
        return;
    case 2:
        e->timer = 8;                       /* the thrower moves it on to step 4 */
        return;
    case 4:
        if (--e->timer == 0) next_step(e);
        thrown_hits(e, w);
        return;
    case 6:
        e->vxfrac = 0;
        e->vx = e->facing ? 0xFFFE : 0x0002;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0; e->vz = 3;
        anim_advance(&e->an);
        thrown_landing(e, w);
        next_step(e);
        return;
    case 8:
        if (obj_fall(e, w, 0x20) == 2) return;
        obj_land(e, w);
        anim_start(&e->an, reaction_anim(e, 0x1A));
        e->timer = lie_time(e, w);
        next_step(e);
        return;
    default:
        anim_advance(&e->an);
        if (--e->timer) return;
        e->f34 &= (uint8_t)~0x80;
        if (e->health) react_enter(e, w, 0x16);
        else obj_ko(e, w);
        return;
    }
}

/* 6: tossed by character 2 ($82:B2F0, the thrower's moves 8 / $0A): carried round by the
 * thrower, which moves it from step 2 to 4 on release */
static void st_tossed(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:                                         /* $82:B306 */
        anim_start(&e->an, reaction_anim(e, 0x0E));
        e->kind = 2;
        e->f34 |= 0x80;
        next_step(e);
        return;
    case 2:                                         /* $82:B320 */
        return;
    case 4:                                         /* $82:B321 */
        e->vxfrac = 0;
        e->vx = e->facing ? 0xFFFD : 0x0003;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0; e->vz = 2;
        next_step(e);
        return;
    case 6:                                         /* $82:B34B */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0x20) != 2) {
            obj_land(e, w);
            thrown_landing(e, w);
            eng_sound(4);
            next_step(e);
        }
        if (thrown_hits(e, w)) e->hitstop = 6;
        return;
    case 8:                                         /* $82:B37D */
        anim_start(&e->an, reaction_anim(e, 0x1A));
        e->vxfrac = e->facing ? 0xE000 : 0x2000;
        e->vx = e->facing ? 0xFFFE : 0x0001;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0x8000; e->vz = 2;
        next_step(e);
        return;
    case 10:                                        /* $82:B3BB */
        anim_advance(&e->an);
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        next_step(e);
        return;
    case 12:                                        /* $82:B3D7 */
        anim_advance(&e->an);
        e->timer = lie_time(e, w);
        next_step(e);
        return;
    default:                                        /* $82:B3E6 */
        anim_advance(&e->an);
        if (--e->timer) return;
        e->f34 &= (uint8_t)~0x80;
        if (e->health) react_enter(e, w, 0x16);
        else obj_ko(e, w);
        return;
    }
}

/* 8: pile-driven ($82:BD96) */
static void st_piledriven(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:
        e->kind = 2;
        e->f34 |= 0x80;
        next_step(e);
        return;
    case 2:
        e->timer = 8;                       /* the thrower moves it on to step 4 */
        return;
    case 4: {
        HitInfo h;
        uint8_t out;
        anim_start(&e->an, reaction_anim(e, 0x12));
        eng_sound(4);
        hit_clear(&h);
        h.index = 9; h.mode = 2;
        obj_stats(w, e->hit_by, &h.att_table, &h.att_level);
        out = health_take(&e->health, hit_damage(e->f7c, &h));  /* $81:89D3 */
        obj_health_bar(w, e->hit_by, e->base);
        if (!out) { next_step(e); return; }
        e->f34 &= (uint8_t)~0x80;
        ENG_TRACE(0x818275, 0);                  /* descriptor +0E */
        if (data16(0x810000u | (uint16_t)(e->desc + 0x0E)) == 0x829A) react_enter(e, w, 0x12);   /* +0E: $81:829A */
        else react_unported = __LINE__;
        return;
    }
    case 6:
        if (--e->timer) return;
        e->vxfrac = 0;
        e->vx = e->facing ? 0x0002 : 0xFFFE;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0; e->vz = 3;
        next_step(e);
        return;
    case 8:
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        anim_advance(&e->an);
        next_step(e);
        return;
    case 10:
        e->vxfrac = 0x8000;
        e->vx = e->facing ? 0x0001 : 0xFFFE;
        e->vyfrac = e->vy = 0;
        e->vzfrac = 0; e->vz = 1;
        next_step(e);
        return;
    case 12:
        if (obj_fall(e, w, 0) == 2) return;
        obj_land(e, w);
        anim_start(&e->an, reaction_anim(e, 0x1A));
        e->timer = lie_time(e, w);
        next_step(e);
        return;
    default:
        anim_advance(&e->an);
        if (--e->timer == 0) react_enter(e, w, 0x16);
        return;
    }
}

/* 12: stunned (stars) after landing from a throw */
static void st_stun(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:
        obj_overlay_stars(e, w);
        e->f4e = 0xFF;
        zero_speed(e);
        anim_start(&e->an, reaction_anim(e, 0x06));
        next_step(e);
        return;
    case 2:
        obj_overlay_follow(e);
        if (obj_fall(e, w, 0) == 2) return;
        e->f34 &= (uint8_t)~0x02;
        e->an.flags33 &= (uint8_t)~0x02;
        e->f4e = 1;
        obj_land(e, w);
        anim_start(&e->an, reaction_anim(e, 0x08));
        e->timer = 0x0A;
        next_step(e);
        return;
    case 4:
        if (--e->timer == 0) obj_done(e, w, 0);
        return;
    default:
        react_unported = __LINE__;
        return;
    }
}

/* 20: knocked down under the stars ($80:F8DC): as 18 but the body keeps its
 * animation through the fall and the stars ($83:C42D) blink above it until
 * it lands; then 18's bounce and lying */
static void st_stars_down(Enemy *e, World *w)
{
    switch (e->step) {
    case 0:                                                   /* $80:F8EC */
        release_position(e, w);
        e->f4e = 0xFF;
        e->f34 &= (uint8_t)~0x01;
        e->f34 |= 0x02;
        e->an.flags33 &= (uint8_t)~0x02;
        e->ov_pal = w->overlay_pal;
        e->ov_prio = 0x14;
        e->ox = e->x; e->oy = e->y; e->oz = (uint16_t)(e->height + 0x10);
        e->ov_table = 0xC42D; e->ov_bank = 0x83;              /* $82:E071 */
        e->f08 = 0;
        e->ov_frame = 0;
        obj_overlay_load(e);
        e->mode = 0;                                          /* $80:F94C, as 18 */
        e->flags |= 0x10;
        knock_back(e);
        if (e->health == 0) eng_sound(reaction_byte(e, 0x1F));  /* $82:B03C */
        next_step(e);
        return;
    case 2: {                                                 /* $80:F965 */
        uint8_t f = e->ov_frame;
        if (++e->f08 >= data8(0x83DB09u + f)) {
            e->f08 = 0;
            e->ov_frame = (uint8_t)(f ^ 1);
            obj_overlay_load(e);
        }
        if (obj_fall(e, w, 0) == 2) { e->ox = e->x; e->oz = e->height; return; }
        e->f4e = 1;
        e->f34 |= 0x01;
        e->f34 &= (uint8_t)~0x02;
        e->an.flags33 &= (uint8_t)~0x03;
        obj_land(e, w);                                       /* $80:F9B7, 18's landing */
        eng_sound(4);
        anim_start(&e->an, reaction_anim(e, 0x1A));
        next_step(e);
        return;
    }
    default:
        st_knockdown(e, w);
        return;
    }
}

void react_update(Enemy *e, World *w)
{
    switch (e->sub) {
    case 0:
        if (e->step == 0) {
            e->mode = 0;
            e->f34 |= 0x80;
            e->f34 &= (uint8_t)~0x02;
            next_step(e);
        }
        return;
    case 2: st_thrown(e, w); return;
    case 4: st_slammed(e, w); return;
    case 6: st_tossed(e, w); return;
    case 8: st_piledriven(e, w); return;
    case 10:                                                  /* $80:F7E9: thrown down and stunned */
        if (e->step == 0) {                                   /* $80:F801 */
            ai_face_target(e, w);
            e->height = (uint16_t)(e->y - 8);                  /* SBC #7 with the carry clear */
        }
        st_stun(e, w);
        return;
    case 12: st_stun(e, w); return;
    case 14: st_recoil(e, w, 0x14); return;
    case 16: st_recoil(e, w, 0x16); return;
    case 18: st_knockdown(e, w); return;
    case 22: st_getup(e, w); return;
    case 20: st_stars_down(e, w); return;
    case 24: st_dying(e, w); return;
    default: react_unported = __LINE__; return;
    }
}
