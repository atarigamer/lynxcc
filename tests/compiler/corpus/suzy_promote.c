/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* no-host: Suzy operators are lynxcc-only syntax; each Suzy result is
** checked against a software-C computation with explicit unsigned or long
** arithmetic, run on the cart right next to it.
**
** Compiler-audit corpus (design/LYNX_COMPILER_AUDIT_DESIGN.md sec. T7).
**
** Integer promotions around the Suzy operators
** (design/LYNX_PROMOTION_FIXES_DESIGN.md). An unsigned char promotes to
** signed int, so:
**   - uchar !* uchar is int, but known non-negative, so it keeps the
**     unsigned multiply and a following >> 8 stays a logical shift (the
**     raycaster's (fracX !* ddX) >> 8 relies on this);
**   - int !* uchar !/ c with a negative int is a signed fused muldiv (it
**     used to be typed unsigned because one factor was an unsigned char).
** Each line folds 1 into the CRC when the Suzy result matches the software
** one, so a mismatch shows as a CRC change against the other O levels.
*/

#include "audit.h"

u32 t_suzy_promote (void)
{
    u32 crc = 0;
    static const u8 cv[6] = { 0u, 1u, 7u, 128u, 200u, 255u };
    static const i16 sv[5] = { -3000, -7, 0, 9, 1234 };
    u8 i, j, a, b;
    i16 s;
    u16 su, hw;
    i16 ss, hs;

    for (i = 0; i < 6; ++i) {
        a = cv[i];
        for (j = 0; j < 6; ++j) {
            b = cv[j];

            /* uchar !* uchar >> 8: logical shift of the 16-bit product */
            hw = (u16) ((a !* b) >> 8);
            su = (u16) (((u16) a * (u16) b) >> 8);
            crc = crcstep (crc, (u32) (hw == su));
            crc = crcstep (crc, (u32) hw);

            /* (256u - uchar) !* uchar >> 8, as the raycaster writes it */
            hw = (u16) (((256u - a) !* b) >> 8);
            su = (u16) ((u16) ((256u - a) * (u16) b) >> 8);
            crc = crcstep (crc, (u32) (hw == su));
        }
    }

    for (i = 0; i < 5; ++i) {
        s = sv[i];
        for (j = 1; j < 6; ++j) {
            a = cv[j];

            /* signed fused muldiv with an unsigned char factor */
            hs = s !* a !/ 7;
            ss = (i16) (((i32) s * (i32) a) / 7L);
            crc = crcstep (crc, (u32) (hs == ss));
            crc = crcstep (crc, (u32) (u16) hs);

            /* signed !* and !/ with an unsigned char operand */
            hs = s !* (i16) 3 !/ (i16) a;
            ss = (i16) (((i32) s * 3L) / (i32) a);
            crc = crcstep (crc, (u32) (hs == ss));
            hs = s !/ a;
            ss = (i16) (s / (i16) a);
            crc = crcstep (crc, (u32) (hs == ss));
        }
    }
    return crc;
}
