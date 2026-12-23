; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; umbra.s - the Umbra engine core: ray setup, sector caster, strip and
; billboard emitters. Source of truth: design/LYNX_UMBRA_ENGINE_DESIGN.md.
;
; A frame is built as one back-to-front chain of Suzy sprites. Each of the 80
; rays walks the map front to back and drops scaled one-texel-wide strips into
; 32 depth buckets; billboards join the same buckets; um_link splices the
; buckets into a single chain, far to near. Nothing is clipped in software:
; nearer strips paint over farther ones, which gives per-column occlusion of
; billboards by walls, ledges, lifts and doors for free.

        .include "lynx/lynx.inc"

        .export _um_sin, _um_cos
        .export _um_init, _um_detail, _um_rays, _um_cast, _um_sprite, _um_link
        .exportzp _um_px, _um_py, _um_dirx, _um_diry, _um_eye, _um_hor
        .exportzp _um_tx, _um_ty, _um_tz, _um_tscale, _um_tflags, _um_tframe
        .exportzp _um_glow, _um_sx0, _um_sx1, _um_sidx
        .export _um_map, _um_secf, _um_secc, _um_secff, _um_seccf
        .export _um_seclo, _um_secup, _um_secdk
        .export _um_texlo, _um_texhi, _um_flatlo, _um_flathi
        .ifdef  UM_STREAM
        .export _um_texuse, _um_now
        .import um_miss
        .endif
        .export _um_bgfloor, _um_bgceil, _um_zb, _um_pool, _um_nstrips
        .export _um_chain, _um_tail

NCOL    = 80
VIEW_H  = 84
POOLN   = 240                   ; at most 256
SCBSZ   = 24
NBILL   = 24                    ; billboard slots at the end of the pool
NBKT    = 32
NSEC    = 48                    ; sectors in the table (UM_NSEC in umbra.h)
SKYFLAT = 0                     ; ceiling flat 0 is open sky: never filled

.macro  mul_wait
        nop
        nop
.endmacro

        .zeropage
_um_px:         .res 2          ; camera position, 8.8 cells
_um_py:         .res 2
_um_dirx:       .res 2          ; view direction, signed 8.8
_um_diry:       .res 2
_um_eye:        .res 1          ; eye height, 1/32 cell
_um_hor:        .res 1          ; horizon screen row
_um_glow:       .res 1          ; light levels to subtract (muzzle flash)
_um_tx:         .res 2          ; billboard parameters
_um_ty:         .res 2
_um_tz:         .res 1
_um_tscale:     .res 1
_um_tflags:     .res 1
_um_tframe:     .res 2
_um_sx0:        .res 1          ; billboard screen extent (after um_sprite)
_um_sx1:        .res 1
_um_sidx:       .res 1          ; its distance, 1/8 cell

mp:     .res 2                  ; map row pointer (low byte fixed)
cur:    .res 1                  ; sector the ray is in
new:    .res 1
cell:   .res 1
sx:     .res 2                  ; distance to next x / y grid line
sy:     .res 2
dx:     .res 2                  ; distance between x / y grid lines
dy:     .res 2
dist:   .res 2
side:   .res 1
col:    .res 1
sgn:    .res 1
fxu:    .res 1
fyu:    .res 1
vs:     .res 2                  ; 8.8 pixels per texel at dist
idx:    .res 1
bkt:    .res 1
pp:     .res 4                  ; pen bytes for texture values 0-7
yl:     .res 1
yh:     .res 1
wt:     .res 1                  ; open window in this column
wb:     .res 1
scb:    .res 2
dp:     .res 2
cp:     .res 2
tp:     .res 2
f0:     .res 1
c0:     .res 1
htop:   .res 1
hbot:   .res 1
rows:   .res 1
rp:     .res 1
unit:   .res 1                  ; height units per texture: 32, or 64 on tall faces
vsz:    .res 2                  ; pixels per texel of the current strip
yal:    .res 1                  ; upper and lower screen line of a face
yah:    .res 1
ybl:    .res 1
ybh:    .res 1
light:  .res 1                  ; light level of the sector at this distance
hx:     .res 1
u:      .res 1
t0:     .res 2
t1:     .res 2
t2:     .res 2
neg:    .res 1

        .bss
_um_map:        .res 1024
; sector table, one byte array per field
_um_secf:       .res NSEC         ; floor height
_um_secc:       .res NSEC         ; ceiling height
_um_secff:      .res NSEC         ; floor flat
_um_seccf:      .res NSEC         ; ceiling flat
_um_seclo:      .res NSEC         ; texture on risers into this sector
_um_secup:      .res NSEC         ; texture on drops into this sector
_um_secdk:      .res NSEC         ; darkness 0-7
_um_texlo:      .res 16         ; texture directory
_um_texhi:      .res 16
_um_flatlo:     .res 8
_um_flathi:     .res 8
_um_bgfloor:    .res 1          ; flats the backdrop already shows
_um_bgceil:     .res 1
_um_zb:         .res NCOL       ; distance of the closing wall, 1/8 cell
_um_chain:      .res 2          ; last backdrop SCB (in), first strip follows
_um_tail:       .res 2          ; first overlay SCB
_um_nstrips:    .res 1
        .ifdef  UM_STREAM
_um_now:        .res 1          ; number of this frame
_um_texuse:     .res 16         ; frame in which each texture was last drawn
        .endif

