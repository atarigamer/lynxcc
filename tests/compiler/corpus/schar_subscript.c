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
** Negative signed-char subscripts on a constant-address base, plus the
** unsigned-char-index-plus-constant forms of design/LYNX_LLVMMOS_GAP_DESIGN.md
** G1. The reverse-evaluation path in ArrayRef added a char subscript
** zero-extended, so (arr + 5)[s] with s == -1 read arr[260] instead of
** arr[4] at every -O level (sec. 8 of that design). All accesses stay inside
** the arrays.
*/

#include "audit.h"

static u8 sarr[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
static i8 sarr_s[16] = { -8, -7, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7 };
static u8 sdst[20];
volatile i8 schar_sub_v = -1;
volatile u8 schar_sub_u = 3;
i8 schar_sub_g;
u8 schar_sub_ug;

u32 t_schar_subscript (void)
{
    u32 crc = 0;
    i8 s = schar_sub_v;               /* -1 */
    u8 u = schar_sub_u;               /* 3 */
    u8 k;
    u8* p = sarr + 8;

    schar_sub_g = s;
    schar_sub_ug = u;
    crc = crcstep (crc, (sarr + 5)[s]);             /* local signed: 4 */
    crc = crcstep (crc, (sarr + 9)[schar_sub_g]);   /* global signed: 8 */
    crc = crcstep (crc, p[s]);                       /* pointer base: 7 */
    crc = crcstep (crc, (u32) (u16) (sarr_s + 8)[s]);
    s = (i8) (s - 4);                                /* -5 */
    crc = crcstep (crc, (sarr + 10)[s]);             /* 5 */

    /* unsigned char index +/- constant (exact for every index value) */
    crc = crcstep (crc, sarr[u + 1]);                /* 4 */
    crc = crcstep (crc, sarr[u - 3]);                /* 0 */
    crc = crcstep (crc, sarr[schar_sub_ug + 12]);    /* 15 */
    crc = crcstep (crc, (u32) (u16) sarr_s[u + 4]);  /* -1 */
    for (k = 0; k < 15; ++k) {
        sdst[k + 2] = (u8) (sarr[k + 1] + sarr[k]);
        crc = crcstep (crc, sdst[k + 2]);
    }
    for (k = 15; k > 0; --k) {
        crc = crcstep (crc, (u32) (u8) (sarr[k - 1] - sdst[k + 1]));
    }
    return crc;
}
