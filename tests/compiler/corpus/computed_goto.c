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
** Computed goto with label addresses that are taken before and after the label, a
** comparison of labels, several jumps, and jumps back.
*/

#include "audit.h"

/* A small interpreter: the jumps are at several places */
static u16 cg_run (const u8* p)
{
    static const void* const op[] = { &&stop, &&add, &&dbl, &&sub, &&skip };
    static u16 acc;
    static u8 c;
    acc = 1;
    c = *p;
    goto *op[c];
add:
    acc += *++p;
    c = *++p;
    goto *op[c];
dbl:
    acc += acc;
    c = *++p;
    goto *op[c];
sub:
    acc -= *++p;
skip:
    c = *++p;
    goto *op[c];
stop:
    return acc;
}

/* The address is taken behind the label */
static u8 cg_back (u8 n)
{
    static void* x[2];
    static u8 k;
    k = 0;
again:
    k += 3;
    if (--n == 0) {
        return k;
    }
    x[1] = &&again;
    goto *x[1];
}

/* Labels that are compared. Two of them mark the same place. */
static u8 cg_cmp (u8 n)
{
    static const void* const t[] = { &&l0, &&l1, &&l2 };
    goto *t[n];
l0:
    if (t[0] != t[1]) {
        return 31;
    }
    return 13;
l1:
l2:
    return (u8) (41 + n);
}

u32 t_computed_goto (void)
{
    static const u8 p1[] = { 1, 200, 2, 2, 3, 5, 4, 1, 77, 0 };
    static const u8 p2[] = { 0 };
    static const u8 p3[] = { 4, 4, 2, 3, 9, 0 };
    u32 crc = 0;
    u8 i;

    crc = crcstep (crc, (u32) cg_run (p1));
    crc = crcstep (crc, (u32) cg_run (p2));
    crc = crcstep (crc, (u32) cg_run (p3));
    for (i = 1; i < 6; ++i) {
        crc = crcstep (crc, (u32) cg_back (i));
    }
    for (i = 0; i < 3; ++i) {
        crc = crcstep (crc, (u32) cg_cmp (i));
    }
    return crc;
}
