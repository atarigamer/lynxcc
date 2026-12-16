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
** CS_IsBasicBlock (codeseg.c) returned early on a label kept for a switch
** jump table (CLF_RETAINED) without clearing the marks it had already set
** on branches in the range. GetRegInfo takes a marked entry as already
** visited, so OptUnusedLoads then dropped a load still used past such a
** branch: the "ldx #$00" of "&arr[i + 1]" (ina / bne / inx), "ldx sp+1"
** of a local's address, and more. Found as the examples/games/starship
** draw() miscompile (no sprites drawn) when comparing every example on the
** optimiser branch against master. This file reproduces that function's
** shape: SCB-style next-pointer chains built in loops, the address of two
** locals passed out, and a switch with a jump table.
*/

#include "audit.h"

struct rl_scb { u8 ctl; char* next; u8 data[20]; };

static struct rl_scb rl_a[12];
static struct rl_scb rl_b[5];
static struct rl_scb rl_end;
volatile u8 rl_state = 2;
volatile u8 rl_frame = 7;
static u8 rl_out[8];

static void rl_pens (u8* a, u8* b)
{
    *a = (u8) (rl_frame + 3u);
    *b = (u8) (rl_frame ^ 0x5Au);
}

static void rl_put (u8 k, u8 v)
{
    rl_out[k & 7u] = (u8) (rl_out[k & 7u] + v);
}

static void rl_draw (void)
{
    u8 i, pa, pb;

    for (i = 0; i < 11; ++i)
        rl_a[i].next = (char*) &rl_a[i + 1];
    rl_a[11].next = (char*) &rl_end;

    for (i = 0; i < 4; ++i)
        rl_b[i].next = (char*) &rl_b[i + 1];
    rl_end.next = (char*) &rl_b[0];

    rl_pens (&pa, &pb);
    for (i = 0; i < 5; ++i)
        rl_b[i].data[0] = (u8) (0xF0u | ((i & 1u) ? pb : pa));

    switch (rl_state) {
    case 0: rl_put (0, 1); break;
    case 1: rl_put (1, 2); break;
    case 2: rl_put (2, (rl_frame & 4u) ? 3 : 4); rl_put (3, 5); break;
    case 3: rl_put (4, 6); rl_put (5, (rl_frame & 16u) ? 7 : 8); break;
    case 4: rl_put (6, 9); rl_put (7, 10); break;
    }
}

u32 t_retained_label_marks (void)
{
    u32 crc = 0;
    u8 k;
    for (k = 0; k < 6; ++k) {
        rl_state = k;
        rl_frame = (u8) (k * 5u + 1u);
        rl_draw ();
        crc = crcstep (crc, (u32) (u16) ((struct rl_scb*) rl_a[k].next - rl_a));
        crc = crcstep (crc, (u32) (u16) ((struct rl_scb*) rl_a[11].next == &rl_end));
        crc = crcstep (crc, (u32) (u16) ((struct rl_scb*) rl_b[k % 4u].next - rl_b));
        crc = crcstep (crc, (u32) (u16) ((struct rl_scb*) rl_end.next - rl_b));
        crc = crcstep (crc, (u32) rl_b[k % 5].data[0]);
        crc = crcstep (crc, (u32) rl_out[k]);
    }
    return crc;
}
