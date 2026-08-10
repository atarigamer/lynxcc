<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: direct indexed access for signed-char arrays (peephole folds)

Scope: a code-generator *improvement* in the cc65 optimizer
(`compiler/cc65/coptptrload.c`, `compiler/cc65/coptptrstore.c`), turning the
"signed indexed access" quirk recorded (not fixed) by
`design/LYNX_MEMBER_ADDR_CAST_FIX_DESIGN.md` §4 and worked around in
`design/LYNX_RAYCASTER_DRAW_DESIGN.md` §9.5 into a supported, optimized
codegen shape. Proposed 2026-08-06 after the member-address fix's
verification surfaced the quirk; implementation and verification records in
§5–§6 below.

## 1. The quirk

Indexed accesses to static arrays only got the direct indexed form
(`lda/sta _sym,y`) when the access was unsigned-char:

```c
static signed char   ss[80];
static unsigned char us[80];

signed char   vs (unsigned char i) { return ss[i]; }   /* SLOW  */
unsigned char vu (unsigned char i) { return us[i]; }   /* fast  */
```

- `vu`: `ldy i / ldx #$00 / lda _us,y` — 3 instructions.
- `vs`: load the array address into A/X, `clc / adc i / bcc / inx`
  pointer-add, then `jsr ldaidx` — ~10 instructions plus a 6-cycle call into
  a 21-cycle helper (`runtime/rt/ldai.s`: `sta ptr1 / stx ptr1+1 / ldx #$00 /
  lda (ptr1),y / bpl / [dex] / rts`). ~40 cycles vs ~11 per access.

Probes established the decision rules:

- **Loads** are decided by the read's **result type**: casting an element of
  an *unsigned* array to `signed char` at the read loses the fold; a signed
  array read through an unsigned result type is impossible (the conversion
  happens after the load). `int`-destined reads of signed arrays pay even
  more: the promotion re-runs a second inline sign extension after `ldaidx`
  already returned the sign in X.
- **Stores** are decided by the array's **element type**: storing into a
  signed-char array falls back to pointer arithmetic even when the value is
  unsigned.
- Default `char` is *unsigned* in this compiler (`-j/--signed-chars` is
  opt-in and unused by every SDK build), so only explicit `signed char`
  arrays are affected.

The fallback is correct code — same address, same value — and the Lynx SDK's
differential audit never flagged it; it is a missed optimization, not a bug.
Before this change the raycaster example worked around it on its hot path by
routing cached step bytes through a zero-page `unsigned char` and keeping
`cstepX/cstepY` unsigned arrays holding two's-complement bytes
(design/LYNX_RAYCASTER_DRAW_DESIGN.md §9.5 items 1 and 5).

## 2. Root cause

Two independent mechanisms, both in the optimizer:

1. **Loads.** The pointer-load peepholes in `coptptrload.c` that fold an
   address-add + char dereference into the direct indexed form
   (`OptPtrLoad1`–`6`, `11`–`14`, `16`, `18`) all match only the
   zero-extending runtime helper `ldauidx`; the signed helper `ldaidx` has
   no counterpart. Their replacement sequences end in `ldx #$00` + a load
   (`lda label,y` or `lda (ptr1),y`), which is correct only for unsigned
   results: a signed fold must additionally sign-extend X (`bpl / dex`),
   which none of the 2.19-era patterns carry. (The int-sized folds in the
   same file match `ldaxidx` and are unaffected — an int load fetches both
   bytes, so element signedness changes no instruction there.)
2. **Stores.** The front end inserts a redundant sign extension into the
   *value* load when the element type is signed (`ldx #$00 / lda (sp),y /
   bpl / dex` before `jsr staspidx`); `OptPtrStore1`/`2`'s patterns expect
   the value load immediately followed by `ldy #$00 / jsr staspidx`, so the
   inserted pair breaks the match even though the store itself (`staspidx`)
   is sign-agnostic.

## 3. The change

Optimizer-only; no front-end, code-generator, or runtime change. Every
replacement is ABI-identical to what the unfolded code leaves in the
registers: A = value, X = sign extension ($00/$FF), Y preserved — exactly
what `ldaidx`/`staspidx` return.

### 3.1 Load folds (`coptptrload.c`)

Each of `OptPtrLoad1`, `2`, `3`, `4`, `5`, `6`, `11`, `12`, `13`, `14`,
`16`, `18` accepts `ldaidx` in addition to `ldauidx`. The signed variant
emits the same replacement as the unsigned one plus the sign-extension tail
anchored on the replacement's existing `ldx #$00`:

```asm
        ldx     #$00
        lda     ...,y           ; same operand as the unsigned replacement
        bpl     L
        dex
L:
```

- `OptPtrLoad3`/`4`/`18` yield the direct form `ldy idx / ldx #$00 /
  lda label,y / bpl / dex` — the shape the quirk denied.
- `OptPtrLoad12` (register-bank post-increment dereference) inserts
  `bpl / dex` immediately after the `lda (regbank+n),y` and before the
  pointer `inc` chain (the `inc` clobbers N, so the branch must precede
  it); its existing `CE_UseLoadFlags` → trailing `tay` logic is unchanged
  and still leaves flags-from-A last.
- `OptPtrLoad16` (bare `ldy … / jsr` pair) also folds the compact
  constant-offset shape `ldy #offs / jsr ldaidx` that member-address reads
  through struct pointers produce — the signed tail of the
  LYNX_MEMBER_ADDR_CAST_FIX_DESIGN.md repro.

