;
; Karri Kaksonen, 2004
;
; Extracted and adapted from the lynx-160-102-16 TGI driver
; (libsrc/lynx/tgi/lynx-160-102-16.s) that Karri Kaksonen wrote for cc65 in
; 2004. This is original cc65 work and stays under the cc65 package license in
; the root LICENSE file, not the SDK's MPL-2.0. See doc/licenses.html.

;
; Lynx graphics: text builder for the system 8x8 font.
;
; One of the alternate bodies of gfx_outtext (see gfx-text.s). It is a module of
; its own, so that a program that only uses other fonts links neither it nor
; gfx_font (gfx-font.s). See design/LYNX_GFX_FONTLINK_DESIGN.md.
;

        .include        "zeropage.inc"
        .include        "lynx/lynx.inc"

        .import         gfx_drawindex
        .import         gfx_bgindex
        .import         gfx_font
        .import         text_sprite
        .import         text_c
        .import         text_bitmap
        .import         draw_and_advance

        .export         build8x8

        .macpack        generic

; Zero page aliases (STRPTR/STRLEN match gfx-text.s).

STRPTR          := ptr3
FONTOFF         := ptr4
STROFF          := tmp3
STRLEN          := tmp4

.code

;-----------------------------------------------------------------------------
; build8x8: Build the glyph strip for the 8x8 system font. Each glyph is one
; byte-aligned column of an 8-px-wide literal sprite (8 bytes per glyph).
; (Logic unchanged from the original single-font builder.)

build8x8:
        lda     #$04            ; TYPE_NORMAL: pen 0 is transparent. The font
        sta     text_sprite     ; is active-low (ink = pixel value 0).

        lda     gfx_drawindex   ; Pen byte: draw pen (ink, pixel value 0) in
        asl                     ; the high nibble, bgindex (pixel value 1) in
        asl                     ; the low nibble. The default bgindex 0 -> pen 0
        asl                     ; -> transparent background; a non-zero
        asl                     ; gfx_setbgcolor gives an opaque coloured box.
        ora     gfx_bgindex
        sta     text_c

        ldy     STRLEN          ; offset byte = 1 + len + 1 pad byte
        iny
        iny
        sty     STROFF

        ldy     #8-1            ; 8 pixel lines per character
        ldx     #$00
        clc
@L5:    lda     STROFF
        sta     text_bitmap,x   ; row offset byte
        txa
        adc     STROFF
        tax                     ; X = start of the next row
        lda     #$FF            ; trailing pad byte: value-1 px -> pen 0
        sta     text_bitmap-1,x ; (transparent; the engine drops this, not
                                ;  the last real glyph column)
        dey
        bpl     @L5
        stz     text_bitmap,x

        stz     tmp2
        iny                     ;(ldy #$00)
@L6:    lda     (STRPTR),y
        sty     tmp1

        sub     #' '            ; (ch - ' ') * 8
        stz     FONTOFF+1
        asl
        asl
        rol     FONTOFF+1
        asl
        rol     FONTOFF+1
        ;clc                    ; (cleared by rol)
        adc     #<gfx_font
        sta     FONTOFF
        lda     FONTOFF+1
        adc     #>gfx_font
        sta     FONTOFF+1

; And now, copy the 8 bytes of that glyph.

        ldx     tmp2
        inx
        stx     tmp2

; Draw char. from top to bottom, reading char-data from offset 8-1 to offset 0.
        ldy     #8-1
@L7:    lda     (FONTOFF),y     ; *chptr
        sta     text_bitmap,x   ; textbuf[y*(1+len+1)+1+x]

        txa
        adc     STROFF
        tax

        dey
        bpl     @L7

        ; Goto next char.
        ldy     tmp1
        iny
        dec     STRLEN
        bne     @L6

        jmp     draw_and_advance