r_axl:  .res NCOL               ; per-column ray cache: |dir|, step
r_axh:  .res NCOL
r_ayl:  .res NCOL
r_ayh:  .res NCOL
r_dxl:  .res NCOL
r_dxh:  .res NCOL
r_dyl:  .res NCOL
r_dyh:  .res NCOL
r_sgn:  .res NCOL               ; bit 7: x negative, bit 6: y negative
headl:  .res NBKT
headh:  .res NBKT
taill:  .res NBKT
tailh:  .res NBKT
; A program may place the pool in a segment of its own (assemble with
; -D UM_POOLSEG): between frames its 6 KB are free for other uses, as long as
; um_init and um_detail run again before the next um_cast.
        .ifdef  UM_POOLSEG
        .segment "POOL"
        .endif
_um_pool:       .res POOLN * SCBSZ + 1

        .rodata
; T[m] = 107/32 * 256 * 64 / m : 8.8 pixels per texel at distance m/64 cells
tlo:    .repeat 256, i
        .if i < 14
        .byte   $FF
        .else
        .byte   <(54784 / i)
        .endif
        .endrepeat
thi:    .repeat 256, i
        .if i < 14
        .byte   $0F
        .else
        .byte   >(54784 / i)
        .endif
        .endrepeat
; 65536 / |dir|, clamped to $7FFF
rcl:    .repeat 330, i
        .if i < 3
        .byte   $FF
        .else
        .byte   <(65536 / i)
        .endif
        .endrepeat
rch:    .repeat 330, i
        .if i < 3
        .byte   $7F
        .else
        .byte   >(65536 / i)
        .endif
        .endrepeat
; distance in 1/8 cells -> depth bucket: i below 16, then by i / 4
bkts:   .repeat 64, i
        .if i < 12
        .byte   12 + i
        .elseif i < 28
        .byte   24 + (i - 12) / 3
        .else
        .byte   30
        .endif
        .endrepeat
; first quarter of a sine wave, 8.8 without the final 1.0
quart:  .byte   0,6,13,19,25,31,38,44,50,56,62,68,74,80,86,92
        .byte   98,104,109,115,121,126,132,137,142,147,152,157,162,167,172,177
        .byte   181,185,190,194,198,202,206,209,213,216,220,223,226,229,231,234
        .byte   237,239,241,243,245,247,248,250,251,252,253,254,255,255,255,255
        .include "shade.inc"

        .code

;-----------------------------------------------------------------------------
; void um_init (void) - preset the SCB fields the emitters never rewrite.

_um_init:
        stz     _um_glow
        lda     #<_um_pool
        sta     scb
        lda     #>_um_pool
        sta     scb+1
        ldx     #<POOLN
@l:     ldy     #SCBSZ-1
@c:     lda     proto,y
        sta     (scb),y
        dey
        bpl     @c
        clc
        lda     scb
        adc     #SCBSZ
        sta     scb
        bcc     @n
        inc     scb+1
@n:     dex
        bne     @l
        rts

; void __fastcall__ um_detail (unsigned char low) - 80 columns of 2 pixels, or
; 40 of 4. Call after um_init, between frames.
_um_detail:
        tax
        beq     @hi
        ldx     #$04
        lda     #$89            ; bit #imm: skips the branch offset
        bra     @set
@hi:    ldx     #$02
        lda     #$80            ; bra
@set:   sta     lowdet
        lda     #<_um_pool
        sta     scb
        lda     #>_um_pool
        sta     scb+1
        ldy     #<POOLN
@l:     phy
        ldy     #12
        txa
        sta     (scb),y
        clc
        lda     scb
        adc     #SCBSZ
        sta     scb
        bcc     @n
        inc     scb+1
@n:     ply
        dey
        bne     @l
        rts
        .assert POOLN <= 256, error, "um_init and um_detail count slots in a byte"
proto:  .byte   $C1, $90, $20   ; 4bpp BACKNONCOLL, LITERAL|REHV, no collide
        .word   0, 0, 0, 0, $0200, 0
        .byte   $01,$23,$45,$67,$89,$AB,$CD,$EF, 0

;-----------------------------------------------------------------------------
; void um_rays (void) - rebuild the per-column ray cache from um_dirx/um_diry.
; ray(col) = dir + plane * camera_x, plane = 3/4 of the right-hand normal.

.macro  absw    v               ; |v| into t2, carry clear if v was negative
        .local  @p, @d
        lda     v+1
        bpl     @p
        sec
        lda     #0
        sbc     v
        sta     t2
        lda     #0
        sbc     v+1
        sta     t2+1
        clc
        bra     @d
@p:     sta     t2+1
        lda     v
        sta     t2
        sec
@d:
.endmacro

        .bss
accx:   .res 3
accy:   .res 3
stx_:   .res 3
sty_:   .res 3
        .code

; in: t0 = plane component; out: X/Y-indexed step (24 bit) in t1,t2(lo)
planestep:
        absw    t0
        php
        lda     #<1638          ; 2/80 in 1.16
        sta     MATHD
        lda     #>1638
        sta     MATHC
        lda     t2
        sta     MATHB
        lda     t2+1
        sta     MATHA
        mul_wait
        plp
        lda     #0
        bcs     @pos
        sec                     ; negate the 24-bit result (bits 8..31)
        lda     #0
        sbc     MATHG
        sta     t1
        lda     #0
        sbc     MATHF
        sta     t1+1
        lda     #0
        sbc     MATHE
        sta     t2
        rts
@pos:   lda     MATHG
        sta     t1
        lda     MATHF
        sta     t1+1
        lda     MATHE
        sta     t2
        rts

; t0 = 3/4 * t0, signed
threeq: lda     t0+1
        cmp     #$80
        ror     a
        sta     t1+1
        lda     t0
        ror     a
        sta     t1              ; t1 = v/2
        lda     t1+1
        cmp     #$80
        ror     a
        tax
        lda     t1
        ror     a               ; X:A = v/4
        clc
        adc     t1
        sta     t0
        txa
        adc     t1+1
        sta     t0+1
        rts

