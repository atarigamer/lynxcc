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
** Structs of one and two bytes that a function returns by value, in A/X. They
** are assigned, or a member is read from the result. A result of four bytes in
** A/X/sreg can be used as well, as div() from the library has one, but not
** returned by C code: see tests/compiler/accepts.py for the errors.
*/

#include "audit.h"

struct sr_a { u8 a; };
struct sr_b { u8 a, b; };
struct sr_w { i16 w; };
struct sr_f { unsigned x : 4; unsigned y : 6; };
union  sr_u { u16 w; u8 b[2]; };

static struct sr_a sr_ga = { 0xE3 };
static struct sr_b sr_gb = { 0x12, 0x84 };
static struct sr_w sr_gw = { -1234 };
static struct sr_f sr_gf = { 5, 33 };

static struct sr_a sr_geta (void)            { return sr_ga; }
static struct sr_b sr_getb (void)            { return sr_gb; }
static struct sr_b sr_deref (struct sr_b* p) { return *p; }
static struct sr_f sr_getf (void)            { return sr_gf; }

static struct sr_w sr_local (u8 k)
{
    struct sr_w l;
    l.w = (i16) (sr_gw.w + k);
    return l;
}

static union sr_u sr_getu (u8 lo, u8 hi)
{
    union sr_u u;
    u.b[0] = lo;
    u.b[1] = hi;
    return u;
}

static struct sr_b (*sr_ptr) (void) = sr_getb;

/* Four bytes: on the target, a function that returns a long stands in for the
** assembler function. The host has the same layout.
*/
struct sr_4 { i16 q, r; };
struct sr_c { u8 a, b, c; i8 d; };
struct sr_n { u8 k; struct sr_b n; u8 z; };
union  sr_l { u32 l; u16 w; };

#ifdef AUDIT_HOST
#define SR_FUNC4(name, type)                                            \
    static type name (u32 v)                                            \
    {                                                                   \
        union { u32 v; type t; } u;                                     \
        u.v = v;                                                        \
        return u.t;                                                     \
    }
SR_FUNC4 (sr_get4, struct sr_4)
SR_FUNC4 (sr_getc, struct sr_c)
SR_FUNC4 (sr_getn, struct sr_n)
SR_FUNC4 (sr_getl, union sr_l)
#else
static u32 sr_long (u32 v) { return v; }
#define sr_get4 (*(struct sr_4 (*) (u32)) sr_long)
#define sr_getc (*(struct sr_c (*) (u32)) sr_long)
#define sr_getn (*(struct sr_n (*) (u32)) sr_long)
#define sr_getl (*(union sr_l (*) (u32)) sr_long)
#endif

static u32 sr_four (u32 crc, u32 v)
{
    struct sr_4 s;
    struct sr_c c;
    struct sr_c* p = &c;
    i16 i;

    s = sr_get4 (v);
    *p = sr_getc (v);
    crc = crcstep (crc, (u32) (i32) s.q);
    crc = crcstep (crc, (u32) (i32) s.r);
    crc = crcstep (crc, (u32) c.b);
    crc = crcstep (crc, (u32) (i32) c.d);

    crc = crcstep (crc, (u32) (i32) sr_get4 (v).q);
    crc = crcstep (crc, (u32) (i32) sr_get4 (v).r);
    i = sr_get4 (v).r;
    crc = crcstep (crc, (u32) (i32) i);
    crc = crcstep (crc, sr_get4 (v).r < 0 ? 1ul : 2ul);

    crc = crcstep (crc, (u32) sr_getc (v).a);
    crc = crcstep (crc, (u32) sr_getc (v).b);
    crc = crcstep (crc, (u32) sr_getc (v).c);
    crc = crcstep (crc, (u32) (i32) sr_getc (v).d);
    i = sr_getc (v).b;
    crc = crcstep (crc, (u32) (i32) i);
    i = (i16) (sr_getc (v).c + 1);
    crc = crcstep (crc, (u32) (i32) i);
    i = sr_getc (v).d;
    crc = crcstep (crc, (u32) (i32) i);
    crc = crcstep (crc, sr_getc (v).a ? 3ul : 4ul);

    crc = crcstep (crc, (u32) sr_getn (v).n.a);
    crc = crcstep (crc, (u32) sr_getn (v).n.b);
    crc = crcstep (crc, sr_getl (v).l);
    return crcstep (crc, (u32) sr_getl (v).w);
}

u32 t_struct_return (void)
{
    u32 crc = 0;
    struct sr_a a;
    struct sr_b b;
    struct sr_b* q = &b;
    struct sr_w w;
    struct sr_f f;
    union  sr_u u;

    a = sr_geta ();
    b = sr_getb ();
    w = sr_local (3);
    f = sr_getf ();
    u = sr_getu (0x34, 0xA2);
    crc = crcstep (crc, (u32) a.a);
    crc = crcstep (crc, (u32) b.a);
    crc = crcstep (crc, (u32) b.b);
    crc = crcstep (crc, (u32) (i32) w.w);
    crc = crcstep (crc, (u32) f.x);
    crc = crcstep (crc, (u32) f.y);
    crc = crcstep (crc, (u32) u.w);

    crc = crcstep (crc, (u32) sr_geta ().a);
    crc = crcstep (crc, (u32) sr_getb ().a);
    crc = crcstep (crc, (u32) sr_getb ().b);
    crc = crcstep (crc, (u32) (i32) sr_local (1).w);
    crc = crcstep (crc, (u32) sr_getf ().x);
    crc = crcstep (crc, (u32) sr_getf ().y);
    crc = crcstep (crc, (u32) sr_getu (7, 0x90).w);

    b.a = 9;
    *q = sr_deref (&sr_gb);
    crc = crcstep (crc, (u32) q->a);
    crc = crcstep (crc, (u32) sr_ptr ().b);
    sr_getb ();
    b = sr_ptr ();
    crc = crcstep (crc, (u32) b.b);

    /* A char member: the other byte must not show */
    sr_gb.a = 0;
    crc = crcstep (crc, sr_getb ().a ? 1ul : 2ul);
    crc = crcstep (crc, sr_getb ().a == 0 ? 3ul : 4ul);
    crc = crcstep (crc, (u32) (u16) (sr_getb ().a + 1));
    crc = crcstep (crc, (u32) (u16) (sr_getb ().b * 3));
    sr_gb.a = 0x12;

    crc = sr_four (crc, 0x12345678ul);
    crc = sr_four (crc, 0x8001FE00ul);
    return sr_four (crc, 0xFF80FF90ul);
}
