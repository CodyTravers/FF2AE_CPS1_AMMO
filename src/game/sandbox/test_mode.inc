/* ---- the test / service menu (milestone 6, docs/m6_test_menu.md) ----
 * Included by main.c (it uses main.c's screen helpers and state). The logic is
 * game/arcade/test_menu.c; this is the platform: entry, its own frame loop, the
 * drawing on the screens' scroll1 map (SCR_SC1) in FF2's font with Mega Man's
 * colour ramps (tools/convert/build_test_menu.py), the memory and RAM checks,
 * and the warm return to the attract. Entered by DIP C8 On at power-on, or by
 * the test button ($800018 bit 14) in the attract; the shell does not run
 * meanwhile, so credits and the score table stay. */
#if defined(TEST_MENU_ASSETS) && !defined(AUTO_START)
#include "../arcade/test_menu.h"
#define LAYERS_TEST 0x12c2                 /* scroll1 alone (LAYERS_GAME's order, scroll2 and 3 off) */
#define TM_COIN3CTRL 0x800174UL            /* coin 3's lockout (crt0: $000A at the boot) */
/* (the menu's functions out of line and for size: none is on a game frame's path) */
static TestMenu tmenu;

static __attribute__((noinline, cold)) void tm_put(short r, short c, unsigned short code, unsigned short pal)
{
    scr_put1((short)(r + 2), (short)(c + 8), code, pal);
}
static unsigned short tm_code(char ch)
{
    unsigned char u = (unsigned char)ch;
    return u >= 0x20 && u < 0x80 ? tm_char_code[u - 0x20] : tm_char_code[0];
}
static __attribute__((noinline, cold)) void tm_text(short r, short c, const char *s, unsigned short pal)
{
    for (; *s; s++, c++) tm_put(r, c, tm_code(*s), pal);
}
/* Mega Man's titles: a letter every other cell */
static __attribute__((noinline, cold)) void tm_spaced(short r, short c, const char *s, unsigned short pal)
{
    for (; *s; s++, c = (short)(c + 2)) tm_put(r, c, tm_code(*s), pal);
}
/* text, then blanks to n cells */
static __attribute__((noinline, cold)) void tm_field(short r, short c, const char *s, short n, unsigned short pal)
{
    for (; n > 0; n--, c++) tm_put(r, c, tm_code(*s ? *s++ : ' '), pal);
}
static __attribute__((noinline, cold)) void tm_hex(short r, short c, unsigned short v, short digits, unsigned short pal)
{
    while (digits--) {
        unsigned short d = (unsigned short)((v >> (4 * digits)) & 15);
        tm_put(r, c++, tm_code((char)(d < 10 ? '0' + d : 'A' + d - 10)), pal);
    }
}
static void tm_clear(void)
{
    fill_block((volatile void *)SCR_SC1, (unsigned long)tm_char_code[0] << 16, 4096);
}
static void tm_palettes(void)
{
    short s, p, k;
    for (s = 0; s < 2; s++) {                     /* scroll1's page of both sets (pal_frame builds it again after) */
        volatile unsigned short *d = (volatile unsigned short *)(pal_set_ram[s] + 0x400);
        for (p = 0; p < TM_PALS; p++)
            for (k = 0; k < 16; k++) d[p * 16 + k] = tm_pal[p][k];
    }
}

/* ---- the memory check and the power-on RAM check ---- */
/* n words from p tested in place, interrupts off: each word kept, $5555 and $AAAA written and read back,
 * the word put back (registers only between the save and the restore, so work RAM, the stack included,
 * and the score table survive); 1 when a word failed */
static short tm_ram_words(volatile unsigned short *p, unsigned short n)
{
    short bad = 0;
    __asm__ volatile("\tmove.w %%sr,-(%%sp)\n\tmove.w #0x2700,%%sr\n\tbra 3f\n"
                     "1:\tmove.w (%0),%%d1\n"
                     "\tmove.w #0x5555,(%0)\n\tcmp.w #0x5555,(%0)\n\tbne 2f\n"
                     "\tmove.w #0xAAAA,(%0)\n\tcmp.w #0xAAAA,(%0)\n\tbeq 4f\n"
                     "2:\tmoveq #1,%2\n"
                     "4:\tmove.w %%d1,(%0)+\n"
                     "3:\tdbra %1,1b\n"
                     "\tmove.w (%%sp)+,%%sr"
                     : "+a"(p), "+d"(n), "+d"(bad) : : "d1", "memory", "cc");
    return bad;
}
/* the program ROMs' sums (pack_cps1.py writes them at the image's end: 'TMSM', the count, a word sum per
 * 512 KB ROM; the last ROM's sum stops at the table) */
