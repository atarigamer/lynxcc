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
** || and && mixed without parentheses. In "a == 1 || b == 2 && c == 4" the
** code behind the && operands tested flags again that were those of the
** compare that had failed, and jumped to "true" (cc65 issue 1562). Every
** expression is evaluated for all combinations of small operand values, as a
** value, a condition, a loop condition, negated and as the operand of ?:,
** with operands of each type and compares of each kind.
*/

#include "audit.h"

static u8  lm_a, lm_b, lm_c, lm_d;
static i8  lm_sa, lm_sb;
static i16 lm_ia, lm_ib;
static u16 lm_ua, lm_ub;
static i32 lm_la, lm_lb;
static u8  lm_calls;

static u8 lm_f (u8 v)  { ++lm_calls; return v; }
static i16 lm_g (i16 v) { ++lm_calls; return v; }

/* Fold the value of the expression in five contexts. The number of calls
** checks that operands are skipped and evaluated as they should be.
*/
#define LM(e)                                                           \
    lm_calls = 0;                                                       \
    r = (u16) (e);                                                      \
    if (e) { r |= 2u; }                                                 \
    if (!(e)) { r |= 4u; }                                              \
    r |= (u16) ((e) ? 8u : 16u);                                        \
    n = 0;                                                              \
    while (e) { if (++n == 2) break; }                                  \
    do { ++n; } while (n < 4 && (e));                                   \
    r |= (u16) ((u16) n << 5);                                          \
    h = (u16) ((u16) (h * 31u) + r + ((u16) lm_calls << 8));

static u16 lm_bytes (u16 h)
{
    u16 r;
    u8 n;
    LM (lm_a == 1 || lm_b == 2 && lm_c == 1)
    LM (lm_a == 1 && lm_b == 2 || lm_c == 1)
    LM (lm_a == 1 && lm_b == 2 || lm_c == 1 && lm_d == 0)
    LM (lm_a == 1 || lm_b == 2 && lm_c == 1 || lm_d == 2)
    LM (lm_a == 1 || lm_b == 2 && lm_c == 1 && lm_d == 0)
    LM (lm_a == 1 || lm_b == 2 || lm_c == 1 && lm_d == 0)
    LM (lm_a != 1 || lm_b != 2 && lm_c != 1)
    LM (lm_a < 1 || lm_b > 1 && lm_c <= 1)
    LM (lm_a >= 2 || lm_b <= lm_c && lm_c < lm_d)
    LM (lm_a < lm_b || lm_b == lm_c && lm_c > lm_d)
    LM (lm_a || lm_b && lm_c)
    LM (!lm_a || !lm_b && !lm_c)
    LM (lm_a && !lm_b || !lm_a && lm_b)
    LM (!(lm_a == 1 || lm_b == 2 && lm_c == 1) || lm_d == 1 && lm_a == 2)
    LM ((lm_a == 1 || lm_b == 2) && lm_c == 1 || lm_d && lm_a != 2)
    return h;
}

static u16 lm_mixed (u16 h)
{
    u16 r;
    u8 n;
    LM (lm_sa == -1 || lm_sb == 1 && lm_c == 1)
    LM (lm_sa < 0 || lm_sb >= 0 && lm_c != 1)
    LM (lm_c == 1 || lm_sa > lm_sb && lm_d == 0)
    LM (lm_ia == -1 || lm_ib == 256 && lm_c == 1)
    LM (lm_ia < 0 || lm_ib > 255 && lm_c == 1)
    LM (lm_ia < lm_ib || lm_ib == lm_ia && lm_ub > 5u)
    LM (lm_ua == 0x1234u || lm_ub > lm_ua && lm_ub != 0xFFFFu)
    LM (lm_ua || lm_ub && lm_ia)
    LM (lm_la == -1L || lm_lb == 65536L && lm_c == 1)
    LM (lm_la < 0L || lm_lb > lm_la && lm_c != 1)
    LM (lm_la || lm_lb && lm_ia)
    LM (lm_c == 1 || lm_la == lm_lb && lm_d == 0 || lm_ia > 0)
    LM ((lm_a & 1u) || (lm_b & 2u) && (lm_c & 1u))
    LM ((lm_ua & 0x0100u) || (lm_ub & 0x00FFu) && (lm_ia & 1))
    return h;
}

