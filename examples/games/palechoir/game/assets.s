; SPDX-License-Identifier: MIT
;
; Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
; Provided under the MIT License; copy it into your own projects freely.
; See the LICENSE file in the examples directory.
;
; assets.s - the artwork that stays in memory while the game runs.

        .include "assets.inc"

        .import __BSS_RUN__, __BSS_SIZE__, _um_pool
        .assert __BSS_RUN__ + __BSS_SIZE__ <= _um_pool, lderror, "variables run into the strip pool"
