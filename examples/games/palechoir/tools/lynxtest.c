/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/*
** lynxtest.c - a small, scriptable Atari Lynx test bench (host program).
**
** Not a general emulator: it exists so the engine can be tested, profiled and
** screenshotted from a script, without a BIOS image or a window. It boots a
** .lnx by reading directory entry 0 itself (the encrypted loader is skipped),
** and models the 65C02, Suzy's sprite engine and math unit, Mikey's timers,
** palette, display address and audio, the cart port and the joypad.
**
** Timing is approximate: 5 of the 16 MHz ticks per CPU cycle, 4 ticks per
** sprite-engine memory access, plus display DMA. Treat frame rates as
** estimates to compare builds with, not as hardware measurements.
**
**   cc -O2 -o lynxtest lynxtest.c
**   lynxtest game.lnx [labels.lbl] < script
**
** Script commands, one per line (# starts a comment):
**   run N            run N display frames
**   joy HEX          hold these joypad bits (JOYSTICK layout; 100 = Pause)
**   shot FILE [S]    write a PNG of the visible page, scaled S times (def. 3)
**   peek SYM [N]     print N bytes at a label or hex address
**   poke SYM HEX..   write bytes
**   until SYM V [M]  run until byte SYM == V (hex), at most M frames
**   prof / endprof   start / stop and print a per-label cycle profile
**   fps SYM N        run N frames, report how often code label SYM was reached
**   wav FILE / endwav  record audio
**   echo TEXT
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

static u8 ram[65536], cart[1 << 20];
static u32 cartsize; static int blk;
static u8 suzy[256], mikey[256], mapctl;
static u64 now;                         /* 16 MHz ticks */
static u64 suzy_done, usnext;
static u8 irq; static u32 frames; static u16 dispadr, shownadr;
static int joy;
static u64 sprticks, slept; static u32 nspr;

/* ---- cart ---------------------------------------------------------- */
static u8 cshift; static u32 ccount; static u8 strobe, iodat;
static u8 cart_read (void)
{
    u32 bits = blk == 512 ? 9 : blk == 1024 ? 10 : 11;
    u32 a = ((u32)cshift << bits) + (ccount & (blk - 1));
    if (!strobe) ccount++;
    return a < cartsize ? cart[a] : 0xFF;
}

/* ---- timers -------------------------------------------------------- */
static int presc[16];
static FILE *wav; static u32 wavn; static int wavacc; static int32_t wavsum;
static u8 rowpal[102][16][32];          /* palette along each row, for 16 parts of it */
static void tick_timer (int t);
static void borrow_out (int t)
{
    static const int next[8] = { 2, 3, 4, 5, -1, 7, -1, 8 };
    int n = t < 8 ? next[t] : t < 11 ? t + 1 : 1;
    if (n < 0) return;
    { int c = n < 8 ? mikey[n * 4 + 1] : mikey[0x20 + (n - 8) * 8 + 5];
      if ((c & 7) == 7 && (c & 8)) tick_timer (n); }
}
static void tick_timer (int t)
{
    if (t < 8) {
        u8 *r = mikey + t * 4;
        if (!(r[1] & 0x10) && (r[3] & 8) && !(r[1] & 0x40)) return;
        if (r[2] == 0) {
            r[2] = (r[1] & 0x10) ? r[0] : 0xFF;
            r[3] |= 8;
            if ((r[1] & 0x80) && t != 4) irq |= 1 << t;
            if (t == 2) { frames++; shownadr = dispadr; }
            borrow_out (t);
        } else r[2]--;
    } else {
        u8 *r = mikey + 0x20 + (t - 8) * 8;
        if (r[6] == 0) {
            u32 sh, taps, x, p = 0;
            r[6] = (r[5] & 0x10) ? r[4] : 0xFF;
            sh = r[3] | ((r[7] & 0xF0) << 4);
            taps = (r[1] & 0x3F) | ((r[1] & 0xC0) << 4) | (r[5] & 0x80);
            for (x = sh & taps; x; x &= x - 1) p ^= 1;
            sh = ((sh << 1) | !p) & 0xFFF;
            r[3] = (u8)sh; r[7] = (r[7] & 0x0F) | ((sh >> 4) & 0xF0);
            { int v = (int8_t)r[0];
              if (r[5] & 0x20) { int o = (int8_t)r[2] + ((sh & 1) ? v : -v);
                  if (o > 127) o = 127; if (o < -128) o = -128; r[2] = (u8)o; }
              else r[2] = (u8)((sh & 1) ? v : -v); }
            borrow_out (t);
        } else r[6]--;
    }
}
static u32 us;
static void one_us (void)
{
    int t;
    us++;
    if (mikey[0x0A] <= 101 && mikey[2] % 10 == 5 && mikey[2] < 160) memcpy (rowpal[101 - mikey[0x0A]][15 - mikey[2] / 10], mikey + 0xA0, 32);
    for (t = 0; t < 12; t++) {
        int c = t < 8 ? mikey[t * 4 + 1] : mikey[0x20 + (t - 8) * 8 + 5];
        if (!(c & 8) || (c & 7) == 7) continue;
        if (us & ((1u << (c & 7)) - 1)) continue;
        tick_timer (t);
    }
    if (wav) {
        wavsum += (int8_t)mikey[0x22] + (int8_t)mikey[0x2A] + (int8_t)mikey[0x32] + (int8_t)mikey[0x3A];
        if (++wavacc == 50) {           /* 20 kHz mono */
            int16_t s = (int16_t)(wavsum * 48 / 50);
            fwrite (&s, 2, 1, wav); wavn++; wavacc = 0; wavsum = 0;
        }
    }
}
static void advance (u32 ticks)
{
    now += ticks;
    while (usnext <= now) { usnext += 16; one_us (); }
}

