<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: random programs with implicit conversions, and the 2026-12-22 review

This document describes the second random-program generator (`natsmith`), the
checks of library and tool code added with it, and the bugs that the review of
the whole code base on 2026-12-22 found. The short list for users is
`doc/compilerbugs.html`.

## 1. Why a second generator

`lynxsmith` (`design/LYNX_COMPILER_AUDIT_DESIGN.md`) is checked against a host
compiler, whose `int` has 32 bits. Its programs must therefore cast every
intermediate result to a fixed-size type. That hides a whole class of code: the
integer promotions and usual arithmetic conversions of ordinary C, and values
that are used directly as a condition (`if (--i)`, `if (i = c)`,
`if (f () & 0xFF)`). Real programs are full of both.

`tests/compiler/gen/natsmith.py` writes code the way people do, with few casts,
and has its own oracle: an interpreter in the generator that evaluates each
statement with 16-bit `int` and 32-bit `long`. The expected result is part of
the test. No host compiler is involved.

An object can also be reached through a choice between two addresses
(`*(c ? &a : &b)`, node `sel`), as in `*(c ? p : &a[i]) += v`. This was added on
2026-12-23, so a seed gives another program than before that day.

Undefined behaviour (signed overflow, division by zero, a shift count or index
out of range) is avoided: when the interpreter meets it, the generator changes the
program and starts again. What the standard leaves to the compiler is modelled
after lynxcc.

Since 2026-12-23 the programs also contain signed bit-fields, `(&a[k])[i]`, mixed
`&&` and `||` without parentheses, shift counts with side effects, and pointers
that are moved by bytes over arrays of more than 255 bytes. A seed gives another
program than before each time the generator changes.

## 2. Running it

`tests/compiler/natural_fuzz.py` compiles a range of seeds at several levels and
runs them on `sim65`:

```bash
python3 tests/compiler/natural_fuzz.py                      # the batch of run.sh
python3 tests/compiler/natural_fuzz.py --seeds 20000-21000  # END is not included
python3 tests/compiler/natural_fuzz.py --reduce 10283:Ors   # shrink a failure
```

`--llvm-mos DIR` compiles each reduction step with llvm-mos too, which has the
same type sizes, so that a mistake in the interpreter isn't taken for one in the
compiler. Programs too large for a level are counted as skipped.

## 3. Library and tool checks

- `tests/compiler/library_check.py` (and `libc_random.py`, with random calls) runs library code on `sim65`: C library calls
  whose output is compared with the host C library, `malloc` and `realloc` with
  sizes close to 64 KB, the `cc65.h` arithmetic,
  decompressors and checksums against precomputed values, and the sound player
  with two tunes at once.
- `tests/compiler/sp65_check.py` decodes sprites from `sp65` the way Suzy does
  (`design/LYNX_SPRITE_PADBYTE_DESIGN.md`).

## 4. Compiler bugs found

All but one or two are inherited from cc65 2.19. The directed shapes are in
`tests/compiler/corpus/implicit_convert.c`; the master compiler of that day fails
it at every level, including without `-O`.

