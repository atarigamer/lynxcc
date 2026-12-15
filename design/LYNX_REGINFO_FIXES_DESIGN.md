<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: register-model and OptStackOps fixes behind the OptDupLoads miscompiles

Scope: four wrong-code bugs in the optimizer, all inherited from the cc65
base. A lynxsmith sweep run while verifying
`design/LYNX_PROMOTION_FIXES_DESIGN.md` found the first on 2026-12-15
(seeds 12, 14 and 17); widening the sweep to seeds 11 to 50 found the
other three (seeds 30, 45 and 47). `--bisect` blamed `OptDupLoads` for
most cases and `OptPrecalc` for one, but neither pass is wrong:

| Sec. | Where | Bug | Seeds |
|---|---|---|---|
| 2 | `codeent.c` `CE_GenRegInfo` | unknown `tosshlax` count read as >= 8, so "A == 0" | 12, 14, 17 |
| 3 | `codeseg.c` `CS_GenRegInfo` | ptr1 not merged at labels | 30 |
| 4 | `coptstop.c` `OptStackOps` | deleted an lhs load the rhs still relied on | 47 |
| 5 | `coptstop.c` `OptStackOps` | corrected only one path into a shared `ldaxysp` | 45 |

Secs. 2 and 3 are wrong register facts that `OptDupLoads`/`OptPrecalc`
then acted on correctly. Secs. 4 and 5 are in `OptStackOps` itself and only
show up after `OptDupLoads` or `OptJumpTarget1` has reshaped the code.
All four were fixed on 2026-12-15.

## 1. Background

Before each optimizer step, `CS_GenRegInfo` records for every instruction
the known contents of A, X, Y, sreg, ptr1 and tmp1 (`RegContents`,
`reginfo.h`), with `UNKNOWN_REGVAL` (-1) for "not known". Passes such as
`OptDupLoads` (delete a load or store whose value is already there) and
`OptPrecalc` (fold an operation on known values) trust these values
completely, so a wrong "known" value becomes wrong code.

## 2. A after `jsr tosshlax` with a runtime count

`CE_GenRegInfo` models a few runtime routines by hand. For the 16-bit left
shift by a runtime count it said:

```c
} else if (strcmp (E->Arg, "tosshlax") == 0) {
    if ((In->RegA & 0x0F) >= 8) {   /* count in A */
        Out->RegA = 0;               /* low byte shifted out */
```

The rule is right for a known count of 8 to 15. But the count is usually
not known, and `UNKNOWN_REGVAL & 0x0F` is 15, so every `x << (n & 15)`
claimed A == 0 afterwards. The neighbouring `tosaslax` rule already checks
`RegValIsKnown`; this one did not. At `-Oi` and `-Ors` this, for example:

- turned `g1 = (u8) (w << n); g2 = 0;` into a store of the shift's low byte
  into `g2` (`OptDupLoads` dropped `lda #$00`),
- dropped the `cmp #$80` of the sign extension in `(signed char) (w << n)`
  (`OptDupLoads`, and in seed 14 `OptPrecalc` folding on the wrong A).

Fix: require `RegValIsKnown (In->RegA)`, as `tosaslax` does. This one
check clears seeds 12, 14 and 17.

## 3. ptr1 not merged at labels

Where several paths meet at a label, `CS_GenRegInfo` keeps a value only if
every incoming jump (and the fall-through) agrees on it. The merge loop
covered A, X, Y, sreg and tmp1 but not `ptr1`. So at a loop label, ptr1 kept the value from the
fall-through path even when the loop body clobbered it. In seed 30
function 4, `OptStackOps` had inlined a 16-bit `==` through ptr1
(`sta ptr1 / stx ptr1+1 / cpx ptr1+1 / cmp ptr1`) before a loop whose body
calls `ldeaxidx` (which uses ptr1). After the loop the second inlined
compare's `stx ptr1+1` looked redundant (X == 0 and "ptr1+1 == 0"), and
`OptDupLoads` deleted it. The compare then tested a stale high byte.

