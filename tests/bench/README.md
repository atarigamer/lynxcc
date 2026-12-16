<!--
SPDX-License-Identifier: MPL-2.0

This Source Code Form is subject to the terms of the Mozilla Public License,
v. 2.0. If a copy of the MPL was not distributed with this file, You can
obtain one at https://mozilla.org/MPL/2.0/.

Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
-->

# Code-quality benchmarks

Small C programs (`progs/`) that measure what the compiler makes of typical
Lynx game code, in 65C02 cycles and bytes, optionally side by side with
llvm-mos. The measuring stick for the optimiser work in
`design/LYNX_LLVMMOS_GAP_DESIGN.md`.

```bash
make -C tests/emu/sim65
python3 tests/bench/bench.py                       # lynxcc -Ors
python3 tests/bench/bench.py --flags=-Oirs
python3 tests/bench/bench.py --baseline tests/bench/baseline-Ors.json
LLVM_MOS=/path/to/llvm-mos python3 tests/bench/bench.py   # + llvm-mos -Os
```

Each program defines `u32 bench(void)`, reads its inputs from volatile
globals and returns a checksum. Cycles are the difference between a build
that calls `bench()` twice and one that calls it once; bytes are the image
size with the program linked minus a driver that never calls it (so they
include the runtime helpers or libcalls it pulls in). Both compilers are
measured the same way; see the docstring in `bench.py`.

`baseline-Ors.json` is the committed lynxcc `-Ors` result. `tests/run.sh`
compares against it: cycle/byte deltas are printed, a changed checksum is a
miscompile and fails. Re-generate it with `--json` when an optimisation
lands, in the same commit.

The llvm-mos SDK is not vendored. Unpack a release from
github.com/llvm-mos/llvm-mos-sdk and point `LLVM_MOS` at it.
