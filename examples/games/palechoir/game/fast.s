; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; fast.s - the game's inner loops that C is too slow for.

        .include "lynx/lynx.inc"
        .import _um_map, _um_secf, _um_secc
        .importzp _um_px, _um_py, _um_dirx, _um_diry
        .import _th_type, _th_x, _th_y
        .export _probe, _cull, _los, _vis, _nearby
        .import _th_z
        .export _look, _put, _within, _mulq, _cell
        .exportzp _i, _t, _tx, _ty, _tz, _ddx, _ddy, _dist, _oct, _range, _ma
        .exportzp _nx, _ny, _rad, _pfl, _pcl, _nvis, _nnear, _lz

NT      = 84                    ; NTHING in game.h
MAXVIS  = 40
MAXNEAR = 12
RANGE   = 14

        .zeropage
_nx:    .res 2                  ; probe: centre of the box, half width
_ny:    .res 2
_rad:   .res 1
_pfl:   .res 1                  ; ... highest floor and lowest ceiling in it
_pcl:   .res 1
_nvis:  .res 1
_nnear: .res 1
_lz:    .res 1                  ; los: height of the line of sight
_i:     .res 1                  ; the thing at hand, and its type
_t:     .res 1
_tx:    .res 2                  ; look: where it is ...
_ty:    .res 2
_tz:    .res 1
_ddx:   .res 2                  ; ... the way from there to the camera ...
_ddy:   .res 2
_dist:  .res 2                  ; ... its length, roughly, and compass octant
_oct:   .res 1
_range: .res 1                  ; within: half width of the box
_ma:    .res 2                  ; mulq: first factor
mp:     .res 2
xa:     .res 1
xb:     .res 1
dx:     .res 1
dy:     .res 1
adx:    .res 1
ady:    .res 1
err:    .res 1
cx:     .res 1
cy:     .res 1
n:      .res 1

        .bss
_vis:   .res MAXVIS
_nearby:  .res MAXNEAR

        .code
; row pointer of cell row A
row:    lsr     a
        lsr     a
        lsr     a
        clc
        adc     #>_um_map
        sta     mp+1
        rts

;-----------------------------------------------------------------------------
; unsigned char probe (void) - what is under a box of half width rad centred on
; nx, ny? Returns 0 when a corner is inside a wall, else sets pfl and pcl.

_probe: stz     _pfl
        lda     #255
        sta     _pcl
        sec                     ; cell columns of the two sides
        lda     _nx
        sbc     _rad
        lda     _nx+1
        sbc     #0
        sta     xa
        clc
        lda     _nx
        adc     _rad
        lda     _nx+1
        adc     #0
        sta     xb
        sec
        lda     _ny
        sbc     _rad
        lda     _ny+1
        sbc     #0
        jsr     side
        bcs     @no
        clc
        lda     _ny
        adc     _rad
        lda     _ny+1
        adc     #0
        jsr     side
        bcs     @no
        lda     #1
        ldx     #0
        rts
@no:    lda     #0
        tax
        rts

side:   pha
        jsr     row
        pla
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        clc
        adc     #<_um_map
        sta     mp
        bcc     @1
        inc     mp+1
@1:     ldy     xa
        jsr     one
        bcs     sider
        ldy     xb
        cpy     xa
        beq     sideok
one:    lda     (mp),y
        bmi     sidewl
        tax
        lda     _um_secf,x
        cmp     _pfl
        bcc     @2
        sta     _pfl
@2:     lda     _um_secc,x
        cmp     _pcl
        bcs     sideok
        sta     _pcl
sideok: clc
sider:  rts
sidewl: sec
        rts

;-----------------------------------------------------------------------------
; void cull (void) - list the things worth projecting (vis) and the ones within
; a cell of the camera (near).

_cull:  stz     _nvis
        stz     _nnear
        lda     _um_dirx        ; dominant axis of the view direction
        ldx     _um_dirx+1
        bpl     @a
        eor     #$FF
        inc     a
        bne     @a
        lda     #255
@a:     cpx     #1
        bne     @b
        lda     #255
@b:     sta     adx
        lda     _um_diry
        ldx     _um_diry+1
        bpl     @c
        eor     #$FF
        inc     a
        bne     @c
        lda     #255
@c:     cpx     #1
        bne     @d
        lda     #255
@d:     cmp     adx
        ldx     #0
        lda     _um_dirx+1
        bcc     @xax
        ldx     #2
        lda     _um_diry+1
