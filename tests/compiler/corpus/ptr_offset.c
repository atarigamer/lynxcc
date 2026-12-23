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
** p += n and p -= n with n of each integer type and pointers to objects of
** several sizes. The offset was scaled in the type of n, so a char lost the
** high byte: "int* p; p += c" with c == 200 moved by 144 bytes instead of 400
** (cc65 issue 1040). The pointer is a global, a local, a register variable, an
** array element, a struct member and reached through a pointer. Offsets are
** folded as element counts, which are the same on every machine; the pointers
** stay inside the buffer.
*/

#include "audit.h"

struct po_s3  { u8 b[3]; };
struct po_s7  { u8 b[7]; };
struct po_s64 { u8 b[64]; };

/* Large enough for 255 elements forward and 128 backward of the small types */
static u8 po_u8[400];
static u16 po_u16[400];
static u32 po_u32[400];
static struct po_s3 po_S3[400];
static struct po_s7 po_S7[400];
static struct po_s64 po_S64[24];

static const u8  po_n[8]  = { 0, 1, 63, 64, 127, 128, 200, 255 };
static const i8  po_s[8]  = { 0, 1, -1, 63, -64, 127, -127, -128 };
static const u8  po_n6[8] = { 0, 1, 2, 3, 4, 5, 7, 8 };
static const i8  po_s6[8] = { 0, 1, -1, 3, -4, 5, -7, -8 };

static u8 po_calls;
static u8 po_f (u8 v) { ++po_calls; return v; }

#define PO(T, NAME, BASE, MID, U, S)                                    \
struct po_h##NAME { u8 pad; T* p; };                                    \
static T* po_g##NAME;                                                   \
static T* po_a##NAME[3];                                                \
static struct po_h##NAME po_m##NAME;                                    \
static u32 po_t##NAME (u32 crc, u8 k)                                   \
{                                                                       \
    T* l = BASE + MID;                                                  \
    T* q;                                                               \
    register T* r = BASE + MID;                                         \
    T** pp = &q;                                                        \
    struct po_h##NAME* mp = &po_m##NAME;                                \
    u8  c = U[k];                                                       \
    i8  s = S[k];                                                       \
    u16 w = U[k];                                                       \
    i16 i = S[k];                                                       \
    i32 d = S[k];                                                       \
    /* locals, and back again */                                        \
    l += c; crc = crcstep (crc, (u32) (u16) (l - BASE));                \
    l -= c; crc = crcstep (crc, (u32) (u16) (l - BASE));                \
    l += s; crc = crcstep (crc, (u32) (u16) (l - BASE));                \
    l -= s; crc = crcstep (crc, (u32) (u16) (l - BASE));                \
    l += w; l -= i; l += d;                                             \
    crc = crcstep (crc, (u32) (u16) (l - BASE));                        \
    /* register variable */                                             \
    r += c; crc = crcstep (crc, (u32) (u16) (r - BASE));                \
    r -= c; r -= s; crc = crcstep (crc, (u32) (u16) (r - BASE));        \
    /* through a pointer, a global, an array element, a member */       \
    q = BASE + MID;                                                     \
    *pp += c; crc = crcstep (crc, (u32) (u16) (q - BASE));              \
    *pp -= c; *pp += s; crc = crcstep (crc, (u32) (u16) (q - BASE));    \
    po_g##NAME = BASE + MID;                                            \
    po_g##NAME += c;                                                    \
    crc = crcstep (crc, (u32) (u16) (po_g##NAME - BASE));               \
    po_g##NAME -= c; po_g##NAME -= s;                                   \
    crc = crcstep (crc, (u32) (u16) (po_g##NAME - BASE));               \
    po_a##NAME[k & 1u] = BASE + MID;                                    \
    po_a##NAME[k & 1u] += c;                                            \
    crc = crcstep (crc, (u32) (u16) (po_a##NAME[k & 1u] - BASE));       \
    po_a##NAME[2] = BASE + MID;                                         \
    po_a##NAME[2] -= s;                                                 \
    crc = crcstep (crc, (u32) (u16) (po_a##NAME[2] - BASE));            \
    mp->p = BASE + MID;                                                 \
    mp->p += c; mp->p -= c; mp->p += s;                                 \
    crc = crcstep (crc, (u32) (u16) (mp->p - BASE));                    \
    po_m##NAME.p -= s; po_m##NAME.p += c;                               \
    crc = crcstep (crc, (u32) (u16) (mp->p - BASE));                    \
    /* offsets that are expressions; the value of the assignment */     \
    l = BASE + MID;                                                     \
    l += po_f (c); crc = crcstep (crc, (u32) (u16) (l - BASE));         \
    l -= po_f (c); crc = crcstep (crc, (u32) (u16) (l - BASE));         \
    l += (u8) (c >> 1); l -= (u8) (c >> 1);                             \
    l += U[k]; l -= *(U + k); l += c--; l -= c;                         \
    crc = crcstep (crc, (u32) (u16) (l - BASE));                        \
    crc = crcstep (crc, (u32) (u16) ((l += U[k]) - BASE));              \
    crc = crcstep (crc, (u32) (u16) ((l -= (po_f (1), 2)) - BASE));     \
    /* the forms that always were right */                              \
    l = BASE + MID;                                                     \
    l = l + U[k]; l = l - U[k]; l = S[k] + l;                           \
    crc = crcstep (crc, (u32) (u16) (l - BASE));                        \
    crc = crcstep (crc, (u32) (u16) (&l[U[k]] - BASE));                 \
    return crc;                                                         \
}

PO (u8,            U8,  po_u8,  140, po_n,  po_s)
PO (u16,           U16, po_u16, 140, po_n,  po_s)
PO (u32,           U32, po_u32, 140, po_n,  po_s)
PO (struct po_s3,  S3,  po_S3,  140, po_n,  po_s)
PO (struct po_s7,  S7,  po_S7,  140, po_n,  po_s)
PO (struct po_s64, S64, po_S64,  12, po_n6, po_s6)

/* The use this is about: step through a table by the length of a row */
static u16 po_rows (void)
{
    const u16* p = po_u16;
    u8 w = 133;
    u8 y;
    u16 h = 0;
    for (y = 0; y < 3; ++y) {
        h = (u16) (h * 7u + *p);
        p += w;
    }
    return h;
}

u32 t_ptr_offset (void)
{
    u32 crc = 0;
    u16 i;
    u8 k;
    for (i = 0; i < 400u; ++i) {
        po_u16[i] = (u16) (i * 257u);
    }
    crc = crcstep (crc, (u32) po_rows ());
    for (k = 0; k < 8; ++k) {
        crc = po_tU8 (crc, k);
        crc = po_tU16 (crc, k);
        crc = po_tU32 (crc, k);
        crc = po_tS3 (crc, k);
        crc = po_tS7 (crc, k);
        crc = po_tS64 (crc, k);
    }
    return crcstep (crc, (u32) po_calls);
}
