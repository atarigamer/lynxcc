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
** Static arrays that are declared without a size, used, and defined later in the
** file (cc65 issue 975): the code used a local label that was never defined, so
** the program did not link. The host compiler accepts this as an extension.
*/

#include "audit.h"

struct fa_s {
    u8  a;
    u16 b;
};

static const u8     fa_bytes[];
static const u16    fa_words[];
static const char*  fa_names[];
static struct fa_s  fa_structs[];
static u16          fa_sized[4];
static const u8     fa_first[] = { 9, 8, 7 };

/* Used before they are defined */
static u32 fa_early (u32 crc, u8 n)
{
    const u8* p = fa_bytes;
    u8 i;
    for (i = 0; i < n; ++i) {
        crc = crcstep (crc, (u32) fa_bytes[i]);
        crc = crcstep (crc, (u32) fa_words[i]);
        crc = crcstep (crc, (u32) (u8) fa_names[i][0]);
        crc = crcstep (crc, (u32) fa_structs[i].b);
        fa_structs[i].a += (u8) (i + 1u);
        fa_sized[i] = (u16) (*p++ + fa_first[2]);
    }
    crc = crcstep (crc, (u32) fa_words[1]);
    return crcstep (crc, (u32) (u16) (&fa_words[2] - fa_words));
}

/* A second declaration changes nothing */
static const u8     fa_bytes[];
static const u8     fa_first[];

static const u8     fa_bytes[] = { 0x11, 0x92, 0xF3 };
static const u16    fa_words[] = { 0x1234u, 0xFEDCu, 0x00FFu, 7 };
static const char*  fa_names[] = { "red", "green", "blue" };
static struct fa_s  fa_structs[] = { { 1, 0x101u }, { 2, 0x202u }, { 3, 0xF303u } };

static const u16    fa_words[];

/* And after that, with the size known */
static u32 fa_late (u32 crc)
{
    u8 i;
    crc = crcstep (crc, (u32) (sizeof (fa_bytes) / sizeof (fa_bytes[0])));
    crc = crcstep (crc, (u32) (sizeof (fa_words) / sizeof (fa_words[0])));
    crc = crcstep (crc, (u32) (sizeof (fa_first) / sizeof (fa_first[0])));
    for (i = 0; i < 3; ++i) {
        crc = crcstep (crc, (u32) fa_structs[i].a);
        crc = crcstep (crc, (u32) fa_sized[i]);
        crc = crcstep (crc, (u32) (u8) fa_names[i][2]);
    }
    return crcstep (crc, (u32) fa_words[3]);
}

u32 t_forward_arrays (void)
{
    /* The structs are restored, as the function runs more than once */
    u32 crc;
    u8  i;
    for (i = 0; i < 3; ++i) {
        fa_structs[i].a = i;
    }
    crc = fa_early (0, 3);
    return fa_late (crc);
}
