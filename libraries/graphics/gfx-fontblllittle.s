; SPDX-License-Identifier: Apache-2.0
;
; Lynx graphics: the "little" font of new_bll, (c) 42Bastian Schick.
;
; Converted to this format, otherwise unchanged, from font/little.fnt in
;   https://codeberg.org/42Bastian/new_bll
; which is licensed under the Apache License 2.0; see doc/licenses.html. Only
; ASCII 32..127 is taken over, not the accented letters and arrows.
;
; Full-ASCII font format, read by buildfull (gfx-textfull.s):
;   96 advances, for ASCII 32..127 (glyph width, with the gap on its left or right side)
;    8 table indices (ASCII - 32) of the glyphs wider than 8 px, $FF = unused
;   96 glyphs of 7 rows, top row first, ink left-aligned from bit 7, 1 = ink
;      the columns from 8 on of the glyphs wider than 8 px, in the order above
; The baseline is row 5 (counted from 0). Linked only by gfx_setfont_blllittle.
; See design/LYNX_GFX_FONTFULL_DESIGN.md.

        .export         gfx_blllittleadv

.rodata

; Cursor advance per glyph.
gfx_blllittleadv:
        .byte  4,  3,  4,  4,  4,  4,  4,  4,  4,  3,  4,  4,  4,  4,  4,  4
        .byte  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  3,  4,  4,  4,  4,  4
        .byte  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  6,  4,  4
        .byte  4,  4,  4,  4,  4,  4,  4,  6,  4,  4,  4,  4,  4,  4,  4,  4
        .byte  4,  4,  4,  4,  4,  4,  4,  4,  4,  3,  4,  4,  3,  6,  4,  4
        .byte  4,  4,  3,  4,  3,  4,  4,  6,  4,  4,  4,  4,  4,  4,  4,  4

; The glyphs wider than 8 px (none).
        .byte $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF

gfx_fontblllittle:
        .byte $00, $00, $00, $00, $00, $00, $00   ;  32 'space'
        .byte $40, $40, $40, $40, $00, $40, $00   ;  33 '!'
        .byte $A0, $A0, $00, $00, $00, $00, $00   ;  34 'dquote'
        .byte $A0, $E0, $A0, $E0, $A0, $00, $00   ;  35 '#'
        .byte $40, $E0, $80, $E0, $20, $00, $00   ;  36 '$'
        .byte $A0, $20, $40, $80, $A0, $00, $00   ;  37 '%'
        .byte $60, $F0, $F0, $60, $00, $00, $00   ;  38 '&'
        .byte $40, $40, $40, $00, $00, $00, $00   ;  39 'quote'
        .byte $20, $40, $40, $40, $20, $00, $00   ;  40 '('
        .byte $80, $40, $40, $40, $80, $00, $00   ;  41 ')'
        .byte $00, $A0, $40, $A0, $00, $00, $00   ;  42 '*'
        .byte $00, $40, $E0, $40, $00, $00, $00   ;  43 '+'
        .byte $00, $00, $00, $20, $20, $00, $00   ;  44 ','
        .byte $00, $00, $E0, $00, $00, $00, $00   ;  45 '-'
        .byte $00, $00, $00, $00, $40, $00, $00   ;  46 '.'
        .byte $20, $20, $40, $80, $80, $00, $00   ;  47 '/'
        .byte $40, $A0, $A0, $A0, $40, $00, $00   ;  48 '0'
        .byte $20, $60, $20, $20, $20, $00, $00   ;  49 '1'
        .byte $40, $A0, $20, $40, $E0, $00, $00   ;  50 '2'
        .byte $C0, $20, $40, $20, $C0, $00, $00   ;  51 '3'
        .byte $80, $A0, $E0, $20, $20, $00, $00   ;  52 '4'
        .byte $E0, $80, $C0, $20, $C0, $00, $00   ;  53 '5'
        .byte $60, $80, $C0, $A0, $40, $00, $00   ;  54 '6'
        .byte $E0, $20, $40, $80, $80, $00, $00   ;  55 '7'
        .byte $40, $A0, $40, $A0, $40, $00, $00   ;  56 '8'
        .byte $40, $A0, $60, $20, $40, $00, $00   ;  57 '9'
        .byte $00, $40, $00, $40, $00, $00, $00   ;  58 ':'
        .byte $00, $20, $00, $20, $20, $40, $00   ;  59 'semicolon'
        .byte $20, $40, $80, $40, $20, $00, $00   ;  60 '<'
        .byte $00, $E0, $00, $E0, $00, $00, $00   ;  61 '='
        .byte $80, $40, $20, $40, $80, $00, $00   ;  62 '>'
        .byte $40, $A0, $20, $40, $00, $40, $00   ;  63 '?'
        .byte $60, $A0, $E0, $80, $40, $00, $00   ;  64 '@'
        .byte $40, $A0, $E0, $A0, $A0, $00, $00   ;  65 'A'
        .byte $C0, $A0, $C0, $A0, $C0, $00, $00   ;  66 'B'
        .byte $40, $A0, $80, $A0, $40, $00, $00   ;  67 'C'
        .byte $C0, $A0, $A0, $A0, $C0, $00, $00   ;  68 'D'
        .byte $E0, $80, $E0, $80, $E0, $00, $00   ;  69 'E'
        .byte $E0, $80, $C0, $80, $80, $00, $00   ;  70 'F'
        .byte $60, $80, $A0, $A0, $60, $00, $00   ;  71 'G'
        .byte $A0, $A0, $E0, $A0, $A0, $00, $00   ;  72 'H'
        .byte $E0, $40, $40, $40, $E0, $00, $00   ;  73 'I'
        .byte $E0, $20, $20, $A0, $40, $00, $00   ;  74 'J'
        .byte $A0, $A0, $C0, $A0, $A0, $00, $00   ;  75 'K'
        .byte $80, $80, $80, $80, $E0, $00, $00   ;  76 'L'
        .byte $88, $D8, $A8, $88, $88, $00, $00   ;  77 'M'
        .byte $C0, $A0, $A0, $A0, $A0, $00, $00   ;  78 'N'
        .byte $40, $A0, $A0, $A0, $40, $00, $00   ;  79 'O'
        .byte $C0, $A0, $C0, $80, $80, $00, $00   ;  80 'P'
        .byte $E0, $A0, $A0, $C0, $60, $00, $00   ;  81 'Q'
        .byte $C0, $A0, $C0, $A0, $A0, $00, $00   ;  82 'R'
        .byte $60, $80, $40, $20, $C0, $00, $00   ;  83 'S'
        .byte $E0, $40, $40, $40, $40, $00, $00   ;  84 'T'
        .byte $A0, $A0, $A0, $A0, $60, $00, $00   ;  85 'U'
        .byte $A0, $A0, $A0, $40, $40, $00, $00   ;  86 'V'
        .byte $88, $88, $A8, $D8, $88, $00, $00   ;  87 'W'
        .byte $A0, $A0, $40, $A0, $A0, $00, $00   ;  88 'X'
        .byte $A0, $A0, $40, $40, $40, $00, $00   ;  89 'Y'
        .byte $E0, $20, $40, $80, $E0, $00, $00   ;  90 'Z'
        .byte $C0, $80, $80, $80, $C0, $00, $00   ;  91 '['
        .byte $80, $80, $40, $20, $20, $00, $00   ;  92 'bksl'
        .byte $60, $20, $20, $20, $60, $00, $00   ;  93 ']'
        .byte $40, $A0, $00, $00, $00, $00, $00   ;  94 '^'
        .byte $00, $00, $00, $00, $00, $F0, $00   ;  95 '_'
        .byte $80, $40, $20, $00, $00, $00, $00   ;  96 'btick'
        .byte $00, $00, $60, $A0, $60, $00, $00   ;  97 'a'
        .byte $80, $80, $C0, $A0, $C0, $00, $00   ;  98 'b'
        .byte $00, $00, $60, $80, $60, $00, $00   ;  99 'c'
        .byte $20, $20, $60, $A0, $60, $00, $00   ; 100 'd'
        .byte $00, $00, $40, $E0, $C0, $00, $00   ; 101 'e'
        .byte $40, $80, $C0, $80, $80, $00, $00   ; 102 'f'
        .byte $00, $00, $40, $E0, $20, $40, $00   ; 103 'g'
        .byte $80, $80, $C0, $A0, $A0, $00, $00   ; 104 'h'
        .byte $40, $00, $40, $40, $40, $00, $00   ; 105 'i'
        .byte $20, $00, $20, $20, $A0, $40, $00   ; 106 'j'
        .byte $80, $80, $A0, $C0, $A0, $00, $00   ; 107 'k'
        .byte $80, $80, $80, $80, $40, $00, $00   ; 108 'l'
        .byte $00, $00, $D0, $A8, $A8, $00, $00   ; 109 'm'
        .byte $00, $00, $C0, $A0, $A0, $00, $00   ; 110 'n'
        .byte $00, $00, $40, $A0, $40, $00, $00   ; 111 'o'
        .byte $00, $00, $C0, $A0, $C0, $80, $00   ; 112 'p'
        .byte $00, $00, $60, $A0, $60, $20, $00   ; 113 'q'
        .byte $00, $00, $C0, $80, $80, $00, $00   ; 114 'r'
        .byte $00, $00, $60, $40, $C0, $00, $00   ; 115 's'
        .byte $00, $80, $C0, $80, $40, $00, $00   ; 116 't'
        .byte $00, $00, $A0, $A0, $60, $00, $00   ; 117 'u'
        .byte $00, $00, $A0, $A0, $40, $00, $00   ; 118 'v'
        .byte $00, $00, $88, $A8, $50, $00, $00   ; 119 'w'
        .byte $00, $00, $A0, $40, $A0, $00, $00   ; 120 'x'
        .byte $00, $00, $A0, $60, $20, $40, $00   ; 121 'y'
        .byte $00, $00, $E0, $40, $E0, $00, $00   ; 122 'z'
        .byte $60, $C0, $80, $C0, $60, $00, $00   ; 123 '{'
        .byte $40, $40, $40, $40, $40, $40, $00   ; 124 '|'
        .byte $C0, $60, $20, $60, $C0, $00, $00   ; 125 '}'
        .byte $00, $00, $50, $A0, $00, $00, $00   ; 126 '~'
        .byte $00, $00, $40, $A0, $E0, $00, $00   ; 127 'DEL'

        .assert gfx_fontblllittle - gfx_blllittleadv = 104, error, "buildfull needs the glyphs 104 bytes after the advances"
