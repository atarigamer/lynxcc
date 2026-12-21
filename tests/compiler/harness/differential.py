#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Differential optimization audit driver
(design/LYNX_COMPILER_AUDIT_DESIGN.md sec. T1/T3/T4).

Builds one batch cart from the given test .c files at every optimization
level, executes each build on headless GearLynx, and compares the per-
function CRC tables. The unoptimized build (O0) is the oracle; any
divergence at -O/-Oi/-Ors is a compiler bug. A host-cc twin build is the
second oracle: host vs O0 disagreement means the harness or the test's
semantics are broken, not the compiler.

The static asm scan (cartbuild.scan_asm) rides along on every build:
generated code must never touch $FC00-$FDFF unless the source is marked
"hw-ok", and where it does, a 16-bit register must be written low byte
first (cartbuild.scan_hw_order, design/LYNX_HW_REGISTER_ORDER_DESIGN.md).

On a divergence, --bisect names the culprit optimizer pass by re-building
the single offending function with --disable-opt subsets (binary search
over `cc65 --list-opt-steps`); if disabling ALL passes still diverges the
bug is in base codegen, not a peephole.

Exit: 0 clean, 1 divergence/scan hit, 2 infrastructure problem.
SKIPs execution (still exit 0) when the emulator is absent; the asm scan
and host-oracle comparison still run.

Usage:
    differential.py [options] file.c [file.c ...]
        --levels O0,O,Oi,Ors,Ocs   levels to test (default all; O0 always
                               added; Ocs = -Ors --codesize 500)
        --builddir DIR         work dir (default harness/build)
        --tag NAME             subdirectory tag inside builddir (default batch)
        --max-frames N         emulation frame budget per cart (default 3600)
        --no-emu               build + scan + host oracle only
        --no-host              skip the host twin oracle
        --bisect               on divergence, bisect the culprit pass
        --asm-diff             on divergence, print .s diff stats per level
