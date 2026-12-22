;
; IRQ handling (Lynx version)
;

        .export         initirq, irqpend
        .import         callirq

        .include "lynx/lynx.inc"

; ------------------------------------------------------------------------

.segment        "ONCE"

initirq:
        lda     #<IRQStub
        ldx     #>IRQStub
        sei
        sta     INTVECTL
        stx     INTVECTH
        cli
        rts

; NOTE: there is no doneirq (IRQ-teardown) counterpart.  The runtime runs no
; module destructors on the Lynx (the program never returns to a host), so
; there is nothing to release the IRQ vector for.

; ------------------------------------------------------------------------

; Only the interrupts that were pending on entry are acknowledged. Clearing
; what INTSET says after the handlers ran would lose an interrupt that comes in
; after its handler has looked, such as the vertical blank during the sound
; interrupt. Handlers test irqpend instead of INTSET for the same reason: one
; that sees an interrupt which is not in irqpend would run for it twice.
; A handler that enables interrupts gets a nested interrupt immediately; that
; one runs the whole chain and changes irqpend, and the outer chain ends.

        .bss

irqpend:        .res    1               ; Interrupts to handle (INTSET bits)

.segment        "CODE"

IRQStub:
        phy
        phx
        pha
        lda     INTSET
        sta     irqpend
        pha
        jsr     callirq
        pla
        sta     INTRST
        pla
        plx
        ply
        rti
