/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in this directory.
*/

/*
** fontinsert.c - Demonstrates the "INSERT GAME" Lynx graphics font.
**
** The font copies the lettering of the screen the Atari Lynx shows when it
** cannot load a cartridge (see design/LYNX_GFX_FONTINSERT_DESIGN.md). It is a
** proportional all-caps font with a transparent background, drawn in the
** current pen. gfx_setfont_insertgame selects it; the program never calls
** gfx_setfont, so the compact and proportional caps fonts are not linked.
**
** Build:  cl65 -Ors -o fontinsert.lnx fontinsert.c
*/

#include <lynx/lynx.h>
#include <lynx/gfx.h>
#include <6502.h>

/* Draw s centred on the screen at the current text scale. */
static void centre (int y, const char* s)
{
    gfx_outtextxy ((160 - gfx_gettextwidth (s)) >> 1, y, s);
}

void main (void)
{
    gfx_init ();
    CLI ();
    while (gfx_busy ()) {}
    gfx_setdefpalette ();
    gfx_setframerate (60);
    gfx_setcollisiondetection (0);

    gfx_setcolor (COLOR_BLACK);
    gfx_clear ();

    gfx_setfont_insertgame ();

    gfx_setcolor (COLOR_YELLOW);
    gfx_settextscale (0x300, 0x300);
    centre (10, "INSERT");
    centre (30, "GAME");
    gfx_settextscale (0x100, 0x100);

    gfx_setcolor (COLOR_WHITE);
    centre (56, "ABCDEFGHIJKLM");
    centre (64, "NOPQRSTUVWXYZ");
    centre (76, "0123456789 + -");

    gfx_setcolor (COLOR_GREEN);
    centre (90, "PLEASE TRY AGAIN!");

    gfx_updatedisplay ();
    for (;;) {}
}
