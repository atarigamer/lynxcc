; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: select the system 8x8 font.
;
; void gfx_setfont_bitmap (void);
;
; Links only this font. gfx_setfont (gfx-setfont.s) selects a font at run
; time and links them all. See design/LYNX_GFX_FONTINSERT_DESIGN.md sec. 4.
;

        .import         build8x8
        .import         gfx_buildptr
        .forceimport    gfx_selbuild    ; see gfx-startfont1.s
        .import         gfx_pitch
        .import         gfx_fontheight
        .import         gfx_advtab

        .export         _gfx_setfont_bitmap

.code

_gfx_setfont_bitmap:
        lda     #<build8x8
        sta     gfx_buildptr
        lda     #>build8x8
        sta     gfx_buildptr+1
        stz     gfx_advtab      ; fixed-pitch width path
        stz     gfx_advtab+1
        lda     #8
        sta     gfx_pitch
        lda     #8
        sta     gfx_fontheight
        rts
