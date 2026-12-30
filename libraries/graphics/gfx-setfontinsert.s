; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: select the proportional "INSERT GAME" font.
;
; void gfx_setfont_insertgame (void);
;
; A function of its own instead of another gfx_setfont id: gfx_setfont takes
; the font at run time, so it links every font it knows. This way only programs
; that use the font carry it, and it doesn't bring in the 5x5 and proportional
; caps fonts. gfx_setfont switches back to any other font. See
; design/LYNX_GFX_FONTINSERT_DESIGN.md.
;

        .import         buildvar
        .import         gfx_buildptr
        .import         gfx_pitch
        .import         gfx_fontheight
        .import         gfx_advtab
        .import         gfx_insertadv

        .export         _gfx_setfont_insertgame

.code

_gfx_setfont_insertgame:
        lda     #<buildvar
        sta     gfx_buildptr
        lda     #>buildvar
        sta     gfx_buildptr+1
        lda     #<gfx_insertadv ; advances, and the glyphs behind them
        sta     gfx_advtab
        lda     #>gfx_insertadv
        sta     gfx_advtab+1
        lda     #6              ; fallback metric; unused while advtab is set
        sta     gfx_pitch
        lda     #5
        sta     gfx_fontheight
        rts
