/*
 * Milestone 5 sound driver for the CPS-1 sound board: Z80 at 3.579545 MHz, YM2151 at
 * $F000 (address) / $F001 (data, status on read), OKI MSM6295 at $F002, sound latch at $F008.
 *
 * Timing: YM2151 timer A, polled (no interrupts), period 64 * (1024 - 131) / 3579545 s
 * = 15.966 ms: the SNES driver's step is nominally 16 ms, but FF2's songs measure 0.23% faster
 * (8 beats in 2.554 s instead of 2.560 s at tempo 614), and 131 matches that within 0.02%. The timer's status flag is only set with its IRQ enable bit on ($14 = $15); the
 * Z80 keeps interrupts disabled, so the asserted IRQ line is ignored until the flag reset.
 * Init also sets the board latches: $F004 = $00 (Z80 bank 0), $F006 = 1 (OKI pin 7 high:
 * 1 MHz / 132 = 7575.76 Hz, the rate the kit is encoded for). Each period adds the song tempo to an 8.8 accumulator; its integer part is
 * the number of sequence ticks to run (48 ticks a quarter note).
 *
 * Streams (one per hardware channel) are byte codes built by tools/m5/arrange.py:
 *   $00-$5F  FM: note, semitone above C#0 (MIDI note - 13), then length and gate
 *            (gate 0 = no key-off)
 *            OKI: phrase number, then length
 *   $80 len          rest
 *   $81 n            patch (FM)
 *   $82 a            attenuation: FM total-level add on carriers, OKI 0-8 (datasheet range)
 *   $83 hi lo        tempo
 *   $84 f            slur: 1 = next notes change pitch without a new key-on
 *   $85 d            detune, 1/64 semitone units (0-63)
 *   $86              loop point
 *   $87              jump to the loop point
 *   $88              end of stream
 *   $89 v            PMS/AMS (register $38 + channel)
 *   $8A reg val      raw YM2151 register write
 *   $8B len          wait (the key stays on; a pending gate still keys off)
 *   $8C s            portamento: glide to each new note at s/64 semitone per update (0 = off)
 *   $8D lo hi n r    call: run n events from address hi:lo, r times, then continue after the
 *                    call; a call counts as one event of the run that holds it; up to
 *                    M5_CALL_DEPTH nested (tools/m5/streampack.py)
 * Lengths: one byte below $80, else ((b & $7F) << 8) | next byte.
 *
 * Latch commands. The latch is polled all the time the driver waits for its timer, after each
 * channel of an update and at every register write; a value is taken when it differs from the
 * last one read (the first read at init is
 * the baseline) and queued, and the queue is run at the next update. The sender (the 68000,
 * game/sandbox/sound.c) writes at most one value a frame and $FF in the frame after each
 * command, the pattern Final Fight's 68000 uses (docs/m5_sound.md), so equal commands in a
 * row are seen. Commands:
 *   $FF        none
 *   $00        stop music and effects
 *   $01-$3F    play song table entry (command - 1)
 *   $80-$EF    effect (command - $80, FF2's effect number), from the effect table
 *   $F0        stop music and effects (as $00);  $F1  stop the effects (the music plays on, and
 *              takes back the channels they held);  $F2  music off;  $F6  music fade-out
 *              (about 2 s);  other $F3-$FE: none. ($F0-$F2 as FF2's SPC700 driver's commands,
 *              docs/m5_sound.md.)
 * M5_AUTOPLAY plays entry 0 at power-on.
 *
 * Table at M5_TABLE (tools/m5/rompack.py): the number of songs, then 3 bytes a song: area
 * (0 or 1: ROM bank in the $8000-$BFFF window, 2: fixed ROM below $8000) and the address of
 * its M5Song. At M5_TABLE + $C0: the effect table's address and its number of entries. The
 * bank latch is written $00 or $FF (bank 0 or 1), so whichever data bit the board's latch
 * takes, it selects the bank. Effects sit in the fixed area (any bank may be selected).
 *
 * Effects (6 bytes each): kind (0 none, 1 FM, 2 OKI, 3 OKI looped), priority (FF2's effect
 * list byte, higher wins), then for OKI: phrase, length in updates (16-bit), attenuation (0-8);
 * a looped OKI effect's length is its loop period: the phrase starts again every period, and
 * the channel stays held until $F0 / $F1 / $F2 or an effect of higher priority replaces it
 * (FF2's looping effect, 68, plays until the effects are stopped; only effects 66 and 69, both
 * of higher priority, share its SNES voice); for FM: the address of an M5Song of one or two
 * FM streams.
 * OKI effects take OKI channel 3, else 2, else 1 (channel 0 stays with the drums); with all
 * three held, the oldest effect of equal or lower priority is replaced, else the new one is
 * dropped. An effect whose phrase is still playing starts again on that channel: FF2's effect
 * plays on the SNES voices its own data names, so a second call cuts the first (the story's
 * four thunders, 24-48 frames apart, are one thunder restarted, not three at once). A held channel's music hits are skipped until the effect's length has run.
 * FM effects play on FM channel 7 (first stream), 6 (second) and 5 (third: effect 12's main
 * layer doubled in phase, sfxtable.FX_DOUBLE), each stream on the first free slot, else on the
 * oldest of equal or lower priority; the music on a held channel runs on silently and its patch
 * is written again at its first key-on after the effect.
 */
