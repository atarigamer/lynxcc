; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
; chain.s - cart files and program switching.
;
; void __fastcall__ cart_open (unsigned char file);
; void __fastcall__ cart_read (void* dest, unsigned len);
; void __fastcall__ cart_exec (unsigned char file);
;
; The reader lives in the resident page above the level arena, so that
; cart_exec can load one program over the other. cart_open copies it there the
; first time it is used after a program start.

        .include "lynx/lynx.inc"
        .include "lynx/extzp.inc"
        .import popax
        .import __CHAIN_LOAD__, __CHAIN_RUN__, __CHAIN_SIZE__
        .export _cart_open, _cart_read, _cart_exec, _cart_init, block

DIR     = $CB

        .code
_cart_init:
        ldx     #<__CHAIN_SIZE__
@l:     lda     __CHAIN_LOAD__-1,x
        sta     __CHAIN_RUN__-1,x
        dex
        bne     @l
        rts

_cart_read:
        sta     _FileFileLen
        stx     _FileFileLen+1
        jsr     popax
        sta     _FileDestPtr
        stx     _FileDestPtr+1
        jmp     rdlen

        .segment "CHAIN"

_cart_exec:
        sei
        jsr     _cart_open
        lda     _FileDestAddr
        sta     _FileDestPtr
        lda     _FileDestAddr+1
        sta     _FileDestPtr+1
        jsr     rdlen
        jmp     (_FileDestAddr)

_cart_open:                             ; file A
        asl     a
        asl     a
        asl     a
        pha
        stz     _FileCurrBlock          ; the directory is in block 0
        jsr     block
        ldx     #DIR
        ldy     #0
        jsr     skip
        plx
        ldy     #0
        jsr     skip
        ldy     #0
@e:     jsr     byte
        sta     _FileEntry,y
        iny
        cpy     #8
        bne     @e
        lda     _FileStartBlock
        sta     _FileCurrBlock
        jsr     block
        ldx     _FileBlockOffset
        ldy     _FileBlockOffset+1
skip:   txa                             ; skip Y:X bytes
        bne     @1
        tya
        beq     done
        dey
@1:     dex
        jsr     byte
        bra     skip

rdlen:  lda     _FileFileLen
        bne     @1
        lda     _FileFileLen+1
        beq     done
        dec     _FileFileLen+1
@1:     dec     _FileFileLen
        jsr     byte
        sta     (_FileDestPtr)
        inc     _FileDestPtr
        bne     rdlen
        inc     _FileDestPtr+1
        bra     rdlen

byte:   lda     RCART0
        inc     _FileBlockByte
        bne     done
        inc     _FileBlockByte+1
        bne     done
block:  pha                             ; go to _FileCurrBlock; keeps A, X, Y
        phx
        phy
        lda     __iodat
        and     #$FC
        tay
        ora     #2
        tax
        lda     _FileCurrBlock
        inc     _FileCurrBlock
        sec
        bra     @2
@0:     bcc     @1
        stx     IODAT
        clc
@1:     inx
        stx     SYSCTL1
        dex
@2:     stx     SYSCTL1
        rol     a
        sty     IODAT
        bne     @0
        lda     __iodat
        sta     IODAT
        stz     _FileBlockByte
        lda     #$FC                    ; 1024-byte blocks
        sta     _FileBlockByte+1
        ply
        plx
        pla
done:   rts
