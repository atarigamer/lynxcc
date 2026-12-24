; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; nospeech.s - what audio.s needs of speech.s, for the front end, where nobody
; speaks.

        .export _sp_on, sp_poll

        .bss
_sp_on: .res 1

        .code
sp_poll:
        rts
