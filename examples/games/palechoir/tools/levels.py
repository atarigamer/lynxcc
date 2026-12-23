# SPDX-License-Identifier: MIT
#
# Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
# Provided under the MIT License; copy it into your own projects freely.
# See the LICENSE file in the examples directory.
"""The five levels of Pale Choir.

A level is drawn with rectangles on a 32 x 32 grid that starts out solid. Each
room() takes a sector: floor and ceiling heights are in 1/32 cell (32 = one cell,
a person needs 20, steps up to 10 can be walked). Run this file to print the maps
and check them: python3 tools/levels.py
"""

MAXTHINGS = 70                          # NSTAT in game/game.h
MAXSECTORS = 48

# sector types, SEC_ in game/game.h
NONE, DOOR, LOCKED, SECRET, LIFT, CRUSH, PAD, HURT, EXIT, FLICKER, PULSE, TRIGGER = range(12)

# things, T_ in game/game.h
SOUP, MED, AMMO, KEY, SMG, THUR, RELIC, HALO = range(1, 9)
FIRE, BARREL = 16, 17
AC, PE, WA, CA = 32, 33, 34, 35
E, S, W, N = 0, 2, 4, 6                 # directions, y grows southwards


class Level:
    def __init__(self, name, textures, flats, start, song, sky=False,
                 bgfloor="stone", bgceil=None):
        self.name, self.textures, self.flats = name, textures, ["sky"] + flats
        self.sky, self.song = sky, song
        self.bgfloor, self.bgceil = bgfloor, bgceil or ("sky" if sky else "ceil")
        self.start = start              # cell x, cell y, direction * 32
        self.map = [0x80] * 1024
        self.sectors, self.things = [], []

    def sec(self, floor, ceil, ff=None, cf=None, lo="trim", up=None, dark=0, type=NONE, arg=0):
        t = lambda n: self.textures.index(n)
        self.sectors.append(dict(
            secf=floor, secc=ceil, ff=self.flats.index(ff or self.bgfloor),
            cf=self.flats.index(cf or self.bgceil), lo=t(lo), up=t(up or self.textures[0]),
            dk=dark, type=type, arg=arg))
        assert len(self.sectors) <= MAXSECTORS
        return len(self.sectors) - 1

    def like(self, s, **kw):
        d = dict(self.sectors[s])
        for k, v in kw.items():
            if k == "ff" or k == "cf":
                v = self.flats.index(v)
            if k == "lo" or k == "up":
                v = self.textures.index(v)
            assert k in d, k
            d[k] = v
        self.sectors.append(d)
        assert len(self.sectors) <= MAXSECTORS
        return len(self.sectors) - 1

    def room(self, x0, y0, x1, y1, s):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                assert 0 < x < 31 and 0 < y < 31, (x, y)
                self.map[y * 32 + x] = s

    def wall(self, x0, y0, x1, y1, tex):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.map[y * 32 + x] = 0x80 | self.textures.index(tex)

    def paint(self, x0, y0, x1, y1, tex, every=1, phase=0):
        """Retexture the solid cells of a rectangle, every n-th one."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if self.map[y * 32 + x] & 0x80 and (x + y) % every == phase:
                    self.map[y * 32 + x] = 0x80 | self.textures.index(tex)

    def dress(self, x0, y0, x1, y1, tex, *accents):
        """Walls of a room: a base, then (texture, every, phase) on top of it."""
        self.paint(x0, y0, x1, y1, tex)
        for a in accents:
            self.paint(x0, y0, x1, y1, *a)

    def door(self, x, y, floor, height=32, type=DOOR, tex="door", **kw):
        s = self.sec(floor, floor, up=tex, lo="trim", type=type, arg=floor + height, **kw)
        self.map[y * 32 + x] = s
        return s

    def thing(self, t, x, y, d=0, skill=0):
        """skill 0 always, 1 from Vigil up, 2 only on Martyrdom."""
        self.things.append((x, y, t, d | skill << 4))

    def many(self, t, cells, d=0, skill=0):
        for x, y in cells:
            self.thing(t, x, y, d, skill)

    def sorted_things(self):
        assert len(self.things) <= MAXTHINGS, len(self.things)
        return sorted(self.things, key=lambda t: -(t[2] >= 32))     # actors first


# --------------------------------------------------------------------------
def level1():
    """The Landing: a quay under open sky, the gatehouse, a first door and lift."""
    L = Level("THE LANDING", ["stone", "trim", "door", "sigil", "window", "weed", "brick", "banner", "wood",
                               "crate", "lamp", "shrine", "exit"],
              ["stone", "ceil", "water", "dark"], (3, 27, 192), "march", sky=True)
    quay = L.sec(32, 112)
    sea = L.sec(24, 112, ff="water")
    s1, s2, s3 = [L.sec(32 + 8 * i, 112) for i in (1, 2, 3)]
    gate = L.sec(56, 100, cf="ceil")
    hall = L.sec(56, 96, cf="ceil", dark=1)
    # the quay and the sea around it
    L.room(1, 20, 12, 29, quay)
    L.room(5, 25, 12, 29, sea)
    L.room(1, 20, 1, 24, sea)
    L.wall(8, 22, 8, 22, "trim")
    L.wall(9, 22, 9, 22, "trim")
    low = L.sec(48, 112, lo="trim")
    L.room(8, 23, 8, 23, low)
    L.room(7, 23, 7, 23, L.sec(40, 112, lo="trim"))
    # steps up to the gatehouse
    L.room(4, 19, 7, 19, s1)
    L.room(4, 18, 7, 18, s2)
    L.room(4, 17, 7, 17, s3)
    L.room(3, 13, 8, 16, gate)
    L.wall(3, 13, 3, 13, "sigil")
    L.wall(8, 13, 8, 13, "sigil")
    L.door(5, 12, 56, 32)
    L.room(6, 12, 6, 12, L.map[12 * 32 + 5])
    # the hall, with a sunken nave
    L.room(3, 3, 13, 11, hall)
    L.room(6, 5, 10, 8, L.sec(48, 96, ff="dark", cf="ceil", dark=1))
    L.dress(2, 2, 14, 12, "stone", ("window", 3, 0), ("banner", 6, 3))
    L.dress(0, 20, 13, 30, "weed")
    L.dress(15, 4, 21, 8, "brick", ("lamp", 4, 1))
    # east wing: corridor, storeroom with secret, lift to the wall walk
    L.door(14, 6, 56, 32)
    corr = L.sec(56, 88, cf="dark", dark=2, type=FLICKER)
    L.room(15, 5, 20, 7, corr)
    L.door(18, 8, 56, 32)
    store = L.sec(56, 100, cf="ceil", dark=1)
    L.dress(14, 9, 22, 15, "wood")
    L.room(15, 9, 21, 14, store)
    L.wall(17, 11, 17, 12, "crate")
    L.wall(20, 13, 20, 13, "crate")
    c1 = L.sec(72, 100, cf="ceil", lo="trim", dark=1)
    L.room(16, 11, 16, 11, c1)
    L.room(16, 12, 16, 12, L.sec(64, 100, cf="ceil", lo="trim", dark=1))
    L.door(15, 15, 56, 32, type=SECRET, tex="wood")
    L.room(14, 16, 16, 17, L.sec(56, 88, cf="ceil"))
    L.door(21, 6, 56, 32)
    lobby = L.sec(56, 128, cf="ceil", dark=1)
    L.dress(22, 3, 27, 9, "brick", ("shrine", 4, 3), ("banner", 4, 1))
    L.room(22, 4, 25, 8, lobby)
    lift = L.sec(56, 128, ff="dark", cf="ceil", lo="sigil", type=LIFT, arg=92)
    L.room(26, 5, 27, 7, lift)
    walk = L.sec(92, 140)
    L.room(28, 5, 29, 24, walk)
    L.room(18, 20, 29, 24, walk)
    # a drop from the wall walk back to a courtyard with the exit
    yard = L.sec(60, 140)
    L.room(18, 25, 29, 29, yard)
    L.room(21, 22, 24, 24, L.sec(60, 140, ff="dark"))
    L.wall(23, 27, 23, 27, "sigil")
    L.room(15, 26, 17, 27, L.sec(60, 100, cf="ceil"))
    L.room(14, 26, 14, 27, L.sec(60, 100, ff="water", cf="ceil", type=EXIT))
    L.wall(13, 26, 13, 27, "exit")
    # population
    L.many(AC, [(6, 14), (4, 9), (12, 4), (18, 6), (24, 5)], S)
    L.many(AC, [(29, 14), (22, 28)], N)
    L.many(AC, [(3, 21), (12, 10), (19, 13)], S, 1)
    L.many(AC, [(27, 21), (28, 28), (9, 6)], W, 2)
    L.many(PE, [(8, 7), (20, 21)], W)
    L.many(PE, [(16, 6), (26, 27)], W, 1)
    L.thing(SMG, 13, 3)
    L.many(SOUP, [(10, 21), (15, 13), (25, 8), (19, 28)])
    L.many(MED, [(3, 11), (29, 23)])
    L.many(RELIC, [(16, 11), (14, 17), (15, 17), (16, 17), (8, 23), (22, 22), (23, 22)])
    L.thing(THUR, 16, 16)
    L.many(AMMO, [(14, 16), (29, 6)])
    L.many(FIRE, [(4, 15), (7, 15), (3, 7), (13, 7), (22, 8), (19, 25)])
    L.many(BARREL, [(11, 21), (12, 21), (16, 13), (27, 28)])
    return L


def level2():
    """The Refectory: a hub with a key in the kitchens, jump pads and a gallery."""
    L = Level("THE REFECTORY", ["iron", "trim", "door", "lock", "pipes", "crate", "stone", "wood", "books",
                                 "banner", "bars", "lamp", "brick", "shrine", "cogs", "exit"],
              ["tile", "ceil", "dark", "ember"], (15, 29, 192), "march",
              bgfloor="tile")
    hub = L.sec(40, 120, dark=1)
    L.room(11, 12, 20, 21, hub)
    table = L.sec(50, 120, ff="dark", lo="crate", dark=1)
    L.room(13, 14, 13, 19, table)
    L.room(18, 14, 18, 19, table)
    L.wall(11, 12, 11, 12, "pipes")
    L.wall(20, 12, 20, 12, "pipes")
    L.wall(11, 21, 11, 21, "pipes")
    L.wall(20, 21, 20, 21, "pipes")
    entry = L.sec(40, 84, dark=2)
    L.room(14, 25, 17, 30, entry)
    L.room(15, 22, 16, 22, L.sec(40, 72, dark=2))
    L.door(15, 24, 40)
    L.room(16, 24, 16, 24, L.map[24 * 32 + 15])
    L.room(14, 23, 17, 23, entry)
    # gallery round the hub, reached by the jump pads
    gal = L.sec(76, 120, ff="dark", dark=1)
    L.room(10, 13, 10, 20, gal)
    L.room(21, 13, 21, 20, gal)
    pad = L.sec(40, 120, ff="ember", type=PAD, arg=64)
    L.room(11, 16, 11, 17, pad)
    L.room(20, 16, 20, 17, pad)
    # west: kitchens, the fire pit, the key
    L.door(10, 12, 40)
    L.map[12 * 32 + 10] = 0x80
    L.sectors.pop()
    L.door(14, 11, 40)
    kitch = L.sec(40, 88, dark=2)
    L.room(3, 3, 15, 10, kitch)
    pit = L.sec(32, 88, ff="ember", type=HURT, arg=6)
    L.room(6, 5, 10, 8, pit)
    br = L.sec(40, 88, ff="dark", dark=1)
    L.room(8, 5, 8, 8, br)
    L.room(3, 4, 3, 9, L.sec(56, 88, ff="dark", lo="crate", dark=1))
    L.room(4, 9, 4, 9, L.sec(48, 88, dark=1))
    # west gallery leads to the scullery
    L.room(7, 16, 9, 17, L.sec(76, 108, ff="dark", dark=2, type=FLICKER))
    scul = L.sec(60, 108, dark=2)
    L.room(2, 13, 6, 20, scul)
    L.wall(4, 15, 4, 15, "crate")
    L.wall(4, 18, 4, 18, "crate")
    L.room(2, 21, 3, 24, L.sec(52, 90, dark=3))
    L.door(4, 24, 52)
    L.room(5, 23, 10, 26, L.sec(52, 90, dark=1))
    L.door(11, 25, 44, 40)
    L.room(12, 25, 13, 25, entry)
    # east: locked chapel and the way out
    L.room(22, 16, 23, 17, L.sec(76, 108, ff="dark", dark=1))
    L.door(24, 16, 76, type=LOCKED, tex="lock")
    L.room(24, 17, 24, 17, L.map[16 * 32 + 24])
    chap = L.sec(76, 136, dark=1, type=PULSE, arg=3)
    L.room(25, 11, 30, 22, chap)
    L.wall(27, 13, 27, 13, "pipes")
    L.wall(27, 20, 27, 20, "pipes")
    L.room(28, 10, 29, 10, L.sec(76, 108, dark=2))
    L.door(28, 9, 76)
    L.room(29, 9, 29, 9, L.map[9 * 32 + 28])
    L.room(26, 5, 30, 8, L.sec(76, 116, dark=2))
    L.room(27, 3, 28, 4, L.sec(76, 108, ff="ember", type=EXIT))
    # east ground floor: crushers guard a store
    L.door(17, 11, 40)
    pas = L.sec(40, 80, dark=2)
    L.room(17, 7, 23, 10, pas)
    for i, x in enumerate((19, 21)):
        L.room(x, 7, x, 10, L.sec(40, 80, ff="dark", up="pipes", dark=1, type=CRUSH, arg=46))
    L.room(20, 3, 24, 6, L.sec(40, 88, dark=1))
    L.door(17, 5, 40, type=SECRET, tex="brick")
    L.room(18, 5, 19, 5, L.sec(40, 72, dark=2))
    L.room(17, 5, 17, 5, L.map[5 * 32 + 17])
    L.room(16, 5, 16, 5, kitch)
    L.dress(2, 2, 17, 11, "brick", ("lamp", 5, 2))
    L.dress(1, 12, 9, 27, "brick", ("crate", 5, 1))
    L.dress(18, 2, 25, 11, "iron", ("cogs", 3, 1))
    L.dress(9, 11, 22, 22, "wood", ("banner", 4, 2))
    L.dress(11, 23, 18, 31, "iron", ("bars", 2, 1))
    L.dress(24, 9, 31, 23, "stone", ("shrine", 4, 1), ("books", 4, 3))
    L.dress(25, 2, 31, 8, "stone", ("lamp", 3, 0))
    L.paint(27, 2, 28, 2, "exit")
    for c in ((11, 12), (20, 12), (11, 21), (20, 21), (27, 13), (27, 20)):
        L.paint(c[0], c[1], c[0], c[1], "pipes")
    L.paint(4, 15, 4, 18, "crate")
    L.many(AC, [(15, 13), (10, 15), (21, 18), (4, 7), (13, 9), (20, 9), (3, 14)], S)
    L.thing(WA, 28, 12, S)
    L.many(AC, [(7, 24), (26, 21), (28, 7)], N)
    L.many(AC, [(12, 13), (5, 19), (30, 16), (22, 4)], S, 1)
    L.many(AC, [(16, 20), (9, 25)], N, 2)
    L.thing(WA, 29, 6, N, 2)
    L.many(PE, [(14, 4), (5, 10), (3, 19), (26, 16)], E)
    L.many(PE, [(17, 13), (18, 8), (29, 19)], S, 1)
    L.thing(KEY, 3, 5)
    L.many(SOUP, [(14, 28), (12, 9), (2, 13), (10, 26), (25, 22)])
    L.many(MED, [(24, 3), (23, 16), (6, 13)])
    L.many(AMMO, [(20, 3), (30, 11), (15, 3)])
    L.thing(THUR, 22, 3)
    L.thing(HALO, 8, 6)
    L.many(RELIC, [(13, 15), (13, 18), (18, 15), (18, 18), (10, 13), (21, 13), (18, 5), (19, 5)])
    L.many(FIRE, [(14, 26), (17, 26), (12, 20), (19, 13), (3, 10), (30, 22), (26, 8)])
    L.many(BARREL, [(11, 8), (12, 8), (22, 5), (6, 14), (30, 5)])
    return L


def level3():
    """The Ossuary: dark, stepped, secrets; wardens for the first time."""
    L = Level("THE OSSUARY", ["skulls", "trim", "door", "lock", "stone", "sigil", "tomb", "weed", "bars",
                               "shrine", "mask", "brick", "exit"],
              ["dark", "ceil", "water", "stone"], (2, 2, 0), "deep",
              bgfloor="dark")
    a = L.sec(96, 136, dark=2)
    L.room(1, 1, 6, 5, a)
    # the long stair down
    x = 7
    for i in range(6):
        L.room(x + i, 2, x + i, 3, L.sec(88 - 8 * i, 128 - 7 * i, dark=2 + i // 2))
    vault = L.sec(40, 112, dark=2, type=PULSE, arg=2)
    L.room(13, 1, 24, 10, vault)
    for c in ((15, 3), (15, 8), (19, 3), (19, 8), (22, 3), (22, 8)):
        L.wall(c[0], c[1], c[0], c[1], "skulls")
    pool = L.sec(32, 112, ff="water", dark=1)
    L.room(16, 4, 21, 7, pool)
    isle = L.sec(42, 112, lo="sigil", dark=0)
    L.room(18, 5, 19, 6, isle)
    # south: catacomb maze
    L.door(14, 11, 40)
    cat = L.sec(40, 72, dark=3)
    L.room(11, 12, 24, 20, cat)
    for r in ((12, 13, 13, 14), (15, 13, 15, 17), (17, 12, 17, 13), (17, 15, 20, 15), (19, 17, 19, 20),
              (22, 13, 22, 17), (12, 16, 13, 16), (12, 18, 13, 19), (15, 19, 17, 19), (21, 19, 22, 19)):
        L.wall(r[0], r[1], r[2], r[3], "skulls")
    dim = L.sec(40, 72, dark=4, type=FLICKER)
    L.room(18, 12, 21, 14, dim)
    L.room(14, 16, 14, 20, dim)
    # west crypt with the key, on a dais, ambush closets
    L.room(9, 15, 10, 16, L.sec(40, 72, dark=3))
    L.door(8, 15, 40)
    L.room(8, 16, 8, 16, L.map[15 * 32 + 8])
    crypt = L.sec(40, 112, dark=2)
    L.room(1, 11, 7, 20, crypt)
    clo = L.sec(40, 40, up="tomb", dark=2, type=NONE, arg=80)
    L.room(1, 11, 7, 11, clo)
    L.room(1, 20, 7, 20, clo)
    trig = L.sec(56, 112, lo="sigil", dark=1, type=TRIGGER, arg=clo)
    L.room(2, 14, 4, 17, L.sec(48, 112, dark=1))
    L.room(2, 15, 3, 16, trig)
    # east: drowned passage under a lift, locked gate
    L.door(25, 14, 40)
    L.room(26, 13, 30, 15, cat)
    wet = L.sec(30, 84, ff="water", dark=2)
    L.room(27, 16, 30, 24, wet)
    L.room(28, 18, 29, 22, L.sec(36, 84, lo="stone", dark=2))
    lift = L.sec(28, 128, ff="stone", lo="sigil", dark=1, type=LIFT, arg=72)
    L.room(27, 25, 28, 26, lift)
    led = L.sec(72, 128, dark=1)
    L.room(18, 24, 26, 28, led)
    L.room(27, 27, 29, 28, led)
    L.wall(23, 26, 23, 26, "sigil")
    L.wall(20, 26, 20, 26, "sigil")
    L.door(17, 26, 72, type=LOCKED, tex="lock")
    shrine = L.sec(72, 144, dark=1, type=PULSE, arg=3)
    L.room(6, 23, 16, 29, shrine)
    L.room(9, 24, 13, 28, L.sec(64, 144, ff="water", dark=0))
    L.room(11, 26, 11, 26, L.sec(74, 144, lo="sigil", dark=0))
    L.wall(9, 24, 9, 24, "skulls")
    L.wall(13, 24, 13, 24, "skulls")
    L.wall(9, 28, 9, 28, "skulls")
    L.wall(13, 28, 13, 28, "skulls")
    L.room(4, 26, 5, 26, L.sec(72, 104, dark=2))
    L.room(2, 25, 3, 27, L.sec(72, 104, ff="stone", type=EXIT))
    L.dress(0, 0, 6, 6, "brick", ("bars", 3, 1))
    L.dress(7, 1, 12, 4, "stone")
    L.paint(13, 0, 25, 11, "tomb", 3, 1)
    L.paint(10, 12, 25, 21, "tomb", 5, 2)
    L.dress(0, 10, 7, 21, "tomb", ("mask", 4, 2))
    L.dress(26, 12, 31, 26, "weed")
    L.dress(18, 23, 30, 29, "stone", ("bars", 5, 0))
    L.dress(1, 22, 16, 30, "stone", ("mask", 4, 0), ("shrine", 4, 2))
    L.paint(1, 25, 1, 27, "exit")
    for c in ((23, 26), (20, 26)):
        L.paint(c[0], c[1], c[0], c[1], "sigil")
    for c in ((9, 24), (13, 24), (9, 28), (13, 28)):
        L.paint(c[0], c[1], c[0], c[1], "skulls")
    # secret off the vault
    L.door(25, 5, 40, type=SECRET, tex="skulls")
    L.room(26, 3, 29, 8, L.sec(40, 90, dark=1))
    L.many(PE, [(22, 5), (13, 9), (13, 15), (20, 18), (24, 25)], N)
    L.many(AC, [(15, 5), (24, 12)], N)
    L.many(PE, [(2, 11), (6, 11), (4, 20)], S)
    L.many(PE, [(23, 2), (16, 18), (18, 27), (3, 20)], W, 1)
    L.thing(AC, 28, 14, W, 1)
    L.many(PE, [(5, 11), (11, 20)], S, 2)
    L.thing(AC, 19, 13, S, 2)
    L.many(WA, [(20, 2), (6, 13), (28, 20), (11, 26)], W)
    L.many(WA, [(23, 9), (14, 24)], W, 1)
    L.many(WA, [(24, 20), (7, 29)], N, 2)
    L.thing(KEY, 2, 15)
    L.many(SOUP, [(1, 5), (24, 1), (11, 14), (7, 18), (30, 13), (19, 24)])
    L.many(MED, [(24, 10), (1, 18), (22, 28), (30, 24)])
    L.many(AMMO, [(18, 5), (16, 14), (29, 27), (6, 1), (1, 12)])
    L.thing(THUR, 19, 6)
    L.many(RELIC, [(26, 3), (27, 3), (28, 3), (29, 3), (29, 8), (11, 12), (22, 20), (30, 20), (7, 23), (7, 14)])
    L.thing(HALO, 27, 6)
    L.many(FIRE, [(6, 5), (13, 1), (24, 7), (5, 13), (5, 18), (26, 28), (16, 23), (16, 29)])
    return L


def level4():
    """The Organ Loft: a tall climb through the bell tower, wardens and rifles."""
    L = Level("THE ORGAN LOFT", ["pipes", "trim", "door", "lock", "window", "stone", "cogs", "books", "wood",
                                  "mask", "banner", "brick", "shrine", "exit"],
              ["stone", "ceil", "ember", "dark"], (15, 30, 192), "march", sky=True)
    fore = L.sec(32, 176)
    L.room(12, 25, 19, 30, fore)
    L.door(15, 24, 32, 40)
    L.room(16, 24, 16, 24, L.map[24 * 32 + 15])
    base = L.sec(32, 160, cf="ceil", dark=1)
    L.room(8, 8, 23, 23, base)
    # a stair winds up the four walls of the tower
    h = 32
    steps = [(8, 23 - i) for i in range(2, 15)]
    for i, (x, y) in enumerate(steps):
        if i % 2 == 0:
            h += 8
            s = L.sec(h, 160, cf="ceil", dark=1)
        L.room(x, y, x + 1, y, s)
    north = L.sec(h, 160, cf="ceil", dark=1)            # 88
    L.room(8, 8, 23, 9, north)
    for i in range(4):
        L.room(22, 10 + i * 2, 23, 11 + i * 2, L.sec(h + 8 * (i + 1), 160, cf="ceil", dark=1))
    top = L.sec(h + 32, 160, cf="ceil", dark=0)         # 120
    L.room(22, 18, 23, 23, top)
    # the great organ in the middle, with a fire pit at its feet
    L.wall(13, 13, 18, 16, "pipes")
    L.room(12, 17, 19, 19, L.sec(22, 160, ff="ember", cf="ceil", type=HURT, arg=6))
    L.room(15, 17, 16, 19, L.sec(32, 160, cf="ceil"))
    # west: sacristy with the key, by the first landing
    L.door(7, 9, 88)
    L.room(1, 6, 6, 12, L.sec(88, 136, cf="ceil", dark=1))
    L.wall(3, 8, 3, 8, "stone")
    L.wall(3, 10, 3, 10, "stone")
    # east: the wall walk under the sky, from the top landing
    L.door(24, 21, 120, 34, type=LOCKED, tex="lock")
    walk = L.sec(120, 176)
    L.room(25, 12, 29, 28, walk)
    L.wall(27, 15, 27, 15, "stone")
    L.wall(27, 19, 27, 19, "stone")
    L.wall(27, 24, 27, 24, "stone")
    L.door(27, 11, 120, 40)
    L.room(25, 5, 30, 10, L.sec(120, 168, cf="ceil", dark=1, type=FLICKER))
    L.room(27, 3, 28, 4, L.sec(120, 160, ff="ember", cf="ceil", type=EXIT))
    # ground floor west: store behind a crusher, pad to the sacristy secret
    L.room(4, 22, 7, 23, L.sec(32, 80, cf="dark", dark=2))
    L.room(6, 22, 6, 23, L.sec(32, 80, ff="dark", cf="ceil", up="pipes", type=CRUSH, arg=38))
    L.room(1, 17, 3, 23, L.sec(32, 88, cf="ceil", dark=2))
    # forecourt secret
    L.door(20, 27, 32, type=SECRET, tex="stone")
    L.room(21, 26, 23, 28, L.sec(32, 80, cf="ceil", dark=1))
    L.dress(0, 16, 7, 24, "brick")
    L.dress(7, 7, 24, 24, "stone", ("window", 4, 1), ("cogs", 4, 3))
    L.paint(13, 13, 18, 16, "pipes")
    L.dress(0, 5, 6, 13, "wood", ("books", 2, 1))
    L.dress(11, 25, 20, 31, "stone", ("banner", 4, 2))
    L.dress(24, 12, 30, 29, "stone", ("shrine", 5, 2))
    L.dress(24, 2, 31, 10, "pipes", ("mask", 3, 1))
    L.paint(27, 2, 28, 2, "exit")
    return L


def fill4(L):
    L.many(AC, [(11, 21), (20, 21), (11, 11), (20, 12), (5, 7)], S)
    L.many(PE, [(13, 8), (2, 18)], S)
    L.many(AC, [(29, 14), (25, 27), (26, 6)], W)
    L.many(AC, [(14, 20), (17, 11), (28, 22), (13, 26)], S, 1)
    L.thing(PE, 19, 9, S, 1)
    L.thing(PE, 12, 22, W, 2)
    L.many(AC, [(5, 11), (29, 9), (29, 25)], W, 2)
    L.many(WA, [(16, 12), (22, 8), (22, 20), (29, 18), (28, 7)], S)
    L.many(WA, [(10, 13), (26, 26)], S, 1)
    L.many(WA, [(20, 14), (30, 5)], S, 2)
    L.thing(KEY, 1, 9)
    L.many(SOUP, [(12, 30), (19, 30), (22, 27), (21, 23), (6, 12), (25, 12)])
    L.many(MED, [(1, 20), (13, 9), (29, 28), (25, 10)])
    L.many(AMMO, [(1, 17), (19, 25), (10, 22), (23, 23), (30, 10), (23, 28)])
    L.thing(THUR, 23, 26)
    L.thing(HALO, 15, 18)
    L.many(RELIC, [(21, 26), (21, 28), (3, 20), (3, 17), (1, 6), (1, 12), (25, 28), (11, 15), (20, 15)])
    L.many(FIRE, [(12, 25), (19, 25 + 1), (14, 21), (17, 21), (6, 6), (25, 20), (29, 21), (25, 5)])
    L.many(BARREL, [(21, 10), (11, 16), (26, 13), (2, 22), (28, 28)])
    return L


def level5():
    """The Pale Bell: an arena for the Cantor."""
    L = Level("THE PALE BELL", ["stone", "trim", "sigil", "door", "pipes", "mask", "banner", "shrine", "bars"],
              ["stone", "ember", "dark"], (15, 29, 192), "bell", sky=True)
    ante = L.sec(40, 90, cf="dark", dark=1)
    L.room(13, 26, 18, 30, ante)
    L.door(15, 25, 40, 44)
    L.room(16, 25, 16, 25, L.map[25 * 32 + 15])
    yard = L.sec(40, 168)
    L.room(5, 5, 26, 24, yard)
    # corner towers with ammunition, by jump pad
    for x, y in ((6, 6), (24, 6), (6, 22), (24, 22)):
        L.room(x, y, x + 1, y + 1, L.sec(76, 168, ff="dark", lo="pipes"))
    pad = L.sec(40, 168, ff="ember", type=PAD, arg=64)
    for x, y in ((8, 8), (23, 8), (8, 21), (23, 21)):
        L.room(x, y, x, y, pad)
    # cloister pillars and the central dais
    for x in (10, 15, 16, 21):
        for y in (10, 19):
            L.wall(x, y, x, y, "sigil" if x in (15, 16) else "stone")
    L.wall(10, 14, 10, 15, "stone")
    L.wall(21, 14, 21, 15, "stone")
    L.room(13, 12, 18, 17, L.sec(48, 168))
    L.room(14, 13, 17, 16, L.sec(56, 168, ff="dark"))
    L.room(5, 13, 5, 16, L.sec(30, 168, ff="ember", type=HURT, arg=6))
    L.room(26, 13, 26, 16, L.map[13 * 32 + 5])
    L.dress(4, 4, 27, 24, "stone", ("mask", 4, 1), ("banner", 4, 3))
    for x in (15, 16):
        for y in (10, 19):
            L.paint(x, y, x, y, "sigil")
    L.dress(12, 25, 19, 31, "bars", ("shrine", 2, 1))
    L.thing(CA, 15, 8, S)
    L.many(AC, [(12, 7), (19, 7), (9, 17)], S)
    L.thing(PE, 22, 17, S)
    L.many(AC, [(7, 12), (12, 21)], S, 1)
    L.thing(WA, 24, 12, S, 1)
    L.many(AC, [(19, 21), (16, 6)], S, 2)
    L.thing(WA, 15, 12, S, 2)
    L.many(AMMO, [(6, 6), (25, 6), (6, 23), (25, 23), (13, 30), (18, 30), (15, 14)])
    L.many(MED, [(7, 7), (24, 7), (7, 22), (24, 22), (13, 27)])
    L.many(SOUP, [(18, 27), (5, 9), (26, 9), (5, 20), (26, 20), (14, 24), (17, 24)])
    L.thing(THUR, 15, 27)
    L.thing(HALO, 16, 14)
    L.many(FIRE, [(13, 28), (18, 28), (13, 12), (18, 12), (13, 17), (18, 17), (11, 5), (20, 5)])
    L.many(BARREL, [(9, 5), (22, 5), (9, 24), (22, 24)])
    return L


LEVELS = [level1(), level2(), level3(), fill4(level4()), level5()]


# --------------------------------------------------------------------------
def check(L):
    """Flood fill with the player's own movement rules; reports what cannot be reached."""
    sx, sy, _ = L.start
    S_, M = L.sectors, L.map
    assert all(M[i] & 0x80 for y in range(32) for i in (y * 32, y * 32 + 31, y, 31 * 32 + y)), "open border"
    pads = [i for i in range(1024) if not M[i] & 0x80 and S_[M[i]]["type"] == PAD]
    key = False
    want = {(x, y): t for x, y, t, _ in L.things}
    fires = {c for c in want if want[c] == FIRE}        # nobody gets past one in its own cell
    opened = set()
    def exits(x, y):
        """Cells the player can move to from this one."""
        s = S_[M[y * 32 + x]]
        tops, reach = [s["secf"]], 1
        if s["type"] == LIFT:
            tops.append(s["arg"])
        if s["type"] == PAD:                    # a second in the air: three cells
            v = s["arg"] * 4
            tops.append(s["secf"] + v * v // (2 * 9 * 64) - 8)
            reach = 3
        low = min(s["secf"], s["arg"]) if s["type"] == LIFT else s["secf"] if s["type"] == PAD else 0
        out, edge = set(), {(x, y)}      # (low: a lift or pad passes all heights on its way)
        for _ in range(reach):
            new = set()
            for cx, cy in edge:
                for nx, ny in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                    m = M[ny * 32 + nx]
                    if m & 0x80 or (nx, ny) in out or (nx, ny) in fires:
                        continue
                    d = S_[m]
                    if d["type"] == LOCKED and not key:
                        continue
                    c = d["arg"] if d["type"] in (DOOR, LOCKED, SECRET) or m in opened else d["secc"]
                    lo = min(d["secf"], d["arg"]) if d["type"] == LIFT else d["secf"]
                    if any(lo - t <= 10 and c - max(lo, low if low else t) >= 21 for t in tops):
                        new.add((nx, ny))
            out |= new
            edge = new
        return out

    while True:
        seen = {(sx, sy)}
        todo = [(sx, sy)]
        while todo:
            for c in exits(*todo.pop()):
                if c not in seen:
                    seen.add(c)
                    todo.append(c)
        n = (key, len(opened))
        key = key or any(want.get(c) == KEY for c in seen)
        opened |= {S_[M[y * 32 + x]]["arg"] for x, y in seen if S_[M[y * 32 + x]]["type"] == TRIGGER}
        if n == (key, len(opened)):
            break
    bad = []
    for x, y, t, _ in L.things:
        if M[y * 32 + x] & 0x80:
            bad.append("thing %d in a wall at %d,%d" % (t, x, y))
        elif (x, y) not in seen and t < 16:
            bad.append("item %d out of reach at %d,%d" % (t, x, y))
        elif (x, y) not in seen and t != FIRE:
            bad.append("(thing %d cut off at %d,%d)" % (t, x, y))
    if len(want) != len(L.things):
        from collections import Counter
        bad.append("shared cells %s" % [c for c, n in Counter((t[0], t[1]) for t in L.things).items() if n > 1])
    ex = [c for c in seen if S_[M[c[1] * 32 + c[0]]]["type"] == EXIT]
    if not ex and not any(t[2] == CA for t in L.things):
        bad.append("NO WAY OUT")
    if ex:                                      # nowhere to get stuck
        back = {c: set() for c in seen}
        for c in seen:
            for n in exits(*c):
                back[n].add(c)
        ok, todo = set(ex), list(ex)
        while todo:
            for c in back[todo.pop()]:
                if c not in ok:
                    ok.add(c)
                    todo.append(c)
        if seen - ok:
            bad.append("traps %s" % sorted(seen - ok)[:12])
    holes = [(i % 32, i // 32) for i in range(1024) if not M[i] & 0x80 and (i % 32, i // 32) not in seen | fires]
    if holes:
        bad.append("unreached cells %s" % holes[:12])
    return bad


def show(L):
    ch = {SOUP: "s", MED: "+", AMMO: "a", KEY: "K", SMG: "g", THUR: "T", RELIC: "r", HALO: "O",
          FIRE: "f", BARREL: "b", AC: "A", PE: "P", WA: "W", CA: "C"}
    t = {(x, y): ch[k] for x, y, k, _ in L.things}
    tc = " DLSl!^~XFU?"
    out = []
    for y in range(32):
        r = ""
        for x in range(32):
            m = L.map[y * 32 + x]
            k = "#" if m & 0x80 else tc[L.sectors[m]["type"]]
            if k == " ":
                k = "."
            r += t.get((x, y), "@" if (x, y) == L.start[:2] else k)
        out.append(r)
    return "\n".join(out)


if __name__ == "__main__":
    for L in LEVELS:
        print("\n%s: %d sectors, %d things" % (L.name, len(L.sectors), len(L.things)))
        print(show(L))
        for b in check(L):
            print("  !", b)
