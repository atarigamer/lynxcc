; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; raster.s - palettes of their own for the message line and the status bar.
;
; void __fastcall__ ras_bar (unsigned char hue);
;   HUE_ of the bar's background, and of the message line if ras_msg is set. Call
;   it for every picture, just before gfx_updatedisplay, so that they change
;   together. ras_life (0 well, 1 hurt, 2 dying) colours the health.
; void ras_off (void);     one palette again, at once: before any other screen
; void ras_show (void);    the bar's palette for the whole screen (after ras_off)
;
; The palette is changed two or three times a picture: at the vertical blank for
; the message line (rows 0-7, of which only pens 1 and 15 matter), on row 8 for
; the view, and on row 84 for the status bar. Rows 8-9 and 84-85 are black in
; every palette, because the change takes most of a row and would show on it. Without a message the view
; follows at the blank already. Timer 1 calls a little early, and the vertical
; timer then tells the row: it shows 104 when the blank starts and 101 on row 0.
; All 32 registers take less than one row to write.

        .include "lynx/lynx.inc"
        .import _pal, sp_poll
        .export _ras_bar, _ras_off, _ras_show, _ras_on, _ras_msg, _ras_life
        .interruptor ras_irq, 9         ; before the music, which takes longer

GREEN   = $FDA0
BLUERED = $FDB0

        .bss
_ras_on:   .res 1               ; the bar has its palette
_ras_msg:  .res 1               ; a message is showing
_ras_life: .res 1
phase:     .res 1

        .data
; The bar's pens: 0 black, 1 wells, 2 bar, 3 edge (these three in the hue),
; 4 shadow, 5-8 skin, 9 health, 10 hair and brass, 11 blood, 12-13 steel,
; 14-15 gold. Entry 0 holds the message line; pen 0 is always black.
hg:     .byte   $0,$1,$3,$8,$0,$4,$7,$A,$D,$E,$4,$1,$6,$D,$B,$F
hbr:    .byte   $00,$11,$33,$88,$11,$28,$4B,$7E,$AF,$44,$19,$1E,$93,$F7,$1F,$AF

        .rodata
; message line, wells, bar, edge: green, then blue and red
bgg:    .byte   $0, $1, $3, $8   ; grey
        .byte   $8, $2, $4, $C   ; green: health
        .byte   $6, $1, $3, $9   ; cyan: arms
        .byte   $5, $1, $3, $9   ; gold: key, relics, divinity
        .byte   $4, $1, $2, $6   ; orange: warnings
        .byte   $3, $0, $2, $6   ; violet: places
        .byte   $0, $0, $0, $2   ; red: pain
bgbr:   .byte   $00, $11, $33, $88
        .byte   $22, $00, $11, $44
        .byte   $81, $20, $41, $C3
        .byte   $08, $02, $04, $2D
        .byte   $09, $02, $05, $1E
        .byte   $85, $21, $53, $D9
        .byte   $09, $03, $06, $2E
lifeg:  .byte   $E, $D, $3      ; green, yellow, red
lifebr: .byte   $44, $1F, $3F

        .code
_ras_bar:
        asl     a
        asl     a
        tax
        ldy     #0
@l:     lda     bgg,x
        sta     hg,y
        lda     bgbr,x
        sta     hbr,y
        inx
        iny
        cpy     #4
        bne     @l
        ldx     _ras_life
        lda     lifeg,x
        sta     hg+9
        lda     lifebr,x
        sta     hbr+9
        lda     #1
        sta     _ras_on
        rts

_ras_off:
        php
        sei
        stz     _ras_on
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

_ras_show:
bar:    ldx     #15
@b:     lda     hg,x
        sta     GREEN,x
        lda     hbr,x
        sta     BLUERED,x
        dex
        bne     @b
        stz     GREEN
        stz     BLUERED
        rts

ras_irq:
        lda     _ras_on
        beq     @x
        lda     INTSET
        and     #VBL_INTERRUPT
        beq     @timer
        lda     _ras_msg
        beq     @plain
        lda     hg              ; the strip, and white letters
        sta     GREEN+1
        lda     hbr
        sta     BLUERED+1
        lda     #$FF
        sta     GREEN+15
        sta     BLUERED+15
        stz     phase
        lda     #95             ; 1.5 ms: row 8 is 11 rows of 159 us away
        ldx     #4
        bra     @arm
@plain: jsr     view
        lda     #212            ; 13.6 ms: row 84 is 87 rows away
        bra     @next
@timer: lda     INTSET
        and     #TIMER1_INTERRUPT
        beq     @x
        lda     phase
        bne     @bar
        jsr     sp_poll
        ldy     #101-8
        jsr     row
        jsr     view
        jsr     sp_poll
        lda     #183            ; 11.8 ms of 12.1
@next:  ldx     #1
        stx     phase
        ldx     #6
@arm:   jsr     arm
@x:     clc
        rts
@bar:   jsr     sp_poll
        ldy     #101-84
        jsr     row
        stz     TIM1CTLA
        jsr     bar
        clc
        rts
