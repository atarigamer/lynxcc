; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
; cart.s - the cart directory and every file on the cart. The order here is the
; file numbering of game/state.h. The boot loader starts file 0.

        .segment "FILES"

.macro  entry   first, last, dest       ; block, offset in block, flag, dest, length
        .byte   <((first - dir + $CB) / $400)
        .word   (first - dir + $CB) & $3FF
        .byte   $88
        .word   dest
        .word   last - first
.endmacro

dir:    entry   f0, f1, $0200           ; front end
        entry   f1, f2, $0200           ; game
        entry   f2, f3, 0               ; levels 1-5
        entry   f3, f4, 0
        entry   f4, f5, 0
        entry   f5, f6, 0
        entry   f6, f7, 0
        entry   f7, f8, 0               ; pictures
        entry   f8, f9, 0
        entry   f9, f10, 0
        entry   f10, f11, 0
        entry   f11, f12, 0
        entry   f12, f13, 0             ; the game's overlay
        entry   bank, bankend, 0        ; artwork read during play (stream.s)
        entry   voice, voiceend, 0      ; speech, read while it plays (speech.s)
f0:     .incbin "front.bin"
f1:     .incbin "game.bin"
f2:     .incbin "gen/level1.bin"
f3:     .incbin "gen/level2.bin"
f4:     .incbin "gen/level3.bin"
f5:     .incbin "gen/level4.bin"
f6:     .incbin "gen/level5.bin"
f7:     .incbin "gen/title.bin"
f8:     .incbin "gen/rock.bin"
f9:     .incbin "gen/choir.bin"
f10:    .incbin "gen/cantor.bin"
f11:    .incbin "gen/dawn.bin"
f12:    .incbin "game.bin.ovl"
f13:
; The bank starts on a block: its objects are laid out not to cross one
        .res    ($400 - ((f13 - dir + $CB) .mod $400)) .mod $400, $FF
bank:   .incbin "gen/bank.bin"
bankend:
        .res    ($400 - ((bankend - dir + $CB) .mod $400)) .mod $400, $FF
voice:  .incbin "gen/voice.bin"
voiceend:
