<!--
SPDX-License-Identifier: MPL-2.0

This Source Code Form is subject to the terms of the Mozilla Public License,
v. 2.0. If a copy of the MPL was not distributed with this file, You can
obtain one at https://mozilla.org/MPL/2.0/.

Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
-->

# Tests

Automated verification for the Lynx Game Development SDK. This formalises the
practices that used to be ad-hoc (host math sweeps, GearLynx framebuffer 0-diff
checks) into a single repeatable gate, driven by `run.sh` and wired into CI.

CI also builds the host tools with Visual Studio (`build-windows.ps1`) and
compiles a small file with them. That build uses the macros that stand in for
the compiler's inline functions, which gcc and clang never see. To try them on
Linux or macOS, build in a copy of the tree with
`make -C compiler USER_CFLAGS=-DDISABLE_INLINE`.

```
tests/
├── run.sh          # entry point: unit, compiler, compiler audit, integration
├── unit/           # host-built C checks (no emulator) — always run
├── compiler/       # cc65 codegen regressions + the compiler audit
│   ├── member_addr_cast.py   # asm-shape-pinned ArrayRef regression
│   ├── signed_indexed.py     # asm-shape-pinned signed indexed folds
│   ├── promotion_fixes.py    # asm-shape-pinned uchar promotion + ?: fixes
│   ├── hw_store_order.py     # hardware registers stored low byte first
│   ├── uchar_index_offset.py # asm-shape-pinned arr[uchar ± const] fold
│   ├── byte_compare.py       # asm-shape-pinned inline 8-bit byte compares
│   ├── byte_int_compare.py   # asm-shape-pinned inline byte-vs-int compares
│   ├── zp_locals_tuning.py   # asm-shape-pinned zplocals promotion tuning
│   ├── narrow_ops.py         # asm-shape-pinned N1-N6 peephole passes
│   ├── inline_ops.py         # asm-shape-pinned S1-S5 peephole passes
│   ├── loop_ops.py           # asm-shape-pinned loop and extension passes
│   ├── sp65_check.py         # sp65 sprites decoded like Suzy does
│   ├── accepts.py            # source to accept, mistakes to report (ca65, cc65)
│   ├── preproc_fuzz.py       # random macros and #if expressions vs. host cc
│   ├── operand_types.py      # every operator with every operand type: no crash
│   ├── font_link_check.py    # only the fonts a program uses are linked
│   ├── natural_fuzz.py       # random programs with implicit conversions
│   ├── library_check.py      # library code vs. host libc / known results
│   ├── library/              # sources for library_check.py
│   ├── libc_random.py        # random C library calls vs. host libc
│   ├── audit.py              # CI stage: corpus + fixed-seed generator
│   ├── corpus/               # directed execution-checked test functions
│   │   └── known/            # repros for known, not-yet-fixed miscompiles
│   ├── gen/                  # lynxsmith and natsmith program generators
│   ├── harness/              # batch-cart builder, GearLynx runner, oracles
│   └── upstream/             # post-2.19 upstream fix mining (T6)
├── hardware/       # programs that use the hardware + all examples, on lynxrun
├── integration/    # boot examples on GearLynx, diff screenshot vs golden
├── bench/          # code-quality benchmarks (cycles/bytes, vs llvm-mos)
├── golden/         # committed reference screenshot hashes
├── emu/lynxrun/    # command line Lynx made from GearLynx (NOT shipped)
├── emu/gearlynx/   # the headless emulator + MCP harness (NOT shipped)
└── emu/sim65/      # vendored upstream sim65: CPU-only executor (NOT shipped)
```

## Running

```bash
make              # from the repo root: builds toolchain + libs + examples
make tests        # or directly: tests/run.sh

tests/run.sh --frames 120          # step longer before the integration capture
tests/run.sh lynxdemo suzy/spritetest   # integration: only these examples
```

`run.sh` runs the **unit** tests first — ordinary host programs that finish in
milliseconds and need nothing but a C compiler. Next come the **compiler**
codegen regressions: each script compiles a small repro with the freshly built
`bin/cc65` and pattern-checks the emitted assembly (they skip, exit 0, when
`bin/cc65` is not built). Currently: `member_addr_cast.py`, pinning the fix for
the 2.19-inherited ArrayRef bug where a constant subscript overwrote a struct
member's pending address offset (`((unsigned char*)&s->m)[1]` stored through
`s+1` — see `design/LYNX_MEMBER_ADDR_CAST_FIX_DESIGN.md`), and
`signed_indexed.py`, pinning the signed direct-indexed folds that gave
signed-char reads and stores of arrays the same `lda/sta _sym,y` shape the
unsigned path always had (`design/LYNX_SIGNED_INDEXED_FOLD_DESIGN.md`), and
`promotion_fixes.py`, pinning the `unsigned char` integer-promotion fixes and
the chained-ternary stack-offset fix reported from the Return to Sender game
(`design/LYNX_PROMOTION_FIXES_DESIGN.md`), and `hw_store_order.py`, which
compiles register-assignment repros and a fixed-seed random batch at every
`-O` level and fails if any 16-bit Suzy/Mikey register is stored high byte
first (`design/LYNX_HW_REGISTER_ORDER_DESIGN.md`), and `uchar_index_offset.py`,
pinning the direct indexed form for byte arrays indexed by an unsigned char
plus or minus a constant (`design/LYNX_LLVMMOS_GAP_DESIGN.md` G1), and
`byte_compare.py`, pinning inline 8-bit compares of two zero-extended bytes
(same design, G2), and `byte_int_compare.py`, pinning inline compares of a
zero-extended byte against a computed int and add/and/or/xor inlined past
an rhs store (same design, G4), and `zp_locals_tuning.py`, pinning that a
long local used only outside loops stays on the C stack rather than in the
zplocals pool, where every access is larger, and that a body starting with a
loop gets its parameters promoted (same design, sec. 14), and
`narrow_ops.py`, pinning byte-wide results of int arithmetic, zero-page
pointers used in place for `*p++`, inline long add/sub/and/or/xor,
branches on compare flags, byte-indexed array loads and stores without
`ptr1`, and the entry swap of zero-page parameters (same design, sec. 17),
`inline_ops.py`, pinning byte multiplies through `mula0y` with element
addresses computed once, long ops with a constant or a byte on EAX in place
or through `muleaxy`, 16-bit shifts done in place, `while (n--)` without
`regsave`, and the sign of `c - byte` taken from the carry (same design,
sec. 18), and `loop_ops.py`, pinning loop conditions tested at the bottom,
byte compares without the high byte, zero-page locals not loaded twice and
sign extension done once (same design, sec. 19). `sp65_check.py` runs with this group: it converts random images with
`sp65` and decodes them the way Suzy does, including the last-pixel bug.
`accepts.py`, `preproc_fuzz.py` and `operand_types.py` run last in the group. The first has assembler source whose bytes are compared, and
mistakes in assembler and C source that must give one clear message.
`preproc_fuzz.py` compares the output of `cc65 -E` for random macros with the
host's `cc -E`, and random `#if` expressions with a host program (`--seeds A-B`
for other ones), and
`operand_types.py` compiles every operator with every combination of operand
types: wrong ones must give an error, never an internal error.

