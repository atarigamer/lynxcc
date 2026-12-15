/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Compiler-audit corpus (design/LYNX_COMPILER_AUDIT_DESIGN.md sec. T7).
**
** Zero page locals (design/LYNX_LLVMMOS_GAP_DESIGN.md G3): with -Or the
** compiler keeps hot auto locals and parameters in the callee-saved
** "zplocals" pool, after reading the function body ahead to find the ones
** whose address is taken. Each test below exercises one way that could go
** wrong: an address-taken local that the scan must keep on the stack,
** recursion and calls between functions that share pool slots, setjmp and
** longjmp across promoted locals, more locals than the pool holds, and
** mixed register/promoted parameters.
*/

#include <setjmp.h>
#include "audit.h"

volatile u8 zpl_seed = 3;

#define ADDR(v) (&(v))

static void zpl_bump (u16* p, u8 n)
{
    u8 i;
    for (i = 0; i < n; ++i) {
        *p += i;
    }
}

/* Address-taken locals, spelled in the ways the scan has to recognise */
static u32 zpl_test_addr (void)
{
    u32 crc = 0;
    u16 a = zpl_seed, b = 7, c = 9, d = 11, e = 13;
    u16* p;
    u8 k;
    const char* s = "&k & a";               /* not an address-of */
    u8 small[2];                            /* arrays always stay on the stack */

    for (k = 0; k < 4; ++k) {
        zpl_bump (&a, k);
        zpl_bump (& b, k);
        zpl_bump (&(c), k);
        p = (u16*)&d;
        *p += k;
        zpl_bump (ADDR (e), k);             /* & hidden in a macro */
        crc = crcstep (crc, (u32) a);
        crc = crcstep (crc, (u32) b);
        crc = crcstep (crc, (u32) c);
        crc = crcstep (crc, (u32) d);
        crc = crcstep (crc, (u32) e);
        crc = crcstep (crc, (u32) (u8) s[k]);
        crc = crcstep (crc, (u32) (u16) (a & b));   /* binary & */
        small[k & 1] = (u8) (k + a);
        crc = crcstep (crc, (u32) small[k & 1]);
    }
    return crc;
}

/* Recursion: every level promotes the same locals into the same slots */
static u16 zpl_rec (u8 n, u16 acc)
{
    u16 t = acc;
    u8 i;
    if (n == 0) {
        return acc;
    }
    for (i = 0; i < n; ++i) {
        t = (u16) (t * 3u + i);
    }
    t = (u16) (t + zpl_rec ((u8) (n - 1), (u16) (t ^ 0x5A5Au)));
    for (i = 0; i < 2; ++i) {
        t = (u16) (t + n);              /* t must survive the call */
    }
    return t;
}

static u32 zpl_test_recursion (void)
{
    u32 crc = 0;
    u8 n;
    for (n = 0; n < 6; ++n) {
        crc = crcstep (crc, (u32) zpl_rec ((u8) (n + zpl_seed), n));
    }
    return crc;
}

/* setjmp/longjmp: the caller's promoted locals must come back intact */
static jmp_buf zpl_jb;

static void zpl_thrower (u8 n)
{
    u16 x = 0x1234u, y = 0x4321u;
    u8 i;
    for (i = 0; i < n; ++i) {
        x = (u16) (x + y);
        y = (u16) (y ^ x);
    }
    if (x & 1u) {
        longjmp (zpl_jb, (int) (x | 1u));
    }
    longjmp (zpl_jb, 2);
}

static u32 zpl_catch (u8 n)
{
    u16 keep = (u16) (0xBEEFu + n), more = (u16) (n * 7u);
    u8 j;
    int r;
    for (j = 0; j < 3; ++j) {
        keep = (u16) (keep + more);
    }
    r = setjmp (zpl_jb);
    if (r == 0) {
        zpl_thrower (n);
    }
    return ((u32) keep << 16) ^ (u32) more ^ (u32) (u16) r;
}

static u32 zpl_test_setjmp (void)
{
    u32 crc = 0;
    u16 outer = 0xC0DEu;
    u8 n;
    for (n = 0; n < 5; ++n) {
        crc = crcstep (crc, zpl_catch ((u8) (n + zpl_seed)));
        crc = crcstep (crc, (u32) outer);
        outer = (u16) (outer + n);
    }
    return crc;
}

/* More hot locals than the 32 byte pool holds */
static u32 zpl_test_overflow (void)
{
    u32 crc = 0;
    u32 l0 = 1, l1 = 2, l2 = 3, l3 = 4, l4 = 5;
    u16 w0 = 6, w1 = 7, w2 = 8, w3 = 9, w4 = 10, w5 = 11;
    u8 b0 = 12, b1 = 13, b2 = 14, b3 = 15;
    u8 k;
    for (k = 0; k < 5; ++k) {
        l0 += k; l1 ^= l0; l2 += l1; l3 -= l2; l4 ^= l3 << 3;
        w0 += k; w1 ^= w0; w2 += w1; w3 -= w2; w4 ^= w3; w5 += w4;
        b0 += k; b1 ^= b0; b2 += b1; b3 -= b2;
    }
    crc = crcstep (crc, l0); crc = crcstep (crc, l1); crc = crcstep (crc, l2);
    crc = crcstep (crc, l3); crc = crcstep (crc, l4);
    crc = crcstep (crc, w0); crc = crcstep (crc, w1); crc = crcstep (crc, w2);
    crc = crcstep (crc, w3); crc = crcstep (crc, w4); crc = crcstep (crc, w5);
    crc = crcstep (crc, b0); crc = crcstep (crc, b1); crc = crcstep (crc, b2);
    crc = crcstep (crc, b3);
    return crc;
}

/* Parameters: promoted, register, and plain ones side by side */
static u16 zpl_params (u16 a, register u8 b, u8 c, i16 d)
{
    u8 i;
    u16 s = 0;
    for (i = 0; i < c; ++i) {
        s = (u16) (s + a + b + (u16) d);
        a = (u16) (a >> 1);
        b = (u8) (b + 3);
        d = (i16) (d - 5);
    }
    return s;
}

static u16 zpl_fast (u8 n, u16 x)
{
    u8 i;
    for (i = 0; i < n; ++i) {
        x = (u16) (x * 5u + i);
    }
    return x;
}

static u32 zpl_test_params (void)
{
    u32 crc = 0;
    u8 k;
    for (k = 0; k < 4; ++k) {
        crc = crcstep (crc, (u32) zpl_params ((u16) (0x8000u + k), k, (u8) (k + zpl_seed), (i16) -k));
        crc = crcstep (crc, (u32) zpl_fast ((u8) (k + 2), (u16) (k * 0x111u)));
    }
    return crc;
}

u32 t_zp_locals (void)
{
    u32 crc = 0;
    crc = crcstep (crc, zpl_test_addr ());
    crc = crcstep (crc, zpl_test_recursion ());
    crc = crcstep (crc, zpl_test_setjmp ());
    crc = crcstep (crc, zpl_test_overflow ());
    crc = crcstep (crc, zpl_test_params ());
    return crc;
}
