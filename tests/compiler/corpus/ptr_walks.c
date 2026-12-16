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
** Pointer-walk loops over buffers longer than a 256 byte page, so every
** walk crosses at least one page boundary: copies (counted and to a
** terminator), strlen and strcmp shapes, a reverse with two pointers moving
** towards each other, backwards walks, 16-bit elements, a pointer stepped
** on one branch only, and pointers used after the loop (compared,
** subtracted, passed on). Each shape runs with the pointers as plain
** locals, as register variables, as inner-block locals, and as globals,
** so they live on the C stack, in regbank, in the zplocals pool and in
** absolute memory. The *d++ = *s++ copy with both pointers in zero page is
** the shape of a miscompile on the optimiser branch (12bcdc6) that the
** random generator did not produce at the time.
*/

#include "audit.h"

#define PW_N    300u

static u8  pw_a[PW_N];
static u8  pw_b[PW_N];
static u16 pw_w[150];
volatile u8 pw_seed = 0x2B;

u8* pw_gd;
const u8* pw_gs;

static void pw_fill (u8 k)
{
    u16 i;
    u8 v = (u8) (pw_seed + k);
    for (i = 0; i < PW_N; ++i) {
        v = (u8) (v * 5u + 1u);
        pw_a[i] = (u8) (v | 1u);            /* no zero bytes */
        pw_b[i] = (u8) (v ^ 0x5Au);
    }
    for (i = 0; i < 150u; ++i) {
        pw_w[i] = (u16) (i * 0x0123u + k);
    }
}

static u32 pw_hash (u32 crc)
{
    u16 i;
    u16 h = 0;
    for (i = 0; i < PW_N; ++i) {
        h = (u16) (h * 31u + pw_a[i]);
        h = (u16) (h ^ pw_b[i]);
    }
    return crcstep (crc, (u32) h);
}

static u16 pw_take (const u8* p, const u8* base)
{
    return (u16) ((u16) (p - base) * 3u + *p);
}

/* Copies */
static u16 pw_copy_auto (u8* d, const u8* s)
{
    u16 n = 290u;
    while (n--) *d++ = *s++;
    return (u16) (d - pw_a);
}

static u16 pw_copy_reg (void)
{
    register u8* d = pw_a + 3;
    register const u8* s = pw_b + 1;
    pw_b[280] = 0;
    while ((*d++ = *s++) != 0) ;
    return pw_take (d, pw_a);
}

static u16 pw_copy_inner (u8 k)
{
    u16 r = 0;
    if (k) {
        u8* d = pw_b + 5;
        const u8* s = pw_a + 9;
        pw_a[285] = 0;
        while ((*d++ = *s++) != 0) ;
        r = (u16) (d - pw_b);
    }
    return r;
}

static u16 pw_copy_global (void)
{
    pw_gd = pw_a + 10;
    pw_gs = pw_b + 2;
    pw_b[270] = 0;
    while ((*pw_gd++ = *pw_gs++) != 0) ;
    return (u16) (pw_gd - pw_a);
}

/* strlen and strcmp shapes */
static u16 pw_len (const u8* s)
{
    const u8* p = s;
    while (*p) ++p;
    return (u16) (p - s);
}

static i16 pw_cmp (const u8* a, const u8* b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return (i16) ((i16) *a - (i16) *b);
}

/* Reverse: two pointers towards each other, used after the loop */
static u16 pw_rev (u8* s, u16 n)
{
    u8* e = s + n - 1;
    u8* s0 = s;
    while (s < e) { u8 t = *s; *s++ = *e; *e-- = t; }
    return (u16) ((u16) (s - s0) + (u16) (e - s0));
}

/* Backwards walks */
static void pw_back (u8* base, u16 n, u8 x)
{
    u8* p = base + n;
    while (p != base) { --p; *p = (u8) (*p ^ x); }
}

static void pw_back_post (u8* base, u16 n)
{
    register u8* p = base + n - 1;
    u8 c = 0;
    while (n--) { c = (u8) (c + *p); *p-- = c; }
}

/* 16-bit elements across a page */
static u16 pw_wsum (void)
{
    const u16* p = pw_w;
    u16 acc = 0;
    u8 n = 150;
    while (n--) acc = (u16) (acc * 3u + *p++);
    return acc;
}

/* One pointer steps on one branch only */
static u16 pw_filter (void)
{
    u8* d = pw_a;
    const u8* s = pw_b;
    u16 n = 299u;
    while (n--) { if (*s & 1u) *d++ = *s; ++s; }
    return (u16) (d - pw_a);
}

/* Byte-indexed and pointer-indexed access from a moving base */
static u16 pw_index (void)
{
    u8* p = pw_a + 200;
    u8 i;
    u16 r = 0;
    for (i = 0; i < 90; ++i) {
        p[i] = (u8) (p[i] + i);
        r = (u16) (r + p[i]);
    }
    p += 60;
    return (u16) (r + *p);
}

u32 t_ptr_walks (void)
{
    u32 crc = 0;
    u8 k;
    for (k = 0; k < 2; ++k) {
        pw_fill (k);
        crc = crcstep (crc, (u32) pw_copy_auto (pw_a + 7, pw_b + 3));
        crc = pw_hash (crc);
        crc = crcstep (crc, (u32) pw_copy_reg ());
        crc = pw_hash (crc);
        crc = crcstep (crc, (u32) pw_copy_inner ((u8) (k + 1)));
        crc = pw_hash (crc);
        crc = crcstep (crc, (u32) pw_copy_global ());
        crc = pw_hash (crc);
        pw_fill ((u8) (k + 7));
        pw_a[290] = 0;
        pw_b[295] = 0;
        crc = crcstep (crc, (u32) pw_len (pw_a + 1));
        crc = crcstep (crc, (u32) (u16) pw_cmp (pw_a, pw_a));
        pw_b[0] = pw_a[0];
        crc = crcstep (crc, (u32) (u16) pw_cmp (pw_a, pw_b));
        crc = crcstep (crc, (u32) pw_rev (pw_a + 2, 297u));
        crc = pw_hash (crc);
        pw_back (pw_b + 4, 290u, (u8) (k + 0x11));
        pw_back_post (pw_a, 300u);
        crc = pw_hash (crc);
        crc = crcstep (crc, (u32) pw_wsum ());
        crc = crcstep (crc, (u32) pw_filter ());
        crc = crcstep (crc, (u32) pw_index ());
        crc = pw_hash (crc);
    }
    return crc;
}
