/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* no-host hw-ok: drives the Suzy math unit straight from C through the
** <lynx.h> register macros, so it only means something on the cart; the
** software product computed next to each Suzy one is its own oracle.
**
** Compiler-audit corpus (design/LYNX_COMPILER_AUDIT_DESIGN.md sec. T7,
** design/LYNX_HW_REGISTER_ORDER_DESIGN.md): a 16-bit Suzy register must be
** written LOW byte first. Writing the low byte (MATHD/MATHB) clears the
** high byte (MATHC/MATHA), and writing MATHA starts the multiply. Several
** cc65 peepholes (OptStore5, OptLoad2, OptTransfers3, OptShift5) used to
** emit the high-byte store first, so `FACTOR_B = b; FACTOR_A = a;` lost
** b's high byte and multiplied before a's low byte arrived. O0 keeps the
** codegen's low-first order, so any level that reorders diverges here; the
** asm scan (cartbuild.scan_hw_order) flags the same thing statically.
**
** Each function below is shaped to reach one of those passes.
*/

#include <lynx/lynx.h>
#include "audit.h"

u16 hw_ga, hw_gb;               /* globals: lda/ldx/sta/stx (OptStore5) */
u8  hw_gc;                      /* char << 8 via tax (OptTransfers3) */

static u16 suzy_product (void)
{
    while (SUZY.sprsys & 0x80) {
        /* wait for the math-working bit to clear */
    }
    return PRODUCT0;
}

/* globals into both factors */
static u16 mul_globals (void)
{
    FACTOR_B = hw_gb;
    FACTOR_A = hw_ga;
    return suzy_product ();
}

/* parameters from the C stack (OptLoad2's inline ldaxysp) */
static u16 mul_params (u16 a, u16 b)
{
    FACTOR_B = b;
    FACTOR_A = a;
    return suzy_product ();
}

/* a stack local written to two registers */
static u16 mul_local (u16 a)
{
    u16 t = (u16) (a + 3u);
    FACTOR_B = t;
    FACTOR_A = t;
    return suzy_product ();
}

/* right shift of a global straight into a register (OptShift5) */
static u16 mul_shift (void)
{
    FACTOR_B = (u16) (hw_gb >> 1);
    FACTOR_A = (u16) (hw_ga >> 1);
    return suzy_product ();
}

/* byte moved into the high half (OptTransfers3) */
static u16 mul_high (void)
{
    FACTOR_B = (u16) ((u16) hw_gc << 8);
    FACTOR_A = 3u;
    return suzy_product ();
}

u32 t_hw_store_order (void)
{
    u32 crc = 0;
    static u16 v[6] = { 0x0001u, 0x0045u, 0x0123u, 0x0201u, 0x1234u, 0xFFFFu };
    u8 i, j;

    for (i = 0; i < 6; ++i) {
        for (j = 0; j < 6; ++j) {
            u16 a = v[i], b = v[j];

            hw_ga = a;
            hw_gb = b;
            hw_gc = (u8) b;

            crc = crcstep (crc, (u32) mul_globals ());
            crc = crcstep (crc, (u32) (u16) (a * b));
            crc = crcstep (crc, (u32) mul_params (a, b));
            crc = crcstep (crc, (u32) mul_local (a));
            crc = crcstep (crc, (u32) (u16) ((u16) (a + 3u) * (u16) (a + 3u)));
            crc = crcstep (crc, (u32) mul_shift ());
            crc = crcstep (crc, (u32) (u16) ((u16) (a >> 1) * (u16) (b >> 1)));
            crc = crcstep (crc, (u32) mul_high ());
            crc = crcstep (crc, (u32) (u16) ((u16) ((u16) (u8) b << 8) * 3u));
        }
    }
    return crc;
}
