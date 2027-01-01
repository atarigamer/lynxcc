; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: select the proportional "Thyrum Bits" font (9 rows, with
; lower case).
;
; void gfx_setfont_thyrumbits (void);
;
; Links only this font. It has no GFX_FONT_XXX
; id, so that programs that call gfx_setfont don't carry it. See
; design/LYNX_GFX_FONTFULL_DESIGN.md.
;

        .import         buildfull
        .import         gfx_buildptr
        .forceimport    gfx_startbuild  ; see gfx-textstart.s
        .import         gfx_pitch
        .import         gfx_fontheight
        .import         gfx_advtab
        .import         gfx_thyrumbitsadv

        .export         _gfx_setfont_thyrumbits

.code

_gfx_setfont_thyrumbits:
        lda     #<buildfull
        sta     gfx_buildptr
        lda     #>buildfull
        sta     gfx_buildptr+1
        lda     #<gfx_thyrumbitsadv ; advances, and the glyphs behind them
        sta     gfx_advtab
        lda     #>gfx_thyrumbitsadv
        sta     gfx_advtab+1
        lda     #$80            ; all 96 characters are stored: no folding of
        sta     gfx_pitch       ; a-z (see str_advance in gfx-text.s)
        lda     #9
        sta     gfx_fontheight
        rts
