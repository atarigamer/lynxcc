; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.


;
; Lynx graphics: no start font.
;
; The program never selects the 8x8 font, so it isn't linked. Text drawn before
; the first gfx_setfont_xxx call does not appear.
; See gfx-textstart.s and design/LYNX_GFX_FONTLINK_DESIGN.md.
;

        .export         gfx_selbuild

.code

gfx_selbuild:
        rts
