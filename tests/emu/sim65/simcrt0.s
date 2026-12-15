; SPDX-License-Identifier: MPL-2.0
;
; Startup + sim65 header for running lynxcc-compiled C on sim65 (test-only,
; not shipped). Replaces the Lynx crt0 (no hardware init, no boot loader);
; every other runtime routine still comes from lib/lynx.lib, so the code under
; test is exactly what a Lynx build links. Paravirt hooks follow upstream
; cc65's sim6502 target. See design/LYNX_LLVMMOS_GAP_DESIGN.md sec. 4.

        .export         _exit, _sim_write
        .export         startup
        .export         __STARTUP__ : absolute = 1
        .export         __EXEHDR__  : absolute = 1
        .import         zerobss, callmain, initlib
        .import         __MAIN_START__, __MAIN_SIZE__, __STACKSIZE__
        .importzp       sp

pvwrite         := $FFF7        ; int __fastcall__ write (int fd, const void* buf, unsigned n)
pvexit          := $FFF9        ; exit code in A

        .segment        "EXEHDR"
        .byte   $73, $69, $6D, $36, $35         ; 'sim65'
        .byte   2                               ; header version
        .byte   1                               ; CPU: 65C02
        .byte   sp                              ; C stack pointer address
        .addr   __MAIN_START__                  ; load address
        .addr   startup                         ; reset address

        .segment        "STARTUP"
startup:
        cld
        ldx     #$FF
        txs
        lda     #<(__MAIN_START__ + __MAIN_SIZE__ + __STACKSIZE__)
        ldx     #>(__MAIN_START__ + __MAIN_SIZE__ + __STACKSIZE__)
        sta     sp
        stx     sp+1
        jsr     zerobss
        jsr     initlib
        jsr     callmain
_exit:  jmp     pvexit                  ; no destructors on the Lynx runtime

_sim_write      := pvwrite
