/*
 * Milestone 0 feasibility test for CPS-1 (ffightae board: CPS-B-21, mapper S224B).
 *
 * Shows FF2 stage 1 (street on scroll 2, sky on scroll 3 at half speed) with
 * the camera sweeping back and forth, and Maki walking as sprites.
 * Phases (by frame count):
 *   0-59     calibrate: no work, measure idle loop passes per frame
 *   60-299   scroll test: one Maki
 *   300-899  stress test: 13 Makis (3 "players" + 10 "enemies") with
 *            movement, pairwise collision, depth sort and sprite building
 *   900-     priority test: camera stopped at the signpost, one Maki walks
 *            behind it (front-priority tiles, CPS-B priority masks)
 * Measurements live at STATS (fixed address) for the MAME Lua script.
 */
#include "assets.h"
#include "../ai/thug.h"
#include "../engine/physics.h"

#define REG16(a) (*(volatile unsigned short *)(a))
#define CPSA(o) REG16(0x800100 + (o))
#define CPSB(o) REG16(0x800140 + (o))

/* CPS-A registers */
#define CPSA_OBJ_BASE 0x00
#define CPSA_SC1_BASE 0x02
#define CPSA_SC2_BASE 0x04
#define CPSA_SC3_BASE 0x06
#define CPSA_OTHER_BASE 0x08
#define CPSA_PAL_BASE 0x0a
#define CPSA_SC1_X 0x0c
#define CPSA_SC1_Y 0x0e
#define CPSA_SC2_X 0x10
#define CPSA_SC2_Y 0x12
#define CPSA_SC3_X 0x14
#define CPSA_SC3_Y 0x16
#define CPSA_VIDEOCONTROL 0x22

/* CPS-B-21 (MAME CPS_B_21_DEF) */
#define CPSB_LAYER_CTRL 0x26
#define CPSB_PRIO0 0x28
#define CPSB_PALETTE_CTRL 0x30

/* Graphics RAM layout */
#define SC1_RAM 0x900000UL
#define SC2_RAM 0x904000UL
#define SC3_RAM 0x908000UL
#define OBJ_RAM_A 0x90C000UL
#define OBJ_RAM_B 0x90C800UL
#define PAL_RAM 0x910000UL
#define OTHER_RAM 0x914000UL

/* Screen and object coordinate origin (MAME visible area 64..447 x 16..239) */
#define SCREEN_W 384
#define SCREEN_H 224
#define OBJ_X0 64
#define OBJ_Y0 16

#define MAX_ENT 13
#define CALIBRATE_END 60
#define STRESS_START 300
#define POLE_START 900
#define AI_START 1200   /* AI cost: 10 thugs running the real thug_update */
#define AI_THUGS 10
#define POLE_CAMERA 600

typedef struct {
    unsigned long magic;        /* 'FF2A' once running */
    unsigned long frame;        /* frames processed by the main loop */
    unsigned long vblanks;      /* vblank interrupts */
    unsigned long idle_max;     /* idle passes per frame with no work */
    unsigned long idle_last;    /* idle passes in the last frame */
    unsigned short phase;       /* 0 calibrate, 1 scroll test, 2 stress */
    unsigned short load_last;   /* per-mille of the frame used by work */
    unsigned short load_max[3]; /* worst per-mille per phase */
    unsigned short pad;
    unsigned long load_sum[3];  /* sum of per-mille per phase */
    unsigned long frames_in[3];
    unsigned long dropped[3];   /* vblanks missed per phase */
    unsigned short objects;     /* sprite pieces drawn last frame */
    unsigned short entities;
} Stats;

#define STATS ((volatile Stats *)0xFFF800)

typedef struct {
    short x, y;      /* screen x (feet), depth y (feet line) */
    short vx, vy;
    short anim, timer;
} Entity;

static Entity ent[MAX_ENT];
static Enemy thug[AI_THUGS];
static World world;
extern PhysWorld m0_phys;
static short nent;
static short order[MAX_ENT];
static short cam_x, cam_dir = 1;
static volatile unsigned long vbl_count;
static volatile short obj_back; /* 0: building A, 1: building B */
static volatile short obj_ready;

void *memset(void *d, int c, unsigned long n)
{
    unsigned char *p = d;
    while (n--) *p++ = (unsigned char)c;
    return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--) *p++ = *q++;
    return d;
}

static void copy_words(unsigned long dst, const unsigned short *src, int n)
{
    volatile unsigned short *d = (volatile unsigned short *)dst;
    while (n--) *d++ = *src++;
}

