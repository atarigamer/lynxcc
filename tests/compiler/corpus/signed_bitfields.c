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
** Bit-fields declared "signed int" (directly or by a typedef, as i16 is) have
** negative values; they were read as unsigned. Widths 1..16 at offsets that
** start, end and cross a byte, next to unsigned fields that must not change:
** reads, conversions, compares, all assignment operators, ++ and --,
** initializers, unions, fields of locals, globals, array elements and structs
** behind a pointer, and fields as conditions, subscripts and shift counts. A
** plain "int" field is unsigned in lynxcc and signed on the host, so there is
** none here.
*/

#include "audit.h"

struct sb_a {
    signed int   s4 : 4;
    signed int   s5 : 5;        /* crosses a byte */
    unsigned int u3 : 3;
    signed       s3 : 3;        /* crosses nothing, inside byte 2 */
    signed int   s1 : 1;        /* ends the word: 0 or -1 */
    i16          s8 : 8;        /* a full byte */
    unsigned int u8 : 8;
    i16          s15 : 15;
    unsigned int u1 : 1;
    signed int   s16 : 16;
    unsigned int u2 : 2;
    signed int   s9 : 9;
    signed int   s2 : 2;
    signed int   : 0;
    i8           tail;
};

union sb_u { signed int s6 : 6; u8 all; };

static struct sb_a sb_g = { -8, 15, 5, -4, -1, -128, 200, -16384, 1, -32767, 2, -256, 1, -9 };
static struct sb_a sb_t[2] = {
    { 7, -16, 7, 3, 0, 127, 255, 16383, 0, 32767, 3, 255, -2, 9 },
    { -1, -1, 0, -1, -1, -1, 0, -1, 0, -1, 0, -1, -1, -1 }
};
static union sb_u sb_un = { -32 };
static u8 sb_arr[16];

#define C16(e)          crc = crcstep (crc, (u32) (u16) (e))
#define C32(e)          crc = crcstep (crc, (u32) (i32) (e))

static u32 sb_all (u32 crc, const struct sb_a* p)
{
    C16 (p->s4); C16 (p->s5); C16 (p->u3); C16 (p->s3); C16 (p->s1);
    C16 (p->s8); C16 (p->u8); C16 (p->s15); C16 (p->u1); C16 (p->s16);
    C16 (p->u2); C16 (p->s9); C16 (p->s2); C16 (p->tail);
    return crc;
}

/* Every use of a value, for each field */
#define USE(f)                                                          \
    C32 (f); C16 ((i8) f); C16 ((u8) f); C32 ((u32) (i32) f);           \
    C16 ((i16) (f + 1)); C16 ((i16) (3 - f)); C16 (-(i32) f);           \
    C16 (~f); C16 ((i16) (f * 3L)); C16 (f / 2); C16 (f % 3);           \
    C16 (f >> 1); C16 (f & 0xFF); C16 (f | 1); C16 (f ^ 5);             \
    C16 (f < 0); C16 (f > -3); C16 (f <= 2); C16 (f >= 1);              \
    C16 (f == -1); C16 (f != -8); C16 (f < sb_i); C16 (sb_i >= f);      \
    C16 (f == sb_i); C16 (f < 100000L); C16 (!f);                       \
    C16 (f ? 11 : 12); C16 (f && sb_i); C16 (sb_i == 77 || f);          \
    C16 (f < 0 || sb_i == 1 && f > 2);                                  \
    if (f) { C16 (1); } else { C16 (2); }                               \
    if (f < 0) { C16 (3); }                                             \
    w = (u16) f; C16 (w); l = f; C32 (l); b = (u8) f; C16 (b);          \
    c = (i8) f; C16 (c);                                                \
    switch (f) { case -1: C16 (21); break; case -8: C16 (22); break;    \
                 case 3: C16 (23); break; default: C16 (24); }

volatile i16 sb_i = -2;

static u32 sb_use1 (u32 crc, struct sb_a* p)
{
    u16 w; i32 l; u8 b; i8 c;
    USE (p->s4)
    USE (p->s5)
    USE (sb_g.s3)
    return crc;
}

