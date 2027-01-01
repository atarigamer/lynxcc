; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: select the transparent 5x5 font (6-px pitch).
;
; void gfx_setfont_compact (void);
;
; Links only this font. gfx_setfont (gfx-setfont.s) selects a font at run
; time and links them all. See design/LYNX_GFX_FONTINSERT_DESIGN.md sec. 4.
;

        .import         build5x5
        .import         gfx_buildptr
        .forceimport    gfx_startbuild  ; see gfx-textstart.s
        .import         gfx_pitch
        .import         gfx_fontheight
        .import         gfx_advtab

        .export         _gfx_setfont_compact

.code

_gfx_setfont_compact:
        lda     #<build5x5
        sta     gfx_buildptr
        lda     #>build5x5
        sta     gfx_buildptr+1
        stz     gfx_advtab      ; fixed-pitch width path
        stz     gfx_advtab+1
        lda     #6
        sta     gfx_pitch
        lda     #5
        sta     gfx_fontheight
        rts
