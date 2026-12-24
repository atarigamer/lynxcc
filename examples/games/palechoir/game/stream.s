; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; stream.s - artwork that stays on the cart until it is wanted.
;
; void __fastcall__ st_init (unsigned char* mem);
;   start of a level: the cache is mem up to the resident page; st_tex is set
; void __fastcall__ fetch (void* dest, unsigned char object);
;   read an object to a place of the caller's
; unsigned char* __fastcall__ frame (unsigned char object);
;   a billboard, or a sheet of small ones, read if it is not in the cache. If the
;   cache is full, one with a number close to it, or 0
; um_miss: the engine's call for a wall texture that is not in memory
;
; The bank file is made by tools/mkassets.py: each object lies within one block
; of the cart, so that reading it needs no block checks. bank.inc has its index.
;
; The cache is an array of cells of 552 bytes. A billboard takes one, a texture an
; even one and the next: a directory of 32 columns (64 bytes) and the 16 columns
; that differ, as Suzy sprites. The least recently used cell goes first, and one
; that this frame has used never does, because the sprite chain points into it.

        .include "lynx/lynx.inc"
        .include "lynx/extzp.inc"
        .include "bank.inc"

        .import popax, block, _RESIDENT, _sp_feed
        .import _um_texlo, _um_texhi, _um_texuse
        .import _um_now
        .export _st_init, _fetch, _frame, um_miss
        .export _st_tex, _st_loads, _st_full, _st_lost

CELL    = 552
MAXCELL = 24

        .zeropage
p:      .res 2
d:      .res 2

        .bss
_st_tex: .res 16                ; object of each texture of the level
owner:  .res MAXCELL            ; object; $80 + level texture; $FF nothing
stamp:  .res MAXCELL            ; frame in which a billboard was last used
celllo: .res MAXCELL
cellhi: .res MAXCELL
ncell:  .res 1
base:   .res 1
want:   .res 1
best:   .res 1
bage:   .res 1
cnt:    .res 1
mirror: .res 1
_st_loads: .res 1               ; counters for the test bench
_st_full: .res 1
_st_lost: .res 1

        .code
.proc   _st_init
        sta     p
        stx     p+1
        lda     _FileStartBlock ; the bank was opened just before
        sta     base
        ldx     #0
@l:     lda     p
        sta     celllo,x
        lda     p+1
        sta     cellhi,x
        lda     #$FF
        sta     owner,x
        clc
        lda     p
        adc     #<CELL
        sta     p
        lda     p+1
        adc     #>CELL
        sta     p+1
        lda     #<_RESIDENT     ; room for it?
        cmp     p
        lda     #>_RESIDENT
        sbc     p+1
        bcc     @e
        inx
        cpx     #MAXCELL
        bne     @l
@e:     stx     ncell
        ldx     #15
@t:     stz     _um_texhi,x
        dex
        bpl     @t
        rts
.endproc

; seek - go to object X on the cart
.proc   seek
        inc     _st_loads
        phx                     ; speech may be short of data by now
        jsr     _sp_feed
        plx
        clc
        lda     bank_block,x
        adc     base
        sta     _FileCurrBlock
        jsr     block           ; keeps X
        lda     bank_offset,x
        beq     @e
        tax
@s:     lda     RCART0          ; four bytes a step
        lda     RCART0
        lda     RCART0
        lda     RCART0
        dex
        bne     @s
@e:     rts
.endproc

.proc   _fetch
        pha
        jsr     popax
        sta     p
        stx     p+1
        plx
.endproc
; read object X to p. The first two bytes on the cart are its length, coded for
; the loop: low byte negated, high byte plus one.
.proc   load
        jsr     seek
        lda     RCART0          ; 256 - low byte
        ldx     RCART0          ; pages, the broken one included
        tay                     ; start in the middle of a page ...
        eor     #$FF            ; ... that is as much lower
        sec
        adc     p
        sta     p
        bcs     @l
        dec     p+1
@l:     lda     RCART0
        sta     (p),y
        iny
        bne     @l
        inc     p+1
        dex
        bne     @l
        rts
.endproc

; age - how long cell X has not been used -> A, 0 = needed now. Keeps X.
.proc   age
        ldy     owner,x
        bpl     @s
        cpy     #$FF
        beq     @free
        tya
        and     #15
        tay
        sec
        lda     _um_now
        sbc     _um_texuse,y
        rts
@s:     sec
        lda     _um_now
        sbc     stamp,x
        rts