| Where | Source | What went wrong |
|---|---|---|
| `expr.c`, `typeconv.c` | `c /= (u16)14`, `i >>= u`, constant casts, constant folding, compares of a constant | The operation ran in the type of the left side, or a folded value was not reduced to its type |
| `expr.c` | `!x`, `a && b`, `a \|\| b` | The result had the type of the operand instead of `int` |
| `expr.c`, `assignment.c`, `loadexpr.c` | Bit-fields: `s.g += n`, `if (s.g)`, `++s.g` | Neighbouring fields were changed, or only one byte of a field that crosses a byte was tested |
| `expr.c` | `((0 != 1) << 9) ? a : b` | A folded comparison was marked as tested, so only the low byte of the constant counted |
| `expr.c` | `arr[sc >= 255]` with a byte array | The subscript was constant but had code in front, and was used as an address |
| `codegen.c` | `sc /= 2` with `sc == -1` | The 8-bit rounding step did not carry into X, result -128 (lynxcc's own fix of 2026-07-19 was incomplete) |
| `shiftexpr.c` | `(x << 0) + y` | The operand was marked as loaded although its load had been removed |
| `coptcmp.c`, `copttest.c` | `if (--i)`, `if (i = c)` | A label moved to the wrong instruction; the store was removed |
| `coptcmp.c` | A jump to another function after a constant compare | The compiler crashed |
| `coptcmp.c` | `g += b` with a `b` whose value is known (`--static-locals`) | A constant compare was removed although the addition behind the branch relied on its carry |
| `coptcmp.c`, `coptneg.c` | A boolean that is also used after the branch | A/X were assumed to be dead |
| `coptind.c` and others | `if (f () & 0xFF)`; loads before a run of stores | The flags were needed later, or never described A (after a function call) |
| `coptstop.c` | `0 - (v = 1)`, `0 - g++`, `x - (c ? y : y)`, `ldaxysp` with one half still in use | An operand was read from memory again although it had changed, or was removed while in use |
| `coptstop.c` | A loop condition between a load and a push | The load was removed although the code at the branch target still used the register |
| `coptstop.c` | A 16-bit store through a pushed address | The inlined `staxspidx` left 0 in Y instead of the offset, which later code reused |
| `codeseg.c` | A zero branch that is a jump target | X was assumed to be zero on both paths |
| `expr.c` | `s.g *= 65536L` | The constant was not reduced to 16 bits, and the multiply became a shift by zero |
| `coptptrload.c` | `a[c ? i : j]` with a byte array | The high byte of the index was loaded again from the variable of one arm, although both arms join there |
| `coptptrload.c`, `coptptrstore.c` | `*(c ? p : &a[i])`, read or written | The addition in one arm and the access behind the join were folded into `a,y`, for both arms |
| `coptptrstore.c` | `*(c ? p : q) += v` with `q` in zero page | The load of `q` in front of the join was taken for the address of both arms |
| `coptshift.c` | `(c ? x : a + b) >> 4`, `/ 16U` | The shift behind the join used the carry of the addition as bit 8, also for the other arm |
| `coptstore.c`, `coptshift.c` | `w = *(u8*)p` where `p` points to the high byte of `w`; `(u16)*q + v` | `OptStore5` wrote the high byte before the load that still needed it, or into the pointer of that load |
| `expr.c`, `coptcmp.c`, `coptneg.c` | `a == 1 \|\| b == 2 && c == 4` without parentheses | The `&&` result was tested twice, and the boolean conversion before the second test had been removed |
| `coptcmp.c` | A 16-bit signed compare in front of an addition | `OptCmp9` removed the `asl` whose carry the code behind the branch still used |
| `expr.c` | `p += b` with a byte `b` | The offset was scaled in 8 bits |
| `expr.c` | `(&local)[i]` | The value of the variable was taken for its address |
| `coptptrload.c` | `(&a[0])[0]--` with a local array | `OptPtrLoad14` and `OptPtrLoad15` read through `sp` behind a `pushax`, which moves `sp` |
| `coptptrstore.c` | `(&a[0])[4] = v` with a local array | `OptPtrStore2` took the offset of the array on the stack for the index and dropped the real one |
| `coptstop.c` | `(p->x = k) + 5` with a local `k` | The load of `k` was repeated with its old offset although `staxspidx` had moved the stack pointer since |
| `coptstop.c` | `(k >> 13) ^ k` with a local `k` | `AdjustStackOffset` put a `ldy` between `lda (sp),y` and the `bpl` of the sign extension, which then always branched |
| `expr.c` | `longVar + (f (), 5)`, `*(u8*)0xFC00 + longVar` | `typeadjust` took an operand that is in a register or in memory for a constant and did not extend it |
| `stdfunc.c` | `strcmp (local, "")` | A misplaced parenthesis: the stack offset was always 1 |
| `codeinfo.c` | Runtime helpers | The table did not say that they change `tmp1` or Y |
| `expr.c` | `f ().c + 1`, `div (a, b).quot` | A `char` member of a struct in A/X kept the byte next to it as its high byte, and a wrong check stopped the compiler for members behind the first. Found by `corpus/struct_return.c`, not by the generator |

Rules for new optimiser steps that follow from these:

- `CS_DelEntry` moves labels forward to the next instruction. Insert the
  replacement after the old code, then delete the old code.
- Ask `LoadFlagsNeeded (S, I)`, not `CE_UseLoadFlags (next)`: stores, pushes and
  `clc` keep N and Z for an instruction further on.
- `INC`, `DEC`, `ASL`, `TRB` and similar on memory do not have `OF_STORE`.
- After `JSR` of a C function N and Z say nothing about A.
- `OptJumpTarget2` lets `bcc`/`bcs` skip a `clc`/`sec`, so an `adc` at a label may
  take its carry from the compare. Look for that before a compare is removed.
- Before a boolean helper or compare is replaced, check `RegAXUsed` behind the
  branch.
- A pattern such as `bcc L / inx / L: ...` that also replaces the entry at `L`
  must check `CE_SkipsTo (Branch, Target)`: another jump to `L` brings its own A,
  X and carry. Without this, the join of a `?:` is folded into one of its arms.
  The same goes for a pass that looks back at the instructions in front of the
  first entry: that entry must not have a label then.
  (`coptcmp.c` `OptCmp9` has the same check, no source that needs it is known.)
- Before a boolean conversion in front of a branch is dropped, ask
  `BranchFlagsNeeded (S, I)`: the code on either side may test Z again.
- A `ldy` or `ldx` that is put back behind an instruction changes N and Z. Ask
  `LoadFlagsNeeded` first, and set the flags again (`ora #$00`) if they are used.
- `(sp),y` means something else behind `pushax`, `pusha` and every other call that
  moves the stack pointer. Don't move an access through `sp` over a call.
- When a pattern ends in `ldy #$00`, check that it is zero. A constant index may be
  folded into it.
- Before a store is moved over another access, ask `CE_StoreMayHit (Store, Access)`.
- `LoadExpr` clears the lazy-conversion flags of the `ExprDesc`. Code that removes
  the load and evaluates the expression again must restore a saved copy.

## 5. Interrupts

`IRQStub` read `INTSET` after the handlers had run and acknowledged everything
it saw. An interrupt that arrived after its own handler had looked was cleared
without being handled, for example the vertical blank during the 240 Hz sound
interrupt, which delays a page flip by a frame. The stub now latches `INTSET` in
`irqpend` on entry, handlers test `irqpend`, and only those bits are acknowledged.
