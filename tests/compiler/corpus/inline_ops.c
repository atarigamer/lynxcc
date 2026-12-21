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
** Shapes of the S1-S5 optimiser passes (design/LYNX_LLVMMOS_GAP_DESIGN.md
** section 18):
**   S1  arrays of structs whose size is not a power of two, indexed by a
**       byte or int local, parameter, register variable or global; x * c
**       for c in 3..255; the same element written several times in a row,
**       with the index, the pointer or an aliasing pointer written in
**       between.
**   S2  long add/sub/and/or/xor with constants (bytes $00 and $FF, carries
**       through every byte), long plus a zero-extended byte (array element,
**       global), long times a byte constant or variable (0, 1, 3, 10, 169,
**       255; negative signed longs).
**   S3  16-bit shifts by 1..4 (left, logical and arithmetic right) of
**       locals, statics and register variables written back, in both arms
**       of a ?:, kept when the old value is still read; v ^= b << 8.
**   S4  while (n--) on 16-bit locals, statics and register variables,
**       with n read after the loop (it ends as 0xFFFF), and n-- tested
**       inside an expression.
**   S5  byte compares against "c - byte" (c 0, 63, 255), including values
**       of the byte above c (a negative int), in loops and if-conditions,
**       and the int result used afterwards.
*/

#include "audit.h"

volatile u8 io_seed = 0x5D;

/* S1 ------------------------------------------------------------------ */

typedef struct { u8 a; u16 b; u8 pad[20]; } io23;      /* 23 bytes, an SCB */
typedef struct { u8 a; u8 pad[23]; u8 z; } io25;
typedef struct { u16 w; u8 pad[9]; } io11;

typedef struct { u8 x, y, z, w, v; } io5;

static io5  io_s5[20];
static io23 io_s23[12];
static io25 io_s25[11];
static io11 io_s11[30];
u8 io_gidx;

static void io_fill23 (u8 n, u8 v)
{
    u8 i;
    for (i = 0; i < n; ++i) {
        io_s23[i].a = (u8) (v + i);
        io_s23[i].b = (u16) (v * 300u + i);
        io_s23[i].pad[19] = (u8) (i ^ v);
    }
}

static u16 io_sum23 (u8 n)
{
    u16 s = 0;
    u8 i;
    for (i = 0; i < n; ++i) {
        s = (u16) (s + io_s23[i].a + io_s23[i].b + io_s23[i].pad[19]);
    }
    return s;
}

static void io_reg25 (u8 n)
{
    register u8 i;
    for (i = 0; i < n; ++i) {
        io_s25[i].a = i;
        io_s25[i].z = (u8) (i * 7u);
    }
}

static void io_int11 (u16 n, u8 v)
{
    u16 i;
    for (i = 0; i < n; ++i) {
        io_s11[i].w = (u16) (i * v);
        io_s11[i].pad[8] = (u8) i;
    }
}

static u8 io_step (u8 i, u8 v)
{
    /* The index changes between the two element writes */
    io_s23[i].a = v;
    ++i;
    io_s23[i].a = (u8) (v + 1u);
    io_s23[i].pad[0] = v;
    return i;
}

static void io_alias (u8* p, u8 v)
{
    /* p may point at io_gidx: the second address must be recomputed */
    io_s23[io_gidx].a = v;
    *p = (u8) (*p + 1u);
    io_s23[io_gidx].a = (u8) (v ^ 0xFFu);
}

static u8 io_five (u8 i, u8 v)
{
    /* 5-byte elements (mulax5): reused address, then the index changes */
    io_s5[i].x = v;
    io_s5[i].w = (u8) (v + 1u);
    io_s5[i].v = (u8) (v + 2u);
    i = (u8) (i + 3u);
    io_s5[i].y = v;
    io_s5[i].z = (u8) (v ^ 0x80u);
    return (u8) (io_s5[i - 3].w + io_s5[i].z);
}

static void io_param (u8 i, u8 v)
{
    io_s25[i].a = v;
    io_s25[i].pad[3] = (u8) (v + 3u);
    io_s25[i].z = (u8) (v + 9u);
}

static u16 io_mulk (u8 x, u16 y)
{
    return (u16) (x * 3u + x * 11u + x * 23u + x * 100u + x * 255u +
                  y * 23u + y * 129u);
}

/* S2 ------------------------------------------------------------------ */

static u8 io_lb[16];
u8 io_lk;

