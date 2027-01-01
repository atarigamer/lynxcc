#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

#
# CI / local entry point for the Lynx Game Development SDK test suite.
#
# Order:
#   1. unit/        host-built arithmetic checks — always run, no emulator.
#   2. compiler/    codegen regressions: compile repro C with the built
#                   bin/cc65 and pattern-check the emitted asm. SKIPS (exit 0)
#                   if bin/cc65 is not built.
#   3. compiler audit: differential -O testing, executed on GearLynx when
#                   present, else on the vendored sim65 (tests/emu/sim65).
#   4. random programs with implicit conversions, and library code checked
#                   against known results. Both execute on sim65 and SKIP
#                   when it is not built.
#   5. bench/       code-quality benchmarks on sim65: cycles + bytes per
#                   program, checksums pinned against the committed baseline.
#   6. hardware/    programs that use the Lynx hardware and all examples on
#                   lynxrun, a command line Lynx. Built here; the first run
#                   downloads the GearLynx sources. SKIPS without network.
#   7. integration/ boot the built examples on headless GearLynx and diff a
#                   screenshot against tests/golden/. SKIPS itself (still exit 0)
#                   when the emulator or BIOS is absent, so CI without GearLynx
#                   stays green on the unit gate alone.
#
# The examples must already be built (the top-level `make` does this before
# `make tests`); the integration step reports a hard failure if a .lnx is
# missing.
#
# Usage: tests/run.sh [--frames N]   (extra args pass through to the
#        integration driver, e.g. --frames 120 or a list of example names)
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "== unit =="
make -C "$HERE/unit"

echo
echo "== compiler =="
python3 "$HERE/compiler/member_addr_cast.py"
python3 "$HERE/compiler/signed_indexed.py"
python3 "$HERE/compiler/promotion_fixes.py"
python3 "$HERE/compiler/forkdiff_t5.py"
python3 "$HERE/compiler/hw_store_order.py"
python3 "$HERE/compiler/uchar_index_offset.py"
python3 "$HERE/compiler/byte_compare.py"
python3 "$HERE/compiler/byte_int_compare.py"
python3 "$HERE/compiler/zp_locals_tuning.py"
python3 "$HERE/compiler/narrow_ops.py"
python3 "$HERE/compiler/inline_ops.py"
python3 "$HERE/compiler/loop_ops.py"
python3 "$HERE/compiler/sp65_check.py"
python3 "$HERE/compiler/accepts.py"
python3 "$HERE/compiler/preproc_fuzz.py"
python3 "$HERE/compiler/operand_types.py"
python3 "$HERE/compiler/font_link_check.py"

echo
echo "== compiler audit =="
# Differential-optimization audit: directed corpus + fixed-seed lynxsmith
# batch, executed per -O level on headless GearLynx (skips execution when
# the emulator is absent). See design/LYNX_COMPILER_AUDIT_DESIGN.md and
# tests/compiler/harness/. Without GearLynx it executes on sim65, built here
# from the vendored upstream source once the toolchain (wrk/common) exists.
if [ -f "$HERE/../wrk/common/common.a" ]; then
    make -s -C "$HERE/emu/sim65"
fi
python3 "$HERE/compiler/audit.py"

echo
echo "== random programs and library checks =="
# Programs full of implicit conversions, checked against the generator's own
# interpreter (design/LYNX_NATURAL_FUZZ_DESIGN.md), and library code checked
# against the host C library and precomputed results. Both run on sim65.
python3 "$HERE/compiler/natural_fuzz.py"
python3 "$HERE/compiler/library_check.py"
python3 "$HERE/compiler/libc_random.py"

echo
echo "== benchmarks =="
# Cycles/bytes per program at -Ors on sim65 (design/LYNX_LLVMMOS_GAP_DESIGN.md).
# Deltas against the committed baseline are informational; a changed
# checksum is a miscompile and fails the stage.
python3 "$HERE/bench/bench.py" --flags=-Ors --baseline "$HERE/bench/baseline-Ors.json"

echo
echo "== hardware =="
# Programs that use the cartridge, EEPROM, ComLynx, sound, math and sprite
# hardware, and the screens of all examples, on lynxrun (tests/emu/lynxrun).
# The first run downloads the GearLynx sources and compiles them. Only a failed
# download skips these tests: an error in the build is an error of the test run.
if [ ! -x "$HERE/../bin/ca65" ] || [ ! -x "$HERE/../bin/ld65" ]; then
    echo "SKIP: toolchain not built"
elif make -s -C "$HERE/emu/lynxrun" fetch; then
    make -s -j"$(getconf _NPROCESSORS_ONLN)" -C "$HERE/emu/lynxrun"
    python3 "$HERE/hardware/hardware_check.py"
    python3 "$HERE/hardware/examples_check.py"
else
    echo "SKIP: the GearLynx sources for tests/emu/lynxrun could not be downloaded"
fi

echo
echo "== integration =="
python3 "$HERE/integration/gearlynx_check.py" "$@"

echo
echo "all tests passed"
