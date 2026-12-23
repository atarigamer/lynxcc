; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; text.s - 5 x 5 capitals, one sprite per letter.
;
; void __fastcall__ text (const char* s);
;   draws s at text_x, text_y (moved along) in pen text_pen
; void __fastcall__ number (unsigned char n);
;   the same for a number of up to three digits, right aligned, half as big again

        .include "lynx/lynx.inc"
        .import _gfx_sprite
        .export _text, _number
        .exportzp _text_x, _text_y, _text_pen

        .zeropage
_text_x:        .res 1
_text_y:        .res 1
_text_pen:      .res 1
str:            .res 2
gp:             .res 2

        .data
scb:    .byte   $04, $90, $20           ; 1bpp NORMAL, LITERAL|REHV, no collide
        .word   0, glyph
sx:     .word   0
sy:     .word   0
size:   .word   $0100, $0100
pen:    .byte   0
pitch:  .byte   6
dec3:   .byte   0, 0, 0, 0
glyph:  .byte   3, 0, 0,  3, 0, 0,  3, 0, 0,  3, 0, 0,  3, 0, 0,  0

        .rodata
font:   .include "font.inc"

        .code
_text:  sta     str
        stx     str+1
        lda     _text_y
        sta     sy
@next:  lda     (str)
        beq     @done
        sec
        sbc     #32
        beq     @space
        stz     gp+1            ; glyph * 5
        sta     gp
        asl     a
        rol     gp+1
        asl     a
        rol     gp+1
        clc
        adc     gp
        bcc     @1
        inc     gp+1
@1:     clc
        adc     #<font
        sta     gp
        lda     gp+1
        adc     #>font
        sta     gp+1
        ldx     #0
        ldy     #0
@row:   lda     (gp),y
        sta     glyph+1,x
        inx
        inx
        inx
        iny
        cpy     #5
        bne     @row
        lda     _text_x
        sta     sx
        lda     _text_pen
        sta     pen
        lda     #<scb
        ldx     #>scb
        jsr     _gfx_sprite
@space: clc
        lda     _text_x
        adc     pitch
        sta     _text_x
        inc     str
        bne     @next
        inc     str+1
        bra     @next
@done:  rts

_number:
        ldx     #' '            ; hundreds, blank when zero
        cmp     #100
        bcc     @1
        ldx     #'0'
@h:     inx
        sbc     #100
        cmp     #100
        bcs     @h
@1:     stx     dec3
        ldy     #'0'
@t:     cmp     #10
        bcc     @2
        sbc     #10
        iny
        bra     @t
@2:     cpx     #' '            ; tens, blank when all before is
        bne     @3
        cpy     #'0'
        bne     @3
        ldy     #' '
@3:     sty     dec3+1
        ora     #'0'
        sta     dec3+2
        lda     #$80            ; 1.5 times as big
        sta     size
        sta     size+2
        lda     #9
        sta     pitch
        lda     #<dec3
        ldx     #>dec3
        jsr     _text
        stz     size
        stz     size+2
        lda     #6
        sta     pitch
        rts
