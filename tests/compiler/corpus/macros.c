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
** Macro replacement: tokens of a macro and its surroundings stay separate, names of
** function like macros in arguments (X macros), __LINE__ in arguments, #undef, and
** the arithmetic of #if.
*/

#include "audit.h"

#define MA_NEG          -ma_b
#define MA_MINUS1       -1
#define MA_EMPTY
#define MA_ID(x)        x
#define MA_SUB(x, y)    x-y

/* X macros */
#define MA_LIST(X)      X(red, 5) X(green, 7) \
                        X(blue, 11)
#define MA_ENUM(n, v)   MA_##n = v,
#define MA_VALUE(n, v)  v,
#define MA_ONE(X, n)    X(n, n)
#define MA_ALIAS        MA_VALUE
#define MA_CAT(a, b)    a ## b
#define MA_TYPE(t, n)   static t##u8 n

enum { MA_LIST(MA_ENUM) MA_LAST };
static const u8 ma_values[] = { MA_LIST(MA_VALUE) MA_ONE(MA_VALUE, 13) MA_ALIAS(x, 17) MA_LIST
    (MA_VALUE) 0 };
MA_TYPE (, ma_b) = 5;

/* The name in its own expansion is not replaced again, as an argument neither */
static u8 ma_f (u8 x)   { return (u8) (x * 2); }
#define ma_f(x)         ma_f ((u8) ((x) + 1))

#define MA_STR(x)       #x
#define MA_XSTR(x)      MA_STR (x)

/* One #undef is enough */
#define MA_TWICE        1
#define MA_TWICE        1
#undef MA_TWICE

/* 32 bits, and no evaluation where the value is not used */
#if (1 << 15) > 0 && (1 << 16) == 0x10000 && 0xFFFF > -1
#  define MA_IF1        1
#else
#  define MA_IF1        2
#endif
#if 1 ? 0 : 1 / 0
#  define MA_IF2        1
#elif (0 && 1 / 0) || 1 || 1 / 0
#  define MA_IF2        2
#else
#  define MA_IF2        3
#endif
#if defined MA_TWICE || !defined (__LINE__) || !defined __FILE__
#  define MA_IF3        1
#else
#  define MA_IF3        2
#endif

u32 t_macros (void)
{
    static const char line[] = MA_XSTR (__LINE__);
    u32 crc = 0;
    u8 i;
    i16 y;

    y = -MA_NEG;
    crc = crcstep (crc, (u32) (i32) y);
    crc = crcstep (crc, (u32) ma_b);
    y = 5 -MA_MINUS1;
    crc = crcstep (crc, (u32) (i32) y);
    y = (i16) (-MA_EMPTY-ma_b);
    crc = crcstep (crc, (u32) (i32) y);
    y = MA_SUB(ma_b,-3);
    crc = crcstep (crc, (u32) (i32) y);
    y = MA_ID(3)-MA_ID(-4);
    crc = crcstep (crc, (u32) (i32) y);

    for (i = 0; i < sizeof (ma_values); ++i) {
        crc = crcstep (crc, (u32) ma_values[i]);
    }
    crc = crcstep (crc, (u32) (MA_red + MA_green * 16 + MA_blue * 256 + MA_LAST));
    crc = crcstep (crc, (u32) MA_CAT (MA_, blue));
    crc = crcstep (crc, (u32) MA_ID (ma_f (4)));
    crc = crcstep (crc, (u32) MA_ID (ma_f (ma_f (4))));

    crc = crcstep (crc, (u32) (u8) line[0]);
    crc = crcstep (crc, (u32) (u8) line[1]);
    crc = crcstep (crc, (u32) MA_ID (__LINE__));
    crc = crcstep (crc, (u32) (MA_IF1 + MA_IF2 * 16 + MA_IF3 * 256));

    /* A comment behind the end of arguments on several lines */
    crc = crcstep (crc, (u32) MA_SUB (100,
                                      7));     /* crc = 0; */
    return crc;
}
