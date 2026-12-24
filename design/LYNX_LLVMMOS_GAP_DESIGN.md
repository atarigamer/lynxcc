<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: closing the code-quality gap with llvm-mos

**Branch:** `experimental/llvm-mos-opts`, merged into master 2026-12-16. **Status:** measurement infrastructure
done (§4); plan in §5; G1 done (§9); G2 done (§10); G3 done (§6, §11),
32-byte pool at `$E0`–`$FF`; G4 done (§12); G3b (inner-block locals,
one hardware-stack save per function, long reload removal) done (§13);
G3 size tuning, the loop-first scan fix and a G1 miscompile fix (§14) done. Optimiser work paused
2026-12-16; pointer-loop tests added (§15); every example compared against master,
one miscompile fixed (§16). N1–N6 (byte results, zero-page pointers used
in place, inline long ops, compare branches, byte-indexed arrays, the entry
swap of zero-page parameters) done 2026-12-19 on branch
`claude/project-thread-2pmuev` (§17). S1–S5 (byte multiplies without the
stack and element addresses computed once, long ops with a constant or a
byte, in-place 16-bit shifts, `while (n--)` counters, the sign of
`c - byte` from the carry) done 2026-12-21 on branch
`claude/project-thread-caehyd`, merged into master 2026-12-22 (§18).
Inherited miscompiles fixed on
the way (§8, §10.3, §12.3; the §10.3 fix is also on master, 2d83aee).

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
| G4 | Value-range narrowing of int arithmetic on byte loop counters | 3.3 | medium | medium | must be provably exact; done as §12 |
| G5 | Pointer walks via `(zp),y` + `iny` | 3.4 | medium (strops, crc16) | medium | |
| G6 | Static frames for non-recursive functions | 3.1 | high | high | needs a call graph across modules (ld65) |
| G7 | Arguments in zero page | 3.5 | high on call-heavy code | high | ABI change: runtime, libraries, user asm |
| G8 | Inlining small static functions | 3.6 | medium | high | cc65 has no IR to inline from |

N1–N6 (§17), added 2026-12-19, are peephole passes outside this table: 8-bit
results of int arithmetic, zero-page pointers used in place (the cheap half
of G5), inline long add/sub/and/or/xor, branches on compare flags, more
byte-indexed array accesses (extends G1) and a shorter entry for functions
whose parameters live in zero page.

S1–S5 (§18), added 2026-12-21, are more passes of the same kind (in
`coptinline.c`), plus three runtime helpers that take the right operand in
Y instead of on the C stack (`mula0y`, `mulaxy`, `muleaxy`). Like N1–N6
they keep the C ABI; the helpers are new entry points, not changed ones.

S6 and S7 (§19), added 2026-12-23 together with three smaller passes (in
`coptloop.c`), test loop conditions at the bottom and shorten the exit of
functions with zero-page locals.

Order: G1, G2 (cheap, exact, immediately measurable), then G3 (the big
one), then G4/G5. G6–G8 are deliberately last: each is a project of its
own and G7 breaks compatibility.

## 6. G3: zero-page locals (as built)

Decided 2026-12-15: a 32-byte pool, overridable with a cc65 option, 0 = off;
placed in the top 32 bytes of the zero page so code using fixed addresses
below `$E0` keeps working.

- **Pool and placement.** `runtime/rt/zplocals.s` reserves `zplocals`
  (`zplocalssize = 32` in `asminc/zeropage.inc`) in segment `ZPLOCALS`. All
  Lynx linker configs (not the asm-only multicart loader) and
  `tests/emu/sim65/sim.cfg` shrink `ZP` to `$00`–`$DF` and map a `ZPLOC`
  area at `$E0`–`$FF` for that segment. The module is linked only when some
  object references `zplocals`; cc65 always emits `.importzp zplocals`
  (when the option is non-zero) but ca65 writes only referenced imports.
- **Option.** `cc65 --zp-locals n` (0..32, default 32; `cl65` passes it
  through), global `ZpLocalsSize`. Active only with register variables
  enabled (`-Or`, `--register-vars`), like `register` itself.
- **Representation.** A promoted variable *is* a register variable
  (`SC_REGISTER`, callee-saved through `g_save_regvars` / `g_swap_regvars` /
  `F_RestoreRegVars`), with `RegOffs = ZPLOC_BASE (0x100) + pool offset`.
  `RegVarAddr()` in codegen.c turns that into `zplocals+N` (else
  `regbank+N`) for every place that printed `regbank+N` (codegen,
  exprdesc, asmstmt `%v`, `.dbg sym`). `regswap*` is reused with
  `ldx #<(zplocals-regbank+N)`: `regbank,x` is zp,x and wraps in page 0.
  codeinfo knows `zplocals` as a zero-page name; coptptrload/coptptrstore
  accept `zplocals+` like `regbank+`. `F_RestoreRegVars` merges adjacent
  save areas only when the pool offsets are adjacent too (a regbank and a
  zplocals variable can sit next to each other on the stack).
- **Address-taken locals: read the body ahead.** The single-pass problem is
  solved by a lookahead, not by deferred slots. At the `{` of a function body
  `ZpL_ScanBody()` (zplocals.c) reads and preprocesses the following lines
  up to the matching `}` through `LookaheadBegin/Next/End` (scanner.c). The
  lines are queued with their line info and replayed to the scanner
  unchanged (`ReadPPLine`), with `SetCurLineInfo` / `SetReplayLineInfo`
  keeping diagnostics on the right file and line. A small tokenizer over the
  preprocessed text (strings and char literals skipped) records, per name:
  the number of uses, a loop-weighted count, and whether the name ever
  follows a unary `&` (also `&(x)`, casts like `(T*)&x`, `& x`, and `&`
  produced by macros, since the text is already expanded). `&` after an
  identifier, number or `]` is binary; after `)` it is treated as unary
  (could be a cast), which is conservative. `asm`/`__asm__` anywhere in the
  body turns promotion off for the function. Names are matched without
  scopes, so a name that is address-taken in any block is never promoted.
  If the scan misses something, the result is the existing compile error
  "Cannot take the address of a register variable", never a miscompile.
- **Candidates.** Top-level locals of the body and parameters (not in
  variadic functions); integer or pointer type of 1, 2 or 4 bytes (arrays
  are excluded explicitly: `IsClassPtr` is true for them); not `volatile`;
  `--static-locals` off. Heuristic (`ZpL_IsCandidate`): a local needs a stack
  slot anyway and pays only a cheap restore, so it is promoted with at least
  3 occurrences (declaration included), or one use inside a loop (§12.4). A parameter costs a `regswap` plus
  the restore, so it needs a loop-weighted count of 8: one use inside a
  `for`/`while`/`do` (header or body), or eight plain uses. Without the loop
  rule recursive `fib(n)` got 45% slower. Allocation is first come, first
  served, high to low, until the budget is used.
