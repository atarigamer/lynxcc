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
** Shapes of the N1-N4 optimiser passes (design/LYNX_LLVMMOS_GAP_DESIGN.md
** section 17):
**   N1  byte results of int arithmetic: x*3..x*10, +/- constants (also
**       above 127 and 255), (i8)(*a - *b);
**   N2  p++ / p-- on pointers in zero page used through the old value:
**       steps of 1, 2 and 4 bytes, both directions, across page
**       boundaries, a pointer used after the step in the same statement;
**   N3  long add/sub/and/or/xor with a static, global or zero page left
**       operand, long += / -= on each, a computed left operand (saved to
**       ptr1/ptr2 at -Oi);
**   N4  compares whose 0/1 result is merged before the test
**       (j < 63 - i), a carry turned into 0/1 and tested.
*/

#include "audit.h"

volatile u8 no_seed = 0xB7;

static u8  no_buf[300];
static u8  no_dst[300];
static u16 no_w[140];
static u32 no_l[40];

u32 no_glong;
static u32 no_slong;

/* N1 ------------------------------------------------------------------ */

static u8 no_mul (u8 s)
{
    u8 a = (u8) (s * 3u);
    u8 b = (u8) (s * 5u + 17u);
    u8 c = (u8) (s * 6u - 1u);
    u8 d = (u8) (s * 7u + 200u);
    u8 e = (u8) (s * 9u - 130u);
    u8 f = (u8) (s * 10u + 3u);
    s = (u8) (s * 5u + 17u);
    return (u8) (a ^ b ^ c ^ d ^ e ^ f ^ s);
}

static i8 no_diff (const char* a, const char* b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return (i8) (*a - *b);
}

/* N2 ------------------------------------------------------------------ */

static void no_copy (u8* d, const u8* s, u16 n)
{
    while (n--) *d++ = *s++;
}

static u16 no_copyz (char* d, const char* s)
{
    char* d0 = d;
    while ((*d++ = *s++) != 0) ;
    return (u16) (d - d0);
}

static void no_back (u8* e, u16 n, u8 v)
{
    while (n--) { *e-- = v; v = (u8) (v + 3u); }
}

static u16 no_wsum (const u16* p, u8 n)
{
    u16 s = 0;
    while (n--) s = (u16) (s + *p++);
    return s;
}

static u32 no_lsum (const u32* p, u8 n)
{
    u32 s = 0;
    while (n--) s += *p++;
    return s;
}

static u8 no_swap (u8* s, u8* e)
{
    u8 k = 0;
    while (s < e) { u8 t = *s; *s++ = *e; *e-- = t; ++k; }
    return k;
}

static u16 no_after (u8* p)
{
    u8 a = *p++;
    u8 b = *p++;
    return (u16) (a + b + *p);
}

/* N3 ------------------------------------------------------------------ */

static u32 no_xorshift (u32 x, u8 n)
{
    u32 acc = 0;
    while (n--) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        acc += x;
        acc -= x >> 3;
    }
    return acc;
}

static u32 no_longmix (u8 k)
{
    u32 a = (u32) k * 0x01020304UL;
    no_glong = 0x89ABCDEFUL - a;
    no_slong = a ^ 0x5555AAAAUL;
    no_glong += a;
    no_slong -= no_glong;
    a = no_glong - (no_slong & 0x0F0F0F0FUL);
    a = no_slong | (a + 0x7FFFFFFFUL);
    a = (a * 3u) + no_buf[k];
    no_glong ^= a;
    return a + no_glong - no_slong;
}

/* The pushed long comes from either arm of a ?: (a label on the push) */
static u32 no_merge (u32 x, u32 y, u8 k)
{
    u32 r = (k ? x : y) ^ 0x86BBBB88UL;
    r += (k & 1u ? y : x) - 0x01000001UL;
    return r;
}

/* N4 ------------------------------------------------------------------ */

static u16 no_bubble (u8* a, u8 n)
{
    u8 i, j;
    u16 swaps = 0;
    for (i = 0; i < (u8) (n - 1u); ++i) {
        for (j = 0; j < (u8) (n - 1u) - i; ++j) {
            if (a[j] > a[j + 1]) {
                u8 t = a[j]; a[j] = a[j + 1]; a[j + 1] = t;
                ++swaps;
            }
        }
    }
    return swaps;
}

/* N5: byte-indexed loads and stores without ptr1 */
static void no_sw (u8 j)
{
    u8 t = no_dst[j];
    no_dst[j] = no_dst[j + 1];
    no_dst[j + 1] = t;
}

static const u8 no_prog[] = { 1, 7, 2, 9, 3, 4, 2, 5, 0 };

static u16 no_interp (u8 seed)
{
    u8 pc = 0, op;
    u16 acc = seed;
    do {
        op = no_prog[pc++];
        switch (op) {
            case 1: acc += no_prog[pc++]; break;
            case 2: acc <<= 1; break;
            case 3: acc ^= 0x5A5Au; break;
            case 4: acc -= no_buf[(u8) acc]; break;
            case 5: no_dst[(u8) acc] = (u8) (no_dst[pc] + seed); break;
            default: acc += op; break;
        }
    } while (op != 0);
    return acc;
}

