/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Draw the sprites of sprites.h, which hardware_check.py writes, and compare
** the screen with the images they were made from.
*/
#include <lynx/lynx.h>
#include "hw.h"

typedef struct {
    const unsigned char* data;
    const unsigned char* image;         /* One byte per pixel */
    unsigned char width, height;
    unsigned char ax, ay;               /* Action point */
    unsigned char ctl0, ctl1;
    signed char edge;                   /* Pen that may be missing, or -1 */
} Sprite;

#include "sprites.h"

#define PAGE ((unsigned char*) 0xE018)
#define FILL 13                         /* Around the sprite */

static SCB_REHV_PAL scb = {
    0, 0, 0x20, 0, 0, 0, 0, 0x100, 0x100,
    { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
};

static unsigned char pixel (unsigned char x, unsigned char y)
{
    unsigned char b = PAGE[y * 80U + x / 2];
    return (x & 1) ? b & 15 : b >> 4;
}

/* A literal line is padded to whole bytes, which draws pen 0 after its end */
static unsigned char beside (unsigned char x, unsigned char y)
{
    unsigned char pen = pixel (x, y);
    return pen == FILL || pen == 0;
}

static unsigned char check (const Sprite* s, unsigned char left, unsigned char top)
{
    const unsigned char* p = s->image;
    unsigned char x, y, got;
    for (y = 0; y < s->height; ++y) {
        if (!beside (left - 1, top + y) || !beside (left + s->width, top + y)) {
            return 0;
        }
        for (x = 0; x < s->width; ++x, ++p) {
            got = pixel (left + x, top + y);
            if (got != *p && (*p != s->edge || got != FILL)) {
                return 0;
            }
        }
    }
    for (x = 0; x < s->width; ++x) {
        if (pixel (left + x, top - 1) != FILL || pixel (left + x, top + s->height) != FILL) {
            return 0;
        }
    }
    return 1;
}

int main (void)
{
    unsigned char i, left, top;
    const Sprite* s = sprites;

    gfx_init ();
    gfx_setcolor (FILL);
    for (i = 0; i < sizeof sprites / sizeof sprites[0]; ++i, ++s) {
        left = 9 + (i & 1);
        top = 2;
        gfx_clear ();
        scb.sprctl0 = s->ctl0;
        scb.sprctl1 = s->ctl1;
        scb.data = (unsigned char*) s->data;
        scb.hpos = left + s->ax;
        scb.vpos = top + s->ay;
        gfx_sprite (&scb);
        ck (check (s, left, top));
    }
    finish ();
    return 0;
}
