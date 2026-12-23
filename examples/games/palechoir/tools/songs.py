# SPDX-License-Identifier: MIT
#
# Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
# Provided under the MIT License; copy it into your own projects freely.
# See the LICENSE file in the examples directory.
"""The music of Pale Choir, in a small text notation.

A track is a string of tokens: `l4` note length in ticks, `o2` octave, `@1`
instrument (audio.s), `c d e f g a b` with + for sharp, `r` rest, `[ ... ]3`
repeats. A note may carry its own length, `c8`, and `>` `<` shift the octave.
"""
import re

SEMI = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}


def expand(s):
    while True:
        m = re.search(r"\[([^\[\]]*)\](\d+)", s)
        if not m:
            return s
        s = s[:m.start()] + " " + (m.group(1) + " ") * int(m.group(2)) + s[m.end():]


def track(s):
    out, octv, length, cur = [], 2, 4, None
    ticks = 0
    for t in expand(s).split():
        if t[0] == "o":
            octv = int(t[1:])
        elif t == ">":
            octv += 1
        elif t == "<":
            octv -= 1
        elif t[0] == "l":
            length = int(t[1:])
        elif t[0] == "@":
            out.append(0x70 + int(t[1:]))
        else:
            m = re.fullmatch(r"([a-gr])(\+?)(\d*)", t)
            assert m, t
            n = int(m.group(3) or length)
            assert 0 < n < 127
            if n != cur:
                out.append(0x80 | n)
                cur = n
            ticks += n
            if m.group(1) == "r":
                out.append(0x60)
            else:
                v = SEMI[m.group(1)] + (1 if m.group(2) else 0)
                assert 0 <= octv <= 5 and v < 12
                out.append(octv << 4 | v)
    return bytes(out) + b"\xff", ticks


# tempo (frames per tick), voice 0, voice 1, voice 2
SONGS = {
    # The Hymn of the Rock: slow organ over a tolling bass, D minor
    "hymn": (9,
        "@0 l8 o2 d f a f  c e g e  < a+ > d f d  < a > c+ e c+"
        " d f a f  < g a+ > d < a+ >  < a > e < a >  c+  d a d16",
        "@1 l16 o1 d d c c < a+ a+ a a > d d < g g a a > d d",
        "@0 l8 o3 a16 f8 e  g16 e8 d  f16 d8 c+  e24 c+8"
        " a16 > d8 < a  a+16 a8 g  e8 f g e  d32"),
    # Boots on the Stairs: driving bass and drum, E minor
    "march": (7,
        "@1 l2 o1 [ e e > e < e e g e a+ ]4 [ c c > c < c c e c g ]2 [ d d > d < d f+ d a a ]2",
        "@4 l4 o3 [ c o5 c o3 c o5 c2 c2 ]8",
        "@2 l4 o3 [ r16 r16 ]2 e8 g a+ a  g e < b > d  e8 g8 a+ > d < b8  c8 < g > e d8 < b8  d f+ a > c < a8 f+8 e16 r12 b8 a8 g8 r8"),
    # Under the Sea Gate: sparse, drone and drips
    "deep": (8,
        "@5 l32 o1 e e f f e e d+ d+",
        "@3 l4 o4 [ e r8 b r16 ]2 [ f r8 > c r16 < ]2 [ e r8 g r a+ r8 ]2 [ d+ r a r r b r8 ]2",
        "@1 l8 o1 [ e r24 ]4 [ e r e4 e4 r8 ]2 [ d+ r24 ]2"),
    # The Pale Bell: the boss
    "bell": (6,
        "@1 l2 o1 [ d d > d < d d+ d > d+ < d ]4 [ f f > f < f f+ f > f+ < f ]2 [ c+ c+ > c+ < c+ e c+ g e ]2",
        "@4 l2 o3 [ c r o5 c c o3 c c o5 c r ]8",
        "@0 l16 o3 d a g+8 a8 f16  d a > c8 < a+8 a16  f > c < b8 a+8 g+16  c+ g e8 g8 a+16"),
    # Colour: the ending, D major
    "dawn": (9,
        "@0 l8 o2 d f+ a f+  g b > d < b  a > c+ e c+ <  d f+ a f+  < b > d f+ d  < g b > d < b  a > c+ e c+  d f+ d16",
        "@1 l32 o1 d g a d < b > < g a > d",
        "@0 l8 o3 f+ a > d16 <  b a g16  e g > c+16 <  a16 f+  a  b > d c+ < b  g b > d16  c+ < b a g  f+32"),
}
FRONT = ["hymn", "dawn"]


def build(name):
    tempo, *tr = SONGS[name]
    parts = [track(t) for t in tr]
    longest = max(p[1] for p in parts)          # shorter voices just repeat
    assert all(longest % p[1] == 0 for p in parts), (name, [p[1] for p in parts])
    out, pos = bytes([tempo]), 7
    for p, _ in parts:
        out += bytes([pos & 255, pos >> 8])
        pos += len(p)
    return out + b"".join(p for p, _ in parts)