#include <stdint.h>
#include "song.h"

#define M5_TIMER_A 131
/* status polls after an OKI stop, about 8 us each: 40 cover about 2.5 periods of the
   7575.76 Hz sample clock */
#define M5_OKI_STOP_POLL 40
#define M5_CMD_SONG_LAST 0x3F
#define M5_CMD_FX 0x80
#define M5_CMD_FX_LAST 0xEF
#define M5_CMD_ALL_OFF 0xF0
#define M5_CMD_FX_OFF 0xF1
#define M5_CMD_MUSIC_OFF 0xF2
#define M5_CMD_FADE 0xF6
#define M5_CALL_DEPTH 4
#define M5_AREA_FIXED 2
#define M5_FX_SLOTS 3
#define M5_NCH (M5_MAX_CHANS + M5_FX_SLOTS)
#define M5_QUEUE 16
#define M5_FX_NONE 0
#define M5_FX_FM 1
#define M5_FX_OKI 2
#define M5_FX_OKI_LOOP 3
/* fade: one attenuation step (0.75 dB FM, a quarter of an OKI step) every 4 updates, 32 steps */
#define M5_FADE_RATE 4
#define M5_FADE_STEPS 32

volatile __at(0xF000) uint8_t YM_ADR;
volatile __at(0xF001) uint8_t YM_DAT;
volatile __at(0xF002) uint8_t OKI;
volatile __at(0xF004) uint8_t BANK;
volatile __at(0xF006) uint8_t OKI_PIN7;
volatile __at(0xF008) uint8_t LATCH1;

#define T_OFF 0
#define T_FM  1
#define T_OKI 2

typedef struct {
    const uint8_t *start;
    const uint8_t *ret;
    uint8_t n;
    uint8_t left;
    uint8_t reps;
} Frame;

typedef struct {
    const uint8_t *pc;
    const uint8_t *loop;
    const uint8_t (*pt)[27];
    int16_t wait;
    int16_t gate;
    uint8_t type;
    uint8_t hw;
    uint8_t grp;          /* 0 music, 1 + slot for an FM effect: its tempo */
    uint8_t patch;
    uint8_t att;
    uint8_t slur;
    uint8_t keyed;
    uint8_t det;
    uint8_t porta;
    uint8_t dirty;        /* music on a channel an effect held: write the patch again */
    uint16_t pitch;
    uint16_t target;
    uint8_t sp;
    Frame stk[M5_CALL_DEPTH];
} Chan;

/* YM2151 key code of each semitone from C#0: octave << 4 | note code */
static const uint8_t kctab[96] = {
#define KC_OCT(o) (o << 4) | 0, (o << 4) | 1, (o << 4) | 2, (o << 4) | 4, (o << 4) | 5, (o << 4) | 6, \
                  (o << 4) | 8, (o << 4) | 9, (o << 4) | 10, (o << 4) | 12, (o << 4) | 13, (o << 4) | 14
    KC_OCT(0), KC_OCT(1), KC_OCT(2), KC_OCT(3), KC_OCT(4), KC_OCT(5), KC_OCT(6), KC_OCT(7)
};

