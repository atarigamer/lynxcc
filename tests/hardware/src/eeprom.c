/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Serial EEPROM of CELLS words, READ and WRITE are the functions for the chip */
#include <lynx/lynx.h>
#include "hw.h"

static unsigned value (unsigned cell)
{
    return cell * 0x6487U ^ 0x8001U;
}

int main (void)
{
    static const unsigned bits[] = { 0x0000, 0xFFFF, 0x8000, 0x0001, 0xAAAA, 0x1234 };
    unsigned cell;
    unsigned char i;

    for (cell = 0; cell < CELLS; cell += STEP) {
        WRITE (cell, value (cell));
    }
    WRITE (CELLS - 1, value (CELLS - 1));
    for (cell = 0; cell < CELLS && READ (cell) == value (cell); cell += STEP) ;
    ck (cell >= CELLS);
    ck (READ (CELLS - 1) == value (CELLS - 1));
    for (i = 0; i < sizeof bits / sizeof bits[0]; ++i) {
        WRITE (1, bits[i]);
        ck (READ (1) == bits[i]);
    }
    ck (READ (0) == value (0));

    /* A number that is too large selects a cell, it isn't another command */
    READ (CELLS * 2);
    WRITE (CELLS * 2, 77);
    ck (READ (0) == 77 || READ (0) == value (0));
    ck (READ (CELLS - 1) == value (CELLS - 1));

    finish ();
    return 0;
}
