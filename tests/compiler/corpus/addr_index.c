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
** (&x)[i] with a variable i, where x is a local variable, a parameter or a
** member of a local struct. The value of x was used as the address (cc65 issue
** 1077), so a read gave garbage and a write went to a random place. The same
** with a constant i, with globals and with arrays was right. Only elements
** that are part of x are accessed: i is 0 for a scalar.
*/

#include "audit.h"

struct ai_s { u8 a; u16 b; u8 c[4]; u16 d[3]; };

static u8  ai_gb;
static u16 ai_gw;
static struct ai_s ai_gs;
volatile u8 ai_zero = 0;

static u16 ai_sum (const u16* p, u8 n)
{
    u16 r = 0;
    while (n--) { r = (u16) (r * 3u + *p++); }
    return r;
}

/* Scalars. guard1/guard2 are next to them and must keep their values. */
static u32 ai_scalars (u32 crc, u8 pb, u16 pw, u32 pl)
{
    u16 guard1 = 0x5AA5u;
    u8  b = 0x11;
    i8  s = -3;
    u16 w = 0x2233u;
    u32 l = 0x44556677UL;
    u8* p = &ai_gb;
    u16 guard2 = 0xA55Au;
    u8  i = ai_zero;
    i16 j = (i16) ai_zero;

    crc = crcstep (crc, (u32) (&b)[i]);
    crc = crcstep (crc, (u32) (u16) (i16) (&s)[i]);
    crc = crcstep (crc, (u32) (&w)[i]);
    crc = crcstep (crc, (&l)[i]);
    crc = crcstep (crc, (u32) (&w)[j]);
    crc = crcstep (crc, (u32) (&b)[j]);
    crc = crcstep (crc, (u32) ((&p)[i] == &ai_gb));
    (&b)[i] = 0x21;
    (&s)[j] = -7;
    (&w)[i] = 0x4321u;
    (&w)[j] += 0x0101u;
    (&l)[i] ^= 0x00FF00FFUL;
    ++(&b)[i];
    (&w)[i]--;
    crc = crcstep (crc, (u32) b);
    crc = crcstep (crc, (u32) (u16) (i16) s);
    crc = crcstep (crc, (u32) w);
    crc = crcstep (crc, l);
    crc = crcstep (crc, (u32) *&(&w)[i]);
    crc = crcstep (crc, (u32) (&pb)[i]);
    crc = crcstep (crc, (u32) (&pw)[j]);
    crc = crcstep (crc, (&pl)[i]);
    (&pw)[i] = (u16) (w + 5u);
    (&pb)[j] = 0x7F;
    crc = crcstep (crc, (u32) (u16) (pw + pb));
    crc = crcstep (crc, (u32) guard1);
    return crcstep (crc, (u32) guard2);
}

/* Bytes of a larger object, and i[&x] */
static u32 ai_bytes (u32 crc)
{
    u16 w = 0x1234u;
    u32 l = 0x89ABCDEFUL;
    u8  k;
    for (k = 0; k < 4; ++k) {
        crc = crcstep (crc, (u32) ((u8*) &l)[k]);
        ((u8*) &l)[k] = (u8) (k * 0x11u);
    }
    for (k = 0; k < 2; ++k) {
        crc = crcstep (crc, (u32) k[(u8*) &w]);
        k[(u8*) &w] ^= 0xFFu;
    }
    crc = crcstep (crc, l);
    return crcstep (crc, (u32) w);
}

/* Members of a local and a global struct, and the struct itself */
static u32 ai_members (u32 crc)
{
    struct ai_s s;
    struct ai_s t[2];
    u8 i = ai_zero;
    u8 k;

    s.a = 0x12; s.b = 0x3456u;
    for (k = 0; k < 4; ++k) { (&s.c[0])[k] = (u8) (k + 0x40u); }
    for (k = 0; k < 3; ++k) { (&s.d[0])[k] = (u16) (k * 0x111u + 7u); }
    crc = crcstep (crc, (u32) (&s.a)[i]);
    crc = crcstep (crc, (u32) (&s.b)[i]);
    for (k = 0; k < 4; ++k) { crc = crcstep (crc, (u32) (&s.c[0])[k]); }
    for (k = 0; k < 2; ++k) { crc = crcstep (crc, (u32) (&s.d[1])[k]); }
    (&s.a)[i] = 0x99;
    (&s.b)[i] = 0xBEEFu;
    crc = crcstep (crc, (u32) s.a);
    crc = crcstep (crc, (u32) s.b);
    crc = crcstep (crc, (u32) (&s)[i].b);
    (&s)[i].b = 0x0BADu;
    crc = crcstep (crc, (u32) s.b);
    crc = crcstep (crc, (u32) ai_sum (s.d, 3));
    t[0] = s;
    t[1] = (&s)[i];
    t[1].a = 1;
    for (k = 0; k < 2; ++k) {
        crc = crcstep (crc, (u32) (&t[0])[k].a);
        crc = crcstep (crc, (u32) (&t[0])[k].d[k]);
    }
    ai_gs = s;
    crc = crcstep (crc, (u32) (&ai_gs.b)[i]);
    (&ai_gs.a)[i] = 5;
    (&ai_gw)[i] = 0x7788u;
    (&ai_gb)[i] = 0x31;
    crc = crcstep (crc, (u32) (u16) (ai_gs.a + ai_gw));
    return crcstep (crc, (u32) (&ai_gb)[i]);
}