#define TM_ROM_SIZE 0x80000UL
static const unsigned short *tm_rom_table(void)
{
    static const unsigned long at[2] = { 0x17FFF0UL, 0x0FFFF0UL };
    short i;
    for (i = 0; i < 2; i++) {
        const unsigned short *t = (const unsigned short *)at[i];
        if (t[0] == 0x544D && t[1] == 0x534D && t[2] <= 3) return t;
    }
    return 0;
}
typedef struct { unsigned char row, col; const char *label; unsigned long base, size; } TmMem;
static const TmMem tm_mem_lines[7] = {
    { 10, 16, "WORK RAM", 0xFF0000UL, 0x10000UL }, { 12, 16, "CPS  RAM", 0x900000UL, 0x10000UL },
    { 14, 16, "CPS1 RAM", 0x910000UL, 0x10000UL }, { 16, 16, "CPS2 RAM", 0x920000UL, 0x10000UL },
    { 18, 16, "PROGRAM ROM0", 0, TM_ROM_SIZE }, { 19, 24, "ROM1", TM_ROM_SIZE, TM_ROM_SIZE },
    { 20, 24, "ROM2", 2 * TM_ROM_SIZE, TM_ROM_SIZE },
};
static const TmMem tm_boot_lines[3] = {
    { 10, 17, "WORK", 0xFF0000UL, 0x10000UL }, { 12, 17, "CPS0", 0x900000UL, 0x10000UL },
    { 14, 17, "CPS1", 0x910000UL, 0x10000UL },
};
#define TM_RAM_CHUNK 2048                  /* words a frame */
#define TM_ROM_CHUNK 8192                  /* (add.w, dbra: 22 cycles a word, 180,000 a frame) */
#define TM_MEM_HOLD 30                     /* frames the results stay before the menu */
static short tm_mem_i, tm_mem_wait;
static unsigned long tm_mem_a;
static unsigned short tm_mem_sum, tm_mem_bad;

static void tm_mem_start(void)
{
    tm_mem_i = 0; tm_mem_wait = 0;
    tm_mem_a = 0; tm_mem_sum = 0; tm_mem_bad = 0;
}
/* one frame of the check: lines[] in turn; 1 when every line is done and shown long enough */
static __attribute__((noinline, cold)) short tm_mem_step(const TmMem *lines, short n, short boot)
{
    const TmMem *l;
    const unsigned short *tab = tm_rom_table();
    if (tm_mem_i >= n) return ++tm_mem_wait >= TM_MEM_HOLD;
    l = &lines[tm_mem_i];
    if (tm_mem_a == 0) {                                          /* a line's start */
        tm_mem_a = l->base;
        tm_mem_sum = 0; tm_mem_bad = 0;
        if (boot) tm_text((short)l->row, (short)l->col, l->label, TM_PAL_TEXT);
        else tm_field((short)l->row, 30, "TESTING...", 10, TM_PAL_VALUE);
        if (l->base == 0) tm_mem_a = 1;                           /* (ROM0 starts at 0: kept apart from "not started") */
        return 0;
    }
    if (l->base >= 0x900000UL) {                                  /* RAM */
        unsigned long a = tm_mem_a;
        tm_mem_bad |= (unsigned short)tm_ram_words((volatile unsigned short *)a, TM_RAM_CHUNK);
        tm_mem_a = a + 2 * TM_RAM_CHUNK;
    } else {                                                      /* a ROM's sum */
        unsigned long a = tm_mem_a & ~1UL, end = l->base + l->size;
        unsigned short s = tm_mem_sum, k = TM_ROM_CHUNK;
        const unsigned short *p;
        if (tab && (unsigned long)tab >= l->base && (unsigned long)tab < end) end = (unsigned long)tab;
        p = (const unsigned short *)a;
        if ((end - a) >> 1 < k) k = (unsigned short)((end - a) >> 1);
        if (k) {
            k--;
            __asm__ volatile("1:\tadd.w (%0)+,%1\n\tdbra %2,1b" : "+a"(p), "+d"(s), "+d"(k) : : "cc");
        }
        tm_mem_sum = s;
        tm_mem_a = (unsigned long)p;
        if (tm_mem_a < end) return 0;
        tm_mem_a = end;
        tm_mem_bad = (unsigned short)(tab ? (short)(tm_mem_i - 4) >= (short)tab[2] ? 2 : s != tab[3 + tm_mem_i - 4] : 2);
    }
    if (tm_mem_a < l->base + l->size && l->base >= 0x900000UL) return 0;
    if (boot) tm_text((short)l->row, 26, tm_mem_bad ? "RAM NG" : "RAM OK", TM_PAL_TEXT);
    else tm_field((short)l->row, 30, tm_mem_bad == 2 ? "--" : tm_mem_bad ? "NG" : "OK", 10, TM_PAL_TEXT);
    tm_mem_i++;
    tm_mem_a = 0;
    return 0;
}