/* ---- Suzy sprite engine -------------------------------------------- */
#define RW(a) (ram[(u16)(a)] | (ram[(u16)((a) + 1)] << 8))
#define SR(a) (suzy[a] | (suzy[(a) + 1] << 8))
static u8 pen[16]; static int bpp, literal;
static u16 ldat; static u32 sreg, scnt; static int left, rep, ltype, lpix;
#define LEND 0x80
static u32 acc;                         /* memory accesses */
static u32 bits (int n)
{
    u32 r;
    if (left <= n) return 0;
    if (scnt < (u32)n) { sreg = (sreg << 8) | ram[ldat++]; scnt += 8; acc++; }
    r = (sreg >> (scnt - n)) & ((1u << n) - 1);
    scnt -= n; left -= n;
    return r;
}
static int linit (u16 line)
{
    int o;
    ldat = line; sreg = scnt = 0; left = 0xFFFF; rep = 0; lpix = 0; ltype = 0;
    o = bits (8);
    left = (o - 1) * 8;
    if (literal) { ltype = 3; rep = left / bpp; }
    return o;
}
static int lpixel (void)
{
    if (!rep) {
        if (ltype == 3) return LEND;
        ltype = bits (1) ? 1 : 2;
        rep = bits (4);
        if (ltype == 2) { if (!rep) lpix = LEND; else lpix = pen[bits (bpp)]; }
        else lpix = 0;
        rep++;
    }
    if (lpix != LEND) {
        rep--;
        if (ltype == 3) { int v = bits (bpp); lpix = (!rep && !v) ? LEND : pen[v]; }
        else if (ltype == 1) lpix = pen[bits (bpp)];
    }
    return lpix;
}
static void sprites (void)
{
    u16 scb = SR (0x10), vid = SR (0x08);
    static u16 hsize, vsize, stretch, tilt;
    acc = 0;
    while (scb >> 8) {
        u16 p = scb, line; int c0, c1, h0, v0, q, dep, i, type, guard = 0;
        c0 = ram[p]; c1 = ram[(u16)(p + 1)]; scb = RW (p + 3); acc += 5;
        if (c1 & 4) continue;
        nspr++;
        line = RW (p + 5); h0 = (int16_t)(RW (p + 7) - SR (4)); v0 = (int16_t)(RW (p + 9) - SR (6));
        p += 11; acc += 6; dep = (c1 >> 4) & 3;
        if (dep >= 1) { hsize = RW (p); vsize = RW (p + 2); p += 4; acc += 4; }
        if (dep >= 2) { stretch = RW (p); p += 2; acc += 2; }
        if (dep >= 3) { tilt = RW (p); p += 2; acc += 2; }
        if (!(c1 & 8)) { for (i = 0; i < 8; i++) { u8 b = ram[(u16)(p + i)]; pen[i * 2] = b >> 4; pen[i * 2 + 1] = b & 15; } acc += 8; }
        bpp = (c0 >> 6) + 1; literal = c1 & 0x80; type = c0 & 7;
        q = (c1 & 1) ? ((c1 & 2) ? 2 : 3) : ((c1 & 2) ? 1 : 0);
        { int hq = 0, vq = 0, loop;
        for (loop = 0; loop < 4; loop++, q = (q + 1) & 3) {
            int hs = (q == 0 || q == 1) ? 1 : -1, vs = (q == 0 || q == 3) ? 1 : -1;
            int vacc, v, o; u16 hsz = hsize, vsz = vsize; int tacc = 0;
            if (c0 & 0x20) hs = -hs;
            if (c0 & 0x10) vs = -vs;
            if (!loop) { hq = hs; vq = vs; }
            vacc = vs == 1 ? SR (0x2A) & 0xFF : 0;
            v = v0; if (vs != vq) v += vs;
            for (;;) {
                int ph;
                if (++guard > 5000) { fprintf (stderr, "runaway sprite scb=%04x\n", scb); goto out; }
                vacc += vsz; ph = vacc >> 8; vacc &= 0xFF;
                o = linit (line);
                if (o == 1) { line++; break; }
                if (o == 0) { loop = 4; break; }
                while (ph-- > 0) {
                    if (vs == 1 ? v >= 102 : v < 0) break;
                    if (v >= 0 && v < 102) {
                        int hacc = hs == 1 ? SR (0x28) & 0xFF : 0, h = h0 + (tacc >> 8), px, on = 0, lastb = -1;
                        if (hs != hq) h += hs;
                        linit (line);
                        while ((px = lpixel ()) != LEND) {
                            int w; hacc += hsz; w = hacc >> 8; hacc &= 0xFF;
                            while (w-- > 0) {
                                if (h >= 0 && h < 160) {
                                    int draw = type <= 1 || (px != 0 && !(type == 7 && px == 14) && !(type == 3 && px == 15) && !(type == 2 && px >= 14));
                                    on = 1;
                                    if (draw) {
                                        u8 *d = &ram[(u16)(vid + v * 80 + (h >> 1))];
                                        if (type == 6) px ^= (h & 1) ? *d & 15 : *d >> 4;
                                        if (h & 1) *d = (*d & 0xF0) | px; else *d = (*d & 0x0F) | (px << 4);
                                        if ((h >> 1) != lastb) { acc += 2; lastb = h >> 1; }
                                    }
                                } else if (on) goto eol;
                                h += hs;
                            }
                        }
                        eol: ;
                    }
                    v += vs;
                    if (dep >= 2) hsz += stretch;
                    if (dep >= 3) tacc += (int16_t)tilt;
                }
                line += o;
            }
            }
        }
    }
out:
    suzy_done = now + (u64)acc * 4;
    sprticks += (u64)acc * 4;
}

