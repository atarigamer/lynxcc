#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Code-quality benchmarks: lynxcc (cc65) against llvm-mos
(design/LYNX_LLVMMOS_GAP_DESIGN.md sec. 4).

Every program in progs/ defines `u32 bench(void)`. For each compiler the
program is linked twice, once calling bench() once and once calling it
twice, and run to completion in a cycle-counting 65C02 simulator; the
difference in total cycles is the cost of one bench() call (startup,
printing and exit cancel out). The same methodology is used for both
compilers, so the numbers compare like for like:

  lynxcc   -> tests/emu/sim65 (upstream cc65 sim65, 65C02 mode), linked with
              lib/lynx.lib and the sim crt0, so the runtime is the real one
  llvm-mos -> mos-sim --cmos from the llvm-mos SDK, -mcpu=mos65c02

Size is measured the same way: the image size with bench() linked in minus
the image size of a driver that never calls it. It therefore counts the
program's code and initialised data plus whatever runtime helpers (cc65
runtime) or libcalls (llvm-mos) the benchmark pulls in.

The llvm-mos column is optional: point LLVM_MOS (or --llvm-mos) at an
unpacked llvm-mos SDK (the directory holding bin/mos-sim-clang). Without it
only lynxcc is measured.

Usage:
  bench.py [--flags "-Ors"] [--llvm-mos DIR] [--mos-flags "-Os"]
           [--json OUT] [--baseline FILE] [prog ...]

