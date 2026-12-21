;
; lynxcc runtime: AX * Y into AX (low 16 bits), Y an unsigned byte.
;
; The compiler calls this for "x * c" with an int x and an 8-bit c instead
; of pushing x and calling tosmula0 (OptMulByte,
; design/LYNX_LLVMMOS_GAP_DESIGN.md section 18, S1). Same loops and result
; as tosmula0 in mul8.s, without the C stack traffic. Y is 0 on return;
; ptr1 and ptr4 are changed.
;

        .export         mulaxy
        .import         mul8x16a, mul8x8
        .importzp       ptr1, ptr4

mulaxy: sty     ptr4            ; Right operand (8 bit)
        sta     ptr1            ; Left operand
        stx     ptr1+1
        lda     #0
        ldy     #8              ; Number of bits
        cpx     #0
        bne     @L1
        jmp     mul8x8          ; 8 x 8
@L1:    jmp     mul8x16a        ; 16 x 8
