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
** Miscompiles found by reading the compiler and by natural_fuzz.py
** (design/LYNX_NATURAL_FUZZ_DESIGN.md), one function per source shape:
** assignments, decrements and masks used directly as a condition, compound
** assignments whose right side is wider or signed differently, bit-fields that
** cross a byte, casts of constants, and shifts by a constant zero.
*/

#include "audit.h"

static u16 ic_i;
static i16 ic_s;
static u8  ic_c;
static i8  ic_sc;
static u32 ic_l;
volatile u8 ic_seed = 3;

struct ic_bits {
    unsigned a : 3;
    unsigned g : 9;             /* bits 3..11: crosses a byte */
    unsigned h : 4;
};
static struct ic_bits ic_b;

static u16 ic_f (void)          { return (u16) (0x0100u * ic_seed); }
static u8  ic_k (void)          { return (u8) (ic_seed + 250u); }

/* A 16-bit value whose low or high byte is zero, used as a condition */
static u8 ic_cond (u16 v, u8 c)
{
    u8 r = 0;
    ic_i = v;
    if (--ic_i)                 { r |= 0x01; }
    ic_i = v;
    if (ic_i -= 0x0100u)        { r |= 0x02; }
    if (ic_i = c)               { r |= 0x04; }
    if (ic_s = (i16) v)         { r |= 0x08; }
    if (ic_f () & 0xFF)         { r |= 0x10; }
    if (ic_f () & 0xFF00u)      { r |= 0x20; }
    ic_i = v;
    if (!(ic_i & 0x0180u))      { r |= 0x40; }
    if ((ic_c = (u8) v) || c)   { r |= 0x80; }
    return r;
}

/* Logic operators yield an int, whatever the operands are */
static u16 ic_logic (u8 c, u32 l)
{
    u16 r;
    r  = (u16) (!c - 1);
    r += (u16) ((c && l) - 2);
    r += (u16) ((c || l) * 300);
    r += (u16) (-(!l));
    return r;
}

/* Compound assignment works in the common type of both sides */
static u32 ic_compound (u16 v, i16 s, u8 n)
{
    u32 h = 0;
    ic_c = (u8) v;
    ic_c /= (u16) 14;
    h = h * 31u + ic_c;
    ic_sc = (i8) s;
    ic_sc /= 3;
    h = h * 31u + (u8) ic_sc;
    ic_sc = (i8) s;
    ic_sc %= 7;
    h = h * 31u + (u8) ic_sc;
    ic_s = s;
    ic_s >>= n;
    h = h * 31u + (u16) ic_s;
    ic_i = v;
    ic_i >>= n;
    h = h * 31u + ic_i;
    ic_c = (u8) v;
    ic_c += ic_s;
    h = h * 31u + ic_c;
    ic_l = v;
    ic_l += (i8) s;
    h = h * 31u + (u32) ic_l;
    ic_s = (i16) (0 - (ic_c = (u8) v));
    h = h * 31u + (u16) ic_s;
    return h;
}

/* Bit-fields */
static u32 ic_field (u16 v)
{
    u32 h = 0;
    ic_b.a = 5;
    ic_b.h = 9;
    ic_b.g = (unsigned) (v & 0x1FF);
    if (ic_b.g)                 { h |= 1; }
    ic_b.g += 0x81;
    h = h * 31u + ic_b.g;
    ic_b.g ^= 0x1A5;
    h = h * 31u + ic_b.g;
    ic_b.g >>= 3;
    h = h * 31u + ic_b.g;
    ++ic_b.a;
    h = h * 31u + ic_b.a;
    ic_b.a -= 7;
    h = h * 31u + ic_b.a;
    h = h * 31u + ic_b.h;
    return h;
}

/* Constants are converted to the type they are cast to */
static u32 ic_const (u8 c)
{
    u32 h = 0;
    h = h * 31u + (u16) ((i8) 0x1C3 + c);
    h = h * 31u + (u16) ((u8) -2 + c);
    h = h * 31u + (u32) (i32) ((i16) 0x18000L);
    h = h * 31u + (u16) (c + ((u8) 0x1FF >> 1));
    return h;
}

/* A shift by a constant zero must leave the operand usable */
static u32 ic_shift0 (u16 v, u8* p)
{
    u32 h;
    h = (u16) ((v << 0) + p[1]);
    h = h * 31u + (u16) ((p[2] >> 0) ^ v);
    h = h * 31u + (u16) (((u16) p[0] << (8 - 8)) & v);
    return h;
}

/* A function that returns char, compared with a 16-bit value */
static u8 ic_call (u16 v)
{
    u8 r = 0;
    if (ic_k () == v)           { r |= 1; }
    if (v == ic_k ())           { r |= 2; }
    if (ic_k () < v)            { r |= 4; }
    if (v > (u16) (ic_k () + 4))    { r |= 8; }
    return r;
}

/* A sign extension of a known value: the compare goes away, but the addition
** behind it still needs a clear carry
*/
static i16 ic_sum;
#pragma static-locals (push, on)
static u8 ic_known (void)
{
    u16 pad = 7;
    i8  one = 1;
    ic_sum += one;
    return (u8) pad;
}
#pragma static-locals (pop)

/* A subscript that is constant, but only after code was generated for it */
static const u8 ic_tab[4] = { 11, 22, 33, 44 };
static u8 ic_index (void)
{
    return (u8) (ic_tab[ic_sc >= 255] + ic_tab[ic_sc != 300]);
}

