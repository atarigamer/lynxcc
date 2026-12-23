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
** String literals with a zero inside, whose strlen was computed as the size
** of the literal, and literals continued with a backslash at the end of the
** line, which kept the newline. A backslash-newline is removed before anything
** else happens, also in the middle of an escape sequence, in a character
** constant and in the definition of a macro.
*/

#include "audit.h"
#include <string.h>

static const char sl_zero[]  = "ab\0cd";
static const char sl_cont[]  = "one \
two";
static const char sl_three[] = "a\
b\
c";
static const char sl_escape[] = "x\\
ny\\
\z\x4\
1";
static const char sl_start[] = "\
begin";
static const char sl_end[]   = "end\
";
static const char sl_concat[] = "left\
 " "right";
static const char sl_newline[] = "real\n\
newline";

#define SL_MACRO        "mac\
ro"
#define SL_ID(x)        x
#define SL_STR(x)       #x

static u32 sl_hash (u32 crc, const char* s, u16 n)
{
    u16 i;
    crc = crcstep (crc, (u32) n);
    for (i = 0; i < n; ++i) {
        crc = crcstep (crc, (u32) (u8) s[i]);
    }
    return crc;
}

#define HASH(a)         crc = sl_hash (crc, a, (u16) sizeof (a))
#define LEN(a)          crc = crcstep (crc, (u32) (u16) strlen (a))

u32 t_string_literals (void)
{
    u32 crc = 0;
    char buf[12];
    const char* p = "pq\0rs";

    /* strlen of a literal is computed by the compiler */
    LEN ("ab\0cd");
    LEN ("\0");
    LEN ("\0abc");
    LEN ("");
    LEN ("abcd");
    LEN ("abc\0");
    LEN ("a\0b\0c");
    LEN ("ab" "\0" "cd");
    LEN ("\x41\x00\x42");
    LEN ("abc\0de" + 1);
    LEN (sl_zero);
    LEN (p);
    LEN (SL_ID ("12\0" "34"));
    crc = crcstep (crc, (u32) (u16) (strlen ("ab\0cd") * 3u + sizeof ("ab\0cd")));
    if (strlen ("\0x")) { crc = crcstep (crc, 1UL); }

    /* The other functions stop there, too */
    strcpy (buf, "uv\0wx");
    crc = crcstep (crc, (u32) (u16) strlen (buf));
    crc = crcstep (crc, (u32) (strcmp (buf, "uv\0yz") == 0));
    crc = crcstep (crc, (u32) (strcmp (buf, "\0uv") == 0));
    crc = crcstep (crc, (u32) (strcmp (buf, "\0uv") > 0));
    buf[0] = 0;
    crc = crcstep (crc, (u32) (strcmp (buf, "\0uv") == 0));
    crc = crcstep (crc, (u32) (strcmp (buf, "") == 0));
    memcpy (buf, "gh\0ij", 6);
    crc = sl_hash (crc, buf, 6);

    /* The literal itself keeps all of its bytes */
    HASH ("ab\0cd");
    HASH (sl_zero);

    /* Continued lines */
    HASH (sl_cont);
    HASH (sl_three);
    HASH (sl_escape);
    HASH (sl_start);
    HASH (sl_end);
    HASH (sl_concat);
    HASH (sl_newline);
    HASH (SL_MACRO);
    HASH (SL_ID ("arg\
ument"));
    HASH (SL_STR ("quo\
ted"));
    LEN ("len\
gth");
    crc = crcstep (crc, (u32) (u8) '\
c');
    crc = crcstep (crc, (u32) (u8) '\\
n');
    return crc;
}