@xax:   asl     a
        bcc     @e
        inx
@e:     stx     n               ; 0 +x, 1 -x, 2 +y, 3 -y
        ldx     #0
        ldy     #1
@l:     lda     _th_type,x
        beq     @next
        sec
        lda     _th_x,y
        sbc     _um_px+1
        sta     dx
        clc
        adc     #RANGE
        cmp     #2*RANGE+1
        bcs     @next
        sec
        lda     _th_y,y
        sbc     _um_py+1
        sta     dy
        clc
        adc     #RANGE
        cmp     #2*RANGE+1
        bcs     @next
        phy
        lda     dx              ; within a cell?
        inc     a
        cmp     #3
        bcs     @far
        lda     dy
        inc     a
        cmp     #3
        bcs     @far
        ldy     _nnear
        cpy     #MAXNEAR
        bcs     @far
        txa
        sta     _nearby,y
        inc     _nnear
@far:   lda     n
        lsr     a               ; carry: negative direction
        beq     @ax
        lda     dy
        bra     @t
@ax:    lda     dx
@t:     bcc     @pos
        beq     @in
        bpl     @no
        bra     @in
@pos:   cmp     #$80            ; N flag was set by the load, C now by sign
        bcs     @no
@in:    ldy     _nvis
        cpy     #MAXVIS
        bcs     @no
        txa
        sta     _vis,y
        inc     _nvis
@no:    ply
@next:  iny
        iny
        inx
        cpx     #NT
        bne     @l
        rts

;-----------------------------------------------------------------------------
; unsigned char __fastcall__ los (unsigned char thing) - can the thing's cell see
; the camera's cell? Bresenham over cells; lz is the height of the line.

_los:   asl     a
        tay
        lda     _th_x+1,y
        sta     cx
        lda     _th_y+1,y
        sta     cy
        ldx     #1              ; step and distance per axis
        sec
        lda     _um_px+1
        sbc     cx
        bcs     @x
        ldx     #$FF
        eor     #$FF
        inc     a
@x:     stx     dx
        sta     adx
        ldx     #1
        sec
        lda     _um_py+1
        sbc     cy
        bcs     @y
        ldx     #$FF
        eor     #$FF
        inc     a
@y:     stx     dy
        sta     ady
        cmp     adx
        bcs     @ymaj
        lda     adx
        sta     n
        lsr     a
        sta     err
@xl:    dec     n               ; the end cells need no test
        beq     @yes
        bmi     @yes
        clc
        lda     cx
        adc     dx
        sta     cx
        sec
        lda     err
        sbc     ady
        bcs     @xk
        adc     adx
        pha
        clc
        lda     cy
        adc     dy
        sta     cy
        pla
@xk:    sta     err
        jsr     open
        bcs     @xl
        bra     @no
@ymaj:  lda     ady
        sta     n
        lsr     a
        sta     err
@yl:    dec     n
        beq     @yes
        bmi     @yes
        clc
        lda     cy
        adc     dy
        sta     cy
        sec
        lda     err
        sbc     adx
        bcs     @yk
        adc     ady
        pha
        clc
        lda     cx
        adc     dx
        sta     cx
        pla
@yk:    sta     err
        jsr     open
        bcs     @yl
@no:    lda     #0
        tax
        rts
@yes:   lda     #1
        ldx     #0
        rts

open:   lda     cy              ; carry set if the line passes cell cx, cy
        jsr     row
        lda     cy
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        clc
        adc     #<_um_map
        sta     mp
        bcc     @1
        inc     mp+1
@1:     ldy     cx
        lda     (mp),y
        bmi     @shut
        tax
        lda     _lz
        cmp     _um_secf,x
        bcc     @shut
        lda     _um_secc,x
        cmp     _lz
        rts                     ; ceiling >= line: C set
@shut:  clc
        rts

;-----------------------------------------------------------------------------
; void __fastcall__ look (unsigned char thing) - fetch a thing's place into tx,
; ty, tz and work out ddx, ddy, dist and oct towards the camera.
; dist = longer side + shorter / 4; oct 0 = east, then clockwise on the map.

_look:  tax
        lda     _th_z,x
        sta     _tz
        txa
        asl     a
        tay
        ldx     #0              ; quadrant: bit 0 = west, bit 1 = north
        lda     _th_x,y
        sta     _tx
        lda     _th_x+1,y
        sta     _tx+1
        sec
        lda     _um_px
        sbc     _tx
        sta     _ddx
        sta     xa              ; |ddx| in cx:xa, |ddy| in cy:xb
        lda     _um_px+1
        sbc     _tx+1
        sta     _ddx+1
        sta     cx
        bpl     @xp
        inx
        sec
        lda     #0
        sbc     xa
        sta     xa
        lda     #0
        sbc     cx
        sta     cx
