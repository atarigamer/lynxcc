#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Random programs with implicit conversions (gen/natsmith.py), compiled at
several optimisation levels, executed on sim65 and compared with the result of
the generator's own interpreter. See design/LYNX_NATURAL_FUZZ_DESIGN.md.

Usage:
  natural_fuzz.py                         the fixed batch of tests/run.sh
  natural_fuzz.py --seeds 0-500 [--levels O0,Ors]
  natural_fuzz.py --reduce SEED:LEVEL [--llvm-mos DIR]
                                          shrink a failing program

--llvm-mos confirms each reduction step with llvm-mos (which has the same
16-bit int), so that a bug of the interpreter can't be mistaken for one of the
compiler. Skips (exit 0) if the toolchain or sim65 is not built.
"""

import argparse
import copy
import multiprocessing
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BIN = os.path.join(ROOT, "bin")
SIM = os.path.join(ROOT, "tests", "emu", "sim65")
sys.path.insert(0, os.path.join(HERE, "gen"))
import natsmith  # noqa: E402

LEVELS = {
    "O0": [],
    "O": ["-O"],
    "Oi": ["-Oi"],
    "Ors": ["-Ors"],
    "Ocs": ["-Ors", "--codesize", "500"],
    "O50": ["-Ors", "--codesize", "50"],
    "Oirs": ["-Oirs"],
    "Osl": ["-Oirs", "--static-locals"],
    "Onz": ["-Ors", "--zp-locals", "0"],
}
DEFAULT_LEVELS = "O0,O,Ors,Ocs,Osl,Onz"
DEFAULT_SEEDS = "0-60"
BATCH = 6

CHK = """
u32 crc;
void chk (u32 v)
{
    u32 c = crc ^ v;
    c = (c << 7) | (c >> 25);
    crc = c + 0x9E3779B9UL;
}
"""
EXTERN = "extern u32 crc; extern void chk (u32 v);\n"

# The generator does not know the limits of the target: programs that are
# rejected for one of these reasons are not a compiler bug.
TOLERATED = (
    "Range error",  # case label or index in dead code
    "Too many local",
    "Division by zero",  # constant zero divisor in dead code
    "Modulo operation with zero",
)


class BuildError(Exception):
    pass


def run_tool(cmd, cwd):
    try:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=20)
    except subprocess.TimeoutExpired:
        raise BuildError(os.path.basename(cmd[0]) + ": does not finish")
    if r.returncode:
        lines = [x for x in r.stderr.split("\n") if "arning" not in x]
        raise BuildError(os.path.basename(cmd[0]) + ": " + " ".join(lines)[:500])


def main_source(names, header, tail):
    calls = " ".join(f"crc = 0; res[{i}] = {n} ();" for i, n in enumerate(names))
    decls = "\n".join(f"u32 {n} (void);" for n in names)
    types = natsmith.HDR.replace(EXTERN, "")
    return (
        f"{types}{header}{CHK}{decls}\nstatic u32 res[{len(names)}];\n"
        f"int main (void) {{ {calls} {tail} return 0; }}\n"
    )


def execute(sources, names, level, workdir, key):
    """Build the sources into one program; return the checksums, None if it
    does not finish."""

    def tool(name):
        return os.path.join(BIN, name)

    files = [("main", [], main_source(names, '#include "sim.h"\n', "sim_write (1, res, sizeof (res)); exit (0);"))]
    files += [(f"p{i}", LEVELS[level], natsmith.HDR + s) for i, s in enumerate(sources)]
    objs = []
    for name, flags, text in files:
        base = os.path.join(workdir, f"{key}_{name}")
        with open(base + ".c", "w") as f:
            f.write(text)
        inc = ["-I", os.path.join(ROOT, "include"), "-I", SIM]
        run_tool([tool("cc65"), "-t", "lynx", *flags, *inc, "-o", base + ".s", base + ".c"], workdir)
        run_tool([tool("ca65"), "-t", "lynx", "-o", base + ".o", base + ".s"], workdir)
        objs.append(base + ".o")
    crt = os.path.join(workdir, f"{key}_crt.o")
    run_tool([tool("ca65"), "-t", "lynx", "-o", crt, os.path.join(SIM, "simcrt0.s")], workdir)
    image = os.path.join(workdir, key + ".sim")
    lib = os.path.join(ROOT, "lib", "lynx.lib")
    run_tool([tool("ld65"), "-C", os.path.join(SIM, "sim.cfg"), "-o", image, crt, *objs, lib], workdir)
    r = subprocess.run([os.path.join(SIM, "sim65"), "-x", "400000000", image], capture_output=True)
    if len(r.stdout) != 4 * len(names):
        return None
    return [int.from_bytes(r.stdout[4 * i : 4 * i + 4], "little") for i in range(len(names))]


def check_batch(job):
    """Check a few seeds at all levels; return (failures, skipped)"""
    seeds, levels, workdir = job
    failures, skipped, progs = [], 0, []
    for seed in seeds:
        gen = natsmith.Gen(seed, f"x{seed}_")
        try:
            progs.append((seed, gen.run(), gen.emit()))
        except natsmith.Steps:
            skipped += 1  # runs too long
    for level in levels:
        todo = [progs]
        while todo:
            batch = todo.pop()
            if not batch:
                continue
            error, res = "does not finish", None
            try:
                names = [f"x{p[0]}_t" for p in batch]
                res = execute([p[2] for p in batch], names, level, workdir, f"k{seeds[0]}{level}")
            except BuildError as e:
                error = str(e)
            if res is None:
                if len(batch) > 1:
                    half = len(batch) // 2
                    todo += [batch[:half], batch[half:]]
                elif any(t in error for t in TOLERATED):
                    skipped += 1
                else:
                    failures.append((batch[0][0], level, error))
                continue
            for (seed, want, _), got in zip(batch, res):
                if want != got:
                    failures.append((seed, level, f"{got:08x}, expected {want:08x}"))
    return failures, skipped


def fuzz(seeds, levels, jobs):
    workdir = tempfile.mkdtemp(prefix="natfuzz")
    failures, skipped = [], 0
    batches = [(seeds[i : i + BATCH], levels, workdir) for i in range(0, len(seeds), BATCH)]
    try:
        with multiprocessing.Pool(jobs) as pool:
            for f, s in pool.imap_unordered(check_batch, batches):
                failures += f
                skipped += s
    finally:
        shutil.rmtree(workdir, ignore_errors=True)
    for seed, level, text in sorted(failures):
        print(f"FAIL seed {seed} {level}: {text}")
    runs = len(seeds) * len(levels)
    print(f"natural_fuzz: {len(seeds)} programs, {runs} runs, {len(failures)} failures, {skipped} skipped")
    return 1 if failures else 0


# ----------------------------------------------------------------- reduction


class Reducer:
    """Shrinks the AST of a failing program, keeping the failure"""

    def __init__(self, seed, level, mos):
        self.level, self.mos = level, mos
        self.dir = tempfile.mkdtemp(prefix="natreduce")
        self.gen = natsmith.Gen(seed, "x_")

    def mos_result(self, source):
        text = main_source(["x_t"], "#include <stdio.h>\n", 'printf ("%08lx\\n", res[0]);')
        path = os.path.join(self.dir, "mos")
        with open(path + ".c", "w") as f:
            f.write(text + source)
        tool = os.path.join(self.mos, "bin", "mos-sim")
        # llvm-mos can run out of zero page at one level, so try several
        for opt in ("-O1", "-Os", "-O0"):
            r = subprocess.run([tool + "-clang", "-w", opt, "-fwrapv", "-o", path, path + ".c"], capture_output=True)
            if r.returncode == 0:
                r = subprocess.run([tool, path], capture_output=True, text=True, timeout=60)
                return int(r.stdout.strip() or "0", 16)
        return None

    def evaluate(self):
        # run() repairs undefined behaviour by changing the program: work on a
        # copy, so that a rejected step leaves no trace
        gen = copy.deepcopy(self.gen)
        return gen.run(), gen.emit()

    def fails(self):
        try:
            want, source = self.evaluate()
            got = execute([source], ["x_t"], self.level, self.dir, "r")
        except Exception:  # the change made the program invalid
            return False
        if got is not None and got[0] == want:
            return False
        return not self.mos or self.mos_result(source) == want

    def blocks(self):
        def walk(block):
            yield block
            for s in block:
                for k in ("t", "e", "b"):
                    if isinstance(s.d.get(k), list):
                        yield from walk(s.d[k])
                for c in s.d.get("cs", []):
                    yield from walk(c[1])

        for f in self.gen.fns:
            yield from walk(f.body)

    def exprs(self):
        def walk(node):
            for i, c in enumerate(node.a):
                if isinstance(c, natsmith.N):
                    yield node.a, i, c
                    yield from walk(c)

        for block in self.blocks():
            for s in block:
                yield from walk(s)

    def drop_statements(self):
        changed = False
        for block in list(self.blocks()):
            n = max(1, len(block) // 2)
            while n >= 1:
                i = 0
                while i < len(block):
                    saved, part = block[:], block[i : i + n]
                    if any(s.k == "ret" for s in part):
                        i += n
                        continue
                    del block[i : i + n]
                    if self.fails():
                        changed = True
                        continue
                    block[:] = saved
                    if n == 1 and self.unwrap(block, i):
                        changed = True
                        continue
                    i += n
                n //= 2
        return changed

    def unwrap(self, block, i):
        """Replace a compound statement by one of its blocks"""
        s, saved = block[i], block[:]
        if s.k == "blk":
            return False
        for sub in [s.d.get("t"), s.d.get("e"), s.d.get("b")] + [c[1] for c in s.d.get("cs", [])]:
            if isinstance(sub, list) and sub:
                block[:] = saved[:i] + sub + saved[i + 1 :]
                if self.fails():
                    return True
        block[:] = saved
        return False

    def simplify_exprs(self):
        changed, i = False, 0
        while True:
            exprs = list(self.exprs())
            if i >= len(exprs):
                return changed
            holder, j, node = exprs[i]
            candidates = []
            if not (node.k == "c" and node.d["v"] in (0, 1)):
                candidates = [natsmith.N("c", v=v, t="i16") for v in (0, 1)]
                candidates += [x for x in node.a if isinstance(x, natsmith.N)]
            for c in candidates:
                holder[j] = c
                if self.fails():
                    changed = True
                    break
            else:
                holder[j] = node
                i += 1

    def drop_items(self, items, keep_last=False):
        changed = False
        for item in items[:-1] if keep_last else items[:]:
            k = items.index(item)
            del items[k]
            if self.fails():
                changed = True
            else:
                items.insert(k, item)
        return changed

    def run(self):
        try:
            if not self.fails():
                print("not reproduced (or llvm-mos disagrees with the interpreter)")
                return 1
            changed = True
            while changed:
                changed = self.drop_statements()
                changed |= self.simplify_exprs()
                for f in self.gen.fns:
                    changed |= self.drop_items(f.locs)
                changed |= self.drop_items(self.gen.fns, True)
                changed |= self.drop_items(self.gen.gl)
            want, source = self.evaluate()
            print(f"/* expected {want:08x} */\n{source}")
            return 0
        finally:
            shutil.rmtree(self.dir, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", default=DEFAULT_SEEDS, help="FIRST-END (END not included)")
    ap.add_argument("--levels", default=DEFAULT_LEVELS, help=",".join(LEVELS))
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    ap.add_argument("--reduce", metavar="SEED:LEVEL")
    ap.add_argument("--llvm-mos", metavar="DIR", default=os.environ.get("LLVM_MOS"))
    args = ap.parse_args()

    for f in (os.path.join(BIN, "cc65"), os.path.join(SIM, "sim65"), os.path.join(ROOT, "lib", "lynx.lib")):
        if not os.path.exists(f):
            print(f"natural_fuzz: SKIP ({os.path.relpath(f, ROOT)} is not built)")
            return 0
    sys.setrecursionlimit(10000)
    if args.reduce:
        seed, level = args.reduce.split(":")
        return Reducer(int(seed), level, args.llvm_mos).run()
    first, end = map(int, args.seeds.split("-"))
    return fuzz(list(range(first, end)), args.levels.split(","), args.jobs)


if __name__ == "__main__":
    sys.exit(main())