/* ---- the screens ---- */
static const char *const tm_items[TM_ITEMS] = { "INPUT", "OUTPUT", "SOUND & VOICE", "COLOR", "DOT CROSS HATCH",
                                                "DIP SWITCH", "MEMORY CHECK", "EXIT" };
static __attribute__((noinline, cold)) void tm_bit(short r, short c, short on)
{
    tm_put(r, c, tm_code(on ? '1' : '0'), on ? TM_PAL_PINK : TM_PAL_VALUE);
}
static void tm_bars(void)
{
    static const unsigned char pal[4] = { TM_PAL_RED, TM_PAL_GREEN, TM_PAL_BLUE, TM_PAL_WHITE };
    short b, r, k;
    for (b = 0; b < 4; b++)                        /* level k at x 80 + 16 k (level 0 black), 32 lines a bar */
        for (r = 0; r < 4; r++)
            for (k = 1; k < 16; k++) {
                tm_put((short)(6 + 5 * b + r), (short)(10 + 2 * k), tm_solid_code[k - 1], pal[b]);
                tm_put((short)(6 + 5 * b + r), (short)(11 + 2 * k), tm_solid_code[k - 1], pal[b]);
            }
}
static void tm_hatch(void)
{
    short r, c;
    for (r = 0; r < 28; r++)
        for (c = 0; c < 48; c++) {
            short edge = r < 2 || r >= 26 || c < 2 || c >= 46;
            tm_put(r, c, tm_hatch_code[(r & 1) * 2 + (c & 1)], edge ? TM_PAL_HATCH_RED : TM_PAL_HATCH);
        }
}

