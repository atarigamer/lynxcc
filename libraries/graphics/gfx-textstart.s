; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.


;
; Lynx graphics: the 8x8 font as the font that text starts with.
;
; gfx_startbuild is the text builder a program starts with. The library has it
; twice, here and in gfx-startfont2.s, and ld65 takes the first one it comes to
; while the symbol is needed. libraries.mk adds the modules in alphabetical order, so:
;
;   - A program that selects no font needs gfx_startbuild only once gfx-text.o
;     is linked. This module comes next: text is drawn in the 8x8 font.
;   - A selector of another font (gfx-setfont*.s) needs it earlier.
;     gfx-startfont2.o comes first then, and the 8x8 font is not linked.
;
; Each of these modules exports nothing else. That way it is linked only while
; its symbol is missing, and the two can never clash.
; See design/LYNX_GFX_FONTLINK_DESIGN.md.
;

        .import         build8x8
        .export         gfx_startbuild

gfx_startbuild  := build8x8
