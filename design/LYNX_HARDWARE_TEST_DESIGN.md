<!--
SPDX-License-Identifier: MPL-2.0

This Source Code Form is subject to the terms of the Mozilla Public License,
v. 2.0. If a copy of the MPL was not distributed with this file, You can
obtain one at https://mozilla.org/MPL/2.0/.

Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
-->

# Tests that use the Lynx hardware

Status: implemented (2026-12-23).

## 1. Why

`sim65` runs a 65C02 and nothing else, so code that uses Suzy, Mikey, the cartridge
or an EEPROM was only covered by screenshots of a few examples on GearLynx,
which needs a BIOS and does not run in CI. Bugs in those parts stayed.

## 2. Parts

| Path | Role |
|------|------|
| `tests/emu/lynxrun/` | command line Lynx: the GearLynx core, downloaded and pinned, with the SDK's test boot ROM (`tools/bootrom/`) |
| `tests/hardware/src/` | test programs in C and `hw.h`/`hw.c`, which record results |
| `tests/hardware/hardware_check.py` | builds and runs them, checks results and frame buffers |
| `tests/hardware/examples_check.py` | runs all examples and starter projects and compares their screens |
| `tests/golden/lynxrun.txt` | the hashes of those screens |

A test program writes its results to memory and ends with a marker; lynxrun stops
there and dumps the memory, which the script compares with values it computes
itself. Every program is built without optimisation and with
`-Ors --codesize 500`, like the examples.

- **cart, eeprom, serial, suzymath**: reads and seeks, all three EEPROM types over
  their address range, ComLynx through its own echo, signed and unsigned math.
- **sprites**: random images through `sp65` (literal, packed, shaped) and `sprpck`,
  drawn by Suzy and compared pixel by pixel.
- **screen, sound, multicart**: pages, frame rates, clock, keys; play, stop and
  pause; games of a cart with 45.
- **examples** and starter projects (`templates/basic`, `examples/standalone`; built by
  the check itself, as `make examples` does not build them): 200 frames without
  input, twice, with different memory contents at power-on. A difference between the
  two means that something reads memory it never wrote.

## 3. Rules

- The emulator is never committed or shipped (GPL-3.0). `tests/run.sh`
  downloads the pinned sources on the first run and builds lynxrun, so every
  `make tests` includes these tests. It skips them only when the download fails;
  a build error fails the run. CI builds lynxrun in a step of its own, where a
  failed download is an error too.
- A deliberate change of an example needs `examples_check.py --update`; look at the
  picture first (`--shots DIR`).
- The emulator is not the console. What it doesn't model, such as parity errors in
  the ComLynx MARK and SPACE modes, follows the hardware description and is not
  proven by these tests.