- **Interrupts and recursion.** Callee-saved like `regbank`: every function
  restores the bytes it used before returning (how they are saved changed in
  G3b, §13), so a C interrupt handler
  (`set_irq`) and recursion see consistent values; `zpsavespace` is
  unchanged.
- **setjmp/longjmp.** A `longjmp` skips the restores of the functions it
  unwinds, which would leave their values in the callers' slots. `jmp_buf`
  grew from 5 to 37 bytes: `setjmp` copies the pool into `buf[5..36]` and
  `longjmp` copies it back. (Values at `setjmp` time are exactly what the
  suspended callers need.) Programs that use `setjmp` therefore link the
  pool. The pre-existing `regbank` has the same hole and is left as it was.
- **Not done.** Leaf functions still save/restore (no call graph in a single
  pass; a caller-saved leaf area would also need `set_irq` to save it).
  Inner-block locals and the code size of G3 are handled in §13.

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

## 11. G3 tests and measurements

`corpus/zp_locals.c`: address-taken locals in every spelling the scan must
see (including a macro and a string containing `&k`), a small array,
recursion that reuses the same pool slots across a call, setjmp/longjmp
across promoted locals (diverges at `-Ors` if `longjmp` does not restore the
pool), more hot locals than the pool holds, and promoted/`register`/plain
parameters together. Audit (35 files) and lynxsmith seeds 1–60 × 40
functions clean on sim65; nearly every generated function uses the pool.
The C parts of `lynx.lib` (built with `-Or`) and all examples build with it.

`-Ors` against the G2 baseline: crc16 −53.0%, sieve −39.6%, strops −28.0%,
xorshift −23.4%, bubble −15.5%, arraysum −10.8%, interp −9.7%, fixmul
−8.5%, sprites −0.6%, fib unchanged. Total 3309451 → 2814636 cycles
(−15.0%), 4778 → 4897 bytes (+2.5%: inline loads/stores of promoted longs
and the save/restore code). Against llvm-mos `-Os`: 3.16× cycles, 1.92×
bytes at `-Ors` (was 3.72× / 1.87×), 2.87× / 1.90× at `-Oirs` (was
3.32× / 1.85×).

## 12. G4 as built: narrowing byte-vs-int work

Reading the `-Ors` output after G3, the remaining 16-bit work on 8-bit
values in hot loops came from two OptStackOps limits rather than from
missing range analysis, so G4 fixes those and stays exact for every value
(no range assumptions, no loop-condition reasoning).

### 12.1 Compares of a zero-extended byte against a computed int

bubble's `j < 63 - i` (u8 `j`, `i`) was `pusha0 / … / tosicmp` (~80 cycles
per inner iteration). G2 inlined such compares only when *both* high bytes
are known zero. Now, when only the lhs high byte is zero (`ByteCmp = 2` in
PreCondOk) and the rhs is any computed int, `Opt_ByteCmp` emits:

    cpx #$00 / bne H / cmp zp / jsr <mirrored unsigned bool> / jmp D
    H: (signed)   cpx #$80 / ldx #$00 / lda #$00 / rol a [/ eor #$01]
       (unsigned) ldx #$00 / lda #$00 or #$01
    D:

A non-zero rhs high byte puts the rhs outside 0..255, which decides the
compare: signed `<` is true iff the rhs is positive (≥ 256), `>=` iff it is
negative; unsigned `<`/`<=` true, `>`/`>=` false. The result is the same
0/1 value with Z flag as the runtime helper.

### 12.2 add/and/or/xor past rhs stores and repeated rhs loads

`crc ^= (u16) *p++ << 8` stayed `pushax / … / tosxorax`: (a) the rhs loads A
more than once, which OptStackOps refuses (LI_DUP_LOAD) because folding the
*rhs* load could pick the wrong one; (b) `p++` stores to `p` inside the
range, which it refuses because an inlined op may move a direct lhs load
behind the rhs. Add/and/or/xor only fold the *lhs*, so they now carry
`OP_RHS_KEPT` like the stores (G1), and a store is accepted when it is a
plain store to a named location that none of the lhs loads read
(`StoreIsHarmless`: distinct symbols, or the same symbol at a different
known byte offset; indexed lhs loads, numeric addresses and indirect
stores still refuse). Distinct symbols are assumed not to overlap, which
only fails for out-of-bounds access or asm aliases (`_a := _b`).

### 12.3 OptCondBranches2 and labelled branches (bug, fixed)

The 12.1 high-byte path ends in `rol a` right before the join label, and
OptCondBranches2 turned `rol a / L: jeq` into `L: jcc` even though the
other path into `L` (after `jsr boolXX`) has no `rol`, so its Z result was
read as a carry. It now requires the branch to have no label. Inherited
from cc65; no trigger was found in master's own code shapes, but it is a
latent miscompile for any join after `rol a`. Covered by
`corpus/byte_int_compare.c` (diverged at `-O` before the fix).

### 12.4 Tuning G3

A local used once besides its declaration is now promoted when that use is
inside a loop (`Weight >= 1 + LOOP_WEIGHT`).

### 12.5 Tests and measurements

`tests/compiler/byte_int_compare.py` (asm shapes), `corpus/byte_int_compare.c`
(all six operators signed/unsigned over rhs values around 0, 255/256 and the
sign boundary, value and branch uses, a `?:` join, xor/or/and/add with
`*p++` in the rhs). Audit (36 files) and lynxsmith seeds 1–60 × 40 clean on
sim65.

`-Ors` against the G3 baseline: bubble −31.0%, crc16 −13.1% (−22 bytes),
arraysum −0.6%, others unchanged. Total 2814636 → 2618626 cycles (−7.0%),
4897 → 4868 bytes. Against llvm-mos `-Os`: 2.94× cycles, 1.90× bytes at
`-Ors` (was 3.16× / 1.92×), 2.58× / 1.88× at `-Oirs`. Since master: 4.30× →
2.94× at `-Ors`.

What is left, by program: sprites (4.9×) keeps its hot `struct obj* o` on
the C stack because it is declared in an inner block (G3 promotes top-level
locals only); arraysum (6.3×) multiplies `k * i` every iteration where
llvm-mos strength-reduces it to an add; bubble (4.6×) and strops (3.4×)
are now dominated by pointer/array addressing (G5) and call overhead
(G7); xorshift (3.4×) by long shifts through runtime helpers.

## 13. G3b as built: inner-block locals and G3 code size

Igor (2026-12-15) chose "lynxcc first" for closing the rest of the gap, and
asked why code size grew with G3 (+119 bytes over the benchmarks, almost all
in xorshift). Three causes: each promoted local was saved on the C stack at
its own declaration (`jsr pusha`/`pushax`/a copy loop each, plus a restore
loop), a long in zero page is read and written inline (about 12 bytes
against 5 for `ldy #n / jsr ldeaxysp`), and a long that was just stored was
often loaded straight back.

### 13.1 One hardware-stack save for the function's locals

