;
; lynxcc runtime: zero page pool for promoted locals
;
; The compiler keeps frequently used auto variables and parameters of a
; function here instead of on the C stack when it can prove their address is
; never taken (cc65 --zp-locals, default 32 bytes, only with -Or). Like the
; register bank the pool is callee saved: a function saves the bytes it uses
; on the C stack and restores them before returning, so interrupt handlers
; and recursion see consistent values. setjmp/longjmp save and restore the
; whole pool. This module is linked only by programs whose code uses it.
;
; See design/LYNX_LLVMMOS_GAP_DESIGN.md (G3).
;

        .include        "zeropage.inc"

        .exportzp       zplocals

; The linker configs put segment ZPLOCALS in the top 32 bytes of the zero
; page ($E0-$FF), apart from ZEROPAGE/EXTZP/APPZP, so programs that use fixed
; addresses below $E0 are not affected.

.segment        "ZPLOCALS": zeropage

zplocals:       .res    zplocalssize
