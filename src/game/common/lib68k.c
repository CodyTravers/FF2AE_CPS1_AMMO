/*
 * 32-bit multiply/divide helpers for a plain 68000.
 *
 * GCC calls these for 32-bit * and /. The Ubuntu m68k-linux-gnu cross
 * compiler only ships a 68020+ libgcc (it contains bsr.l, divu.l and
 * similar), so the game links these instead and never links libgcc.
 */
typedef unsigned long u32;
typedef long s32;

/* 16 x 16 -> 32 with the 68000's mulu.w (written in assembly: in C, GCC turns
 * a 32-bit product back into a call to __mulsi3) */
static u32 mulu16(unsigned short a, unsigned short b)
{
#ifdef __mc68000__
    u32 r = a;
    __asm__("mulu.w %1,%0" : "+d"(r) : "d"(b));
    return r;
#else
    return (u32)a * b;
#endif
}

/* 32 x 32 -> 32 from 16 x 16 -> 32 pieces */
u32 __mulsi3(u32 a, u32 b)
{
    unsigned short al = (unsigned short)a, ah = (unsigned short)(a >> 16);
    unsigned short bl = (unsigned short)b, bh = (unsigned short)(b >> 16);
    u32 lo = mulu16(al, bl);
    u32 mid = mulu16(ah, bl) + mulu16(al, bh);
    return lo + (mid << 16);
}

/* 32 / 16 with the 68000's divu.w: remainder << 16 | quotient; the
 * quotient must fit 16 bits (n >> 16 < d). C fallback for host tests. */
static u32 divu16(u32 n, unsigned short d)
{
#ifdef __mc68000__
    __asm__("divu.w %1,%0" : "+d"(n) : "d"(d) : "cc");
    return n;
#else
    return ((n % d) << 16) | (n / d);
#endif
}

static u32 udivmod(u32 n, u32 d, u32 *rem)
{
    u32 q = 0, r = 0;
    int i;
    if (d == 0) { *rem = n; return 0xFFFFFFFFUL; }
    if (d < 0x10000UL) {                /* 16-bit divisor: one or two divu.w */
        unsigned short dd = (unsigned short)d;
        u32 hi = n >> 16, t;
        if (hi < d) {
            t = divu16(n, dd);
            *rem = t >> 16;
            return t & 0xFFFF;
        }
        t = divu16(hi, dd);             /* high word: hi < 65536, so q fits */
        q = (t & 0xFFFF) << 16;
        t = divu16(((t >> 16) << 16) | (n & 0xFFFF), dd);   /* remainder < d */
        *rem = t >> 16;
        return q | (t & 0xFFFF);
    }
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1);
        if (r >= d) { r -= d; q |= 1UL << i; }
    }
    *rem = r;
    return q;
}

u32 __udivsi3(u32 n, u32 d) { u32 r; return udivmod(n, d, &r); }
u32 __umodsi3(u32 n, u32 d) { u32 r; udivmod(n, d, &r); return r; }

s32 __divsi3(s32 n, s32 d)
{
    u32 r, q = udivmod(n < 0 ? -(u32)n : (u32)n, d < 0 ? -(u32)d : (u32)d, &r);
    return ((n < 0) != (d < 0)) ? -(s32)q : (s32)q;
}

s32 __modsi3(s32 n, s32 d)
{
    u32 r;
    udivmod(n < 0 ? -(u32)n : (u32)n, d < 0 ? -(u32)d : (u32)d, &r);
    return n < 0 ? -(s32)r : (s32)r;
}
