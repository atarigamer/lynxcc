#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
sim65 executor for audit batches (design/LYNX_LLVMMOS_GAP_DESIGN.md sec. 4).

The cloud/CI alternative to emurun.py: runs a batch built with
cartbuild.build(..., backend="sim") on the vendored upstream sim65 (65C02
mode) and parses the result table the driver writes to stdout. Executes
everything except the Suzy hardware operators and files marked "hw-ok"
(direct hardware register use), which cartbuild.needs_suzy() filters out
before a sim batch is built.
"""

import os
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
SIM65 = os.path.join(ROOT, "tests", "emu", "sim65", "sim65")

# Generous bound on simulated cycles: the 4 MHz Lynx runs ~240k cycles per
# 60 Hz frame, so this matches the GearLynx runner's 3600-frame budget.
MAX_CYCLES = 240000 * 3600


def sim_available():
    return os.access(SIM65, os.X_OK)


def run_cart(build, max_frames=None):
    """Execute one sim batch. Returns the list of 32-bit CRCs in function
    order. Raises if the program does not finish or prints a short table."""
    r = subprocess.run([SIM65, "-x", str(MAX_CYCLES), build["rom"]],
                       capture_output=True)
    raw = r.stdout
    want = 4 * len(build["names"])
    if r.returncode != 0 or len(raw) != want:
        raise RuntimeError("sim65 %s: exit %d, %d of %d result bytes\n%s"
                           % (build["rom"], r.returncode, len(raw), want,
                              r.stderr.decode(errors="replace")))
    return [raw[i] | (raw[i + 1] << 8) | (raw[i + 2] << 16)
            | (raw[i + 3] << 24) for i in range(0, len(raw), 4)]
