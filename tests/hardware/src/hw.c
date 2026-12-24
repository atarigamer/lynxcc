/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

#include "hw.h"

unsigned char hw_out[1024];
unsigned hw_len;
volatile unsigned char hw_done[4];

void put (unsigned char v)
{
    if (hw_len < sizeof hw_out) {
        hw_out[hw_len++] = v;
    }
}

void put16 (unsigned v)
{
    put ((unsigned char) v);
    put ((unsigned char) (v >> 8));
}

void ck (unsigned char ok)
{
    put (ok ? '+' : '-');
}

void finish (void)
{
    hw_done[0] = 'L';
    hw_done[1] = 'Y';
    hw_done[2] = 'N';
    hw_done[3] = 'X';
    for (;;) ;
}
