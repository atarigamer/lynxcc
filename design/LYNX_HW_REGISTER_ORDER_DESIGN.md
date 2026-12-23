<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: 16-bit hardware registers are written low byte first

Scope: a correctness fix in the cc65 optimizer (`compiler/cc65/codeent.c`,
`codeopt.c`, `coptind.c`, `coptshift.c`, `coptstore.c`) plus a static check
in the compiler audit. Reported 2026-12-15 as outside feedback: *"HW
registers on Lynx have to be written low-byte first. Maybe you need to teach
cc65 it is an HW register (define it in lynx.h)."*

## 1. The hardware rule

Suzy's 16-bit registers are pairs of byte registers, and the pair is not
symmetric:

- Writing the **low** byte clears the high byte. For the math unit this is
  spelled out per register: a write to `MATHD`/`MATHB`/`MATHF`/`MATHH`/
  `MATHK`/`MATHM` forces 0 into `MATHC`/`MATHA`/`MATHE`/`MATHG`/`MATHJ`/
  `MATHL`.
- Writing some **high** bytes starts the hardware: `MATHA` ($FC55) starts a
  multiply and `MATHE` ($FC63) starts a divide.

So a 16-bit store must put the low byte first. The library's assembly does
this by hand (`libraries/math/suzymul.s`: `sta MATHD ; also forces MATHC =
0`, then `stx MATHC`, ..., `sta MATHA ; starts the multiply`). A
C store through `<lynx/_suzy.h>`/`<lynx/_mikey.h>` (`SUZY.hoff = x`,
`FACTOR_A = a`, `MIKEY.scrbase = p`) has to come out the same way.

## 2. What was wrong

The code generator always emits a 16-bit store low byte first
(`sta lo / stx hi`). Four peephole passes inherited from cc65 2.19 then
rewrote it to store the high byte first:

| Pass | Shape before | Shape after |
|---|---|---|
| `OptStore5` (`coptstore.c`) | `lda foo / ldx bar / sta lo / stx hi` | `lda bar / sta hi / lda foo / sta lo` (keeps X alive) |
| `OptLoad2` (`codeopt.c`) | `ldy #n / jsr ldaxysp / sta lo / stx hi` | `lda (sp),y / sta hi / dey / lda (sp),y / sta lo` |
| `OptTransfers3` (`coptind.c`) | `tax / lda #0 / sta lo / stx hi` | `sta hi / lda #0 / sta lo` (store moved up to the transfer) |
| `OptShift5` (`coptshift.c`) | `lda / ldx / jsr shrax1 / sta lo / stx hi` | high byte shifted and stored first (`lsr`, then `ror` the low byte) |

All four are fine for RAM and wrong for a register. With
`FACTOR_B = b; FACTOR_A = a;` at `-O`, `$FC53` (`MATHC`) was written before
`$FC52` (`MATHD`), whose write then cleared it, and `$FC55` (`MATHA`) started
the multiply before `$FC54` (`MATHB`) had its new value. A scan of random
register-assignment programs found hundreds of such pairs at every `-O`
level; `-O0` was clean. None of the SDK's own C code hit it, because the
libraries write registers from assembly, which is why it went unnoticed.

## 3. Why `volatile` in `lynx.h` is not the fix

The suggestion was to tell cc65 the locations are hardware by declaring them
`volatile`. cc65 parses the qualifier but its back end never sees it: the
optimizer works on assembly lines with no type information (`doc/cc65.html`
already says "the volatile keyword has almost no effect"). Checked: a
`*(volatile unsigned*)0xFC04 = x` store comes out high byte first exactly
like the plain one. Adding `volatile` to the headers would change nothing
and suggest a guarantee that is not there, so the headers stay as they are.

## 4. The fix

The optimizer can still recognise a hardware access without types: C only
reaches a register through a fixed numeric address, which cc65 emits as a
literal operand (`$FC04`, `$FC04+1`). RAM variables are always symbols
(`_gv`, `regbank+2`) or stack/pointer-indirect.

- `CE_IsIOAccess (E)` in `codeent.c`: true for an `abs`, `abs,x` or `abs,y`
  operand that is a hex literal with an optional `+n`/`-n`. It is
  target-agnostic on purpose: a fixed numeric address in generated code is
  memory-mapped I/O on any target.
- `OptStore5` and the first branch of `OptLoad2` skip the rewrite when
  either store is an I/O access. `OptLoad2` falls back to its standard
  replacement (`lda (sp),y / tax / dey / lda (sp),y`), which keeps the
  original `sta lo / stx hi`.
- `OptTransfers3` does not move an I/O store up past any instruction that
  touches memory or calls code (`RangeAccessesMemory`).
- `OptShift5` skips its right-shift forms (`lsr`/`asr` by 1) for I/O stores;
  its left-shift form already stores the low byte first.
- `OptStore6` (added with the llvm-mos-inspired optimisations, merged
  2026-12-16) removes the reload of a long that was just stored. It does
  not reorder stores, but it skips longs stored to an I/O address, because a
  hardware register can read back something other than what was written.
  `OptStore4`, which does the same for 16 bits, has the same check since
  2026-12-23.

Stores through a pointer (`sta (ptr1),y`) are not covered by the predicate,
and do not need to be: none of the four passes can reorder an indirect pair
(`stx` has no indirect mode, and `OptTransfers3`/`OptShift5` only take
`abs`/`zp` stores). They come out low byte first.

This sits next to the older Suzy guard in `coptc02.c` (`IsSuzyHwAddr`,
`design/LYNX_CODEGEN_DESIGN.md`), which keeps `TRB`/`TSB` off
$FC00-$FCFF. Any new pass that reorders or merges stores must check
`CE_IsIOAccess` the same way.

**Cost.** Only stores to numeric addresses are affected. Every C file in
`libraries/` and `examples/` compiles to byte-identical assembly before and
after the fix at `-O`, `-Ors` and `-Oirs`, so the SDK's code size and speed
do not change.

## 5. Tests

- `tests/compiler/hw_store_order.py` (in `tests/run.sh`): compiles directed
  repros for all four passes plus a fixed-seed batch of random
  register-assignment functions at `-O0`, `-O`, `-Oi`, `-Or`, `-Ors` and
  `-Oirs`, and fails on any high-byte-first pair. A control function pins
  that `OptStore5` still rewrites a plain RAM store, so the guard stays
  narrow. `--seeds N` runs a bigger batch (150 seeds clean at the fix).
- `cartbuild.scan_hw_order` in the audit harness: the same check now runs on
  every audit build, `hw-ok` files included (`differential.py` reports hits
  as `ASMSCAN`).
- `tests/compiler/corpus/hw_store_order.c`: an execution test. It drives the
  Suzy multiplier from C through `FACTOR_A`/`FACTOR_B` in shapes that reach
  each pass and folds the products into the CRC next to software products.
  `-O0` is correct, so a level that reorders diverges on GearLynx.