.macro  setup   dirv, acc, stp  ; acc = dir - plane(t0), stp = step
        lda     #0
        sta     acc
        sec
        lda     dirv
        sbc     t0
        sta     acc+1
        lda     dirv+1
        sbc     t0+1
        sta     acc+2
        jsr     planestep
        lda     t1
        sta     stp
        lda     t1+1
        sta     stp+1
        lda     t2
        sta     stp+2
.endmacro

.macro  onecomp acc, stp, al, ah, dl, dh, bitv
        .local  @neg, @store, @hi, @done
        lda     acc+2
        bmi     @neg
        sta     t0+1
        lda     acc+1
        bra     @store
@neg:   lda     sgn
        ora     #bitv
        sta     sgn
        sec
        lda     #0
        sbc     acc+1
        tay
        lda     #0
        sbc     acc+2
        sta     t0+1
        tya
@store: sta     al,x
        tay
        lda     t0+1
        sta     ah,x
        bne     @hi
        lda     rcl,y
        sta     dl,x
        lda     rch,y
        sta     dh,x
        bra     @done
@hi:    lda     rcl+256,y
        sta     dl,x
        lda     rch+256,y
        sta     dh,x
@done:  clc
        lda     acc
        adc     stp
        sta     acc
        lda     acc+1
        adc     stp+1
        sta     acc+1
        lda     acc+2
        adc     stp+2
        sta     acc+2
.endmacro

_um_rays:
        sec                     ; plane x = -3/4 dir y
        lda     #0
        sbc     _um_diry
        sta     t0
        lda     #0
        sbc     _um_diry+1
        sta     t0+1
        jsr     threeq
        setup   _um_dirx, accx, stx_
        lda     _um_dirx        ; plane y = 3/4 dir x
        sta     t0
        lda     _um_dirx+1
        sta     t0+1
        jsr     threeq
        setup   _um_diry, accy, sty_
        ldx     #0
@l:     stz     sgn
        onecomp accx, stx_, r_axl, r_axh, r_dxl, r_dxh, $80
        onecomp accy, sty_, r_ayl, r_ayh, r_dyl, r_dyh, $40
        lda     sgn
        sta     r_sgn,x
        inx
        cpx     #NCOL
        beq     @x
        jmp     @l
@x:     rts

;-----------------------------------------------------------------------------
; void um_cast (void) - cast all columns into the depth buckets.

_um_cast:
        ldx     #NBKT-1
@clr:   stz     headh,x
        dex
        bpl     @clr
        lda     #<_um_pool
        sta     scb
        lda     #>_um_pool
        sta     scb+1
        stz     _um_nstrips
        .ifdef  UM_STREAM
        inc     _um_now
        .endif

        lda     _um_py+1        ; start cell = y * 32 + x
        lsr     a
        lsr     a
        lsr     a
        clc
        adc     #>_um_map
        sta     maphi+1
        lda     _um_py+1
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        ora     _um_px+1
        sta     startc+1
        tay
        lda     #<_um_map
        sta     mp
        lda     maphi+1
        sta     mp+1
        lda     (mp),y
        and     #$3F
        sta     startsec+1
        lda     r_sgn
        jsr     patch
        ldx     #0

colloop:
        stx     col
        lda     r_dxl,x
        sta     dx
        lda     r_dxh,x
        sta     dx+1
        lda     r_dyl,x
        sta     dy
        lda     r_dyh,x
        sta     dy+1
        lda     r_sgn,x
        cmp     sgn
        beq     @same
        jsr     patch
@same:  lda     fxu             ; first grid distances
        sta     MATHD
        lda     dx
        sta     MATHB
        lda     dx+1
        sta     MATHA
startc: ldy     #0              ; patched per frame
maphi:  lda     #0
        sta     mp+1
startsec:
        lda     #0
        sta     cur
        stz     wt
        lda     #VIEW_H
        sta     wb
        lda     MATHG
        sta     sx
        lda     MATHF
        sta     sx+1
        lda     fyu
        sta     MATHD
        lda     dy
        sta     MATHB
        lda     dy+1
        sta     MATHA
        lda     col
        asl     a
        sta     hx
        mul_wait
        lda     MATHG
        sta     sy
        lda     MATHF
        sta     sy+1

; The walk. High bytes are compared as they are stored, so the low bytes are
; only looked at on a tie; ystep is always entered with carry set.

dda:    lda     sx+1
        cmp     sy+1
        beq     tie
        bcs     ystep
xstep:  iny                     ; patched: iny / dey
        lda     (mp),y
        cmp     cur
        bne     evx
addx:   clc
        lda     sx
        adc     dx
        sta     sx
        lda     sx+1
        adc     dx+1
        sta     sx+1
        cmp     sy+1
        bcc     xstep
        bne     ystep
tie:    lda     sx
        cmp     sy
        bcc     xstep
ystep:  tya
ys2:    adc     #31             ; patched: adc #31 / sbc #32
        tay
ys3:    bcc     *+4             ; patched: bcc / bcs
ys4:    inc     mp+1            ; patched: inc / dec
        lda     (mp),y
        cmp     cur
        bne     evy
addy:   clc
        lda     sy
        adc     dy
        sta     sy
        lda     sy+1
        adc     dy+1
        sta     sy+1
        cmp     sx+1
        beq     tie
        bcs     xstep
        sec
        bra     ystep

evx:    sta     new
        sty     cell
        lda     sx
        sta     dist
        lda     sx+1
        sta     dist+1
        stz     side
        jsr     event
        ldy     cell
        bcc     addx
        jmp     nextcol
