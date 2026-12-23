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
** Operands of binary operations that the compiler treated as something they are
** not: a stack variable at an offset that was no longer right, a value whose sign
** was tested after the flags had been overwritten, a constant that had already
** been loaded, and a byte at a fixed address that was taken for a constant (cc65
** issue 1075, an internal compiler error).
*/

#include "audit.h"

/* The left operand of the operation is a value that was just assigned through a
** pointer. The address of the target is taken off the C stack between the load of
** the value and the push of the operand.
*/
struct so_r {
    u16 x;
    u8  y;
    i16 z;
};

static struct so_r so_a[4];
static u16         so_w[4];
static u8          so_b[4];

static u32 so_assign (u32 crc, u16 v, u8 b)
{
    struct so_r* p = so_a;
    u16*         w = so_w;
    u8*          c = so_b;
    u16          k = v;
    u16          m = 0x0F0Fu;
    u8           d = b;

    crc = crcstep (crc, (u32) (u16) ((p->x = k) + 0xFFFBu));
    crc = crcstep (crc, (u32) (u16) ((p->x = k) - m));
    crc = crcstep (crc, (u32) (u16) ((p[1].x = k) & m));
    crc = crcstep (crc, (u32) (u16) ((p[2].x = m) | k));
    crc = crcstep (crc, (u32) (u16) ((*w = k) ^ m));
    crc = crcstep (crc, (u32) (u16) ((w[2] = m) + k));
    crc = crcstep (crc, (u32) (u16) ((w[1] = k) + (w[3] = m)));
    crc = crcstep (crc, (u32) (u16) ((*c = d) + k));
    crc = crcstep (crc, (u32) (u16) ((c[3] = d) - m));
    crc = crcstep (crc, (u32) ((p->x = k) == m));
    crc = crcstep (crc, (u32) ((p->x = k) > m));
    crc = crcstep (crc, (u32) (u16) (((p->x = k) + 1u) * 3u));
    crc = crcstep (crc, (u32) ((p->z = -300) < (i16) d));
    crc = crcstep (crc, (u32) (u16) (p[0].x + p[1].x + p[2].x + p[0].z));
    return crcstep (crc, (u32) (u16) (w[0] + w[1] + w[2] + w[3] + c[0] + c[3]));
}

/* One operand is long, the other one has a known value but code in front, or is a
** byte at a fixed address. Both must be extended to 32 bits.
*/
static u8  so_g = 4;
static u16 so_n;

static u32 so_long (void)
{
    return 0x12340000UL;
}

static i32 so_slong (void)
{
    return -70000L;
}

static u16 so_count (void)
{
    return ++so_n;
}

static u32 so_extend (u32 crc)
{
    crc = crcstep (crc, so_long () + ((so_g > 256) - 1));
    crc = crcstep (crc, so_long () - ((so_g > 256) + 7));
    crc = crcstep (crc, (u32) (so_slong () + (so_count (), 5)));
    crc = crcstep (crc, (u32) (so_slong () - (so_count (), 5)));
    crc = crcstep (crc, (u32) (so_slong () + (so_count (), -5)));
    crc = crcstep (crc, (u32) (so_slong () * (so_count (), 3)));
    crc = crcstep (crc, (u32) (so_slong () / (so_count (), 3)));
    crc = crcstep (crc, so_long () | (so_count (), 0x7001));
    crc = crcstep (crc, (u32) (so_slong () < (so_count (), -5)));
    crc = crcstep (crc, (u32) ((so_count (), 5) + so_slong ()));
    crc = crcstep (crc, (u32) ((so_count (), 5) - so_slong ()));
    return crcstep (crc, (u32) so_n);
}

/* The reset vector doesn't change, so its value cancels out */
#ifdef __CC65__
#define SO_FIXED        (*(u8*) 0xFFFC)
#else
static u8 so_fixed = 0x5A;
#define SO_FIXED        so_fixed
#endif

static u32 so_address (u32 crc)
{
    i32 v = 0x00123456L;
    u16 k = SO_FIXED;
    crc = crcstep (crc, (u32) (SO_FIXED + v - k));
    crc = crcstep (crc, (u32) (v + SO_FIXED - k));
    crc = crcstep (crc, (u32) (v - SO_FIXED + k));
    crc = crcstep (crc, (u32) (k - (SO_FIXED - v)));
    crc = crcstep (crc, (u32) (SO_FIXED + 0x10000L - k));
    crc = crcstep (crc, (u32) (0x10000L + SO_FIXED - k));
    crc = crcstep (crc, (u32) (0x10000L - SO_FIXED + k));
    return crcstep (crc, (u32) (u16) (SO_FIXED - SO_FIXED));
}

/* The left operand is on the stack while a local variable is loaded, tested and
** used. The index of the load must be loaded again before the test, but must not
** change its result: a sign extension and a "? :" depend on it.
*/
static u8 so_s8[4];

static u32 so_tested (u32 crc, i16 start)
{
    u16* w = so_w;
    u8*  c = so_s8;
    i16  k = start;
    i8   s = (i8) start;

    while (k-- > 0) {
        c[k & 3] = (u8) k;
    }
    *w = (u16) (((k >> 13) ^ k) ? ((0 != k) ? 1 : 0) : 0);
    crc = crcstep (crc, (u32) *w);
    k = (i16) (start - 300);
    w[1] = (u16) ((k >> 9) ^ k);
    crc = crcstep (crc, (u32) w[1]);
    w[2] = (u16) ((k >> 13) + k);
    crc = crcstep (crc, (u32) w[2]);
    w[3] = (u16) ((s ? k : start) - k);
    crc = crcstep (crc, (u32) w[3]);
    crc = crcstep (crc, (u32) (u16) (k - (s < 0 ? s : start)));
    crc = crcstep (crc, (u32) (u16) ((k >> 8) | (s >> 2)));
    return crcstep (crc, (u32) c[0]);
}

u32 t_stack_operands (void)
{
    u32 crc = so_assign (0, 0x1234u, 0xA5);
    crc = so_assign (crc, 0xFFFEu, 0x01);
    crc = so_tested (crc, 7);
    crc = so_tested (crc, 200);
    crc = so_tested (crc, 0);
    crc = so_extend (crc);
    return so_address (crc);
}
