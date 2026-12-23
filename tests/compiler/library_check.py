#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Run library code on sim65 and check its results:

  libc      library/libc.c, compared with the host C library
  numbers   the cc65.h multiply/divide functions, decompressors and checksums,
            with expected values computed here
  sound     library/sound.c, two compiled tunes on two channels

Everything links the libraries in lib/, so rebuild those first. Skips (exit 0)
if the toolchain or sim65 is not built; "libc" also needs a host C compiler.
"""

import os
import random
import shutil
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(HERE, "library")
SIM = os.path.join(ROOT, "tests", "emu", "sim65")
MAX_OUTPUT = 4000000
LEVELS = (["-Ors"], ["-O"], [])

DRIVER = """
#include "sim.h"
static char buf[128];
static unsigned char len;
int run (void);
void putch (char c)
{
    buf[len++] = c;
    if (len == sizeof buf) { sim_write (1, buf, len); len = 0; }
}
int main (void)
{
    run ();
    sim_write (1, buf, len);
    exit (0);
    return 0;
}
"""

HOST_DRIVER = """
#include <stdio.h>
void putch (char c) { putchar (c); }
int run (void);
int main (void) { return run (); }
"""


def tool(name):
    return os.path.join(ROOT, "bin", name)


def call(*args):
    subprocess.run(args, check=True)


def assemble(tmp, src):
    obj = os.path.join(tmp, os.path.basename(src) + ".o")
    call(tool("ca65"), "-t", "lynx", "-I", os.path.join(ROOT, "asminc"), "-o", obj, src)
    return obj


def run_sim(tmp, flags, sources, cycles=4000000000):
    """Compile the sources, run them on sim65 and return what they print."""
    driver = os.path.join(tmp, "driver.c")
    with open(driver, "w") as f:
        f.write(DRIVER)
    objs = [assemble(tmp, os.path.join(SIM, "simcrt0.s"))]
    for src in [driver] + sources:
        if src.endswith(".c"):
            asm = os.path.join(tmp, os.path.basename(src) + ".s")
            call(tool("cc65"), "-t", "lynx", *flags, "-I", os.path.join(ROOT, "include"),
                 "-I", SIM, "-o", asm, src)
            src = asm
        objs.append(assemble(tmp, src))
    rom = os.path.join(tmp, "test.sim")
    libs = [os.path.join(ROOT, "lib", n) for n in
            ("lynx-audio.lib", "lynx-compress.lib", "lynx-math.lib", "lynx.lib")]
    call(tool("ld65"), "-C", os.path.join(tmp, "sim.cfg"), "-o", rom, *objs, *libs)
    with subprocess.Popen([os.path.join(SIM, "sim65"), "-x", str(cycles), rom],
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL) as run:
        # A program that went wrong may print without end
        output = run.stdout.read(MAX_OUTPUT).decode("latin-1")
        if len(output) == MAX_OUTPUT:
            run.kill()
    return output if run.returncode == 0 else output + f"(sim65 exit code {run.returncode})"


def host_compiler():
    return shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


def run_host(tmp, src):
    """Compile src here and return what it prints."""
    driver, exe = os.path.join(tmp, "host.c"), os.path.join(tmp, "host")
    with open(driver, "w") as f:
        f.write(HOST_DRIVER)
    call(host_compiler(), "-w", "-fwrapv", "-funsigned-char", "-o", exe, driver, src)
    return subprocess.run([exe], check=True, capture_output=True).stdout.decode("latin-1")


def check_libc(tmp, flags):
    if host_compiler() is None:
        return None
    src = os.path.join(SRC, "libc.c")
    want = run_host(tmp, src)
    got = run_sim(tmp, flags, [src])
    bad = [f"line {i + 1}: host {w!r}, sim65 {g!r}" for i, (w, g)
           in enumerate(zip(want.split("\n"), got.split("\n"))) if w != g]
    if len(want) != len(got) and not bad:
        bad = ["different amount of output"]
    return bad


def lz4_block(src):
    """A simple LZ4 block encoder with matches and long lengths."""
    out = bytearray()

    def length(n):
        while n >= 255:
            out.append(255)
            n -= 255
        out.append(n)

    def sequence(lit, offset, match):
        out.append(min(len(lit), 15) << 4 | (min(match - 4, 15) if offset else 0))
        if len(lit) >= 15:
            length(len(lit) - 15)
        out.extend(lit)
        if offset:
            out.extend(offset.to_bytes(2, "little"))
            if match - 4 >= 15:
                length(match - 19)

    pos = anchor = 0
    while pos < len(src) - 12:
        best = offset = 0
        for back in range(1, min(pos, 1500) + 1):
            n = 0
            while pos + n < len(src) - 5 and src[pos + n] == src[pos - back + n]:
                n += 1
            if n > best:
                best, offset = n, back
        if best >= 4:
            sequence(src[anchor:pos], offset, best)
            pos += best
            anchor = pos
        else:
            pos += 1
    sequence(src[anchor:], 0, 0)
    return bytes(out)


def numbers_source():
    rng = random.Random(5)
    data = (b"a" * 700 + bytes(rng.choice(b"abcde fgh\n") for _ in range(900))
            + b"hello hello hello " * 40 + bytes(rng.randrange(256) for _ in range(500)))
    fixed = zlib.compressobj(9, zlib.DEFLATED, 15, 9, zlib.Z_FIXED)
    arrays = {"plain": data, "dynamic": zlib.compress(data, 9),
              "fixed": fixed.compress(data) + fixed.flush(),
              "stored": zlib.compress(data, 0), "lz4": lz4_block(data)}
    src = ["#include <string.h>", "#include <cc65.h>", "#include <lynx/zlib.h>",
           "#include <lynx/lz4.h>", "void putch (char c);",
           f"#define N {len(data)}u", "static unsigned char out[N + 1];",
           "static void ck (int ok) { putch (ok ? '+' : '-'); }",
           "#define SAME (memcmp (out, plain, N) == 0 && out[N] == 1)"]
    for name, value in arrays.items():
        src.append(f"static const unsigned char {name}[] = {{{','.join(map(str, value))}}};")
    body = ["unsigned n;"]
    for name in ("dynamic", "fixed", "stored"):
        body.append(f"memset (out, 1, sizeof out); n = 0; ck (uncompress (out, &n, {name}, "
                    f"sizeof {name}) == 0 && n == N && SAME);")
    body.append("memset (out, 1, sizeof out); decompress_lz4 (lz4, out, N); ck (SAME);")
    body.append(f"ck (crc32 (0, plain, N) == {zlib.crc32(data)}UL);")
    body.append(f"ck (adler32 (1, plain, N) == {zlib.adler32(data)}UL);")
    signed8 = lambda v: (v + 128) % 256 - 128
    for _ in range(150):
        # Quotients of 16 bits; divisors from $8000 up need a 17-bit remainder
        div = rng.choice([rng.randrange(1, 65536), rng.randrange(32768, 65536),
                          65535, 32768, 1, 255])
        quot, rem = rng.randrange(65536), rng.randrange(div)
        body.append(f"ck (udiv32by16r16 ({quot * div + rem}UL, {div}u) == "
                    f"{rem << 16 | quot}UL);")
        div = rng.choice([1, -1]) * rng.randrange(1, 32768)
        quot = rng.randrange(-32000, 32000)
        body.append(f"ck ((int) idiv32by16r16 ({quot * div}L, {div}) == {quot});")
        x, y = rng.randrange(-32767, 32768), rng.randrange(-32767, 32768)
        a, b = x & 0xFFFF, y & 0xFFFF
        body += [f"ck (imul16x16r32 ({x}, {y}) == {x * y}L);",
                 f"ck (umul16x16r32 ({a}u, {b}u) == {a * b}UL);",
                 f"ck (umul16x8r32 ({a}u, {b & 255}) == {a * (b & 255)}UL);",
                 f"ck (imul8x8r16 ({signed8(x)}, {signed8(y)}) == {signed8(x) * signed8(y)});",
                 f"ck (umul8x8r16 ({a & 255}, {b & 255}) == {(a & 255) * (b & 255)}u);"]
    return "\n".join(src + ["int run (void) {"] + body + ["return 0; }", ""])


def check_marks(output, count):
    if output == "+" * count:
        return []
    return [f"check {i} failed" for i, c in enumerate(output) if c != "+"] or ["no output"]


def check_numbers(tmp, flags):
    src = os.path.join(tmp, "numbers.c")
    text = numbers_source()
    with open(src, "w") as f:
        f.write(text)
    return check_marks(run_sim(tmp, flags, [src]), text.count("ck (") - 1)


def check_sound(tmp, flags):
    sources = [os.path.join(SRC, "sound.c"), os.path.join(SRC, "sound_irq.s")]
    for tune in ("tune_a", "tune_b"):
        asm = os.path.join(tmp, tune + ".s")
        call(tool("abccc"), "-l", tune, "-o", asm, os.path.join(SRC, tune + ".abc"))
        sources.append(asm)
    return check_marks(run_sim(tmp, flags, sources), 1)


def missing():
    needed = [tool("cc65"), tool("abccc"), os.path.join(SIM, "sim65"),
              os.path.join(ROOT, "lib", "lynx.lib")]
    return not all(map(os.path.exists, needed))


def make_config(tmp):
    """Write sim.cfg with a table for interrupt handlers and the heap."""
    with open(os.path.join(SIM, "sim.cfg")) as f:
        cfg = f.read()
    table = ("    CONDES: type = interruptor, label = __INTERRUPTOR_TABLE__,\n"
             "            count = __INTERRUPTOR_COUNT__, segment = RODATA,\n"
             "            import = __CALLIRQ__;\n")
    heap = ("    __ONCE_RUN__:  type = export, "
            "value = __BSS_RUN__ + __BSS_SIZE__;\n")
    with open(os.path.join(tmp, "sim.cfg"), "w") as f:
        cfg = cfg.replace("FEATURES {\n", "FEATURES {\n" + table)
        # The heap starts behind the BSS, see libraries/libc/_heap.s
        f.write(cfg.replace("SYMBOLS {\n", "SYMBOLS {\n" + heap))


def main():
    if missing():
        print("library_check: SKIP (toolchain, libraries or sim65 not built)")
        return 0
    failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        make_config(tmp)
        for check in (check_libc, check_numbers, check_sound):
            name = check.__name__[6:]
            for flags in LEVELS:
                bad = check(tmp, flags)
                if bad is None:
                    print(f"library_check: SKIP {name} (no host C compiler)")
                    break
                if bad:
                    failed += 1
                    print(f"FAIL {name} {' '.join(flags) or 'unoptimised'}: {len(bad)} differences")
                    print("\n".join("  " + line for line in bad[:10]))
    print("library_check: " + (f"{failed} FAILED" if failed else "OK"))
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
