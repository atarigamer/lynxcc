/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Pages, gfx_clearrows, clock and the joypad. hardware_check.py presses keys */
#include <lynx/lynx.h>
#include <lynx/joystick.h>
#include <time.h>
#include "hw.h"

#define PAGE0 ((unsigned char*) 0xE018)
#define PAGE1 ((unsigned char*) 0xC038)

/* Are rows [first, first + count) of the page filled with the pen? The CPU sees
** the hardware registers instead of the memory from $FC00 to $FDFF.
*/
static unsigned char rows (const unsigned char* page, unsigned char first,
                           unsigned char count, unsigned char pen)
{
    const unsigned char* p = page + first * 80U;
    const unsigned char* end = p + count * 80U;
    pen |= pen << 4;
    for (; p != end; ++p) {
        if (*p != pen && ((unsigned) p & 0xFE00) != 0xFC00) {
            return 0;
        }
    }
    return 1;
}

static void clear (unsigned char pen)
{
    gfx_setcolor (pen);
    gfx_clear ();
}

static void swap (void)
{
    gfx_updatedisplay ();
    while (gfx_busy ()) ;
}

int main (void)
{
    unsigned joy, last = 0;
    clock_t start;
    unsigned char i;

    gfx_init ();
    clear (3);
    ck (rows (PAGE0, 0, 102, 3));
    gfx_setcolor (7);
    gfx_clearrows (10, 0);
    ck (rows (PAGE0, 0, 102, 3));
    gfx_clearrows (10, 5);
    ck (rows (PAGE0, 0, 10, 3) && rows (PAGE0, 10, 5, 7) && rows (PAGE0, 15, 87, 3));
    gfx_clearrows (100, 50);            /* Clipped at the end of the screen */
    ck (rows (PAGE0, 99, 1, 3) && rows (PAGE0, 100, 2, 7));

    gfx_setdrawpage (1);
    clear (5);
    ck (rows (PAGE1, 0, 102, 5) && rows (PAGE0, 0, 10, 3));
    swap ();                            /* Now page 1 is shown */
    clear (6);
    ck (rows (PAGE1, 0, 102, 5) && rows (PAGE0, 0, 102, 6));
    swap ();
    clear (8);
    ck (rows (PAGE1, 0, 102, 8) && rows (PAGE0, 0, 102, 6));

    /* Drawing while a swap is pending must stay inside the pages */
    for (i = 0; i < 200; ++i) {
        gfx_updatedisplay ();
        clear (i & 15);
    }
    while (gfx_busy ()) ;
    ck (rows (PAGE0, 0, 102, 7) || rows (PAGE1, 0, 102, 7));

    ck (CLOCKS_PER_SEC == 60);
    ck (gfx_setframerate (61) != 0);
    ck (gfx_setframerate (50) == 0 && CLOCKS_PER_SEC == 50);
    ck (gfx_setframerate (75) == 0 && CLOCKS_PER_SEC == 75);
    start = clock ();
    while (clock () - start < 75) ;

    put (0xFF);
    while (last != 0x100) {             /* Pause ends the test */
        joy = joy_read ();
        if (joy != last && joy) {
            put16 (joy);
        }
        last = joy;
    }
    finish ();
    return 0;
}
