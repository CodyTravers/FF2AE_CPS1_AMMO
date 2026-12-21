/*
 * Frame-by-frame check of the C port against FF2 recordings.
 *
 * usage: frame_check <ff2 rom> <capture dir> <entry> [max to print]
 *
 *   entry 818af0  thug per-frame update        (thug_update)
 *         81f113  background animator $27      (scenery_update)
 *         81f221  background animator $29      (scenery_update)
 *         81f19c  background animator $28      (scenery_update)
 *         82d239  breakable container          (container_update)
 *         82d4be  container was-hit            (container_was_hit)
 *         819567  type $05 per frame           (grappler_update)
 *         819bb1  type $05 was hit             (grappler_was_hit)
 *         82d696  item on the ground           (item_update)
 *         82d714  item picked up               (item_picked)
 *         82d805  thrown item (type $16)       (thrown_item_update)
 *         82d908  thrown knife (type $17)      (knife_update)
 *         81896d  thug was-hit handler         (thug_was_hit)
 *         82a2b2  player per-frame update      (player_update)
 *         829bd7  player was-hit handler       (player_was_hit)
 *         82967d  level script                 (level_script)
 *         80a025  camera, mode 0               (level_camera)
 *         80d938  camera by mode, programs     (level_camera, camera_program)
 *         82c923  stage time                   (stage_time_tick)
 *         80d5b2  enemy level ramp             (stage_ramp)
 *         829a85  GO reminder                  (stage_go_reminder)
 *         8091a1  screen shake                 (stage_shake)
 *         8185bd  players' wall probes         (stage_wall_probe)
 *         80db56  area teardown                (area_teardown)
 *         80db6d  area load                    (area_load)
 *         80da77  area setup                   (area_setup)
 *         8295ef  area level init              (area_level_init)
 *         82c5d4  stage-clear effect start     (area_clear_start)
 *         82c604  stage-clear effect, a frame  (area_clear_step)
 *         82c306  title card start             (area_title_start)
 *         82c34c  title card, a frame          (area_title_step)
 *         80c2be  the ending's loop, a frame   (ending_frame)
 *         82df5d  type $1E (the bomb) was hit  (bomb_was_hit)
 *         80f309  removed objects' removals    (obj_remove for each enemy-area
 *                                               object with +00 bit 6, then +00 = 0)
 *
 * <capture dir>/calls_<entry>.txt comes from tools/capture/session.lua's call
 * recorder: per call the slot and recorded globals before (C), each call into
 * a hooked routine (H) and the slot and globals after (P). The first line names
 * the recorded globals and hooks (older recordings: the defaults below). The
 * globals include the whole object area ($1000:B72), so every object is loaded
 * into the C structs (objects.c), the call runs on the real animation, physics
 * and reactions, and every object's slot is compared afterwards, together with
 * the random seed, the animation serial, the physics result globals and the
 * calls into routines outside the port (which, in order, with arguments).
 * Collision maps and globals that were not recorded come from the nearest
 * wram_<frame>.bin. Calls that reach a path not ported yet are counted apart.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../game/ai/engine.h"
#include "../../game/ai/thug.h"
#include "../../game/engine/anim.h"
#include "../../game/engine/area.h"
#include "../../game/engine/glue.h"
#include "../../game/engine/level.h"
#include "../../game/engine/stage.h"
#include "../../game/engine/slots.h"
#include "../../game/engine/scenery.h"
#include "../../game/engine/scenery6.h"
#include "../../game/engine/ending.h"
#include "../../game/engine/fade.h"
#include "../../game/engine/item.h"
#include "../../game/engine/physics.h"
#include "../../game/engine/react.h"
#include "../../game/engine/venice.h"
#include "../../game/engine/train.h"
#include "../../game/player/player.h"
#include "objects.h"

static unsigned char *rom;
static long rom_size;
uint8_t data8(uint32_t addr)
{
    long off = (long)((addr >> 16) & 0x7F) * 0x8000 + (long)((addr & 0xFFFF) - 0x8000);
    if ((addr & 0xFFFF) < 0x8000 || off < 0 || off >= rom_size) { fprintf(stderr, "data read outside ROM: %06x\n", (unsigned)addr); exit(2); }
    return rom[off];
}
uint16_t data16(uint32_t addr) { return (uint16_t)(data8(addr) | (data8(addr + 1) << 8)); }

/* ---- recorded globals ---- */
typedef struct { unsigned addr, len, off; } Range;
static Range ranges[32];
static int n_ranges, g_len;
static unsigned hooks[64];
static int n_hooks;

static void parse_globals(const char *s)
{
    unsigned a, l;
    int n;
    n_ranges = 0; g_len = 0;
    while (sscanf(s, "%x:%x%n", &a, &l, &n) == 2 && n_ranges < 32) {
        ranges[n_ranges].addr = a; ranges[n_ranges].len = l; ranges[n_ranges].off = (unsigned)g_len;
        g_len += (int)l; n_ranges++;
        s += n;
        if (*s == ',') s++;
    }
}
static void parse_hooks(const char *s)
{
    unsigned a;
    int n;
    n_hooks = 0;
    while (sscanf(s, "%x%n", &a, &n) == 1 && n_hooks < 64) {
        hooks[n_hooks++] = a;
        s += n;
        if (*s == ',') s++;
    }
}
static int gofs(unsigned addr)
{
    int i;
    for (i = 0; i < n_ranges; i++)
        if (addr >= ranges[i].addr && addr < ranges[i].addr + ranges[i].len) return (int)(ranges[i].off + addr - ranges[i].addr);
    return -1;
}
static int hooked(unsigned pc)
{
    int i;
    for (i = 0; i < n_hooks; i++) if (hooks[i] == pc) return 1;
    return 0;
}

