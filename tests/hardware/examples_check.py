#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Run every example and starter project on lynxrun and compare its screen with a recorded hash.

Usage: examples_check.py [--update] [--shots DIR] [name ...]

Each example runs twice, with different memory contents at power-on: a
difference means that it, or the runtime, uses memory it never wrote. The hash
is that of the screen after FRAMES frames without input (tests/golden/
lynxrun.txt). A deliberate change of an example needs --update; look at the
picture first, --shots writes them all to a directory.

The starter projects (STARTERS) are not part of "make examples", so they are
built here, in a temporary directory.

Skips (exit 0) if the examples or tests/emu/lynxrun are not built.
"""

import argparse
import concurrent.futures
import glob
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
RUN = os.path.join(ROOT, "tests", "emu", "lynxrun")
GOLDEN = os.path.join(ROOT, "tests", "golden", "lynxrun.txt")
FRAMES = 200
# Projects to copy out of the SDK, with their own Makefile
STARTERS = ("examples/standalone", "templates/basic")


def screen(rom, seed, png):
    subprocess.run([os.path.join(RUN, "lynxrun"), "-b", os.path.join(RUN, "boot.rom"),
                    "-f", str(FRAMES), "-r", str(seed), rom, "-s", png],
                   check=True, stdout=subprocess.DEVNULL)
    with open(png, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def build(project, directory):
    """Build a starter project outside the source tree, return its ROM"""
    base = os.path.join(directory, project.replace("/", "__"))
    shutil.copy(os.path.join(ROOT, project, "src", "main.c"), base + ".c")
    subprocess.run([os.path.join(ROOT, "bin", "cl65"), "-Ors", "--codesize", "500",
                    "-o", base + ".lnx", base + ".c"],
                   check=True, env=dict(os.environ, CC65_HOME=ROOT))
    return base + ".lnx"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--update", action="store_true")
    parser.add_argument("--shots")
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    top = os.path.join(ROOT, "examples")
    roms = {os.path.relpath(p, top)[:-4]: p
            for p in glob.glob(os.path.join(top, "**", "*.lnx"), recursive=True)}
    if not roms or not all(os.path.exists(os.path.join(RUN, f))
                           for f in ("lynxrun", "boot.rom")):
        print("examples_check: SKIP (examples or tests/emu/lynxrun not built)")
        return 0
    golden = {}
    if os.path.exists(GOLDEN):
        with open(GOLDEN) as f:
            golden = {name: digest for digest, name in (line.split() for line in f)}
    failed = 0
    with tempfile.TemporaryDirectory() as tmp, \
            concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        roms.update((p, build(p, tmp)) for p in STARTERS)
        names = sorted(args.names or set(roms) | set(golden))
        shots = args.shots or tmp
        jobs = {(name, seed): pool.submit(
                    screen, roms[name], seed,
                    os.path.join(shots, f"{name.replace('/', '__')}-{seed}.png"))
                for name in names if name in roms for seed in (1, 2)}
        for name in names:
            if name not in roms:
                print(f"FAIL {name}: not built")
                failed += 1
                continue
            first, second = jobs[name, 1].result(), jobs[name, 2].result()
            if first != second:
                print(f"FAIL {name}: the screen depends on the memory at power-on")
                failed += 1
            elif args.update:
                golden[name] = first
            elif first != golden.get(name):
                print(f"FAIL {name}: the screen has changed" if name in golden
                      else f"FAIL {name}: no recorded screen, see --update")
                failed += 1
    if args.update:
        with open(GOLDEN, "w") as f:
            f.writelines(f"{digest}  {name}\n" for name, digest in sorted(golden.items()))
    print(f"examples_check: {len(names)} examples, "
          + (f"{failed} FAILED" if failed else "OK"))
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