static u32 io_lconst (u32 a, i32 b)
{
    u32 r = 0;
    r ^= (a + 0x01020304UL);
    r ^= (a - 0x000000FFUL);
    r ^= (a & 0x00FF00FFUL);
    r ^= (a | 0xFF000001UL);
    r ^= (a ^ 0x80000080UL);
    r ^= (u32) (b - 1);
    r ^= (u32) (b + 0x7FFFFFFFL);
    r ^= (a & 0xFFFFFF00UL) + (a | 0x00000100UL);
    r = (r + 0xFFFFFFFFUL) ^ (r - 0xFFFFFFFFUL);
    return r;
}

static u32 io_laddb (u32 a)
{
    u8 i;
    for (i = 0; i < 16u; ++i) {
        a = a * 3u + io_lb[i];
        a = a + io_lk;
    }
    return a;
}

static u32 io_lmul (u32 a, i32 b, u8 k)
{
    u32 r = 0;
    r += a * 0u;
    r += a * 1u;
    r += a * 3u;
    r += a * 10u;
    r += a * 169u;
    r += a * 255u;
    r += (u32) (b * 3);
    r += (u32) (b * 26);
    r += a * k;
    r += (u32) (b * k);
    return r;
}

/* S3 ------------------------------------------------------------------ */

static u16 io_su;
static i16 io_si;

static u16 io_crc (const u8* p, u16 len)
{
    u16 crc = 0xFFFFu;
    u8 b;
    while (len--) {
        crc ^= (u16) *p++ << 8;
        for (b = 0; b < 8u; ++b) {
            crc = (crc & 0x8000u) ? (u16) ((crc << 1) ^ 0x1021u)
                                  : (u16) (crc << 1);
        }
    }
    return crc;
}

static u32 io_shifts (u16 a, i16 b)
{
    u16 x = a;
    i16 y = b;
    register u16 r = (u16) (a ^ 0x5A5Au);
    u16 keep;
    u32 acc = 0;

    x = (u16) (x << 1);  acc += x;
    x = (u16) (x << 3);  acc += x;
    x = (u16) (x >> 2);  acc += x;
    x = (u16) (x >> 4);  acc += x;
    y = (i16) (y >> 1);  acc += (u16) y;
    y = (i16) (y >> 3);  acc += (u16) y;
    y = (i16) (y << 2);  acc += (u16) y;
    r = (u16) (r >> 1);  acc += r;
    r = (u16) (r << 4);  acc += r;
    io_su = (u16) (io_su << 2);  acc += io_su;
    io_su = (u16) (io_su >> 3);  acc += io_su;
    io_si = (i16) (io_si >> 4);  acc += (u16) io_si;
    io_si = (i16) (io_si >> 1);  acc += (u16) io_si;
    /* The old value is still needed: no shift in place */
    keep = (u16) (x << 1);
    acc += keep + x;
    keep = (u16) (x >> 2);
    x = (u16) (keep + x);
    acc += x;
    return acc;
}

/* S4 ------------------------------------------------------------------ */

static u16 io_sn;

static u16 io_count (u16 n)
{
    u16 c = 0;
    while (n--) {
        c = (u16) (c + 3u);
    }
    return (u16) (c ^ n);          /* n is 0xFFFF here */
}

static u16 io_count_static (void)
{
    u16 c = 0;
    while (io_sn--) {
        ++c;
    }
    return c;
}

static u16 io_count_reg (u16 n, const u8* p)
{
    register u16 k = n;
    u16 s = 0;
    while (k--) {
        s = (u16) (s + *p++);
    }
    return (u16) (s + k);
}

static u8 io_count_expr (u16 n)
{
    u8 c = 0;
    while (n-- && c < 200u) {
        ++c;
    }
    return (u8) (c + (u8) n);
}

/* S5 ------------------------------------------------------------------ */

static u16 io_tri (u8 n)
{
    u8 i, j;
    u16 c = 0;
    for (i = 0; i < n; ++i) {
        for (j = 0; j < 63 - i; ++j) {
            ++c;
        }
    }
    return c;
}

static u8 io_csub (u8 j, u8 i)
{
    u8 r = 0;
    if (j < 255 - i) r |= 1;
    if (j < 0 - i) r |= 2;
    if (j < 63 - i) r |= 4;
    if (j <= 63 - i) r |= 8;
    if (j > 63 - i) r |= 16;
    return r;
}

static i16 io_csub_used (u8 j, u8 i)
{
    int d = 63 - i;
    if (j < d) {
        return (i16) (d * 3);
    }
    return (i16) d;
}

