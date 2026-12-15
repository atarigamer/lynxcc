/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Compiler-audit corpus regression (design/LYNX_COMPILER_AUDIT_DESIGN.md
** sec. 11, design/LYNX_REGINFO_FIXES_DESIGN.md sec. 4): OptStackOps
** deleting an lhs load that the rhs still relies on.
**
** In `((u16) v2 << n) < ((u16) a1[5] | (u16) v0)` the lhs of `|` does
** `ldx #$00 / lda a1+5 / jsr pushax`, and OptDupLoads then drops the rhs's
** own `ldx #$00` (X is already 0). OptStackOps inlined `tosorax` with the
** lhs as a direct operand and deleted the lhs `ldx #$00`, so the inlined
** `txa / ora #$00` used whatever X held before: the shift's high byte.
** Wrong at every -O level. Inherited from cc65 2.19; reduced from
** lynxsmith seed 47 on 2026-12-15. History in doc/compilerbugs.html.
**
** The body is the statement-reduced generated function; its redundant
** casts are kept on purpose, since they decide which instruction sequence
** the optimizer sees.
*/

#include "audit.h"

u32 t_stackops_shared_x (void)
{
    u32 crc = 0;
    register u8 v0 = (u8) 0xE1u;
    u32 v1 = (u32) 0xED4D3A5Fu;
    i32 v2 = (i32) 0x4B867631u;
    register u8 v3 = (u8) 0x2u;
    u16 v4 = (u16) 0x3688u;
    static i16 a0[4] = { (i16) 0x8577u, (i16) 0x683Eu, (i16) 0x255Fu, (i16) 0x2C78u };
    static u8 a1[8] = { (u8) 0xE0u, (u8) 0x7Du, (u8) 0xF4u, (u8) 0x9u, (u8) 0x11u, (u8) 0xD4u, (u8) 0x53u, (u8) 0x2Eu };
    v0 = (u8) (u16) ((u16) ((u16) (u16) ((u16) (u16) v2 << ((u16) (u16) v3 & 15u)) < (u16) (u16) ((u16) (u16) a1[5] | (u16) (u16) v0)));
    crc = crcstep (crc, (u32) (u8) v0);
    crc = crcstep (crc, (u32) (u32) v1);
    crc = crcstep (crc, (u32) (u32) v2);
    crc = crcstep (crc, (u32) (u8) v3);
    crc = crcstep (crc, (u32) (u16) v4);
    { u8 it5; for (it5 = 0; it5 < 4u; ++it5)
        crc = crcstep (crc, (u32) (u16) a0[it5]); }
    { u8 it6; for (it6 = 0; it6 < 8u; ++it6)
        crc = crcstep (crc, (u32) (u8) a1[it6]); }
    return crc;
}
