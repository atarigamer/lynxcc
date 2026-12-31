; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: select the active bitmap font at run time.
;
; void __fastcall__ gfx_setfont (unsigned char font);
;
; font = GFX_FONT_BITMAP (0): gfx_setfont_bitmap.
; font = GFX_FONT_COMPACT (1): gfx_setfont_compact.
; font = GFX_FONT_VARIABLE (2, or anything above): gfx_setfont_variable.
;
; Referencing this routine links all three builders and fonts, because the
; font is only known at run time. A program that knows its fonts calls the
; functions above instead and links only those. The INSERT GAME font has no id
; (gfx-setfontinsert.s). See design/LYNX_GFX_FONTINSERT_DESIGN.md sec. 4.
;

        .import         _gfx_setfont_bitmap
        .import         _gfx_setfont_compact
        .import         _gfx_setfont_variable

        .export         _gfx_setfont

.code

_gfx_setfont:
        tax                     ; font id; 0 = GFX_FONT_BITMAP
        beq     @bitmap
        dex
        beq     @compact        ; 1 = GFX_FONT_COMPACT
        jmp     _gfx_setfont_variable
@bitmap:
        jmp     _gfx_setfont_bitmap
@compact:
        jmp     _gfx_setfont_compact