static Chan chans[M5_NCH];
static uint8_t nchans;
static uint16_t tempo[1 + M5_FX_SLOTS];
static uint16_t acc[1 + M5_FX_SLOTS];
static uint8_t fm_held;              /* FM channels an effect holds */
static uint8_t oki_held;             /* OKI channels an effect holds */
static uint16_t ofx_left[4];
static uint8_t ofx_prio[4];
static uint16_t ofx_age[4];
static uint16_t ofx_loop[4];
static uint8_t ofx_phrase[4];
static uint8_t ofx_att[4];
static uint8_t ffx_on[M5_FX_SLOTS];
static uint8_t ffx_prio[M5_FX_SLOTS];
static uint16_t ffx_age[M5_FX_SLOTS];
static uint16_t fx_clock;
static uint8_t fade;                 /* music attenuation steps while fading */
static uint8_t fade_div;
static uint8_t cq[M5_QUEUE];
static uint8_t cq_head, cq_tail;
static uint8_t latch_last;

static void poll(void)
{
    uint8_t v = LATCH1;
    if (v != latch_last) {
        latch_last = v;
        if (v != 0xFF) {
            uint8_t n = (cq_head + 1) & (M5_QUEUE - 1);
            if (n != cq_tail) {
                cq[cq_head] = v;
                cq_head = n;
            }
        }
    }
}

/* every register write also looks at the latch (a read and a compare; the queue only when it
   changed): the longest stretches without a latch read were runs of writes (a song start's
   patches: 39 ms in MAME, docs/m5_sound.md), longer than the one frame a command stays */
static void ym(uint8_t reg, uint8_t val)
{
    while (YM_DAT & 0x80)
        ;
    YM_ADR = reg;
    YM_DAT = val;
    if (LATCH1 != latch_last)
        poll();
}

/* the channel may write the chip: effects always, music unless an effect holds its channel
   (a skipped write marks the patch for rewriting) */
static uint8_t live(Chan *c)
{
    if (c->grp || !(fm_held & (1 << c->hw)))
        return 1;
    c->dirty = 1;
    return 0;
}

static void fm_tl(Chan *c)
{
    const uint8_t *p = c->pt[c->patch];
    uint8_t mask = p[1];
    uint8_t op, tl;
    if (!live(c))
        return;
    for (op = 0; op < 4; op++) {
        tl = p[2 + 4 + op];
        if (mask & (1 << op)) {
            uint16_t t = (uint16_t)tl + c->att + (c->grp ? 0 : fade);
            tl = t > 127 ? 127 : (uint8_t)t;
        }
        ym(0x60 + (op << 3) + c->hw, tl);
    }
}

static void fm_patch(Chan *c)
{
    const uint8_t *p = c->pt[c->patch];
    uint8_t r, op;
    const uint8_t *q = p + 2;
    if (!live(c))
        return;
    for (r = 0; r < 6; r++) {
        for (op = 0; op < 4; op++) {
            if (r != 1)
                ym(0x40 + (r << 5) + (op << 3) + c->hw, *q);
            q++;
        }
    }
    ym(0x20 + c->hw, 0xC0 | p[0]);
    ym(0x38 + c->hw, p[26]);
    c->dirty = 0;
    fm_tl(c);
}

static uint16_t rdlen(Chan *c)
{
    uint8_t b = *c->pc++;
    if (b & 0x80)
        return ((uint16_t)(b & 0x7F) << 8) | *c->pc++;
    return b;
}

static void fm_pitch(Chan *c)
{
    uint16_t p = c->pitch + c->det;
    uint8_t n = (uint8_t)(p >> 6);
    if (!live(c))
        return;
    if (n > 95)
        n = 95;
    ym(0x30 + c->hw, (uint8_t)(p << 2));
    ym(0x28 + c->hw, kctab[n]);
}

static void key_off(Chan *c)
{
    if (c->type == T_FM && live(c))
        ym(0x08, c->hw);
    c->keyed = 0;
}

static void oki_start(uint8_t ch, uint8_t phrase, uint8_t att)
{
    uint8_t m = (uint8_t)(1 << ch);
    uint8_t n = M5_OKI_STOP_POLL;
    OKI = (uint8_t)(m << 3);
    /* the MSM6295 ignores a start on a busy channel: wait (bounded) until the status
       register shows the stop taken */
    while ((OKI & m) && --n)
        ;
    OKI = 0x80 | phrase;
    OKI = (uint8_t)(m << 4) | att;
}

/* one event of the innermost call has run: count it, repeat or return (a finished call
   counts as one event of its caller) */
static void call_step(Chan *c)
{
    while (c->sp) {
        Frame *f = &c->stk[c->sp - 1];
        if (--f->left)
            return;
        if (--f->reps) {
            f->left = f->n;
            c->pc = f->start;
            return;
        }
        c->pc = f->ret;
        c->sp--;
    }
}