static u64 mulready; static int mulwarn; static u16 pc;
/* ---- memory map ---------------------------------------------------- */
static u8 rd (u16 a)
{
    if (a >= 0xFC00 && a < 0xFD00 && !(mapctl & 1)) {
        a &= 0xFF;
        if (a == 0x92) return (now < suzy_done) ? 1 : 0;
        if (a == 0xB0) return joy & 0xFF;
        if (a == 0xB1) return (joy >> 8) & 1;
        if (a == 0xB2) return cart_read ();
        if (a >= 0x60 && a <= 0x63 && now + 10 < mulready && mulwarn < 5) { mulwarn++; fprintf (stderr, "product read too early at pc=%04x\n", pc); }
        return suzy[a];
    }
    if (a >= 0xFD00 && a < 0xFE00 && !(mapctl & 2)) {
        a &= 0xFF;
        if (a == 0x80 || a == 0x81) return irq;
        if (a == 0x88) return 1;
        if (a == 0x8B) return iodat;
        if (a == 0x8C) return 0xA0;
        return mikey[a];
    }
    return ram[a];
}
static void domul (void)
{
    mulready = now + 6 * 5 + 44;
    u32 r = (u32)SR (0x54) * SR (0x52);
    suzy[0x60] = r; suzy[0x61] = r >> 8; suzy[0x62] = r >> 16; suzy[0x63] = r >> 24;
}
static void dodiv (void)
{
    u32 n = SR (0x60) | ((u32)SR (0x62) << 16), d = SR (0x56), r, m;
    if (d) { r = n / d; m = n % d; } else { r = 0xFFFFFFFF; m = 0; }
    suzy[0x52] = r; suzy[0x53] = r >> 8; suzy[0x54] = r >> 16; suzy[0x55] = r >> 24;
    suzy[0x6C] = m; suzy[0x6D] = m >> 8; suzy[0x6E] = suzy[0x6F] = 0;
}
static u32 wpaddr = 0x10000;
static void wr (u16 a, u8 v)
{
    if (a >= 0xFC00 && a < 0xFD00 && !(mapctl & 1)) {
        a &= 0xFF; suzy[a] = v;
        if (a < 0x30 && !(a & 1)) suzy[a + 1] = 0;
        switch (a) {
            case 0x52: case 0x54: case 0x56: case 0x60: case 0x62: case 0x6C: case 0x6E: suzy[a + 1] = 0; break;
            case 0x55: domul (); break;
            case 0x63: dodiv (); advance (300); break;
            case 0x91: if (v & 1) sprites (); break;
            case 0x92: if (v & 0x80) { static int w; if (!w++) fprintf (stderr, "signed math used at %04x\n", pc); } break;
        }
        return;
    }
    if (a >= 0xFD00 && a < 0xFE00 && !(mapctl & 2)) {
        a &= 0xFF;
        switch (a) {
            case 0x80: irq &= ~v; return;
            case 0x81: irq |= v; return;
            case 0x87: { int s = v & 1; if (s && !strobe) { cshift = (cshift << 1) | ((iodat >> 1) & 1); } strobe = s; if (s) ccount = 0; mikey[a] = v; return; }
            case 0x8B: iodat = v; return;
            case 0x91: { u64 lim = now + 16 * 20000;
                while (!irq && now < lim) { if (suzy_done > now) { advance (suzy_done - now > 16 ? 16 : (u32)(suzy_done - now)); } else break; }
                return; }
            case 0x94: dispadr = (dispadr & 0xFF00) | v; return;
            case 0x95: dispadr = (dispadr & 0x00FF) | (v << 8); return;
        }
        mikey[a] = v;
        if (a < 0x20 && (a & 3) == 1 && (v & 0x40)) mikey[a + 2] &= ~8;
        return;
    }
    if (a == 0xFFF9) { mapctl = v; return; }
    if (a == wpaddr) printf ("write %04x=%02x pc=%04x\n", a, v, pc);
    ram[a] = v;
}

