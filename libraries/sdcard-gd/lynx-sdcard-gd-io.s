; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
;
; Byte transfer for lynx-sdcard-gd.c. Each byte waits for the ready/busy flag of
; the MCU: before a write the flag must be 0, before a read it must be 1.
;
; void __fastcall__ _sdcard_gd_writebyte (unsigned char byte);
; void __fastcall__ _sdcard_gd_writebytes (const unsigned char* buf, unsigned size);
; unsigned char _sdcard_gd_readbyte (void);
; void __fastcall__ _sdcard_gd_readbytes (unsigned char* buf, unsigned size);

        .export         __sdcard_gd_writebyte, __sdcard_gd_writebytes
        .export         __sdcard_gd_readbyte, __sdcard_gd_readbytes
        .import         popptr1
        .importzp       ptr1, tmp1

        .include        "lynx/lynx.inc"

AUXMASK = $10                           ; in IODAT
FIFO_WR = RCART1
FIFO_RD = RCART0

        .code

__sdcard_gd_writebyte:
        tax
        lda     #AUXMASK
@wait:  bit     IODAT                   ; until the FIFO can accept a byte
        bne     @wait
        stx     FIFO_WR
        rts

__sdcard_gd_readbyte:
        lda     #AUXMASK
@wait:  bit     IODAT                   ; until a byte is in the FIFO
        beq     @wait
        lda     FIFO_RD
        ldx     #0
        rts

__sdcard_gd_writebytes:
        sta     tmp1                    ; bytes after the last full page
        jsr     popptr1                 ; X stays: number of full pages
        ldy     #0
        txa
        beq     @rest
@page:  lda     #AUXMASK
@wait1: bit     IODAT
        bne     @wait1
        lda     (ptr1),y
        sta     FIFO_WR
        iny
        bne     @page
        inc     ptr1+1
        dex
        bne     @page
@rest:  cpy     tmp1
        beq     @done
        lda     #AUXMASK
@wait2: bit     IODAT
        bne     @wait2
        lda     (ptr1),y
        sta     FIFO_WR
        iny
        bra     @rest
@done:  rts

__sdcard_gd_readbytes:
        sta     tmp1                    ; bytes after the last full page
        jsr     popptr1                 ; X stays: number of full pages
        ldy     #0
        txa
        beq     @rest
@page:  lda     #AUXMASK
@wait1: bit     IODAT
        beq     @wait1
        lda     FIFO_RD
        sta     (ptr1),y
        iny
        bne     @page
        inc     ptr1+1
        dex
        bne     @page
@rest:  cpy     tmp1
        beq     @done
        lda     #AUXMASK
@wait2: bit     IODAT
        beq     @wait2
        lda     FIFO_RD
        sta     (ptr1),y
        iny
        bra     @rest
@done:  rts
