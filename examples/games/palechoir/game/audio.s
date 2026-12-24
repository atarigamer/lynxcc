; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; audio.s - three-voice tune player and two-slot sound effects, driven straight
; from the vertical blank interrupt. Used by both programs on the cart.
;
; void au_init (void);                       silence, start the interrupt
; void __fastcall__ au_song (const void*);   0 stops the music
; void __fastcall__ au_sfx (unsigned char);  one of the SFX_ numbers in audio.h
;
; Song: tempo (frames per tick), three 16-bit track offsets from the song start,
; tracks. Track bytes: $00-$5F note (octave << 4 | semitone), $60 rest,
; $70-$7F instrument, $80-$FE length of the notes that follow, $FF loop.
; Voices 0-2 play music, voice 3 effects; a second effect borrows voice 2, and
; speech (speech.s) voice 1.

        .include "lynx/lynx.inc"
        .export _au_init, _au_song, _au_sfx
        .export _vbl, _au_sfxon, _au_musicon
        .import _sp_on, sp_poll
        .interruptor au_irq, 2

VOICE   = $FD20
; offsets in a voice's registers
VOL     = 0
TAPS    = 1
OUTV    = 2
SHLO    = 3
BKUP    = 4
CTL     = 5
CNT     = 6
SHHI    = 7

        .zeropage
_vbl:           .res 1
tp:             .res 2

        .bss
song:           .res 2          ; high byte 0 = no music
tempo:          .res 1
tcnt:           .res 1
trl:            .res 3
trh:            .res 3
startl:         .res 3
starth:         .res 3
dur:            .res 3
left:           .res 3
ins:            .res 3
vol:            .res 3
dcnt:           .res 3
_au_sfxon:      .res 1
_au_musicon:    .res 1
s_len:          .res 2          ; slot 0 = voice 3, slot 1 = voice 2
s_bk:           .res 2
s_db:           .res 2
s_vol:          .res 2
s_vd:           .res 2
s_vc:           .res 2

        .rodata
voff:   .byte   0, 8, 16
soff:   .byte   24, 16
; timer reloads of one octave, C upwards; the prescaler picks the octave
bks:    .byte   238, 224, 212, 200, 189, 178, 168, 159, 150, 141, 133, 126
;                organ bass  lead  pluck drum  drone
ivol:   .byte   34,   52,   40,   44,   60,   26
idec:   .byte   9,    2,    3,    1,    1,    0         ; frames per volume step
itap:   .byte   $01,  $01,  $01,  $01,  $33,  $09
ictl:   .byte   $38,  $38,  $18,  $18,  $18,  $38

; effects: taps, control, reload, reload step, volume, frames per volume drop
; of 8, length in frames
sfxtab: .byte   $33, $1B,  90,  9, 90, 1, 12         ; 0 pistol
        .byte   $33, $1B, 120,  7, 70, 1,  8         ; 1 smg
        .byte   $33, $1D,  40,  6, 110, 3, 34        ; 2 thurible / explosion
        .byte   $33, $1C, 200, 252, 60, 3, 24        ; 3 door
        .byte   $01, $1B, 120, 248, 60, 2, 12        ; 4 pickup
        .byte   $09, $1C, 100,  6, 80, 2, 18         ; 5 player hurt
        .byte   $35, $1C, 150, 10, 70, 2, 14         ; 6 enemy hit
        .byte   $35, $1D,  70,  5, 90, 3, 26         ; 7 enemy dies
        .byte   $09, $1C, 220, 251, 64, 3, 20        ; 8 enemy sees you
        .byte   $33, $1B, 100, 11, 60, 1, 10         ; 9 enemy rifle
        .byte   $01, $1C, 200, 246, 60, 2, 20        ; 10 orb thrown
        .byte   $01, $1D, 230, 250, 90, 4, 36        ; 11 jump pad, relic halo
        .byte   $01, $1C, 250,  0, 60, 2, 10         ; 12 refused
        .byte   $01, $1B, 160,  0, 40, 1, 4          ; 13 menu tick
        .byte   $09, $1D, 120,  3, 110, 5, 80        ; 14 bell / Cantor dies

        .code
_au_init:
        sei
        stz     song+1
        stz     s_len
        stz     s_len+1
        ldx     #31
@l:     stz     VOICE,x
        dex
        bpl     @l
        stz     MSTEREO
        lda     #1
        sta     _au_sfxon
        sta     _au_musicon
        lda     #$80
        tsb     VTIMCTLA
        cli
        rts

_au_song:
        php
        sei
        stz     VOICE+VOL
        stz     VOICE+8+VOL
        stz     VOICE+16+VOL
        sta     song
        stx     song+1
        cpx     #0
        beq     @x
        sta     tp
        stx     tp+1
        lda     (tp)
        sta     tempo
        lda     #1
        sta     tcnt
        ldy     #1
        ldx     #0
@t:     clc
        lda     (tp),y
        iny
        adc     song
        sta     trl,x
        sta     startl,x
        lda     (tp),y
        iny
        adc     song+1
        sta     trh,x
        sta     starth,x
        lda     #1
        sta     left,x
        sta     dur,x
        stz     vol,x
        stz     ins,x
        inx
        cpx     #3
        bne     @t