/* ---- 65C02 --------------------------------------------------------- */
static u8 A, X, Y, S, P;
#define C 1
#define Z 2
#define I 4
#define D 8
#define B 16
#define V 64
#define N 128
static u8 nz (u8 v) { P = (P & ~(N | Z)) | (v & N) | (v ? 0 : Z); return v; }
static void push (u8 v) { ram[0x100 | S--] = v; }
static u8 pop (void) { return ram[0x100 | ++S]; }
static const u8 cyc[256] = {
 7,6,2,1,5,3,5,5,3,2,2,1,6,4,6,5, 2,5,5,1,5,4,6,5,2,4,2,1,6,4,6,5,
 6,6,2,1,3,3,5,5,4,2,2,1,4,4,6,5, 2,5,5,1,4,4,6,5,2,4,2,1,4,4,6,5,
 6,6,2,1,3,3,5,5,3,2,2,1,3,4,6,5, 2,5,5,1,4,4,6,5,2,4,3,1,8,4,6,5,
 6,6,2,1,3,3,5,5,4,2,2,1,6,4,6,5, 2,5,5,1,4,4,6,5,2,4,4,1,6,4,6,5,
 3,6,2,1,3,3,3,5,2,2,2,1,4,4,4,5, 2,6,5,1,4,4,4,5,2,5,2,1,4,5,5,5,
 2,6,2,1,3,3,3,5,2,2,2,1,4,4,4,5, 2,5,5,1,4,4,4,5,2,4,2,1,4,4,4,5,
 2,6,2,1,3,3,5,5,2,2,2,1,4,4,6,5, 2,5,5,1,4,4,6,5,2,4,3,1,4,4,7,5,
 2,6,2,1,3,3,5,5,2,2,2,1,4,4,6,5, 2,5,5,1,4,4,6,5,2,4,4,1,4,4,7,5 };
static int xtra;
static u16 fw (void) { u16 v = rd (pc) | (rd (pc + 1) << 8); pc += 2; return v; }
static u16 zw (u8 z) { return ram[z] | (ram[(u8)(z + 1)] << 8); }
static void adc (u8 v)
{
    int c = P & C;
    if (P & D) {
        int l = (A & 15) + (v & 15) + c, h = (A >> 4) + (v >> 4);
        if (l > 9) { l += 6; h++; } if (h > 9) h += 6;
        P = (P & ~C) | (h > 15 ? C : 0); A = nz ((h << 4) | (l & 15)); xtra++;
    } else { int r = A + v + c; P = (P & ~(C | V)) | (r > 255 ? C : 0) | ((~(A ^ v) & (A ^ r) & 0x80) ? V : 0); A = nz ((u8)r); }
}
static void sbc (u8 v)
{
    if (P & D) {
        int c = !(P & C), l = (A & 15) - (v & 15) - c, h = (A >> 4) - (v >> 4);
        if (l < 0) { l += 10; h--; } P &= ~C; if (h < 0) h += 10; else P |= C;
        A = nz ((h << 4) | (l & 15)); xtra++;
    } else adc (v ^ 0xFF);
}
static void cmpr (u8 r, u8 v) { P = (P & ~C) | (r >= v ? C : 0); nz (r - v); }
static u8 asl (u8 v) { P = (P & ~C) | (v >> 7); return nz (v << 1); }
static u8 lsr (u8 v) { P = (P & ~C) | (v & 1); return nz (v >> 1); }
static u8 rol (u8 v) { int c = P & C; P = (P & ~C) | (v >> 7); return nz ((v << 1) | c); }
static u8 ror (u8 v) { int c = P & C; P = (P & ~C) | (v & 1); return nz ((v >> 1) | (c << 7)); }
static void br (int t) { int8_t o = (int8_t)rd (pc++); if (t) { u16 n = pc + o; xtra += 1 + ((n ^ pc) > 255); pc = n; } }
static u16 ixa (u16 b, u8 i) { u16 a = b + i; if ((a ^ b) & 0xFF00) xtra++; return a; }

