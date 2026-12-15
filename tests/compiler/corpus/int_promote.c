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
** Integer promotions of unsigned char in mixed expressions, and the
** chained ternary that read the wrong stack byte at -O. These are the
** three miscompiles reported from the Return to Sender game
** (design/LYNX_PROMOTION_FIXES_DESIGN.md):
**   1. x + (up ? s : -s) with unsigned char s turned -6 into +250;
**   2. a chained ternary over a local gave the wrong arm at -O;
**   3. int + unsigned char compared unsigned (sy = -5, h = 10 > 93).
** Notes 1 and 3 were front-end bugs, the same at every level, so only the
** host oracle sees them; note 2 diverged between -O and no -O.
**
** Every value here stays inside 16 bits, so the host (32-bit int) twin
** computes the same C result.
*/

#include "audit.h"

static u8 out[4];

static i16 neg_tern (i16 x, u8 up, u8 s)
{
    return x + (up ? s : -s);
}

static void chain (u8 i)
{
    u8 k = i;
    out[i] = k == 0 ? 4 : k == 1 ? 6 : k == 2 ? 3 : 90;
}

static u8 cmp_mix (i16 sy, u8 h)
{
    return (u8) (sy + h > 93);
}

u32 t_int_promote (void)
{
    u32 crc = 0;
    static const i16 sv[6] = { -300, -7, -1, 0, 5, 3000 };
    static const u8 cv[5] = { 0u, 1u, 6u, 127u, 255u };
    u8 i, j, a, b;
    i8 sc;
    i16 s;

    /* note 2: every arm of the chain, as a statement over a local */
    for (i = 0; i < 4; ++i) {
        chain (i);
        crc = crcstep (crc, (u32) out[i]);
    }

    for (i = 0; i < 6; ++i) {
        s = sv[i];
        for (j = 0; j < 5; ++j) {
            a = cv[j];
            b = cv[(u8) (4u - j)];
            sc = (i8) (j * 50u - 100u);

            /* note 1: negation of an unsigned char is a (negative) int */
            crc = crcstep (crc, (u32) (u16) neg_tern (s, 0, a));
            crc = crcstep (crc, (u32) (u16) neg_tern (s, 1, a));
            crc = crcstep (crc, (u32) (u16) (-a < 0));
            crc = crcstep (crc, (u32) (u16) (~a < 0));

            /* note 3: int op unsigned char is signed int */
            crc = crcstep (crc, (u32) cmp_mix (s, a));
            crc = crcstep (crc, (u32) (u16) (s + a < 0));
            crc = crcstep (crc, (u32) (u16) (s - a >= -100));
            crc = crcstep (crc, (u32) (u16) (a - b < 0));
            crc = crcstep (crc, (u32) (u16) (a < sc));
            crc = crcstep (crc, (u32) (u16) (sc + a));

            /* signed / % >> with an unsigned char operand */
            if (a != 0) {
                crc = crcstep (crc, (u32) (u16) (s / a));
                crc = crcstep (crc, (u32) (u16) (s % a));
            }
            crc = crcstep (crc, (u32) (u16) ((s - a) >> 2));
            crc = crcstep (crc, (u32) (u16) ((s - a) / 4));

            /* non-negative operands: unsigned code, same result */
            crc = crcstep (crc, (u32) (u16) ((a & b) % 4));
            crc = crcstep (crc, (u32) (u16) ((a | b) >> 3));
            crc = crcstep (crc, (u32) (u16) ((a + b) / 3));
            crc = crcstep (crc, (u32) (u16) ((a + b) > 300));
            crc = crcstep (crc, (u32) (u16) ((a ^ b) % 10));
        }
    }

    /* compound assignment with an unsigned char rhs */
    for (i = 0; i < 6; ++i) {
        s = sv[i];
        a = (u8) (i + 3u);
        s /= a;
        crc = crcstep (crc, (u32) (u16) s);
        s = sv[i];
        s %= a;
        crc = crcstep (crc, (u32) (u16) s);
    }
    return crc;
}