static void hardware_init(void)
{
    int i;
    copy_words(SC2_RAM, tilemap_sc2, 8192);
    copy_words(SC3_RAM, tilemap_sc3, 8192);
    copy_words(PAL_RAM + 0x000, palette_obj, 512);
    copy_words(PAL_RAM + 0x800, palette_sc2, 512);
    copy_words(PAL_RAM + 0xC00, palette_sc3, 512);
    /* scroll 1: every entry a blank code in the scroll-1 range */
    for (i = 0; i < 4096; i++) {
        REG16(SC1_RAM + i * 4) = 0x4bff;
        REG16(SC1_RAM + i * 4 + 2) = 0;
    }
    REG16(OBJ_RAM_A) = 0; REG16(OBJ_RAM_A + 2) = 0; REG16(OBJ_RAM_A + 4) = 0;   /* empty object lists: a whole end entry */
    REG16(OBJ_RAM_A + 6) = 0xFF00;
    REG16(OBJ_RAM_B) = 0; REG16(OBJ_RAM_B + 2) = 0; REG16(OBJ_RAM_B + 4) = 0;
    REG16(OBJ_RAM_B + 6) = 0xFF00;

    CPSA(CPSA_OBJ_BASE) = OBJ_RAM_B >> 8; /* show B (empty), build A first */
    CPSA(CPSA_SC1_BASE) = SC1_RAM >> 8;
    CPSA(CPSA_SC2_BASE) = SC2_RAM >> 8;
    CPSA(CPSA_SC3_BASE) = SC3_RAM >> 8;
    CPSA(CPSA_OTHER_BASE) = OTHER_RAM >> 8;
    CPSA(CPSA_VIDEOCONTROL) = 0x003e;
    /* bottom to top: scroll 3, scroll 2, objects, scroll 1; enable sc1-3 */
    CPSB(CPSB_LAYER_CTRL) = 0x12ce;
    {
        static const unsigned short masks[4] = PRIORITY_MASKS;
        for (i = 0; i < 4; i++) CPSB(CPSB_PRIO0 + 2 * i) = masks[i];
    }
    CPSB(CPSB_PALETTE_CTRL) = 0x3f;
    CPSA(CPSA_PAL_BASE) = PAL_RAM >> 8;
}

void vblank(void)
{
    vbl_count++;
    STATS->vblanks = vbl_count;
    if (obj_ready) {
        CPSA(CPSA_OBJ_BASE) = (obj_back ? OBJ_RAM_B : OBJ_RAM_A) >> 8;
        obj_back ^= 1;
        obj_ready = 0;
    }
    CPSA(CPSA_SC2_X) = (unsigned short)(cam_x - OBJ_X0);
    CPSA(CPSA_SC2_Y) = (unsigned short)(-OBJ_Y0);
    /* sky parallax: spans exactly the captured sky across the camera range */
    CPSA(CPSA_SC3_X) = (unsigned short)(((long)cam_x * (SKY_WIDTH - SCREEN_W)) /
                                        (STAGE_WIDTH - SCREEN_W) - OBJ_X0);
    CPSA(CPSA_SC3_Y) = (unsigned short)(-OBJ_Y0);
}

static unsigned short rng = 0x1234;
static short rnd(void)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (short)(rng & 0x7fff);
}

static void spawn(short n)
{
    short i;
    nent = n;
    for (i = 0; i < n; i++) {
        ent[i].x = 40 + (rnd() % (SCREEN_W - 80));
        ent[i].y = 150 + (rnd() % 60);
        ent[i].vx = (rnd() & 1) ? 1 : -1;
        ent[i].vy = (rnd() % 3) - 1;
        ent[i].anim = rnd() % 6;
        ent[i].timer = rnd() % 6;
    }
    if (n == 1) {
        ent[0].x = 60;
        ent[0].y = 190;
        ent[0].vx = 1;
        ent[0].vy = 0;
    }
}

static void update_entities(void)
{
    short i, j;
    for (i = 0; i < nent; i++) {
        Entity *e = &ent[i];
        e->x += e->vx;
        e->y += e->vy;
        if (e->x < 24 || e->x > SCREEN_W - 24) e->vx = -e->vx;
        if (e->y < 140 || e->y > 214) e->vy = -e->vy;
        if (++e->timer >= 6) {
            e->timer = 0;
            if (++e->anim >= 6) e->anim = 0;
        }
    }
    /* pairwise collision: push apart and turn round */
    for (i = 0; i < nent; i++) {
        for (j = i + 1; j < nent; j++) {
            short dx = ent[i].x - ent[j].x;
            short dy = ent[i].y - ent[j].y;
            if (dx > -24 && dx < 24 && dy > -6 && dy < 6) {
                short push = dx < 0 ? -1 : 1;
                ent[i].x += push;
                ent[j].x -= push;
                ent[i].vx = push;
                ent[j].vx = -push;
            }
        }
    }
    /* depth sort, nearest (largest y) first so it is drawn on top */
    for (i = 0; i < nent; i++) order[i] = i;
    for (i = 1; i < nent; i++) {
        short k = order[i];
        j = i - 1;
        while (j >= 0 && ent[order[j]].y < ent[k].y) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = k;
    }
}

