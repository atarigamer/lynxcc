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
** Function bodies that start with a loop statement (design/
** LYNX_LLVMMOS_GAP_DESIGN.md sec. 14.4). The zero page locals scan used to
** miss the loop keyword, which the scanner had already read past the
** opening brace, so parameters used in such loops were never promoted. Now
** they are: pointer walks with post-increment through both parameters,
** while/for/do first, a nested loop first, a parenthesised expression
** first, and a parameter also read after the loop.
**
** zlf_copy also caught a miscompile on the experimental branch (G1, fixed
** in sec. 14.5): with both pointers in zero page, OptStackOps stored *d++
** through regsave after s++ had reused it. zlf_rcopy is the same copy with
** register pointers, which hit it without any promotion.
*/

#include "audit.h"

volatile u8 zlf_seed = 7;
static char zlf_a[40], zlf_b[40];

static void zlf_copy (char* d, const char* s)
{ while ((*d++ = *s++) != 0) ; }

static void zlf_rcopy (register char* d, register const char* s)
{ while ((*d++ = *s++) != 0) ; }

static i8 zlf_cmp (const char* a, const char* b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return (i8) (*a - *b);
}

static u16 zlf_sum_for (const u8* p, u8 n)
{
    for (; n != 0; --n) { zlf_seed += *p; ++p; }
    return (u16) (p - (const u8*) zlf_a) + zlf_seed;
}

static u8 zlf_do (const char* s, u8 lim)
{
    do { ++s; --lim; } while (*s && lim);
    return (u8) (lim + (u8) *s);
}

static u16 zlf_nested (const u8* p, u8 rows, u8 cols)
{
    for (; rows; --rows) {
        u8 c;
        for (c = 0; c < cols; ++c) { zlf_seed ^= p[c]; }
        p += cols;
    }
    return (u16) zlf_seed * 3u + (u16) (p - (const u8*) zlf_b);
}

static u8 zlf_paren (u8 x, u8 n)
{
    (void) zlf_seed;
    while (n--) { x = (u8) (x * 5u + 1u); }
    return x;
}

u32 t_zp_loop_first (void)
{
    u32 crc = 0;
    u8 i;
    for (i = 0; i < 39; ++i) {
        zlf_a[i] = (char) ('a' + (i + zlf_seed) % 26);
    }
    zlf_a[39] = 0;
    zlf_copy (zlf_b, zlf_a);
    crc = crcstep (crc, (u32) (u8) zlf_cmp (zlf_b, zlf_a));
    zlf_rcopy (zlf_b + 1, zlf_a + 3);
    crc = crcstep (crc, (u32) (u8) zlf_cmp (zlf_b, zlf_a));
    zlf_copy (zlf_b, zlf_a);
    zlf_b[20] = 'A';
    crc = crcstep (crc, (u32) (u8) zlf_cmp (zlf_b, zlf_a));
    crc = crcstep (crc, (u32) zlf_sum_for ((const u8*) zlf_a, 30));
    crc = crcstep (crc, (u32) zlf_do (zlf_a, 12));
    crc = crcstep (crc, (u32) zlf_do (zlf_a + 37, 9));
    crc = crcstep (crc, (u32) zlf_nested ((const u8*) zlf_b, 4, 7));
    crc = crcstep (crc, (u32) zlf_paren (zlf_seed, 10));
    for (i = 0; i < 40; ++i) {
        crc = crcstep (crc, (u32) (u8) zlf_b[i]);
    }
    return crc;
}
