/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* The snd engine: play, stop and retrigger, also while it is paused, and the
** interrupt state after handymusic_main. A call that never returns shows as a
** test that does not end.
*/
#include <lynx/lynx.h>
#include <lynx/handymusic.h>
#include <time.h>
#include "hw.h"

#define VOLUME(ch) PEEK (0xFD20 + 8 * (ch))
#define CONTROL(ch) PEEK (0xFD25 + 8 * (ch))
#define PEEK(a) (*(volatile unsigned char*) (a))

/* SetInstr shift, shift, feedback, volume, maximum; two notes of 200 ticks */
static const unsigned char tune[] = { 0x84, 1, 0, 1, 100, 127, 60, 200, 64, 200, 0 };
static const unsigned char blip[] = { 0x84, 1, 0, 1, 100, 127, 60, 2, 0 };

static void wait (unsigned char frames)
{
    clock_t start = clock ();
    while ((unsigned) (clock () - start) < frames) ;
}

void handymusic_main (void);         /* What the interrupt runs; not in the header */

static unsigned char irq_off (void)
{
    asm ("php");
    asm ("pla");
    asm ("and #$04");
    asm ("ldx #0");
    return __A__;
}

int main (void)
{
    unsigned char i;

    gfx_init ();
    snd_init ();

    snd_play (1, blip);
    ck (snd_active () == 2);
    wait (10);
    ck (snd_active () == 0 && VOLUME (1) == 0);

    snd_play (0, tune);
    snd_play (2, tune);
    wait (2);
    ck (snd_active () == 5 && VOLUME (0) == 100 && VOLUME (2) == 100);
    ck ((CONTROL (0) & 0x18) == 0x18);

    /* A channel that is not counting must not start after a pause */
    PEEK (0xFD2D) = 0;
    snd_pause ();
    ck ((CONTROL (0) & 0x18) == 0 && (CONTROL (2) & 0x18) == 0);
    wait (150);                         /* Longer than the tune */
    ck (snd_active () == 5);
    snd_pause ();                       /* The second one changes nothing */
    snd_continue ();
    ck ((CONTROL (0) & 0x18) == 0x18 && (CONTROL (1) & 0x18) == 0);
    snd_continue ();
    wait (2);
    ck (snd_active () == 5 && VOLUME (0) == 100);

    /* Stop, retrigger and start while paused */
    snd_pause ();
    snd_stop_channel (0);
    ck (snd_active () == 4 && VOLUME (0) == 0);
    snd_play (2, blip);
    snd_play (3, tune);
    ck (snd_active () == 12);
    snd_continue ();
    wait (10);
    ck (snd_active () == 8 && VOLUME (0) == 0 && VOLUME (3) == 100);

    snd_play (3, tune);                 /* Retrigger with the fade */
    wait (2);
    ck (snd_active () == 8 && VOLUME (3) == 100);
    snd_pause ();
    snd_stop ();
    ck (snd_active () == 0);
    snd_init ();                        /* Ends the pause */
    snd_play (0, blip);
    wait (10);
    ck (snd_active () == 0);

    for (i = 0; i < 4; ++i) {
        snd_play (i, tune);
    }
    snd_stop ();
    wait (1);
    ck (snd_active () == 0 && VOLUME (0) == 0 && VOLUME (3) == 0);

    handymusic_main ();                 /* Not enabled yet */
    ck (!irq_off ());
    handymusic_init ();
    handymusic_main ();
    ck (!irq_off ());
    handymusic_pause ();
    handymusic_main ();
    ck (!irq_off ());
    handymusic_unpause ();
    ck (!irq_off ());

    finish ();
    return 0;
}
