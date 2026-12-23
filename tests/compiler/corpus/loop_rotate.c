/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Compiler-audit corpus: loop conditions tested at the bottom (OptLoopRotate),
** byte compares without the high byte (OptCmpZeroHigh) and the restore of
** five zero page bytes without a loop
** (design/LYNX_LLVMMOS_GAP_DESIGN.md sec. 19).
**
** The condition at the top is removed if it is known to hold at the start.
** The loops here start on both sides of that and exactly at the limit, change
** the variable on the way, are left and continued early, use the variable
** or the registers right at the start of the body, and are nested.
*/

#include "audit.h"

static u8  lr_buf[32];
static u8  lr_g;
static u8  lr_n;
static u16 lr_calls;

/* Zero, one and many rounds with the limit in a constant */
static u8 lr_const (void)
{
    u8 i, r = 0;
    for (i = 0; i < 5; ++i)     { r += i; }
    for (i = 5; i < 5; ++i)     { r += 100; }
    for (i = 4; i < 5; ++i)     { r ^= 0x40; }
    for (i = 6; i < 5; ++i)     { r += 100; }
    for (i = 3; i; --i)         { r += i; }
    for (i = 0; i; --i)         { r += 100; }
    for (i = 0; i != 7; ++i)    { r = (u8) (r * 3 + i); }
    for (i = 250; i >= 200; i -= 9) { r += i; }
    for (i = 255; i > 254; ++i) { r += 7; }
    return (u8) (r + i);
}

/* Limits in variables, also the largest byte */
static u16 lr_var (u8 n, u8 lo)
{
    u8  i;
    u16 r = 0;
    for (i = 0; i < n; ++i)         { r += i; }
    for (i = lo; i < n; ++i)        { r = (u16) (r + r + 1); }
    for (i = n; i > lo; --i)        { r ^= i; }
    for (i = 0; i <= lo; ++i)       { if (i == 254) { break; } r += 3; }
    for (lr_g = 0; lr_g < n; ++lr_g) { r += lr_g; }
    return r;
}

/* The body changes the variable, continues and breaks */
static u16 lr_exits (u8 n)
{
    u8  i, j;
    u16 r = 0;
    for (i = 0; i < 20; ++i) {
        if (i == n)         { i += 3; continue; }
        if (i & 1)          { continue; }
        for (j = 0; j < 8; ++j) {
            if (j == i)     { break; }
            r = (u16) (r + j + i);
        }
        r = (u16) (r * 5 + j);
        if (r > 60000u)     { break; }
    }
    return (u16) (r + i);
}

/* A condition with a call, and one that is left with a return */
static u8 lr_more (u8 v)
{
    ++lr_calls;
    return (u8) (v < lr_n);
}

static u8 lr_call (void)
{
    u8 i = 0;
    while (lr_more (i)) {
        ++i;
    }
    while (i < 40) {
        if (i == 33)        { return 33; }
        i += 5;
    }
    return i;
}

/* The start value is stored twice, or by way of a pointer */
static u8 lr_start (u8 c)
{
    u8  i, r = 0;
    u8* p;
    p = &lr_g;
    i = 0;
    if (c)                  { i = 9; }
    for (; i < 6; ++i)      { r += 1; }
    lr_g = 0;
    *p = 7;
    for (; lr_g < 6; ++lr_g)    { r += 16; }
    lr_g = 0;
    lr_buf[3] = lr_g;
    for (; lr_g < 6; ++lr_g)    { r += lr_g; }
    return r;
}

/* The first use in the body is the loop variable, then an array */
static u16 lr_fill (u8 n)
{
    u8  i;
    u16 r = 0;
    for (i = 0; i < 32; ++i)    { lr_buf[i] = i ^ n; }
    for (i = 1; i < 32; ++i)    { r += lr_buf[i] - lr_buf[i-1]; }
    return r;
}

/* 16-bit counters */
static u16 lr_wide (u16 n)
{
    u16 i, r = 0;
    for (i = 250; i < 260; ++i)     { r += i; }
    for (i = 0; i < n; i += 77)     { ++r; }
    for (i = 512; i; i -= 128)      { r += i; }
    return r;
}

u32 t_loop_rotate (void)
{
    static const u8 ns[] = { 0, 1, 2, 5, 8, 127, 128, 200, 255 };
    u32 crc = 0xFFFFFFFFUL;
    u8  k;

    crc = crcstep (crc, lr_const ());
    for (k = 0; k < sizeof (ns); ++k) {
        crc = crcstep (crc, lr_var (ns[k], 0));
        crc = crcstep (crc, lr_var (ns[k], ns[k]));
        crc = crcstep (crc, lr_var (ns[k], 255));
        crc = crcstep (crc, lr_exits (ns[k]));
        lr_n = ns[k];
        crc = crcstep (crc, lr_call ());
        crc = crcstep (crc, lr_calls);
        crc = crcstep (crc, lr_start (k & 1));
        crc = crcstep (crc, lr_fill (ns[k]));
        crc = crcstep (crc, lr_wide ((u16) (ns[k] * 9u)));
    }
    return crc;
}