Fix: merge `Ptr1Lo` and `Ptr1Hi` like the other locations.

## 4. OptStackOps: an lhs load shared with the rhs

`OptStackOps` replaces `jsr pushax` ... `jsr tosorax` (and the other
`tos*ax` ops) by inline code. When the lhs is a direct operand (an
immediate, a global, a stack slot), it turns the lhs load into the inline
operand (`ora a1+5`, `ora #$00`) and deletes the load. That is only safe if
nothing between the push and the op reads the register the load set. In
seed 47:

```
ldx #$00          ; lhs high byte
lda _a1+5         ; lhs low byte
jsr pushax
ldy #$0F
lda (sp),y        ; rhs low byte; X still 0 from the lhs, so
jsr tosorax       ; OptDupLoads had deleted the rhs `ldx #$00`
```

Inlining gave `lda (sp),y / ora _a1+5 / txa / ora #$00 / tax` with the lhs
`ldx #$00` deleted, so X was whatever came before: the high byte of an
earlier shift. The existing check only refuses the transform when the
code between push and op *uses* A or X before changing it. Here X is not
used before the op; the op itself reads it as the rhs high byte.

Fix: at the op, an lhs load of A or X that the rhs code never changed is
marked `LI_DONT_REMOVE`, so the inline code still uses the direct operand
but the load stays. Upstream cc65 fixed a related case in `d711b6d6fa`
("Lhs load insns shared with the Rhs", issue #2947) with machinery this
2.19 base does not have; this is the smaller equivalent for the shape that
2.19 can produce.

## 5. OptStackOps: a shared `ldaxysp` at a ?: join

In `(v1 / (v3 | 1)) ^ (v2 != 0 ? v2 : v3)`, both arms of the ternary end in
`ldy #n / jsr ldaxysp`, and `OptJumpTarget1` merges the two calls:

```
        ldy  #$05
        jmp  L005A
L0028:  ldy  #$03
L005A:  jsr  ldaxysp      ; Y is 5 or 3 depending on the arm
        jsr  tosxorax
```

`OptStackOps` then removed the push and corrected stack offsets by 2. For
`ldaxysp` it adjusts the `ldy` directly before the call, so `L0028`'s
became `#$01` while the `ldy #$05` before `jmp L005A` stayed, and that arm
read the wrong local. The check that refuses stack accesses with an
unknown Y only looked at instructions with `REG_SP` in their use flags,
and `ldaxysp` is a call whose flags show only Y.

Fix: in the scan between push and op, a `jsr ldaxysp` with an unknown Y,
or with Y < 3 (it would read the pushed bytes), stops the transform, as
an `(sp),y` access already does.

## 6. Tests and impact

- `tests/compiler/corpus/shl_runtime_count.c`: hand-written shapes from
  sec. 2 (store after a runtime-count shift, sign extension, low-byte test,
  sum). It fails at `-O`, `-Oi` and `-Ors` before the fix and passes
  after.
- `tests/compiler/corpus/reginfo_ptr1_loop.c`: the statement-reduced
  seed 30 function. Its redundant casts are kept because they decide the
  instruction sequence the optimizer sees. It fails at every `-O` level
  with only the sec. 2 fix, and passes with both.
- `tests/compiler/corpus/stackops_shared_x.c` (seed 47) and
  `tests/compiler/corpus/stackops_join_ldaxysp.c` (seed 45): reduced
  generated functions for secs. 4 and 5. Both fail at every `-O` level
  with only the sec. 2 and 3 fixes, and pass with all four.
- lynxsmith seeds 11 to 50 (8 functions each) pass all four levels.

All four fixes only make the optimizer do less: the register model knows
less, and `OptStackOps` keeps a load or skips a transform. They cannot
add new wrong code; at worst they cost a load. In practice they cost
nothing: every C file under `examples/`, `libraries/` and `runtime/`
compiles to identical assembly at `-O`, `-Oi` and `-Ors` before and after.
The user-facing entries are in `doc/compilerbugs.html`.
