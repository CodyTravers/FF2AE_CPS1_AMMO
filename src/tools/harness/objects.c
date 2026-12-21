/* See objects.h. */
#include <stdio.h>
#include <string.h>

#include "objects.h"
#include "../../game/engine/slots.h"

static unsigned r16(const unsigned char *m, int o) { return (unsigned)(m[o] | (m[o + 1] << 8)); }
#define rd slot_read
#define NE n_enemy_fields
#define NP n_player_fields
#define get slot_get
#define load slot_load
static int mapped(const SlotField *t, int n, int o)
{
    int i;
    for (i = 0; i < n; i++) if (o >= t[i].offset && o < t[i].offset + t[i].size) return 1;
    return 0;
}
/* draw-list links kept by the sprite system ($82:E29B, $82:E0EA), not modelled */
static int excluded(int o) { return o == 0x27 || o == 0x28 || (o >= 0x4F && o <= 0x51); }

static void load_body(Body *b, const unsigned char *m, uint16_t base)
{
    memset(b, 0, sizeof *b);
    b->base = base; b->flags = m[0x00]; b->f0a = m[0x0A]; b->facing = m[0x0E];
    b->xfrac = (uint16_t)r16(m, 0x0F); b->x = (uint16_t)r16(m, 0x11); b->yfrac = (uint16_t)r16(m, 0x13);
    b->y = (uint16_t)r16(m, 0x15); b->height = (uint16_t)r16(m, 0x19);
    b->vxfrac = (uint16_t)r16(m, 0x1B); b->vx = (uint16_t)r16(m, 0x1D); b->vyfrac = (uint16_t)r16(m, 0x1F); b->vy = (uint16_t)r16(m, 0x21);
    b->anim_flags = m[0x33]; b->box = m[0x53]; b->mode = m[0x65]; b->box_table = (uint16_t)r16(m, 0x66); b->half_depth = m[0x6A];
}

void objects_load(Objects *o, const unsigned char *area, World *w)
{
    int i;
    memset(o, 0, sizeof *o);
    for (i = 0; i < 2; i++) {
        o->pl[i].base = (uint16_t)(AREA_BASE + i * 0xB8);
        load(&o->pl[i], player_fields, NP, area + i * 0xB8);
        w->players[i] = &o->pl[i];
    }
    for (i = 0; i < 14; i++) {
        int at = 0x170 + i * 0xB7;
        o->en[i].base = (uint16_t)(AREA_BASE + at);
        load(&o->en[i], enemy_fields, NE, area + at);
        load_body(&o->bodies[i], area + at, o->en[i].base);
        w->enemies[i] = &o->en[i];
    }
}

static int compare_one(const void *got, const SlotField *t, int n, const unsigned char *pre, const unsigned char *post,
                       int size, uint16_t base, char *msg, int *ml, int max, long *unmapped)
{
    int i, bad = 0;
    for (i = 0; i < n; i++) {
        unsigned g = get(got, &t[i]), want = rd(post, t[i].offset, t[i].size);
        if (t[i].size == 3) want &= 0xFFFFFF;
        if (g != want) {
            bad++;
            if (*ml < max - 120)
                *ml += snprintf(msg + *ml, (size_t)(max - *ml), "    %04x %-14s +%02x  C %06x  FF2 %06x\n",
                                base, t[i].name, t[i].offset, g, want);
        }
    }
    for (i = 0; i < size; i++)
        if (pre[i] != post[i] && !mapped(t, n, i) && !excluded(i)) unmapped[i]++;
    return bad;
}

int objects_compare(const Objects *o, const unsigned char *pre, const unsigned char *post,
                    char *msg, int max, long unmapped[2][0xC0])
{
    int i, bad = 0, ml = (int)strlen(msg);
    for (i = 0; i < 2; i++)
        bad += compare_one(&o->pl[i], player_fields, NP, pre + i * 0xB8, post + i * 0xB8, 0xB8,
                           o->pl[i].base, msg, &ml, max, unmapped[0]);
    for (i = 0; i < 14; i++) {
        int at = 0x170 + i * 0xB7;
        bad += compare_one(&o->en[i], enemy_fields, NE, pre + at, post + at, 0xB7,
                           o->en[i].base, msg, &ml, max, unmapped[1]);
    }
    return bad;
}

const char *objects_unmapped_name(int kind) { return kind ? "enemy" : "player"; }