`NewFunc` takes a code mark at the start of the body, before the top-level
declarations. Locals promoted from then on (top level and inner blocks, not
parameters) are allocated by `F_AllocZpLocal` from one contiguous range
`ZpHwLow..ZpHwTop` with no save at the declaration (`F->ZpLastHw`,
checked by `ParseRegisterDecl`). At the exit, after `F_RestoreRegVars`,
`F_SaveZpHw` emits the restore (`pla / sta` unrolled up to 4 bytes, else a
loop; A and X are kept through `tay`/`tya` or `tmp1`/`tmp2`, `sreg` is not
touched), then generates the save (`lda / pha`, or a `lda zplocals,x / pha`
loop) and moves it to the mark with `MoveCode`. The 6502 hardware stack is
used because it leaves the C stack layout, which all code between the mark
and the exit already relies on, unchanged; a C-stack save of a size known
only at the end could not be inserted there.

- **Limit.** At most `ZPLOCALS_HW_MAX` (16, codegen.h) bytes per active call
  go to the hardware stack. Past it a top-level local is saved on the C
  stack as before, and the hardware range is closed (it must stay
  contiguous), so later inner-block locals stay on the C stack.
- **Recursion.** A function whose own name occurs in its body
  (`ZpL_UsesName`) saves nothing on the hardware stack: direct recursion
  would otherwise use up to 18 hardware-stack bytes per level. Indirect
  recursion is not detected; 16 bytes per call is the bound.
- **Inner blocks.** `CompoundStatement` (stmt.c) gives the block's pool
  bytes back at its end, so sibling blocks share them; the save covers the
  lowest offset any block reached. Leaving a block by `break`, `continue`,
  `goto` or `return` needs nothing, because nothing is restored per block.
  `F_RestoreRegVars` skips symbols in the hardware range
  (`IsStackSavedRegVar`) and bails out early unless parameters or C-stack
  saved locals use the pool (`F_HasStackSavedZp`).
- **longjmp** is unchanged: the pool copy in `jmp_buf` covers these bytes,
  and `longjmp` resets the hardware stack pointer.

### 13.2 Long reload after a store (`OptStore6`, coptstore.c)

`sta xx / stx xx+1 / ldy sreg / sty xx+2 / ldy sreg+1 / sty xx+3` followed by
`lda xx+3 / sta sreg+1 / lda xx+2 / sta sreg / ldx xx+1 / lda xx`: the load
is removed (the last `lda` stays if the next insn uses its flags). For any
zero page or absolute `xx`, not only the pool. Runs in optimizer group 3.

### 13.3 Longs and `--codesize`

With `--codesize` below 100 (size preferred) 4-byte locals are not promoted:
inline access is faster but larger. At the default (100) they are, if used
inside a loop (§14).

### 13.4 Tests and measurements

`corpus/zp_inner_locals.c` (t_zp_inner_locals): the sprites shape with
`continue`, returns from inner blocks with 8/16/32-bit values, `break` and
`goto` out of nested and sibling blocks, more than four inner bytes (loop
save/restore), direct recursion through inner locals, an address-taken
inner local. Audit (37 files) and lynxsmith seeds 1–60 × 40 clean on sim65.

`-Ors` against the G4 baseline: sprites −60.5% cycles (−130 bytes), interp
−11.8% (−68), fixmul −7.3% (−64), strops −5.0% (−36), xorshift −5.0% (−61),
bubble −30 bytes; sieve +1.8% cycles (5-byte save loop) for −14 bytes. Total
2618626 → 1947203 cycles (−25.6%), 4868 → 4455 bytes (−8.5%; master was
4953). Against llvm-mos `-Os`: 2.19× cycles, 1.74× bytes at `-Ors` (was
2.94× / 1.90×), 2.08× / 1.69× at `-Oirs`.

What is left: arraysum (6.3×, strength reduction of `k * i`), bubble (4.5×)
and strops (3.2×, pointer/array addressing G5, call overhead G7), xorshift
(3.3×, long shifts through runtime helpers).

## 14. G3 size tuning and two fixes it turned up