static u16 hist[64]; static u32 histn;         /* the last jumps: from, to */
static void crash (void)
{
    u32 k;
    for (k = histn > 64 ? histn - 64 : 0; k != histn; k++) fprintf (stderr, "%04x ", hist[k & 63]);
    fprintf (stderr, "\n");
    exit (3);
}

static int step (void)
{
    u8 op; u16 a = 0; int m;
    if (irq && !(P & I)) {
        push (pc >> 8); push ((u8)pc); push ((P & ~B) | 0x20); P = (P | I) & ~D;
        pc = ram[0xFFFE] | (ram[0xFFFF] << 8); return 7;
    }
    op = rd (pc++); xtra = 0;
    if ((op & 0x0F) == 0x0F) { u8 z = rd (pc++); int b = (op >> 4) & 7; br (((ram[z] >> b) & 1) == (op >> 7)); return 5 + xtra; }
    if ((op & 0x0F) == 0x07) { u8 z = rd (pc++); int b = (op >> 4) & 7; if (op & 0x80) ram[z] |= 1 << b; else ram[z] &= ~(1 << b); return 5; }
    /* group 1 and friends */
    if ((op & 3) == 1 || (op & 0x1F) == 0x12) {
        m = (op >> 2) & 7;
        if ((op & 0x1F) == 0x12) a = zw (rd (pc++));
        else switch (m) {
            case 0: a = zw ((u8)(rd (pc++) + X)); break;
            case 1: a = rd (pc++); break;
            case 2: if (op == 0x89) { P = (P & ~Z) | ((A & rd (pc++)) ? 0 : Z); return 2; } a = pc++; break;
            case 3: a = fw (); break;
            case 4: a = ixa (zw (rd (pc++)), Y); if (op == 0x91) xtra = 0; break;
            case 5: a = (u8)(rd (pc++) + X); break;
            case 6: a = ixa (fw (), Y); if (op == 0x99) xtra = 0; break;
            case 7: a = ixa (fw (), X); if (op == 0x9D) xtra = 0; break;
        }
        switch (op >> 5) {
            case 0: A = nz (A | rd (a)); break;
            case 1: A = nz (A & rd (a)); break;
            case 2: A = nz (A ^ rd (a)); break;
            case 3: adc (rd (a)); break;
            case 4: wr (a, A); break;
            case 5: A = nz (rd (a)); break;
            case 6: cmpr (A, rd (a)); break;
            case 7: sbc (rd (a)); break;
        }
        return cyc[op] + xtra;
    }
    if ((op & 7) == 6) {                /* shifts, inc/dec, stx/ldx */
        m = (op >> 3) & 3;
        { int idx = ((op & 0xC0) == 0x80) ? Y : X;
          switch (m) { case 0: a = rd (pc++); break; case 1: a = fw (); break;
                       case 2: a = (u8)(rd (pc++) + idx); break;
                       case 3: if (op == 0x9E) { a = fw () + X; wr (a, 0); return 5; } a = ixa (fw (), idx); break; } }
        switch (op >> 5) {
            case 0: wr (a, asl (rd (a))); break;
            case 1: wr (a, rol (rd (a))); break;
            case 2: wr (a, lsr (rd (a))); break;
            case 3: wr (a, ror (rd (a))); break;
            case 4: wr (a, X); break;
            case 5: X = nz (rd (a)); break;
            case 6: wr (a, nz (rd (a) - 1)); break;
            case 7: wr (a, nz (rd (a) + 1)); break;
        }
        return cyc[op] + xtra;
    }
    if ((op & 0x1F) == 0x10) {
        static const u8 f[4] = { N, V, C, Z };
        br (!!(P & f[op >> 6]) == ((op >> 5) & 1)); return 2 + xtra;
    }
    switch (op) {
        case 0x00: { static int w; if (w++ < 5) fprintf (stderr, "BRK at %04x\n", pc - 1); crash (); }
        case 0x20: { u16 t = fw (); u16 r = pc - 1; push (r >> 8); push ((u8)r); pc = t; break; }
        case 0x40: P = pop (); pc = pop (); pc |= pop () << 8; break;
        case 0x60: pc = pop (); pc |= pop () << 8; pc++; break;
        case 0x80: br (1); return 2 + xtra;
        case 0x08: push (P | 0x30); break;
        case 0x28: P = pop (); break;
        case 0x48: push (A); break;
        case 0x68: A = nz (pop ()); break;
        case 0xDA: push (X); break; case 0xFA: X = nz (pop ()); break;
        case 0x5A: push (Y); break; case 0x7A: Y = nz (pop ()); break;
        case 0x18: P &= ~C; break; case 0x38: P |= C; break;
        case 0x58: P &= ~I; break; case 0x78: P |= I; break;
        case 0xB8: P &= ~V; break; case 0xD8: P &= ~D; break; case 0xF8: P |= D; break;
        case 0x88: Y = nz (Y - 1); break; case 0xC8: Y = nz (Y + 1); break;
        case 0xCA: X = nz (X - 1); break; case 0xE8: X = nz (X + 1); break;
        case 0x1A: A = nz (A + 1); break; case 0x3A: A = nz (A - 1); break;
        case 0x8A: A = nz (X); break; case 0x98: A = nz (Y); break;
        case 0xAA: X = nz (A); break; case 0xA8: Y = nz (A); break;
        case 0xBA: X = nz (S); break; case 0x9A: S = X; break;
        case 0x0A: A = asl (A); break; case 0x2A: A = rol (A); break;
        case 0x4A: A = lsr (A); break; case 0x6A: A = ror (A); break;
        case 0xEA: break;
        case 0x4C: pc = fw (); break;
        case 0x6C: a = fw (); pc = rd (a) | (rd (a + 1) << 8); break;
        case 0x7C: a = fw () + X; pc = rd (a) | (rd (a + 1) << 8); break;
        case 0xA2: X = nz (rd (pc++)); break; case 0xA0: Y = nz (rd (pc++)); break;
        case 0xA4: Y = nz (ram[rd (pc++)]); break; case 0xB4: Y = nz (ram[(u8)(rd (pc++) + X)]); break;
        case 0xAC: Y = nz (rd (fw ())); break; case 0xBC: a = ixa (fw (), X); Y = nz (rd (a)); break;
        case 0x84: wr (rd (pc++), Y); break; case 0x94: a = (u8)(rd (pc++) + X); wr (a, Y); break;
        case 0x8C: a = fw (); wr (a, Y); break;
        case 0x64: wr (rd (pc++), 0); break; case 0x74: a = (u8)(rd (pc++) + X); wr (a, 0); break;
        case 0x9C: a = fw (); wr (a, 0); break;
        case 0xC0: cmpr (Y, rd (pc++)); break; case 0xC4: cmpr (Y, ram[rd (pc++)]); break; case 0xCC: cmpr (Y, rd (fw ())); break;
        case 0xE0: cmpr (X, rd (pc++)); break; case 0xE4: cmpr (X, ram[rd (pc++)]); break; case 0xEC: cmpr (X, rd (fw ())); break;
        case 0x24: a = rd (pc++); goto bit; case 0x2C: a = fw (); goto bit;
        case 0x34: a = (u8)(rd (pc++) + X); goto bit; case 0x3C: a = fw () + X; goto bit;
        bit: { u8 v = rd (a); P = (P & ~(N | V | Z)) | (v & 0xC0) | ((v & A) ? 0 : Z); } break;
        case 0x04: a = rd (pc++); goto tsb; case 0x0C: a = fw ();
        tsb: { u8 v = rd (a); P = (P & ~Z) | ((v & A) ? 0 : Z); wr (a, v | A); } break;
        case 0x14: a = rd (pc++); goto trb; case 0x1C: a = fw ();
        trb: { u8 v = rd (a); P = (P & ~Z) | ((v & A) ? 0 : Z); wr (a, v & ~A); } break;
        default: fprintf (stderr, "bad opcode %02x at %04x\n", op, pc - 1); crash ();
    }
    return cyc[op] + xtra;
}