static void events(Chan *c)
{
    uint8_t b;
    while (c->wait <= 0) {
        b = *c->pc++;
        if (b < 0x80) {
            if (c->type == T_FM) {
                uint16_t len = rdlen(c);
                uint16_t g = rdlen(c);
                c->target = (uint16_t)b << 6;
                if (!c->porta || c->pitch == 0xFFFF)
                    c->pitch = c->target;
                if (c->slur && c->keyed) {
                    fm_pitch(c);
                } else {
                    if (c->dirty && !(fm_held & (1 << c->hw)))
                        fm_patch(c);
                    if (live(c)) {
                        ym(0x08, c->hw);
                        fm_pitch(c);
                        ym(0x08, 0x78 | c->hw);
                    }
                    c->keyed = 1;
                }
                if (g) {
                    c->gate = (int16_t)g + c->wait;
                    if (c->gate <= 0)
                        c->gate = 1;
                } else {
                    c->gate = 0;
                }
                c->wait += (int16_t)len;
            } else {
                if (!(oki_held & (1 << c->hw))) {
                    uint8_t a = c->att + (fade >> 2);
                    oki_start(c->hw, b, a > 8 ? 8 : a);
                }
                c->wait += (int16_t)rdlen(c);
            }
            call_step(c);
            continue;
        }
        switch (b) {
        case 0x80:
            key_off(c);
            c->gate = 0;
            c->wait += (int16_t)rdlen(c);
            break;
        case 0x81:
            c->patch = *c->pc++;
            if (c->type == T_FM)
                fm_patch(c);
            break;
        case 0x82:
            c->att = *c->pc++;
            if (c->type == T_FM)
                fm_tl(c);
            break;
        case 0x83:
            tempo[c->grp] = ((uint16_t)c->pc[0] << 8) | c->pc[1];
            c->pc += 2;
            break;
        case 0x84:
            c->slur = *c->pc++;
            break;
        case 0x85:
            c->det = *c->pc++;
            break;
        case 0x86:
            c->loop = c->pc;
            break;
        case 0x87:
            if (c->loop)
                c->pc = c->loop;
            else
                c->type = T_OFF;
            break;
        case 0x89:
            if (live(c))
                ym(0x38 + c->hw, *c->pc);
            c->pc++;
            break;
        case 0x8A:
            ym(c->pc[0], c->pc[1]);
            c->pc += 2;
            break;
        case 0x8B:
            c->wait += (int16_t)rdlen(c);
            break;
        case 0x8C:
            c->porta = *c->pc++;
            break;
        case 0x8D:
            if (c->sp < M5_CALL_DEPTH) {
                Frame *f = &c->stk[c->sp++];
                f->start = (const uint8_t *)(c->pc[0] | ((uint16_t)c->pc[1] << 8));
                f->n = f->left = c->pc[2];
                f->reps = c->pc[3];
                f->ret = c->pc + 4;
                c->pc = f->start;
                continue;
            }
            key_off(c);
            c->type = T_OFF;
            return;
        default:
            key_off(c);
            c->type = T_OFF;
            return;
        }
        if (c->type == T_OFF)
            return;
        call_step(c);
    }
}

static void chan_init(Chan *c, uint8_t type, uint8_t hw, const uint8_t *pc,
                      const uint8_t (*pt)[27], uint8_t grp)
{
    c->type = type;
    c->hw = hw;
    c->grp = grp;
    c->pc = pc;
    c->pt = pt;
    c->loop = 0;
    c->wait = 0;
    c->gate = 0;
    c->patch = 0;
    c->att = 0;
    c->slur = 0;
    c->keyed = 0;
    c->det = 0;
    c->porta = 0;
    c->dirty = 0;
    c->pitch = 0xFFFF;
    c->target = 0;
    c->sp = 0;
}

/* the music stops; effects play on */
static void music_off(void)
{
    uint8_t i;
    for (i = 0; i < 8; i++) {
        if (fm_held & (1 << i))
            continue;
        ym(0x08, i);
        ym(0xE0 + i, 0x0F);
        ym(0xE8 + i, 0x0F);
        ym(0xF0 + i, 0x0F);
        ym(0xF8 + i, 0x0F);
    }
    OKI = (uint8_t)((0x0F & ~oki_held) << 3);
    for (i = 0; i < M5_MAX_CHANS; i++)
        chans[i].type = T_OFF;
    nchans = 0;
    fade = 0;
}

