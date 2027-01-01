; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.


;
; Lynx graphics: the start font of a program that selects the 8x8 font
; and others.
;
; gfx_setfont_bitmap needs gfx_selbuild, so this module is linked before
; gfx-startfont3.s, which has the same symbol. The 8x8 font is linked anyway
; then, and stays what text starts with.
; See gfx-textstart.s and design/LYNX_GFX_FONTLINK_DESIGN.md.
;

        .import         build8x8
        .export         gfx_selbuild

gfx_selbuild    := build8x8
