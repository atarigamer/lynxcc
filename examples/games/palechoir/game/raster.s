; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; raster.s - a coloured message line and status bar over a grey view.
;
; void __fastcall__ ras_hue (unsigned char hue);
;   HUE_ of the next frames, 0 = one palette for the whole screen. Call it just
;   before gfx_updatedisplay, so that it changes together with the picture.
; void ras_off (void);     at once: before anything else uses the screen
;
; The palette is changed three times a picture: at the vertical blank for the
; message line (rows 0-8, of which only pens 1 and 15 matter), on row 8 for the
; view, and on row 84, the edge of the status bar. Timer 1 calls a little early,
; and the vertical timer then tells the row: it shows 104 when the blank starts
; and 101 on row 0. All 32 registers take less than one row to write.

        .include "lynx/lynx.inc"
        .import _pal
        .export _ras_hue, _ras_off, _ras_on
        .interruptor ras_irq, 9         ; before the music, which takes longer

GREEN   = $FDA0
BLUERED = $FDB0

        .bss
_ras_on: .res 1                 ; hue shown, 0 = none
was:    .res 1                  ; the last picture was split
phase:  .res 1
hg:     .res 16                 ; the ramp in this hue
hbr:    .res 16
acc:    .res 3

        .rodata
; red, green, blue as eighths of the grey: green, cyan, gold, orange, violet
hues:   .byte   3, 8, 3
        .byte   2, 7, 8
        .byte   8, 6, 1
        .byte   8, 4, 1
        .byte   6, 4, 8

        .code
_ras_hue:
        cmp     _ras_on
        beq     @r
        sta     _ras_on
        tay
        beq     @r
        sta     acc             ; index of the last byte: hue * 3 - 1
        asl     a
        clc
        adc     acc
        tay
        stz     acc
        stz     acc+1
        stz     acc+2
        ldx     #0
@l:     lda     acc+1
        lsr     a
        lsr     a
        lsr     a
        sta     hg,x
        lda     acc+2           ; blue in the high nibble
        asl     a
        and     #$F0
        sta     hbr,x
        lda     acc
        lsr     a
        lsr     a
        lsr     a
        ora     hbr,x
        sta     hbr,x
        clc
        lda     acc
        adc     hues-3,y
        sta     acc
        clc
        lda     acc+1
        adc     hues-2,y
        sta     acc+1
        clc
        lda     acc+2
        adc     hues-1,y
        sta     acc+2
        inx
        cpx     #16
        bne     @l
@r:     rts

_ras_off:
        php
        sei
        stz     _ras_on
        stz     was
        stz     TIM1CTLA
        jsr     view
        plp
        rts

view:   ldx     #30             ; the palette of the view (tint in game.c)
        ldy     #15
@l:     lda     _pal,x
        sta     BLUERED,y
        lda     _pal+1,x
        sta     GREEN,y
        dex
        dex
        dey
        bpl     @l
        rts

; row - wait until the vertical timer is down to Y, but not for ever
row:    ldx     #0
@l:     dex
        beq     @r
        cpy     TIM2CNT
        bcc     @l
@r:     rts

; arm - timer 1 once, after A units of 2^X microseconds
arm:    sta     TIM1BKUP
        sta     TIM1CNT
        txa
        ora     #$C8            ; interrupt, reset "done", count
        sta     TIM1CTLA
        and     #$BF
        sta     TIM1CTLA
        rts

ras_irq:
        lda     INTSET
        and     #VBL_INTERRUPT
        beq     @timer
        lda     _ras_on
        beq     @off
        sta     was
        lda     hg+7            ; the strip, and white letters
        sta     GREEN+1
        lda     hbr+7
        sta     BLUERED+1
        lda     #$FF
        sta     GREEN+15
        sta     BLUERED+15
        stz     phase
        lda     #95             ; 1.5 ms: row 8 is 11 rows of 159 us away
        ldx     #4
        jsr     arm
        clc
        rts
@off:   lda     was
        beq     @x
        stz     was
        jsr     view
@x:     clc
        rts

@timer: lda     INTSET
        and     #TIMER1_INTERRUPT
        beq     @x
        lda     phase
        bne     @bar
        ldy     #101-8
        jsr     row
        jsr     view
        inc     phase
        lda     #183            ; 11.7 ms of 12.1
        ldx     #6
        jsr     arm
        clc
        rts
@bar:   ldy     #101-84
        jsr     row
        stz     TIM1CTLA
        ldx     #15
@b:     lda     hg,x
        sta     GREEN,x
        lda     hbr,x
        sta     BLUERED,x
        dex
        bpl     @b
        clc
        rts