evy:    sta     new
        sty     cell
        lda     sy
        sta     dist
        lda     sy+1
        sta     dist+1
        lda     #1
        sta     side
        jsr     event
        ldy     cell
        bcc     addy
nextcol:
        ldx     col
        lda     idx
        sta     _um_zb,x
        inx
lowdet: bra     @one            ; patched to a two-byte no-op in low detail
        sta     _um_zb,x
        inx
@one:
        cpx     #NCOL
        beq     @done
        jmp     colloop
@done:  lda     #<(_um_pool + (POOLN-NBILL) * SCBSZ)
        sta     scb             ; billboards have their own slots: strips rely
        lda     #>(_um_pool + (POOLN-NBILL) * SCBSZ)
        sta     scb+1           ; on fields um_init preset in theirs
        rts

; Point the DDA steps the way of sign byte A.
patch:  sta     sgn
        bit     sgn
        bmi     @xn
        lda     #$C8            ; iny
        sta     xstep
        lda     _um_px
        eor     #$FF
        bra     @x
@xn:    lda     #$88            ; dey
        sta     xstep
        lda     _um_px
@x:     sta     fxu
        bvs     @yn
        lda     #$69
        sta     ys2
        lda     #31
        sta     ys2+1
        lda     #$90
        sta     ys3
        lda     #$E6
        sta     ys4
        lda     _um_py
        eor     #$FF
        sta     fyu
        rts
@yn:    lda     #$E9
        sta     ys2
        lda     #32
        sta     ys2+1
        lda     #$B0
        sta     ys3
        lda     #$C6
        sta     ys4
        lda     _um_py
        sta     fyu
        rts

;-----------------------------------------------------------------------------
; calcvs - dist -> vs, idx, bkt. Leaves the base light level in A.

calcvs: lda     dist+1
        bne     @ge1
        ldx     dist
        cpx     #$18
        bcs     @n
        ldx     #$18
@n:     lda     thi,x
        sta     vs+1
        lda     tlo,x
        asl     a
        rol     vs+1
        asl     a
        rol     vs+1
        sta     vs
        lda     dist
        bra     @idx
@ge1:   cmp     #4
        bcs     @ge4
        sta     t0
        lda     dist
        lsr     t0
        ror     a
        lsr     t0
        ror     a
        tax
        lda     tlo,x
        sta     vs
        lda     thi,x
        sta     vs+1
        lda     dist
        bra     @idx
@ge4:   cmp     #16
        bcs     @far
        sta     t0
        lda     dist
        lsr     t0
        ror     a
        lsr     t0
        ror     a
        lsr     t0
        ror     a
        lsr     t0
        ror     a
        tax
        lda     thi,x
        lsr     a
        sta     vs+1
        lda     tlo,x
        ror     a
        lsr     vs+1
        ror     a
        sta     vs
        lda     dist
        bra     @idx
@far:   lda     dist            ; m = dist >> 6
        asl     a
        sta     t0
        lda     dist+1
        rol     a
        asl     t0
        rol     a
        tax
        lda     thi,x
        sta     vs+1
        lda     tlo,x
        lsr     vs+1
        ror     a
        lsr     vs+1
        ror     a
        lsr     vs+1
        ror     a
        lsr     vs+1
        ror     a
        sta     vs
        lda     dist+1
        cmp     #32
        bcc     @fi
        ldx     #255
        bra     @got
@fi:    lda     dist
@idx:   lsr     a
        lsr     a
        lsr     a
        lsr     a
        lsr     a
        sta     idx
        lda     dist+1
        asl     a
        asl     a
        asl     a
        ora     idx
        tax
@got:   stx     idx
        txa
        cmp     #16
        bcs     @cb
        sta     bkt
        bra     @lv
@cb:    lsr     a
        lsr     a
        tax
        lda     bkts,x
        sta     bkt
        lda     idx
@lv:    sec                     ; light level: (distance - 4) / 8, 0 to 12
        sbc     #4
        bcc     @l0
        lsr     a
        lsr     a
        lsr     a
        cmp     #12
        bcc     @l1
        lda     #12
@l1:    rts
@l0:    lda     #0
        rts

;-----------------------------------------------------------------------------
; int __fastcall__ um_cos (unsigned char angle), um_sin - signed 8.8

_um_cos:
        clc
        adc     #64
_um_sin:
        bit     #$40            ; second and fourth quarter run backwards
        php
        asl     a
        php                     ; carry: lower half of the circle
        lsr     a
        and     #$3F
        plx
        plp
        beq     @fwd
        eor     #$3F
        inc     a
        cmp     #64
        bne     @fwd
        ldy     #0              ; exactly 1.0
        lda     #1
        bra     @sign
@fwd:   tay
        lda     quart,y
        tay
        lda     #0
@sign:  phx                     ; A:Y = value
        plp
        bcs     @minus
        tax
        tya
        rts
@minus: eor     #$FF
        tax
        tya
        eor     #$FF
        clc
        adc     #1
        bne     @r
        inx
@r:     rts

; setpal - light level A (0..) -> pp[], after the muzzle-glow discount.
setpal: sec
        sbc     _um_glow
        bcs     @1
        lda     #0
@1:     tax
        lda     shade0,x
        sta     pp
        lda     shade1,x
        sta     pp+1
        lda     shade2,x
        sta     pp+2
        lda     shade3,x
        sta     pp+3
        rts

