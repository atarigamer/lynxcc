/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
**
** lynxdir calls strcasestr() and random(), which the Windows C library doesn't
** have. tools/Makefile includes this file ahead of the lynxdir sources, because
** code in tools/extern/ is never modified.
*/

#ifdef _WIN32
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define random() rand ()

#define strcasestr(s, find) lynxdir_strcasestr (s, find)

static inline char* lynxdir_strcasestr (const char* s, const char* find)
{
    size_t n = strlen (find);
    for (;; ++s) {
        if (_strnicmp (s, find, n) == 0) return (char*) s;
        if (*s == 0) return NULL;
    }
}

#endif /* _WIN32 */