static u16 lm_call (u16 h)
{
    u16 r;
    u8 n;
    LM (lm_f (lm_a) == 1 || lm_f (lm_b) == 2 && lm_f (lm_c) == 1)
    LM (lm_f (lm_a) || lm_f (lm_b) && lm_f (lm_c))
    LM (lm_g (lm_ia) < 0 || lm_g (lm_ib) > 0 && lm_g (lm_ia) == 0)
    LM (lm_g (lm_ia) || lm_g (lm_ib) && lm_f (lm_c) == 1 || lm_f (lm_d))
    LM (lm_f (lm_a) == lm_f (lm_b) || lm_f (lm_c) < 1 && lm_f (lm_d) != 0)
    return h;
}

/* Locals and parameters: on the C stack, in zero page, in the registers */
static u16 lm_locals (u8 a, i16 b, u8 c, i32 d)
{
    register i16 rb = b;
    u8 la = a;
    u16 h = 0;
    u16 r;
    u8 n;
    LM (a == 1 || b == 2 && c == 1)
    LM (la == 1 || rb == 2 && c == 1)
    LM (b < 0 || rb > 1 && la != c)
    LM (d == 0L || b == 1 && c == 1)
    LM (d < b || la < c && rb != 0)
    LM (la == c || d == (i32) b && rb == 1 || c == 2 && la)
    return h;
}

/* The result returned, stored in a byte, used in arithmetic and nested */
static u8 lm_ret (void)
{
    return (u8) (lm_a == 1 || lm_b == 2 && lm_c == 1);
}

static u16 lm_uses (void)
{
    u8 v = (u8) (lm_a == 1 || lm_b == 2 && lm_c == 1);
    u16 h = (u16) (v + (lm_a > 1 || lm_b < 1 && lm_d == 1) * 2);
    h = (u16) (h + (lm_d == (lm_a == 1 || lm_b == 2 && lm_c == 1)) * 4);
    h = (u16) (h + ((lm_a == 1 || lm_b == 2 && lm_c == 1) ==
                    (lm_d == 1 || lm_c == 2 && lm_b == 1)) * 8);
    h = (u16) (h + lm_ret () * 16);
    if (lm_a == 1 || (lm_d ? lm_b == 2 : lm_c == 2) && lm_c != 0) {
        h = (u16) (h + 32u);
    }
    if ((lm_d == 1 ? lm_a == 1 || lm_b == 2 && lm_c == 1 : lm_b == 1)) {
        h = (u16) (h + 64u);
    }
    for (v = 0; v < 3 || lm_a == 1 && v < 6; ++v) {
        h = (u16) (h + 128u);
    }
    return h;
}

u32 t_logic_mixed (void)
{
    static const i8  sv[3] = { -1, 0, 1 };
    static const i16 iv[3] = { -1, 0, 256 };
    static const u16 uv[3] = { 0, 0x1234u, 0xFFFFu };
    static const i32 lv[3] = { -1L, 0L, 65536L };
    u32 crc = 0;
    u8 i;
    for (i = 0; i < 81; ++i) {
        lm_a = (u8) (i % 3u);
        lm_b = (u8) (i / 3u % 3u);
        lm_c = (u8) (i / 9u % 3u);
        lm_d = (u8) (i / 27u);
        lm_sa = sv[lm_a]; lm_sb = sv[lm_b];
        lm_ia = iv[lm_a]; lm_ib = iv[lm_b];
        lm_ua = uv[lm_a]; lm_ub = uv[lm_b];
        lm_la = lv[lm_a]; lm_lb = lv[lm_b];
        crc = crcstep (crc, (u32) lm_bytes (i));
        crc = crcstep (crc, (u32) lm_mixed (i));
        crc = crcstep (crc, (u32) lm_call (i));
        crc = crcstep (crc, (u32) lm_locals (lm_a, (i16) lm_b, lm_c, (i32) lm_d));
        crc = crcstep (crc, (u32) lm_uses ());
    }
    return crc;
}
