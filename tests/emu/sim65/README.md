<!--
SPDX-License-Identifier: MPL-2.0

This Source Code Form is subject to the terms of the Mozilla Public License,
v. 2.0. If a copy of the MPL was not distributed with this file, You can
obtain one at https://mozilla.org/MPL/2.0/.

Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
-->

# sim65 — cycle-counting 65C02 simulator for compiler tests

A CPU-only executor for compiled C, so the compiler audit and the
code-quality benchmarks run anywhere (CI, cloud sessions) without GearLynx or
a Lynx BIOS. See `design/LYNX_LLVMMOS_GAP_DESIGN.md` §4.

```
src/         upstream cc65 sim65, vendored unmodified (zlib licence, header
             in each file) from github.com/cc65/cc65 @ 02647328e9d1
Makefile     builds ./sim65 against this tree's compiler/common
sim.cfg      ld65 config: sim65 header, image at $0200, C stack below $FFC0,
             zero page split like the Lynx configs (zplocals pool at $E0-$FF)
simcrt0.s    startup + sim65 header; replaces the Lynx crt0, exits through
             the paravirt hook, exports sim_write (paravirt write)
sim.h        sim_write/exit prototypes and the cycle-counter registers
```

Everything except the startup comes from `lib/lynx.lib`, so the code under
test calls exactly the runtime a Lynx build links. What sim65 cannot do:
there is no Suzy or Mikey, so programs that use the Suzy operators
(`!*` `!/` `!%`) or touch hardware still need GearLynx
(`cartbuild.needs_suzy()` filters both out of sim batches: Suzy operator
files, and files marked `hw-ok`).

```bash
make -C tests/emu/sim65          # tests/run.sh does this for you
python3 tests/compiler/harness/differential.py --backend sim file.c ...
python3 tests/bench/bench.py
```

`sim65 -c image` prints the executed cycle count, which the benchmarks use.
The counts are textbook 65C02 instruction timings. They do not model the
Lynx bus (Mikey's page-mode DRAM, Suzy and video DMA), so they compare code
quality, not wall-clock time on hardware.