static void fx_release(uint8_t slot)
{
    uint8_t hw = (uint8_t)(7 - slot);
    uint8_t i;
    Chan *c = &chans[M5_MAX_CHANS + slot];
    ym(0x08, hw);
    c->type = T_OFF;
    ffx_on[slot] = 0;
    fm_held &= (uint8_t)~(1 << hw);
    for (i = 0; i < M5_MAX_CHANS; i++)
        if (chans[i].type == T_FM && chans[i].hw == hw)
            chans[i].dirty = 1;
}

/* every effect stops; the music keeps playing and takes back the channels they held */
static void fx_off(void)
{
    uint8_t i;
    for (i = 0; i < M5_FX_SLOTS; i++)
        if (ffx_on[i])
            fx_release(i);
    for (i = 0; i < 4; i++) {
        ofx_left[i] = 0;
        ofx_loop[i] = 0;
    }
    if (oki_held)
        OKI = (uint8_t)((oki_held & 0x0F) << 3);
    oki_held = 0;
}

/* $F2 also stops a looped effect: FF2 sends $F1 with $F2 at every area change, and the title
   (where FF2 sends $F0) sends $F2 alone, so a loop cannot outlive its area */
static void fx_loops_off(void)
{
    uint8_t i;
    for (i = 1; i < 4; i++) {
        if (ofx_loop[i]) {
            OKI = (uint8_t)((1 << i) << 3);
            ofx_loop[i] = 0;
            ofx_left[i] = 0;
            oki_held &= (uint8_t)~(1 << i);
        }
    }
}

static void silence(void)
{
    fx_off();
    music_off();
}

static void play(uint8_t n)
{
    uint8_t i;
    const uint8_t *r;
    const uint8_t *e;
    const M5Song *s;
    music_off();
    if (n >= M5_TABLE[0])
        return;
    e = M5_TABLE + 1 + 3 * n;
    if (e[0] != M5_AREA_FIXED)
        BANK = e[0] ? 0xFF : 0x00;
    s = (const M5Song *)(e[1] | ((uint16_t)e[2] << 8));
    for (r = s->init; r[0] != 0xFF; r += 2)
        ym(r[0], r[1]);
    nchans = s->nchans;
    for (i = 0; i < nchans; i++)
        chan_init(&chans[i], s->chan[2 * i], s->chan[2 * i + 1], s->ptr[i], s->patches, 0);
    tempo[0] = s->tempo;
    acc[0] = 0;
}

static void fx_oki(const uint8_t *e)
{
    uint8_t ch = 0, k;
    for (k = 3; k >= 1; k--) {
        if (ofx_left[k] && ofx_phrase[k] == e[2]) {
            ch = k;
            break;
        }
    }
    if (!ch) {
        for (k = 3; k >= 1; k--) {
            if (!ofx_left[k]) {
                ch = k;
                break;
            }
        }
    }
    if (!ch) {
        for (k = 1; k <= 3; k++)
            if ((ofx_loop[k] ? ofx_prio[k] < e[1] : ofx_prio[k] <= e[1]) &&
                (!ch || ofx_age[k] < ofx_age[ch]))
                ch = k;
        if (!ch)
            return;
    }
    oki_held |= (uint8_t)(1 << ch);
    ofx_phrase[ch] = e[2];
    ofx_att[ch] = e[5] > 8 ? 8 : e[5];
    oki_start(ch, ofx_phrase[ch], ofx_att[ch]);
    ofx_left[ch] = e[3] | ((uint16_t)e[4] << 8);
    ofx_loop[ch] = e[0] == M5_FX_OKI_LOOP ? ofx_left[ch] : 0;
    ofx_prio[ch] = e[1];
    ofx_age[ch] = ++fx_clock;
}

static void fx_fm(const uint8_t *e)
{
    const M5Song *s = (const M5Song *)(e[2] | ((uint16_t)e[3] << 8));
    uint8_t k, slot, j;
    for (k = 0; k < s->nchans && k < M5_FX_SLOTS; k++) {
        slot = 0xFF;
        for (j = 0; j < M5_FX_SLOTS; j++) {
            if (!ffx_on[j]) {
                slot = j;
                break;
            }
        }
        if (slot == 0xFF) {
            for (j = 0; j < M5_FX_SLOTS; j++)
                if (ffx_prio[j] <= e[1] && (slot == 0xFF || ffx_age[j] < ffx_age[slot]))
                    slot = j;
            if (slot == 0xFF)
                return;
        }
        fm_held |= (uint8_t)(1 << (7 - slot));
        ym(0x08, (uint8_t)(7 - slot));
        chan_init(&chans[M5_MAX_CHANS + slot], T_FM, (uint8_t)(7 - slot), s->ptr[k], s->patches,
                  (uint8_t)(1 + slot));
        tempo[1 + slot] = s->tempo;
        acc[1 + slot] = 0;
        ffx_on[slot] = 1;
        ffx_prio[slot] = e[1];
        ffx_age[slot] = ++fx_clock;
    }
}

