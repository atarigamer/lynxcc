/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Compiler-audit corpus regression (design/LYNX_COMPILER_AUDIT_DESIGN.md
** sec. 11, design/LYNX_REGINFO_FIXES_DESIGN.md sec. 5): OptStackOps
** across a ?: whose arms join at one shared `jsr ldaxysp`.
**
** In `(v1 / (v3 | 1)) ^ (v2 != 0 ? v2 : v3)`, OptJumpTarget1 merges the
** two arms' `jsr ldaxysp` into one, entered with Y = 5 from one arm and
** Y = 3 from the other. OptStackOps then removed the push of the `^`
** lhs and corrected only the `ldy` directly before the shared call, so
** the other arm read the wrong local. Wrong at every -O level. Inherited
** from cc65 2.19; reduced from lynxsmith seed 45 on 2026-12-15. History in
** doc/compilerbugs.html.
**
** The body is the statement-reduced generated function; its redundant
** casts are kept on purpose, since they decide which instruction sequence
** the optimizer sees.
*/

#include "audit.h"

u32 t_stackops_join_ldaxysp (void)
{
    u32 crc = 0;
    u32 v0 = (u32) 0x72AD6F1Fu;
    i32 v1 = (i32) 0x7BB8ABC5u;
    u16 v2 = (u16) 0xA14Fu;
    i16 v3 = (i16) 0x4D8Fu;
    static i16 a0[4] = { (i16) 0x1B94u, (i16) 0xA5F1u, (i16) 0xC843u, (i16) 0xFC53u };
    static u8 a1[4] = { (u8) 0x50u, (u8) 0x3Du, (u8) 0xA7u, (u8) 0x8Fu };
    a0[0] = (i16) (u16) ((u16) (u16) ((u16) (u16) v1 / ((u16) (u16) v3 | 1u)) ^ (u16) (u16) ((u16) (u16) v2 != 0u ? (u16) (u16) v2 : (u16) (u16) v3));
    crc = crcstep (crc, (u32) (u32) v0);
    crc = crcstep (crc, (u32) (u32) v1);
    crc = crcstep (crc, (u32) (u16) v2);
    crc = crcstep (crc, (u32) (u16) v3);
    { u8 it5; for (it5 = 0; it5 < 4u; ++it5)
        crc = crcstep (crc, (u32) (u16) a0[it5]); }
    { u8 it6; for (it6 = 0; it6 < 4u; ++it6)
        crc = crcstep (crc, (u32) (u8) a1[it6]); }
    return crc;
}