Then comes the **compiler audit** (`design/LYNX_COMPILER_AUDIT_DESIGN.md`):
`audit.py` builds batch carts of self-checking test functions — the directed
corpus in `compiler/corpus/` plus a fixed-seed batch from the `lynxsmith`
generator — at every optimization level (no `-O`, `-O`, `-Oi`, `-Ors`, and
`-Ors --codesize 500` as the examples are built), runs
each build on headless GearLynx — or, when GearLynx or its BIOS is absent
(CI, cloud sessions), on the vendored upstream `sim65` in `emu/sim65/`
(Suzy-operator files are skipped there) — and compares the per-function CRC
tables. A batch that does not fit into Lynx memory is run in halves.
The unoptimized build is the oracle; a host-compiled twin of the same sources
is the second oracle. Any level diverging from the oracle is a compiler bug.
Repros for known, not-yet-fixed miscompiles live in `corpus/known/` with a
`known-bug` marker: the harness reports them as XFAIL and flags the marker as
stale once they start passing (see `compiler/upstream/FIXES.md` for the
classification of mined upstream fixes). A static scan of the kept `.s` files
also asserts generated code never addresses the hardware pages `$FC00-$FDFF`
unless the source did. Larger runs go straight through the tools:

```bash
python3 tests/compiler/gen/lynxsmith.py --seed 99 --funcs 40 --out /tmp/s99
python3 tests/compiler/harness/differential.py --bisect /tmp/s99/fs99_{0..9}.c
```

lynxsmith also generates pointer-walk loops over page-crossing buffers
(`--no-ptr` turns them off). A whole 40-function seed no longer fits in one
build at no `-O`, so pass about 10 files at a time on sim65 (6 on GearLynx).

Then come **random programs with implicit conversions** (`natural_fuzz.py`,
`design/LYNX_NATURAL_FUZZ_DESIGN.md`), whose expected results come from the
generator's own interpreter with 16-bit `int`, and `library_check.py`, which runs
C library, arithmetic, decompression and sound player code. `libc_random.py`
makes random calls of `printf`, `scanf`, `strtol`, string, memory, sorting and heap
functions and compares them with the host's (`--seeds A-B` for more). All
execute on `sim65`.

Then the **benchmarks** (`bench/`, see its README): ten small programs
compiled at `-Ors`, run on `sim65` for cycles and bytes, with checksums
pinned against `bench/baseline-Ors.json` (a changed checksum fails; cycle
and byte deltas are informational). They are the yardstick for the optimiser
work in `design/LYNX_LLVMMOS_GAP_DESIGN.md`.

Then the **hardware** tests (`design/LYNX_HARDWARE_TEST_DESIGN.md`).
`hardware_check.py` runs small programs for the cartridge, EEPROMs, ComLynx, Suzy
math, sprites, sound, screen and multicart loader on `lynxrun`, and
`examples_check.py` compares the screens of all examples and of the starter
projects (`templates/basic`, `examples/standalone`) with `golden/lynxrun.txt`, starting from two different memory contents. `run.sh` builds
`lynxrun` itself: the first run downloads the GearLynx sources (needs git, network
and a C++ compiler, but no BIOS). Without network these tests print `SKIP`.

Last are the **integration** tests, which boot each built example `.lnx` on
the headless GearLynx emulator, step a fixed number of frames with no input,
screenshot, and compare a SHA-256 of the PNG against `golden/`.

## The emulator is optional

GearLynx, its SDL libraries and the Lynx BIOS are **not shipped** (see
`emu/gearlynx/README.md`). When any are missing the integration step prints
`SKIP` and exits 0, so CI runners without the emulator stay green on the unit
tests. Locally — and in the sandbox where GearLynx is present — the integration
tests run for real.

## Regenerating goldens

The golden hashes are tied to the example binaries **and** the pinned emulator
build. When you intentionally change an example's output (or bump GearLynx),
refresh them:

```bash
python3 tests/integration/gearlynx_check.py --update
```

Review the diff before committing — a changed hash with no intended visual
change means a real regression.

## Not shipped

`emu/gearlynx/` is a developer/CI tool and is excluded from SDK release
artifacts (`design/LYNX_SDK_LAYOUT_DESIGN.md` sec. 11); the whole `tests/` tree
is omitted from `make install`/`zip`.
