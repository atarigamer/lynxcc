#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
# Provided under the MIT License; copy it into your own projects freely.
# See the LICENSE file in the examples directory.
"""Turn art/*.pgm, tools/levels.py and tools/songs.py into what the cart holds.

  gen/level1.bin ..   level packs (map, sectors, things, artwork, song)
  gen/title.bin ..    pictures, as 4bpp literal Suzy sprites
  gen/bank.bin        enemies, wall textures, weapons, faces: read during play
  game/assets.inc, .h artwork that stays in RAM (assets.s)
  game/bank.inc       where each object of the bank is (stream.s)
  game/font.inc       the 5 x 5 text font (text.s)
  game/songs.h        the front end's music

Pure Python 3, no packages. The formats are in design/LYNX_UMBRA_ENGINE_DESIGN.md.
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import levels, songs

ARENA = int(re.search(r"_ARENA:.*?value = \$([0-9A-F]+)", open(ROOT + "/exe.cfg").read()).group(1), 16)
ARENA_END = 0xBDB8
NSEC = 48                               # UM_NSEC in engine/umbra.h
PEN = [0, 2, 4, 6, 8, 10, 12, 15]       # brightness of shade values 0-7


def pgm(name):
    a = open("%s/art/%s.pgm" % (ROOT, name), "rb").read().split(b"\n", 3)
    w, h = map(int, a[1].split())
    d = a[3]
    return w, h, [list(d[y * w:y * w + w]) for y in range(h)]


# ---- Suzy packed sprites --------------------------------------------------

def packline(px, bpp):
    """One packed line without its offset byte. Shortest encoding, by DP."""
    while px and px[-1] == 0:
        px = px[:-1]
    n = len(px)
    INF = 1 << 30
    best = [INF] * n + [0]
    pick = [None] * n
    for i in range(n - 1, -1, -1):
        for k in range(1, min(16, n - i) + 1):          # literal
            c = 5 + k * bpp + best[i + k]
            if c < best[i]:
                best[i], pick[i] = c, (1, k)
        k = 1
        while i + k < n and k < 16 and px[i + k] == px[i]:
            k += 1
        while k > 1:                                    # run (never of one)
            c = 5 + bpp + best[i + k]
            if c < best[i]:
                best[i], pick[i] = c, (0, k)
            k -= 1
    bits = ""
    i = 0
    while i < n:
        lit, k = pick[i]
        bits += "%d%s" % (lit, format(k - 1, "04b"))
        bits += "".join(format(p, "0%db" % bpp) for p in (px[i:i + k] if lit else px[i:i + 1]))
        i += k
    bits += "0"                         # Suzy drops a last pixel that ends on a byte
    bits += "0" * (-len(bits) % 8)
    return bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))


def packed(rows, bpp):
    out = b""
    for r in rows:
        l = packline(list(r), bpp)
        assert len(l) < 255
        out += bytes([len(l) + 1]) + l
    return out + b"\0"


def shaded(name):
    """An artwork file as sprite values: 0 clear, 1-7 shaded, 8-15 glowing."""
    w, h, rows = pgm(name)
    rows = [[0 if v == 255 else max(v, 1) for v in r] for r in rows]
    bpp = 4 if max(map(max, rows)) > 7 else 3
    return w, h, bpp, rows


def billboard(name):
    w, h, bpp, rows = shaded(name)
    return bytes([w, h, 0xC0 if bpp == 4 else 0x80, 0]) + packed(rows, bpp)


def overlay(name):
    """Screen sprite: values are pens (needs an identity palette), 4bpp."""
    w, h, bpp, rows = shaded(name)
    return packed([[0 if v == 0 else PEN[v] if v < 8 else v for v in r] for r in rows], 4)


def portrait(name):
    """The face: values are pens of the status bar (raster.s), 255 is clear."""
    w, h, rows = pgm(name)
    return packed([[0 if v == 255 else v for v in r] for r in rows], 4)


def literal4(rows):
    out = b""
    for r in rows:
        l = bytes((r[i] << 4) | (r[i + 1] if i + 1 < len(r) else 0) for i in range(0, len(r), 2)) + b"\0"
        out += bytes([len(l) + 1]) + l
    return out + b"\0"


# ---- flats: one column of 64 rows from the horizon down (or up) ------------

def flat(kind):
    out = []
    for r in range(64):
        near = min(1.0, (r + 1) / 42.0)          # 0 far .. 1 at the player's feet
        d = r & 1
        if kind == "sky":
            v = 0
        elif kind == "stone":
            v = 1 + near * 5.0 + 0.5 * d
        elif kind == "dark":
            v = 0.6 + near * 2.6 + 0.5 * d
        elif kind == "ceil":
            v = 0.5 + near * 3.6 + 0.5 * d
        elif kind == "tile":
            v = 1.5 + near * 8.0 + (1.5 if (r * 3) % 7 < 3 else 0)
        elif kind == "water":
            v = 1.0 + near * 1.5 + (5 if r in (3, 5, 8, 12, 17, 24, 33, 45) else 0)
        elif kind == "ember":
            v = 9 + ((r * 5) % 7) * 0.9
        elif kind == "lamp":
            v = 11 + near * 3
        out += [2, min(15, int(v)) << 4]
    return bytes(out + [0])


# ---- the bank: artwork read from the cart during play (stream.s) ------------

FRAMES = [v + n for v in "fdseb" for n in "123"] + "aim fire hit die1 die2 die3 dead".split()
ACTORS = ["ac", "pe", "wa", "ca"]
TEXTURES = ("stone brick wood books banner tomb weed bars shrine mask cogs lamp crate iron "
            "window sigil door lock pipes skulls trim exit").split()
GUNS = [g + n for g in ("wp_pistol", "wp_smg", "wp_thur") for n in "12"]
# Small sprites share a cell of the cache: sheets of up to 552 bytes. Those not
# here are always in memory.
SHEETS = [["it_med", "it_ammo", "dc_barrel"], ["it_soup", "fx_boom1", "fx_boom2", "fx_boom3"], ["it_halo"]]
FACES = ["face_%d" % n for n in range(1, 9)]
CELL = 552                              # stream.s


def coded(b):
    """An object with its length as the loop in stream.s wants it."""
    return bytes([-len(b) & 255, (len(b) + 255) >> 8]) + b


def texture(name):
    """16 columns of pens, and how columns 16-31 repeat them."""
    w, h, rows = pgm("tx_" + name)
    assert (w, h) == (32, 32)
    col = [[rows[y][x] << 4 for y in range(32)] for x in range(32)]
    for flip in (0x1F, 0x10):
        if all(col[x] == col[x ^ flip] for x in range(16)):
            return bytes([flip]) + bytes(v for x in range(16) for v in col[x])
    raise SystemExit("texture %s has more than 16 different columns" % name)


def bank():
    """Returns the texts for assets.h and bank.inc; writes gen/bank.bin."""
    objs, h = [], ""
    for name, group in (("ACTOR", ["%s_%s" % (a, f) for a in ACTORS for f in FRAMES]),
                        ("GUN", GUNS), ("FACE", FACES), ("SHEET", SHEETS), ("TEX", TEXTURES)):
        h += "#define B_%-15s %d\n" % (name, len(objs))
        for n in group:
            if name in ("ACTOR", "SHEET"):
                b = b""
                for m in n if name == "SHEET" else [n]:
                    if name == "SHEET":
                        h += "#define S_%-15s %d\n" % (m.split("_")[1].upper(), len(b))
                    b += billboard(m)
                assert len(b) <= CELL, (n, len(b))
                b = coded(b)
            elif name == "TEX":
                b = texture(n)
            elif name == "FACE":
                b = coded(portrait(n))
            else:
                b = coded(overlay(n))
            objs.append(b)
    big = lambda names: max(len(overlay(n)) for n in names)
    h += "#define NFRAME            %d\n" % len(FRAMES)
    h += "#define F_AIM             %d\n" % FRAMES.index("aim")
    h += "#define F_DEAD            %d\n" % FRAMES.index("dead")
    h += "#define GUN_MAX           %d\n#define FACE_MAX          %d\n" % (big(GUNS), max(len(portrait(n)) for n in FACES))
    for i in range(3):
        h += "#define GUN%d_H            %d\n" % (i + 1, pgm(GUNS[2 * i])[1])
    # no object may cross a block of the cart: first fit, largest first
    blocks, at = [], [None] * len(objs)
    for i in sorted(range(len(objs)), key=lambda i: -len(objs[i])):
        for k in range(len(blocks) + 1):
            if k == len(blocks):
                blocks.append(b"")
            if len(blocks[k]) + len(objs[i]) <= 1024:
                break
        at[i] = (k, len(blocks[k]) // 4)
        blocks[k] += objs[i] + bytes(-len(objs[i]) % 4)
    data = b"".join(b.ljust(1024, b"\0") for b in blocks)
    open(ROOT + "/gen/bank.bin", "wb").write(data)
    inc = "; Generated by tools/mkassets.py - do not edit.\n        .rodata\nB_SHEET = %d\n" % (len(ACTORS) * len(FRAMES) + len(GUNS) + len(FACES))
    inc += abytes("bank_block", [a[0] for a in at]) + abytes("bank_offset", [a[1] for a in at])
    print("bank: %d objects, %d bytes in %d blocks" % (len(objs), sum(map(len, objs)), len(blocks)))
    assert len(objs) < 256 and TEX_FIRST() < 128
    return h, inc


def TEX_FIRST():
    return len(ACTORS) * len(FRAMES) + len(GUNS) + len(FACES) + len(SHEETS)


# ---- level packs -----------------------------------------------------------


class Arena:
    def __init__(self):
        self.d = bytearray()
        self.seen = {}

    def put(self, b):
        b = bytes(b)
        if b not in self.seen:
            at = self.d.find(b) if len(b) > 32 else -1
            if at < 0:
                at = len(self.d)
                self.d += b
            self.seen[b] = ARENA + at
        return self.seen[b]


def pack(num, lv):
    ar = Arena()
    texlo, texhi = [0] * 16, [0] * 16           # filled in as the cache reads them
    assert len(lv.textures) <= 16
    flatlo, flathi = [0] * 8, [0] * 8
    for i, name in enumerate(lv.flats):
        a = ar.put(flat(name))
        flatlo[i], flathi[i] = a & 255, a >> 8
    sky = 0
    if lv.sky:
        w, h, rows = pgm("sky")
        sky = ar.put(packed(rows, 3))
    song = ar.put(songs.build(lv.song))
    assert ARENA + len(ar.d) <= ARENA_END, "level %d: %d bytes too many" % (num, ARENA + len(ar.d) - ARENA_END)

    out = bytes(lv.map)
    for f in ("secf", "secc", "ff", "cf", "lo", "up", "dk"):
        out += bytes([s[f] for s in lv.sectors] + [0] * (NSEC - len(lv.sectors)))
    out += bytes(texlo + texhi + flatlo + flathi + [lv.flats.index(lv.bgfloor), lv.flats.index(lv.bgceil)])
    for f in ("type", "arg"):
        out += bytes([s[f] for s in lv.sectors] + [0] * (NSEC - len(lv.sectors)))
    # struct level of game.h
    things = lv.sorted_things()
    word = lambda v: bytes([v & 255, v >> 8])
    out += bytes([lv.start[0], lv.start[1], lv.start[2], len(things), len(lv.sectors)])
    out += word(sky) + word(song)
    tex = [TEX_FIRST() + TEXTURES.index(n) for n in lv.textures]
    out += bytes(tex + tex[:1] * (16 - len(tex)))
    out += lv.name.encode().ljust(20, b"\0")[:20]
    out += word(len(ar.d))
    out += b"".join(bytes(t) for t in things) + bytes(4 * (levels.MAXTHINGS - len(things)))
    out += ar.d
    open("%s/gen/level%d.bin" % (ROOT, num), "wb").write(out)
    print("level %d %-14s sky, flats and song %5d, cache cells %2d, textures %2d, sectors %2d, things %2d"
          % (num, lv.name, len(ar.d), min(24, (ARENA_END - ARENA - len(ar.d)) // CELL), len(lv.textures),
             len(lv.sectors), len(things)))


# ---- C headers ---------------------------------------------------------------

LIC = """/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
**
** Generated by tools/mkassets.py - do not edit.
*/
"""


def carray(name, data):
    s = "static const unsigned char %s[%d] = {\n" % (name, len(data))
    for i in range(0, len(data), 16):
        s += "    " + ",".join("%d" % b for b in data[i:i + 16]) + ",\n"
    return s + "};\n"


def abytes(name, data):
    s = name + ":\n"
    for i in range(0, len(data), 16):
        s += "    .byte " + ",".join("%d" % b for b in data[i:i + 16]) + "\n"
    return s


FONT = {
    'A': '01110 10001 11111 10001 10001',
    'B': '11110 10001 11110 10001 11110',
    'C': '01111 10000 10000 10000 01111',
    'D': '11110 10001 10001 10001 11110',
    'E': '11111 10000 11110 10000 11111',
    'F': '11111 10000 11110 10000 10000',
    'G': '01111 10000 10011 10001 01111',
    'H': '10001 10001 11111 10001 10001',
    'I': '01110 00100 00100 00100 01110',
    'J': '00111 00001 00001 10001 01110',
    'K': '10001 10010 11100 10010 10001',
    'L': '10000 10000 10000 10000 11111',
    'M': '10001 11011 10101 10001 10001',
    'N': '10001 11001 10101 10011 10001',
    'O': '01110 10001 10001 10001 01110',
    'P': '11110 10001 11110 10000 10000',
    'Q': '01110 10001 10101 10010 01101',
    'R': '11110 10001 11110 10010 10001',
    'S': '01111 10000 01110 00001 11110',
    'T': '11111 00100 00100 00100 00100',
    'U': '10001 10001 10001 10001 01110',
    'V': '10001 10001 01010 01010 00100',
    'W': '10001 10001 10101 11011 10001',
    'X': '10001 01010 00100 01010 10001',
    'Y': '10001 01010 00100 00100 00100',
    'Z': '11111 00010 00100 01000 11111',
    '0': '01110 10011 10101 11001 01110',
    '1': '00100 01100 00100 00100 01110',
    '2': '11110 00001 01110 10000 11111',
    '3': '11110 00001 00110 00001 11110',
    '4': '10010 10010 11111 00010 00010',
    '5': '11111 10000 11110 00001 11110',
    '6': '01110 10000 11110 10001 01110',
    '7': '11111 00001 00010 00100 00100',
    '8': '01110 10001 01110 10001 01110',
    '9': '01110 10001 01111 00001 01110',
    '.': '00000 00000 00000 00000 00100',
    ',': '00000 00000 00000 00100 01000',
    "'": '00100 00100 00000 00000 00000',
    '-': '00000 00000 01110 00000 00000',
    '%': '11001 00010 00100 01000 10011',
    '>': '01000 00100 00010 00100 01000',
    '?': '01110 00001 00110 00000 00100',
    '!': '00100 00100 00100 00000 00100',
    ':': '00000 00100 00000 00100 00000',
    '/': '00001 00010 00100 01000 10000',
}


def main():
    os.makedirs(ROOT + "/gen", exist_ok=True)
    for i, lv in enumerate(levels.LEVELS):
        pack(i + 1, lv)
    h = "; Generated by tools/mkassets.py - do not edit.\n        .rodata\n"
    c = LIC + "\n#ifndef ASSETS_H\n#define ASSETS_H\n\n"
    total = 0
    for n in ("it_key it_smg it_thur it_relic dc_fire1 "
              "fx_puff fx_orb fx_gib").split():
        b = billboard(n)
        total += len(b)
        h += "    .export _%s\n" % n + abytes("_" + n, b)
        c += "extern unsigned char %s[];\n" % n
    for n in "wp_flash it_key it_relic".split():
        b = overlay(n)
        w, hh, _ = pgm(n)
        total += len(b)
        c += "#define %s_H %d\n" % (("ov_" + n).upper(), hh)
        h += "    .export _ov_%s\n" % n + abytes("_ov_" + n, b)
        c += "extern unsigned char ov_%s[];\n" % n
    bh, inc = bank()
    c += "\n/* Objects of the bank (stream.s) */\n" + bh + "\n#endif\n"
    open(ROOT + "/game/bank.inc", "w").write(inc)
    open(ROOT + "/game/assets.inc", "w").write(h)
    open(ROOT + "/game/assets.h", "w").write(c)
    f = "; Generated by tools/mkassets.py: glyphs 32-90, five rows each, bits 7-3.\n"
    for k in range(32, 91):
        r = FONT.get(chr(k), "00000 00000 00000 00000 00000").split()
        f += "        .byte   " + ",".join("$%02X" % (int(x, 2) << 3) for x in r) + "\n"
    open(ROOT + "/game/font.inc", "w").write(f)
    s = LIC + "\n#ifndef SONGS_H\n#define SONGS_H\n\n"
    for n in songs.FRONT:
        b = songs.build(n)
        total += 0
        s += carray("song_" + n, b)
    open(ROOT + "/game/songs.h", "w").write(s + "\n#endif\n")
    for n in ("title", "rock", "choir", "cantor", "dawn"):
        w, hh, rows = pgm("pc_" + n)
        open("%s/gen/%s.bin" % (ROOT, n), "wb").write(literal4(rows))
    print("artwork resident in the game: %d bytes" % total)


main()
