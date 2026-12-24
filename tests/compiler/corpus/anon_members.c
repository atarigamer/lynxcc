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
** Anonymous structs and unions with bit-fields, and initializers for structs that
** have them. Bit-fields that end a struct take one byte if they fit, and an
** anonymous member is one member, with or without curly braces of its own.
*/

#include "audit.h"

/* Initialized arrays and nested structs that end with a small bit-field */
struct am_a { unsigned a : 3; };
struct am_b { u8 k; unsigned x : 5; unsigned y : 6; unsigned z : 5; signed int s : 7; };
struct am_n { struct am_a x; u8 y; };

static struct am_a am_ga[4] = { { 1 }, { 2 }, { 3 }, { 7 } };
static struct am_b am_gb[2] = { { 1, 17, 33, 9, -5 }, { 2, 30, 1, 31, 63 } };
static struct am_n am_gn = { { 5 }, 9 };

/* Anonymous members */
struct am_u { union { u8 a; u16 b; }; u16 c; };
struct am_s { u8 h; struct { u8 p; u16 q; }; u8 t; };
struct am_f { u8 h; union { struct { unsigned lo : 3; unsigned mid : 7; signed int hi : 4; }; u16 all; }; u8 t; };
struct am_d { struct { struct { u8 i; unsigned j : 4; }; union { u8 k; u16 l; }; }; u8 m; };

static struct am_u am_gu[3] = { { { 1 }, 0x1234 }, { 2, 0x5678 }, { 3 } };
static struct am_s am_gs[4] = { { 1, { 2, 0x3344 }, 5 }, { 6, 7, 0x8899, 10 }, { 11, { 12 }, 13 }, { 14, 15, } };
static struct am_f am_gf[2] = { { 1, { { 5, 99, -3 } }, 8 }, { 2, { { 2 } }, 9 } };
static struct am_d am_gd[2] = { { 1, 2, 3, 4 }, { { { 5, 6 }, { 7 } }, 8 } };

static u32 am_fold (u32 crc, struct am_f* f)
{
    crc = crcstep (crc, (u32) f->h);
    crc = crcstep (crc, (u32) f->lo);
    crc = crcstep (crc, (u32) f->mid);
    crc = crcstep (crc, (u32) (i32) f->hi);
    return crcstep (crc, (u32) f->t);
}

u32 t_anon_members (void)
{
    u32 crc = 0;
    u8 i;
    struct am_n ln = { { 6 }, 77 };
    struct am_u lu = { { 4 }, 0x4321 };
    static struct am_f lf = { 3, { { 1, 2, 3 } }, 4 };

    for (i = 0; i < 4; ++i) {
        crc = crcstep (crc, (u32) am_ga[i].a);
    }
    for (i = 0; i < 2; ++i) {
        crc = crcstep (crc, (u32) am_gb[i].k);
        crc = crcstep (crc, (u32) am_gb[i].x);
        crc = crcstep (crc, (u32) am_gb[i].y);
        crc = crcstep (crc, (u32) am_gb[i].z);
        crc = crcstep (crc, (u32) (i32) am_gb[i].s);
    }
    crc = crcstep (crc, (u32) am_gn.x.a);
    crc = crcstep (crc, (u32) am_gn.y);
    crc = crcstep (crc, (u32) ln.x.a);
    crc = crcstep (crc, (u32) ln.y);

    for (i = 0; i < 3; ++i) {
        crc = crcstep (crc, (u32) am_gu[i].a);
        crc = crcstep (crc, (u32) am_gu[i].c);
    }
    crc = crcstep (crc, (u32) lu.a);
    crc = crcstep (crc, (u32) lu.c);
    for (i = 0; i < 4; ++i) {
        crc = crcstep (crc, (u32) am_gs[i].h);
        crc = crcstep (crc, (u32) am_gs[i].p);
        crc = crcstep (crc, (u32) am_gs[i].q);
        crc = crcstep (crc, (u32) am_gs[i].t);
    }
    for (i = 0; i < 2; ++i) {
        crc = crcstep (crc, (u32) am_gd[i].i);
        crc = crcstep (crc, (u32) am_gd[i].j);
        crc = crcstep (crc, (u32) am_gd[i].k);
        crc = crcstep (crc, (u32) am_gd[i].m);
        crc = am_fold (crc, &am_gf[i]);
    }

    /* Each field changes its own bits only */
    crc = am_fold (crc, &lf);
    lf.mid = 0x55;
    crc = am_fold (crc, &lf);
    lf.lo ^= 7;
    crc = am_fold (crc, &lf);
    --lf.hi;
    lf.hi -= 5;
    crc = am_fold (crc, &lf);
    lf.all = 0;
    lf.mid = 1;
    crc = am_fold (crc, &lf);
    return crc;
}
