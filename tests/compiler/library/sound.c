/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Two abccc tunes both number their volume envelopes from 1. Playing the second
** on another channel must not change what the first one writes to its volume
** register. sim65 has plain RAM at the Mikey addresses; tick() (sound_irq.s)
** stands in for the 240 Hz timer interrupt.
*/

#include <lynx/lynx.h>

#define TICKS   400
#define VOL0    (*(volatile unsigned char*) 0xFD20)

void putch (char c);
void tick (void);
extern const unsigned char tune_a[];
extern const unsigned char tune_b[];

static unsigned char alone[TICKS];

int run (void)
{
    unsigned i;
    unsigned char heard = 0;

    snd_init ();
    snd_play (0, tune_a);
    for (i = 0; i < TICKS; ++i) {
        tick ();
        alone[i] = VOL0;
        heard |= VOL0;
    }

    snd_init ();
    snd_play (0, tune_a);
    snd_play (1, tune_b);
    for (i = 0; i < TICKS; ++i) {
        tick ();
        if (VOL0 != alone[i]) {
            putch ('-');
            return 0;
        }
    }
    putch (heard ? '+' : '-');
    return 0;
}