static __attribute__((noinline, cold)) void tm_draw_full(const TestInput *in)
{
    short i;
    tm_clear();
    switch (tmenu.screen) {
    case TM_MENU:
        tm_spaced(0, 15, "TEST", TM_PAL_TEXT); tm_spaced(0, 25, "MENU", TM_PAL_TEXT);
        for (i = 0; i < TM_ITEMS; i++) {
            tm_put((short)(2 + 2 * i), 16, tm_code((char)('1' + i)), TM_PAL_TEXT);
            tm_text((short)(2 + 2 * i), 18, tm_items[i], TM_PAL_TEXT);
        }
        break;
    case TM_INPUT:
        tm_spaced(1, 12, "1.INPUT", TM_PAL_TEXT); tm_spaced(1, 28, "TEST", TM_PAL_TEXT);
        tm_text(4, 6, "SERVICE", TM_PAL_TEXT); tm_text(5, 6, "TEST", TM_PAL_TEXT);
        tm_text(7, 16, "1P", TM_PAL_TEXT); tm_text(7, 25, "2P", TM_PAL_TEXT); tm_text(7, 33, "3P", TM_PAL_TEXT);
        tm_text(8, 6, "COIN", TM_PAL_TEXT); tm_text(9, 6, "START", TM_PAL_TEXT);
        tm_text(11, 6, "LEVER", TM_PAL_TEXT); tm_text(15, 6, "SHOT", TM_PAL_TEXT);
        tm_text(27, 14, "EXIT = 1P & 2P START", TM_PAL_TEXT);
        break;
    case TM_OUTPUT:
        tm_spaced(1, 11, "2.OUTPUT", TM_PAL_TEXT); tm_spaced(1, 29, "TEST", TM_PAL_TEXT);
        tm_text(5, 10, "COIN LOCK 1P", TM_PAL_TEXT); tm_text(5, 27, "(1P SHOT1)", TM_PAL_TEXT);
        tm_text(7, 10, "COIN LOCK 2P", TM_PAL_TEXT); tm_text(7, 27, "(2P SHOT1)", TM_PAL_TEXT);
        tm_text(9, 10, "COIN LOCK 3P", TM_PAL_TEXT); tm_text(9, 27, "(3P SHOT1)", TM_PAL_TEXT);
        tm_text(14, 10, "ELECTRIC COUNTER 1 (1P SHOT2)", TM_PAL_TEXT);
        tm_text(16, 10, "ELECTRIC COUNTER 2 (2P SHOT2)", TM_PAL_TEXT);
        tm_text(27, 14, "EXIT = 1P & 2P START", TM_PAL_TEXT);
        break;
    case TM_SOUND:
        tm_spaced(1, 4, "3.SOUND", TM_PAL_TEXT); tm_text(1, 20, "&", TM_PAL_TEXT);
        tm_spaced(1, 24, "VOICE", TM_PAL_TEXT); tm_spaced(1, 36, "TEST", TM_PAL_TEXT);
        tm_text(6, 14, "SOUND CODE No.", TM_PAL_TEXT);
        tm_text(10, 14, "CODE +01 = 1P UP", TM_PAL_TEXT); tm_text(11, 14, "CODE -01 = 1P DOWN", TM_PAL_TEXT);
        tm_text(12, 14, "CODE +10 = 1P RIGHT", TM_PAL_TEXT); tm_text(13, 14, "CODE -10 = 1P LEFT", TM_PAL_TEXT);
        tm_text(14, 14, "REQUEST", TM_PAL_TEXT); tm_text(14, 23, "= 1P SHOT1", TM_PAL_TEXT);
        tm_text(15, 14, "STOP", TM_PAL_TEXT); tm_text(15, 23, "= 1P SHOT2", TM_PAL_TEXT);
        tm_text(27, 14, "EXIT = 1P & 2P START", TM_PAL_TEXT);
        break;
    case TM_COLOR:
        tm_spaced(1, 13, "4.COLOR", TM_PAL_TEXT); tm_spaced(1, 29, "BAR", TM_PAL_TEXT);
        tm_spaced(4, 11, "0123456789ABCDEF", TM_PAL_TEXT);
        tm_bars();
        tm_text(6, 6, "RED", TM_PAL_TEXT); tm_text(11, 4, "GREEN", TM_PAL_TEXT);
        tm_text(16, 5, "BLUE", TM_PAL_TEXT); tm_text(21, 4, "WHITE", TM_PAL_TEXT);
        tm_text(27, 14, "EXIT = 1P & 2P START", TM_PAL_TEXT);
        break;
    case TM_DOT:
        tm_hatch();
        tm_spaced(1, 7, "5.DOT", TM_PAL_TEXT); tm_spaced(1, 19, "CROSS", TM_PAL_TEXT); tm_spaced(1, 31, "HATCH", TM_PAL_TEXT);
        tm_text(27, 14, "EXIT = 1P & 2P START", TM_PAL_TEXT);
        break;
    case TM_DIP:
        tm_spaced(1, 14, "6.DIP", TM_PAL_TEXT); tm_spaced(1, 26, "SWITCH", TM_PAL_TEXT);
        for (i = 0; i < TM_DIP_ITEMS; i++) {
            char num[4];
            num[0] = (char)(i + 1 >= 10 ? '1' : ' '); num[1] = (char)('0' + (i + 1) % 10); num[2] = '.'; num[3] = 0;
            tm_text((short)(3 + i), 1, num, TM_PAL_TEXT);
            tm_text((short)(3 + i), 4, tm_dip_name(i), TM_PAL_TEXT);
        }
        tm_text(27, 14, "EXIT = 1P & 2P START", TM_PAL_TEXT);
        break;
    case TM_MEMORY:
        tm_spaced(1, 11, "7.MEMORY", TM_PAL_TEXT); tm_spaced(1, 29, "CHECK", TM_PAL_TEXT);
        for (i = 0; i < 7; i++) tm_text((short)tm_mem_lines[i].row, (short)tm_mem_lines[i].col, tm_mem_lines[i].label, TM_PAL_TEXT);
        tm_mem_start();
        break;
    case TM_BOOT:
        tm_mem_start();
        break;
    }
    (void)in;
}