/* A 16-bit store through a pointer with an offset, followed by a load from
** the stack at the same offset
*/
struct ic_pair { u8 a; i16 b; };
static struct ic_pair ic_ps[2];
static u16 ic_store (u16 v)
{
    u16 k = v;
    ic_ps[k].b = (0 >> (ic_i & 15));
    ic_i = k;
    return ic_i;
}

/* A constant whose low byte is zero, made from a comparison */
static u8 ic_shifted (void)
{
    return (u8) ((((0 != 1) << 9) ? 1 : 2) + (((0 <= 0) << 8) ? 4 : 8));
}

/* The loop leaves through a branch that relies on X, which the body reloads */
static u32 ic_wide (u32 v)      { return v; }
static u32 ic_loop (void)
{
    u8 v = 50;
    u8 k = 0;
    for (k = 0; k < 9; ++k) {
        v |= ((-128) - ((i16) v));
    }
    return ic_wide (0);
}

/* A bit-field times a constant that only has bits above the int */
static u16 ic_mulfield (u16 v)
{
    ic_b.a = 5;
    ic_b.g = v;
    ic_b.h = 9;
    ic_b.g *= 65536L;
    return (u16) (ic_b.g + ic_b.a + ic_b.h);
}

/* A byte array indexed by one of two 16-bit values */
static u8 ic_big[600];
static u8 ic_choice (u8 c, u16 v)
{
    ic_i = 0x0105;
    ic_big[v & 7] = c;
    ic_big[0x0105] = 77;
    ic_big[0x0105 & 0xFF] = 78;
    return ic_big[c ? (v & 7) : ic_i];
}

/* A sum and another value that join just before a shift, a load or a store.
** The carry of the sum says nothing about the other value.
*/
static u8  ic_z;
static u16 ic_joinshift (u8 c, const u8* p)
{
    u16 r = (u16) ((c ? 0x1234 : (p[0] + p[1])) >> 4);
    r += (u16) ((c ? ic_i : (p[0] + p[1])) / 16U);
    return r;
}

static u8 ic_joinload (u8 c, u8* p)
{
    u8 r = *(c ? p : &ic_big[ic_z]);
    r += *(c ? p : p + ic_z);
    return r;
}

static u8 ic_joinstore (u8 c, u8* p, u8 v)
{
    u8  r = v;
    u8* q;
    *(c ? p : &ic_big[ic_z]) = v;
    *(c ? p + 1 : p + ic_z) = v + 1;
    /* A pointer in zero page may only be used in place for its own arm */
    q = &r;
    *(c ? p : q) += 6;
    r += *q;
    return (u8) (ic_big[ic_z] + p[0] + p[1] + p[2] + r);
}

/* A byte that is extended into the variable it was read from, or into the
** place of the pointer to it: the high byte must not be written first.
*/
static u16 ic_w;
static u16 ic_overlap (u16 v, u8* p)
{
    u16 l = v;
    u8* q = (u8*) &ic_w + 1;
    u16 r;
    ic_w = v;
    ic_w = *q;
    r = ic_w;
    q = (u8*) &l + 1;
    l = *q;
    r = (r << 1) + l;
    r += (1 ? *p : ic_w) + v;
    ic_w = v;
    ic_w = (u16) ((ic_w << 8) | (ic_w >> 8)) << 1;
    r ^= ic_w;
    ic_w = v;
    ic_w = (u16) ((ic_w << 8) | (ic_w >> 8)) >> 1;
    return r + ic_w;
}

u32 t_implicit_convert (void)
{
    static const u16 vals[] = {
        0, 1, 2, 0x00FD, 0x00FF, 0x0100, 0x0101, 0x017F, 0x0200, 0x0FF8,
        0x7FFF, 0x8000, 0x80FF, 0xFE80, 0xFF00, 0xFFFF
    };
    u8  buf[3];
    u32 crc = 0xFFFFFFFFUL;
    u8  i;

    for (i = 0; i < 16; ++i) {
        u16 v = vals[i];
        buf[0] = (u8) v;
        buf[1] = (u8) (v >> 8);
        buf[2] = (u8) (v + i);
        crc = crcstep (crc, ic_cond (v, i));
        crc = crcstep (crc, ic_logic ((u8) v, (u32) v << 8));
        crc = crcstep (crc, ic_compound (v, (i16) v, (u8) (i & 7)));
        crc = crcstep (crc, ic_field (v));
        crc = crcstep (crc, ic_const (i));
        crc = crcstep (crc, ic_shift0 (v, buf));
        crc = crcstep (crc, ic_call (v));
        ic_sum = (i16) v;
        crc = crcstep (crc, ic_known ());
        crc = crcstep (crc, (u16) ic_sum);
        crc = crcstep (crc, ic_index ());
        crc = crcstep (crc, ic_store (i & 1));
        crc = crcstep (crc, ic_shifted ());
        crc = crcstep (crc, ic_loop ());
        crc = crcstep (crc, ic_choice (i & 1, v));
        crc = crcstep (crc, ic_mulfield (v));
        ic_z = (u8) (i + 1);
        ic_i = v & 0x7FFF;
        crc = crcstep (crc, ic_joinshift (i & 1, buf));
        buf[2] = 7;
        ic_z = 2;
        crc = crcstep (crc, ic_joinload (i & 1, buf));
        crc = crcstep (crc, ic_joinstore (i & 1, buf, (u8) v));
        crc = crcstep (crc, ic_overlap (v, buf));
    }
    return crc;
}