static void effect(uint8_t n)
{
    const uint8_t *t = M5_TABLE + 0xC0;
    const uint8_t *e;
    if (n >= t[2])
        return;
    e = (const uint8_t *)(t[0] | ((uint16_t)t[1] << 8)) + 6 * n;
    if (e[0] == M5_FX_OKI || e[0] == M5_FX_OKI_LOOP)
        fx_oki(e);
    else if (e[0] == M5_FX_FM)
        fx_fm(e);
}

static void command(uint8_t cmd)
{
    if (cmd == 0x00 || cmd == M5_CMD_ALL_OFF)
        silence();
    else if (cmd == M5_CMD_FX_OFF)
        fx_off();
    else if (cmd <= M5_CMD_SONG_LAST)
        play(cmd - 1);
    else if (cmd >= M5_CMD_FX && cmd <= M5_CMD_FX_LAST)
        effect(cmd - M5_CMD_FX);
    else if (cmd == M5_CMD_MUSIC_OFF) {
        music_off();
        fx_loops_off();
    }
    else if (cmd == M5_CMD_FADE && nchans && !fade) {
        fade = 1;
        fade_div = 0;
    }
}

static void fade_step(void)
{
    uint8_t i;
    if (!fade || ++fade_div < M5_FADE_RATE)
        return;
    fade_div = 0;
    if (++fade > M5_FADE_STEPS) {
        music_off();
        return;
    }
    for (i = 0; i < nchans; i++)
        if (chans[i].type == T_FM)
            fm_tl(&chans[i]);
}

static void update(void)
{
    uint8_t i, g;
    int16_t ticks[1 + M5_FX_SLOTS];
    for (g = 0; g <= M5_FX_SLOTS; g++) {
        acc[g] += tempo[g];
        ticks[g] = acc[g] >> 8;
        acc[g] &= 0xFF;
    }
    for (i = 0; i < 4; i++) {
        if (ofx_left[i] && !--ofx_left[i]) {
            if (ofx_loop[i]) {
                oki_start(i, ofx_phrase[i], ofx_att[i]);
                ofx_left[i] = ofx_loop[i];
            } else {
                oki_held &= (uint8_t)~(1 << i);
            }
        }
    }
    for (i = 0; i < M5_NCH; i++) {
        Chan *c = &chans[i];
        int16_t t;
        if (c->type == T_OFF)
            continue;
        t = ticks[c->grp];
        if (c->gate > 0) {
            c->gate -= t;
            if (c->gate <= 0) {
                key_off(c);
                c->gate = 0;
            }
        }
        c->wait -= t;
        if (c->wait <= 0)
            events(c);
        if (c->type == T_FM && c->pitch != c->target && c->pitch != 0xFFFF) {
            if (!c->porta) {
                c->pitch = c->target;
            } else if (c->pitch < c->target) {
                c->pitch += c->porta;
                if (c->pitch > c->target)
                    c->pitch = c->target;
            } else {
                c->pitch -= c->porta;
                if (c->pitch < c->target || c->pitch > 0x7FFF)
                    c->pitch = c->target;
            }
            fm_pitch(c);
        }
        if (c->grp && c->type == T_OFF)
            fx_release(c->grp - 1);
        poll();
    }
    fade_step();
}

void main(void)
{
    BANK = 0x00;
    OKI_PIN7 = 1;
    ym(0x14, 0x30);
    ym(0x01, 0x00);
    ym(0x0F, 0x00);
    silence();
    ym(0x10, M5_TIMER_A >> 2);
    ym(0x11, M5_TIMER_A & 3);
    ym(0x14, 0x15);
    latch_last = LATCH1;
#ifdef M5_AUTOPLAY
    play(0);
#endif
    for (;;) {
        while (!(YM_DAT & 0x01))
            poll();
        ym(0x14, 0x15);
        poll();
        while (cq_tail != cq_head) {
            command(cq[cq_tail]);
            cq_tail = (cq_tail + 1) & (M5_QUEUE - 1);
        }
        update();
    }
}
