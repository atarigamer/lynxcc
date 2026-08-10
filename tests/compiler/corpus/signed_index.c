/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Compiler-audit corpus (design/LYNX_COMPILER_AUDIT_DESIGN.md).
**
** Signed-char array indexing in every shape the direct-indexed folds
** rewrite (design/LYNX_SIGNED_INDEXED_FOLD_DESIGN.md): variable and
** constant subscripts, reads into signed-char and int destinations,
** stores of unsigned and signed values, and compound assignment. Values
** span the sign boundary so every sign-extension tail (bpl/dex or the
** cmp #$80 form) is exercised and checked against both oracles. The
** unsigned twin array pins the unaffected paths.
*/

#include "audit.h"

static i8 sarr[16];
static u8 uarr[16];

u32 t_signed_index (void)
{
    u32 crc = 0;
    u8 i;
    i8 v;

    /* seed with values spanning the sign boundary */
    for (i = 0; i < 16; ++i) {
        sarr[i] = (i8) (u8) ((u8) (i * 0x21u) - 0x60u);
        uarr[i] = (u8) (i * 0x37u);
    }

    /* variable-subscript reads: signed-char and int destinations */
    for (i = 0; i < 16; ++i) {
        crc = crcstep (crc, (u32) (u8) sarr[i]);
        crc = crcstep (crc, (u32) (int) sarr[i]);
    }

    /* a cast at the read decides the codegen tail, not the array:
    ** unsigned array read back as signed */
    for (i = 0; i < 16; ++i) {
        crc = crcstep (crc, (u32) (int) (i8) uarr[i]);
    }

    /* variable-subscript stores: unsigned and signed values */
    for (i = 0; i < 8; ++i) {
        sarr[i] = (i8) (u8) (0xC0u + i);
        crc = crcstep (crc, (u32) (int) sarr[i]);
    }
    for (i = 8; i < 16; ++i) {
        v = (i8) (u8) (0x40u - (u8) (3u * i));
        sarr[i] = v;
        crc = crcstep (crc, (u32) (int) v);
    }

    /* constant-subscript reads and writes on both sides of the sign
    ** boundary */
    crc = crcstep (crc, (u32) (int) sarr[1]);
    crc = crcstep (crc, (u32) (int) sarr[13]);
    sarr[2] = (i8) 0x7F;
    sarr[3] = (i8) 0x80;
    crc = crcstep (crc, (u32) (int) sarr[2]);
    crc = crcstep (crc, (u32) (int) sarr[3]);

    /* compound assignment through the signed array (the read-modify-write
    ** fold's shape: load, sign-extended arithmetic, store back) */
    for (i = 0; i < 16; ++i) {
        sarr[i] += (i8) 0x15;
        sarr[i] -= (i8) (u8) (i & 3u);
        crc = crcstep (crc, (u32) (int) sarr[i]);
    }

    /* whole-array fold: nothing else may have been clobbered */
    for (i = 0; i < 16; ++i) {
        crc = crcstep (crc, (u32) (u8) sarr[i]);
        crc = crcstep (crc, (u32) uarr[i]);
    }
    return crc;
}
