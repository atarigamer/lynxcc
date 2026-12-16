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
** OptStackOps and a branch inside the rhs: in v |= (u8) a[(u8) (w & 7)],
** the word-array index is (w & 7) * 2, emitted as "asl a / bcc L / ldx #$01
** / L: ... txa", which reads X on the branch path while it still holds the
** lhs' ldx #$00. Inlining the tosorax removed that lhs load (the linear
** "changed before used" scan saw ldx #$01 first), so X was stale on the
** bcc path. Found as lynxsmith seeds 12/18/19/28 divergences; see
** doc/compilerbugs.html and design/LYNX_LLVMMOS_GAP_DESIGN.md sec. 10.
*/

#include "audit.h"

static u16 lbx_a[8] = { 0x1111u, 0x2222u, 0x3333u, 0x4444u,
                        0x5555u, 0x6666u, 0x7777u, 0x8888u };
volatile u8 lbx_seed = 5;

u32 t_stackops_label_x (void)
{
    u32 crc = 0;
    i32 w = (i32) lbx_seed;
    u8 v = 0x0Au;
    u8 k;
    u16 junk = 0xFF00u;

    for (k = 0; k < 8; ++k) {
        junk = (u16) (junk + 0x0101u);        /* leaves a non-zero X around */
        v |= (u8) (u16) ((u16) lbx_a[(u8) ((u8) w & 7u)] & (u16) 0xCDC0u);
        crc = crcstep (crc, (u32) v);
        crc = crcstep (crc, (u32) junk);
        w = (i32) (w + 3);
        v = (u8) (v >> 1);
    }
    return crc;
}