/* Elements of an array from its middle, with both signs */
static u32 ai_arrays (u32 crc)
{
    u8  b[8];
    u16 w[8];
    i8  k;
    for (k = 0; k < 8; ++k) {
        b[k] = (u8) (k * 3);
        w[k] = (u16) (k * 1000);
    }
    for (k = -4; k < 4; ++k) {
        crc = crcstep (crc, (u32) (&b[4])[k]);
        crc = crcstep (crc, (u32) (&w[4])[k]);
        (&w[4])[k] = (u16) ((&w[4])[k] + 1u);
        (&b[4])[k] ^= 0x80u;
    }
    crc = crcstep (crc, (u32) (&b)[ai_zero][3]);
    crc = crcstep (crc, (u32) ai_sum (w, 8));
    return crcstep (crc, (u32) b[7]);
}

/* Behind a large array, with offsets close to the limit of 256 bytes */
static u32 ai_far (u32 crc)
{
    u16 w = 0x6789u;
    u8  fill[240];
    u8  b = 0x42;
    u8  i = ai_zero;
    fill[0] = b;
    fill[239] = 1;
    crc = crcstep (crc, (u32) (&w)[i]);
    (&w)[i] = (u16) (fill[0] + fill[239]);
    crc = crcstep (crc, (u32) w);
    return crcstep (crc, (u32) (&b)[i]);
}

/* Constant indices into &a[0], where the address is still being computed from
** the stack pointer when the index code pushes it. The value of the access is
** taken from the array, not from the pointer that was pushed.
*/
static u16 ai_const_rmw (void)
{
    u8  a[4];
    u16 sum;
    a[0] = 0x11;
    a[1] = 0x22;
    a[2] = 0x33;
    a[3] = 0x44;
    sum = (&a[0])[0]--;
    sum += (&a[0])[1]++;
    sum += (&a[0])[2] += 5;
    sum += (&a[0])[3] ^= 0x80;
    return (u16) (sum * 7u + a[0] + a[1] * 2u + a[2] * 3u + a[3] * 4u);
}

/* The same with 16-bit elements */
static u16 ai_const_rmw16 (void)
{
    u16 w[4];
    u16 sum;
    w[0] = 0x1234u;
    w[1] = 0xFF00u;
    w[2] = 0x00FFu;
    w[3] = 0x8001u;
    sum = --(&w[0])[0];
    sum += (&w[0])[1]--;
    sum += ++(&w[0])[2];
    sum += (&w[0])[3] += 0x0F0Fu;
    return (u16) (sum * 7u + w[0] + w[1] * 2u + w[2] * 3u + w[3] * 4u);
}

/* The same as a store, with another local below the array */
static u32 ai_const_store (u32 crc, u32 v, u8 c)
{
    u8  a[8];
    int below = c;
    u8  k;
    for (k = 0; k < 8; ++k)
        a[k] = k;
    (&a[0])[4] = (u8) v;
    (&a[0])[1] = c;
    (&a[2])[3] = (u8) (v >> 8);
    (&a[0])[0] = (u8) below;
    for (k = 0; k < 8; ++k)
        crc = crcstep (crc, (u32) a[k]);
    return crcstep (crc, (u32) below);
}

u32 t_addr_index (void)
{
    u32 crc = ai_scalars (0, 0x61, 0x6263u, 0x64656667UL);
    crc = ai_bytes (crc);
    crc = ai_members (crc);
    crc = ai_arrays (crc);
    crc = crcstep (crc, (u32) ai_const_rmw ());
    crc = crcstep (crc, (u32) ai_const_rmw16 ());
    crc = ai_const_store (crc, 0x89ABCDEFUL, 0x5A);
    return ai_far (crc);
}
