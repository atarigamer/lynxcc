/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* ComLynx. ROLE 0: one console, which receives what it sends. ROLE 1 and 2:
** two consoles with a cable, 1 sends first. All consoles share one wire, so
** the sender may also receive its own bytes, and has to drop them.
*/
#include <time.h>
#include <lynx/lynx.h>
#include <lynx/serial.h>
#include "hw.h"

static const struct ser_params params = {
    BAUD, SER_BITS_8, SER_STOP_1, PARITY, SER_HS_NONE
};
static struct ser_params bad;

static unsigned char get (char* c)
{
    unsigned long n;
    for (n = 0; n < 20000; ++n) {
        if (ser_get (c) == SER_ERR_OK) {
            return 1;
        }
    }
    return 0;
}

static void wait (unsigned char frames)
{
    clock_t end = clock () + frames;
    while (clock () < end) ;
}

static void send (unsigned count)
{
    unsigned i;
    char c;
    for (i = 0; i < count; ++i) {
        while (ser_put ((char) i) == SER_ERR_OVERFLOW) ;
        ser_get (&c);
    }
    wait (30);
    while (ser_get (&c) == SER_ERR_OK) ;
}

static unsigned char receive (unsigned count)
{
    unsigned i;
    char c;
    for (i = 0; i < count; ++i) {
        if (!get (&c) || (unsigned char) c != (unsigned char) i) {
            put16 (i);
            put (c);
            return 0;
        }
    }
    return 1;
}

int main (void)
{
    unsigned char status;
    char c;

    bad = params;
    bad.baudrate = 0x77;
    ck (ser_open (&bad) == SER_ERR_BAUD_UNAVAIL);
    bad = params;
    bad.parity = SER_PAR_NONE;
    ck (ser_open (&bad) == SER_ERR_INIT_FAILED);
    ck (ser_open (&params) == SER_ERR_OK);
    ck (ser_get (&c) == SER_ERR_NO_DATA);

#if ROLE == 0
    {
        unsigned i;
        unsigned char ok = 1;
        for (i = 0; i < 256; ++i) {
            ser_put ((char) i);
            if (!get (&c) || (unsigned char) c != i) {
                ok = 0;
            }
        }
        ck (ok);

        /* Opened again in the middle of a transmission: still usable */
        ser_put (1);
        ser_put (2);
        ser_put (3);
        ck (ser_open (&params) == SER_ERR_OK);
        for (i = 0; i < 3000; ++i) ;
        while (ser_get (&c) == SER_ERR_OK) ;
        ser_put (0x5A);
        ck (get (&c) && c == 0x5A);
    }
#elif ROLE == 1
    wait (20);                           /* The other side opens too */
    send (700);
    ck (receive (700));
#else
    ck (receive (700));
    wait (60);
    send (700);
#endif
    ser_status (&status);
    put (status);
    ck (ser_close () == SER_ERR_OK);
    ck (ser_get (&c) == SER_ERR_NO_DATA);
    finish ();
    return 0;
}