/* ---- labels, profile ----------------------------------------------- */
typedef struct { u16 a; char n[64]; u64 t; } Lab;
static Lab lab[20000]; static int nlab, prof; static int owner[65536];
static u32 dmafrac;
static int cmp (const void *a, const void *b) { return ((Lab *)a)->a - ((Lab *)b)->a; }
static int cmpt (const void *a, const void *b) { u64 x = ((Lab *)a)->t, y = ((Lab *)b)->t; return x < y ? 1 : x > y ? -1 : 0; }
static int addr (const char *s)
{
    int i; for (i = 0; i < nlab; i++) if (!strcmp (lab[i].n, s) || (lab[i].n[0] == '_' && !strcmp (lab[i].n + 1, s))) return lab[i].a;
    return (int)strtol (s, 0, 16);
}
static u64 totalprof;
static void exec1 (void)
{
    u64 t0 = now; u16 p = pc; int c;
    c = step ();
    if ((u16)(pc - p) > 3) { hist[histn++ & 63] = p; hist[histn++ & 63] = pc; }
    u32 t = c * 5; dmafrac += t * 126; t += dmafrac / 1000; dmafrac %= 1000;
    advance (t);
    if (prof) { lab[owner[p]].t += now - t0; totalprof += now - t0; }
}
static void runframes (int n) { u32 e = frames + n; while (frames != e) exec1 (); }

