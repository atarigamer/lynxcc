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
** Zero page locals declared in inner blocks (design/LYNX_LLVMMOS_GAP_DESIGN.md
** G3b): the pool bytes they use are saved on the hardware stack once at
** function entry and restored at the exit, and sibling blocks share bytes.
** Each test leaves a block a different way (falling off its end, continue,
** break, return with a byte, int and long value, goto), recurses through
** inner locals, nests blocks, and uses more than four inner bytes so the
** save and restore loops run.
*/

#include "audit.h"

volatile u8 zpi_seed = 5;

struct zpi_obj { i16 x, y; i8 dx, dy; u8 alive; };
static struct zpi_obj zpi_objs[8];

/* The sprites shape: a hot pointer in the loop body, continue */
static u32 zpi_test_objs (void)
{
    u8 i, f;
    u32 crc = 0;
    for (i = 0; i < 8; ++i) {
        zpi_objs[i].x = (i16) (i * 20);
        zpi_objs[i].y = (i16) (i * 7 - 10);
        zpi_objs[i].dx = (i8) (i + zpi_seed - 6);
        zpi_objs[i].dy = (i8) (3 - i);
        zpi_objs[i].alive = (u8) (i != 3);
    }
    for (f = 0; f < 30; ++f) {
        for (i = 0; i < 8; ++i) {
            struct zpi_obj* o = &zpi_objs[i];
            if (!o->alive) continue;
            o->x += o->dx; o->y += o->dy;
            if (o->x < 0 || o->x > 159) o->dx = (i8) -o->dx;
            if (o->y < 0 || o->y > 101) o->dy = (i8) -o->dy;
        }
    }
    for (i = 0; i < 8; ++i) {
        crc = crcstep (crc, (u32) (u16) zpi_objs[i].x);
        crc = crcstep (crc, (u32) (u16) zpi_objs[i].y);
    }
    return crc;
}

/* Returns from inside blocks with values of each size */
static u8 zpi_ret8 (u8 n)
{
    u8 k;
    for (k = 0; k < n; ++k) {
        u8 t = (u8) (k * 3);
        u8 u = (u8) (t ^ zpi_seed);
        if (u > 20) {
            return (u8) (t + u);
        }
    }
    return 0xEE;
}

static i16 zpi_ret16 (i16 n)
{
    i16 s = 0;
    while (n > 0) {
        i16 a = (i16) (n * 7);
        i16 b = (i16) (a - 100);
        s += b;
        if (s < -300) {
            return (i16) (s + a);
        }
        --n;
    }
    return s;
}

static u32 zpi_ret32 (u8 n)
{
    u8 k;
    for (k = 0; k < n; ++k) {
        u32 v = (u32) k * 0x01020304UL;
        u32 w = v ^ 0x5A5A5A5AUL;
        if ((u8) w == 0x5E) {
            return w + v;
        }
    }
    return 0xDEADBEEFUL;
}

/* break and goto out of blocks; siblings and nested blocks */
static u16 zpi_flow (u8 n)
{
    u8 i;
    u16 r = 1;
    for (i = 0; i < n; ++i) {
        {
            u8 a = (u8) (i + 1);
            u16 b = (u16) (a * 11u);
            r = (u16) (r * 3u + b);
            if (b > 300) break;
        }
        {
            u16 c = (u16) (r >> 3);
            u8 d = (u8) c;
            {
                u8 e = (u8) (d + i);
                u8 g = (u8) (e * 2);
                r ^= g;
                if (e == 77) goto out;
            }
            r = (u16) (r + c + d);
        }
    }
out:
    return r;
}

/* More than four inner bytes: the loops save and restore them */
static u32 zpi_wide (u8 n)
{
    u8 i;
    u32 acc = 0;
    for (i = 0; i < n; ++i) {
        u32 a = (u32) i << 9;
        u16 b = (u16) (i * 13u);
        u8 c = (u8) (i ^ 0x33);
        u8 d = (u8) (c + 1);
        acc += a + b + c + d;
        acc ^= (u32) b << c % 16;
        if (acc == 12345UL) {
            return 0;
        }
    }
    return acc;
}

/* Recursion through inner locals: each level keeps its own values */
static u16 zpi_rec (u8 depth)
{
    u16 r = depth;
    if (depth > 0) {
        u8 a = (u8) (depth * 5);
        u16 b = zpi_rec ((u8) (depth - 1));
        u8 c = (u8) (a + 1);
        r = (u16) (r + a + b * 3u + c);
    }
    return r;
}

/* An inner local whose address is taken must stay on the stack */
static void zpi_inc (u16* p) { *p += 7; }
static u16 zpi_addr (u8 n)
{
    u8 i;
    u16 s = 0;
    for (i = 0; i < n; ++i) {
        u16 v = i;
        u16 w = (u16) (i * 2u);
        zpi_inc (&v);
        s = (u16) (s + v + w + w);
    }
    return s;
}

/* A caller with its own inner locals around calls to the others */
static u32 zpi_test_calls (void)
{
    u8 k;
    u32 crc = 0;
    for (k = 0; k < 4; ++k) {
        u8 m = (u8) (k + zpi_seed);
        u16 q = (u16) (m * 9u);
        crc = crcstep (crc, (u32) zpi_ret8 (m));
        crc = crcstep (crc, (u32) (u16) zpi_ret16 ((i16) (q - 20)));
        crc = crcstep (crc, zpi_ret32 ((u8) (m * 3)));
        crc = crcstep (crc, (u32) zpi_flow ((u8) (m + 3)));
        crc = crcstep (crc, zpi_wide (m));
        crc = crcstep (crc, (u32) zpi_rec ((u8) (k + 2)));
        crc = crcstep (crc, (u32) zpi_addr (m));
        crc = crcstep (crc, (u32) m + q);
    }
    return crc;
}

u32 t_zp_inner_locals (void)
{
    u32 crc = 0;
    crc = crcstep (crc, zpi_test_objs ());
    crc = crcstep (crc, zpi_test_calls ());
    return crc;
}
