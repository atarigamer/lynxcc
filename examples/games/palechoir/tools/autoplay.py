#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
# Provided under the MIT License; copy it into your own projects freely.
# See the LICENSE file in the examples directory.
"""Plays Pale Choir on the test bench, to prove that its levels can be finished.

    python3 tools/autoplay.py 1 2 3 4 5 [--skill 0..2] [--god] [--delay N] [--shots DIR]

Needs "make" and "make lynxtest" first. The player reads the game's memory and
answers only through the joypad (with --god it also keeps itself invulnerable).
It collects everything in reach, fights what it sees and then takes the exit.
Each level starts with the weapons one would have by then. Runs differ from
build to build, since the smallest change in timing changes every fight.
"""
import argparse
import heapq
import math
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
UP, DOWN, LEFT, RIGHT, OPT1, B, A = 0x80, 0x40, 0x20, 0x10, 8, 2, 1
HZ = 75
DOOR, LOCKED, SECRET, LIFT, CRUSH, PAD, HURT, EXIT, TRIGGER = 1, 2, 3, 4, 5, 6, 7, 8, 11
SOUP, MED, AMMO, FIRE, BARREL, CANTOR = 1, 2, 3, 16, 17, 35
DYING = 5                               # A_DIE in game.h
NSTAT, NTHING, NSEC = 70, 84, 48
STATE = "bdb8"
#           weapons, rockets on arrival
ARRIVE = [(1, 0), (3, 0), (3, 4), (7, 6), (7, 8)]


