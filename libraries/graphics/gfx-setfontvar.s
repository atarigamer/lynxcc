; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: select the proportional caps font (1..5 px + gap).
;
; void gfx_setfont_variable (void);
;
; Links only this font. gfx_setfont (gfx-setfont.s) selects a font at run
; time and links them all. See design/LYNX_GFX_FONTINSERT_DESIGN.md sec. 4.
;

        .import         buildvar
        .import         gfx_buildptr
        .forceimport    gfx_startbuild  ; see gfx-textstart.s
        .import         gfx_pitch
        .import         gfx_fontheight
        .import         gfx_advtab
        .import         gfx_fontadv

        .export         _gfx_setfont_variable

.code

_gfx_setfont_variable:
        lda     #<buildvar
        sta     gfx_buildptr
        lda     #>buildvar
        sta     gfx_buildptr+1
        lda     #<gfx_fontadv   ; enable the proportional width path
        sta     gfx_advtab
        lda     #>gfx_fontadv
        sta     gfx_advtab+1
        lda     #6              ; fallback metric; unused while advtab is set
        sta     gfx_pitch
        lda     #5
        sta     gfx_fontheight
        rts