/* ---- PNG ----------------------------------------------------------- */
static u32 crct[256];
static u32 crc (u32 c, const u8 *p, u32 n) { while (n--) c = crct[(c ^ *p++) & 255] ^ (c >> 8); return c; }
static void be (u8 *p, u32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk (FILE *f, const char *t, const u8 *d, u32 n)
{
    u8 b[4]; u32 c; be (b, n); fwrite (b, 1, 4, f); fwrite (t, 1, 4, f); fwrite (d, 1, n, f);
    c = crc (crc (0xFFFFFFFF, (const u8 *)t, 4), d, n) ^ 0xFFFFFFFF; be (b, c); fwrite (b, 1, 4, f);
}
static void shot (const char *fn, int s)
{
    int w = 160 * s, h = 102 * s, x, y; u32 rl = w * 3 + 1, raw = rl * h, i, k = 0, a = 1, b = 0;
    u8 *r = malloc (raw), *z = malloc (raw + raw / 65000 * 5 + 64), hd[13]; FILE *f;
    for (i = 0; i < 256; i++) { u32 c = i; int j; for (j = 0; j < 8; j++) c = c & 1 ? 0xEDB88320 ^ (c >> 1) : c >> 1; crct[i] = c; }
    for (y = 0; y < h; y++) { r[y * rl] = 0; for (x = 0; x < w; x++) {
        int px = x / s, v = ram[(u16)(dispadr + (y / s) * 80 + px / 2)]; u8 *o = r + y * rl + 1 + x * 3;
        v = px & 1 ? v & 15 : v >> 4;
        { u8 *q = rowpal[y / s][px / 10]; o[0] = (q[16 + v] & 15) * 17; o[1] = (q[v] & 15) * 17; o[2] = (q[16 + v] >> 4) * 17; } } }
    z[k++] = 0x78; z[k++] = 1;
    for (i = 0; i < raw;) { u32 n = raw - i > 65000 ? 65000 : raw - i; z[k++] = i + n == raw; z[k++] = n; z[k++] = n >> 8; z[k++] = ~n; z[k++] = (~n) >> 8; memcpy (z + k, r + i, n); k += n; i += n; }
    for (i = 0; i < raw; i++) { a = (a + r[i]) % 65521; b = (b + a) % 65521; }
    be (z + k, (b << 16) | a); k += 4;
    f = fopen (fn, "wb"); if (!f) { perror (fn); exit (1); }
    fwrite ("\x89PNG\r\n\x1a\n", 1, 8, f); be (hd, w); be (hd + 4, h); hd[8] = 8; hd[9] = 2; hd[10] = hd[11] = hd[12] = 0;
    chunk (f, "IHDR", hd, 13); chunk (f, "IDAT", z, k); chunk (f, "IEND", z, 0); fclose (f); free (r); free (z);
}
static void wavhdr (void)
{
    u8 h[44] = "RIFF....WAVEfmt \x10\0\0\0\1\0\1\0"; u32 n = wavn * 2, r = 20000, x = n + 36;
    memcpy (h + 4, &x, 4); memcpy (h + 24, &r, 4); r *= 2; memcpy (h + 28, &r, 4); h[32] = 2; h[34] = 16; memcpy (h + 36, "data", 4); memcpy (h + 40, &n, 4);
    fseek (wav, 0, SEEK_SET); fwrite (h, 1, 44, wav); fclose (wav); wav = 0;
}

int main (int argc, char **argv)
{
    FILE *f; u8 hdr[64]; char ln[512]; int i;
    if (argc < 2) { fprintf (stderr, "usage: lynxtest game.lnx [labels] < script\n"); return 1; }
    f = fopen (argv[1], "rb"); if (!f) { perror (argv[1]); return 1; }
    if (fread (hdr, 1, 64, f) != 64 || memcmp (hdr, "LYNX", 4)) { fprintf (stderr, "not a .lnx\n"); return 1; }
    cartsize = fread (cart, 1, sizeof cart, f); fclose (f);
    blk = hdr[4] | (hdr[5] << 8); if (!blk) blk = 1024;
    lab[nlab].a = 0; strcpy (lab[nlab++].n, "(start)");
    if (argc > 2 && (f = fopen (argv[2], "r"))) {
        unsigned a; char n[200];
        while (fgets (ln, sizeof ln, f)) if (sscanf (ln, "al %x .%199s", &a, n) == 2 && nlab < 20000 && a < 0xFC00 && n[0] != '@' && !(n[0] == 'L' && strlen (n) == 5)) {
            lab[nlab].a = a; snprintf (lab[nlab++].n, 64, "%s", n); }
        fclose (f); qsort (lab, nlab, sizeof (Lab), cmp);
    }
    { int j = 0; for (i = 0; i < 65536; i++) { while (j + 1 < nlab && lab[j + 1].a <= i) j++; owner[i] = j; } }
    { u8 *d = cart + 203; u32 off = d[0] * blk + d[1] + (d[2] << 8); u16 dst = d[4] | (d[5] << 8); u32 len = d[6] | (d[7] << 8);
      for (i = 0; i < 0x10000; i++) ram[i] = (u8)(i * 7 + 0x55);      /* RAM is not zero at power-on */
      memcpy (ram + dst, cart + off, len); pc = dst; }
    P = I | 0x20; S = 0xFF; mikey[0x01] = 0x18; mikey[0x00] = 0x9E; mikey[0x09] = 0x1F; mikey[0x08] = 0x68; usnext = 16; dispadr = 0x2000;
    while (fgets (ln, sizeof ln, stdin)) {
        char c[32] = "", a[256] = ""; int n = 0, k;
        if (sscanf (ln, "%31s %255s%n", c, a, &n) < 1 || c[0] == '#') continue;
        if (!strcmp (c, "run")) runframes (atoi (a));
        else if (!strcmp (c, "joy")) joy = (int)strtol (a, 0, 16);
        else if (!strcmp (c, "shot")) { int s = 3; sscanf (ln + n, "%d", &s); shot (a, s); }
        else if (!strcmp (c, "peek")) { int q = addr (a), m = 1; sscanf (ln + n, "%d", &m); printf ("%s:", a); for (k = 0; k < m; k++) printf (" %02x", ram[(u16)(q + k)]); puts (""); }
        else if (!strcmp (c, "poke")) { int q = addr (a); char *p = ln + n; unsigned v; int u; while (sscanf (p, "%x%n", &v, &u) == 1) { ram[(u16)q++] = v; p += u; } }
        else if (!strcmp (c, "watch")) wpaddr = addr (a);
        else if (!strcmp (c, "until")) { int q = addr (a), m = 600; unsigned v = 0; sscanf (ln + n, "%x %d", &v, &m); { u32 e = frames + m; while (ram[q] != v && frames < e) exec1 (); } if (ram[q] != v) printf ("until %s: timed out (%02x)\n", a, ram[q]); }
        else if (!strcmp (c, "fps")) { int q = addr (a), m = 120, ch = 0; u32 e; u64 s0 = sprticks, t0 = now; u32 n0 = nspr; sscanf (ln + n, "%d", &m); e = frames + m;
            while (frames < e) { exec1 (); if (pc == q) ch++; }
            printf ("fps %.1f  (suzy %.1f ms/frame, %.0f sprites/frame)\n", ch * 16e6 / (now - t0), ch ? (sprticks - s0) / 16e3 / ch : 0, ch ? (double)(nspr - n0) / ch : 0); }
        else if (!strcmp (c, "prof")) { prof = 1; totalprof = 0; for (k = 0; k < nlab; k++) lab[k].t = 0; }
        else if (!strcmp (c, "endprof")) { static Lab t[20000]; prof = 0; memcpy (t, lab, sizeof lab); qsort (t, nlab, sizeof (Lab), cmpt);
            for (k = 0; k < 30 && t[k].t; k++) printf ("%5.1f%% %7.2f ms/s  %04x %s\n", 100.0 * t[k].t / totalprof, 1000.0 * t[k].t / totalprof, t[k].a, t[k].n); }
        else if (!strcmp (c, "wav")) { u8 z[44] = {0}; wav = fopen (a, "wb"); fwrite (z, 1, 44, wav); wavn = 0; }
        else if (!strcmp (c, "endwav")) wavhdr ();
        else if (!strcmp (c, "echo")) fputs (ln + 5, stdout);
        else fprintf (stderr, "unknown command: %s\n", c);
        fflush (stdout);
    }
    return 0;
}