static unsigned short build_objects(void)
{
    volatile unsigned short *o =
        (volatile unsigned short *)(obj_back ? OBJ_RAM_B : OBJ_RAM_A);
    short n = 0, i, p;
    for (i = 0; i < nent; i++) {
        const Entity *e = &ent[order[i]];
        const Frame *f = &frames[e->anim];
        short flip = e->vx < 0;
        for (p = 0; p < f->count && n < 255; p++) {
            const Piece *pc = &f->pieces[p];
            short sx = flip ? (e->x - pc->dx - 16) : (e->x + pc->dx);
            o[0] = (unsigned short)(sx + OBJ_X0);
            o[1] = (unsigned short)(e->y + pc->dy + OBJ_Y0);
            o[2] = pc->code;
            o[3] = flip ? 0x0020 : 0x0000; /* palette 0, flip x */
            o += 4;
            n++;
        }
    }
    o[0] = 0; o[1] = 0; o[2] = 0; o[3] = 0xFF00; /* end of list: a whole entry (x 0 is outside the draw window) */
    return n;
}

static void move_camera(void)
{
    if (cam_dir == 0) return;
    cam_x += cam_dir;
    if (cam_x <= 0) { cam_x = 0; cam_dir = 1; }
    if (cam_x >= STAGE_WIDTH - SCREEN_W) { cam_x = STAGE_WIDTH - SCREEN_W; cam_dir = -1; }
}

int main(void)
{
    unsigned long frame = 0;
    volatile Stats *s = STATS;
    memset((void *)s, 0, sizeof(Stats));
    hardware_init();
    __asm__ volatile("move.w #0x2000, %sr"); /* enable interrupts */
    s->magic = 0x46463241UL;                 /* 'FF2A' */

    for (;;) {
        unsigned long v0 = vbl_count, idle = 0; /* frame starts at a vblank */
        short ph = frame < CALIBRATE_END ? 0 : (frame < STRESS_START ? 1 : 2);
        if (frame == CALIBRATE_END) spawn(1);
        if (frame == STRESS_START) spawn(MAX_ENT);
        if (frame == POLE_START) {
            spawn(1);
            ent[0].x = 100;
            cam_x = POLE_CAMERA;
            cam_dir = 0;
            ph = 1;
        }
        if (frame > POLE_START) ph = 1;
        if (frame == AI_START) {
            short i;
            cam_x = 0; cam_dir = 1;
            world.seed = 0x1234;
            world.phys = &m0_phys;
            world.player[0].flags = 0xA0; world.player[0].x = 200; world.player[0].y = 190;
            world.player[1].flags = 0xA0; world.player[1].x = 330; world.player[1].y = 200;
            for (i = 0; i < AI_THUGS; i++) {
                Enemy *t = &thug[i];
                memset(t, 0, sizeof *t);
                t->base = (uint16_t)(0x1170 + i * 0xB7);
                t->flags = 0x80; t->state = 6; t->sub = 0;
                t->x = (uint16_t)(40 + i * 33); t->y = (uint16_t)(150 + (i * 7) % 60);
                t->variant = (uint8_t)(i % 6); t->aggression = 1; t->target = 0x1000;
            }
            nent = AI_THUGS;
        }
        if (frame >= AI_START) ph = 2;

        /* the frame's work */
        if (frame >= AI_START) {
            short i;
            move_camera();
            world.player[0].x = (uint16_t)(200 + ((frame >> 2) & 63));
            for (i = 0; i < AI_THUGS; i++) {
#ifndef AI_SKIP
                thug_update(&thug[i], &world);
#endif
                ent[i].x = (short)(thug[i].x % SCREEN_W);
                ent[i].y = (short)(140 + (thug[i].y & 63));
                ent[i].vx = thug[i].facing ? -1 : 1;
                if (++ent[i].timer >= 6) { ent[i].timer = 0; if (++ent[i].anim >= 6) ent[i].anim = 0; }
            }
            for (i = 0; i < AI_THUGS; i++) order[i] = i;
            s->objects = build_objects();
            obj_ready = 1;
        } else if (ph > 0) {
            move_camera();
            update_entities();
            s->objects = build_objects();
            obj_ready = 1;
        }
        s->entities = nent;

        /* wait for the next vblank, counting idle passes */
        while (vbl_count == v0) idle++;
        if (vbl_count - v0 > 1) s->dropped[ph] += vbl_count - v0 - 1;

        if (ph == 0) {
            if (idle > s->idle_max) s->idle_max = idle;
        } else {
            unsigned long load = idle >= s->idle_max ? 0 : 1000 - (idle * 1000) / s->idle_max;
            s->load_last = (unsigned short)load;
            if (load > s->load_max[ph]) s->load_max[ph] = (unsigned short)load;
            s->load_sum[ph] += load;
        }
        s->frames_in[ph]++;
        s->idle_last = idle;
        s->phase = ph;
        s->frame = ++frame;
    }
    return 0;
}