/* ---- work-RAM dumps: collision maps and unrecorded globals ---- */
static unsigned char wram[131072];
static uint8_t blk(uint16_t i) { return wram[0xD62D + i]; }
static uint16_t cell(uint16_t o) { return (uint16_t)(wram[0xE000 + o] | (wram[0xE000 + o + 1] << 8)); }
static int wram_frames[512], n_wram;
static const char *dir;
static int cmpint(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static void read_dump(int pick, unsigned char *buf)
{
    char path[1024];
    FILE *f;
    snprintf(path, sizeof path, "%s/wram_%06d.bin", dir, pick);
    f = fopen(path, "rb");
    if (!f || fread(buf, 1, 131072, f) != 131072) { perror(path); exit(1); }
    fclose(f);
}
static int loaded_dump = -1;
/* the palette sets ($7F:8000 + offset) from the dump the call runs on */
static uint16_t pal_store(uint16_t off)
{
    unsigned a = 0x18000u + off;
    return (uint16_t)(wram[a & 0x1FFFF] | (wram[(a + 1) & 0x1FFFF] << 8));
}
/* the last dump at or before `frame`; with `after`, the first one after it
 * (-1: none) */
static int load_wram_for(unsigned frame, int after)
{
    int i, pick = -1;
    if (after) { for (i = 0; i < n_wram && pick < 0; i++) if (wram_frames[i] > (int)frame) pick = wram_frames[i]; }
    else { for (i = 0; i < n_wram; i++) if (wram_frames[i] <= (int)frame) pick = wram_frames[i]; }
    if (pick < 0 && after) return -1;
    if (pick < 0) pick = wram_frames[0];
    if (pick != loaded_dump) { read_dump(pick, wram); loaded_dump = pick; }
    return pick;
}
/* the collision map (blocks $D62D, cells $E000) changes between two dumps:
 * walls break, scripts open the way */
static int maps_differ(int a, int b)
{
    static unsigned char x[131072], y[131072];
    read_dump(a, x); read_dump(b, y);
    return memcmp(x + 0xD62D, y + 0xD62D, 0x100) || memcmp(x + 0xE000, y + 0xE000, 0x2000);
}

/* $80:F211's writes go into the loaded dump, as FF2's go into its map */
static void cell_set(uint16_t o, uint16_t v) { wram[0xE000 + o] = (unsigned char)v; wram[0xE000 + o + 1] = (unsigned char)(v >> 8); }
static unsigned char *G;   /* globals before the call */
static unsigned gb(unsigned addr) { int o = gofs(addr); return o >= 0 ? G[o] : wram[addr]; }
static unsigned gw(unsigned addr) { return gb(addr) | (gb(addr + 1) << 8); }

/* ---- calls into routines outside the port ---- */
typedef struct { unsigned pc, d, a, x; int args; } Call;
#define ARG_A 1
#define ARG_D 2
#define ARG_X 4
static Call got[64], want[64];
static int n_got, n_want, unported_hook;
static char whys[64][64];
static long why_count[64];
static int n_why;
static long map_later, scratch_spawn;
static long hdma_dump_checks;
static int pal_bad, spr_pal_written;   /* the palette buffer differed (the next dump's sets are tried); $80:8159 ran */
static long pal_checked, spr_pal_checks;   /* type $30's HDMA words checked against a dump */

static void log_call(unsigned pc, unsigned d, unsigned a, unsigned x, int args)
{
    if (!hooked(pc)) return;
    if (n_got < 64) { got[n_got].pc = pc; got[n_got].d = d; got[n_got].a = a; got[n_got].x = x; got[n_got].args = args; }
    n_got++;
}
/* $80:F211 (collision cells) reuses the block copy's scratch globals */
static int cells_written;
/* the car ($81:E1F1, $81:E208) leaves its shake offsets in $201F / $2021 */
static int xy_set;
static uint16_t xy_x, xy_y;
/* a camera program's scroll ($80:A025) after its block copy reuses $2021-$2025 */
static int scrolled;
static void trace(uint32_t pc, uint16_t a)
{
    if (pc == 0x80F211) cells_written = 1;
    if (pc == 0x80A025) scrolled = 1;
    if (pc == 0x808159) spr_pal_written = 1;
    if (pc == 0x81E1F1) { xy_set = 1; xy_x = a; }
    if (pc == 0x81E208) xy_y = a;
    switch (pc) {
    case 0x81826E: case 0x80F54D: case 0x80F783: case 0x8180DA: case 0x8180C4: log_call(pc, 0, a, 0, ARG_A); break;
    default: log_call(pc, 0, a, 0, 0); break;
    }
}
void eng_sound(uint8_t id) { log_call(0x8180B1, 0, id, 0, ARG_A); }
static void award_trace(uint16_t attacker, uint8_t index) { log_call(0x82D021, attacker, 0, index, ARG_D | ARG_X); }
void eng_hit_check(Enemy *e) { log_call(0x828006, e->base, 0, 0, ARG_D); }
void phys_offscreen_block(uint16_t other) { log_call(0x81826E, other, 0, 0, 0); }
void eng_score_hud(PlayerObj *p) { (void)p; log_call(0x82CC31, 0, 0, 0, 0); }
void eng_lives_hud(PlayerObj *p) { (void)p; }

static const unsigned char *area;  /* object area before the call */
static unsigned obj8(uint16_t base, int o)
{
    int at = base - AREA_BASE + o;
    if (base < AREA_BASE || at >= AREA_LEN) { fprintf(stderr, "object read outside the object area: %04x+%02x\n", base, o); exit(2); }
    return area[at];
}
uint8_t eng_object_flags(uint16_t base) { return (uint8_t)obj8(base, 0); }
uint8_t eng_object_type(uint16_t base) { return (uint8_t)obj8(base, 3); }
uint16_t eng_object_x(uint16_t base) { return (uint16_t)(obj8(base, 0x11) | (obj8(base, 0x12) << 8)); }
uint16_t eng_object_y(uint16_t base) { return (uint16_t)(obj8(base, 0x15) | (obj8(base, 0x16) << 8)); }
void eng_hit_area(uint8_t f, uint16_t x, uint16_t w) { (void)f; (void)x; (void)w; unported_hook = 2; }
void eng_object_event(uint16_t base, uint16_t self) { (void)base; (void)self; unported_hook = 3; }

extern int glue_unported;

static int unhex(const char *s, unsigned char *out, int max)
{
    int n = 0; unsigned v;
    while (s[0] && s[1] && n < max && sscanf(s, "%2x", &v) == 1) { out[n++] = (unsigned char)v; s += 2; }
    return n;
}

static const char *call_name(unsigned pc)
{
    switch (pc) {
    case 0x8180B1: return "sound";
    case 0x82D021: return "award";
    case 0x828006: return "hit check";
    case 0x81826E: return "descriptor +0C";
    case 0x81827C: return "knocked out";
    case 0x81DF9F: return "type 0F reaction";
    case 0x82A658: return "release hold";
    case 0x80F35F: return "hit spark";
    case 0x80F660: return "held position";
    case 0x80F54D: return "grab reach";
    case 0x82CC31: return "score HUD";
    case 0x80F426: return "object reset";
    case 0x80F783: return "enter reaction";
    }
    return "other";
}

static const char *default_globals(unsigned entry)
{
    if (entry == 0x82A2B2 || entry == 0x829BD7)
        return "1000:B72,AB3D:2,AB41:2,AB39:2,201F:12,D72D:14,ADDE:1,ADA3:1,AD60:50,DC81:2,AB4F:1,ADC8:1,D60D:1,D865:1,243E:C";
    return "1000:B72,AB3D:2,AB41:2,AB39:2,201F:12,D72D:14,ADDE:1,ADA3:1,AD60:50,DC81:2,AB4F:1,ADC8:1";
}
static const char *default_hooks(unsigned entry)
{
    switch (entry) {
    case 0x818AF0: return "8180b1,82d021,828006,81826e,81827c,81df9f,82a658";
    case 0x81896D: return "8180b1,80f35f,81df9f,82a658,81826e,828006,80f660";
    default: return "80823f,808281,808551,808fd2,809199,80f35f,80f426,80f52e,80f53c,80f54d,80f5e9,80f660,80f783,8180b1,818267,818275,8188aa,8188f3,81e051,82cc31,828006";
    }
}

/* graphics sets come from FF2's run-time sprite cache: take what FF2 chose */
static const unsigned char *area_post;
/* $80:A340's parameters stay in $201F-$2029 after the call: the last block
 * copy of a call is compared with them */
static BgCopy bg_last;
static int bg_copies, bg_at;
void eng_bg_copy(const BgCopy *c) { bg_last = *c; bg_copies++; bg_at = n_got; }
/* type $26's palette copies change bank $7F, which the recordings leave out */
void eng_palette_copy(uint16_t src, uint16_t dst, uint16_t len) { (void)src; (void)dst; (void)len; }
/* graphics sets ($80:823F): FF2's choice, the slot's +2C or $ADDE after the
 * call; the key the C passed is checked against FF2's set table afterwards */
static const unsigned char *gpost;
typedef struct { uint16_t key; uint8_t hi, set; } GfxAlloc;
static GfxAlloc gfx_allocs[16];
static int n_gfx_allocs;
static long gfx_checked, gfx_differ, gfx_no_dump;
uint8_t eng_gfx_alloc(uint16_t key, uint8_t key_hi, uint16_t who)
{
    uint8_t set;
    log_call(0x80823F, 0, 0, 0, 0);
    if (who) set = area_post ? area_post[who - AREA_BASE + 0x2C] : 0;
    else set = gofs(0xADDE) >= 0 ? gpost[gofs(0xADDE)] : 0;
    if (n_gfx_allocs < 16) { gfx_allocs[n_gfx_allocs].key = key; gfx_allocs[n_gfx_allocs].hi = key_hi; gfx_allocs[n_gfx_allocs].set = set; }
    n_gfx_allocs++;
    return set;
}
/* FF2's set table: set X (0-$3C, step 4) has its reference count at $A721+X
 * and its key at $A722+X (word) and $A724+X (bank byte). $80:8281 only
 * decrements the count, so a key stays until another key takes the set.
 * The dumps are read into their own buffers: `wram` holds the collision map
 * the call is running on. */
static unsigned char gfx_dump[2][131072];
static int gfx_dump_at[2] = { -1, -1 }, gfx_dump_next;
static const unsigned char *gfx_dump_read(int pick)
{
    int k = pick == gfx_dump_at[0] ? 0 : pick == gfx_dump_at[1] ? 1 : -1;
    if (k < 0) { k = gfx_dump_next; gfx_dump_next ^= 1; read_dump(pick, gfx_dump[k]); gfx_dump_at[k] = pick; }
    return gfx_dump[k];
}
static int gfx_key_in(const unsigned char *m, const GfxAlloc *a)
{
    return a->set <= 0x3C && !(a->set & 3) && (unsigned)(m[0xA722 + a->set] | (m[0xA723 + a->set] << 8)) == a->key &&
           m[0xA724 + a->set] == a->hi;
}
/* the dumps either side of the call, nearest first: a set first taken after
 * the earlier dump can still hold an older key there */
static int gfx_key_check(unsigned frame, const GfxAlloc *a, char *why, int len)
{
    int i, before = -1, after = -1, near, far;
    const unsigned char *m;
    for (i = 0; i < n_wram; i++) {
        if (wram_frames[i] <= (int)frame) before = wram_frames[i];
        else if (after < 0) after = wram_frames[i];
    }
    if (before < 0 && after < 0) return -1;
    near = before < 0 || (after >= 0 && after - (int)frame < (int)frame - before) ? after : before;
    far = near == before ? after : before;
    if (gfx_key_in(gfx_dump_read(near), a)) return 0;
    if (far >= 0 && gfx_key_in(gfx_dump_read(far), a)) return 0;
    m = gfx_dump_read(near);
    snprintf(why, (size_t)len, "    graphics set %02x: key C %02x:%04x  FF2 $A722 %02x:%04x (dump %d)\n", a->set, a->hi, a->key,
             a->set <= 0x3C ? m[0xA724 + a->set] : 0, a->set <= 0x3C ? m[0xA722 + a->set] | (m[0xA723 + a->set] << 8) : 0, near);
    return 1;
}
void eng_gfx_free(uint8_t set) { log_call(0x808281, 0, set, 0, ARG_A); }
/* $80:8026's channel: FF2's, from the slot after the call (+97 bit, +98 offset) */
static uint16_t hdma_alloc(uint16_t who)
{
    const unsigned char *m = area_post + (who - AREA_BASE);
    if ((m[1] | (m[2] << 8)) == 0x8118) return (uint16_t)(m[0xA1] | (m[0x9F] << 8));   /* type $38's window: +A1 bit, +9F offset */
    return (uint16_t)(m[0x97] | (m[0x98] << 8));
}
/* objects whose frame changes the level flow's fields (compared like the system entries') */
static int level_object(uint16_t desc) { return desc == 0xE08D || desc == WATER_DESC || desc == BOB_DESC || desc == GATE_DESC ||
                                             desc == BANDS_DESC || desc == DEPART_DESC || desc == ROOF_DESC; }

#define lv_fields level_fields
#define LvField SlotField
static int area_entry(unsigned e)
{
    return e == 0x80DB56 || e == 0x80DB6D || e == 0x80DA77 || e == 0x8295EF || e == 0x82C5D4 || e == 0x82C604 ||
           e == 0x82C306 || e == 0x82C34C;
}
static int sys_entry(unsigned e)
{
    return e == 0x82967D || e == 0x80A025 || e == 0x80D938 || e == 0x82C923 || e == 0x80D5B2 || e == 0x829A85 ||
           e == 0x8091A1 || e == 0x8185BD || e == 0x80C2BE || e == 0x80F309 || area_entry(e);
}
#define NLV n_level_fields
static unsigned lv_get(const Level *l, const LvField *f)
{
    const char *p = (const char *)l + f->field;
    return f->fsize == 1 ? *(const uint8_t *)p : *(const uint16_t *)p;
}
static void lv_set(Level *l, const LvField *f, unsigned v)
{
    char *p = (char *)l + f->field;
    if (f->fsize == 1) *(uint8_t *)p = (uint8_t)v; else *(uint16_t *)p = (uint16_t)v;
}

static void hit_info(HitInfo *h, unsigned attacker, uint16_t source)
{
    const unsigned char *am = area + (attacker - AREA_BASE), *sm = area + (source - AREA_BASE);
    memset(h, 0, sizeof *h);
    h->attacker = (uint16_t)attacker; h->att_kind = am[0x64];
    h->att_table = (uint32_t)(sm[0x78] | (sm[0x79] << 8) | (sm[0x7A] << 16));
    h->att_level = sm[0x7B];
    h->direction = (uint8_t)gb(0xAD95); h->type = (uint8_t)gb(0xAD96); h->index = (uint8_t)gb(0xAD97); h->mode = (uint8_t)gb(0xAD98);
    h->spark_x = (uint16_t)gw(0xAD9D); h->spark_z = (uint16_t)gw(0xAD9F);
    h->no_effects = (uint8_t)gb(0xADCB);
}
/* per type descriptor: matching, differing and not-ported calls */
static struct { uint16_t desc; long n[3]; } descs[64];
static int n_descs;
/* calls that differ or reach a path not ported yet, by type descriptor, state and sub-state
 * before the call (FF2's numbers) and the reason, with the first frame */
static struct { uint16_t desc; uint8_t st, sb; char why[24]; long n; unsigned first; } bd[1024];
static int n_bd;
static void bd_add(uint16_t desc, uint8_t st, uint8_t sb, const char *why, unsigned frame)
{
    int i;
    for (i = 0; i < n_bd; i++)
        if (bd[i].desc == desc && bd[i].st == st && bd[i].sb == sb && !strcmp(bd[i].why, why)) { bd[i].n++; return; }
    if (n_bd == 1024) return;
    bd[n_bd].desc = desc; bd[n_bd].st = st; bd[n_bd].sb = sb; bd[n_bd].n = 1; bd[n_bd].first = frame;
    snprintf(bd[n_bd].why, sizeof bd[n_bd].why, "%s", why);
    n_bd++;
}
static int bd_cmp(const void *a, const void *b)
{
    const uint8_t *x = a, *y = b;
    const uint16_t dx = *(const uint16_t *)x, dy = *(const uint16_t *)y;
    if (dx != dy) return dx < dy ? -1 : 1;
    if (x[2] != y[2]) return x[2] - y[2];
    if (x[3] != y[3]) return x[3] - y[3];
    return strcmp((const char *)x + 4, (const char *)y + 4);
}
static long skipped_players;
static uint16_t cur_desc;
static void desc_count(uint16_t d, int kind)
{
    int i;
    for (i = 0; i < n_descs && descs[i].desc != d; i++) ;
    if (i == n_descs) { if (n_descs == 64) return; descs[n_descs].desc = d; n_descs++; }
    descs[i].n[kind]++;
}

static int in_area(unsigned base) { return base >= AREA_BASE && base - AREA_BASE + 0xB7 <= AREA_LEN; }

int main(int argc, char **argv)
{
    static char line[65536];
    static unsigned char pre[0xC0], post[0xC0], g[8192], gp[8192];
    static long unmapped[2][0xC0], by_calls[32][64], by_bad[32][64], by_unported[32][64];
    static Objects objs;
    static AreaMaps maps;
    char path[1024];
    unsigned frame = 0, pc, d = 0, hd, a, x, y, entry_a = 0, entry_pc = 0, entry;
    int i, player_entry, slot_len, scratch_differs = 0, time_out = 0;
    long calls = 0, match = 0, unported = 0, printed = 0, max_print;
    DIR *dd; struct dirent *de;
    FILE *f = argc > 3 ? fopen(argv[1], "rb") : NULL;
    if (!f) { fprintf(stderr, "usage: %s <rom> <capture dir> <entry> [max]\n", argv[0]); return 1; }
    fseek(f, 0, SEEK_END); rom_size = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_size);
    if (fread(rom, 1, rom_size, f) != (size_t)rom_size) return 1;
    fclose(f);
    dir = argv[2];
    entry = (unsigned)strtoul(argv[3], NULL, 16);
    max_print = argc > 4 ? atol(argv[4]) : 10;
    player_entry = entry == 0x82A2B2 || entry == 0x829BD7;
    slot_len = player_entry ? 0xB8 : 0xB7;
    dd = opendir(dir);
    if (!dd) { perror(dir); return 1; }
    while ((de = readdir(dd))) { int fr; if (sscanf(de->d_name, "wram_%d.bin", &fr) == 1 && n_wram < 512) wram_frames[n_wram++] = fr; }
    closedir(dd);
    qsort(wram_frames, n_wram, sizeof(int), cmpint);
    eng_trace = trace;
    eng_award_trace = award_trace;
    eng_hdma_alloc = hdma_alloc;
    eng_pal_store = pal_store;
    parse_globals(default_globals(entry));
    parse_hooks(default_hooks(entry));

    snprintf(path, sizeof path, "%s/calls_%06x.txt", dir, entry);
    f = fopen(path, "r");
    if (!f) { perror(path); return 1; }
    while (fgets(line, sizeof line, f)) {
        static char sh[1024], gh[16384], hh[256];
        if (line[0] == '#') {
            char *p = strstr(line, "globals "), *q = strstr(line, " hooks ");
            if (p && q) { *q = 0; parse_globals(p + 8); parse_hooks(q + 7); }
        } else if (line[0] == 'C' && sscanf(line, "C %u %x %x %x %x %x %1023s %16383s", &frame, &pc, &d, &a, &x, &y, sh, gh) == 8) {
            unhex(sh, pre, slot_len);
            unhex(gh, g, g_len);
            n_want = 0;
            entry_a = a;
            entry_pc = pc;
        } else if (line[0] == 'H' && sscanf(line, "H %x %x %x %x %x %255s", &pc, &hd, &a, &x, &y, hh) == 6) {
            /* the hit spark's own object reset (inside $80:F35F) is not a call of this object */
            if (pc == 0x80F426 && hd != d && !area_entry(entry)) continue;
            if (n_want < 64) { want[n_want].pc = pc; want[n_want].d = hd; want[n_want].a = a; want[n_want].x = x; }
            n_want++;
        } else if (line[0] == 'P' && sscanf(line, "P %1023s %16383s", sh, gh) == 2) {
            World w;
            PhysWorld pw;
            Pad pad;
            Enemy *e = 0;
            PlayerObj *p = 0;
            int bad = 0, st, sb, ml = 0, ao = gofs(AREA_BASE), next_dump;
            /* $81:824B (every object's descriptor +02) also runs the players */
            int pl = player_entry || (entry == 0x81824B && (d == P1_BASE || d == P2_BASE));
            char msg[8192];
            unhex(sh, post, slot_len); unhex(gh, gp, g_len);
            calls++;
            if (ao < 0) { fprintf(stderr, "the recording lacks the object area $1000:B72\n"); return 1; }
            /* $81:824B also runs the players (from $82:A29D), but its exit
             * $80:F2D8 is in the enemy loop: a player call's "after" is taken
             * only after the first enemy too. Players have their own
             * recordings (82a2b2), so they are left out here. */
            if (entry == 0x81824B && (d == P1_BASE || d == P2_BASE)) { calls--; skipped_players++; continue; }
            next_dump = 0;
        retry:
            if (load_wram_for(frame, next_dump) < 0) { fprintf(stderr, "no dump after frame %u\n", frame); return 1; }
            bad = 0; ml = 0;
            G = g;
            area = g + ao;
            memset(&w, 0, sizeof w);
            objects_load(&objs, area, &w);
            memset(&pw, 0, sizeof pw);
            pw.cam_x = (uint16_t)gw(0xAB3D); pw.cam_y = (uint16_t)gw(0xAB41);
            pw.block = blk; pw.cell = cell; pw.cell_set = cell_set; pw.bodies = objs.bodies; pw.body_count = 14; pw.screen_w = 256;
            pw.result = (uint16_t)gw(0x202B); pw.blocker = (uint16_t)gw(0x202D);
            pw.push_x = (uint16_t)gw(0x2021); pw.push_y = (uint16_t)gw(0x2025);
            pw.flags = (uint16_t)gw(0xD72D); pw.old_x = (uint16_t)gw(0xD72F); pw.old_y = (uint16_t)gw(0xD731);
            pw.iterations = (uint8_t)gb(0xD733); pw.pushed = (uint8_t)gb(0xD734);
            pw.h1 = (uint16_t)gw(0x2029);
            for (i = 0; i < 2; i++) {
                const unsigned char *m = area + i * 0xB8;
                int k;
                w.player[i].flags = m[0]; w.player[i].x = (uint16_t)(m[0x11] | (m[0x12] << 8));
                w.player[i].y = (uint16_t)(m[0x15] | (m[0x16] << 8)); w.player[i].height = (uint16_t)(m[0x19] | (m[0x1A] << 8));
                for (k = 0; k < 16; k++) w.player[i].occ[k] = m[0x9A + k];
            }
            w.seed = (uint16_t)gw(0xAB39);
            w.move_result = (uint8_t)gb(0x202B);
            w.hit_obj = (uint16_t)gw(0x202D);
            w.draw_reset = (uint16_t)gw(0x2030);
            w.section = (uint8_t)gb(0xAB4F);
            w.cam_x = pw.cam_x; w.cam_y = pw.cam_y;
            w.tick_a = (uint8_t)gb(0xADC8); w.tick_b = (uint8_t)gb(0xD739);
            w.overlay_pal = (uint8_t)gb(0xADDE);
            w.no_getup = (uint8_t)gb(0xD73F);
            w.scratch_201f = (uint8_t)gb(0x201F);
            w.scratch_2020 = (uint8_t)gb(0x2020);
            w.scratch_2023 = (uint16_t)gw(0x2023);
            w.scratch_2027 = (uint16_t)gw(0x2027);
            w.cutscene = (uint8_t)gb(0xD60D);
            w.no_effects = (uint8_t)gb(0xADCB);
            w.spawn_next = (uint16_t)gw(0xD737);
            w.level_default = (uint8_t)gb(0xADD8);
            w.level_base = (uint8_t)gb(0xADD0);
            w.wall_kick_any = (uint8_t)gb(0xD623);
            w.bg3_x = (uint16_t)gw(0x203A); w.bg3_y = (uint16_t)gw(0x203C);
            w.adc6 = (uint8_t)gb(0xADC6);
            w.brightness = (uint8_t)gb(0x244A);
            w.options = (uint8_t)gb(0x2000);
            w.pads_any = (uint16_t)(gw(0x2440) | gw(0x2446));
            for (i = 0; i < 256; i++) ff2_pal[i] = (uint16_t)gw(0x203Eu + 2u * (unsigned)i);   /* the palette buffer */
            for (i = 0; i < 16; i++) ff2_spr_pal[i] = (uint16_t)gw(0x25BDu + 2u * (unsigned)i);
            w.enemies_active = (uint8_t)gb(0xD73A);
            w.enemies_b = (uint8_t)gb(0xD73B);
            w.no_friendly_fire = (uint8_t)gb(0xAD9C);
            for (i = 0; i < NLV; i++)
                lv_set(&w.lv, &lv_fields[i], lv_fields[i].size == 1 ? gb(lv_fields[i].offset) : gw(lv_fields[i].offset));
            for (i = 0; i < 8; i++) water_lines.line[i] = (uint16_t)gw(0xDC6F + 2u * (unsigned)i);
            water_lines.dc7f = (uint16_t)gw(0xDC7F);
            w.phys = &pw;
            anim_serial = (uint16_t)gw(0xDC81);
            n_got = 0; n_gfx_allocs = 0; bg_copies = 0; cells_written = 0; scrolled = 0; spr_pal_written = 0; xy_set = 0; unported_hook = 0; react_unported = 0; glue_unported = 0; player_unported = 0; level_unported = 0;
            area_post = gp + ao;
            gpost = gp;
            w.boss = (uint16_t)gw(0xD73D);                         /* (type $0E's afterimages read it) */
            st = (pre[0x05] >> 1) & 31; sb = (pre[0x06] >> 1) & 63;
            by_calls[st][sb]++;
            cur_desc = (uint16_t)(pre[1] | (pre[2] << 8));
            if (cur_desc == 0xEAF7 && entry == 0x81824B && gofs(0xDC6F) < 0) {
                /* type $20 reads $DC6F, which only it writes (on even frames: its +A1 after the
                 * frame's move); a recording without it: the value it left */
                uint32_t pos = (uint32_t)(pre[0x9F] | (pre[0xA0] << 8) | (pre[0xA1] << 16) | ((uint32_t)pre[0xA2] << 24));
                uint32_t spd = (uint32_t)(pre[0x9B] | (pre[0x9C] << 8) | (pre[0x9D] << 16) | ((uint32_t)pre[0x9E] << 24));
                if (!(w.tick_a & 1)) pos -= spd;
                w.lv.wobble_y = (uint16_t)(pos >> 16);
            }

            if (sys_entry(entry)) {
                switch (entry) {
                case 0x82967D: level_script(&w); break;
                case 0x80A025: case 0x80D938: level_camera(&w); break;
                case 0x82C923: time_out = stage_time_tick(&w); break;
                case 0x80D5B2: stage_ramp(&w); break;
                case 0x829A85: stage_go_reminder(&w); break;
                case 0x8091A1: stage_shake(&w); break;
                case 0x8185BD: stage_wall_probe(&w); break;
                case 0x80DB56: area_teardown(&w); break;
                case 0x80DB6D: area_load(&w, &maps); break;
                case 0x80DA77: area_setup(&w); break;
                case 0x8295EF: area_level_init(&w); break;
                case 0x82C5D4: area_clear_start(&w, (uint8_t)entry_a); break;
                case 0x82C604: area_clear_step(&w); break;
                case 0x82C306: area_title_start(&w, (uint8_t)entry_a); break;
                case 0x82C34C: area_title_step(&w); break;
                case 0x80C2BE: ending_frame(&w, entry_pc != 0x80B743); break;   /* the ending's loop bodies (the line's entry) */
                case 0x80F309:                                    /* as game/engine/frame.c */
                    for (i = 0; i < 14; i++) {
                        Enemy *o = w.enemies[i];
                        if (!(o->flags & 0x40)) continue;
                        trace(0x82E143, 0);
                        trace(0x818252, 0);
                        obj_remove(o, &w);
                        o->flags = 0;
                    }
                    break;
                }
            } else if (pl) {
                p = &objs.pl[d == 0x10B8];
                pad.held = (uint16_t)gw(p->pad_addr); pad.now = (uint16_t)gw(p->pad_addr + 2); pad.pressed = (uint16_t)gw(p->pad_addr + 4);
                if (p->pad_addr != 0x243E && p->pad_addr != 0x2444) unported_hook = 5;
            } else {
                e = world_enemy(&w, (uint16_t)d);
                if (!e) { fprintf(stderr, "frame %u: %04x is not an enemy slot\n", frame, d); return 2; }
                /* the pad records as the players read them this frame (enemies read a target's pad) */
                for (i = 0; i < 2; i++) {
                    PlayerObj *q = &objs.pl[i];
                    if (q->pad_addr != 0x243E && q->pad_addr != 0x2444) continue;
                    q->pad_last.held = (uint16_t)gw(q->pad_addr); q->pad_last.now = (uint16_t)gw(q->pad_addr + 2);
                    q->pad_last.pressed = (uint16_t)gw(q->pad_addr + 4);
                }
            }
            if (sys_entry(entry)) {
                /* ran above */
            } else if (entry == 0x81896D || entry == 0x829BD7 || entry == 0x82D4BE || entry == 0x819BB1 || entry == 0x82DF5D) {
                HitInfo h;
                uint16_t src = pl ? p->hit_by : e->hit_by;
                if (!in_area(entry_a) || !in_area(src)) {
                    unported++; by_unported[st][sb]++;
                    bd_add(cur_desc, pre[0x05], pre[0x06], "outside the area", frame);
                    continue;
                }
                hit_info(&h, entry_a, src);
                if (pl) player_was_hit(p, &w, &h);
                else if (entry == 0x81896D) thug_was_hit(e, &w, &h);   /* also reached from other types' handlers */
                else obj_was_hit(&w, e->base, &h);
            } else if (entry == 0x82D714) {
                item_picked(e, &w);
            } else if (pl) {
                player_update(p, &w, &pad);
            } else {
                enemy_update(e, &w);
            }

            if (react_unported || glue_unported || player_unported || level_unported || pw.unported || unported_hook) {
                char why[64];
                int k;
                unported++; by_unported[st][sb]++;
                desc_count(cur_desc, 2);
                snprintf(why, sizeof why, "%s:%d", player_unported ? "player.c" : react_unported ? "react.c" : glue_unported ? "glue.c" : level_unported ? "level.c" : pw.unported ? "physics" : "hook",
                         player_unported ? player_unported : react_unported ? react_unported : glue_unported ? glue_unported : level_unported ? level_unported : pw.unported ? pw.unported : unported_hook);
                for (k = 0; k < n_why && strcmp(whys[k], why); k++) ;
                if (k == n_why && n_why < 64) { strcpy(whys[n_why], why); why_count[n_why++] = 0; }
                if (k < 64) why_count[k]++;
                bd_add(cur_desc, pre[0x05], pre[0x06], why, frame);
                continue;
            }
#define BAD(...) do { bad = 1; if (ml < (int)sizeof msg - 200) ml += snprintf(msg + ml, sizeof msg - ml, __VA_ARGS__); } while (0)
            msg[0] = 0;
            if (objects_compare(&objs, area, gp + ao, msg, (int)sizeof msg, unmapped)) { bad = 1; ml = (int)strlen(msg); }
            /* a later spawn ($80:F35F) reuses the same scratch globals */
            for (i = bg_at; bg_copies && i < n_got; i++) if (got[i].pc == 0x80F35F) bg_copies = 0;
            if (cells_written || scrolled) bg_copies = 0;
            if (xy_set) {
                unsigned sx = (unsigned)(gp[gofs(0x201F)] | (gp[gofs(0x2020)] << 8)), sy = (unsigned)(gp[gofs(0x2021)] | (gp[gofs(0x2022)] << 8));
                if (bg_copies) { bg_last.src_x = xy_x; bg_last.src_y = xy_y; }
                else if (sx != xy_x || sy != xy_y) BAD("    $201F/$2021 C %04x,%04x  FF2 %04x,%04x\n", xy_x, xy_y, sx, sy);
            }
            if (bg_copies) {
                unsigned v[7];
                v[0] = (unsigned)(gp[gofs(0x201F)] | (gp[gofs(0x2020)] << 8)); v[1] = (unsigned)(gp[gofs(0x2021)] | (gp[gofs(0x2022)] << 8));
                v[2] = (unsigned)(gp[gofs(0x2023)] | (gp[gofs(0x2024)] << 8)); v[3] = (unsigned)(gp[gofs(0x2025)] | (gp[gofs(0x2026)] << 8));
                unsigned rows = bg_last.rows;
                v[4] = gp[gofs(0x2027)]; v[5] = gp[gofs(0x2028)]; v[6] = gp[gofs(0x2029)];
                /* with "keep" $80:A340 counts $2028 down to 0 writing the stage
                 * map, unless the destination's map block ($AB67) is $FFFF */
                if (bg_last.keep) {
                    unsigned y = (unsigned)(((((bg_last.dst_y >> 8) << 5) & 0xFF) | (bg_last.dst_x >> 8)) << 1) & 0xFF;
                    if (gw(0xAB67 + y) != 0xFFFF) rows = 0;
                }
                /* the director's loop ($80:C2BE) draws its objects after the copy: $82:E2B0
                 * leaves the last drawn object's +0E in $201F. Its draw list: the live
                 * objects' +27 links from the one no other points to (sorted by $82:E2B0),
                 * an object with +34 bit 7 not drawn */
                if (entry_pc == 0x80C2BE && (v[0] & 0xFF00) == (bg_last.src_x & 0xFF00)) {
                    unsigned live[14], n = 0, head = 0, heads = 0, last = 0, at, steps = 0;
                    int k, j;
                    for (k = 0; k < 14; k++) if (gp[ao + 0x170 + k * 0xB7] & 0x80) live[n++] = 0x1170u + (unsigned)k * 0xB7u;
                    for (k = 0; k < (int)n; k++) {
                        int pointed = 0;
                        for (j = 0; j < (int)n; j++) {
                            const unsigned char *o = gp + ao + (live[j] - AREA_BASE);
                            if ((unsigned)(o[0x27] | (o[0x28] << 8)) == live[k]) pointed = 1;
                        }
                        if (!pointed) { head = live[k]; heads++; }
                    }
                    for (at = heads == 1 ? head : 0; at && steps < n; steps++) {
                        const unsigned char *o = gp + ao + (at - AREA_BASE);
                        if (at < 0x1170 || at >= AREA_BASE + AREA_LEN) break;
                        if (!(o[0x34] & 0x80)) last = at;
                        at = (unsigned)(o[0x27] | (o[0x28] << 8));
                    }
                    if (last && !at && steps == n && gp[ao + (last - AREA_BASE) + 0x0E] == (v[0] & 0xFF)) v[0] = bg_last.src_x;
                }
                if (v[0] != bg_last.src_x || v[1] != bg_last.src_y || v[2] != bg_last.dst_x || v[3] != bg_last.dst_y ||
                    v[4] != bg_last.width || v[5] != rows || v[6] != bg_last.keep)
                    BAD("    block copy C %04x,%04x -> %04x,%04x %ux%u %u  FF2 %04x,%04x -> %04x,%04x %ux%u %u\n",
                        bg_last.src_x, bg_last.src_y, bg_last.dst_x, bg_last.dst_y, bg_last.width, bg_last.rows, bg_last.keep,
                        v[0], v[1], v[2], v[3], v[4], v[5], v[6]);
            }
            if (sys_entry(entry)) {
                if (entry == 0x82C923 && time_out) BAD("    stage time ran out in C only\n");
                if (w.level_default != gp[gofs(0xADD8)]) BAD("    $ADD8 C %02x  FF2 %02x\n", w.level_default, gp[gofs(0xADD8)]);
                for (i = 0; i < 2; i++) {
                    int k;
                    /* +A2-+A9 (lives, score) are the players' own fields at an area change */
                    for (k = 0; k < (area_entry(entry) ? 8 : 16); k++)
                        if (w.player[i].occ[k] != gp[ao + i * 0xB8 + 0x9A + k])
                            BAD("    player %d +%02X C %02x  FF2 %02x\n", i + 1, 0x9A + k, w.player[i].occ[k], gp[ao + i * 0xB8 + 0x9A + k]);
                }
                for (i = 0; i < NLV; i++) {
                    int o = gofs(lv_fields[i].offset);
                    unsigned want_v;
                    if (o < 0) continue;
                    want_v = lv_fields[i].size == 1 ? gp[o] : (unsigned)(gp[o] | (gp[o + 1] << 8));
                    if (lv_get(&w.lv, &lv_fields[i]) != want_v)
                        BAD("    level %-12s $%04x C %04x  FF2 %04x\n", lv_fields[i].name, lv_fields[i].offset, lv_get(&w.lv, &lv_fields[i]), want_v);
                }
                /* the scratch words the level script, the level init and the
                 * setup leave: $201F-$2020 (the section end source, op $81's
                 * camera x, a spawn's x, the setup's graphics key), $2023 and
                 * $2027 (op $81's camera y and VRAM page, a spawn's depth and type).
                 * A spawned object's init ($80:F35F, descriptor +00) writes them
                 * too; calls with a spawn are counted apart. */
                int spawned = 0;
                for (i = 0; i < n_want && i < 64; i++) if (want[i].pc == 0x80F35F) spawned = 1;
                if (spawned && (entry == 0x82967D || entry == 0x8295EF)) scratch_spawn++;
                else if (entry == 0x82967D || entry == 0x8295EF || entry == 0x80DA77) {
                    static const unsigned sa[3] = { 0x201F, 0x2023, 0x2027 };
                    unsigned sv[3];
                    int k;
                    sv[0] = (unsigned)(w.scratch_201f | (w.scratch_2020 << 8)); sv[1] = w.scratch_2023; sv[2] = w.scratch_2027;
                    for (k = 0; k < (entry == 0x80DA77 ? 1 : 3); k++) {
                        int o = gofs(sa[k]), o2 = gofs(sa[k] + 1);
                        if (o < 0 || o2 < 0) continue;
                        if (sv[k] != (unsigned)(gp[o] | (gp[o2] << 8))) BAD("    scratch $%04X C %04x  FF2 %02x%02x\n", sa[k], sv[k], gp[o2], gp[o]);
                    }
                }
                if (w.cam_x != (unsigned)(gp[gofs(0xAB3D)] | (gp[gofs(0xAB3D) + 1] << 8))) BAD("    camera x $AB3D C %04x\n", w.cam_x);
                if (w.cam_y != (unsigned)(gp[gofs(0xAB41)] | (gp[gofs(0xAB41) + 1] << 8))) BAD("    camera y $AB41 C %04x\n", w.cam_y);
                if (w.enemies_active != gp[gofs(0xD73A)]) BAD("    $D73A C %02x  FF2 %02x\n", w.enemies_active, gp[gofs(0xD73A)]);
                if (w.spawn_next != (unsigned)(gp[gofs(0xD737)] | (gp[gofs(0xD737) + 1] << 8))) BAD("    $D737 C %04x\n", w.spawn_next);
            }
            pal_bad = 0;
            if (gofs(0x203E) >= 0 && gofs(0x223D) >= 0) {
                /* the palette buffer's background half (colours $00-$7F), where recorded; the
                 * sprite half is the sprite palette cache's (the platform's, as the sprites) */
                for (i = 0; i < 128; i++) {
                    int o = gofs(0x203Eu + 2u * (unsigned)i);
                    unsigned fv = (unsigned)(gp[o] | (gp[o + 1] << 8));
                    if (ff2_pal[i] != fv) { BAD("    palette colour %02x ($%04X) C %04x  FF2 %04x\n", i, 0x203E + 2 * i, ff2_pal[i], fv); pal_bad = 1; break; }
                }
                pal_checked++;
            }
            if (entry == 0x80C2BE && spr_pal_written) {
                /* $80:8159's sprite palette (not recorded): against a dump taken after this frame */
                static unsigned char dm[131072];
                unsigned k;
                for (k = 0; k < (unsigned)n_wram && wram_frames[k] != (int)frame; k++) ;
                if (k < (unsigned)n_wram) {
                    read_dump((int)frame, dm);
                    spr_pal_checks++;
                    for (i = 0; i < 16; i++)
                        if (ff2_spr_pal[i] != (unsigned)(dm[0x25BD + 2 * i] | (dm[0x25BE + 2 * i] << 8))) {
                            BAD("    sprite palette colour %d ($%04X) C %04x  FF2 %04x (dump)\n", i, 0x25BD + 2 * i, ff2_spr_pal[i],
                                dm[0x25BD + 2 * i] | (dm[0x25BE + 2 * i] << 8));
                            break;
                        }
                }
            }
            if (entry == 0x80C2BE && gofs(0x244A) >= 0 && w.brightness != gp[gofs(0x244A)])
                BAD("    brightness $244A C %02x  FF2 %02x\n", w.brightness, gp[gofs(0x244A)]);
            if (entry == 0x80C2BE) {
                static const unsigned bw[4] = { 0x203A, 0x203C, 0xAB3D, 0xAB41 };
                unsigned cv[4];
                int k;
                cv[0] = w.bg3_x; cv[1] = w.bg3_y; cv[2] = w.cam_x; cv[3] = w.cam_y;
                for (k = 0; k < 4; k++) {
                    int o = gofs(bw[k]);
                    if (o >= 0 && cv[k] != (unsigned)(gp[o] | (gp[o + 1] << 8))) BAD("    $%04X C %04x  FF2 %02x%02x\n", bw[k], cv[k], gp[o + 1], gp[o]);
                }
            }
            if (area_entry(entry) || entry == 0x80C2BE) {
                /* the world fields an area change (or the ending) sets */
                static const struct { unsigned addr; int size; size_t off; } wf[] = {
                    { 0xADC6, 1, offsetof(World, adc6) }, { 0xADCB, 1, offsetof(World, no_effects) },
                    { 0xD60D, 1, offsetof(World, cutscene) }, { 0xADDE, 1, offsetof(World, overlay_pal) },
                    { 0xADC8, 1, offsetof(World, tick_a) }, { 0xAB4F, 1, offsetof(World, section) },
                    { 0xD73F, 1, offsetof(World, no_getup) }, { 0xD73B, 1, offsetof(World, enemies_b) },
                    { 0xAD9C, 1, offsetof(World, no_friendly_fire) }, { 0xD623, 1, offsetof(World, wall_kick_any) },
                    { 0x2030, 2, offsetof(World, draw_reset) }, { 0xD73D, 2, offsetof(World, boss) },
                };
                for (i = 0; i < (int)(sizeof wf / sizeof wf[0]); i++) {
                    int o = gofs(wf[i].addr);
                    unsigned cv, fv;
                    if (o < 0) continue;
                    cv = wf[i].size == 1 ? *((uint8_t *)&w + wf[i].off) : *(uint16_t *)((char *)&w + wf[i].off);
                    fv = wf[i].size == 1 ? gp[o] : (unsigned)(gp[o] | (gp[o + 1] << 8));
                    if (cv != fv) BAD("    $%04X C %04x  FF2 %04x\n", wf[i].addr, cv, fv);
                }
                if (entry == 0x80DB6D) {
                    for (i = 0; i < 256; i++) {
                        int o = gofs(0xD62D + (unsigned)i), q = gofs(0xAB67 + 2u * (unsigned)i);
                        if (o >= 0 && maps.blocks[i] != gp[o]) { BAD("    block $%04X C %02x  FF2 %02x\n", 0xD62D + i, maps.blocks[i], gp[o]); break; }
                        if (q >= 0 && maps.pages[i] != (unsigned)(gp[q] | (gp[q + 1] << 8))) { BAD("    page $%04X C %04x\n", 0xAB67 + 2 * i, maps.pages[i]); break; }
                    }
                }
            }
            if (!sys_entry(entry) && !pl) {
                /* the bonus stage's globals; for the car also the level flow it drives */
                for (i = 0; i < NLV; i++) {
                    int o = gofs(lv_fields[i].offset), o2 = gofs(lv_fields[i].offset + lv_fields[i].size - 1);
                    unsigned want_v;
                    if (o < 0 || o2 < 0) continue;
                    if (!level_object(cur_desc) && !scenery6_level(cur_desc) && (lv_fields[i].offset < 0xD8CF || lv_fields[i].offset > 0xD8EE)) continue;
                    want_v = lv_fields[i].size == 1 ? gp[o] : (unsigned)(gp[o] | (gp[o + 1] << 8));
                    if (lv_get(&w.lv, &lv_fields[i]) != want_v)
                        BAD("    level %-12s $%04x C %04x  FF2 %04x\n", lv_fields[i].name, lv_fields[i].offset, lv_get(&w.lv, &lv_fields[i]), want_v);
                }
                if (cur_desc == 0xE08D && gofs(0xD60D) >= 0 && w.cutscene != gp[gofs(0xD60D)]) BAD("    $D60D C %02x  FF2 %02x\n", w.cutscene, gp[gofs(0xD60D)]);
                if (cur_desc == 0xE08D && gofs(0xADCB) >= 0 && w.no_effects != gp[gofs(0xADCB)]) BAD("    $ADCB C %02x  FF2 %02x\n", w.no_effects, gp[gofs(0xADCB)]);
            }
            if (cur_desc == BANDS6_DESC && !(post[0] & 0x40)) {
                /* the HDMA table words are not recorded: on a frame with a dump (taken after
                 * the frame) this frame's pair is compared with the dump's */
                static unsigned char dm[131072];
                unsigned y = (w.tick_a & 1) * 4u, k;
                for (k = 0; k < (unsigned)n_wram && wram_frames[k] != (int)frame; k++) ;
                if (k < (unsigned)n_wram) {
                    unsigned c0 = y ? water_lines.line[y / 2] : w.lv.wobble_y, c1 = water_lines.line[1 + y / 2];
                    read_dump((int)frame, dm);
                    hdma_dump_checks++;
                    if (c0 != (unsigned)(dm[0xDC6F + y] | (dm[0xDC70 + y] << 8)) || c1 != (unsigned)(dm[0xDC71 + y] | (dm[0xDC72 + y] << 8)))
                        BAD("    HDMA words $%04X C %04x %04x  FF2 %04x %04x (dump)\n", 0xDC6F + y, c0, c1,
                            dm[0xDC6F + y] | (dm[0xDC70 + y] << 8), dm[0xDC71 + y] | (dm[0xDC72 + y] << 8));
                }
            }
            for (i = 1; i < 9; i++) {                             /* the water's offsets $DC71-$DC7D, $DC7F */
                int o = gofs(0xDC6F + 2u * (unsigned)i), o2 = gofs(0xDC70 + 2u * (unsigned)i);
                unsigned cv = i < 8 ? water_lines.line[i] : water_lines.dc7f;
                if (o >= 0 && o2 >= 0 && cv != (unsigned)(gp[o] | (gp[o2] << 8)))
                    BAD("    $%04X C %04x  FF2 %02x%02x\n", 0xDC6F + 2 * i, cv, gp[o2], gp[o]);
            }
            if (gofs(0x203A) >= 0 && gofs(0x203D) >= 0) {
                unsigned bx = gp[gofs(0x203A)] | (gp[gofs(0x203B)] << 8), by = gp[gofs(0x203C)] | (gp[gofs(0x203D)] << 8);
                if (w.bg3_x != bx || w.bg3_y != by) BAD("    BG3 scroll $203A C %04x,%04x  FF2 %04x,%04x\n", w.bg3_x, w.bg3_y, bx, by);
            }
            if (w.seed != (unsigned)(gp[gofs(0xAB39)] | (gp[gofs(0xAB39) + 1] << 8)))
                BAD("    seed $AB39      C %04x\n", w.seed);
            if (anim_serial != (unsigned)(gp[gofs(0xDC81)] | (gp[gofs(0xDC81) + 1] << 8)))
                BAD("    serial $DC81    C %04x  FF2 %02x%02x\n", anim_serial, gp[gofs(0xDC81) + 1], gp[gofs(0xDC81)]);
            if (pw.blocker != (unsigned)(gp[gofs(0x202D)] | (gp[gofs(0x202D) + 1] << 8)))
                BAD("    $202D           C %04x  FF2 %02x%02x\n", pw.blocker, gp[gofs(0x202D) + 1], gp[gofs(0x202D)]);
            if (pl ? (pw.result & 0xFF) != gp[gofs(0x202B)]
                             : pw.result != (unsigned)(gp[gofs(0x202B)] | (gp[gofs(0x202B) + 1] << 8)))
                BAD("    $202B           C %04x  FF2 %02x%02x\n", pw.result, gp[gofs(0x202B) + 1], gp[gofs(0x202B)]);
            if (pw.push_x != (unsigned)(gp[gofs(0x2021)] | (gp[gofs(0x2021) + 1] << 8))) scratch_differs++;
            if (!pl && w.scratch_201f != gp[gofs(0x201F)] && n_want && want[n_want - 1].pc == 0x82D021)
                BAD("    $201F           C %02x  FF2 %02x\n", w.scratch_201f, gp[gofs(0x201F)]);
            for (i = 0; i < n_gfx_allocs && i < 16; i++) {
                char why[160];
                int r = gfx_key_check(frame, &gfx_allocs[i], why, (int)sizeof why);
                if (r < 0) { gfx_no_dump++; continue; }
                gfx_checked++;
                if (r) { gfx_differ++; BAD("%s", why); }
            }
            if (n_gfx_allocs > 16) BAD("    graphics sets   C %d allocations in one call (16 checked)\n", n_gfx_allocs);
            if (n_got != n_want) BAD("    engine calls    C %d  FF2 %d\n", n_got, n_want);
            for (i = 0; i < n_got && i < n_want && i < 64; i++) {
                const Call *c = &got[i], *r = &want[i];
                if (c->pc != r->pc) { BAD("    call %d         C %s  FF2 %s (%06x)\n", i, call_name(c->pc), call_name(r->pc), r->pc); break; }
                if ((c->args & ARG_A) && (c->a & 0xFF) != (r->a & 0xFF)) BAD("    %s A  C %02x  FF2 %02x\n", call_name(c->pc), c->a & 0xFF, r->a & 0xFF);
                if ((c->args & ARG_D) && c->d != r->d) BAD("    %s D  C %04x  FF2 %04x\n", call_name(c->pc), c->d, r->d);
                if ((c->args & ARG_X) && (c->x & 0xFF) != (r->x & 0xFF)) BAD("    %s X  C %02x  FF2 %02x\n", call_name(c->pc), c->x & 0xFF, r->x & 0xFF);
            }
            if (bad && !next_dump) {
                /* an input, not a result: try the collision map of the next dump */
                int was = loaded_dump, nx;
                if (load_wram_for(frame, 1) >= 0 && (nx = loaded_dump) != was && (maps_differ(was, nx) || pal_bad)) {
                    next_dump = 1; by_calls[st][sb]--;
                    goto retry;
                }
            }
            if (!bad && next_dump) map_later++;
            if (bad) {
                by_bad[st][sb]++;
                desc_count(cur_desc, 1);
                bd_add(cur_desc, pre[0x05], pre[0x06], "differs", frame);
                if (printed++ < max_print)
                    printf("frame %u slot %04x  before: state %u sub %u step %u\n%s", frame, d, pre[5], pre[6], pre[7], msg);
            } else {
                match++;
                desc_count(cur_desc, 0);
            }
        }
    }
    fclose(f);
    printf("\n%ld calls: %ld compared, %ld match (%.2f%%), %ld reached a path not ported yet\n",
           calls, calls - unported, match, calls - unported ? 100.0 * match / (calls - unported) : 0.0, unported);
    printf("%d compared calls leave other values in the scratch word $2021 (not compared)\n", scratch_differs);
    if (scratch_spawn) printf("%ld compared calls spawn an object, whose init also writes $201F-$2027 (scratch not compared)\n", scratch_spawn);
    if (gfx_checked || gfx_no_dump)
        printf("%ld graphics-set keys checked against FF2's set table ($A722), %ld differ, %ld without a dump\n", gfx_checked, gfx_differ, gfx_no_dump);
    if (pal_checked) printf("%ld calls compared the palette buffer ($203E); %ld the sprite palette ($25BD) against a dump\n", pal_checked, spr_pal_checks);
    if (hdma_dump_checks) printf("%ld type $30 calls checked against a dump's HDMA words\n", hdma_dump_checks);
    if (map_later) printf("%ld calls match on the next dump's collision map (it changed between the two dumps)\n", map_later);
    printf("state/sub before the call (FF2 numbers / 2): calls (mismatched, not ported)\n");
    for (i = 0; i < 32; i++) {
        int s;
        for (s = 0; s < 64; s++)
            if (by_calls[i][s] && (by_bad[i][s] || by_unported[i][s]))
                printf("  state %2d sub %2d: %6ld (%ld, %ld)\n", i, s, by_calls[i][s], by_bad[i][s], by_unported[i][s]);
    }
    for (i = 0; i < n_why; i++) printf("  not ported: %-16s %ld calls\n", whys[i], why_count[i]);
    if (skipped_players) printf("  %ld player calls left out (see above)\n", skipped_players);
    for (i = 0; i < n_descs; i++)
        printf("  type descriptor %04x: %6ld match, %5ld differ, %5ld not ported\n",
               descs[i].desc, descs[i].n[0], descs[i].n[1], descs[i].n[2]);
    qsort(bd, (size_t)n_bd, sizeof bd[0], bd_cmp);
    for (i = 0; i < n_bd; i++)
        printf("  by type: descriptor %04x state $%02x sub $%02x  %-18s %6ld calls, first frame %u\n",
               bd[i].desc, bd[i].st, bd[i].sb, bd[i].why, bd[i].n, bd[i].first);
    for (i = 0; i < 0xC0; i++) {
        int k;
        for (k = 0; k < 2; k++)
            if (unmapped[k][i]) printf("  %s slot byte +%02x changed in %ld compared calls but no field covers it\n",
                                       objects_unmapped_name(k), i, unmapped[k][i]);
    }
    return match == calls - unported ? 0 : 3;
}