/* N6: parameters promoted to zero page, swapped before the entry push */
static u8 no_ps1 (u8 a, u8 b)
{
    u8 i, s = 0;
    for (i = 0; i < b; ++i) {
        s = (u8) (s + no_buf[i] + a);
    }
    return s;
}

static u16 no_ps2 (u16 n)
{
    u16 s = 0;
    while (n) {
        s += n;
        --n;
    }
    return s;
}

static u8 no_psreg (register u8 x, u8 y)
{
    u8 r = 0;
    while (y--) {
        r = (u8) (r + x);
        x = (u8) (x * 3u + 1u);
    }
    return r;
}

static u16 no_psrec (u8 n, u16 acc)
{
    if (n == 0) {
        return acc;
    }
    return (u16) (no_psrec ((u8) (n - 1u), (u16) (acc * 3u + n)) + n);
}

static u16 no_cmps (i16 x, u8 y)
{
    u16 r = 0;
    i16 i;
    for (i = -3; i < 4; ++i) {
        if (y < x - i) r = (u16) (r + 1u);
        if (y >= 100 - i) r = (u16) (r + 2u);
        if ((i16) y > x + i) r = (u16) (r + 4u);
    }
    return r;
}

u32 t_narrow_ops (void)
{
    u32 crc = 0;
    u16 i;
    u8 k;
    u8 v = no_seed;

    for (i = 0; i < 300u; ++i) {
        v = (u8) (v * 5u + 1u);
        no_buf[i] = (u8) (v | 1u);
    }
    for (i = 0; i < 140u; ++i) {
        no_w[i] = (u16) (i * 0x0457u + v);
    }
    for (i = 0; i < 40u; ++i) {
        no_l[i] = (u32) i * 0x00810203UL + v;
    }

    for (k = 0; k < 255u; k = (u8) (k + 17u)) {
        crc = crcstep (crc, (u32) no_mul (k));
        crc = crcstep (crc, (u32) no_mul ((u8) (k + 128u)));
    }

    no_buf[299] = 0;
    crc = crcstep (crc, (u32) no_copyz ((char*) no_dst + 1, (const char*) no_buf + 2));
    crc = crcstep (crc, (u32) (u16) no_diff ((const char*) no_dst + 1,
                                             (const char*) no_buf + 2));
    no_dst[100] = (u8) (no_dst[100] + 1u);
    crc = crcstep (crc, (u32) (u16) no_diff ((const char*) no_dst + 1,
                                             (const char*) no_buf + 2));
    no_dst[100] = (u8) (no_dst[100] - 9u);
    crc = crcstep (crc, (u32) (u16) no_diff ((const char*) no_dst + 1,
                                             (const char*) no_buf + 2));

    no_copy (no_dst + 3, no_buf + 1, 290u);
    no_back (no_dst + 298, 280u, v);
    crc = crcstep (crc, (u32) no_swap (no_dst + 5, no_dst + 290));
    for (i = 0; i < 300u; i = (u16) (i + 7u)) {
        crc = crcstep (crc, (u32) no_dst[i]);
    }
    crc = crcstep (crc, (u32) no_wsum (no_w + 1, 130u));
    crc = crcstep (crc, no_lsum (no_l + 2, 37u));
    crc = crcstep (crc, (u32) no_after (no_buf + 254));

    crc = crcstep (crc, no_xorshift (0x92D68CA2UL ^ v, 20u));
    for (k = 0; k < 6u; ++k) {
        crc = crcstep (crc, no_longmix ((u8) (k * 41u)));
        crc = crcstep (crc, no_merge (0x12345678UL + k, 0xCAFEF00DUL, k));
    }

    for (k = 0; k < 40u; ++k) {
        no_dst[k] = (u8) (no_buf[k] ^ 0x5Au);
    }
    crc = crcstep (crc, (u32) no_bubble (no_dst, 40u));
    for (k = 0; k < 40u; k = (u8) (k + 3u)) {
        crc = crcstep (crc, (u32) no_dst[k]);
    }
    for (k = 0; k < 39u; k = (u8) (k + 2u)) {
        no_sw (k);
    }
    for (k = 0; k < 40u; ++k) {
        crc = crcstep (crc, (u32) no_dst[k]);
    }
    for (k = 0; k < 5u; ++k) {
        crc = crcstep (crc, (u32) no_interp ((u8) (k * 37u)));
        crc = crcstep (crc, (u32) no_ps1 ((u8) (k + 3u), (u8) (k * 9u)));
        crc = crcstep (crc, (u32) no_ps2 ((u16) (k * 1000u + 7u)));
        crc = crcstep (crc, (u32) no_psreg ((u8) (k * 11u), (u8) (k + 4u)));
        crc = crcstep (crc, (u32) no_psrec ((u8) (k * 3u), (u16) k));
    }
    crc = crcstep (crc, (u32) no_cmps (5, 3u));
    crc = crcstep (crc, (u32) no_cmps (-300, 200u));
    crc = crcstep (crc, (u32) no_cmps (400, 101u));
    crc = crcstep (crc, (u32) no_cmps (200, 199u));

    return crc;
}
