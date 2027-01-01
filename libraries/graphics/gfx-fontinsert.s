; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: the proportional "INSERT GAME" font.
;
; The lettering of the screen the Atari Lynx shows when it cannot load a
; cartridge. A-Z, 0-9, '-' and '+' (marked [X]) are taken pixel for pixel from
; the font sheet by K-Retro Gaming, licensed CC BY 4.0:
;   https://atarilynxvault.com/pages/insert-game-font-from-atari-lynx
; One pixel differs: J has its left side one pixel shorter than on the sheet.
; The sheet has no other characters; those come from gfx-fontvar.s, which has
; the same cap height and stroke.
;
; Same format, glyph order and table layout as gfx-fontvar.s: 70 advances,
; then directly 70 glyphs of 5 rows. Linked only by gfx_setfont_insertgame.
; See design/LYNX_GFX_FONTINSERT_DESIGN.md.

        .export         gfx_insertadv

.rodata

; Cursor advance per glyph (ink width + 1), same index order as the glyphs.
gfx_insertadv:
        .byte 4, 2, 4, 6, 4, 5, 4, 2, 3, 3, 4, 4, 2, 4, 2, 4
        .byte 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 2, 2, 4, 4, 4, 4
        .byte 6, 4, 4, 4, 4, 4, 4, 5, 4, 4, 4, 5, 4, 6, 5, 4
        .byte 4, 5, 4, 4, 4, 4, 4, 6, 4, 4, 4, 3, 4, 3, 4, 4
        .byte 3, 4, 2, 4, 5, 2

; The glyphs. buildvar finds them through the advance table.
gfx_fontinsert:
        .byte $00, $00, $00, $00, $00   ;  32 'space'
        .byte $80, $80, $80, $00, $80   ;  33 '!'
        .byte $A0, $A0, $00, $00, $00   ;  34 'dquote'
        .byte $50, $F8, $50, $F8, $50   ;  35 '#'
        .byte $40, $E0, $C0, $E0, $40   ;  36 '$'
        .byte $90, $20, $40, $90, $00   ;  37 '%'
        .byte $40, $A0, $40, $A0, $60   ;  38 '&'
        .byte $80, $80, $00, $00, $00   ;  39 'quote'
        .byte $40, $80, $80, $80, $40   ;  40 '('
        .byte $80, $40, $40, $40, $80   ;  41 ')'
        .byte $00, $A0, $40, $A0, $00   ;  42 '*'
        .byte $00, $40, $E0, $40, $00   ;  43 '+'  [X]
        .byte $00, $00, $00, $00, $80   ;  44 ','
        .byte $00, $00, $E0, $00, $00   ;  45 '-'  [X]
        .byte $00, $00, $00, $00, $80   ;  46 '.'
        .byte $20, $20, $40, $80, $80   ;  47 '/'
        .byte $40, $A0, $A0, $A0, $40   ;  48 '0'  [X]
        .byte $40, $C0, $40, $40, $E0   ;  49 '1'  [X]
        .byte $E0, $20, $E0, $80, $E0   ;  50 '2'  [X]
        .byte $E0, $20, $60, $20, $E0   ;  51 '3'  [X]
        .byte $A0, $A0, $E0, $20, $20   ;  52 '4'  [X]
        .byte $E0, $80, $E0, $20, $E0   ;  53 '5'  [X]
        .byte $80, $80, $E0, $A0, $E0   ;  54 '6'  [X]
        .byte $E0, $20, $20, $40, $40   ;  55 '7'  [X]
        .byte $E0, $A0, $E0, $A0, $E0   ;  56 '8'  [X]
        .byte $E0, $A0, $E0, $20, $20   ;  57 '9'  [X]
        .byte $00, $80, $00, $80, $00   ;  58 ':'
        .byte $00, $80, $00, $80, $80   ;  59 ';'
        .byte $20, $40, $80, $40, $20   ;  60 '<'
        .byte $00, $E0, $00, $E0, $00   ;  61 '='
        .byte $80, $40, $20, $40, $80   ;  62 '>'
        .byte $E0, $20, $40, $00, $40   ;  63 '?'
        .byte $70, $88, $B0, $80, $70   ;  64 '@'
        .byte $E0, $A0, $E0, $A0, $A0   ;  65 'A'  [X]
        .byte $C0, $A0, $C0, $A0, $C0   ;  66 'B'  [X]
        .byte $E0, $80, $80, $80, $E0   ;  67 'C'  [X]
        .byte $C0, $A0, $A0, $A0, $C0   ;  68 'D'  [X]
        .byte $E0, $80, $C0, $80, $E0   ;  69 'E'  [X]
        .byte $E0, $80, $C0, $80, $80   ;  70 'F'  [X]
        .byte $F0, $80, $B0, $90, $F0   ;  71 'G'  [X]
        .byte $A0, $A0, $E0, $A0, $A0   ;  72 'H'  [X]
        .byte $E0, $40, $40, $40, $E0   ;  73 'I'  [X]
        .byte $E0, $20, $20, $A0, $60   ;  74 'J'  [X], see above
        .byte $90, $A0, $C0, $A0, $90   ;  75 'K'  [X]
        .byte $80, $80, $80, $80, $E0   ;  76 'L'  [X]
        .byte $88, $D8, $F8, $A8, $88   ;  77 'M'  [X]
        .byte $90, $D0, $F0, $B0, $90   ;  78 'N'  [X]
        .byte $E0, $A0, $A0, $A0, $E0   ;  79 'O'  [X]
        .byte $E0, $A0, $E0, $80, $80   ;  80 'P'  [X]
        .byte $F0, $90, $90, $B0, $F0   ;  81 'Q'  [X]
        .byte $C0, $A0, $C0, $A0, $A0   ;  82 'R'  [X]
        .byte $E0, $80, $E0, $20, $E0   ;  83 'S'  [X]
        .byte $E0, $40, $40, $40, $40   ;  84 'T'  [X]
        .byte $A0, $A0, $A0, $A0, $E0   ;  85 'U'  [X]
        .byte $A0, $A0, $A0, $A0, $40   ;  86 'V'  [X]
        .byte $88, $A8, $F8, $D8, $88   ;  87 'W'  [X]
        .byte $A0, $E0, $40, $E0, $A0   ;  88 'X'  [X]
        .byte $A0, $A0, $40, $40, $40   ;  89 'Y'  [X]
        .byte $E0, $20, $40, $80, $E0   ;  90 'Z'  [X]
        .byte $C0, $80, $80, $80, $C0   ;  91 '['
        .byte $80, $80, $40, $20, $20   ;  92 'bksl'
        .byte $C0, $40, $40, $40, $C0   ;  93 ']'
        .byte $40, $A0, $00, $00, $00   ;  94 '^'
        .byte $00, $00, $00, $00, $E0   ;  95 '_'
        .byte $80, $40, $00, $00, $00   ;  96 'btick'
        .byte $60, $40, $80, $40, $60   ; 123 '{'
        .byte $80, $80, $80, $80, $80   ; 124 '|'
        .byte $C0, $40, $20, $40, $C0   ; 125 '}'
        .byte $00, $50, $A0, $00, $00   ; 126 '~'
        .byte $00, $00, $00, $00, $00   ; 127 'DEL'

        .assert gfx_fontinsert - gfx_insertadv = 70, error, "buildvar needs the glyphs right after 70 advances"
