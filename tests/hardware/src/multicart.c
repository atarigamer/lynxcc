/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* A multicart menu that starts game GAME, and the game, which tells its number.
** The menu is over when the game runs, so the game alone uses hw_out.
*/
#include <lynx/lynx.h>
#include <lynx/multicart.h>
#include "hw.h"

int main (void)
{
#ifdef MENU
    gfx_init ();                        /* The vertical blank interrupt runs */
    multicart_run (GAME);
#else
    put (GAME);
    put (sizeof hw_out / 256);
    finish ();
#endif
    return 0;
}
