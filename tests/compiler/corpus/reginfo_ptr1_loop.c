/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Compiler-audit corpus regression (design/LYNX_COMPILER_AUDIT_DESIGN.md
** sec. 11, design/LYNX_REGINFO_FIXES_DESIGN.md): ptr1 contents across a
** loop back edge.
**
** CS_GenRegInfo (compiler/cc65/codeseg.c) merged A, X, Y, sreg and tmp1
** over every jump into a label, but not ptr1. The first `==` below is
** inlined by OptStackOps through ptr1 (`stx ptr1+1` with X == 0); the
** loop body's `ldeaxidx` clobbers ptr1, but the loop label kept the
** fall-through value, so after the loop OptDupLoads deleted the second
** compare's `stx ptr1+1` as redundant, so that compare tested against
** whatever the long load left in ptr1+1. Inherited from cc65 2.19; reduced from
** lynxsmith seed 30 on 2026-12-15. History in doc/compilerbugs.html.
*/

#include "audit.h"

/* The body is lynxsmith seed 30 function 4, statement-reduced; its
** redundant casts are kept on purpose, since they decide which
** instruction sequence the optimizer sees.
*/
u32 t_reginfo_ptr1_loop (void)
{
    u32 crc = 0;
    u32 v0 = (u32) 0xFBACE877u;
    i16 v1 = (i16) 0x88B2u;
    register i8 v2 = (i8) 0xD1u;
    u8 v3 = (u8) 0xB4u;
    u8 v4 = (u8) 0x6Au;
    static u32 a0[8] = { (u32) 0x67AFC0D9u, (u32) 0xB1844083u, (u32) 0x2A46B6EDu, (u32) 0x3C21578Eu, (u32) 0x1B159B97u, (u32) 0x15D69B84u, (u32) 0xA11AB05Fu, (u32) 0xAB6DD48u };
    v2 = (i8) (u16) ((u16) ((u16) (u16) ((u16) (u16) v3 & (u16) (u16) v0) == (u16) (u16) ((u16) (u16) 0xA325u ^ (u16) (u16) v4)));
    { u8 it1; for (it1 = 0; it1 < 5u; ++it1) {
        v0 = (u32) (u32) ((u32) (u32) a0[(u8) ((u8) v1 & 7u)] & (u32) (u32) a0[4]);
    } }
    if ((u16) (u16) ((u16) ((u16) (u16) v3 == (u16) (u16) v3)) != 0u) {
        a0[(u8) ((u8) v1 & 7u)] = (u32) (u32) ((u32) (u32) a0[(u8) ((u8) v1 & 7u)] & (u32) (u32) 0x5558E9A2UL);
    } else {
        a0[2] = (u32) (u32) ((u32) ((u32) (u32) 0x69930007UL == (u32) (u32) a0[2]));
    }
    crc = crcstep (crc, (u32) (u32) v0);
    crc = crcstep (crc, (u32) (u16) v1);
    crc = crcstep (crc, (u32) (u8) v2);
    crc = crcstep (crc, (u32) (u8) v3);
    crc = crcstep (crc, (u32) (u8) v4);
    { u8 it6; for (it6 = 0; it6 < 8u; ++it6)
        crc = crcstep (crc, (u32) (u32) a0[it6]); }
    return crc;
}