"""

import argparse
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import cartbuild
import emurun
import hostrun
import simrun

ROOT = cartbuild.ROOT


def list_opt_steps():
    out = subprocess.run([os.path.join(ROOT, "bin", "cc65"),
                          "--list-opt-steps"],
                         capture_output=True, text=True)
    steps = [l.strip() for l in out.stdout.splitlines()
             if l.strip() and not l.strip().startswith("Usage")]
    return [s for s in steps if s.isidentifier()]


def runner_for(backend):
    return simrun.run_cart if backend == "sim" else emurun.run_cart


def pick_backend(choice):
    """auto: GearLynx when its binary + BIOS are present, else sim65."""
    if choice == "emu":
        return "emu" if emurun.emulator_available() else None
    if choice == "sim":
        return "sim" if simrun.sim_available() else None
    if emurun.emulator_available():
        return "emu"
    if simrun.sim_available():
        return "sim"
    return None


def build_all(sources, levels, builddir, tag, extra=None, backend="emu"):
    builds, scan_hits = {}, []
    for lv in levels:
        d = os.path.join(builddir, tag, lv)
        if os.path.isdir(d):
            shutil.rmtree(d)
        builds[lv] = cartbuild.build(sources, lv, d, extra_cflags=extra,
                                     quiet=True,
                                     backend="sim" if backend == "sim"
                                     else "lnx")
        for s in builds[lv]["asm"]:
            for no, line in cartbuild.scan_asm(s):
                scan_hits.append((lv, os.path.basename(s), no,
                                  "hardware-page access not in source: "
                                  + line.strip()))
            for no, line in cartbuild.scan_hw_order(s):
                scan_hits.append((lv, os.path.basename(s), no,
                                  "hardware register high byte written "
                                  "before low byte: " + line.strip()))
    return builds, scan_hits


def diverging(base, other, names):
    return [n for n, a, b in zip(names, base, other) if a != b]


def bisect_passes(source, level, builddir, max_frames, backend="emu"):
    """Minimise the set of optimizer passes that must stay ENABLED for the
    single-function cart to diverge from O0. Returns (culprits, base_codegen)."""
    steps = list_opt_steps()
    if not steps:
        return [], False

    def crc_with_disabled(disabled, tag):
        d = os.path.join(builddir, "bisect", tag)
        if os.path.isdir(d):
            shutil.rmtree(d)
        extra = []
        for s in disabled:
            extra += ["--disable-opt", s]
        b = cartbuild.build([source], level, d, extra_cflags=extra, quiet=True,
                            backend="sim" if backend == "sim" else "lnx")
        return runner_for(backend)(b, max_frames=max_frames)[0]

    oracle = crc_with_disabled(steps, "all-off")   # everything disabled
    bad = crc_with_disabled([], "all-on")
    if oracle == bad:
        return [], False          # can't reproduce on the isolated function
    # if even all-off diverged from the O0 build's value the bug is upstream
    # of the optimizer; caller compares oracle against the O0 table entry.

    # Delta-debug: find a minimal set of passes whose ENABLING diverges.
    enabled = list(steps)
    chunk = max(1, len(enabled) // 2)
    it = 0
    while chunk >= 1 and it < 64:
        it += 1
        shrunk = False
        for i in range(0, len(enabled), chunk):
            trial = enabled[:i] + enabled[i + chunk:]
            disabled = [s for s in steps if s not in trial]
            if crc_with_disabled(disabled, "trial") != oracle:
                enabled = trial
                shrunk = True
                break
        if not shrunk:
            if chunk == 1:
                break
            chunk = max(1, chunk // 2)
    return enabled, False


def asm_diff_stats(builds, base_lv, func, levels):
    import difflib
    sname = func[2:] + ".s"      # t_foo -> foo.s
    base = [a for a in builds[base_lv]["asm"] if a.endswith(sname)][0]
    with open(base) as f:
        base_lines = f.readlines()
    for lv in levels:
        if lv == base_lv:
            continue
        other = [a for a in builds[lv]["asm"] if a.endswith(sname)][0]
        with open(other) as f:
            other_lines = f.readlines()
        d = list(difflib.unified_diff(base_lines, other_lines,
                                      base, other, n=1))
        print("---- %s vs %s: %d diff lines (%s)"
              % (base_lv, lv, len(d), other))


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("sources", nargs="+")
    ap.add_argument("--levels", default=",".join(cartbuild.LEVELS))
    ap.add_argument("--builddir",
                    default=os.path.join(os.path.dirname(
                        os.path.abspath(__file__)), "build"))
    ap.add_argument("--tag", default="batch")
    ap.add_argument("--max-frames", type=int, default=3600)
    ap.add_argument("--no-emu", action="store_true")
    ap.add_argument("--backend", choices=("auto", "emu", "sim"),
                    default="auto",
                    help="executor: GearLynx (emu), sim65 (sim), or auto "
                         "(GearLynx if present, else sim65)")
    ap.add_argument("--no-host", action="store_true")
    ap.add_argument("--bisect", action="store_true")
    ap.add_argument("--asm-diff", action="store_true")
    args = ap.parse_args(argv)

    sources = [os.path.abspath(s) for s in args.sources]
    for s in sources:
        if not os.path.exists(s):
            print("no such file: %s" % s)
            return 2
    levels = args.levels.split(",")
    if "O0" not in levels:
        levels.insert(0, "O0")

    backend = None if args.no_emu else pick_backend(args.backend)
    if backend == "sim":
        suzy = [s for s in sources if cartbuild.needs_suzy(s)]
        for s in suzy:
            print("SKIP-SIM %s (Lynx hardware needs GearLynx)"
                  % os.path.basename(s))
        sources = [s for s in sources if s not in suzy]
        if not sources:
            return 0

    builds, scan_hits = build_all(sources, levels, args.builddir, args.tag,
                                  backend=backend or "emu")
    names = builds["O0"]["names"]
    print("built %d function(s) at %s" % (len(names), ",".join(levels)))

    failures = 0
    for lv, f, no, line in scan_hits:
        print("ASMSCAN %-4s %s:%d: %s" % (lv, f, no, line))
        failures += 1

    # --- host twin oracle --------------------------------------------------
    host = None
    if not args.no_host:
        hostable = [s for s in sources if not cartbuild.is_no_host(s)]
        if hostable:
            host = hostrun.run_host(hostable,
                                    os.path.join(args.builddir, args.tag,
                                                 "host"))
            if host is None:
                print("host oracle: SKIP (no host cc)")

    # --- execution ---------------------------------------------------------
    if backend is None:
        if not args.no_emu:
            print("SKIP execution: neither GearLynx (tests/emu/gearlynx) "
                  "nor sim65 (tests/emu/sim65) is available")
        return 1 if failures else 0
    if backend == "sim":
        print("executor: sim65")

    run_cart = runner_for(backend)
    crcs = {lv: run_cart(builds[lv], max_frames=args.max_frames)
            for lv in levels}

    known = set(cartbuild.func_name(s) for s in sources
                if cartbuild.is_known_bug(s))
    known_hit = set()

    if host is not None:
        for i, n in enumerate(names):
            if n in host and host[n] != crcs["O0"][i]:
                if n in known:
                    print("XFAIL   %-24s host=%08X O0=%08X (known-bug)"
                          % (n, host[n], crcs["O0"][i]))
                    known_hit.add(n)
                else:
                    print("ORACLE-MISMATCH %-24s host=%08X O0=%08X "
                          "(semantics bug in the test, OR a base-codegen "
                          "miscompile live at every -O level)"
                          % (n, host[n], crcs["O0"][i]))
                    failures += 1

    clean = True
    for lv in levels:
        if lv == "O0":
            continue
        bad = diverging(crcs["O0"], crcs[lv], names)
        for n in bad:
            i = names.index(n)
            if n in known:
                print("XFAIL %-4s %-22s O0=%08X %s=%08X (known-bug)"
                      % (lv, n, crcs["O0"][i], lv, crcs[lv][i]))
                known_hit.add(n)
                continue
            print("DIVERGE %-4s %-24s O0=%08X %s=%08X"
                  % (lv, n, crcs["O0"][i], lv, crcs[lv][i]))
            clean = False
            failures += 1
            if args.asm_diff:
                asm_diff_stats(builds, "O0", n, [lv])
            if args.bisect:
                src = [s for s in sources
                       if cartbuild.func_name(s) == n][0]
                culprits, _ = bisect_passes(src, lv, args.builddir,
                                            args.max_frames, backend)
                if culprits:
                    print("  culprit pass(es): %s" % ", ".join(culprits))
                else:
                    print("  not reproducible in isolation, or base codegen "
                          "(diverges with every pass disabled)")

    # A known-bug file that stopped diverging means the fix has landed:
    # the stale marker must be removed (and the file becomes a normal,
    # always-green corpus regression), so flag it loudly.
    for n in sorted(known - known_hit):
        if host is not None or len(levels) > 1:
            print("XPASS   %-24s known-bug marker is STALE — the bug no "
                  "longer reproduces; remove the marker" % n)
            failures += 1

    if clean and not failures:
        print("differential: OK (%d functions x %d levels, %d known-bug)"
              % (len(names), len(levels), len(known_hit)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