### 3.2 Store folds (`coptptrstore.c`)

- `OptPtrStore1`/`2`: the pattern tolerates the optional `bpl M / dex / M:`
  sign-extension pair directly after the value load and **carries it over**
  into the replacement, immediately after that load. It is not dropped:
  `staspidx` leaves X unchanged, so the original sequence ends with X = the
  sign-extended stored value, observable when the assignment's value is
  reused in an enclosing expression; the replacement must end identically.
- `OptPtrStore3` (read-modify-write, `a[i] op= v`): accepts `ldaidx` beside
  `ldauidx`; the replacement's load gets the same `bpl / dex` tail before
  the suboperation, so compound arithmetic on signed elements sees the
  sign-extended value exactly as the unfolded code does.

### 3.3 Why peepholes and not codegen

By the time the load/store is emitted, the base-symbol context of
`arr[index]` is gone (the index was added as generic pointer arithmetic),
which is why the unsigned direct form is itself a peephole fold; extending
the existing patterns keeps the change reviewable per shape and leaves the
front end untouched. The sign-extension tail is already proven in-tree:
`Opt_tosaddax` (`coptstop.c`) emits the identical `bpl / dex` construction
for the signed stack-op shape.

## 4. Expected impact

Per access (65SC02 guaranteed-minimum cycles, repo cost-model conventions;
taken-branch/page-crossing +1 excluded):

| Shape | Before | After | Saved |
|---|---|---|---|
| load, zp/abs index (`OptPtrLoad3`) | ~36–38 | ~11 | ~25–27 cycles, ~8 bytes |
| load, stack index (`OptPtrLoad4`) | ~42–44 | ~15 | ~27–29 cycles |
| load, const offset via struct ptr (`OptPtrLoad16`) | ~27 | ~15 | ~12 cycles |
| `int`-destined signed load | ~50 (double sign-ext) | ~11–15 | ~35 cycles |
| store (address fold + carried sign-ext) | pointer-add + `staspidx` | `sta label,y` + pair | ~20 cycles |

At 4 MHz ≈ 6–7 µs per folded access. Exposure in the tree at the time of
writing (measured from the built `.s` files): 7 unfolded signed load sites —
`games/lander` (`_sintab`/`_costab`, per-frame trig), `games/tetris`
(`_kicks`), `games/racer` (`_curve` ×2), `games/sybil` (`_en_dir`) — and 0
in `libraries/`. The direct tree impact is therefore modest (low hundreds
of cycles per frame where hot); the strategic gain is that `signed char`
arrays with variable indexes no longer cost ~3× their unsigned twins, so the
raycaster §9.5 `stmp` style stops being a *requirement* for hot signed-byte
tables.

## 5. Verification

1. **Asm-shape test** (`tests/compiler/signed_indexed.py`, wired into
   `tests/run.sh`'s compiler stage beside `member_addr_cast.py`): pins the
   folded direct form for signed loads (zp index, stack index, struct-
   pointer constant offset) and signed stores, asserts the sign-extension
   tail is present, and asserts the unfolded signature (address-load +
   `jsr ldaidx` after a pointer-add) is gone from the folded bodies.
   Compiles with the freshly built `bin/cc65 -Ors --codesize 500` like the
   existing shape tests; skips (exit 0) when `bin/cc65` is absent.
2. **Execution coverage**: `tests/compiler/corpus/signed_index.c` — signed
   arrays exercised through variable and constant subscripts, reads into
   `signed char` and `int` destinations, stores of unsigned and signed
   values, and `op=` compound updates — runs in the audit at all four `-O`
   levels against the unoptimized and host-compiler oracles. The `i8`
   constant-subscript reads already added to `corpus/member_addr.c` cover
   the struct-pointer tail.
3. **No value drift**: the full differential audit
   (`design/LYNX_COMPILER_AUDIT_DESIGN.md`) at no-`-O`, `-O`, `-Oi`,
   `-Ors` on the headless GearLynx — every corpus function and the
   fixed-seed lynxsmith batch must agree across levels and with the host.
4. **No pixel drift**: rebuild toolchain + libraries + all examples with
   the changed compiler; the curated golden suite
   (`tests/integration/gearlynx_check.py`) must pass byte-identical — the
   folds change instructions, never values.
5. **The raycaster canary** stays byte-correct: its §9.5 verification
   shapes (zero `ldaidx` in `_cast_walls`, direct `lda _cstepX,y`) are
   re-checked on the rebuilt `raycaster.s`; the workaround stays in place
   (kept by choice, §6).

## 6. Follow-through

- `design/LYNX_MEMBER_ADDR_CAST_FIX_DESIGN.md` §4's "recorded, not fixed"
  quirk note and §5 bullet point here; the note keeps the root-cause
  analysis as history.
- `design/LYNX_RAYCASTER_DRAW_DESIGN.md` §9.5's quirk notes record that the
  compiler now folds signed indexed accesses; the `stmp` routing and the
  unsigned step arrays remain (reverting them would churn a verified example
  for zero pixel gain), but they are documented as no longer *required*.
- `doc/compilerbugs.html` is untouched: this page tracks wrong-code bugs,
  and the quirk never was one.
- The two-step style (read into an unsigned temp, cast) remains valid but,
  like the member-address workaround before it, is no longer required
  anywhere in the tree.
