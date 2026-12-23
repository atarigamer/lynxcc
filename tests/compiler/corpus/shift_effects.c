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
** Shifts whose count has a constant value but comes with code, as in
** "y >> (f (), 8)". The code was removed together with the unneeded load of
** the count, so f was not called (cc65 issue 1675). All counts at which the
** compiler takes a different path are used: 0, small ones, 8 and above, and
** those of a long; the left side is a constant, a variable or has an effect,
** too.
*/

#include "audit.h"

static u8  se_n;
static u8  se_ub = 0x96;
static i8  se_sb = -77;
static u16 se_uw = 0x9ABCu;
static i16 se_sw = -12345;
static u32 se_ul = 0x89ABCDEFUL;
static i32 se_sl = -123456789L;

static u8 se_f (void) { se_n += 3; return se_n; }

#define SE(e)                                                           \
    v = (u32) (e);                                                      \
    crc = crcstep (crc, v);                                             \
    crc = crcstep (crc, (u32) se_n);

/* The operand is cast, as int is larger on the host */
#define COUNT(c)                                                        \
    SE ((u16) ((u16) 1u << (se_f (), c)))                               \
    SE ((u16) ((u16) 0xF00Fu >> (se_n++, c)))                           \
    SE ((u16) (se_uw << (se_f (), c)))                                  \
    SE ((u16) (se_uw >> (se_f (), c)))                                  \
    SE ((u16) (se_sw >> (++se_n, c)))                                   \
    SE ((u16) (se_ub >> (se_f (), c)))                                  \
    SE ((u16) (se_sb >> (se_n += 5, c)))                                \
    SE (se_ul << (se_f (), c))                                          \
    SE (se_ul >> (se_f (), c))                                          \
    SE (se_sl >> (se_f (), c))                                          \
    SE ((u16) (lw >> (se_f (), c)))                                     \
    SE ((u16) (lw << (se_f (), c)))                                     \
    SE ((u16) ((lw++, lw) >> (se_f (), c)))                             \
    SE ((u16) ((u16) (lw + 3u) << (se_f (), c)))                        \
    SE ((u16) ((se_f (), (u16) 0x1234u) >> (se_f (), c)))               \
    SE ((u16) ((se_f (), (u16) 0x1234u) >> c))                          \
    lw = se_uw; lw <<= (se_f (), c); SE (lw)                            \
    lw = se_uw; lw >>= (se_f (), c); SE (lw)                            \
    lw = 0x8421u;

static u32 se_low (u32 crc)
{
    u32 v;
    u16 lw = 0x8421u;
    COUNT (0)
    COUNT (1)
    COUNT (3)
    COUNT (7)
    return crc;
}

static u32 se_high (u32 crc)
{
    u32 v;
    u16 lw = 0x8421u;
    COUNT (8)
    COUNT (9)
    COUNT (15)
    SE (se_ul << (se_f (), 16))
    SE (se_ul >> (se_f (), 16))
    SE (se_ul >> (se_f (), 24))
    SE (se_sl >> (se_n--, 24))
    SE (se_ul >> (se_f (), 31))
    SE (1UL << (se_f (), 31))
    return crc;
}

/* Other operators with such a constant, and shifts one after the other */
static u32 se_others (u32 crc)
{
    u32 v;
    SE ((u16) (se_uw + (se_f (), 4u)))
    SE ((u16) (se_uw - (se_f (), 4u)))
    SE ((u16) (se_uw * (se_f (), 4u)))
    SE ((u16) (se_uw / (se_f (), 4u)))
    SE ((u16) (se_uw % (se_f (), 4u)))
    SE ((u16) (se_uw & (se_f (), 0xFFu)))
    SE ((u16) (se_uw | (se_f (), 0u)))
    SE ((u16) (se_uw ^ (se_f (), 0u)))
    SE (se_uw == (se_f (), 0x9ABCu))
    SE (se_uw < (se_f (), 1u))
    SE ((u16) (se_uw << (se_f (), 2)) >> (se_f (), 3))
    SE ((u16) (se_uw >> 2) >> (se_f (), 0))
    SE ((u16) (se_uw >> (se_f (), 8)) & 0x0Fu)
    if (se_uw >> (se_f (), 8)) { ++se_n; }
    if (!(se_ub >> (se_f (), 0))) { ++se_n; }
    return crcstep (crc, (u32) se_n);
}

u32 t_shift_effects (void)
{
    return se_others (se_high (se_low (0)));
}
