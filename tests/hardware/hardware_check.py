#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Run programs that use the Lynx hardware on lynxrun and check what they did.

Usage: hardware_check.py [name ...]     the names are the functions test_NAME

Skips (exit 0) if the toolchain or tests/emu/lynxrun is not built.
"""

import concurrent.futures
import os
import random
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(HERE, "src")
sys.path.insert(0, os.path.join(ROOT, "tests", "compiler"))
import sp65_check  # noqa: E402  (its PCX writer)
RUN = os.path.join(ROOT, "tests", "emu", "lynxrun")
ENV = dict(os.environ, CC65_HOME=ROOT)
LEVELS = {"O0": [], "Ors": ["-Ors", "--codesize", "500"]}
DONE = "4c594e58"
OUT = 1024


class Failed(Exception):
    pass


def tool(name, *args, cwd=None):
    r = subprocess.run([os.path.join(ROOT, "bin", name), *args], env=ENV, cwd=cwd,
                       capture_output=True, text=True)
    if r.returncode:
        raise Failed(f"{name} {' '.join(args)}\n{r.stderr}{r.stdout}")
    return r.stdout


class Cart:
    """A linked program and the addresses of its symbols."""

    def __init__(self, tmp, name, sources, level="Ors", flags=(), link=()):
        self.rom = os.path.join(tmp, f"{name}.lnx")
        objs = []
        for src in ["hw.c"] + list(sources):
            src = os.path.join(SRC, src)
            obj = os.path.join(tmp, f"{name}-{os.path.basename(src)}")
            if src.endswith(".c"):
                tool("cc65", "-t", "lynx", *LEVELS[level], *flags, "-I", SRC, "-I", tmp,
                     "-I", os.path.join(ROOT, "include"), "-o", obj + ".s", src)
                src = obj + ".s"
            tool("ca65", "-t", "lynx", "-I", tmp, "-I", os.path.join(ROOT, "asminc"),
                 "-o", obj + ".o", src)
            objs.append(obj + ".o")
        labels = os.path.join(tmp, f"{name}.lbl")
        tool("cl65", "-t", "lynx", "-o", self.rom, "-Ln", labels, *link, *objs)
        with open(labels) as f:
            self.symbols = {m[2]: int(m[1], 16)
                            for m in re.finditer(r"al ([0-9A-F]+) \.(\S+)", f.read())}

    def args(self):
        s = self.symbols
        return ["-u", f"{s['_hw_done']:X}={DONE}", "-d", f"{s['_hw_len']:X},2",
                "-d", f"{s['_hw_out']:X},{OUT}"]


def lynxrun(*args):
    r = subprocess.run([os.path.join(RUN, "lynxrun"), "-b", os.path.join(RUN, "boot.rom"),
                        *args], capture_output=True, text=True)
    if r.returncode:
        raise Failed("lynxrun: " + r.stderr)
    return r.stdout.split()


def run(*carts, frames=1500, options=()):
    """Run one or two carts to their end. Returns hw_out followed by the dumps
    that options asks for, or a list of these for two carts."""
    args = ["-f", str(frames)]
    for c in carts:
        args += [c.rom] + c.args() + list(options)
    words, results = lynxrun(*args), []
    size = len(words) // len(carts)
    for c in carts:
        state, count, length, out, *rest = words[:size]
        words = words[size:]
        length = int.from_bytes(bytes.fromhex(length), "little")
        out = bytes.fromhex(out)[:length]
        if state != "frames":
            raise Failed(f"{os.path.basename(c.rom)} did not end in {count} frames, "
                         f"output so far {out!r}")
        results.append([out] + [bytes.fromhex(r) for r in rest])
    return results if len(carts) > 1 else results[0]


def expect(got, want, what=""):
    if got != want:
        raise Failed(f"{what}got {got!r}\nwant {want!r}")


# ---- the tests ----

def append_files(rom, block, files):
    """Add files [(address, data)] to a cart with one directory entry."""
    with open(rom, "rb") as f:
        image = f.read()
    header, cart = image[:64], image[64:]
    dirstart = 0xCB
    entry, program = bytearray(cart[dirstart:dirstart + 8]), cart[dirstart + 8:]
    pos = dirstart + 8 * (1 + len(files))
    table, starts, data = b"", [], program
    for addr, content in [(None, program)] + files:
        if addr is None:
            entry[0] = pos // block
            entry[1:3] = (pos % block).to_bytes(2, "little")
            table += bytes(entry)
        else:
            table += (bytes([pos // block]) + (pos % block).to_bytes(2, "little") + b"\x88"
                      + addr.to_bytes(2, "little") + len(content).to_bytes(2, "little"))
            data += content
        starts.append(pos)
        pos += len(content)
    with open(rom, "wb") as f:
        f.write(header + cart[:dirstart] + table + data)
    return starts[1:]


def test_cart(tmp, level):
    sizes = [1, 256, 1000, 5000, 1023, 2049, 1]
    files = [(0xA000, bytes((7 * i + 31 * n + (i >> 8)) & 255 for i in range(size)))
             for n, size in enumerate(sizes, 1)]
    for block in (512, 1024, 2048):
        # The starts depend on the size of the program, so link it twice
        starts = [0x123456] * len(sizes)
        for _ in range(3):
            cart = Cart(tmp, f"cart{block}", ["cart.c"], level,
                        ["-DSIZES=" + ",".join(map(str, sizes)),
                         "-DSTARTS=" + ",".join(f"{s}UL" for s in starts)],
                        ["-Wl", f"-D__BANK0BLOCKSIZE__={block}"])
            sym = cart.symbols
            length, out = sym["_hw_len"], sym["_hw_out"]
            program = bytes([
                0xAD, length & 255, length >> 8, 0x18, 0x69, out & 255, 0x85, 0x40,
                0xAD, (length + 1) & 255, (length + 1) >> 8, 0x69, out >> 8, 0x85, 0x41,
                0xA9, ord("!"), 0x92, 0x40, 0xEE, length & 255, length >> 8,
                0x4C, sym["_finish"] & 255, sym["_finish"] >> 8])
            old, starts = starts, append_files(cart.rom, block, files + [(0xB000, program)])[:-1]
            if old == starts:
                break
        else:
            raise Failed("the cart layout does not settle")
        expect(run(cart)[0], b"+" * (3 * len(sizes) + 1) + b"!", f"block size {block}: ")


def test_eeprom(tmp, level):
    for chip, cells, step in (("93c46", 64, 1), ("93c66", 256, 5), ("93c86", 1024, 21)):
        cart = Cart(tmp, chip, ["eeprom.c"], level,
                    [f"-DCELLS={cells}", f"-DSTEP={step}", f"-DREAD=eeprom_{chip}_read",
                     f"-DWRITE=eeprom_{chip}_write"])
        tool("lnx", "patch", "--eeprom-chip", chip, cart.rom)
        expect(run(cart, frames=4000)[0], b"+" * 11, chip + ": ")


def test_serial(tmp, level):
    for parity in ("MARK", "SPACE", "EVEN", "ODD"):
        flags = [f"-DPARITY=SER_PAR_{parity}", "-DBAUD=SER_BAUD_62500"]
        cart = Cart(tmp, "serial" + parity, ["serial.c"], level, ["-DROLE=0"] + flags)
        expect(run(cart, frames=3000)[0], b"++++" b"+++" b"\0++", parity + ": ")


def test_comlynx(tmp, level):
    for parity in ("MARK", "SPACE", "EVEN", "ODD"):
        for baud in ("62500", "9600"):
            flags = [f"-DPARITY=SER_PAR_{parity}", f"-DBAUD=SER_BAUD_{baud}"]
            carts = [Cart(tmp, f"link{role}", ["serial.c"], level, [f"-DROLE={role}"] + flags)
                     for role in (1, 2)]
            got = [r[0] for r in run(*carts, frames=6000)]
            expect(got[0], b"+++++" b"\0++", f"{parity} {baud}: ")
            expect(got[1], b"+++++" b"\0++", f"{parity} {baud}: ")


def test_suzymath(tmp, level):
    rng = random.Random(7)
    edge = [0, 1, 2, 3, 127, 128, 255, 256, 257, 32767, 32768, 65535, 65534]
    signed = lambda v: v - 65536 if v & 0x8000 else v
    trunc = lambda a, b: abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
    pick = lambda: rng.choice(edge) if rng.random() < .5 else rng.randrange(65536)
    lines, want = [], []
    for _ in range(45):
        a, b, c = pick(), pick() or 1, pick() or 1
        sa, sb, sc = map(signed, (a, b, c))
        for form, value in (
                ("ua = %d; ub = %d; uc = %d; sa = ua; sb = ub; sc = uc;" % (a, b, c), None),
                ("ua !* ub", a * b), ("ua !/ ub", a // b), ("ua !% ub", a % b),
                ("sa !* sb", sa * sb), ("sa !/ sb", trunc(sa, sb)),
                ("sa !% sb", sa - trunc(sa, sb) * sb),
                ("ua !* ub !/ uc", a * b // c), ("sa !* sb !/ sc", trunc(sa * sb, sc)),
                ("(suzy_umul_start (ua, ub), suzy_umul_result ())", a * b),
                ("(suzy_udiv_start (ua, ub), suzy_udiv_result ())", a // b),
                ("(suzy_umod_start (ua, ub), suzy_umod_result ())", a % b),
                ("(suzy_div_start (sa, sb), suzy_div_result ())", trunc(sa, sb)),
                ("(suzy_mod_start (sa, sb), suzy_mod_result ())", sa - trunc(sa, sb) * sb),
                ("(suzy_umuldiv_start (ua, ub, uc), suzy_umuldiv_result ())", a * b // c),
                ("(suzy_muldiv_start (sa, sb, sc), suzy_muldiv_result ())",
                 trunc(sa * sb, sc))):
            lines.append(form if value is None else f"check ({form}, {value & 0xFFFF}u);")
    with open(os.path.join(tmp, "suzymath.c"), "w") as f:
        f.write("#include <lynx/lynx.h>\n#include <lynx/suzymath.h>\n#include \"hw.h\"\n"
                "static unsigned ua, ub, uc, n; static int sa, sb, sc;\n"
                "static void check (unsigned got, unsigned want) {\n"
                "    ++n; if (got != want) { put16 (n); put16 (ua); put16 (ub); put16 (uc);"
                " put16 (got); put16 (want); } }\n")
        for i in range(0, len(lines), 160):
            f.write(f"static void part{i} (void) {{\n" + "\n".join(lines[i:i + 160]) + "\n}\n")
        f.write("int main (void) {\n" + "".join(
            f"part{i} ();\n" for i in range(0, len(lines), 160)) + "finish (); return 0; }\n")
    out = run(Cart(tmp, "suzymath", [os.path.join(tmp, "suzymath.c")], level))[0]
    words = [int.from_bytes(out[i:i + 2], "little") for i in range(0, len(out), 2)]
    expect([words[i:i + 6] for i in range(0, len(words), 6)][:5], [],
           "check, ua, ub, uc, result, expected: ")


def test_screen(tmp, level):
    cart, keys = Cart(tmp, "screen", ["screen.c"], level), []
    masks = [1 << b for b in range(9)]
    for n, mask in enumerate(masks):
        keys += ["-k", f"{1500 + 10 * n}={mask:x}", "-k", f"{1505 + 10 * n}=0"]
    out = run(cart, frames=2000, options=keys)[0]
    expect(out[:11], b"+" * 10 + b"\xff")
    # A, B, option 2 and 1, right, left, down, up, pause
    joy = [int.from_bytes(out[i:i + 2], "little") for i in range(11, len(out), 2)]
    expect(joy, [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x100])


def test_sound(tmp, level):
    cart = Cart(tmp, "sound", ["sound.c"], level, link=["-C", "lynx-handymusic.cfg"])
    expect(run(cart, frames=3000)[0], b"+" * 19)


def test_multicart(tmp, level):
    """Every game of a cart with many games starts."""
    games = 45
    cfg = ["-C", "lynx-bll.cfg"]
    objs = [Cart(tmp, f"g{n}", ["multicart.c"], level, [f"-DGAME={n}"], cfg)
            for n in range(games)]
    for game in (0, 1, 31, 32, games - 1):
        Cart(tmp, "menu", ["multicart.c"], level, ["-DMENU", f"-DGAME={game}"], cfg)
        tool("lnx", "multicart", "--menu", "menu.lnx", "-o", "m.mak",
             *(f"g{n}.lnx" for n in range(games)), cwd=tmp)
        tool("lynxdir", "m.mak", cwd=tmp)
        objs[game].rom = os.path.join(tmp, "m.lnx")
        expect(run(objs[game], frames=200)[0], bytes([game, 4]), f"game {game}: ")


def random_image(rng, bits, widths=range(1, 41)):
    width, height = rng.choice(widths), rng.randint(1, 12)
    runs, rows = rng.random(), []
    for _ in range(height):
        row = [rng.randrange(1 << bits)]
        while len(row) < width:
            row.append(row[-1] if rng.random() < runs else rng.randrange(1 << bits))
        rows.append([0] * width if rng.random() < 0.15 else row)
    rows[-1][-1] = (1 << bits) - 1      # The depth comes from the highest pen
    return rows


def test_sprites(tmp, level):
    """What Suzy draws for the output of sp65 and sprpck is the source image."""
    rng = random.Random(level + "sprites")
    pcx, spr = os.path.join(tmp, "i.pcx"), os.path.join(tmp, "o.spr")
    array = lambda data: "{" + ",".join(map(str, data)) + "}"
    head, table, names = "", "", []
    for n in range(36):
        bits = rng.randint(1, 4)
        mode = ("literal", "packed", "shaped", "sprpck -u", "sprpck")[n % 5]
        # sprpck shears PCX images of odd width and overruns its buffer for tiny
        # ones, see doc/sprpck.html
        rows = random_image(rng, bits, range(8, 41, 2) if n % 5 > 2 else range(1, 41))
        width, height = len(rows[0]), len(rows)
        ax, ay = (rng.randrange(width), rng.randrange(height)) if n % 3 else (0, 0)
        sp65_check.write_pcx(pcx, width, height, 1 << bits, rows)
        if mode.startswith("sprpck"):
            tool("sprpck", *mode.split()[1:], f"-s{bits}", "-p2",
                 f"-a{ax:03}{ay:03}", "i.pcx", "o.spr", cwd=tmp)
        else:
            tool("sp65", "-r", pcx, "-c", f"lynx-sprite,mode={mode},ax={ax},ay={ay}",
                 "-w", spr + ",format=bin")
        with open(spr, "rb") as f:
            data = f.read()
        literal = mode in ("literal", "sprpck -u")
        # shaped and sprpck leave out pen 0 at the end of a line
        edge = 0 if mode[:2] in ("sh", "sp") else -1
        names.append(f"{mode} {bits} bpp {width}x{height} at {ax},{ay}")
        head += (f"static const unsigned char d{n}[] = {array(data)};\n"
                 f"static const unsigned char i{n}[] = {array(sum(rows, []))};\n")
        table += (f"{{ d{n}, i{n}, {width}, {height}, {ax}, {ay}, {(bits - 1) << 6}, "
                  f"{0x90 if literal else 0x10}, {edge} }},\n")
    with open(os.path.join(tmp, "sprites.h"), "w") as f:
        f.write(f"{head}static const Sprite sprites[] = {{\n{table}}};\n")
    out = run(Cart(tmp, "sprites", ["sprites.c"], level), frames=6000)[0]
    expect([name for name, ok in zip(names, out) if ok != 43], [], "wrong sprites: ")
    expect(len(out), len(names))


TESTS = {n[5:]: f for n, f in list(globals().items()) if n.startswith("test_")}


def main(names):
    if not all(os.path.exists(p) for p in (
            os.path.join(RUN, "lynxrun"), os.path.join(RUN, "boot.rom"),
            os.path.join(ROOT, "lib", "lynx.lib"))):
        print("hardware_check: SKIP (toolchain or tests/emu/lynxrun not built)")
        return 0
    jobs, failed = [], 0
    with tempfile.TemporaryDirectory() as tmp, \
            concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for name in names or TESTS:
            for level in LEVELS:
                sub = os.path.join(tmp, name + level)
                os.mkdir(sub)
                jobs.append((name, level, pool.submit(TESTS[name], sub, level)))
        for name, level, job in jobs:
            try:
                job.result()
            except Failed as e:
                failed += 1
                print(f"FAIL {name} {level}: {e}")
    print(f"hardware_check: {len(jobs)} runs, "
          + (f"{failed} FAILED" if failed else "OK"))
    return failed != 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