; projy - screen row of height A at the current vs, into yh:yl (signed 16); A = yh.
projy:  sec
        sbc     _um_eye
        bcs     @above
        eor     #$FF
        inc     a
        sta     MATHD
        lda     vs
        sta     MATHB
        lda     vs+1
        sta     MATHA
        mul_wait
        clc
        lda     _um_hor
        adc     MATHG
        sta     yl
        lda     #0
        adc     MATHF
        sta     yh
        rts
@above: sta     MATHD
        lda     vs
        sta     MATHB
        lda     vs+1
        sta     MATHA
        mul_wait
        sec
        lda     _um_hor
        sbc     MATHG
        sta     yl
        lda     #0
        sbc     MATHF
        sta     yh
        rts

; clampy - yh:yl clamped to 0..VIEW_H in A.
clampy: lda     yh
        bmi     @z
        bne     @m
        lda     yl
        cmp     #VIEW_H
        bcc     @r
@m:     lda     #VIEW_H
@r:     rts
@z:     lda     #0
        rts

;-----------------------------------------------------------------------------
; event - the ray crosses at dist from sector cur into map byte new.
; Returns carry set when the column is closed.

event:  jsr     calcvs
        ldy     cur
        clc
        adc     _um_secdk,y
        adc     side
        sta     light
        lda     _um_secf,y
        sta     f0
        lda     _um_secc,y
        sta     c0
        ldx     new
        bpl     @open
        jmp     solid

; Each height is projected once: ya/yb hold the upper and lower line of the face.
@open:  lda     _um_secf,x      ; ---- floor
        cmp     f0
        bne     @fdiff
        lda     _um_secff,x
        cmp     _um_secff,y
        beq     @ceil
@fdiff: lda     f0
        jsr     projy
        sta     ybh
        lda     yl
        sta     ybl
; The near floor needs covering when lower ground lies beyond, or when a flat
; other than the backdrop's is involved. Stepping up on the common flat leaves
; it untouched, and then no strip is spent on it.
        ldx     new
        lda     _um_secf,x
        cmp     f0
        bcc     @ffill
        lda     _um_bgfloor
        cmp     _um_secff,x
        bne     @ffill
        ldy     cur
        cmp     _um_secff,y
        beq     @fkeep
@ffill: jsr     fillfloor
        ldx     new
@fkeep: lda     _um_secf,x
        cmp     f0
        bcc     @fdown
        beq     @fdown
        sta     htop
        jsr     projy
        sta     yah
        lda     yl
        sta     yal
        jsr     clampy          ; the riser narrows the window only afterwards
        pha
        lda     f0
        sta     hbot
        ldx     new
        lda     _um_seclo,x
        jsr     strip
        pla
        bra     @fwin
@fdown: lda     ybl
        sta     yl
        lda     ybh
        sta     yh
        jsr     clampy
@fwin:  cmp     wb
        bcs     @ceil
        sta     wb
@ceil:  ldx     new             ; ---- ceiling
        ldy     cur
        lda     _um_secc,x
        cmp     c0
        bne     @cdiff
        lda     _um_seccf,x
        cmp     _um_seccf,y
        beq     @test
@cdiff: lda     c0
        jsr     projy
        sta     yah
        lda     yl
        sta     yal
        ldx     new
        lda     c0
        cmp     _um_secc,x
        bcc     @cfill
        lda     _um_bgceil
        cmp     _um_seccf,x
        bne     @cfill
        ldy     cur
        cmp     _um_seccf,y
        beq     @ckeep
@cfill: jsr     fillceil
        ldx     new
@ckeep: lda     _um_secc,x
        cmp     c0
        bcs     @cup
        sta     hbot
        jsr     projy
        sta     ybh
        lda     yl
        sta     ybl
        jsr     clampy
        pha
        lda     c0
        sta     htop
        ldx     new
        lda     _um_secup,x
        jsr     strip
        pla
        bra     @cwin
@cup:   lda     yal
        sta     yl
        lda     yah
        sta     yh
        jsr     clampy
@cwin:  cmp     wt
        bcc     @test
        sta     wt
@test:  ldx     new
        stx     cur
        lda     _um_secf,x      ; shut door or crusher?
        cmp     _um_secc,x
        bcs     @closed
        lda     wt
        cmp     wb
@closed:
        rts                     ; C = closed

solid:  lda     f0
        sta     hbot
        jsr     projy
        sta     ybh
        lda     yl
        sta     ybl
        lda     c0
        sta     htop
        jsr     projy
        sta     yah
        lda     yl
        sta     yal
        ldy     cur             ; flats first: strip moves ya
        lda     _um_secff,y
        cmp     _um_bgfloor
        beq     @nf
        jsr     fillfloor
        ldy     cur
@nf:    lda     _um_seccf,y
        cmp     _um_bgceil
        beq     @nc
        jsr     fillceil
@nc:    lda     new
        and     #$0F
        jsr     strip
        sec
        rts

; fillfloor - cover everything below cur's floor line (yb) with its flat.
fillfloor:
        lda     f0
        cmp     _um_eye
        bcs     fillx
        lda     ybh
        bne     fillx
        lda     ybl
        cmp     wb
        bcs     fillx
        sta     yl
        stz     yh
        sec
        sbc     _um_hor
        bcc     fillx
        ldy     cur
        ldx     _um_secff,y
        lda     #$90            ; LITERAL|REHV
flatstrip:                      ; A = sprctl1, X = flat
        sta     t2
        lda     yl
        sec
        sbc     _um_hor
        bcs     @1
        eor     #$FF            ; ceiling: rows counted up from the horizon
