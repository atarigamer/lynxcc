#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Check sp65's Lynx sprite encoder against a model of Suzy's decoder.

Random images are converted in all three modes, at all four depths and with
random action points, then decoded the way the hardware does it, including the
"last pixel" bug: a pixel that ends in bit 0 of the last byte of a scan line is
not drawn (design/LYNX_GFX_DESIGN.md). Every pixel must come back.

usage: sp65_check.py [--count N] [--seed N]
"""
import argparse
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SP65 = os.path.join(ROOT, "bin", "sp65")


def write_pcx(path, width, height, colors, rows):
    """Write an 8 bit PCX image; its highest index makes sp65 see `colors`."""
    line = width + (width & 1)
    head = bytearray(128)
    head[0:4] = bytes((10, 5, 1, 8))
    for pos, value in ((8, width - 1), (10, height - 1), (12, 72), (14, 72),
                       (66, line), (68, 1)):
        head[pos:pos + 2] = value.to_bytes(2, "little")
    head[65] = 1
    out = bytearray(head)
    for row in rows:
        for pixel in row + [0] * (line - width):
            out += bytes((pixel,))      # indexes below 192 need no run code
    out.append(12)
    out += bytes(v for i in range(256) for v in (min(i, colors - 1) * 16,) * 3)
    with open(path, "wb") as f:
        f.write(out)


def decode_line(data, bits, literal):
    """Return the pens Suzy draws for the data bytes of one scan line."""
    stream = "".join(format(b, "08b") for b in data)
    pos = 0
    pens = []

    def take(n):
        nonlocal pos
        value = stream[pos:pos + n]
        pos += n
        return int(value, 2) if len(value) == n else None

    def pixel():
        value = take(bits)
        # The last-pixel bug
        return None if value is None or pos == len(stream) else value

    if literal:
        while (pen := pixel()) is not None:
            pens.append(pen)
        return pens
    while pos + 5 <= len(stream):
        head = take(5)
        if head == 0:
            break
        count = (head & 15) + 1
        if head & 16:
            for _ in range(count):
                pens.append(pixel())
        else:
            pens += [pixel()] * count
    return pens


def decode(data, bits, literal):
    """Split a sprite into quadrants of decoded lines."""
    quads = [[]]
    pos = 0
    while data[pos] != 0:
        if data[pos] == 1:
            quads.append([])
            pos += 1
        else:
            quads[-1].append(decode_line(data[pos + 1:pos + data[pos]], bits, literal))
            pos += data[pos]
    assert pos == len(data) - 1, "data after the end of the sprite"
    return quads


def options_check(tmp):
    """Options that must work or must be refused. Returns the number of errors."""
    src, dst = os.path.join(tmp, "s.pcx"), os.path.join(tmp, "s.h")
    big = 2 ** 32
    write_pcx(src, 16, 8, 16, [[(x // 3 + y) % 16 for x in range(16)] for y in range(8)])
    sheet = f"{dst},ident=s,fw=4,fh=4"
    cases = [(ok, args.split()) for ok, args in (
        (1, "--slice 12,4,4,4"), (1, "--slice 0,0,16,8"),
        (0, "--slice 0,0,0,4"), (0, "--slice 0,0,4,0"), (0, "--slice 13,0,4,4"),
        (0, f"--slice {big - 4},0,8,4"), (0, f"--slice 0,{big - 2},4,4"),
        (0, f"--slice 0,0,{big - 1},1"),
        (1, "-c lynx-sprite,mode=shaped,edge=15"), (1, "-c lynx-sprite,ax=15,ay=7"),
        (0, "-c lynx-sprite,mode=shaped,edge=16"), (0, "-c lynx-sprite,edge=x"),
        (0, "-c lynx-sprite,ax=16"), (0, "-c lynx-sprite,ay=8"),
        (0, "-c lynx-sprite,ax=1x"), (0, "-c lynx-sprite,ax=-1"),
        (0, "-c lynx-sprite,mode=other"),
        (1, f"--sprite-sheet {sheet}"), (1, f"--sprite-sheet {sheet},margin=2"),
        (1, f"--sprite-sheet {sheet},gap=1,first=1,count=2"),
        (1, f"--sprite-sheet {sheet},base=10"),
        (1, f"--sprite-sheet {sheet},base=2,format=asm"),
        (0, f"--sprite-sheet {sheet},base=2"), (0, f"--sprite-sheet {sheet},base=7"),
        (0, f"--sprite-sheet {sheet},margin={big // 2}"),
        (0, f"--sprite-sheet {sheet},margin=3"), (0, f"--sprite-sheet {sheet},gap={big - 4}"),
        (0, f"--sprite-sheet {sheet},cols={big // 4 + 1}"),
        (0, f"--sprite-sheet {sheet},cols=5"),
        (0, f"--sprite-sheet {sheet},first={big - 1},count=2"),
        (0, f"--sprite-sheet {sheet},first=8"), (0, f"--sprite-sheet {sheet},count=9"),
        (0, f"--sprite-sheet {dst},ident=s,fw=17,fh=4"),
        (0, f"--sprite-sheet {dst},ident=1s,fw=4,fh=4"))]
    errors = 0
    for ok, args in cases:
        run = subprocess.run([SP65, "-r", src] + args, capture_output=True, text=True)
        if run.returncode != (0 if ok else 1) or "Precondition" in run.stderr:
            errors += 1
            print(f"sp65 {' '.join(args)}: exit code {run.returncode}, {run.stderr}")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--count", type=int, default=300)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    if not os.path.exists(SP65):
        print("sp65_check: SKIP (bin/sp65 is not built)")
        return 0
    rng = random.Random(args.seed)
    failures = 0
    with tempfile.TemporaryDirectory() as tmp:
        failures += options_check(tmp)
        src, dst = os.path.join(tmp, "i.pcx"), os.path.join(tmp, "o.bin")
        for case in range(args.count):
            bits = rng.randint(1, 4)
            width, height = rng.randint(1, 40), rng.randint(1, 12)
            runs = rng.random()
            rows = []
            for _ in range(height):
                row = [rng.randrange(1 << bits)]
                while len(row) < width:
                    row.append(row[-1] if rng.random() < runs else rng.randrange(1 << bits))
                if rng.random() < 0.2:
                    row = [0] * width
                rows.append(row)
            ax, ay = rng.randrange(width), rng.randrange(height)
            if rng.random() < 0.5:
                ax = ay = 0
            mode = rng.choice(("literal", "packed", "shaped"))
            edge = rng.randrange(1 << bits) if mode == "shaped" else 0
            # sp65 takes the depth from the highest index in the image
            bits = max(1, max(map(max, rows)).bit_length())
            write_pcx(src, width, height, 1 << bits, rows)
            run = subprocess.run([SP65, "-r", src, "-c",
                                  f"lynx-sprite,mode={mode},ax={ax},ay={ay},edge={edge}",
                                  "-w", dst + ",format=bin"],
                                 capture_output=True, text=True)
            if run.returncode:
                sys.exit(f"sp65 failed: {run.stderr}")
            with open(dst, "rb") as f:
                data = f.read()
            down, up = range(ay, height), range(ay - 1, -1, -1)
            right = lambda y: rows[y][ax:]
            left = lambda y: rows[y][:ax][::-1]
            want = [[right(y) for y in down]]
            if ax or ay:
                want.append([right(y) for y in up])
            if ax:
                want += [[left(y) for y in up], [left(y) for y in down]]
            got = decode(data, bits, mode == "literal")
            # Pixels after the end of a line are not drawn, or drawn as pen 0.
            # The shaped mode leaves out the edge pen there.
            ok = len(got) == len(want)
            for g_quad, w_quad in zip(got, want):
                ok = ok and len(g_quad) == len(w_quad)
                for g, w in zip(g_quad, w_quad):
                    size = max(len(g), len(w))
                    ok = ok and (g + [edge] * (size - len(g))
                                 == w + [0] * (size - len(w)))
            if not ok:
                failures += 1
                if failures <= 3:
                    print(f"case {case}: {mode}, {bits} bpp, {width}x{height}, "
                          f"action point {ax},{ay}\n  want {want}\n  got  {got}")
    print(f"sp65_check: {args.count} sprites, {failures} failures")
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())
