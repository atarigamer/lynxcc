; SPDX-License-Identifier: MPL-2.0
;
; void tick (void): run the interrupt handlers as if timer 7 had expired.

        .export         _tick
        .import         initirq
        .include        "lynx/lynx.inc"

_tick:  jsr     initirq                 ; sets the vector (RAM on sim65)
        lda     #$80
        sta     INTSET
        lda     #>@done
        pha
        lda     #<@done
        pha
        php
        jmp     (INTVECTL)              ; ends with an rti
@done:  rts
