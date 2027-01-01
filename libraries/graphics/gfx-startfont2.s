; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.


;
; Lynx graphics: the start font of a program that selects another font
; than the 8x8 one.
;
; Linked instead of gfx-textstart.s. gfx_selbuild is the 8x8 font if the program
; selects that too (gfx-startfont1.s), or nothing (gfx-startfont3.s).
; See gfx-textstart.s and design/LYNX_GFX_FONTLINK_DESIGN.md.
;

        .import         gfx_selbuild
        .export         gfx_startbuild

gfx_startbuild  := gfx_selbuild
