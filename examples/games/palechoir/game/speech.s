; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; speech.s - speech from the cart, 4 bits a sample at 5555 Hz.
;
; void sp_init (void);     the voice file was opened just before
; void __fastcall__ speak (unsigned char line);
;   starts a line of voice.h, instead of one that is being spoken
; void sp_feed (void);     reads on; often, because the buffer holds 90 ms
; void sp_stop (void);
; sp_on: a line is being spoken
;
; tools/speak.c makes the lines. A buffer of a page lies between the cart, which
; only the main program may touch, and timer 3, which takes a sample out of it at
; every interrupt and moves the output of voice 1. The tune does without that
; voice for the time (audio.s). If the buffer runs dry, the output just stays.
;
; The interrupt goes straight to spirq while a line is spoken: the way through the
; library's list would take longer than the work itself. Other interrupts pass on
; to the library; the long ones among them call sp_poll in between, so that no
; sample comes late enough to hear.

        .include "lynx/lynx.inc"
        .include "lynx/extzp.inc"
        .include "voice.inc"

        .import block, _au_sfxon
        .export _sp_init, _speak, _sp_feed, _sp_stop, _sp_on, _sp_dry, sp_poll

OUT     = $FD2A                 ; voice 1: output, control
CTL     = $FD2D

        .zeropage
state:  .res 1                  ; step * 16
level:  .res 1
tail:   .res 1                  ; next byte to play
head:   .res 1                  ; next byte to fill
half:   .res 1                  ; bit 7: the high nibble of byte is next
byte:   .res 1
savex:  .res 1

        .bss
_sp_on: .res 1
_sp_dry: .res 1                 ; times the buffer ran dry, for the test bench
base:   .res 1
blk:    .res 1                  ; where to read on: block, offset / 4,
ofs:    .res 1
todo:   .res 1                  ; and how much there is, / 16
oldvec: .res 2
ring:   .res 256

        .code
_sp_init:
        lda     _FileStartBlock
        sta     base
        rts

_speak: ldy     _au_sfxon
        beq     none
        pha
        jsr     _sp_stop
        plx
        dex
        clc
        lda     v_block,x
        adc     base
        sta     blk
        lda     v_offset,x
        sta     ofs
        lda     v_length,x
        sta     todo
        stz     state
        stz     level
        stz     tail
        stz     half
        stz     head
        jsr     fill            ; before the first sample is due
        stz     CTL
        php
        sei
        lda     INTVECTL
        sta     oldvec
        lda     INTVECTH
        sta     oldvec+1
        lda     #<spirq
        sta     INTVECTL
        lda     #>spirq
        sta     INTVECTH
        lda     #179
        sta     TIM3BKUP
        sta     TIM3CNT
        lda     #$98            ; interrupt, reload, count, 1 us
        sta     TIM3CTLA
        lda     #1
        sta     _sp_on
        plp
none:   rts

_sp_stop:
        php
        sei
        lda     _sp_on
        beq     @r
        stz     _sp_on
        stz     TIM3CTLA
        lda     #TIMER3_INTERRUPT
        sta     INTRST
        lda     oldvec
        sta     INTVECTL
        lda     oldvec+1
        sta     INTVECTH
        stz     OUT
@r:     plp
        rts

_sp_feed:
        lda     _sp_on
        beq     none
        lda     todo
        bne     fill
        lda     head            ; all read: and all played?
        cmp     tail
        beq     _sp_stop
        rts

; fill - 16 bytes at a time while there is room for them
fill:   lda     tail            ; free bytes, one less than there are
        clc
        sbc     head
        lsr     a
        lsr     a
        lsr     a
        lsr     a
        beq     none2
        cmp     todo
        bcc     @1
        lda     todo
@1:     tay                     ; Y = pieces; no more than are left in the block
        sec
        lda     #0
        sbc     ofs             ; quarters of it; 0 = 256
        lsr     a
        lsr     a
        bne     @2
        lda     #64
@2:     sta     left
        cpy     left
        bcc     @3
        ldy     left
@3:     sty     left
        sec
        lda     todo
        sbc     left
        sta     todo
        lda     blk
        sta     _FileCurrBlock
        jsr     block
        ldx     ofs
        beq     @s1
@s:     lda     RCART0
        lda     RCART0
        lda     RCART0
        lda     RCART0
        dex
        bne     @s
@s1:    ldx     head
@p:     ldy     #16
@b:     lda     RCART0
        sta     ring,x
        inx
        dey
        bne     @b
        stx     head            ; the interrupt may have them
        clc
        lda     ofs
        adc     #4
        sta     ofs
        bne     @n
        inc     blk
@n:     dec     left
        bne     @p
        lda     ofs             ; stopped by the end of the block: go on in the next
        bne     none2
        lda     todo
        beq     none2
        jmp     fill
none2:  rts

        .bss
left:   .res 1
        .code

; sp_poll - from other interrupts: play a sample if one is due, by the look of
; another interrupt. Keeps X and Y.
sp_poll:
        lda     INTSET
        and     #TIMER3_INTERRUPT
        beq     none2
        lda     #>none2
        pha
        lda     #<none2
        pha
        php
; fall through; runs 5555 times a second, so it is worth its cycles
spirq:  pha
        lda     INTSET
        and     #TIMER3_INTERRUPT
        beq     @other
        stx     savex
        sta     INTRST
        lda     half
        bmi     @hi
        ldx     tail
        cpx     head
        beq     @dry
        inc     tail
        lda     ring,x
        sta     byte
        dec     half            ; $FF
        and     #$0F
        bra     @go
@dry:   lda     todo
        beq     @done
        inc     _sp_dry
        bra     @done
@hi:    stz     half
        lda     byte
        lsr     a
        lsr     a
        lsr     a
        lsr     a
@go:    ora     state
        tax
        lda     v_next,x
        sta     state
        lda     level
        clc
        adc     v_delta,x
        sta     level
        sta     OUT
@done:
        ldx     savex
        pla
        rti
@other: pla
        jmp     (oldvec)
