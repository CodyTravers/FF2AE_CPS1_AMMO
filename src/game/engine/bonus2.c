/*
 * Bonus stage 2's breakables (type $13, descriptor $81:E94C) and their sparks
 * (type $1D, descriptor $81:EA8C).
 *
 * Type $13 is the container (type $12) without an item: the same init
 * ($82:D1FE), removal and hit, and the same break and flying halves. While
 * whole it sparks: after a random wait (+83, up to 127 frames, then 120 after
 * each burst) and a 1-in-64 roll a frame, unless the controls are taken
 * ($D60D bit 7), it lets out three type $1D sparks above it (sub-type 0 at its
 * centre facing right, sub-type 1 8 px either side) and stays live for 60
 * frames (+82). A hit while it is live shocks the attacker back (the hit
 * turned round: type 4, index 1, mode 4, from this object's tables). When it
 * breaks, $D8D9 (what is left to break) goes down and the one who broke it
 * (+71) scores bonus points $54.
 *
 * Type $1D plays its animation (kind $43, sound $43) while its breakable
 * (+8F) is live and unhit; sub-type 0 registers its attack box every frame.
 */
#include "bonus2.h"
#include "anim.h"
#include "car.h"
#include "container.h"
#include "glue.h"
#include "../ai/engine.h"
#include "../ai/thug.h"
#include "../player/player.h"

/* $82:DDFB: the new spark faces `facing` and points at its breakable */
static void spark(Enemy *e, World *w, uint16_t x, uint16_t y, uint16_t z, uint8_t sub, uint8_t facing, int *ok)
{
    Enemy *s;
    if (!*ok) return;
    w->scratch_201f = (uint8_t)x; w->scratch_2020 = (uint8_t)(x >> 8);
    if (w->phys) w->phys->push_x = y;                             /* $2021 */
    w->scratch_2023 = z;
    w->scratch_2027 = (uint16_t)(0x1D | (sub << 8));
    s = obj_spawn(w, 0x1D, sub, 0, x, y, z);                      /* $80:F35F */
    if (!s) { *ok = 0; return; }
    s->facing = facing;
    s->target = e->base;
}

void box13_update(Enemy *e, World *w)
{
    switch (e->state) {
    case 0:                                                       /* $82:D257 */
        e->f83 = (uint8_t)(ff2_random(w) & 0x7F);
        e->f82 = 0;
        e->kind = 0x43;
        e->state = 2;
        /* fall through */
    case 2: {                                                     /* $82:D269 */
        int ok = 1;
        if (e->f82) e->f82--;
        else if (e->f83) e->f83--;
        else if (!(w->cutscene & 0x80) && !(ff2_random(w) & 0x3F)) {
            spark(e, w, e->x, e->y, (uint16_t)(e->height + 0x38), 0, 1, &ok);
            spark(e, w, (uint16_t)(e->x - 8), (uint16_t)(e->y + 1), (uint16_t)(e->height + 0x36), 1, 1, &ok);
            spark(e, w, (uint16_t)(e->x + 8), (uint16_t)(e->y + 1), (uint16_t)(e->height + 0x34), 1, 0, &ok);
            e->f82 = 0x3C;
            e->f83 = 0x78;
        }
        container_idle(e, w);                                     /* $82:D323 */
        return;
    }
    case 4:                                                       /* $82:D358 */
        w->lv.bonus_flags--;
        car_bonus_award(w, e->hit_by, 0x54);
        container_break(e, w);
        return;
    default: container_halves(e, w); return;
    }
}

void box13_was_hit(Enemy *e, World *w, const HitInfo *h)
{
    if (e->f82) {                                                 /* $82:D46E: the attacker is shocked */
        HitInfo s = *h;
        s.direction ^= 1;
        s.type = 4; s.index = 1; s.mode = 4;
        s.attacker = e->base;
        s.att_kind = e->kind;
        s.att_table = e->dmg_table;
        s.att_level = e->f7b;
        if (player_index(h->attacker) >= 0) player_obj(w, h->attacker)->hit_by = e->base;
        else if (world_enemy(w, h->attacker)) world_enemy(w, h->attacker)->hit_by = e->base;
        else { glue_unported = __LINE__; return; }
        obj_was_hit(w, h->attacker, &s);                          /* $81:8259 */
    }
    container_was_hit(e, w, h, 0);                                /* $82:D4BE */
}

void spark1d_init(Enemy *e, World *w)
{
    e->reactions = 0x82FD66u;                                     /* $82:DA92 */
    e->dmg_table = 0x82F871u;
    e->health_max = e->health = e->prev_health = 0xFFFF;
    e->box_table = 0xCA37;
    e->attack_table = 0xCA8B;
    e->f2c = w->overlay_pal;
    e->f2d = 0x32;
    e->half_depth = 2;
    e->state = 0;
}

void spark1d_update(Enemy *e, World *w)
{
    if (e->state == 0) {                                          /* $82:DE1F */
        anim_start(&e->an, 0xC5CF);
        e->kind = 0x43;
        eng_sound(0x43);
        e->state = 2;
    } else {                                                      /* $82:DE37 */
        Enemy *b = world_enemy(w, e->target);
        anim_advance(&e->an);
        if (!b) { glue_unported = __LINE__; return; }
        if (b->timer || !b->f82) e->flags |= 0x40;
    }
    if (!e->f04) eng_hit_check(e);                                /* $82:8006 */
}
