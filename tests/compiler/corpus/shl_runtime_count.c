/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Compiler-audit corpus regression (design/LYNX_COMPILER_AUDIT_DESIGN.md
** sec. 11, design/LYNX_REGINFO_FIXES_DESIGN.md): a 16-bit left
** shift by a RUNTIME count, followed by code that reuses A.
**
** The optimizer's register model (CE_GenRegInfo in
** compiler/cc65/codeent.c) said A == 0 after every `jsr tosshlax` whose
** count was unknown, because it tested (count & 0x0F) >= 8 without
** checking the count was known (unknown is -1, and -1 & 0x0F == 15).
** At -Oi/-Ors, OptDupLoads and OptPrecalc then dropped loads and compares
** they thought redundant: `g2 = 0` after the shift stored the shift's low
** byte, and the sign extension of `(signed char) (w << n)` lost its
** `cmp #$80`. Inherited from cc65 2.19; found by lynxsmith seeds 12, 14
** and 17 on 2026-12-15. History in doc/compilerbugs.html.
*/

#include "audit.h"

static u16 w;
static u8 n, g1, g2;
static i8 sc;

static void st_zero (void)  { g1 = (u8) (w << (n & 15)); g2 = 0; }
static void st_schar (void) { sc = (i8) (w << (n & 15)); }
static u8 lo_is_zero (void) { u16 t = w << (n & 15); return (u8) t == 0; }
static u16 plus5 (u16 x, u8 k) { return (x << (k & 15)) + 5; }

u32 t_shl_runtime_count (void)
{
    u32 crc = 0;
    u8 i;

    for (i = 0; i < 16; ++i) {
        w = 0x8E91u + i;
        n = i;
        g2 = 0x5A;
        st_zero ();
        crc = crcstep (crc, (u32) g1);
        crc = crcstep (crc, (u32) g2);
        st_schar ();
        crc = crcstep (crc, (u32) (u16) (i16) sc);
        crc = crcstep (crc, (u32) lo_is_zero ());
        crc = crcstep (crc, (u32) plus5 (0x1234u, i));
    }
    return crc;
}