class Bench:
    def __init__(self, level, skill, delay):
        self.p = subprocess.Popen([ROOT + "/lynxtest", ROOT + "/palechoir.lnx", ROOT + "/game.lbl"],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.t = 0
        weapons, rockets = ARRIVE[level]
        if level == 0:                  # as if a game were under way: CONTINUE
            self.do("run 60\npoke bdcf 01\npoke bdbc %02x\npoke bdc0 64 00 01 00" % skill)
            self.tap(DOWN)
        else:                           # as if the level before had just ended
            for _ in range(12):
                self.do("poke %s 43 50 01 %02x %02x 00 01 01 64 %02x %02x 00 00 00\nrun 1"
                        % (STATE, level - 1, skill, rockets, weapons))
            self.do("run 60")
        self.tap(A)
        self.joy(0, 100)
        self.tap(A)
        self.tap(A)
        self.joy(0, 150 + delay)
        self.do("poke bdba 00")
        self.t = 0

    def do(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()

    def joy(self, bits, frames):
        self.do("joy %x\nrun %d" % (bits, frames))
        self.t += frames

    def tap(self, bits):
        self.joy(bits, 4)
        self.joy(0, 10)

    def peek(self, name, n=1):
        self.do("peek %s %d" % (name, n))
        for line in self.p.stdout:
            if line.startswith(name + ":"):
                return [int(v, 16) for v in line.split(":")[1].split()]
        raise SystemExit("the test bench stopped")

    def word(self, name):
        lo, hi = self.peek(name, 2)
        return (lo | hi << 8) - (65536 if hi > 127 else 0)

    def close(self):
        self.p.stdin.close()
        self.p.wait()


class Player:
    def __init__(self, level, skill, god, shots, delay=0):
        self.b = Bench(level, skill, delay)
        self.level, self.god, self.shots = level, god, shots
        self.map = self.b.peek("_um_map", 1024)
        self.given_up = set()           # items that could not be had
        self.ignore = {}                # enemy: time until which shooting it is no use
        self.jump, self.jumped = None, 0
        self.misses = self.side = self.fired = self.nshot = 0
        self.switched = self.shot_at = 0
        self.goal, self.goal_t = None, 0
        self.last, self.still = None, 0
        self.lowest = 100
        self.waited = 0

    def look(self):
        b = self.b
        self.state = b.peek(STATE, 24)
        self.health, self.rockets, self.weapons, self.weapon = self.state[8:12]
        self.px, self.py = b.word("_um_px") / 256, b.word("_um_py") / 256
        self.cell = int(self.px), int(self.py)
        self.ang, self.z = b.peek("_ang")[0], b.word("_pz") >> 6
        self.floor, self.ceil = b.peek("_um_secf", NSEC), b.peek("_um_secc", NSEC)
        self.type, self.arg = b.peek("_sectype", NSEC), b.peek("_secarg", NSEC)
        self.key = b.peek("_haskey")[0]
        self.tt, self.ts, tz = (b.peek(n, NTHING) for n in ("_th_type", "_th_state", "_th_z"))
        x, y = b.peek("_th_x", 2 * NTHING), b.peek("_th_y", 2 * NTHING)
        self.at = [((x[2 * i] | x[2 * i + 1] << 8) / 256, (y[2 * i] | y[2 * i + 1] << 8) / 256, tz[i])
                   for i in range(NTHING)]

    def error(self, x, y):
        """How far to turn (-128..127) to face a point."""
        a = round(math.atan2(y - self.py, x - self.px) * 128 / math.pi)
        return ((a - self.ang + 128) & 255) - 128

    def turn(self, e):
        self.b.joy(RIGHT if e > 0 else LEFT, max(2, min(36, abs(e) // 2)))

    def enemies(self):
        return [i for i in range(NSTAT) if 32 <= self.tt[i] < 64 and self.ts[i] < DYING]

    def sees(self, i):
        x, y, z = self.at[i]
        n = int(math.hypot(x - self.px, y - self.py) * 8) + 1
        eye = self.z + 17
        for k in range(1, n):
            m = self.map[int(self.py + (y - self.py) * k / n) * 32 + int(self.px + (x - self.px) * k / n)]
            h = eye + (z + 14 - eye) * k / n
            if m & 0x80 or self.floor[m] > h or self.ceil[m] < h:
                return False
        return True

    def fight(self):
        """Deal with the nearest enemy in view; False if there is none."""
        foes = [(math.hypot(self.at[i][0] - self.px, self.at[i][1] - self.py), i)
                for i in self.enemies() if self.ignore.get(i, 0) < self.b.t]
        foe = min((f for f in foes if f[0] < 9 and self.sees(f[1])), default=None)
        hurt = self.health < 50 and any(t in (SOUP, MED) for t in self.tt[:NSTAT])
        if not foe or (hurt and foe[0] > 1.2):
            return False
        i = foe[1]
        want = 2 if self.tt[i] == CANTOR and self.rockets else 1 if self.weapons & 2 else 0
        if self.weapon != want and self.b.t > self.switched:
            self.b.joy(OPT1, 10)
            self.b.joy(0, 8)
            self.switched = self.b.t + 40
            return True
        e, aim = self.error(*self.at[i][:2]), self.b.peek("_aim")[0]
        if aim == 255 and abs(e) > 6:
            self.turn(e)
            return True
        self.misses = self.misses + 1 if aim == 255 else 0
        if self.misses > 8:
            self.ignore[i], self.misses = self.b.t + 4 * HZ, 0
        self.side += 1                  # shoot while stepping from side to side
        step = B | (LEFT if self.side // 4 & 1 else RIGHT)
        self.b.joy(A | step, 6)
        self.b.joy(step, 3)
        self.fired += 1
        return True

    def exits(self, x, y):
        """Cells to go to from this one, by the rules of player.c."""
        s = self.map[y * 32 + x]
        tops, reach = [self.floor[s]], 1
        if self.type[s] == LIFT:
            tops.append(self.arg[s])
        if self.type[s] == PAD:
            v = self.arg[s] * 4
            tops.append(self.floor[s] + v * v // (2 * 9 * 64) - 8)
            reach = 3
        low = self.floor[s] if self.type[s] in (LIFT, PAD) else 0    # passes all heights on its way
        out, edge = set(), {(x, y)}
        for _ in range(reach):
            new = set()
            for cx, cy in edge:
                for n in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                    m = self.map[n[1] * 32 + n[0]]
                    if m & 0x80 or n in out or (self.type[m] == LOCKED and not self.key):
                        continue
                    t = self.type[m]
                    c = 200 if t == CRUSH else max(self.ceil[m], self.arg[m]) if t in (DOOR, LOCKED, SECRET) \
                        else self.ceil[m]
                    f = min(self.floor[m], self.arg[m]) if t == LIFT else self.floor[m]
                    if c - f >= 20 and any(f - h <= 10 and c - max(f, low if low else h) >= 21 for h in tops):
                        new.add(n)
            out |= new
            edge = new
        return out

    def routes(self):
        self.solid = solid = {(int(self.at[i][0]), int(self.at[i][1])) for i in range(NSTAT) if self.tt[i] in (FIRE, BARREL)}
        cost, prev, todo = {self.cell: 0}, {}, [(0, self.cell)]
        while todo:
            d, u = heapq.heappop(todo)
            if d > cost[u]:
                continue
            for v in self.exits(*u):
                t = self.type[self.map[v[1] * 32 + v[0]]]
                n = d + 1 + (20 if t == HURT else 4 if t == PAD else 0) + (60 if v in solid else 0)
                if n < cost.get(v, 1e9):
                    cost[v], prev[v] = n, u
                    heapq.heappush(todo, (n, v))
        return cost, prev

    def goals(self):
        """(cell, what, thing number) of everything still to do, then the exit."""
        def cell(i):
            return int(self.at[i][0]), int(self.at[i][1])
        items = []
        for i in range(NSTAT):
            t = self.tt[i]
            if 0 < t < 16 and i not in self.given_up and not (t in (SOUP, MED) and self.health > 75) \
                    and not (t == AMMO and self.rockets > 8):
                items.append((cell(i), "item %d" % t, i))
        heal = [g for g in items if self.tt[g[2]] in (SOUP, MED)]
        rest = items + [(cell(i), "enemy", None) for i in self.enemies()]
        ways = {EXIT: [], TRIGGER: []}
        for i, m in enumerate(self.map):
            if not m & 0x80 and self.type[m] in ways:
                ways[self.type[m]].append(((i % 32, i // 32), "exit" if self.type[m] == EXIT else "trigger", None))
        first = heal if self.health < 50 else []
        return [first, rest + ways[TRIGGER], ways[EXIT]]

    def walk(self):
        cost, prev = self.routes()
        for group in self.goals():
            group = [g for g in group if g[0] in cost]
            if group:
                break
        else:
            self.waited += 1            # on the rim of a lift, say: it will move
            self.b.joy(0, 20)
            return "nowhere to go" if self.waited > 30 else None
        self.waited = 0
        g = min(group, key=lambda g: cost[g[0]])
        if g != self.goal:
            self.goal, self.goal_t = g, self.b.t
        path = [g[0]]
        while path[-1] != self.cell:
            path.append(prev[path[-1]])
        n = path[-2] if len(path) > 1 else path[0]
        if self.b.t - self.goal_t > 40 * HZ:
            if g[2] is None:
                if self.shots:
                    self.b.do("shot %s/level%d_stuck.png 3" % (self.shots, self.level + 1))
                return "stuck at %.1f,%.1f,%d, next %s, on the way to %s at %s" % (
                    self.px, self.py, self.z, n, g[1], g[0])
            self.given_up.add(g[2])
        x, y = n[0] + .5, n[1] + .5
        cx, cy = self.cell
        here, there = self.map[cy * 32 + cx], self.map[n[1] * 32 + n[0]]
        if len(path) == 1 and g[2] is not None:
            x, y = self.at[g[2]][:2]
        elif len(path) > 1 and self.cell not in self.solid:     # keep to the middle when crossing into a cell
            if (n[1] == cy and abs(self.py - cy - .5) > .22) or (n[0] == cx and abs(self.px - cx - .5) > .22):
                x, y = cx + .5, cy + .5
        if self.jump and self.z > self.floor[here] + 4 and self.b.t - self.jumped < HZ:
            n = self.jump               # in the air: hold the course
            x, y = n[0] + .5, n[1] + .5
        elif self.type[here] == PAD:
            self.jump, self.jumped = n, self.b.t
        if (LIFT in (self.type[here], self.type[there]) and self.floor[there] > self.z + 10) \
                or (self.type[there] == CRUSH and self.ceil[there] - self.floor[there] < 30):
            self.b.joy(0, 8)            # wait for it
            return None
        e = self.error(x, y)
        if abs(e) > 12:
            self.turn(e)
        else:
            near = math.hypot(x - self.px, y - self.py) < 1
            self.b.joy(UP | (RIGHT if e > 3 else LEFT if e < -3 else 0), 6 if near else 10)
        pos = round(self.px, 1), round(self.py, 1)
        self.still = self.still + 1 if pos == self.last else 0
        self.last = pos
        if self.still > 12:
            self.b.joy(DOWN | LEFT, 14)
            self.still = 0
        return None

    def play(self, seconds):
        result = None
        while not result and self.b.t < seconds * HZ:
            if self.god:
                self.b.do("poke _god ff")
            self.look()
            self.lowest = min(self.lowest, self.health)
            over = self.b.peek("_over")[0]
            if over:
                result = "finished" if over == 1 else "died"
                break
            if self.shots and self.b.t - self.shot_at > 2 * HZ:
                self.b.do("shot %s/level%d_%03d.png 3" % (self.shots, self.level + 1, self.nshot))
                self.nshot, self.shot_at = self.nshot + 1, self.b.t
            if not self.fight():
                result = self.walk()
        self.look()
        self.b.close()
        s = self.state
        return "level %d: %s after %d s, health %d (lowest %d), kills %d/%d, relics %d/%d, secrets %d/%d" % (
            (self.level + 1, result or "out of time", self.b.t // HZ, s[8], self.lowest) + tuple(s[14:20]))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("levels", nargs="+", type=int, choices=range(1, 6))
    p.add_argument("--skill", type=int, default=0, choices=range(3))
    p.add_argument("--god", action="store_true", help="invulnerable")
    p.add_argument("--delay", type=int, default=0, help="frames to wait first, for a different run")
    p.add_argument("--shots", help="folder for a screenshot every two seconds")
    p.add_argument("--seconds", type=int, default=600, help="game time allowed per level")
    a = p.parse_args()
    with ThreadPoolExecutor(4) as pool:
        for line in pool.map(lambda n: Player(n - 1, a.skill, a.god, a.shots, a.delay).play(a.seconds), a.levels):
            print(line, flush=True)


if __name__ == "__main__":
    sys.exit(main())
