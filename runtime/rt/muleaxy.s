;
; lynxcc runtime: EAX * Y into EAX (low 32 bits), Y an unsigned byte.
;
; The compiler calls this for "l * c" with a long l and an 8-bit c instead
; of pushing l and calling tosmul0ax/tosumul0ax (OptLongMulByte,
; design/LYNX_LLVMMOS_GAP_DESIGN.md section 18, S2). The low 32 bits of the
; product are the same for a signed or unsigned l. Shift-and-add over the
; set bits of Y only. Changes ptr1, ptr2, tmp1, tmp2, tmp3; Y is kept.
;

        .export         muleaxy
        .importzp       sreg, ptr1, ptr2, tmp1, tmp2, tmp3

muleaxy:
        sty     tmp1            ; Multiplier
        sta     ptr1            ; Multiplicand, bytes 0..3 in ptr1, ptr2
        stx     ptr1+1
        lda     sreg
        sta     ptr2
        lda     sreg+1
        sta     ptr2+1
        stz     tmp2            ; Product, bytes 0..3 in tmp2, tmp3, sreg
        stz     tmp3
        stz     sreg
        stz     sreg+1

@L0:    lsr     tmp1            ; Next bit of the multiplier
        bcc     @L1
        clc                     ; Product += multiplicand
        lda     tmp2
        adc     ptr1
        sta     tmp2
        lda     tmp3
        adc     ptr1+1
        sta     tmp3
        lda     sreg
        adc     ptr2
        sta     sreg
        lda     sreg+1
        adc     ptr2+1
        sta     sreg+1
@L1:    asl     ptr1            ; Multiplicand *= 2
        rol     ptr1+1
        rol     ptr2
        rol     ptr2+1
        lda     tmp1            ; Bits left?
        bne     @L0

        lda     tmp2
        ldx     tmp3
        rts