@x:     plp
        rts

_au_sfx:
        ldy     _au_sfxon
        beq     @r
        sta     tmp
        asl     a               ; n * 7
        asl     a
        asl     a
        sec
        sbc     tmp
        tay
        ldx     #0
        lda     s_len
        beq     @go
        lda     s_len+1
        bne     @go             ; both busy: replace the older kind, voice 3
        inx
@go:    php
        sei
        phx
        lda     soff,x
        tax
        stz     VOICE+CTL,x
        stz     VOICE+VOL,x
        stz     VOICE+SHLO,x
        stz     VOICE+SHHI,x
        lda     sfxtab,y
        sta     VOICE+TAPS,x
        lda     sfxtab+2,y
        sta     VOICE+BKUP,x
        sta     VOICE+CNT,x
        lda     sfxtab+4,y
        sta     VOICE+VOL,x
        lda     sfxtab+1,y
        sta     VOICE+CTL,x
        plx
        lda     sfxtab+2,y
        sta     s_bk,x
        lda     sfxtab+3,y
        sta     s_db,x
        lda     sfxtab+4,y
        sta     s_vol,x
        lda     sfxtab+5,y
        sta     s_vd,x
        sta     s_vc,x
        lda     sfxtab+6,y
        sta     s_len,x
        plp
@r:     rts
        .bss
tmp:    .res 1
        .code

au_irq: lda     INTSET
        and     #%00000100
        bne     @on
        rts
@on:    inc     _vbl
        ldx     #1              ; ---- effects
@s:     lda     s_len,x
        beq     @sn
        ldy     soff,x
        dec     s_len,x
        beq     @soff
        clc
        lda     s_bk,x
        adc     s_db,x
        sta     s_bk,x
        sta     VOICE+BKUP,y
        dec     s_vc,x
        bne     @sn
        lda     s_vd,x
        sta     s_vc,x
        sec
        lda     s_vol,x
        sbc     #8
        bcs     @sv
        lda     #0
@sv:    sta     s_vol,x
        sta     VOICE+VOL,y
        bra     @sn
@soff:  lda     #0
        sta     VOICE+VOL,y
@sn:    dex
        bpl     @s

        jsr     sp_poll
        lda     song+1          ; ---- music
        beq     @x
        ldx     #2              ; envelopes
@e:     ldy     ins,x
        lda     idec,y
        beq     @en
        dec     dcnt,x
        bne     @en
        sta     dcnt,x
        lda     vol,x
        beq     @en
        dec     vol,x
        jsr     setvol
@en:    dex
        bpl     @e
        dec     tcnt
        bne     @x
        lda     tempo
        sta     tcnt
        ldx     #2
@v:     dec     left,x
        bne     @vn
        jsr     fetch
        jsr     sp_poll
@vn:    dex
        bpl     @v
@x:     clc
        rts

setvol: cpx     #2              ; voice 2 may be on loan
        bne     @1
        lda     s_len+1
        bne     @2
@1:     lda     vol,x
        ldy     _au_musicon
        bne     @3
        tya
@3:     ldy     voff,x
        sta     VOICE+VOL,y
@2:     rts

fetch:  lda     trl,x
        sta     tp
        lda     trh,x
        sta     tp+1
@n:     lda     (tp)
        inc     tp
        bne     @1
        inc     tp+1
@1:     cmp     #$FF
        bne     @2
        lda     startl,x
        sta     tp
        lda     starth,x
        sta     tp+1
        bra     @n
@2:     cmp     #$80
        bcc     @3
        and     #$7F
        sta     dur,x
        bra     @n
@3:     cmp     #$70
        bcc     @4
        and     #$0F
        sta     ins,x
        bra     @n
@4:     pha
        lda     tp
        sta     trl,x
        lda     tp+1
        sta     trh,x
        lda     dur,x
        sta     left,x
        pla
        cmp     #$60
        bcc     @note
        stz     vol,x           ; rest
        bra     setvol
@note:  pha
        cpx     #1
        bcc     @own
        bne     @v2
        lda     _sp_on
        bra     @lent
@v2:    lda     s_len+1
@lent:  beq     @own
        pla
        rts
@own:   ldy     voff,x
        lda     #0
        sta     VOICE+SHLO,y
        sta     VOICE+SHHI,y
        pla
        pha
        and     #$0F
        phx
        tax
        lda     bks,x
        plx
        sta     VOICE+BKUP,y
        pla
        lsr     a
        lsr     a
        lsr     a
        lsr     a
        eor     #$FF            ; prescaler 5 - octave
        clc
        adc     #6
        phy
        ldy     ins,x
        ora     ictl,y
        sta     tmp2
        lda     ivol,y
        sta     vol,x
        lda     idec,y
        sta     dcnt,x
        lda     itap,y
        ply
        sta     VOICE+TAPS,y
        lda     tmp2
        sta     VOICE+CTL,y
        jmp     setvol
        .bss
tmp2:   .res 1