--baseline compares lynxcc against a previous --json run and exits 1 if any
checksum changed (a miscompile) - cycles/bytes deltas are reported, never
fatal.
"""

import argparse
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BIN = os.path.join(ROOT, "bin")
SIMDIR = os.path.join(ROOT, "tests", "emu", "sim65")
SIM65 = os.path.join(SIMDIR, "sim65")

CC65_DRIVER = r"""
#include "bench.h"
#include "sim.h"
static char out[9];
int main (void)
{
    u32 r;
    u8 i;
#if CALLS == 0
    r = 0;
#else
    r = bench ();
#endif
#if CALLS > 1
    r = bench ();
#endif
    for (i = 0; i < 8; ++i) {
        u8 d = (u8) (r >> 28);
        out[i] = (char) (d < 10 ? '0' + d : 'a' + d - 10);
        r <<= 4;
    }
    out[8] = '\n';
    sim_write (1, out, 9);
    return 0;
}
"""

MOS_DRIVER = r"""
#include <stdio.h>
#include "bench.h"
int main (void)
{
    u32 r;
#if CALLS == 0
    r = 0;
#else
    r = bench ();
#endif
#if CALLS > 1
    r = bench ();
#endif
    printf ("%08lx\n", r);
    return 0;
}
"""


def run(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.returncode != 0:
        raise RuntimeError("%s failed:\n%s%s"
                           % (" ".join(cmd), r.stdout, r.stderr))
    return r


def sim65_available():
    return os.access(SIM65, os.X_OK)


# ---------------------------------------------------------------- lynxcc

def cc65_build(prog, flags, work, calls):
    """Build one sim65 image calling bench() <calls> times (0: the program is
    not linked at all); returns (image path, map path)."""
    env = dict(os.environ, CC65_HOME=ROOT)
    name = os.path.splitext(os.path.basename(prog))[0]
    drv = os.path.join(work, "drv.c")
    with open(drv, "w") as f:
        f.write(CC65_DRIVER)
    objs = []
    crt = os.path.join(work, "simcrt0.o")
    if not os.path.exists(crt):
        run([os.path.join(BIN, "ca65"), "-o", crt,
             os.path.join(SIMDIR, "simcrt0.s")])
    objs.append(crt)
    units = [(drv, ["-O", "-DCALLS=%d" % calls])]
    if calls:
        units.append((prog, flags))
    for src, extra in units:
        base = os.path.join(work, os.path.splitext(os.path.basename(src))[0])
        run([os.path.join(BIN, "cc65")] + extra
            + ["-I", HERE, "-I", SIMDIR, "-o", base + ".s", src], env=env)
        run([os.path.join(BIN, "ca65"), "-o", base + ".o", base + ".s"])
        objs.append(base + ".o")
    img = os.path.join(work, "%s.%d.sim" % (name, calls))
    mapf = os.path.join(work, "%s.map" % name)
    run([os.path.join(BIN, "ld65"), "-C", os.path.join(SIMDIR, "sim.cfg"),
         "-m", mapf, "-o", img] + objs
        + [os.path.join(ROOT, "lib", "lynx.lib")])
    return img, mapf


def sim65_run(img):
    r = run([SIM65, "-c", img])
    out = r.stdout + r.stderr
    res = re.search(r"^([0-9a-f]{8})$", out, re.M)
    cyc = re.search(r"(\d+) cycles", out)
    if not res or not cyc:
        raise RuntimeError("unexpected sim65 output for %s:\n%s" % (img, out))
    return res.group(1), int(cyc.group(1))


def measure_cc65(prog, flags, work):
    name = os.path.splitext(os.path.basename(prog))[0]
    img0, _ = cc65_build(prog, flags, work, 0)
    img1, _ = cc65_build(prog, flags, work, 1)
    img2, _ = cc65_build(prog, flags, work, 2)
    r1, c1 = sim65_run(img1)
    r2, c2 = sim65_run(img2)
    if r1 != r2:
        raise RuntimeError("%s: lynxcc result differs between calls" % name)
    return {"result": r1, "cycles": c2 - c1,
            "bytes": os.path.getsize(img1) - os.path.getsize(img0)}


# ---------------------------------------------------------------- llvm-mos

def measure_mos(prog, flags, work, sdk):
    name = os.path.splitext(os.path.basename(prog))[0]
    clang = os.path.join(sdk, "bin", "mos-sim-clang")
    sim = os.path.join(sdk, "bin", "mos-sim")
    drv = os.path.join(work, "mosdrv.c")
    with open(drv, "w") as f:
        f.write(MOS_DRIVER)
    common = ["-mcpu=mos65c02", "-I", HERE] + flags
    obj = os.path.join(work, name + ".mos.o")
    run([clang] + common + ["-c", "-o", obj, prog])
    img0 = os.path.join(work, "%s.mos0" % name)
    run([clang] + common + ["-DCALLS=0", "-o", img0, drv])
    res, cyc, size = [], [], 0
    for calls in (1, 2):
        img = os.path.join(work, "%s.mos%d" % (name, calls))
        run([clang] + common + ["-DCALLS=%d" % calls, "-o", img, drv, obj])
        if calls == 1:
            size = os.path.getsize(img) - os.path.getsize(img0)
        r = subprocess.run([sim, "--cmos", "--cycles", img],
                           capture_output=True, text=True)
        m = re.search(r"(\d+) cycles", r.stderr)
        if not m:
            raise RuntimeError("mos-sim failed for %s:\n%s" % (img, r.stderr))
        res.append(r.stdout.strip())
        cyc.append(int(m.group(1)))
    if res[0] != res[1]:
        raise RuntimeError("%s: llvm-mos result differs between calls" % name)
    return {"result": res[0], "cycles": cyc[1] - cyc[0], "bytes": size}


# ---------------------------------------------------------------- report

def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("progs", nargs="*")
    ap.add_argument("--flags", default="-Ors")
    ap.add_argument("--llvm-mos", default=os.environ.get("LLVM_MOS"))
    ap.add_argument("--mos-flags", default="-Os")
    ap.add_argument("--json")
    ap.add_argument("--baseline")
    ap.add_argument("--keep", action="store_true",
                    help="keep the build directory and print its path")
    args = ap.parse_args(argv)

    if not os.path.exists(os.path.join(BIN, "cc65")):
        print("SKIP: bin/cc65 not built")
        return 0
    if not sim65_available():
        print("SKIP: tests/emu/sim65/sim65 not built (make -C tests/emu/sim65)")
        return 0

    progs = args.progs or sorted(glob.glob(os.path.join(HERE, "progs", "*.c")))
    flags = args.flags.split()
    mosflags = args.mos_flags.split()
    sdk = args.llvm_mos
    if sdk and not os.path.exists(os.path.join(sdk, "bin", "mos-sim-clang")):
        print("llvm-mos SDK not found at %s; measuring lynxcc only" % sdk)
        sdk = None

    work = tempfile.mkdtemp(prefix="lynxbench-")
    results = {"flags": args.flags, "mos_flags": args.mos_flags if sdk else None,
               "progs": {}}
    rc = 0
    hdr = "%-10s %9s %6s" % ("bench", "cycles", "bytes")
    if sdk:
        hdr += "  %9s %6s  %6s %6s" % ("llvm-mos", "bytes", "cyc x", "size x")
    print("lynxcc %s%s" % (args.flags,
                           (" vs llvm-mos %s" % args.mos_flags) if sdk else ""))
    print(hdr)
    tot = {"c": 0, "b": 0, "mc": 0, "mb": 0}
    for p in progs:
        name = os.path.splitext(os.path.basename(p))[0]
        d = os.path.join(work, name)
        os.makedirs(d)
        entry = {"lynxcc": measure_cc65(p, flags, d)}
        line = "%-10s %9d %6d" % (name, entry["lynxcc"]["cycles"],
                                  entry["lynxcc"]["bytes"])
        tot["c"] += entry["lynxcc"]["cycles"]
        tot["b"] += entry["lynxcc"]["bytes"]
        if sdk:
            m = measure_mos(p, mosflags, d, sdk)
            entry["llvm-mos"] = m
            line += "  %9d %6d  %6.2f %6.2f" % (
                m["cycles"], m["bytes"],
                entry["lynxcc"]["cycles"] / max(1, m["cycles"]),
                entry["lynxcc"]["bytes"] / max(1, m["bytes"]))
            tot["mc"] += m["cycles"]
            tot["mb"] += m["bytes"]
            if m["result"] != entry["lynxcc"]["result"]:
                line += "  RESULT MISMATCH lynxcc=%s llvm-mos=%s" % (
                    entry["lynxcc"]["result"], m["result"])
                rc = 1
        results["progs"][name] = entry
        print(line)
    line = "%-10s %9d %6d" % ("total", tot["c"], tot["b"])
    if sdk:
        line += "  %9d %6d  %6.2f %6.2f" % (
            tot["mc"], tot["mb"], tot["c"] / max(1, tot["mc"]),
            tot["b"] / max(1, tot["mb"]))
    print(line)

    if args.baseline:
        with open(args.baseline) as f:
            base = json.load(f)
        print("\nvs baseline %s (%s):" % (os.path.basename(args.baseline),
                                          base.get("flags")))
        for name, e in results["progs"].items():
            b = base["progs"].get(name, {}).get("lynxcc")
            if not b:
                continue
            cur = e["lynxcc"]
            note = ""
            if b["result"] != cur["result"]:
                note = "  CHECKSUM CHANGED %s -> %s" % (b["result"],
                                                        cur["result"])
                rc = 1
            print("%-10s cycles %+7d (%+6.1f%%)  bytes %+5d%s" % (
                name, cur["cycles"] - b["cycles"],
                100.0 * (cur["cycles"] - b["cycles"]) / max(1, b["cycles"]),
                cur["bytes"] - b["bytes"], note))

    if args.json:
        with open(args.json, "w") as f:
            json.dump(results, f, indent=2, sort_keys=True)
            f.write("\n")
    if args.keep:
        print("build dir: %s" % work)
    else:
        shutil.rmtree(work, ignore_errors=True)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
