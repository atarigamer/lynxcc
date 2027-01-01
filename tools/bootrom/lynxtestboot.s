; SPDX-License-Identifier: MPL-2.0
;
; This Source Code Form is subject to the terms of the Mozilla Public License,
; v. 2.0. If a copy of the MPL was not distributed with this file, You can
; obtain one at https://mozilla.org/MPL/2.0/.
;
; Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
;
; Test boot ROM: a stand-in for the boot ROM of the Lynx, for running carts
; built with lynxcc in an emulator. It contains no Atari code.
;
; It does not decrypt anything. It skips the encrypted first loader of the cart
; and does the work of that loader itself (the plain text is in
; runtime/lynx/bootldr.s), so the cart starts through its own second loader and
; its directory. Only carts with the lynxcc loader start, and a cart whose
; encrypted loader is broken starts here but not on a real Lynx.
;
; Documentation: doc/intro.html, section 7.2. Build: make boot-rom

        .setcpu "65SC02"
        .include "lynx/lynx.inc"

SECOND          = $FB68                 ; Where the second loader runs
FIRST_SIZE      = 52                    ; Encrypted first loader
SECOND_SIZE     = 151                   ; Same as in bootldr.s
IODAT_SAVE      = $1A                   ; The second loader reads it (__iodat)

        .code
start:  sei
        cld
        ldx     #$FF
        txs
        stz     MAPCTL                  ; Suzy, Mikey, ROM and vectors visible

        ldy     #31                     ; Black palette
        lda     #0
@pal:   sta     PALETTE,y
        dey
        bpl     @pal

        lda     #4                      ; ComLynx is open collector
        sta     SERCTL

        lda     #$1A                    ; Cart address and AUDIN are outputs
        sta     IODIR
        ldx     #8                      ; Shift in block 0
@shift: lda     #3
        sta     SYSCTL1
        lda     #2
        sta     SYSCTL1
        dex
        bne     @shift
        lda     #$08                    ; Cart power on, address data 0
        sta     IODAT_SAVE
        sta     IODAT

        ldx     #FIRST_SIZE
@skip:  lda     RCART0
        dex
        bne     @skip
        ldx     #0
        ldy     #SECOND_SIZE
@load:  lda     RCART0
        sta     SECOND,x
        inx
        dey
        bne     @load
        jmp     SECOND

        .segment "VECTORS"
        .addr   start, start, start     ; NMI, reset, IRQ