@free:  tya
        rts
.endproc

; evict - empty cell X. Keeps X.
.proc   evict
        ldy     owner,x
        bpl     @e
        cpy     #$FF
        beq     @e
        tya
        and     #15
        tay
        lda     #0
        sta     _um_texhi,y
        txa
        pha
        eor     #1              ; a texture has a second cell
        tax
        lda     #$FF
        sta     owner,x
        pla
        tax
@e:     lda     #$FF
        sta     owner,x
        rts
.endproc

.proc   _frame
        sta     want
        ldx     ncell
@f:     dex
        bmi     miss
        cmp     owner,x
        bne     @f
        lda     _um_now
        sta     stamp,x
        lda     celllo,x
        ldy     cellhi,x
        phy
        plx
        rts

miss:   stz     bage            ; the oldest cell; empty ones count as 255
        ldx     ncell
@c:     dex
        bmi     @d
        jsr     age
        cmp     bage
        bcc     @c
        beq     @c
        sta     bage
        stx     best
        bra     @c
@d:     lda     bage
        bne     @ok
        inc     _st_full        ; every cell is on the screen: another frame of
        lda     want            ; the same kind will do for once
        cmp     #B_SHEET
        bcs     @none
        ldx     ncell
@k:     dex
        bmi     @none
        lda     owner,x
        bmi     @k
        sec
        sbc     want
        clc
        adc     #7
        cmp     #15
        bcs     @k
        lda     celllo,x
        ldy     cellhi,x
        phy
        plx
        rts
@none:  inc     _st_lost
        lda     #0
        tax
        rts
@ok:    ldx     best
        jsr     evict
        lda     want
        sta     owner,x
        lda     _um_now
        sta     stamp,x
        lda     celllo,x
        sta     p
        pha
        lda     cellhi,x
        sta     p+1
        pha
        ldx     want
        jsr     load
        plx
        pla
        rts
.endproc

; um_miss - bring in level texture X. Returns its address in Y (low) and A (high),
; and enters it in um_texlo/hi. Keeps X.
.proc   um_miss
        stx     want
        lda     _um_now             ; claim it, whatever happens
        sta     _um_texuse,x
        stz     bage
        lda     ncell
        lsr     a
        asl     a
        tax
@c:     dex                     ; pairs, by the younger of the two
        dex
        bmi     @d
        jsr     age
        cmp     bage
        bcc     @c
        beq     @c
        sta     cnt
        inx
        jsr     age
        dex
        cmp     cnt
        bcc     @y
        lda     cnt
@y:     cmp     bage
        bcc     @c
        beq     @c
        sta     bage
        stx     best
        bra     @c
@d:     lda     bage
        bne     @ok
        inc     _st_full        ; all in use: show any other texture instead
        ldy     #15
@o:     lda     _um_texhi,y
        bne     @g
        dey
        bne     @o
@g:     pha
        lda     _um_texlo,y
        tay
        pla
        ldx     want
        rts
@ok:    ldx     best
        inx
        jsr     evict
        dex
        jsr     evict
        lda     want
        ora     #$80
        sta     owner,x
        sta     owner+1,x
        ldy     want
        clc
        lda     celllo,x
        sta     _um_texlo,y
        sta     d
        adc     #64
        sta     p
        lda     cellhi,x
        sta     _um_texhi,y
        sta     d+1
        adc     #0
        sta     p+1
        ldx     _st_tex,y
        jsr     seek
        lda     RCART0          ; $1F: columns 16-31 mirror the others, $10: repeat
        sta     mirror
        ldx     #0
@col:   txa                     ; enter the column and its twin
        tay
        lda     p
        sta     (d),y
        txa
        eor     mirror
        tay
        lda     p
        sta     (d),y
        tya
        ora     #32
        tay
        lda     p+1
        sta     (d),y
        txa
        ora     #32
        tay
        lda     p+1
        sta     (d),y
        ldy     #0
@t:     lda     #2              ; one texel a line: length, then the pen
        sta     (p),y
        iny
        lda     RCART0
        sta     (p),y
        iny
        cpy     #64
        bne     @t
        lda     #0
        sta     (p),y
        clc
        lda     p
        adc     #65
        sta     p
        bcc     @n
        inc     p+1
@n:     inx
        cpx     #16
        bne     @col
        ldx     want
        ldy     _um_texlo,x
        lda     _um_texhi,x
        rts
.endproc