/* the cells that change while a screen shows */
static __attribute__((noinline, cold)) void tm_draw_frame(const TestInput *in)
{
    short i, p;
    switch (tmenu.screen) {
    case TM_MENU:
        for (i = 0; i < TM_ITEMS; i++) tm_put((short)(2 + 2 * i), 14, tm_code(i == tmenu.cursor ? '>' : ' '), TM_PAL_TEXT);
        break;
    case TM_INPUT:
        tm_bit(4, 17, !!(in->sys & HW_SYS_SERVICE1));
        tm_bit(5, 17, !!(in->sys & HW_SYS_TEST));
        for (p = 0; p < 3; p++) {
            short c = (short)(16 + 8 * p);
            unsigned char b = in->pad[p];
            tm_bit(8, (short)(c + 1), p == 0 ? !!(in->sys & HW_SYS_COIN1) : p == 1 ? !!(in->sys & HW_SYS_COIN2) : !!(b & HW_P3_COIN3));
            tm_bit(9, (short)(c + 1), p == 0 ? !!(in->sys & HW_SYS_START1) : p == 1 ? !!(in->sys & HW_SYS_START2) : !!(b & HW_P3_START3));
            tm_bit(11, c, (b & (HW_PAD_UP | HW_PAD_LEFT)) == (HW_PAD_UP | HW_PAD_LEFT));
            tm_bit(11, (short)(c + 1), !!(b & HW_PAD_UP));
            tm_bit(11, (short)(c + 2), (b & (HW_PAD_UP | HW_PAD_RIGHT)) == (HW_PAD_UP | HW_PAD_RIGHT));
            tm_bit(12, c, !!(b & HW_PAD_LEFT));
            tm_bit(12, (short)(c + 2), !!(b & HW_PAD_RIGHT));
            tm_bit(13, c, (b & (HW_PAD_DOWN | HW_PAD_LEFT)) == (HW_PAD_DOWN | HW_PAD_LEFT));
            tm_bit(13, (short)(c + 1), !!(b & HW_PAD_DOWN));
            tm_bit(13, (short)(c + 2), (b & (HW_PAD_DOWN | HW_PAD_RIGHT)) == (HW_PAD_DOWN | HW_PAD_RIGHT));
            tm_bit(15, c, !!(b & HW_PAD_BUTTON1));
            tm_bit(15, (short)(c + 1), !!(b & HW_PAD_BUTTON2));
            if (p < 2) tm_bit(15, (short)(c + 2), !!(b & 0x40));   /* button 3 (players 1-2; player 3 has two) */
        }
        break;
    case TM_SOUND:
        tm_hex(6, 30, tmenu.code, 4, TM_PAL_VALUE);
        break;
    case TM_DIP: {
        uint8_t want[3];
        tm_dip_want(&tmenu, in->dsw, want);
        for (i = 0; i < TM_DIP_ITEMS; i++) {
            short v = tmenu.guide[i];
            tm_put((short)(3 + i), 0, tm_code(i == tmenu.dip_cur ? '>' : ' '), TM_PAL_TEXT);
            tm_field((short)(3 + i), 27, tm_dip_text(i, v), 17, v != tm_dip_live(i, in->dsw) ? TM_PAL_PINK : TM_PAL_VALUE);
        }
        if (tmenu.refuse) {
            tm_field(22, 6, "Undifined", 14, TM_PAL_PINK); tm_field(24, 10, "dip_switch!!", 14, TM_PAL_PINK);
        } else {
            tm_field(22, 6, "Set dip_switch", 14, TM_PAL_VALUE); tm_field(24, 10, "same the right", 14, TM_PAL_VALUE);
        }
        for (p = 0; p < 3; p++)                                   /* the banks as the guide wants them */
            for (i = 0; i < 8; i++) {
                short on = (short)((want[p] >> i) & 1), r = (short)(20 + 2 * p), c = (short)(31 + 2 * i);
                unsigned short pal = ((want[p] ^ in->dsw[p]) >> i) & 1 ? TM_PAL_DIP_HI : TM_PAL_DIP;
                const unsigned short *q = tm_dip_code[i][on];
                tm_put(r, c, q[0], pal); tm_put(r, (short)(c + 1), q[1], pal);
                tm_put((short)(r + 1), c, q[2], pal); tm_put((short)(r + 1), (short)(c + 1), q[3], pal);
            }
        break;
    }
    case TM_MEMORY:
        if (tm_mem_step(tm_mem_lines, 7, 0)) tm_back(&tmenu);
        break;
    case TM_BOOT:
        if (tm_mem_step(tm_boot_lines, 3, 1)) tm_back(&tmenu);
        break;
    }
}

