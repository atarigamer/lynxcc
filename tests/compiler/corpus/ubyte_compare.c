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
** Relational compares of two zero-extended bytes whose rhs is not a direct
** load (indexed, through a pointer, a computed value), which OptStackOps
** now does as an 8-bit compare (design/LYNX_LLVMMOS_GAP_DESIGN.md G2).
** Covers every operator, both promotion signednesses (u8 vs u8 compares as
** int), values at 0, 127, 128 and 255, and the result used both as a value
** and as a branch condition.
*/

#include "audit.h"

static u8 ub[8] = { 0, 1, 127, 128, 129, 254, 255, 0 };
static u8 ubi[8];
volatile u8 ubyte_cmp_seed = 0;

u32 t_ubyte_compare (void)
{
    u32 crc = 0;
    u8 i, j, s = ubyte_cmp_seed;
    u8* p = ubi;

    for (i = 0; i < 8; ++i) {
        ubi[i] = (u8) (ub[(u8) ((i + 3) & 7)] + s);
    }
    for (i = 0; i < 8; ++i) {
        for (j = 0; j < 8; ++j) {
            /* rhs indexed (not a direct load) */
            crc = crcstep (crc, (u32) (ub[i] <  ub[j]));
            crc = crcstep (crc, (u32) (ub[i] <= ub[j]));
            crc = crcstep (crc, (u32) (ub[i] >  ub[j]));
            crc = crcstep (crc, (u32) (ub[i] >= ub[j]));
            crc = crcstep (crc, (u32) (ub[i] == ub[j]));
            crc = crcstep (crc, (u32) (ub[i] != ub[j]));
            /* rhs through a pointer, with a G1 index */
            crc = crcstep (crc, (u32) (ub[j] < p[(u8) (i & 7)]));
            crc = crcstep (crc, (u32) (ub[(u8) (j + 0)] >= ubi[(u8) ((i + j) & 7)]));
            /* as branch conditions */
            if (ub[i] > ubi[j]) {
                crc = crcstep (crc, 0x11u);
            }
            if (ubi[j] <= ub[i]) {
                crc = crcstep (crc, 0x22u);
            } else {
                crc = crcstep (crc, 0x33u);
            }
            /* computed rhs: zero-extended byte arithmetic */
            crc = crcstep (crc, (u32) (ub[i] < (u8) (ub[j] + 1)));
            /* mixed: an int rhs that is not a byte must stay 16-bit */
            crc = crcstep (crc, (u32) ((i16) ub[i] < (i16) (ub[j] - 200)));
        }
    }
    return crc;
}
