<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: closing the code-quality gap with llvm-mos

**Branch:** `experimental/llvm-mos-opts`. **Status:** measurement infrastructure
done (§4); plan in §5; G1 done (§9); G2 done (§10); G3 next, with a
32-byte default zero-page budget (decided 2026-12-15). Two inherited
miscompiles fixed on the way (§8, §10.3).

## 1. Goal

llvm-mos (a Clang/LLVM port to the 6502) generates markedly faster and
smaller code than cc65. This branch brings lynxcc's cc65-based compiler
closer, one measurable, execution-verified step at a time, without changing
the C ABI that the runtime, the SDK libraries and users' assembly rely on
(unless a step says otherwise and is agreed first).

## 2. Where we stand (measured)

`tests/bench/` (§4), 65C02 cycles per `bench()` call and bytes the program
adds to an image. lynxcc at `-Oirs` (master 79039232c) against llvm-mos
(SDK clang 24.0.0git, `-Os -mcpu=mos65c02`). Both compilers' results agree on
every program.

| bench | lynxcc cycles | bytes | llvm-mos cycles | bytes | cycles × | size × |
|---|---:|---:|---:|---:|---:|---:|
| arraysum | 67608 | 338 | 9845 | 110 | 6.87 | 3.07 |
| bubble | 950197 | 533 | 82158 | 174 | 11.57 | 3.06 |
| crc16 | 333953 | 351 | 93527 | 128 | 3.57 | 2.74 |
| fib | 376798 | 83 | 211250 | 99 | 1.78 | 0.84 |
| fixmul | 45111 | 481 | 32284 | 301 | 1.40 | 1.60 |
| interp | 265246 | 766 | 130480 | 406 | 2.03 | 1.89 |
| sieve | 60089 | 168 | 46939 | 195 | 1.28 | 0.86 |
| sprites | 859800 | 860 | 210864 | 404 | 4.08 | 2.13 |
| strops | 231789 | 915 | 51460 | 501 | 4.50 | 1.83 |
| xorshift | 94002 | 299 | 20937 | 239 | 4.49 | 1.25 |
| **total** | **3284593** | **4794** | **889744** | **2557** | **3.69** | **1.87** |