Igor (2026-12-15) asked why code size grows with these optimisations, then
for the cheap wins. Over the benchmarks and the examples as a whole it does
not (examples' CODE: master 160746 bytes, G3b 158663), but single functions
grow, worst in `examples/suzy/suzybench.c` (+737 bytes against master).
Its ~36 timing functions each read a timer into a long before and after a
loop; G3b put both longs in the pool, where each access is inline (about 12
bytes) instead of `ldy #n / jsr ldeaxysp`/`steaxysp` (5), and each function
also had to save four more pool bytes. The cycles saved happen once per
call.

### 14.1 Rule (`ZpL_IsCandidate`, zplocals.c)

A 4-byte local or parameter is promoted only if it is used inside a loop
(the scan's `Weight` exceeds its `Count` only then). Other sizes are
unchanged: a 1- or 2-byte access is smaller in zero page than on the C
stack, so they pay for themselves outside loops too.

### 14.2 Measurements

`-Ors` benchmarks: unchanged (no benchmark has a long used only outside
loops). Examples' CODE: 158663 → 157623 bytes (master 160746): suzybench
+737 → −105 against master, suzyasyncbench +114 → −66, raycaster −395,
heaptest −303. `tests/compiler/zp_locals_tuning.py` pins the shapes.

### 14.3 Tried and rejected: out-of-line save/restore helpers

The inline hardware-stack save and restore of §13.1 cost 8–26 bytes per
function. Runtime helpers `zpsave`/`zprest` (`ldy #Low / jsr`, 10 bytes
per function; the range runs to the top of the pool so promoted parameters
are covered too, restored before `F_RestoreRegVars`) were built and passed
the audit on GearLynx, used only below `--codesize 100`. They do not pay:
they cost about 100 cycles per call and 53 bytes of runtime code, `jsr
zprest / rts` must never become a tail `jmp` (the saved bytes sit under
the helper's return address), and the calls save only about 5 bytes per
function after the optimizer, so with `--codesize 50` 16 of the 18 example
programs that would use them got 24–68 bytes larger; only suzybench (−561)
and suzyasyncbench (−88) gained. Not added. The bigger lever for these
costs is G6 (static frames, no save at all).

### 14.4 Bodies that start with a loop (`ZpL_ScanBody`, zplocals.c)

The read-ahead scan starts after the token the scanner has already read past
the opening brace (`NextTok`). That token was handled for `{`, `}`, `&`,
`asm` and identifiers only, so in a body that starts with a loop (`{ while
((*d++ = *s++)) ;`, `{ for (; n; --n)`, `{ do`) the loop keyword was lost
and nothing in that loop counted as used inside a loop. Parameters need a
loop use to be promoted, so `strcpy`/`strcmp`-shaped functions kept their
pointers on the C stack. `while`, `for`, `do` and `(` are now fed to the
scan as well.

strops: 166979 → 88171 cycles (−47.2%), 934 → 838 bytes. Other benchmarks
unchanged. Examples' CODE 157623 → 157673: `ReadBytes`/`WriteBytes` in
`libraries/sdcard-gd` (`{ while (size--)`) now keep both parameters in the
pool, +23 bytes each for a faster per-byte loop, as the G3 parameter rule
intends (sdcardls +50). Against llvm-mos `-Os`: strops 1.71× (was 3.2×),
total 2.10× cycles / 1.70× bytes at `-Ors` (was 2.19× / 1.74×).

### 14.5 OptStackOps: zero-page lhs changed by the rhs (G1 bug, fixed)

Promoting `scopy`'s parameters exposed a miscompile that G1 introduced and
that `register` pointers already hit (master is not affected):

```
void rcopy (register char* d, register const char* s)
{ while ((*d++ = *s++) != 0) ; }
```

`*d++` pushes d's old value from `regsave`, then `*s++` reuses `regsave`
for s's old value, then `staspidx` stores. G1 lets `staspidx`/`staxspidx`
proceed despite duplicate rhs loads (`OP_RHS_KEPT`); upstream bails out on
them, so it never reached the next step. `IsRegVar` then saw the pushed
value come from a zero-page pair and used it directly as the pointer,
after the rhs code had overwritten it: the byte was stored through `s`.
`IsRegVar` now refuses when any entry between the push and the op may
write either byte (`ZpWrittenInRange`: stores and read-modify-write
instructions to the same name, indexed writes to the same symbol, and
tracked registers a call changes), and the value is copied to `ptr1` at
the push instead.

Regression: `corpus/zp_loop_first.c` (`zlf_rcopy` diverges at `-Ors` on
e06cf7b; `zlf_copy` with the §14.4 scan fix). The lynxsmith batches did not
generate the shape (post-increment through two zero-page pointers in one
store).

### 14.6 Tests

`tests/compiler/zp_locals_tuning.py` (asm shapes, §14.1 and §14.4),
`corpus/zp_loop_first.c` (execution: bodies starting with `while`/`for`/
`do`/`(`/a nested loop, and §14.5). Audit and lynxsmith seeds on GearLynx,
benchmark baseline regenerated (checksums unchanged).

## 15. Pointer-loop tests; optimiser work paused

Igor (2026-12-16): no more optimiser work for now (G5 not started), but add
the pointer-loop tests the §14.5 bug showed were missing. Test-only changes:

- **lynxsmith pointer walks** (`tests/compiler/gen/lynxsmith.py`, rules in
  `SEMANTICS.md`; design/LYNX_COMPILER_AUDIT_DESIGN.md T2): nine shapes over
  page-crossing buffers, pointers in inner blocks. `--no-ptr` reproduces
  the old output. At e06cf7b (before the §14.5 fix) seeds 1–8 diverge at
  `-Ors` in every 10-file chunk; at 12bcdc6 seeds 1–60 × 40 are clean on
  sim65, and master (with the branch's sim65 copied in) is clean on seeds
  1–20.
- **`corpus/ptr_walks.c`** (t_ptr_walks): the same shapes over 300-byte
  buffers with the pointers as plain locals, `register` variables,
  inner-block locals and globals, used after the loop (compared, subtracted,
  passed on). It diverges at `-O`, `-Oi` and `-Ors` at e06cf7b and passes
  at 12bcdc6 and on master.

## 16. Every example against master; stale marks in CS_IsBasicBlock (fixed)

Igor (2026-12-16) asked whether all sample projects behave the same before
and after the branch. All 37 example ROMs were built from master (5da4b5256)
and from 0d9d5ca and run on GearLynx: screenshots up to frame 1200 idle and
with a scripted joypad sequence, Suzy's draw buffer at every
`gfx_updatedisplay` for 300 iterations where frames differed (the faster
code runs more loop iterations per frame), and the Mikey register write log
for the sound examples. 36 matched (20 identical, the rest timing only:
faster loops, a busy-wait beep, benchmark numbers, 129 bytes more heap).
`games/starship` drew no sprites on the branch.

Cause: `CS_IsBasicBlock` (codeseg.c) returns 0 when a label in the range is
`CLF_RETAINED` (a switch jump table target) without resetting the marks its
second pass had already set on branches. `GetRegInfo2` (codeinfo.c) treats a
marked entry as visited and stops there, so `OptUnusedLoads` deleted the
`ldx #$00` before `ina / bne / inx` in `&star_scb[i + 1]`, the `ldx sp+1` of
`&pa`, and other loads in starship's `draw()`. Fixed by resetting the range's
marks before that return. The function is unchanged on master; there the
miscompile needs a code shape no known program produces, and
`corpus/retained_label_marks.c` (which fails at `-Ors` at 12bcdc6) passes on
master. Side effect: interp +11.5% cycles (a store through `sreg` across a
label is no longer allowed), same size and checksum; baseline regenerated.

## 17. N1–N6: byte results, zero-page pointers, inline longs, compare branches, indexed arrays, parameter entry

Igor (2026-12-19) asked what else could improve the generated code, then to
do the four cheapest items of the answer. Re-reading the `-Ors` output of
the benchmarks after the merge showed four patterns that need neither an ABI
change nor a new intermediate representation, only peephole passes over the
emitted code. They live in a new file, `compiler/cc65/coptnarrow.c`; one
change is in `coptstop.c`. Every pass has an `--disable-opt` name.

### 17.1 N1: 8-bit results of int arithmetic

C promotes `u8` operands to `int`, so `s = s * 5 + 17` with `u8 s` becomes
`jsr mulax5 / ldy #$11 / jsr incaxy` even though only the low byte is kept.
The low byte of a sum, difference or product depends only on the low bytes
of the operands, so when X (the high byte) is not used afterwards:

- **`OptNarrowX`**: `jsr incaxN`/`decaxN` (and `incaxy`/`decaxy` with a
  known Y) become `clc / adc #n` or `sec / sbc #n` (`ina`/`dea` for 1);
  `jsr mulaxN` (N = 3, 5, 6, 7, 9, 10) becomes shifts plus one add or
  subtract of the operand saved in `ptr1`, which the helper changes too.
  The multiply is 4 bytes longer than the call, so it only runs at
  `--codesize` 100 and up (the default); the add/subtract forms are shorter
  than the calls and always run. Not done if the next instruction tests the
  flags the call left.
- **`OptStackOps`, `tossubax`** (`coptstop.c`): with a rhs that is not a
  direct load (`*a - *b`) and X unused after the op, the lhs low byte is
  stored to zero page instead of pushed and the difference is formed as
  `eor #$FF / sec / adc zp` (lhs + ~rhs + 1).

### 17.2 N2: zero-page pointers used in place

For `p++` cc65 copies the old pointer to `regsave`, adds 1 through A/X,
stores it back, and then uses `regsave`, often copied on to `ptr1`, as the
pointer. With G3 most pointer locals and parameters live in zero page, so
the copy is unnecessary:

- **`OptPtrPostInc`** matches `lda zp / ldx zp+1 / sta regsave / stx
  regsave+1`, the step (`ina/bne/inx`, `clc/adc #n/bcc/inx`, `jsr incaxN`,
  `jsr decaxN`) and the store back. It renames the following uses of
  `regsave` to the pointer itself and inserts the step after the last use:
  `inc zp / bne / inc zp+1` for +1, `lda zp / bne / dec zp+1 / dec zp` for
  −1, an add or subtract through A otherwise. Conditions: A and X are not
  used after the original sequence; nothing between it and the inserted step
  touches the pointer, jumps, calls or has a label; `regsave` is dead
  afterwards; the step's flag and register changes are not used where it is
  inserted (it picks the latest such point). Matches are taken from the end
  of the function backwards, so `*d++ = *s++` handles `s` first.
- **`OptPtrAlias`**: a copy of a zero-page pointer into `ptr1`/`ptr2` that
  is only used as `(ptr1)` / `(ptr1),y` before `ptr1` dies uses the original
  pointer instead; the stores go, the loads are left to `OptUnusedLoads`.

`*d++ = *s++` is now `lda (s),y / sta (d),y` and two in-place increments.

### 17.3 N3: inline long operations

`x ^= x << 13` or `acc += x` with `long` locals in zero page went through
`pusheax` and `tosxoreax`/`tosaddeax`, or `laddeq` with the address in
`ptr1`. **`OptLongOps`**:

- `<load m into EAX> / jsr pusheax / <rhs> / jsr tos{add,sub,and,or,xor}eax`
  with m a static, global or zero-page long (`lda m+3 / sta sreg+1 / lda m+2
  / sta sreg / ldx m+1 / lda m`, not a hardware address, no label on the
  push) becomes `<rhs> / clc / adc m / pha / txa / adc m+1 / tax / lda sreg
  / adc m+2 / sta sreg / lda sreg+1 / adc m+3 / sta sreg+1 / pla`
  (subtraction: each rhs byte complemented, carry set). The rhs must not
  change m, use the C stack, branch, or call anything but the EAX helpers
  (shifts, `axlong`, `negeax`, `compleax`). The load and the push go if the
  rhs does not read EAX.
- `ldy #<(m) / sty ptr1 / ldy #>(m) / jsr laddeq` (`lsubeq`) becomes the
  same byte sequence storing each byte back to m; the result stays in EAX
  only if it is used.

Tried and dropped: a lhs computed into EAX (not loaded from a variable)
saved to `ptr1`/`ptr2` instead of pushed. It saved 7.9k cycles in bubble and
2k in strops at `-Oi`, but the SDK examples (built with `--codesize 500`)
grew by 547 bytes, almost all in the one-shot timing code of suzybench and
suzyasyncbench.

The no-label check on the push came from the audit: a `?:` whose arms both
reach the push (lynxsmith seeds 12, 19, 20, 21) was miscompiled before it,
now `no_merge` in `corpus/narrow_ops.c`.

### 17.4 N4: branching on the compare

G4's byte-vs-int compare (§12.1) ends in `jsr boolugt / bra L` on one path
and a 0/1 value computed from the carry on the other, with `L: beq T`.
`OptBoolTrans` only folds a boolean helper directly followed by its test.

- **`OptBoolBranch`**: `jsr boolXX / bra L` where `L` holds a `beq`/`bne`
  gets that test copied in front of the jump, which then goes to the
  instruction after the test. Registers and flags are as before on every
  path; `OptBoolTrans` then branches on the compare flags.
- **`OptCarryBranch`**: `lda #$00 / rol a [/ eor #$01] / beq T` becomes
  `bcc T` (`bcs T`) when A and N/Z are not used afterwards on either path.

`j < 63 - i` in bubble's inner loop is now `cmp ptr1 / beq / bcs` on the
common path.

### 17.5 Tests and measurements

- `tests/compiler/narrow_ops.py` pins the shapes (and fails on the master
  compiler); `tests/compiler/corpus/narrow_ops.c` (t_narrow_ops) executes
  them at every level against the O0 and host oracles: byte products and
  sums around 128 and 255, copies, backwards fills and swaps over
  page-crossing buffers with 1-, 2- and 4-byte steps, long add/sub/and/or/
  xor on locals, statics and globals, `?:` arms meeting at the push, and
  merged compares.
- Audit on sim65: corpus clean; lynxsmith seeds 1–70 × 30 functions clean
  (after the 17.3 fix). `hw_store_order.py --seeds 20` and the other
  shape tests pass. No pass reorders stores; `OptLongOps` refuses hardware
  addresses.

`-Ors` benchmarks against master (ac781fd):

| bench | cycles | bytes | Δ cycles | Δ bytes |
|---|---:|---:|---:|---:|
| arraysum | 61793 | 382 | 0.0% | 0 |
| bubble | 327187 | 428 | −12.3% | −68 |
| crc16 | 176643 | 292 | −2.1% | −10 |
| fib | 376803 | 94 | 0.0% | 0 |
| fixmul | 35731 | 368 | −7.2% | −48 |
| interp | 257926 | 619 | −2.5% | −27 |
| sieve | 36955 | 146 | 0.0% | 0 |
| sprites | 357266 | 637 | −12.2% | −31 |
| strops | 62415 | 774 | −29.2% | −64 |
| xorshift | 36635 | 279 | −46.5% | −92 |
| **total** | **1729354** | **4019** | **−8.8%** | **−7.8%** |

Against llvm-mos `-Os`: 1.94× cycles, 1.57× bytes at `-Ors` (was 2.13× /
1.70×); 1.85× / 1.51× at `-Oirs` (master 1812237 cycles / 4210 bytes,
now 1645221 / 3867). By item: N1 most of fixmul and 4k cycles of bubble;
N2 strops and crc16; N3 xorshift, sprites and interp; N4 the rest of
bubble. The SDK examples' CODE (38 map files, `--codesize 500`) is 186
bytes smaller (157646 → 157460); 7 programs shrink, none grow.

What was left at the top after N1–N4: arraysum (6.3×, `k * i` strength
reduction and a 16-bit index), bubble (4.0×, the int `63 - i` and the store
`a[j] = a[j + 1]` through `ptr1`), fib (call overhead, G7). N5 and N6
below followed the same day.

### 17.6 N5: more byte-indexed array accesses

G1 (§9) turns `a[i]` with a byte index into `lda a,y` when the index is a
plain variable. Two shapes still went through `ptr1`: an index that is an
expression already in A (`prog[pc++]`, `a[j + 1]` once `+1` is folded into
the address) and any store whose value needs A (`a[j] = a[j + 1]`).

- **`OptIdxLoad`**: `sta ptr1 / lda #$00 / clc / adc #>(S) / sta ptr1+1 /
  ldy #<(S) [/ ldx #n] / lda (ptr1),y` (index in A, the address of `S` made
  in `ptr1`) becomes `tay [/ ldx #n] / lda S,y`, with `ldy #<(S)` added
  after it if Y is used later and the flags allow. Needs `ptr1` dead
  afterwards.
- **`OptIdxStore`**: `lda #<(S) / ldx #>(S) [/ ldy #n] / clc / adc idx /
  bcc L / inx / L: sta ptr1 / stx ptr1+1 / <value> / sta (ptr1)` (or
  `(ptr1),y` with Y = 0) becomes `ldx idx / <value> / sta S,x`; `idx` is a
  zero-page or absolute byte or a C stack byte (`lda (sp),y / tax`). The
  value code must not change X or `ptr1`, branch or have labels; X and
  `ptr1` must be dead after the store; `idx` must not be a hardware
  address. Only the address computation goes, so the store itself is not
  reordered.

Int arrays with a byte index (arraysum, `w[i] = k`) are not done: the
offset `2 * i` needs 9 bits, and an exact form is the 16-bit add that is
there now.

### 17.7 N6: the entry swap of zero-page parameters

A function whose parameters are promoted to the zplocals pool (G3) pushes
its last parameter from A/X and then swaps each parameter's stack slot with
its zero-page byte (`ldy #off / ldx #idx / jsr regswap1|2`, or the inline
1-byte form from `--codesize` 165). **`OptParamSwap`** does the swap of the
pushed parameter (stack offset 0) in A/X before the push:

```
ldx ZP / sta ZP / txa / jsr pusha                          ; 1 byte
ldy ZP / sta ZP / lda ZP+1 / stx ZP+1 / tax / tya / jsr pushax   ; 2 bytes
```

The frame is the same as before (the slot holds the old zero-page value,
zero page holds the parameter), so the caller, the epilogue that restores
zero page from the slots, recursion and inline assembly that reads
parameters by stack offset all see what they saw before. The 1-byte form
is 1–6 bytes shorter and 10–34 cycles faster per call (the larger numbers
against the `regswap1` call, the smaller against the inline swap); the
2-byte form is 3 bytes longer and about 54 cycles faster, so it only runs from
`--codesize` 165. Conditions: the push is the function's first
instruction, the offset-0 swap is the last in the chain of entry swaps,
and A, X and Y are not used after the chain (they hold different values
afterwards). Works for `regbank` (`register`, `--zp-locals 0`) as well as
`zplocals`.

A shorter exit was looked at and left: the epilogue already copies the
saved bytes back with `lda (sp),y / sta zp` and drops the frame with one
`incspN`, which is as short as the frame allows without changing the ABI.

### 17.8 Tests and measurements for N5 and N6

`narrow_ops.py` also pins `a[j] = a[j + 1]` and `prog[pc++]` as indexed
accesses and both entry swaps (the 2-byte one compiled at `--codesize 500`);
`corpus/narrow_ops.c` adds swaps, a byte-code interpreter with a jump table,
and promoted parameters in plain, `register` and recursive functions. Audit
on sim65: corpus clean, lynxsmith seeds 1–50 × 30 functions clean, all
shape tests and `hw_store_order.py --seeds 20` pass.

`-Ors` benchmarks (Δ against N1–N4, then against master ac781fd):

| bench | cycles | bytes | Δ cycles | Δ bytes | Δ cycles vs master | Δ bytes vs master |
|---|---:|---:|---:|---:|---:|---:|
| arraysum | 61971 | 369 | +0.3% | −13 | +0.3% | −13 |
| bubble | 311938 | 417 | −4.7% | −11 | −16.4% | −79 |
| crc16 | 176643 | 292 | 0.0% | 0 | −2.1% | −10 |
| fib | 376803 | 94 | 0.0% | 0 | 0.0% | 0 |
| fixmul | 35731 | 368 | 0.0% | 0 | −7.2% | −48 |
| interp | 227446 | 610 | −11.8% | −9 | −14.1% | −36 |
| sieve | 36955 | 146 | 0.0% | 0 | 0.0% | 0 |
| sprites | 357266 | 637 | 0.0% | 0 | −12.2% | −31 |
| strops | 62415 | 774 | 0.0% | 0 | −29.2% | −64 |
| xorshift | 36635 | 279 | 0.0% | 0 | −46.5% | −92 |
| **total** | **1683803** | **3986** | **−2.6%** | **−0.8%** | **−11.2%** | **−8.6%** |

arraysum's 13 bytes are N6 (its entry, and `regswap1` no longer linked);
its 178 extra cycles are most likely a layout effect: the only code change
is the shorter, faster entry of `sum`, which runs once, so the extra cycles
come from moved addresses (page crossings), not slower code. Against llvm-mos
`-Os`: 1.89× cycles, 1.56× bytes at `-Ors`; 1.80× / 1.51× at `-Oirs`
(1598356 cycles / 3852 bytes). The SDK examples' CODE is now 330 bytes
smaller than master (157646 → 157316), 144 of them from N5/N6; 17
programs shrink, breakout and tetris grow 3 bytes each (the 2-byte entry
swap).

## 18. S1–S5: byte multiplies, element addresses, long ops, in-place shifts, counters, carry signs

Igor (2026-12-21) asked what else could be optimised without breaking
existing code. The review compiled every C file of the SDK examples at the
examples' flags (`-Ors --codesize 500`) and counted the runtime calls left
in the output; the top items that keep the ABI, the runtime entry points and
user assembly as they are became S1–S5, and Igor asked for all five. Loop
rotation and trims of the zero-page-locals entry/exit code were offered
separately (they reshape every loop or every function for a smaller gain
per site) and are not done. G6–G8 and routing plain `*` to Suzy stay out:
each would break existing code (ABI, link-time frames, interrupt handlers
or user code that use Suzy's math registers).

The passes are in `compiler/cc65/coptinline.c`, each with an
`--disable-opt` name. All of them refuse numeric (hardware) addresses
(`CE_IsIOAccess`, design/LYNX_HW_REGISTER_ORDER_DESIGN.md), and every
transform checks that the registers and flags it leaves differently are not
read afterwards. Two helpers there, `NZLive` and `CarryLive`, are like
`NZUsedAt`/`CUsedAt` in `coptnarrow.c` but follow unconditional jumps and
treat a call, a tail jump or a return as "not read" — except a call to
`booleq` … `booluge`, which turn the flags into 0/1 and so read them.

### 18.1 S1: struct arrays with element sizes that are not a power of two

`scb[i].field` with a 23-byte SCB compiled to `jsr pusha0 / lda #$17 /
jsr tosmula0`: push the index, pop it again in the helper, then an 8×8
multiply loop. The examples had 93 of these (racer, invaders, raycaster,
tetris, breakout), and racer computed `rumbscb[b]` up to four times in a
row.

- **OptMulByte** (group 7, after the size passes that make `pusha0` and
  `tosmula0`): `jsr pusha0 (pushax) / lda op / jsr tosmula0 (tosumula0)`
  with `op` immediate, zero page or absolute becomes `ldy op / jsr mula0y`
  (`jsr mulaxy` for an int left operand). The new runtime entry points
  (`runtime/rt/mula0y.s`, `mulaxy.s`) set up `ptr1`/`ptr4` and jump into
  the existing code of `mul8.s` (`mul8x8`, `mul8x16a`, now exported), so
  the result is the same; only the stack traffic goes: about 90 cycles a
  call (arraysum: 100 calls of `mulaxy`, −9113 cycles) and 1–3 bytes a
  site. The low 16 bits of a product do not depend on
  signedness, so the signed and unsigned helpers are treated alike.
  `mul8x8` is unrolled since 2026-12-24: 53 bytes more in programs that link
  `mul8.s`, 5 of about 19 cycles less for each of the 8 bits (fixmul −7.2%).
- **OptAddrReuse** (group 7, before OptMulByte): an element address
  computed into `ptr1` — index loads, the multiply (the form above or
  `mulaxN`, N = 3, 5, 6, 7, 9, 10), `clc / adc #<(sym) / sta ptr1 / txa /
  adc #>(sym) / sta ptr1+1` — and the identical computation again further
  down the same straight-line code, with no label, branch, call, write to
  `ptr1` or write to the index in between, loses the second copy. The index
  must be a zero-page local or register variable (their address is never
  taken, so only a direct store changes them) or a byte on the C stack
  (`lda (sp)`, `ldy #n / lda (sp),y`; then any write that could reach the
  stack ends the search, except stores through `ptr1` itself, which go to
  the element). A, X, Y and the flags the second copy would have left must
  be unused. A global index is never reused: a store through any pointer
  might change it.
- **Inline shift-and-add was tried and dropped.** For a 23-byte element it
  is 39 bytes a site; allowed at `--codesize 500`, it made the examples'
  CODE 1.5 KB larger (racer +618, invaders +434). The constant factors
  where inline code is small (3, 5, 6, 7, 9, 10) already get `mulaxN` from
  the code generator.

### 18.2 S2: long operations with a constant or a byte

N3 inlined long ops whose left operand is a variable. What was left went
through `pusheax` and a `tos…eax` helper with the operand in EAX:

- **OptLongConst**: `jsr pusheax / <constant loads> / jsr tosaddeax`
  (`tossubeax`, `tosandeax`, `tosoreax`, `tosxoreax`), where the loads are
  immediates, transfers, `inx`-style steps and stores to `sreg` only and
  the register info knows all four bytes at the call. The left operand is
  still in EAX before the loads, so the push and the loads go and the
  operation is done on A, X, `sreg`, `sreg+1` in place (`[clc|sec] / op #b0
  / tay / txa / op #b1 / tax / lda sreg / op #b2 / sta sreg / … / tya`).
  Bytes that and/or/xor leave unchanged are skipped. The new code is
  inserted before the old is deleted, so a label on the push (a `?:`
  merging into it) moves onto the new code; an early version deleted first
  and left the label behind the operation, which `narrow_ops.c`'s
  `no_merge` caught as a divergence.
- **OptLongAddByte**: `jsr pusheax / [ldy op] / lda mem / ldx #$00 /
  jsr axulong / jsr tosaddeax` (ldx and lda in either order) becomes
  `[ldy op] / clc / adc mem / bcc L / inx / bne L / inc sreg / bne L /
  inc sreg+1 / L:` — the checksum loops' `sum = sum * 3 + a[i]`.
- **OptLongMulByte**: a long times a byte, `jsr pusheax / ldx #$00 / lda op
  / jsr tos(u)mul0ax` or, before the size passes, the constant form with
  `tos(u)muleax`, becomes `ldy op / jsr muleaxy`. The new helper
  (`runtime/rt/muleaxy.s`) is a 32×8 shift-and-add that loops only over the
  set bits of Y and needs no stack; the generic 32×32 helper it replaces
  runs 32 iterations.

### 18.3 S3: shifts of a variable written back, done in place

- **OptShiftInPlace** (group 1, before cc65 inlines shift helpers at high
  `--codesize`, and group 3): `lda v / ldx v+1 / jsr aslaxN (shlaxN,
  shraxN, asraxN)`, N = 1..4, where v is a zero-page local, register
  variable or static and both bytes of v are written again before either is
  read on the way on (followed through unconditional jumps, stopping at
  calls, returns and conditional branches; for a static, also at any
  indexed or indirect access), shifts v in memory (`asl v / rol v+1`;
  `lsr v+1 / ror v`; `lda v+1 / cmp #$80 / ror v+1 / ror v`) and then loads
  it. If it is stored straight back, the load and the store go too. The
  flags end as the helper leaves them (N/Z of the high byte, C the last bit
  out); only `tmp1` differs, so it must not be read afterwards. This is
  crc16's `crc = (crc << 1) ^ k` in both arms of the `?:`.
- **OptNoOpByte**: `lda #$00 / eor v (ora v) / sta v`, left by
  `v ^= (u16) b << 8`, does not change v and is removed (or becomes
  `lda v` if A or the flags are used).

### 18.4 S4: `while (n--)` on a 16-bit counter

**OptPostDecTest**: `lda v / ldx v+1 / sta regsave / stx regsave+1 /
jsr decax1 (or the inline sec / sbc #$01 / bcs / dex) / sta v / stx v+1 /
lda regsave / ora regsave+1 / bne T` becomes

    lda v / bne L / dec v+1 / L: dec v
    lda v / and v+1 / cmp #$FF / bne T

The old value was zero exactly when the new one is `$FFFF`, so n still ends
as `$FFFF` after the loop. Only done if A, X and `regsave` are unused on
both paths after the branch. 16 instead of 20 bytes, about 20 instead of 55
cycles.

Doing this turned up stale register information in N2: OptPtrPostInc
renamed operands from `regsave` to the pointer with `CE_SetArg`, which does
not recompute an entry's Use/Chg, so `lda (zplocals+30),y` still claimed to
read `regsave`. That was only conservative (it blocked OptPostDecTest in
crc16), but the entries now get their info refreshed.

### 18.5 S5: the sign of `c - byte` from the carry

`j < 63 - i` (N4 already branches on the flags) still built the high byte
of `63 - i` to test its sign: `pha / lda #$00 / sbc #$00 / tax / pla /
cpx #$00 / bne L` with `L: cpx #$80 / bcs T`. X is `$FF` exactly when the
carry of the low-byte subtract is clear, and from L always goes on to T, so
**OptCarrySign** replaces the seven instructions by `bcc T` when X and the
flags are unused on both paths. `txa` stands for `lda #$00` when the
register info knows X is zero; inside loops where it cannot prove that, the
pattern stays (the bubble benchmark's loop qualifies, the shape test's
variant of it shows the case that does not).

### 18.6 Tests and measurements

- `tests/compiler/inline_ops.py` pins the shapes (23-byte elements through
  `mula0y` with one address computation per iteration, also for a 5-byte
  element through `mulax5`; long × 3 through `muleaxy`, long + byte and
  long ^/& constant in place; crc16's in-place shift, `len--` and no
  `eor #0`; `63 - i` from the carry). `tests/compiler/corpus/inline_ops.c`
  (`t_inline_ops`) executes them at every level against the O0 and host
  oracles: element writes with the index, the pointer or an aliasing pointer
  changed in between, byte and int indexes, long constants with `$00`/`$FF`
  bytes and carries through all four, long × byte with 0, 1, 255 and signed
  negative longs, every shift kind on locals, statics and register
  variables (and kept when the old value is still read), counters on all
  three kinds of variable read after the loop, and `c - byte` compares with
  the byte above c.
- The audit gained a level, `Ocs` = `-Ors --codesize 500` (the SDK
  examples' flags, design/LYNX_COMPILER_AUDIT_DESIGN.md), since several
  passes see different code there.
- `byte_int_compare.py` and `promotion_fixes.py` were updated for the
  intended shape changes (no `eor` on the unchanged low byte; `mula0y` for a
  byte product).
- Audit on sim65: corpus clean at all five levels; lynxsmith seeds 1–50 ×
  30 functions clean; all shape tests and `hw_store_order.py --seeds 20`
  pass.

`-Ors` benchmarks (against master d6da3e5):

| bench | cycles | bytes | Δ cycles | Δ bytes | main pass |
|---|---:|---:|---:|---:|---|
| arraysum | 52858 | 386 | −14.7% | +17 | S1 (`k * i` through `mulaxy`) |
| bubble | 170400 | 285 | −45.4% | −132 | S2 (`sum * 3 + a[i]`), S5 |
| crc16 | 134625 | 265 | −23.8% | −27 | S3, S4 |
| fib | 376803 | 94 | 0.0% | 0 | |
| fixmul | 35731 | 368 | 0.0% | 0 | |
| interp | 227446 | 610 | 0.0% | 0 | |
| sieve | 36955 | 146 | 0.0% | 0 | |
| sprites | 357266 | 637 | 0.0% | 0 | |
| strops | 47718 | 747 | −23.5% | −27 | S2 (checksum loop) |
| xorshift | 36635 | 279 | 0.0% | 0 | |
| **total** | **1476437** | **3817** | **−12.3%** | **−4.2%** | |

arraysum's 17 bytes are `mulaxy` (20 bytes) linked for one call site.
Against llvm-mos `-Os`: 1.66× cycles, 1.49× bytes at `-Ors` (was 1.89× /
1.56×); 1.61× / 1.48× at `-Oirs` (1432260 cycles / 3780 bytes).

The SDK examples' CODE (38 map files) is 664 bytes smaller than master
(157316 → 156652): suzybench −303 (S2), racer −171, invaders −120,
breakout −62, raycaster −32 (S1), and five more shrink. Nine programs grow
by 2–17 bytes, mostly those with only one or two byte multiplies, which now
link `mula0y` or `mulaxy` (11 and 20 bytes) next to `mul8.s`.

## 19. S6, S7: loop conditions at the bottom, shorter exits, single extensions

Added 2026-12-23. As with N1-N6 and S1-S5 nothing changes for user code: the
calling convention, the runtime and the zero-page pool stay as they are. The
passes are in `compiler/cc65/coptloop.c`.

### 19.1 S6: loop conditions at the bottom

**OptLoopRotate** runs after the size passes, when loads and compares have
their final form. A `for` loop ends with a jump back to its condition:

    T:  lda v / cmp #n / bcs X / body / bra T / X:

The jump becomes a copy of the condition with the branch inverted:

        lda v / cmp #n / bcs X
    B:  body / lda v / cmp #n / bcc B
    X:

- The condition is up to six instructions without labels, ending in a branch
  to the instruction behind the jump. It is copied as it is and runs exactly
  as often as before, so it may also contain calls and hardware accesses.
- If nothing else jumps to T, `v` was stored with a known value right before,
  and the condition holds for it, the copy at the top goes. The search for the
  store stops at labels, branches, calls and stores that could hit `v`. If
  the body still uses A, the load stays.
- Without that, the code may grow by at most 5 bytes, and only if the branch
  back is short. For a long loop the gain is one cycle, so it has to be free.
- Conditions with more than one branch (16-bit compares) keep the jump:
  copying them costs 9 bytes or more.

### 19.2 Smaller passes

- **OptCmpZeroHigh**: two bytes compared as int end in `cmp op / txa /
  sbc #$00 / bcs L` with X zero. Zero minus zero minus the borrow returns the
  same borrow, so `txa / sbc` goes. It runs in the main group, while the
  register information still knows that X is zero.
- **OptReloadLocal**: `lda v / cmp op / bcs L / ldx #$00 / lda v` loads v once.
  Only for locals in zero page, which no interrupt handler can change.
- **OptLongExtend**: `jsr along / jsr axlong` extends the sign twice; the
  second call goes. `along` and `aulong` were also missing from the table of
  runtime helpers in `codeinfo.c`, so the compiler extended a signed char into
  X before calling `along`, which ignores X and sets it.

### 19.3 S7: exit code of functions with zero-page locals

With a return value to keep, restoring five bytes takes 17 bytes of code
either way, so it is now done without a loop (39 instead of about 90 cycles).
Doing the same for the save, or for six bytes, was tried and dropped: it made
the examples 141 bytes larger.

### 19.4 S8, strength reduction of `k * i`: not done

Replacing the multiply in a loop by a running sum needs proof that nothing in
the loop changes `i` or skips its increment, for every path through the body.
The peephole optimiser has no loop analysis that could give it. The sum also
needs two more zero-page bytes, which have to be saved and set up. A mistake
would be a silent miscompile, so it is not a safe optimisation here.

### 19.5 Tests and measurements

- `tests/compiler/loop_ops.py` pins the shapes.
  `tests/compiler/corpus/loop_rotate.c` executes loops that start below, at
  and above their limit, change the variable, `break`, `continue` and
  `return`, have calls in the condition, and store the start value through a
  pointer.
- `tests/compiler/natural_fuzz.py` with new seeds found two older bugs on the
  way (design/LYNX_NATURAL_FUZZ_DESIGN.md section 4).

`-Ors` benchmarks (against master cfdc704):

| bench | cycles | bytes | Δ cycles | Δ bytes |
|---|---:|---:|---:|---:|
| arraysum | 52148 | 386 | −1.3% | 0 |
| bubble | 170474 | 285 | 0.0% | 0 |
| crc16 | 130013 | 273 | −3.4% | +8 |
| fib | 376803 | 94 | 0.0% | 0 |
| fixmul | 35256 | 366 | −1.3% | −2 |
| interp | 227446 | 610 | 0.0% | 0 |
| sieve | 28463 | 144 | −23.0% | −2 |
| sprites | 357900 | 626 | +0.2% | −11 |
| strops | 47620 | 747 | −0.2% | −2 |
| xorshift | 36559 | 276 | −0.2% | −3 |
| **total** | **1462682** | **3807** | **−0.9%** | **−12** |

The time saved depends on how short the loops are: sieve's three loops are
nearly all condition. The SDK examples (38 programs) are 73 bytes smaller
in total; the largest changes are tetris −24 and setbpp +10.
