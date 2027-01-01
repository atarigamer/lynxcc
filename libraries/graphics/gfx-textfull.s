; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

;
; Lynx graphics: text builder for the full-ASCII proportional fonts.
;
; buildfull is an alternate body for gfx_outtext, reached through gfx_buildptr
; when the program has selected a font with lower-case letters
; (gfx_setfont_arial, _atari, _haiku or one of _bllxxx). Like buildvar (gfx-textvar.s) it
; packs the string into one 1-bpp literal sprite: transparent background,
; foreground in the current pen, each glyph stepped by its own advance. What
; differs:
;
;   - all 96 characters are stored, so a-z are not folded onto A-Z;
;   - the font has gfx_fontheight rows, up to MAXROWS;
;   - a glyph may be up to 16 px wide. Its columns from 8 on are an extra glyph
;     slot, and up to 8 glyphs of a font can have one.
;
; The font is the block at gfx_advtab, which names no font here:
;
;   +0    96 advances, for ASCII 32..127
;   +96    8 table indices of the glyphs wider than 8 px ($FF = unused)
;   +104  96 glyphs of gfx_fontheight bytes, top row first
;         the right-hand part of the wide glyphs, in the order of the list
;
; So the list entry at offset n belongs to glyph slot n.
;
; The strip needs up to 13 rows of 32 bytes, more than text_bitmap holds.
; buildfull has a buffer of its own, which only programs with such a font link.
; See design/LYNX_GFX_FONTFULL_DESIGN.md.
;

        .include        "zeropage.inc"
        .include        "lynx/lynx.inc"

        .import         gfx_drawindex
        .import         gfx_advtab
        .import         gfx_fontheight
        .import         text_sprite
        .import         text_c
        .import         text_bitmap
        .import         draw_and_advance
        .import         str_advance

        .export         buildfull

MAXROWS         = 13            ; Highest font
MAXADV          = 12            ; Widest advance
MAXW            = (20 * MAXADV + 8) / 8 ; Pixel bytes per row, 20 characters

        .assert 20 * MAXADV + 8 < 256, error, "The width of a string must fit a byte"

; Zero page aliases (STRPTR/STRLEN match gfx-text.s).

STRPTR          := ptr3
STRLEN          := tmp4
DST             := ptr1
GP              := ptr2
ADV             := ptr4

.bss

bf_stride:      .res    1       ; Bytes per row: offset byte + pixel bytes
bf_bitpos:      .res    1       ; Running pack position (sum of advances)
bf_bit:         .res    1       ; Position of the glyph part being packed
bf_shift:       .res    1       ; Its bit shift
bf_idx:         .res    1       ; Current character index
bf_t:           .res    1       ; Its table index (ASCII - 32)
bf_lo:          .res    1       ; Shifted glyph row, carry into the next byte
bf_strip:       .res    MAXROWS * (1 + MAXW) + 1

.code

buildfull:
        lda     #$04            ; Normal sprite: pen 0 is transparent
        sta     text_sprite
        lda     gfx_drawindex   ; Pen byte = (0 << 4) | drawindex
        sta     text_c

; The row width, from the total advance (at most 20 * MAXADV). Suzy drops the
; last pixel of a row. The glyphs of the bll fonts can have ink in their last
; column, so there is always at least one pixel more than the advance.

        jsr     str_advance
        clc
        adc     #8
        lsr     a
        lsr     a
        lsr     a
        inc     a               ; The offset byte counts itself
        sta     bf_stride

; Clear the strip: the offset byte, then zeros, for each row; then the
; terminator.

        lda     #<bf_strip
        sta     DST
        lda     #>bf_strip
        sta     DST+1
        ldx     gfx_fontheight
@clear: lda     bf_stride
        sta     (DST)
        tay
        dey
        lda     #0
@zero:  sta     (DST),y
        dey
        bne     @zero
        jsr     next_row
        dex
        bne     @clear
        lda     #0
        sta     (DST)

        lda     gfx_advtab
        sta     ADV
        lda     gfx_advtab+1
        sta     ADV+1

; Pack each character.

        stz     bf_bitpos
        stz     bf_idx
@char:  ldy     bf_idx
        lda     (STRPTR),y
        sec
        sbc     #' '
        sta     bf_t
        ldx     bf_bitpos
        jsr     pack

        ldy     #96             ; In the list of wide glyphs?
@wide:  lda     (ADV),y
        bmi     @step           ; (end of the list)
        cmp     bf_t
        bne     @next
        lda     bf_bitpos       ; Yes: pack its right-hand part as well
        clc
        adc     #8
        tax
        tya                     ; (the list offset is the glyph slot)
        jsr     pack
        bra     @step
@next:  iny
        cpy     #104
        bne     @wide

@step:  ldy     bf_t
        lda     (ADV),y
        clc
        adc     bf_bitpos
        sta     bf_bitpos
        inc     bf_idx
        lda     bf_idx
        cmp     STRLEN
        bne     @char

; Draw the strip from this buffer, then give the sprite back to the other
; builders.

        lda     #<bf_strip
        ldx     #>bf_strip
        jsr     set_data
        jsr     draw_and_advance
        lda     #<text_bitmap
        ldx     #>text_bitmap
set_data:
        sta     text_sprite+5
        stx     text_sprite+6
        rts

;-----------------------------------------------------------------------------
; pack: OR glyph slot A into the strip at bit position X.

pack:   stx     bf_bit

        sta     MATHD           ; GP = ADV + 104 + slot * rows, on Suzy's
        stz     MATHC           ; multiplier (idle: text output is synchronous,
        lda     gfx_fontheight  ; see gfx_gettextwidth)
        sta     MATHB
        stz     MATHA           ; Starts the multiply
@wait:  lda     SPRSYS
        bmi     @wait
        lda     MATHH
        clc
        adc     #104
        sta     GP
        lda     MATHG
        adc     #0
        sta     GP+1
        lda     GP
        clc
        adc     ADV
        sta     GP
        lda     GP+1
        adc     ADV+1
        sta     GP+1

        lda     bf_bit          ; DST = first row + 1 + bit / 8
        and     #7
        sta     bf_shift
        lda     bf_bit
        lsr     a
        lsr     a
        lsr     a
        sec                     ; The 1 skips the offset byte
        adc     #<bf_strip
        sta     DST
        lda     #>bf_strip
        adc     #0
        sta     DST+1

        ldy     #0              ; Y = row
@row:   lda     (GP),y
        beq     @blank
        stz     bf_lo
        ldx     bf_shift
        beq     @put
@shift: lsr     a
        ror     bf_lo
        dex
        bne     @shift
@put:   ora     (DST)
        sta     (DST)
        lda     bf_lo
        beq     @blank
        phy
        ldy     #1
        ora     (DST),y
        sta     (DST),y
        ply
@blank: jsr     next_row
        iny
        cpy     gfx_fontheight
        bne     @row
        rts

;-----------------------------------------------------------------------------
; next_row: DST += stride. Keeps X and Y.

next_row:
        lda     DST
        clc
        adc     bf_stride
        sta     DST
        bcc     @done
        inc     DST+1
@done:  rts
