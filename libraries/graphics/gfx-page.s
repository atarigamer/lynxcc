;
; Karri Kaksonen, 2004
;
; Extracted and adapted from the lynx-160-102-16 TGI driver
; (libsrc/lynx/tgi/lynx-160-102-16.s) that Karri Kaksonen wrote for cc65 in
; 2004. This is original cc65 work and stays under the cc65 package license in
; the root LICENSE file, not the SDK's MPL-2.0. See doc/licenses.html.

;
; Lynx graphics: pages, flipping, double buffering, display depth.
;
; void __fastcall__ gfx_setviewpage (unsigned char page);
; void __fastcall__ gfx_setdrawpage (unsigned char page);
; void gfx_flip (void);
; unsigned char gfx_busy (void);
; void gfx_updatedisplay (void);
; void __fastcall__ gfx_setbpp (unsigned char bpp);
;
; The VBL page-swap handler lives here as an .interruptor, so it enters
; the interrupt chain exactly when a program links this module - i.e.
; when it actually uses pages/double buffering. gfx_init does not
; reference this module (design/LYNX_GFX_DESIGN.md sec. 2.4).
;
; gfx_flip is a 180-degree screen rotation (left-handed mode), not a page
; flip. gfx_busy reports a *pending swap request*, not sprite-engine
; business (pre-existing semantics, kept).
;
; gfx_setbpp selects how Mikey's display DMA interprets the buffer via
; DISPCTL B2: 4 (default) or 2 bits/pixel. 2bpp is a CPU-rendered frame-
; buffer mode: Suzy always renders 4bpp, so sprite/text output scans out
; garbled in 2bpp - caller responsibility, by design unguarded. The mode
; uses a DISPCTL bit outside spec guarantees and is unverified on
; hardware (design/LYNX_GFX_DESIGN.md sec. 2.7).
;
; DISPCTL and SPRSYS are write-only/read-back-differently: all writes go
; through the __viddma/__sprsys shadows first (spec ch. 3.1.3).
;

        .include "lynx/lynx.inc"
        .include        "lynx/extzp.inc"
        .include        "gfx.inc"

        .import         gfx_drawpage

        .export         _gfx_setviewpage
        .export         _gfx_setdrawpage
        .export         _gfx_flip
        .export         _gfx_busy
        .export         _gfx_updatedisplay
        .export         _gfx_setbpp

        .import         irqpend
        .interruptor    gfx_vbl_irq     ; Page-swap VBL handler

.data

; View page address shadow (DISPADR is write-only). Statically page 0,
; matching gfx_init's display reset.

viewpage:       .byte   <GFX_PAGE0_ADDR, >GFX_PAGE0_ADDR

swaprequest:    .byte   0       ; Flag: swap pages at next VBL

.code

;-----------------------------------------------------------------------------
; gfx_setviewpage: Set the visible page (0/1). Calling this in the middle of
; the screen update tears; prefer gfx_updatedisplay for clean swaps.

_gfx_setviewpage:
        cmp     #1
        beq     @L1
        ldy     #<GFX_PAGE0_ADDR
        ldx     #>GFX_PAGE0_ADDR
        bra     @L2
@L1:    ldy     #<GFX_PAGE1_ADDR
        ldx     #>GFX_PAGE1_ADDR
@L2:    php                     ; The VBL interrupt changes viewpage
        sei
        sty     viewpage
        stx     viewpage+1
        bra     dispadr

; Write DISPADR for the current view page, honoring the
; flip state and display depth (a flipped display scans backward from
; the end of the buffer, whose offset depends on bits/pixel).

set_dispadr:
        php
        sei
dispadr:
        ldy     viewpage
        ldx     viewpage+1
        lda     __viddma
        and     #2              ; Flipped?
        beq     @store
        lda     __viddma
        and     #4              ; 4bpp?
        beq     @bpp2
        clc
        tya
        adc     #<GFX_FLIPOFFS_4BPP
        tay
        txa
        adc     #>GFX_FLIPOFFS_4BPP
        tax
        bra     @store
@bpp2:  clc
        tya
        adc     #<GFX_FLIPOFFS_2BPP
        tay
        txa
        adc     #>GFX_FLIPOFFS_2BPP
        tax
@store: sty     DISPADRL        ; $FD94
        stx     DISPADRH        ; $FD95
        plp
        rts

;-----------------------------------------------------------------------------
; gfx_setdrawpage: Set the page (0/1) that sprites are rendered into.

_gfx_setdrawpage:
        cmp     #1
        beq     @L1
        lda     #<GFX_PAGE0_ADDR
        ldx     #>GFX_PAGE0_ADDR
        bra     @L2
@L1:    lda     #<GFX_PAGE1_ADDR
        ldx     #>GFX_PAGE1_ADDR
@L2:    sta     gfx_drawpage
        stx     gfx_drawpage+1
        rts

;-----------------------------------------------------------------------------
; gfx_flip: Rotate the display 180 degrees (left-handed mode). Toggles the
; sprite coordinate flip and the display DMA direction, then re-issues the
; view page address.

_gfx_flip:
        lda     __sprsys
        eor     #8
        sta     __sprsys
        sta     SPRSYS
        lda     __viddma
        eor     #2
        sta     __viddma
        sta     DISPCTL
        bra     set_dispadr

;-----------------------------------------------------------------------------
; gfx_setbpp: Select the display depth, 4 (default) or 2 bits/pixel.

_gfx_setbpp:
        cmp     #2
        beq     @L1
        lda     __viddma        ; 4bpp: set DISPCTL B2
        ora     #$04
        bra     @L2
@L1:    lda     __viddma        ; 2bpp: clear DISPCTL B2
        and     #$FB
@L2:    sta     __viddma
        sta     DISPCTL
        bra     set_dispadr     ; Re-issue DISPADR (flip offset depends on bpp)

;-----------------------------------------------------------------------------
; gfx_busy: Return the pending-swap flag.

_gfx_busy:
        lda     swaprequest
        ldx     #0
        rts

;-----------------------------------------------------------------------------
; gfx_updatedisplay: Request a draw/view page swap at the next VBL.

_gfx_updatedisplay:
        lda     #1
        sta     swaprequest
        rts

;-----------------------------------------------------------------------------
; VBL interruptor: perform a pending page swap. Linked (via the interruptor
; table) only when this module is.

gfx_vbl_irq:
        lda     irqpend         ; Interrupts latched by IRQStub; Poll all pending interrupts
        and     #VBL_INTERRUPT
        beq     @L0             ; Exit if not a VBL interrupt

        lda     swaprequest
        beq     @L0
        stz     swaprequest
        lda     gfx_drawpage+1  ; View the page just drawn, also when
        cmp     #>GFX_PAGE1_ADDR ; gfx_setdrawpage has selected it
        beq     @page1
        lda     #0
        jsr     _gfx_setviewpage
        lda     #1              ; Draw into the other one
        jsr     _gfx_setdrawpage
        bra     @L0
@page1: lda     #1
        jsr     _gfx_setviewpage
        lda     #0
        jsr     _gfx_setdrawpage
@L0:    clc                     ; Never claim the interrupt
        rts