At `-Ors` (the SDK examples' default) lynxcc totals 3823473 cycles / 4953
bytes, 4.30× / 1.94×. llvm-mos `-O2` was also tried; it was no faster here,
and its `sprites` returned different checksums on its first and second call
(not investigated; `-Os` is the reference).

## 3. Why: what the gap is made of

Reading the `-Oirs` output of the worst programs:

1. **Every local lives on the soft stack.** Each access is `ldy #off /
   lda (sp),y` (7 cycles, 4 bytes) instead of a zero-page access (3 cycles,
   2 bytes). llvm-mos keeps locals in zero-page "imaginary registers" and,
   with LTO, puts non-recursive frames in static memory. `register` locals
   (regbank) help where used (sieve 60k → 36k, crc16 334k → 198k with
   hand-added `register`), but regbank is 6 bytes and needs the keyword.
2. **Unsigned-char index arithmetic is widened to 16 bits.** `a[j + 1]`
   with `u8 j` becomes a 16-bit add into `ptr1` and `lda (ptr1),y`, where
   `ldy j / lda a+1,y` is exact for every `j` in 0..255 (no range
   assumption: absolute,Y indexing spans `a+1 .. a+256`). bubble's inner
   loop does this three times per iteration.
3. **Promoted compares go through the runtime.** `a[j] > a[j + 1]` is
   `pusha0 / … / tosicmp0`, and `j < 63 - i` is `pusha0 / sbc / tosicmp`.
   Comparing two zero-extended bytes is exactly an 8-bit unsigned compare;
   the second needs a value range (`i ≤ 63`) to narrow.
4. **Pointer walks use 16-bit pointer increments** rather than `(zp),y`
   with `iny` and a page carry.
5. **Arguments go through the soft stack** (`pushax` … `incsp`), except the
   last one in A/X. llvm-mos passes arguments in registers and zero page.
6. **No inlining, no loop transformations, no whole-program view.** cc65
   compiles one function at a time in a single pass and optimises the
   emitted assembly with peepholes.

## 4. Infrastructure (done)

- **sim65 executor** (`tests/emu/sim65/`): upstream cc65 `sim65`, vendored
  unmodified, built against `compiler/common`. A sim crt0/config links
  compiled code with the real `lib/lynx.lib`. No Suzy/Mikey: Suzy-operator
  tests still need GearLynx.
- **Audit on sim65**: `differential.py --backend auto|emu|sim`
  (`design/LYNX_COMPILER_AUDIT_DESIGN.md` §12). The full audit and a 30-function
  lynxsmith batch pass on sim65 in seconds, so every change on this branch
  is execution-checked in CI and cloud sessions, not only on the Mac.
- **Benchmarks** (`tests/bench/`): ten programs; identical methodology for
  both compilers (two-calls-minus-one-call cycles, image-size difference for
  bytes); `--baseline` pins checksums. `baseline-Ors.json` is regenerated in
  the same commit as each optimisation that moves it.

Every optimisation below lands with: an asm-shape regression in
`tests/compiler/`, a clean audit (corpus + lynxsmith seeds) on sim65, the
benchmark checksums unchanged, and the cycle/byte deltas recorded here.

## 5. Plan, by value and risk

| # | Item | Gap § | Value | Risk | Notes |
|---|---|---|---|---|---|
| G1 | `arr[uchar ± const]` → `arr±const,y` | 3.2 | high on array code | low | exact for all index values; codegen + peephole |
| G2 | 8-bit compare of two zero-extended bytes | 3.3 | high in loops | low | exact; no runtime call |
| G3 | Zero-page locals ("imaginary registers") | 3.1 | highest, broad | medium | see §6 |
| G4 | Value-range narrowing of int arithmetic on byte loop counters | 3.3 | medium | medium | must be provably exact |
| G5 | Pointer walks via `(zp),y` + `iny` | 3.4 | medium (strops, crc16) | medium | |
| G6 | Static frames for non-recursive functions | 3.1 | high | high | needs a call graph across modules (ld65) |
| G7 | Arguments in zero page | 3.5 | high on call-heavy code | high | ABI change: runtime, libraries, user asm |
| G8 | Inlining small static functions | 3.6 | medium | high | cc65 has no IR to inline from |

Order: G1, G2 (cheap, exact, immediately measurable), then G3 (the big
one), then G4/G5. G6–G8 are deliberately last: each is a project of its
own and G7 breaks compatibility.

## 6. G3 sketch: zero-page locals

- **Allocation.** Candidate locals (scalar, not address-taken, not
  `static`/`volatile`) get zero-page slots from a new block, `zplocals`,
  sized by a cc65 option (default to be agreed) and exported from
  `runtime/rt/zeropage.s` like `regbank`.
- **Single pass.** cc65 does not know whether a function calls others until
  its body is compiled, but it buffers the whole function before output.
  Accesses are therefore emitted against per-function symbolic slots and
  bound at function end:
  - *leaf* function (no C calls; runtime helpers are fine because they never
    touch `zplocals`): slots alias a shared caller-saved area, no save or
    restore at all;
  - *non-leaf* function: slots are callee-saved; the prologue/epilogue
    save/restore is inserted into the buffered code, as for `register`
    variables today. Recursion stays correct.
- **Interrupts.** C IRQ handlers run through `set_irq()`, whose stub saves
  the runtime zero page (`zpsavespace`). The caller-saved part of
  `zplocals` joins that save area, so a C handler that calls a leaf function
  cannot corrupt an interrupted leaf. Assembly handlers are unaffected.
- **Size.** Every zero-page byte given to locals is taken from what games
  can claim with `__zeropage`; the budget is a user-visible trade-off.

## 7. Out of scope here

Changes to the C ABI (G7) and anything needing link-time code generation
(G6) are not started without agreement. Execution on GearLynx is still
the final check for anything touching hardware paths; sim65 cycle counts
are textbook 65C02 timings and do not model the Lynx bus.

## 8. Bug found on the way: signed-char subscripts (fixed)

While building G1, the reverse-evaluation path in `ArrayRef` (`expr.c`:
constant base, byte elements, subscript a variable) was found to add a
`signed char` subscript **zero-extended**: `g_addlocal`/`g_addstatic` with
`CF_CHAR` do `adc var / bcc / inx`. `(arr + 5)[s]` with `s == -1` read
`arr[260]` at every `-O` level (inherited from cc65 2.19). The fix keeps
signed-char subscripts off that path; the generic path has already
sign-extended them into AX. Regression: `tests/compiler/corpus/schar_subscript.c`
(fails before the fix, host oracle), listed on `doc/compilerbugs.html`.

## 9. G1 as built: `arr[uchar ± const]`

- **Front end** (`expr.c`). `parseadd`/`parsesub` record on the result
  `ExprDesc` (`Idx*` fields, `exprdesc.h`) that it is exactly
  `(int) v + c` for an unsigned char lvalue `v` at a static, register or
  stack location (not volatile, not a bit-field), plus the code range that
  computed it. `ArrayRef`, for a constant-base byte array, trusts the record
  only if the output position is still the recorded end (any later code, or
  a cast that changes the type, invalidates it); it then deletes just the
  load-and-add, adds `c` to the base offset and indexes by `v` alone, which
  the existing peepholes turn into `lda/sta _arr+c,y`. Exact for every `v`:
  absolute,Y spans `arr+c .. arr+c+255`, matching 16-bit `int` arithmetic.
  Signed char indices are not candidates (§8).
- **OptStackOps** (`coptstop.c`). The store subfunctions (`staspidx`,
  `staxspidx`) never fold or delete rhs loads, so a duplicate rhs load no
  longer stops them (`OP_RHS_KEPT`). Without this, `a[j] = a[j + 1]` lost
  its zero-page pointer and became `pushax ... staspidx`, which made
  bubble 4.5% slower than before G1.
- **Tests.** `tests/compiler/uchar_index_offset.py` (asm shapes, including
  the non-candidates), `corpus/schar_subscript.c` (execution), the audit
  and 10 lynxsmith seeds × 40 functions clean on sim65.
- **Measured** (`-Ors`, sim65): bubble −81013 cycles (−8.5%), −46 bytes;
  strops −21896 cycles (−8.2%), −10 bytes; others unchanged. Total
  3823473 → 3720564 cycles (−2.7%), 4953 → 4897 bytes; 4.18× / 1.92× of
  llvm-mos `-Os`. Most of what is left in bubble is G2 (`tosicmp`) and G3
  (stack locals).

## 10. G2 as built: byte compares, and what it uncovered

### 10.1 8-bit compare of zero-extended bytes (`coptstop.c`)

OptStackOps inlines `tosultax`/`tosuleax`/`tosugtax`/`tosugeax`/`tosltax`/
`tosgeax` only when the rhs is a direct load. A new fallback (`OP_BYTE_CMP`,
`Opt_ByteCmp`) applies when the rhs is anything else but the high byte is
known zero both at the push and at the op: the operands are 0..255, so the
16-bit compare, signed or unsigned, is an 8-bit unsigned one. The lhs byte
is stored to a free zero-page register instead of pushed, the rhs code is
kept unchanged, and `cmp zp` plus the mirrored unsigned boolean helper
(`lhs < rhs` is `rhs > lhs`: `boolugt`, and so on) replaces the call.
Duplicate rhs loads do not block it (the rhs code is not touched).

### 10.2 `axlong`/`axulong` register info (`codeinfo.c`)

The runtime sign/zero-extension helpers `axlong`/`axulong` were missing from
the optimizer's function table, so every call counted as using and
changing every register and zero-page location. Any code converting a value
to `long` after a stack op (passing a compare or a byte to a `long`
parameter, for example) therefore blocked OptStackOps, which needs a free
zero-page register. Entered as: `axlong` uses X, changes Y and sreg;
`axulong` uses nothing, changes Y and sreg (A and X are preserved).

### 10.3 OptStackOps: register reads after an internal label (bug, fixed)

With 10.2 in place, lynxsmith seed 18 diverged at `-O`/`-Ors`. Cause, in
stock OptStackOps: a rhs that branches inside the push..op range, e.g. the
word-array index `(w & 7) * 2` as `asl a / bcc L / ldx #$01 / L: … txa`,
reads X on the branch path while X still holds the lhs' `ldx #$00`. The
REGINFO §4 guard keeps such an lhs load only if the rhs never changes the
register, and the linear scan saw `ldx #$01` first, so the inlined op
deleted the `ldx #$00`. Fix: after a label inside the range, any read of A
or X also keeps the corresponding lhs load (`LI_DONT_REMOVE`).

This bug is older than this branch: master 7903923 diverges on lynxsmith
seeds 12, 19 and 28 (`--funcs 40`), and the same fix applied to master alone
makes all three pass. Minimal repro `corpus/stackops_label_x.c` fails on
master at `-Ors`; listed on `doc/compilerbugs.html`.

### 10.4 Tests and measurements

`tests/compiler/byte_compare.py` (asm shapes, including the long-conversion
case), `corpus/ubyte_compare.c` (all operators, boundary values, value and
branch uses), `corpus/stackops_label_x.c`; audit plus lynxsmith seeds 1–60
× 40 functions clean on sim65.

`-Ors` against the G1 baseline: sieve −30.7% cycles (−52 bytes), bubble
−26.0%, sprites −12.6% (−68 bytes), interp −2.8%; others unchanged. Total
3720564 → 3309451 cycles (−11.0%), 4897 → 4778 bytes. Against llvm-mos
`-Os`: 3.72× cycles, 1.87× bytes at `-Ors` (was 4.30× / 1.94× on master),
3.32× / 1.85× at `-Oirs` (was 3.69× / 1.87×).
