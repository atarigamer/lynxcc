/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/*
** umbra_c.c - the C side of the Umbra engine: camera set-up and backdrop.
*/

#include "umbra.h"
#include <lynx/gfx.h>

static unsigned char have_sky;
static unsigned char look;

/* The backdrop fills the view first: a floor flat below the horizon, and above
** it a ceiling flat or two copies of a sky panorama. Flats are the same
** one-texel-wide columns the ray caster uses to cover floors, stretched to the
** full width, so covered and uncovered floor always match. */
static SCB_REHV_PAL floor_scb = {
    BPP_4 | TYPE_BACKNONCOLL, LITERAL | REHV, NO_COLLIDE,
    0, 0, 0, UM_HORIZON, 0xA000, 0x0100,
    { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
};
static SCB_REHV_PAL ceil_scb = {
    BPP_4 | TYPE_BACKNONCOLL, LITERAL | REHV | DRAWUP, NO_COLLIDE,
    0, 0, 0, UM_HORIZON - 1, 0xA000, 0x0100,
    { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
};
static SCB_REHV_PAL sky_scb[2] = {
    { BPP_3 | TYPE_BACKNONCOLL, PACKED | REHV, NO_COLLIDE,
      (char*)&sky_scb[1], 0, 0, 0, 0x0200, 0x0100, { 0x01, 0x23, 0x45, 0x67 } },
    { BPP_3 | TYPE_BACKNONCOLL, PACKED | REHV, NO_COLLIDE,
      (char*)&floor_scb, 0, 0, 0, 0x0200, 0x0100, { 0x01, 0x23, 0x45, 0x67 } }
};

void __fastcall__ um_look (unsigned char angle)
{
    look = angle;
    um_dirx = um_cos (angle);
    um_diry = um_sin (angle);
    um_rays ();
}

void __fastcall__ um_setsky (unsigned char* image)
{
    have_sky = image != 0;
    sky_scb[0].data = image;
    sky_scb[1].data = image;
}

void um_begin (void)
{
    um_cast ();
}

void __fastcall__ um_draw (const void* overlay)
{
    unsigned char* first;

    floor_scb.data = (unsigned char*)(um_flatlo[um_bgfloor] | (um_flathi[um_bgfloor] << 8));
    floor_scb.vpos = um_hor;
    if (have_sky) {
        /* 3 pixels per angle step: 768 pixels, three panoramas, per turn */
        int x = (unsigned char)(look + look + look);
        sky_scb[0].hpos = -x;
        sky_scb[1].hpos = 256 - x;
        sky_scb[0].vpos = sky_scb[1].vpos = (int)um_hor - UM_HORIZON - 4;
        first = (unsigned char*)&sky_scb[0];
    } else {
        ceil_scb.data = (unsigned char*)(um_flatlo[um_bgceil] | (um_flathi[um_bgceil] << 8));
        ceil_scb.vpos = um_hor - 1;
        ceil_scb.next = (char*)&floor_scb;
        first = (unsigned char*)&ceil_scb;
    }
    um_chain = (unsigned char*)&floor_scb;
    um_tail = overlay;
    um_link ();
    gfx_sprite (first);
}
