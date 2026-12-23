/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Numbered files on the cart. hardware_check.py appends them: byte i of file n
** is (7 * i + 31 * n + (i >> 8)) & 255. The last file is a program.
*/
#include <stdio.h>
#include <unistd.h>
#include <lynx/lynx.h>
#include "hw.h"

static const unsigned sizes[] = { SIZES };      /* Of file 1, 2, ... */
#define FILES (sizeof (sizes) / sizeof (sizes[0]))
static const unsigned long starts[] = { STARTS };
#define LOADED ((unsigned char*) 0xA000)        /* Address in the directory */

static unsigned char buf[600];

static unsigned char want (unsigned char n, unsigned i)
{
    return (unsigned char) (7 * i + 31 * n + (i >> 8));
}

static unsigned char same (const unsigned char* p, unsigned char n, unsigned at, unsigned len)
{
    unsigned i;
    for (i = 0; i < len; ++i) {
        if (p[i] != want (n, at + i)) {
            return 0;
        }
    }
    return 1;
}

int main (void)
{
    unsigned char n;
    unsigned at, len;

    for (n = 1; n <= FILES; ++n) {
        len = sizes[n - 1];

        /* The whole file, and nothing behind it */
        LOADED[len] = 0xA5;
        lynx_load (n);
        ck (same (LOADED, n, 0, len) && LOADED[len] == 0xA5);

        /* In pieces of different sizes */
        openn (n);
        for (at = 0; at < len; at += sizeof buf - n) {
            unsigned part = sizeof buf - n;
            if (part > len - at) {
                part = len - at;
            }
            buf[part] = 0x5A;
            if (read (1, buf, part) != part || buf[part] != 0x5A ||
                !same (buf, n, at, part)) {
                break;
            }
        }
        ck (at >= len);

        /* From positions around the start and the end of cart blocks */
        for (at = 0; at < len; at += 255) {
            if (lseek (1, starts[n - 1] + at, SEEK_SET) != starts[n - 1] + at) {
                break;
            }
            read (1, buf, 3);
            if (!same (buf, n, at, len - at < 3 ? len - at : 3)) {
                break;
            }
        }
        ck (at >= len);
    }
    buf[0] = 1;
    ck (read (1, buf, 0) == 0 && buf[0] == 1);

    /* Puts '!' into hw_out[hw_len] and calls finish */
    lynx_exec (FILES + 1);
    return 0;
}
