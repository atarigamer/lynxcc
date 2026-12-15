<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: unsigned char integer promotion, and two optimizer fixes

Scope: three miscompiles reported from the Return to Sender game (its
README's "Compiler notes (lynxcc)"), plus a fourth optimizer bug that the
new regression corpus found while verifying them. All four are inherited
from the cc65 base, not introduced by the fork. Fixed 2026-12-15.

| # | Symptom | Root cause | Fix |
|---|---|---|---|
| 1 | `x + (up ? s : -s)` with `unsigned char s` gives `x + 250` for `s = 6` | unary `-`/`~` kept the operand's `unsigned char` type | `expr.c` `UnaryOp` integer-promotes |
| 2 | chained `?:` over a local gives the wrong arm at `-O` | `OptStackOps` put a corrected `ldy` *before* a label | `coptstop.c` `AdjustStackOffset` moves the label |
| 3 | `int sy = -5; unsigned char h = 10; sy + h > 93` is true | `int` op `unsigned char` was typed `unsigned int` | `expr.c` `promoteint`, `codegen.c` `g_typeadjust` |
| 4 | `unsigned char a, b; a - b < 0` always false at `-Oi` | `OptPrecalc` deleted an `SBC #0` whose result was used | `coptind.c` `OptPrecalc` |

## 1. Integer promotion of `unsigned char` (notes 1 and 3)

ISO C promotes both `char` types to `int` before arithmetic, because a
16-bit `int` holds every `char` value. The usual arithmetic conversions
then make an operation unsigned only when an operand of at least `int`
rank is unsigned. The cc65 base instead asked "is either operand
unsigned?" on the raw operand types, so any `unsigned char` operand made
an `int` operation `unsigned int`:

- `promoteint` (the C type of a binary result) returned `unsigned int` for
  `int` + `unsigned char`, so `sy + h > 93` compared unsigned and any
  negative sum looked like a large positive number. The same typing made
  `int / unsigned char` and `int % unsigned char` unsigned, and a later
  `>>` of such a sum logical.
- `g_typeadjust` (the code generator flags) ORed the operands' unsigned
  bits, so the divide, modulo and compare helpers it picked were the
  unsigned ones.
- `UnaryOp` left `-s` and `~s` typed `unsigned char`. In `up ? s : -s`
  the ternary's common type then came out as a char type and the
  conversion code truncated the negated value to a byte (`jsr negax` /
  `ldx #$00`), so -6 became 250.

The fix makes all three follow ISO:

- `UnaryOp` sets the result type to `IntPromotion (operand)`. The primary
  register already held the full 16-bit result (`g_neg`/`g_com` only work
  on the byte with `CF_FORCECHAR`, which this path never sets).
- `promoteint` integer-promotes both types first, and a `long` result is
  `unsigned long` only if an `unsigned long` takes part (matching what
  `g_typeadjust` has done since the 2026-07-19 audit fix for
  `-2L < 40000u`; the two had drifted apart).
- `g_typeadjust` marks an `int` operation unsigned only if an operand is an
  `unsigned int` (`CF_INT | CF_UNSIGNED`).

### 1.1 Keeping the fast unsigned code: known non-negative operands

Typing `unsigned char` arithmetic as signed `int` is correct, but on its
own it would cost speed: `c % 4` is `AND #3` unsigned and a call to
`tosmoda0` signed, and signed compares need an overflow fix-up. When every
operand is known to be non-negative, signed and unsigned code give the
same result, so the unsigned code is still used:

- `ExprIsNonNeg` (expr.c): an operand is non-negative if its type is
  unsigned (an `unsigned char` promotes to 0..255), it is a constant >= 0,
  or it is an `int` rvalue carrying the new `E_NONNEG` range hint.
- `NonNegAdjust` (expr.c) adds `CF_UNSIGNED` to the code generator flags
  of an `int` operation whose operands are both non-negative. It is applied
  in `typeadjust`, `hie_internal` (`* / % & | ^` and the Suzy `!* !/ !%`),
  `hie_compare` and the compound assignments (`opeq`). Only the code
  changes; the C type of the result stays `int`.
- `E_NONNEG` (exprdesc.h) is set on the `int` result of `&` with one
  non-negative operand; of `| ^ * / %` and `+` with two; and of `>>` of a
  non-negative operand. `ED_MakeRValExpr` and `ED_MakeLValExpr` clear it,
  and it only counts on `int`-sized types, so a cast to `signed char` or
  `long` drops it. `ShiftExpr` uses it to keep `>>` logical.
- The fused `a !* b !/ c` follows the same rules: unsigned only if an
  `unsigned int` factor takes part, unsigned code if all three are known
  non-negative.

`+` and `*` of two non-negative `int`s can exceed 32767. That is signed
overflow, which is undefined behaviour, so reading the result as unsigned
is allowed, and it gives the true value whenever it fits in 16 bits. This
is what keeps `(unsigned char !* unsigned char) >> 8` a logical shift, as
the raycaster relies on (the product reaches 65025). Subtraction is not
tracked: `a - b` of two `unsigned char`s is negative when `a < b`.

### 1.2 What changes for existing code

Code whose result depended on the old unsigned typing now gets the ISO
result. Across `examples/` and `libraries/` the codegen diff (old compiler
against new, `-O` and `-Ors`, labels normalised) touched 24 functions. All
but one compute the same result with different code: a signed instead of unsigned
multiply whose low 16 bits are kept, a signed compare of values that are
never negative, a signed modulo of a value that is never negative. The one
real dependency was the raycaster's

```c
sideX = ((256 - fracX) !* ddX) >> 8;
```

`256 - fracX` is a signed `int` that the compiler cannot prove
non-negative, and the product reaches 65280, so the shift became
arithmetic. It now reads `(256u - fracX)`, which is the ISO-correct
spelling. A game that relies on `int` op `unsigned char` being unsigned
(for example `if (x - c < 0)` meant as never true) needs the same kind of
explicit `unsigned` cast; `doc/migrating.html` sec. 2.2 says so.

`tosmoda0`/`tosmodax` were missing from the optimizer's runtime function
table (`codeinfo.c`), so the now more common signed modulo was treated as
an unknown call that uses every register, which blocked `OptStackOps` in
the surrounding code (a compare in tetris fell back to `jsr tosicmp`).
Both are now listed.

## 2. Chained ternary at -O (note 2)

```c
unsigned char out[4];
void f (unsigned char i)
{
    unsigned char k = i;
    out[i] = k == 0 ? 4 : k == 1 ? 6 : k == 2 ? 3 : 90;
}
```

`OptStackOps` replaces `pushax` + runtime call pairs and then corrects
every stack access in between by the 2 bytes the push no longer takes
(`AdjustStackOffset`). If the instruction before an access was not an
`ldy #imm` it inserted a new `ldy` in front of the access. When the access
was a jump target (`L0017: lda (sp),y`, the third test of the chain), the
new `ldy` landed before the label: after `jmp L0019`, i.e. dead code that
a later pass deleted, while the branch to `L0017` arrived with Y still 2
and read the wrong byte. So every charger in Return to Sender got 90 health
instead of 3.

Fix: the inserted `ldy` takes over the access's labels
(`CS_MoveLabels`), so every path runs it. The neighbouring shortcut that
adjusts a preceding `ldy #imm` in place is now skipped for a labelled
access, for the same reason (a jump to the label bypasses that `ldy`). A
`CHECK` makes an unknown Y at such an access an internal error rather than
a silent bad offset.

## 3. OptPrecalc and `SBC #0` (found while verifying)

The new corpus file `corpus/int_promote.c` diverged at `-Oi` only, on
`a - b < 0` with two `unsigned char`s. `OptStackOps` inlined the
subtraction as `sec / sbc / pha / txa / sbc #$00 / tax / pla`, and
`OptPrecalc` then deleted `sbc #$00` because A was known to be 0, on the
grounds that "0 - 0 gives nothing we don't already have". That is only true
of the carry: with the carry clear `SBC #0` gives `$FF`, and N and Z follow
that. The high byte of the difference was lost, so the result was always
non-negative.

The deletion already ran before the promotion fix (sybil's
`'0' + (NCOIN - coins_left)` got `ldx #$00` for the high byte, which is
right only while `coins_left <= NCOIN`, and only the low byte is stored),
but no compare read that high byte's sign until `unsigned char` arithmetic
became signed.

Fix: the `ADC/SBC #0` on A = 0 is deleted only when A is not used
afterwards (`RegAUsed`) and the next instruction either branches on the
carry (`bcc bcs jcc jcs`) or loads a register (`lda ldx ldy pla txa tya`,
which set N and Z again and keep the carry). That still covers the
compare shapes the removal was written for.

## 4. Tests

- `tests/compiler/promotion_fixes.py` (run by `tests/run.sh`): compiles
  repros of notes 1 to 3 at no `-O`, `-O` and `-Ors` and checks the asm:
  no `negax` / `ldx #$00` truncation, no labelled `lda (sp),y` without its
  Y reload, the signed-compare fix-up for `int + unsigned char`, and that
  `(g & h) % 4` is still `AND #3` and `(g * h) >> 8` still an unsigned
  multiply with a logical shift. All five note checks fail on the old
  compiler.
- `tests/compiler/corpus/int_promote.c` (audit corpus, host oracle on):
  notes 1 to 3 as executed code, plus `-a`, `~a`, mixed `signed char` /
  `unsigned char` compares, `int / % >>` with an `unsigned char`, the
  compound `/=` and `%=`, and the non-negative shapes of sec. 1.1. On the
  old compiler the host oracle disagrees at every level and `-O`, `-Oi`
  and `-Ors` diverge from no `-O`; it found finding 4.
- `tests/compiler/corpus/suzy_promote.c` (no host): `uchar !* uchar >> 8`,
  `(256u - a) !* b >> 8`, and signed fused muldiv and `!/` with an
  `unsigned char` operand, each checked against explicit software
  arithmetic on the cart.

The user-facing entries are in `doc/compilerbugs.html`.