static u32 sb_use2 (u32 crc, struct sb_a* p)
{
    u16 w; i32 l; u8 b; i8 c;
    USE (p->s1)
    USE (sb_g.s8)
    USE (p->s15)
    return crc;
}

static u32 sb_use3 (u32 crc, const struct sb_a* p)
{
    struct sb_a s;
    u16 w; i32 l; u8 b; i8 c;
    s = *p;
    USE (s.s16)
    USE (s.s9)
    USE (s.u8)
    USE (s.s2)
    return crc;
}

/* All assignments. The result of each is used, too. */
#define ASG(s, f, v)                                                    \
    C16 (s.f = v); C16 (s.f); C16 (s.f += 3); C16 (s.f -= sb_i);        \
    C16 (s.f *= 3); C16 (s.f /= 2); C16 (s.f %= 5); C16 (s.f |= 4);     \
    C16 (s.f &= -2); C16 (s.f ^= 7); C16 (s.f <<= 1); C16 (s.f >>= 1);  \
    C16 (++s.f); C16 (s.f++); C16 (s.f--); C16 (--s.f); C16 (s.f);      \
    s.f = -1; ++s.f; C16 (s.f); --s.f; C16 (s.f); s.f--; C16 (s.f);     \
    s.f = (i16) (sb_i - 1); C16 (s.f); C32 (s.f = -1);                  \
    crc = sb_all (crc, &s);

static u32 sb_assign1 (u32 crc)
{
    struct sb_a s;
    s = sb_g;
    ASG (s, s4, -5)
    ASG (s, s5, 9)
    ASG (s, s3, -3)
    return crc;
}

static u32 sb_assign2 (u32 crc)
{
    ASG (sb_g, s8, -100)
    ASG (sb_g, s15, 1234)
    ASG (sb_g, s2, 1)
    return crc;
}

static u32 sb_assign3 (u32 crc, u8 i)
{
    ASG (sb_t[i], s5, -11)
    ASG (sb_t[i], s4, 6)
    sb_t[i].s1 = 1; C16 (sb_t[i].s1);
    sb_t[i].s1 = 0; C16 (sb_t[i].s1);
    sb_t[i].s1 = -1; C16 (sb_t[i].s1);
    sb_t[i].s4 = sb_t[i].s5 = -7; C16 (sb_t[i].s4); C16 (sb_t[i].s5);
    sb_t[i].s16 = -30000; C16 (sb_t[i].s16);
    return sb_all (crc, &sb_t[i]);
}

/* As a subscript, a shift count, a pointer offset, an argument */
static i16 sb_arg (i16 a, i8 b, i32 c) { return (i16) (a + b * 2 + (i16) c); }

static u32 sb_misc (u32 crc)
{
    struct sb_a s;
    u8* p = sb_arr + 8;
    u8 i;
    for (i = 0; i < 16; ++i) { sb_arr[i] = (u8) (i * 5u); }
    s = sb_t[0];
    for (s.s4 = -8; s.s4 < 7; ++s.s4) {
        C16 (p[s.s4]);
        C16 (*(p + s.s4));
        C16 ((sb_arr + 8)[s.s4]);
        C16 (sb_arg (s.s4, s.s4, s.s4));
    }
    s.s4 = 5;
    C16 (0x1234 >> s.s4);
    s.s5 = -5;
    p += s.s5; C16 (*p);
    p -= s.s5; C16 (*p);
    C16 (sb_un.s6);
    sb_un.s6 = 31; C16 (sb_un.s6);
    ++sb_un.s6; C16 (sb_un.s6);
    return crc;
}

u32 t_signed_bitfields (void)
{
    u32 crc = sb_all (0, &sb_g);
    u8 i;
    crc = sb_all (crc, &sb_t[0]);
    crc = sb_all (crc, &sb_t[1]);
    for (i = 0; i < 2; ++i) {
        crc = sb_use1 (crc, &sb_t[i]);
        crc = sb_use2 (crc, &sb_t[i]);
        crc = sb_use3 (crc, &sb_t[i]);
    }
    crc = sb_use1 (crc, &sb_g);
    crc = sb_assign1 (crc);
    crc = sb_assign2 (crc);
    crc = sb_assign3 (crc, 1);
    crc = sb_misc (crc);
    return sb_all (crc, &sb_g);
}