u32 t_inline_ops (void)
{
    u32 crc = 0;
    u8 v = io_seed;
    u8 k;
    u16 i;

    io_fill23 (12u, v);
    crc = crcstep (crc, (u32) io_sum23 (12u));
    io_reg25 (11u);
    io_int11 (30u, v);
    for (k = 0; k < 11u; ++k) {
        crc = crcstep (crc, (u32) io_s25[k].z);
        io_param (k, (u8) (k * 13u + v));
        crc = crcstep (crc, (u32) io_s25[k].pad[3]);
    }
    for (i = 0; i < 30u; i = (u16) (i + 3u)) {
        crc = crcstep (crc, (u32) io_s11[i].w ^ io_s11[i].pad[8]);
    }
    crc = crcstep (crc, (u32) io_step (4u, v));
    for (k = 0; k < 16u; ++k) {
        crc = crcstep (crc, (u32) io_five (k, (u8) (k * 11u)));
    }
    crc = crcstep (crc, (u32) io_s23[4].a + io_s23[5].a + io_s23[5].pad[0]);
    io_gidx = 6u;
    io_alias (&io_gidx, 0x33u);
    crc = crcstep (crc, (u32) io_gidx + io_s23[6].a + io_s23[7].a);
    io_alias (&v, 0x44u);
    crc = crcstep (crc, (u32) v + io_s23[7].a);
    for (k = 0; k < 255u; k = (u8) (k + 15u)) {
        crc = crcstep (crc, (u32) io_mulk (k, (u16) (k * 257u)));
    }
    crc = crcstep (crc, (u32) io_mulk (255u, 0xFFFFu));

    {
        static u8 buf[300];
        for (i = 0; i < 300u; ++i) {
            buf[i] = (u8) (i * 7u + v);
        }
        crc = crcstep (crc, (u32) io_crc (buf, 300u));
        crc = crcstep (crc, (u32) io_crc (buf + 5, 0u));
        crc = crcstep (crc, (u32) io_crc (buf + 7, 256u));
        crc = crcstep (crc, (u32) io_count_reg (257u, buf));
        crc = crcstep (crc, (u32) io_count_reg (0u, buf));
    }
    io_su = 0xC3A5u;
    io_si = -12345;
    crc = crcstep (crc, io_shifts (0x8001u, (i16) 0x8000u));
    crc = crcstep (crc, io_shifts (0x7FFFu, 0x7FFF));
    crc = crcstep (crc, io_shifts ((u16) (v * 517u), (i16) (v * -91)));
    crc = crcstep (crc, (u32) io_count (0u));
    crc = crcstep (crc, (u32) io_count (1u));
    crc = crcstep (crc, (u32) io_count (256u));
    crc = crcstep (crc, (u32) io_count (300u));
    io_sn = 256u;
    crc = crcstep (crc, (u32) io_count_static () + io_sn);
    io_sn = 0u;
    crc = crcstep (crc, (u32) io_count_static () + io_sn);
    crc = crcstep (crc, (u32) io_count_expr (0u));
    crc = crcstep (crc, (u32) io_count_expr (150u));
    crc = crcstep (crc, (u32) io_count_expr (999u));

    for (k = 0; k < 16u; ++k) {
        io_lb[k] = (u8) (k * 37u + v);
    }
    io_lk = 0xFFu;
    crc = crcstep (crc, io_laddb (0xFFFFFF00UL));
    io_lk = 1u;
    crc = crcstep (crc, io_laddb (0x00FFFFFFUL ^ v));
    crc = crcstep (crc, io_lconst (0u, 0));
    crc = crcstep (crc, io_lconst (0xFFFFFFFFUL, -1));
    crc = crcstep (crc, io_lconst (0x00FFFF00UL, (i32) 0x80000000UL));
    crc = crcstep (crc, io_lconst (0x12345678UL ^ v, 0x7FFFFFFFL));
    crc = crcstep (crc, io_lmul (0x89ABCDEFUL, -123456789L, 0u));
    crc = crcstep (crc, io_lmul (0xFFFFFFFFUL, -1, 255u));
    crc = crcstep (crc, io_lmul (0x00010001UL * v, (i32) v * -70000L, v));

    crc = crcstep (crc, (u32) io_tri (63u));
    crc = crcstep (crc, (u32) io_tri (100u));
    for (k = 0; k < 250u; k = (u8) (k + 9u)) {
        crc = crcstep (crc, (u32) io_csub (k, (u8) (k * 3u)));
        crc = crcstep (crc, (u32) io_csub ((u8) (k + 1u), 62u));
        crc = crcstep (crc, (u32) io_csub (0u, k));
        crc = crcstep (crc, (u32) (u16) io_csub_used ((u8) (k >> 2), k));
    }
    return crc;
}