@1:     stz     t0+1
        asl     a
        rol     t0+1
        adc     _um_flatlo,x
        sta     dp
        lda     t0+1
        adc     _um_flathi,x
        sta     dp+1
        lda     t2
        jsr     emithead
        bcs     fillx
        lda     #0              ; one texel per row, pens as stored
        sta     (scb),y
        iny
        inc     a
        sta     (scb),y
        iny
        lda     #$01
        sta     (scb),y
        iny
        lda     #$23
        sta     (scb),y
        iny
        lda     #$45
        sta     (scb),y
        iny
        lda     #$67
        sta     (scb),y
        jmp     emitnext
fillx:  rts

; fillceil - cover everything above cur's ceiling line (ya) with its flat.
fillceil:
        ldy     cur
        ldx     _um_seccf,y
        beq     fillx           ; SKYFLAT
        lda     c0
        cmp     _um_eye
        bcc     fillx
        lda     yah
        bne     fillx           ; line above the screen: nothing to cover
        lda     yal
        beq     fillx
        cmp     wt
        bcc     fillx
        dec     a               ; first row covered, drawn upwards
        cmp     _um_hor
        bcs     fillx
        sta     yl
        stz     yh
        lda     #$92            ; LITERAL|REHV|DRAWUP
        bra     flatstrip

; texcol - texture A, at the hit point of the current ray -> cp.
; Assembled with -D UM_STREAM, a texture whose um_texhi is 0 is not in memory:
; um_miss (X = texture) then has to provide it, and returns its address in Y
; (low) and A (high). It must keep X, and may use no zero page of the engine.
texcol: tax
        .ifdef  UM_STREAM
        lda     _um_texhi,x
        bne     @in
        jsr     um_miss
        sta     tp+1
        sty     tp
        bra     @go
@in:    sta     tp+1
        lda     _um_now
        sta     _um_texuse,x
        lda     _um_texlo,x
        sta     tp
@go:
        .else
        lda     _um_texlo,x
        sta     tp
        lda     _um_texhi,x
        sta     tp+1
        .endif
        ldx     col
        lda     side
        bne     @ys
        lda     r_ayl,x         ; hit an x line: u runs along y
        sta     MATHD
        lda     r_ayh,x
        sta     MATHC
        lda     dist
        sta     MATHB
        lda     dist+1
        sta     MATHA
        bit     sgn
        mul_wait
        nop
        lda     _um_py
        bvs     @m
@p:     clc
        adc     MATHG
        bra     @u
@m:     sec
        sbc     MATHG
        bra     @u
@ys:    lda     r_axl,x
        sta     MATHD
        lda     r_axh,x
        sta     MATHC
        lda     dist
        sta     MATHB
        lda     dist+1
        sta     MATHA
        bit     sgn
        mul_wait
        nop
        lda     _um_px
        bit     sgn
        bmi     @m
        bra     @p
@u:     lsr     a
        lsr     a
        lsr     a
        tay
        lda     (tp),y          ; column directory: 32 low, 32 high bytes
        sta     cp
        tya
        ora     #32
        tay
        lda     (tp),y
        sta     cp+1
        rts

; strip - textured wall piece(s) from height htop down to hbot, bottom pegged;
; A = texture, ya and yb = the screen lines of htop and hbot.
; A texture is one cell tall; faces of two cells and more use it at double height,
; which halves the sprites they cost. Pieces outside the open window are skipped.
stripx: rts
strip:  ldx     yah             ; quick rejects before any texture work
        bmi     @t
        bne     stripx          ; below the view
        ldx     yal
        cpx     wb              ; hidden by nearer ground already cast
        bcs     stripx
@t:     ldx     ybh
        bmi     stripx          ; above it
        bne     @go
        ldx     ybl
        cpx     wt
        bcc     stripx
        beq     stripx
@go:    jsr     texcol
        lda     light
        jsr     setpal
        lda     vs
        sta     vsz
        lda     vs+1
        sta     vsz+1
        lda     #32
        sta     unit
        sec
        lda     htop
        sbc     hbot
        sta     rows
        cmp     #64
        bcc     @piece
        asl     unit
        asl     vsz
        rol     vsz+1
@piece: lda     yah             ; top line of this piece
        bmi     @vis
        bne     stripx
        lda     yal
        cmp     wb
        bcs     stripx
@vis:   ldx     unit
        dex
        txa
        and     rows
        bne     @1
        lda     unit
@1:     sta     rp
        cmp     rows
        bne     @more
        lda     ybl             ; the last piece: its bottom line is known
        sta     yl
        lda     ybh
        bra     @bot
@more:  sec
        lda     htop
        sbc     rp
        sta     htop
        jsr     projy           ; its bottom line is the next one's top
@bot:   sta     yh
        tax
        bmi     @next
        bne     @show
        lda     yl
        cmp     wt
        bcc     @next           ; ends above the window
        beq     @next
@show:  ldx     yl              ; emit at the top line, keep the bottom line
        lda     yal
        sta     yl
        stx     yal
        ldx     yh
        lda     yah
        sta     yh
        stx     yah
        sec
        lda     unit            ; texture rows to leave out at the top
        sbc     rp
        bit     unit
        bvs     @2
        asl     a
@2:     and     #$FE
        clc
        adc     cp
        sta     dp
        lda     cp+1
        adc     #0
        sta     dp+1
        lda     #$90
        jsr     emit
        bra     @cont
@next:  lda     yl
        sta     yal
        lda     yh
        sta     yah
@cont:  sec
        lda     rows
        sbc     rp
        sta     rows
        bne     @piece
        rts

; emit - one strip SCB: A = sprctl1, dp, yh:yl, vs, pp, hx; into bucket bkt.
emit:   jsr     emithead
        bcs     full
        lda     vsz
        sta     (scb),y
        iny
        lda     vsz+1
        sta     (scb),y
        iny
        lda     pp
        sta     (scb),y
        iny
        lda     pp+1
        sta     (scb),y
        iny
        lda     pp+2
        sta     (scb),y
        iny
        lda     pp+3
        sta     (scb),y