@xp:    lda     _th_y,y
        sta     _ty
        lda     _th_y+1,y
        sta     _ty+1
        sec
        lda     _um_py
        sbc     _ty
        sta     _ddy
        sta     xb
        lda     _um_py+1
        sbc     _ty+1
        sta     _ddy+1
        sta     cy
        bpl     @yp
        inx
        inx
        sec
        lda     #0
        sbc     xb
        sta     xb
        lda     #0
        sbc     cy
        sta     cy
@yp:    lda     xa              ; longer side first
        cmp     xb
        lda     cx
        sbc     cy
        bcs     @xl
        ldy     xa              ; swap: |ddy| is longer
        lda     xb
        sta     xa
        sty     xb
        ldy     cx
        lda     cy
        sta     cx
        sty     cy
        lda     octy,x
        bra     @o
@xl:    lda     octx,x
@o:     sta     _oct
        lda     cy              ; longer < 2 * shorter: a diagonal
        sta     err
        lda     xb
        asl     a
        rol     err
        cmp     xa
        lda     err
        sbc     cx
        bcc     @d
        lda     octd,x
        sta     _oct
@d:     lsr     cy
        ror     xb
        lsr     cy
        ror     xb
        clc
        lda     xa
        adc     xb
        sta     _dist
        lda     cx
        adc     cy
        sta     _dist+1
        rts
        .rodata
octx:   .byte   0, 4, 0, 4
octy:   .byte   2, 2, 6, 6
octd:   .byte   1, 3, 7, 5
        .code

; void put (void) - write tx, ty, tz back to thing i.
_put:   ldx     _i
        lda     _tz
        sta     _th_z,x
        txa
        asl     a
        tay
        lda     _tx
        sta     _th_x,y
        lda     _tx+1
        sta     _th_x+1,y
        lda     _ty
        sta     _th_y,y
        lda     _ty+1
        sta     _th_y+1,y
        rts

; unsigned char __fastcall__ within (unsigned char thing) - is the thing less
; than range from nx and ny on both axes?
_within:
        asl     a
        tay
        sec
        lda     _th_x,y
        sbc     _nx
        tax
        lda     _th_x+1,y
        sbc     _nx+1
        jsr     @one
        bcs     @no
        lda     _th_y,y
        sbc     _ny             ; carry is clear: off by one, no matter
        tax
        lda     _th_y+1,y
        sbc     _ny+1
        jsr     @one
        bcs     @no
        lda     #1
        ldx     #0
        rts
@no:    lda     #0
        tax
        rts
@one:   beq     @pos            ; |A:X| < range?
        inc     a
        bne     @out
        txa                     ; -256..-1
        eor     #$FF
        cmp     _range
        rts
@pos:   cpx     _range
        rts
@out:   sec
        rts

; int __fastcall__ mulq (int b) - (ma * b) >> 8, signed, on Suzy.
_mulq:  stz     err
        cpx     #$80
        bcc     @bp
        dec     err
        eor     #$FF            ; negate A:X
        clc
        adc     #1
        pha
        txa
        eor     #$FF
        adc     #0
        tax
        pla
@bp:    sta     MATHD
        stx     MATHC
        lda     _ma+1
        bpl     @ap
        lda     err
        eor     #$FF
        sta     err
        sec
        lda     #0
        sbc     _ma
        sta     MATHB
        lda     #0
        sbc     _ma+1
        bra     @go
@ap:    ldx     _ma
        stx     MATHB
@go:    sta     MATHA           ; 44 ticks to multiply
        nop
        nop
        nop
        nop
        nop
        lda     MATHG
        ldx     MATHF
        bit     err
        bpl     @r
        eor     #$FF
        clc
        adc     #1
        pha
        txa
        eor     #$FF
        adc     #0
        tax
        pla
@r:     rts

; unsigned char cell (void) - the map byte at nx, ny.
_cell:  lda     _ny+1
        jsr     row
        lda     _ny+1
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        ora     _nx+1
        clc
        adc     #<_um_map
        sta     mp
        bcc     @1
        inc     mp+1
@1:     lda     (mp)
        ldx     #0
        rts