static __attribute__((noinline, cold)) void test_mode_run(int at_boot, const uint8_t dsw[3])
{
    TestInput ti;
    short pal_pend = 4;
    if (screen_mode == SCR_DEMO) demo_stop();
    snd_send(0xF0);                                   /* FF2's $F0: music and effects off */
    scr_enter(LAYERS_TEST);                           /* the screens' maps, scroll2 / scroll3 off */
    CPSA_Q(CPSA_SC2_BASE, SC2_BLANK_RAM >> 8);
    CPSA_Q(CPSA_SC3_BASE, SC3_BLANK_RAM >> 8);
    scr_sy1 = 0;
    tm_clear();
    obj_end(obj_take());                              /* no sprites */
    obj_ready = 1;
    tm_palettes();
    tm_init(&tmenu, dsw, at_boot);
    for (;;) {
        unsigned long v = vbl_count;
        while (vbl_count == v) { }
        ti.sys = in_sys;
        ti.pad[0] = (uint8_t)in_p12; ti.pad[1] = (uint8_t)(in_p12 >> 8); ti.pad[2] = in_p3;
        ti.dsw[0] = in_dsw[0]; ti.dsw[1] = in_dsw[1]; ti.dsw[2] = in_dsw[2];
        if (pal_pend) { pal_pend--; pal_flip = pal_shown; scr_pal = pal_shown; }   /* latched by the vblank */
        tm_frame(&tmenu, &ti);
        if (tmenu.sound >= 0) snd_raw((unsigned char)tmenu.sound);
        REG16(HW_COINCTRL) = tm_coinctrl(&tmenu);
        REG16(TM_COIN3CTRL) = tm_coin3ctrl(&tmenu);
        if (tmenu.exit) break;
        if (tmenu.redraw & 1) tm_draw_full(&ti);
        tmenu.redraw = 0;
        tm_draw_frame(&ti);
    }
    /* the warm return: the attract from CAPCOM, credits and the score table as they were */
    tm_clear();
    REG16(HW_COINCTRL) = HW_COINCTRL_UNLOCK;
    REG16(TM_COIN3CTRL) = 0x000A;
    snd_send(0xF0);
    pal_ver[1]++;                                     /* scroll1's page built again from its sources */
    screen_mode = SCR_NONE;                           /* coinop_frame: intro_enter */
    sh.prev_coin = (uint8_t)((ti.sys & HW_SYS_COIN1 ? 1 : 0) | (ti.sys & HW_SYS_COIN2 ? 2 : 0) | (ti.pad[2] & HW_P3_COIN3 ? 4 : 0));
    sh.prev_start = (uint8_t)((ti.sys & HW_SYS_START1 ? 1 : 0) | (ti.sys & HW_SYS_START2 ? 2 : 0) | (ti.pad[2] & HW_P3_START3 ? 4 : 0));
    sh.prev_service = (uint8_t)!!(ti.sys & HW_SYS_SERVICE1);
}

/* coinop_frame's hook: 1 when test mode ran (the frame shows nothing more) */
static int test_mode_check(unsigned long boot, unsigned short sys, const uint8_t dsw[3])
{
    static unsigned short prev = 0xFFFF;           /* a button held at the boot is not a press */
    int enter = 0, at_boot = 0;
    if (boot == 0 && (dsw[2] & 0x80)) enter = at_boot = 1;
    else if ((sys & HW_SYS_TEST) && !(prev & HW_SYS_TEST) && !game_running && sh.mode == SHM_ATTRACT &&
             (screen_mode == SCR_ATTRACT || screen_mode == SCR_DEMO || screen_mode == SCR_SCORES))
        enter = 1;
    prev = sys;
    if (!enter) return 0;
    test_mode_run(at_boot, dsw);
    return 1;
}
#else
static __attribute__((unused)) int test_mode_check(unsigned long boot, unsigned short sys, const uint8_t dsw[3])
{
    (void)boot; (void)sys; (void)dsw;
    return 0;
}
#endif