emitnext:
        clc
        lda     scb
        adc     #SCBSZ
        sta     scb
        bcc     @2
        inc     scb+1
@2:     inc     _um_nstrips
full:   rts

; Everything but size and pens. Carry set if the pool is full, else Y = 13.
emithead:
        ldy     #1
        sta     (scb),y
        ldx     bkt
        lda     _um_nstrips
        cmp     #POOLN-NBILL    ; keep the tail of the pool for billboards
        bcs     @full
        ldy     #4
        lda     headh,x
        sta     (scb),y
        bne     @linked
        lda     scb             ; first in this bucket: also its tail
        sta     taill,x
        lda     scb+1
        sta     tailh,x
@linked:
        dey
        lda     headl,x
        sta     (scb),y
        lda     scb
        sta     headl,x
        lda     scb+1
        sta     headh,x
        ldy     #5
        lda     dp
        sta     (scb),y
        iny
        lda     dp+1
        sta     (scb),y
        iny
        lda     hx
        sta     (scb),y
        ldy     #9
        lda     yl
        sta     (scb),y
        iny
        lda     yh
        sta     (scb),y
        ldy     #13
        clc
@full:  rts

;-----------------------------------------------------------------------------
; unsigned char um_sprite (void) - project the billboard in um_t*, append it to
; its bucket. Returns nonzero if it was drawn. Call after um_cast.
;
; Frame: width, height, sprctl0 depth bits, 0, then packed sprite data.
; um_tflags: bit 7 mirror, bits 0-3 darkness, bit 6 fullbright.

; mulacc: t1 += or -= (|t0| * |A:X|) >> 8 with the sign of the product.
; t0 signed 16 bit, factor signed 8.8 in X(lo)/A(hi).
mulacc: stz     neg
        cmp     #0
        bpl     @1
        dec     neg
        sta     t2+1
        stx     t2
        sec
        lda     #0
        sbc     t2
        tax
        lda     #0
        sbc     t2+1
@1:     stx     MATHD
        sta     MATHC
        lda     t0+1
        bpl     @2
        lda     neg
        eor     #$FF
        sta     neg
        sec
        lda     #0
        sbc     t0
        sta     MATHB
        lda     #0
        sbc     t0+1
        bra     @3
@2:     ldx     t0
        stx     MATHB
@3:     sta     MATHA
        mul_wait
        lda     neg
        bmi     @sub
        clc
        lda     t1
        adc     MATHG
        sta     t1
        lda     t1+1
        adc     MATHF
        sta     t1+1
        rts
@sub:   sec
        lda     t1
        sbc     MATHG
        sta     t1
        lda     t1+1
        sbc     MATHF
        sta     t1+1
        rts

        .bss
rdx:    .res 2
rdy:    .res 2
size:   .res 2
half:   .res 1
ph:     .res 2
        .code

reject: lda     #0
        tax
        rts

_um_sprite:
        sec
        lda     _um_tx
        sbc     _um_px
        sta     rdx
        sta     t0
        lda     _um_tx+1
        sbc     _um_px+1
        sta     rdx+1
        sta     t0+1
        sec
        lda     _um_ty
        sbc     _um_py
        sta     rdy
        lda     _um_ty+1
        sbc     _um_py+1
        sta     rdy+1
        stz     t1              ; depth = rdx * dirx + rdy * diry
        stz     t1+1
        ldx     _um_dirx
        lda     _um_dirx+1
        jsr     mulacc
        lda     rdy
        sta     t0
        lda     rdy+1
        sta     t0+1
        ldx     _um_diry
        lda     _um_diry+1
        jsr     mulacc
        lda     t1+1
        bmi     reject
        cmp     #20
        bcs     reject
        sta     dist+1
        lda     t1
        sta     dist
        lda     t1+1
        bne     @ok
        lda     t1
        cmp     #$38
        bcc     reject
@ok:    stz     t1              ; lateral = rdy * dirx - rdx * diry
        stz     t1+1
        ldx     _um_dirx        ; t0 still holds rdy
        lda     _um_dirx+1
        jsr     mulacc
        sec
        lda     #0
        sbc     rdx
        sta     t0
        lda     #0
        sbc     rdx+1
        sta     t0+1
        ldx     _um_diry
        lda     _um_diry+1
        jsr     mulacc
        lda     t1              ; outside the view cone (with a margin)?
        sta     t0
        lda     t1+1
        sta     t0+1
        absw    t0
        php                     ; carry = lateral >= 0
        clc
        lda     dist
        adc     #$C0
        tax
        lda     dist+1
        adc     #0
        cmp     t2+1
        beq     @eq
        bcs     @in
@rej1:  plp
        jmp     reject
@eq:    cpx     t2
        bcc     @rej1
@in:    jsr     calcvs
        sta     half            ; keep the light level
        lda     idx
        sta     _um_sidx

        lda     t2              ; screen offset = lateral * vs >> 11
        sta     MATHD
        lda     t2+1
        sta     MATHC
        lda     vs
        sta     MATHB
        lda     vs+1
        sta     MATHA
        mul_wait
        nop
        nop
        lda     MATHF
        sta     t0+1
        lda     MATHG
        lsr     t0+1
        ror     a
        lsr     t0+1
        ror     a
        lsr     t0+1
        ror     a
        sta     t0
        plp
        bcc     @left
        lda     t0              ; centre column in t1
        adc     #79             ; carry is set
        sta     t1
        lda     t0+1
        adc     #0
        sta     t1+1
        bra     @cen
