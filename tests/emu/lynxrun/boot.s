; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
;
; Boot ROM for lynxrun, in place of the copyrighted one of the console. It does
; not decrypt anything: it skips the encrypted first-stage loader of a lynxcc
; cart (52 bytes) and does the same work, which is listed in
; runtime/lynx/bootldr.s. Only carts with that loader boot.

        .setcpu "65SC02"

SECOND          = $FB68                 ; Where the second loader runs
SECOND_SIZE     = 151
FIRST_SIZE      = 52

SUZYBUSEN       = $FC90
RCART0          = $FCB2
INTVEC          = $FFFE
SYSCTL1         = $FD87
IODIR           = $FD8A
IODAT           = $FD8B
SERCTL          = $FD8C
PALETTE         = $FDA0
MAPCTL          = $FFF9

        .code
reset:  sei
        cld
        ldx     #$FF
        txs
        stz     MAPCTL
        lda     #1
        sta     SUZYBUSEN

        ldy     #31                     ; Black palette
        lda     #0
@pal:   sta     PALETTE,y
        dey
        bpl     @pal

        lda     #$1A                    ; Cart address and AUDIN are outputs
        sta     IODIR
        lda     #$08                    ; Cart power on, address data 0
        sta     $1A
        sta     IODAT
        ldx     #8                      ; Shift in block 0
@shift: lda     #3
        sta     SYSCTL1
        dec     a
        sta     SYSCTL1
        dex
        bne     @shift

        lda     #4                      ; ComLynx is open collector
        sta     SERCTL

        ldx     #FIRST_SIZE
@skip:  lda     RCART0
        dex
        bne     @skip
        ldy     #SECOND_SIZE            ; X is 0
@load:  lda     RCART0
        sta     SECOND,x
        inx
        dey
        bne     @load
        jmp     SECOND

irq:    rti

        .segment "VECTORS"
        .addr   irq, reset, irq
