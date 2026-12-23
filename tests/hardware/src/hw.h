/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* Results of a hardware test: hardware_check.py stops the console when hw_done
** holds "LYNX" and reads hw_out.
*/
#ifndef HW_H
#define HW_H

extern unsigned char hw_out[1024];
extern unsigned hw_len;
extern volatile unsigned char hw_done[4];

void put (unsigned char v);
void put16 (unsigned v);
void ck (unsigned char ok);     /* Puts '+' or '-' */
void finish (void);             /* Does not return */

#endif
