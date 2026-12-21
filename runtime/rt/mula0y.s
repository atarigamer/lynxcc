;
; lynxcc runtime: A * Y into AX, A and Y unsigned bytes.
;
; The compiler calls this for "x * c" with a byte x and an 8-bit c, as in
; arr[i] with an element size that is not a power of two, instead of pushing
; x and calling tosmula0 (OptMulByte, design/LYNX_LLVMMOS_GAP_DESIGN.md
; section 18, S1). Same loop and result as tosmula0 in mul8.s, without the C
; stack traffic. Y is 0 on return; ptr1 and ptr4 are changed.
;

        .export         mula0y
        .import         mul8x8
        .importzp       ptr1, ptr4

mula0y: sty     ptr4            ; Right operand
        sta     ptr1            ; Left operand
        lda     #0
        ldy     #8              ; Number of bits
        jmp     mul8x8
