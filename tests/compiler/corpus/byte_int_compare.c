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
** G4 (design/LYNX_LLVMMOS_GAP_DESIGN.md sec. 12): a relational compare whose
** left side is a zero-extended byte and whose right side is a computed int
** is done inline: the rhs high byte is tested first (non-zero decides the
** compare), else an 8-bit compare. Every operator, signed and unsigned, over
** right sides around 0, 255/256 and the sign boundary, as a value and as a
** branch. Also add/and/or/xor whose rhs stores to another variable on the
** way (crc ^= *p++ << 8): those may now be inlined too.
*/

#include "audit.h"

volatile u8 bic_seed = 1;

static const i16 bic_r[] = {
    -32768, -32767, -257, -256, -255, -2, -1, 0, 1, 2, 127, 128,
    254, 255, 256, 257, 511, 0x7EFF, 0x7FFF
};
static const u8 bic_l[] = { 0, 1, 2, 127, 128, 129, 200, 254, 255 };

static u8 bic_buf[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };

u32 t_byte_int_compare (void)
{
    u32 crc = 0;
    u8 li, ri, l;
    i16 r;
    u16 ur;
    u8 bits;

    for (li = 0; li < sizeof (bic_l); ++li) {
        for (ri = 0; ri < sizeof (bic_r) / sizeof (bic_r[0]); ++ri) {
            l = (u8) (bic_l[li] * bic_seed);
            /* computed (non-direct) right sides */
            r = (i16) (bic_r[ri] + (i16) (bic_seed - 1));
            ur = (u16) r;
            bits = 0;
            /* signed int compares, value use */
            bits |= (u8) (l <  (i16) (r + 0));
            bits |= (u8) ((l >= (i16) (r - (i16) (bic_seed - 1))) << 1);
            bits |= (u8) ((l >  (i16) (r ^ 0)) << 2);
            bits |= (u8) ((l <= (i16) (r | 0)) << 3);
            /* unsigned compares */
            bits |= (u8) ((l <  (u16) (ur + 0u)) << 4);
            bits |= (u8) ((l >= (u16) (ur - (u16) (bic_seed - 1))) << 5);
            bits |= (u8) ((l >  (u16) (ur ^ 0u)) << 6);
            bits |= (u8) ((l <= (u16) (ur | 0u)) << 7);
            crc = crcstep (crc, (u32) bits);
            /* branch use, like j < 63 - i */
            if (l < 63 - (i16) bic_l[ri % sizeof (bic_l)]) {
                crc = crcstep (crc, 0x51u);
            }
            if ((u8) (l + 1) >= (i16) (r - 1)) {
                crc = crcstep (crc, 0x52u);
            }
        }
    }

    /* xor/or/add with a store inside the rhs */
    {
        u16 c = 0xFFFFu, o = 0, s = 0, a = 0x0F0Fu;
        const u8* p = bic_buf;
        u8 k;
        for (k = 0; k < 8; ++k) {
            c ^= (u16) *p++ << 8;
            crc = crcstep (crc, (u32) c);
        }
        p = bic_buf;
        for (k = 0; k < 8; ++k) {
            o |= (u16) *p++ << (k & 7);
            s = (u16) (s + *p++);
            if (k & 1) {
                p -= 2;
            }
            a &= (u16) ((u16) *p++ | 0xF000u);
            p = bic_buf + (k & 3);
            crc = crcstep (crc, (u32) o);
            crc = crcstep (crc, (u32) s);
            crc = crcstep (crc, (u32) a);
        }
    }
    return crc;
}
