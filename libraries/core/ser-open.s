;
; Karri Kaksonen, 17.09.2009
;
; Extracted and adapted from the lynx-comlynx ComLynx serial driver
; (libsrc/lynx/ser/lynx-comlynx.s) that Karri Kaksonen wrote for cc65 in 2009.
; This is original cc65 work and stays under the cc65 package license in the
; root LICENSE file, not the SDK's MPL-2.0. See doc/licenses.html.

;
; unsigned char __fastcall__ ser_open (const struct ser_params* params);
; /* Set the port parameters and enable interrupts. */
;
; (design/LYNX_JOY_SER_DESIGN.md section 3.1.)
;
; The Lynx has only two correct serial data formats:
; 8 bits, parity mark, 1 stop bit
; 8 bits, parity space, 1 stop bit
;
; It also has two wrong formats;
; 8 bits, even parity, 1 stop bit
; 8 bits, odd parity, 1 stop bit
;
; Unfortunately the parity bit includes itself in the calculation making
; parity not compatible with the rest of the world.
;
; We can only specify a few baud rates.
; Lynx has two non-standard speeds 31250 and 62500 which are
; frequently used in games.
;
; The receiver will always read the parity and report parity errors.
;

        .include "lynx/lynx.inc"
        .include        "zeropage.inc"
        .include        "ser.inc"

        .export         _ser_open
        .import         ser_rxin, ser_rxout, ser_txin, ser_txout
        .import         ser_ctl, ser_stat, ser_txdone

_ser_open:
        php
        sei                             ; Don't race the IRQ handler
        jsr     open
        plp
        rts

open:   sta     ptr1
        stx     ptr1+1                  ; Save pointer to params

        stz     ser_rxin
        stz     ser_rxout
        stz     ser_txin
        stz     ser_txout
        stz     ser_txdone              ; A transmission may be in progress

        stz     ser_stat                ; Errors are collected per open

; Baud rate = 1 MHz / prescaler / (backup + 1) / 8

        ldy     #SER_PARAMS::BAUDRATE
        lda     (ptr1),y
        ldx     #BAUDCOUNT-1
@L0:    cmp     baudcode,x
        beq     setbaudrate
        dex
        bpl     @L0

        lda     #<SER_ERR_BAUD_UNAVAIL
        ldx     #>SER_ERR_BAUD_UNAVAIL
        rts

setbaudrate:
        lda     baudctl,x
        sta     TIM4CTLA
        lda     baudbackup,x
        sta     TIM4BKUP

        ldx     #TxOpenColl|ParEven
        stx     ser_ctl
        ldy     #SER_PARAMS::DATABITS   ; Databits
        lda     (ptr1),y
        cmp     #SER_BITS_8
        bne     invparameter
        ldy     #SER_PARAMS::STOPBITS   ; Stopbits
        lda     (ptr1),y
        cmp     #SER_STOP_1
        bne     invparameter
        ldy     #SER_PARAMS::PARITY     ; Parity
        lda     (ptr1),y
        cmp     #SER_PAR_NONE
        beq     invparameter
        cmp     #SER_PAR_MARK
        beq     checkhs
        cmp     #SER_PAR_SPACE
        bne     @L0
        ldx     #TxOpenColl
        stx     ser_ctl
        bra     checkhs
@L0:
        ldx     #TxParEnable|TxOpenColl|ParEven
        stx     ser_ctl
        cmp     #SER_PAR_EVEN
        beq     checkhs
        ldx     #TxParEnable|TxOpenColl
        stx     ser_ctl
checkhs:
        ldx     ser_ctl
        stx     SERCTL
        ldy     #SER_PARAMS::HANDSHAKE  ; Handshake
        lda     (ptr1),y
        cmp     #SER_HS_NONE
        bne     invparameter
        lda     SERDAT
        lda     #SERIAL_INTERRUPT       ; Interrupts are off now, so drop one
        sta     INTRST                  ; that belongs to the time before
        lda     ser_ctl
        ora     #RxIntEnable|ResetErr
        sta     SERCTL
        lda     #<SER_ERR_OK
        ldx     #>SER_ERR_OK
        rts
invparameter:
        lda     #<SER_ERR_INIT_FAILED
        ldx     #>SER_ERR_INIT_FAILED
        rts

;------------------------------------------------------------------------------
; Settings of timer 4 for the baud rates. The control byte is reload + count
; plus the prescaler: 0 = 1 us, 1 = 2 us, 2 = 4 us, 3 = 8 us.

        .rodata

baudcode:       .byte   SER_BAUD_62500, SER_BAUD_31250, SER_BAUD_9600
                .byte   SER_BAUD_7200, SER_BAUD_4800, SER_BAUD_3600
                .byte   SER_BAUD_2400, SER_BAUD_1800, SER_BAUD_1200
                .byte   SER_BAUD_600, SER_BAUD_300, SER_BAUD_150
                .byte   SER_BAUD_134_5, SER_BAUD_110, SER_BAUD_75
BAUDCOUNT       = * - baudcode
baudctl:        .byte   $18, $18, $18, $18, $18, $18, $18, $18, $18, $18
                .byte   $19, $1A, $1A, $1B, $1B
baudbackup:     .byte   1, 3, 12, 16, 25, 34, 51, 68, 103, 207
                .byte   207, 207, 231, 141, 207