@left:  sec
        lda     #80
        sbc     t0
        sta     t1
        lda     #0
        sbc     t0+1
        sta     t1+1
@cen:
        lda     _um_tscale      ; texel size = vs * scale / 256
        beq     @unit
        sta     MATHD
        lda     vs
        sta     MATHB
        lda     vs+1
        sta     MATHA
        mul_wait
        nop
        nop
        lda     MATHG
        sta     size
        lda     MATHF
        sta     size+1
        bra     @sz
@unit:  lda     vs
        sta     size
        lda     vs+1
        sta     size+1
@sz:    lda     (_um_tframe)    ; half width in pixels
        sta     MATHD
        lda     size
        sta     MATHB
        lda     size+1
        sta     MATHA
        mul_wait
        nop
        nop
        lda     MATHF
        lsr     a
        bne     @rej2           ; absurdly wide: closer than we ever draw
        lda     MATHG
        ror     a
        ldx     half
        phx
        sta     half
        sec                     ; left edge -> t0
        lda     t1
        sbc     half
        sta     t0
        lda     t1+1
        sbc     #0
        sta     t0+1
        bmi     @l0
        bne     @rej3
        lda     t0
        cmp     #160
        bcs     @rej3
        bra     @l1
@l0:    lda     #0
@l1:    sta     _um_sx0
        clc                     ; right edge -> t2
        lda     t1
        adc     half
        sta     t2
        lda     t1+1
        adc     #0
        sta     t2+1
        bmi     @rej3
        bne     @r0
        lda     t2
        cmp     #160
        bcc     @r1
@r0:    lda     #159
@r1:    sta     _um_sx1

        lda     _um_sx0         ; behind the walls at both edges and middle?
        lsr     a
        tax
        lda     idx
        cmp     _um_zb,x
        bcc     @show
        lda     _um_sx1
        lsr     a
        tax
        lda     idx
        cmp     _um_zb,x
        bcc     @show
        lda     _um_sx0
        clc
        adc     _um_sx1
        ror     a
        lsr     a
        tax
        lda     idx
        cmp     _um_zb,x
        bcc     @show
@rej3:  plx
@rej2:  jmp     reject

@show:  lda     _um_tz          ; feet row, then up by the sprite height
        jsr     projy
        ldy     #1
        lda     (_um_tframe),y
        sta     MATHD
        lda     size
        sta     MATHB
        lda     size+1
        sta     MATHA
        mul_wait
        nop
        sec
        lda     yl
        sbc     MATHG
        sta     yl
        lda     yh
        sbc     MATHF
        sta     yh
        pla                     ; light level
        bit     _um_tflags
        bvc     @lit
        lda     #0
        bra     @bright
@lit:   sta     ph
        lda     _um_tflags
        and     #$0F
        clc
        adc     ph
@bright:
        jsr     setpal

        lda     scb             ; pool exhausted?
        cmp     #<(_um_pool + POOLN * SCBSZ)
        lda     scb+1
        sbc     #>(_um_pool + POOLN * SCBSZ)
        bcc     @room
        jmp     reject
@room:  ldy     #2
        lda     (_um_tframe),y  ; depth bits
        ora     #$04            ; TYPE_NORMAL
        bit     _um_tflags
        bpl     @nf
        ora     #$20            ; HFLIP: hpos is then the right edge
        ldx     t2
        stx     t0
        ldx     t2+1
        stx     t0+1
@nf:    sta     (scb)
        ldy     #1
        lda     #$10            ; PACKED|REHV
        sta     (scb),y
        ldy     #5
        clc
        lda     _um_tframe
        adc     #4
        sta     (scb),y
        iny
        lda     _um_tframe+1
        adc     #0
        sta     (scb),y
        iny
        lda     t0
        sta     (scb),y
        iny
        lda     t0+1
        sta     (scb),y
        iny
        lda     yl
        sta     (scb),y
        iny
        lda     yh
        sta     (scb),y
        iny
        lda     size
        sta     (scb),y
        iny
        lda     size+1
        sta     (scb),y
        iny
        lda     size
        sta     (scb),y
        iny
        lda     size+1
        sta     (scb),y
        ldx     #0
@pal:   iny
        lda     pp,x
        sta     (scb),y
        inx
        cpx     #4
        bne     @pal

        ldx     bkt             ; append at the near end of the bucket
        lda     headh,x
        beq     @first
        lda     taill,x
        sta     dp
        lda     tailh,x
        sta     dp+1
        ldy     #3
        lda     scb
        sta     (dp),y
        sta     taill,x
        iny
        lda     scb+1
        sta     (dp),y
        sta     tailh,x
        bra     @adv
@first: lda     scb
        sta     headl,x
        sta     taill,x
        lda     scb+1
        sta     headh,x
        sta     tailh,x
@adv:   clc
        lda     scb
        adc     #SCBSZ
        sta     scb
        bcc     @2
        inc     scb+1
@2:     lda     #1
        ldx     #0
        rts

;-----------------------------------------------------------------------------
; void um_link (void) - splice um_chain -> buckets far..near -> um_tail.

_um_link:
        lda     _um_chain
        sta     dp
        lda     _um_chain+1
        sta     dp+1
        ldx     #NBKT-1
@l:     lda     headh,x
        beq     @n
        ldy     #4
        sta     (dp),y
        dey
        lda     headl,x
        sta     (dp),y
        lda     taill,x
        sta     dp
        lda     tailh,x
        sta     dp+1
@n:     dex
        bpl     @l
        ldy     #3
        lda     _um_tail
        sta     (dp),y
        iny
        lda     _um_tail+1
        sta     (dp),y
        rts
