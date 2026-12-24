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

static void wait (unsigned char frames);

/* A frequency envelope of one segment: loop, segments, ticks, step */
static const unsigned char down[] = { 0, 1, 40, 0xF4 };
static const unsigned char up[]   = { 0, 1, 40, 0x04 };
static unsigned char slide[] = {
    0x84, 1, 0, 1, 100, 127, 0x8A, 1, 0, 0, 0x8B, 1, 0, 60, 0
};

/* Play a note with the envelope. The period may only change in one direction,
** by small steps. Returns the last one in microseconds.
*/
static unsigned play_slide (unsigned char note, const unsigned char* env, unsigned char rise)
{
    unsigned char i, ok = 1, moves = 0;
    unsigned last = 0, now;

    slide[8]  = (unsigned) env & 255;
    slide[9]  = (unsigned) env >> 8;
    slide[12] = note;
    snd_play (1, slide);
    wait (3);
    for (i = 0; i < 50; ++i) {
        asm ("sei");
        now = (PEEK (0xFD2C) + 1) << (CONTROL (1) & 7);
        asm ("cli");
        if (last && now != last) {
            ++moves;
            if ((now > last) == rise || (now > last ? now - last : last - now) > 32 + last / 2) {
                ok = 0;
            }
        }
        last = now;
        wait (1);
    }
    ck (ok);
    ck (moves > 4);
    snd_stop_channel (1);
    return last;
}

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

    /* Frequency envelopes: over several clocks, from the fastest clock, and up
    ** to the highest pitch, where it has to stay.
    */
    ck (play_slide (60, down, 0) > 300);
    ck (play_slide (96, down, 0) > 300);
    ck (play_slide (90, up, 1) < 25);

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

    /* A call that plays nothing must not disturb the sample that plays */
    handymusic_play_pcm (tune, 8000);
    ck (handymusic_pcm_playing () != 0);
    handymusic_play_pcm (blip, 0);
    handymusic_disable_pcm = 1;
    handymusic_play_pcm (blip, 1);
    handymusic_disable_pcm = 0;
    wait (45);
    ck (handymusic_pcm_playing () != 0 && !irq_off ());
    wait (30);                          /* 8000 bytes take 60 frames */
    ck (!handymusic_pcm_playing ());
    handymusic_play_pcm (blip, 1);
    wait (1);
    ck (!handymusic_pcm_playing ());

    finish ();
    return 0;
}
