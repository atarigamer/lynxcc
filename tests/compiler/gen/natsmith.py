#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
natsmith - random C programs that rely on the implicit conversions of C.

lynxsmith casts every operation, so it can't find errors in the integer
promotions and the usual arithmetic conversions. natsmith writes expressions
the way people do (u8 + int, long && char, s.bits += c, *p++ ...), and is its
own oracle: the program is interpreted as an AST with 16-bit int semantics
before it is printed. Whenever the interpreter meets undefined behaviour
(signed overflow, division by zero, a bad shift count or index), it changes
the program and starts over, so the result is always defined.

See design/LYNX_NATURAL_FUZZ_DESIGN.md. Used by ../natural_fuzz.py.

Usage: natsmith.py SEED     prints the program and the expected checksum
"""

import random, sys, copy

BITS = {"u8": 8, "i8": 8, "u16": 16, "i16": 16, "u32": 32, "i32": 32}


# bit-fields: b7 is unsigned with 7 bits, s7 signed


def bits(t):
    return int(t[1:])


def signed(t):
    return t[0] in "is"


def conv(v, t):
    n = bits(t)
    v &= (1 << n) - 1
    if signed(t) and v >> (n - 1):
        v -= 1 << n
    return v


def promo(t):
    if t[0] == "s":
        return "i16"
    if t[0] == "b":
        return "i16" if bits(t) < 16 else "u16"
    return "i16" if bits(t) == 8 else t


def usual(a, b):
    a = promo(a)
    b = promo(b)
    if a == b:
        return a
    if "u32" in (a, b):
        return "u32"
    if "i32" in (a, b):
        return "i32"
    return "u16"


class Fix(Exception):
    pass


class Brk(Exception):
    pass


class Cont(Exception):
    pass


class Ret(Exception):
    def __init__(s, v):
        s.v = v


class Steps(Exception):
    pass


class Goto(Exception):
    pass


class N:
    __slots__ = ("k", "a", "d", "f")

    def __init__(self, k, a=(), **d):
        self.k = k
        self.a = list(a)
        self.d = d
        self.f = set()


STRUCT = [
    ("a", "u8"),
    ("b", "i16"),
    ("c", "i8"),
    ("d", "u16"),
    ("e", "u32"),
    ("f", "b3"),
    ("g", "b7"),
    ("h", "b5"),
    ("i", "s4"),
    ("j", "s9"),
    ("k", "s3"),
    ("p", "u8"),
]
STRUCT2 = [("x", "i16"), ("y", "u8")]
SD = {"S": dict(STRUCT), "R": dict(STRUCT2)}


class P:
    """program state for generation, evaluation, emission"""

    def ty(p, e):
        k = e.k
        if k == "c":
            return e.d["t"]
        if k in ("v", "idx", "deref", "pidx", "fld", "pfld", "sel"):
            return p.lty(e)
        if k == "cast":
            return e.d["t"]
        if k == "bin":
            t = usual(p.ty(e.a[0]), p.ty(e.a[1]))
            return "u" + t[1:] if "u" in e.f else t
        if k == "sh":
            t = promo(p.ty(e.a[0]))
            return "u" + t[1:] if "u" in e.f else t
        if k in ("cmp", "land", "lor", "not", "pdiff", "pcmp"):
            return "i16"
        if k in ("neg", "com"):
            t = promo(p.ty(e.a[0]))
            return "u" + t[1:] if "u" in e.f else t
        if k == "cond":
            return usual(p.ty(e.a[1]), p.ty(e.a[2]))
        if k in ("asg", "opasg", "inc"):
            return p.lty(e.a[0])
        if k == "comma":
            return p.ty(e.a[1])
        if k == "call":
            return e.d["fn"].rt
        raise Exception(k)

    def lty(p, e):
        if e.k in ("v", "idx", "deref", "pidx"):
            return e.d["t"]
        if e.k == "sel":
            return p.lty(e.a[1])
        return SD[e.d["s"]][e.d["fl"]]

    # ---- eval
    def ref(p, e, st):
        k = e.k
        m = st.mem
        e.d["ev"] = 1
        if k == "v":
            return m[st.n(e.d["n"])], 0
        if k == "idx":
            i = p.ev(e.a[0], st)
            l = m[st.n(e.d["n"])]
            if "m" in e.f:
                i &= len(l) - 1
            else:
                i += e.d.get("at", 0)
            if not 0 <= i < len(l):
                e.f.add("m")
                raise Fix
            return l, i
        if k == "fld":
            i = p.ev(e.a[0], st)
            l = m[st.n(e.d["n"])]
            if "m" in e.f:
                i &= len(l) - 1
            if not 0 <= i < len(l):
                e.f.add("m")
                raise Fix
            return l[i], e.d["fl"]
        if k == "sel":
            return p.ref(e.a[1] if p.ev(e.a[0], st) else e.a[2], st)
        pp = st.n(e.d["n"])
        o, i = m[pp][0]
        if k == "deref":
            s = e.d["st"]
            if s == "post+":
                m[pp][0] = (o, i + 1)
            elif s == "post-":
                m[pp][0] = (o, i - 1)
            elif s == "pre+":
                i += 1
                m[pp][0] = (o, i)
            elif s == "pre-":
                i -= 1
                m[pp][0] = (o, i)
            if not 0 <= m[pp][0][1] <= len(m[o]) or not 0 <= i < len(m[o]):
                e.d["st"] = ""
                raise Fix
            return m[o], i
        if k == "pidx":
            j = 0 if "0" in e.f else p.ev(e.a[0], st)
            if not 0 <= i + j < len(m[o]):
                if "0" in e.f:
                    raise Fix
                e.f.add("0")
                raise Fix
            return m[o], i + j
        if k == "pfld":
            if not 0 <= i < len(m[o]):
                raise Fix
            return m[o][i], e.d["fl"]
        raise Exception(k)

    def arith(p, e, op, a, b, t):
        if op in "/%":
            if b == 0:
                return None
            q = abs(a) // abs(b)
            if (a < 0) != (b < 0):
                q = -q
            r = q if op == "/" else a - q * b
            if conv(q, t) != q:
                r = 1 << 40
        elif op == "+":
            r = a + b
        elif op == "-":
            r = a - b
        elif op == "*":
            r = a * b
        elif op == "&":
            r = a & b
        elif op == "|":
            r = a | b
        elif op == "^":
            r = a ^ b
        if t[0] == "i" and conv(r, t) != r:
            e.f.add("u")
            raise Fix
        return conv(r, t)

    def ev(p, e, st):
        st.steps += 1
        if st.steps > st.lim:
            raise Steps
        k = e.k
        e.d["ev"] = 1
        if k == "c":
            return e.d["v"]
        if k in ("v", "idx", "deref", "pidx", "fld", "pfld", "sel"):
            l, i = p.ref(e, st)
            return l[i]
        if k == "cast":
            return conv(p.ev(e.a[0], st), e.d["t"])
        if k == "bin":
            t = p.ty(e)
            a = conv(p.ev(e.a[0], st), t)
            b = conv(p.ev(e.a[1], st), t)
            if "z" in e.f:
                b |= 1
            r = p.arith(e, e.d["op"], a, b, t)
            if r is None:
                e.f.add("z")
                raise Fix
            return r
        if k == "sh":
            t = p.ty(e)
            a = conv(p.ev(e.a[0], st), t)
            b = p.ev(e.a[1], st)
            return p.shift(e, e.d["op"], a, b, t)
        if k == "cmp":
            t = usual(p.ty(e.a[0]), p.ty(e.a[1]))
            a = conv(p.ev(e.a[0], st), t)
            b = conv(p.ev(e.a[1], st), t)
            return int(
                {"<": a < b, ">": a > b, "<=": a <= b, ">=": a >= b, "==": a == b, "!=": a != b}[e.d["op"]]
            )
        if k == "land":
            return int(p.ev(e.a[0], st) != 0 and p.ev(e.a[1], st) != 0)
        if k == "lor":
            return int(p.ev(e.a[0], st) != 0 or p.ev(e.a[1], st) != 0)
        if k == "not":
            return int(p.ev(e.a[0], st) == 0)
        if k in ("neg", "com"):
            t = p.ty(e)
            a = conv(p.ev(e.a[0], st), t)
            r = -a if k == "neg" else ~a
            if t[0] == "i" and conv(r, t) != r:
                e.f.add("u")
                raise Fix
            return conv(r, t)
        if k == "cond":
            t = p.ty(e)
            return conv(p.ev(e.a[1] if p.ev(e.a[0], st) else e.a[2], st), t)
        if k == "comma":
            p.ev(e.a[0], st)
            return p.ev(e.a[1], st)
        if k == "asg":
            if e.d.get("rf"):
                v = p.ev(e.a[1], st)
                l, i = p.ref(e.a[0], st)
            else:
                l, i = p.ref(e.a[0], st)
                v = p.ev(e.a[1], st)
            l[i] = conv(v, p.lty(e.a[0]))
            return l[i]
        if k == "opasg":
            l, i = p.ref(e.a[0], st)
            v = p.ev(e.a[1], st)
            lt = p.lty(e.a[0])
            op = e.d["op"]
            if op in ("<<", ">>"):
                t = promo(lt)
                r = p.shift(e, op, conv(l[i], t), v, t)
            else:
                rt = p.ty(e.a[1])
                if "u" in e.f:
                    rt = "u" + promo(rt)[1:]
                t = usual(lt, rt)
                b = conv(v, t)
                if "z" in e.f:
                    b |= 1
                r = p.arith(e, op, conv(l[i], t), b, t)
                if r is None:
                    e.f.add("z")
                    raise Fix
            l[i] = conv(r, lt)
            return l[i]
        if k == "inc":
            l, i = p.ref(e.a[0], st)
            t = p.lty(e.a[0])
            o = l[i]
            n = o + (1 if e.d["op"][0] == "+" else -1)
            if t[0] == "i" and bits(t) >= 16 and conv(n, t) != n:
                e.d["op"] = ("-" if n > 0 else "+") + e.d["op"][1:]
                raise Fix
            l[i] = conv(n, t)
            return o if e.d["op"][1:] == "post" else l[i]
        if k in ("pdiff", "pcmp"):
            i = st.mem[st.n(e.d["n"])][0][1]
            j = e.d["i"]
            if k == "pdiff":
                return j - i if e.d["rev"] else i - j
            return int(
                {"<": i < j, ">": i > j, "<=": i <= j, ">=": i >= j, "==": i == j, "!=": i != j}[e.d["op"]]
            )
        if k == "call":
            fn = e.d["fn"]
            av = [conv(p.ev(a, st), t) for a, (n, t) in zip(e.a, fn.params)]
            return p.callfn(fn, av, st)
        raise Exception(k)

    def shift(p, e, op, a, b, t):
        n = bits(t)
        if "s" in e.f:
            b &= n - 1
        if not 0 <= b < n:
            e.f.add("s")
            raise Fix
        if op == ">>":
            return a >> b
        r = a << b
        if t[0] == "i" and (a < 0 or conv(r, t) != r):
            if e.k == "opasg":
                e.d["op"] = ">>"
                raise Fix
            e.f.add("u")
            raise Fix
        return conv(r, t)

    def callfn(p, fn, av, st):
        if st.depth > 6:
            raise Steps
        fr = {
            n: "%s@%d" % (n, st.uid + i)
            for i, n in enumerate([x[0] for x in fn.params] + [x[0] for x in fn.locs])
        }
        st.uid += 100
        st.fr.append(fr)
        st.depth += 1
        for (n, t), v in zip(fn.params, av):
            st.mem[fr[n]] = [v]
        for l in fn.locs:
            st.mem[fr[l[0]]] = copy.deepcopy(l[2])
        for l in fn.locs:
            if l[1] == "ptr":
                o, i = l[2][0]
                st.mem[fr[l[0]]] = [(st.n(o), i)]
        r = 0
        try:
            p.stm(fn.body, st)
        except Ret as x:
            r = conv(x.v, fn.rt)
        st.fr.pop()
        st.depth -= 1
        return r

    def stm(p, ss, st):
        for s in ss:
            p.st1(s, st)

    def st1(p, s, st):
        k = s.k
        if k == "e":
            p.ev(s.a[0], st)
        elif k == "chk":
            v = p.ev(s.a[0], st) & 0xFFFFFFFF
            c = st.crc ^ v
            c = ((c << 7) | (c >> 25)) & 0xFFFFFFFF
            st.crc = (c + 0x9E3779B9) & 0xFFFFFFFF
        elif k == "if":
            if p.ev(s.a[0], st):
                p.stm(s.d["t"], st)
            else:
                p.stm(s.d["e"], st)
        elif k == "loop":
            v = s.d["v"]
            n = s.d["n"]
            sty = s.d["sty"]
            m = st.mem[st.n(v)]
            t = s.d["t"]

            def body():
                try:
                    p.stm(s.d["b"], st)
                except Cont:
                    pass

            try:
                if sty in ("up", "upv", "upne"):
                    m[0] = 0
                    while m[0] < n:
                        body()
                        m[0] += 1
                elif sty == "dn":
                    m[0] = n
                    while m[0] != 0:
                        body()
                        m[0] -= 1
                elif sty == "dnge":
                    m[0] = n - 1
                    while m[0] >= 0:
                        body()
                        m[0] -= 1
                elif sty == "wdec":
                    m[0] = n
                    while 1:
                        o = m[0]
                        m[0] = conv(o - 1, t)
                        if o == 0:
                            break
                        body()
                elif sty == "dowd":
                    m[0] = n
                    while 1:
                        body()
                        m[0] -= 1
                        if m[0] == 0:
                            break
            except Brk:
                pass
        elif k == "sw":
            v = conv(p.ev(s.a[0], st), promo(p.ty(s.a[0])))
            go = False
            try:
                hit = any(c == v for c, _, _ in s.d["cs"])
                for c, b, brk in s.d["cs"]:
                    if c == v or (c is None and not hit):
                        go = True
                    if go:
                        p.stm(b, st)
                        if brk:
                            raise Brk
            except Brk:
                pass
        elif k == "brk":
            if p.ev(s.a[0], st):
                raise Brk
        elif k == "cont":
            if p.ev(s.a[0], st):
                raise Cont
        elif k == "ret":
            raise Ret(p.ev(s.a[0], st))
        elif k == "ptr":
            st.mem[st.n(s.d["n"])][0] = (st.n(s.d["o"]), s.d["i"])
        elif k == "padd":
            m = st.mem[st.n(s.d["n"])]
            o, i = m[0]
            v = p.ev(s.a[0], st)
            i = i + v if s.d["op"] == "+" else i - v
            if not 0 <= i < s.d["sz"]:
                s.a = [N("c", v=0, t="i16")]
                raise Fix
            m[0] = (o, i)
        elif k == "sasg":
            i = p.ev(s.a[0], st)
            l = st.mem[st.n(s.d["o"])]
            j = p.ev(s.a[1], st)
            for q, e in ((i, s.a[0]), (j, s.a[1])):
                if not 0 <= q < len(l):
                    s.a = [N("c", v=0, t="i16"), N("c", v=1, t="i16")]
                    raise Fix
            l[i] = dict(l[j])
        elif k == "blk":
            for n, t, e in s.d["ds"]:
                st.mem[st.n(n)] = [conv(p.ev(e, st), t)]
            p.stm(s.d["b"], st)
        else:
            raise Exception(k)

    # ---- emit
    def em(p, e):
        k = e.k
        E = p.em
        if k in ("idx", "fld") and "ev" not in e.d:
            e.f.add("m")
        if k == "pidx" and "ev" not in e.d:
            e.f.add("0")
        if k == "c":
            v = e.d["v"]
            t = e.d["t"]
            if t == "i16":
                return str(v) if v > -32768 else "(-32767-1)"
            if t == "u16":
                return "%dU" % v
            if t == "i32":
                return "%dL" % v if v > -(2**31) else "(-2147483647L-1L)"
            if t == "u32":
                return "%dUL" % v
            raise Exception
        if k == "v":
            return e.d["n"]

        def ix():
            s = E(e.a[0])
            return "(%s) & %d" % (s, e.d["sz"] - 1) if "m" in e.f else s

        if k == "idx":
            if "at" in e.d:
                return "(&%s[%d])[%s]" % (e.d["n"], 0 if "m" in e.f else e.d["at"], ix())
            return "%s[%s]" % (e.d["n"], ix())
        if k == "fld":
            return "%s[%s].%s" % (e.d["n"], ix(), e.d["fl"])
        if k == "pfld":
            return "%s->%s" % (e.d["n"], e.d["fl"])
        if k == "pidx":
            return "%s[%s]" % (e.d["n"], "0" if "0" in e.f else E(e.a[0]))
        if k == "deref":
            return {
                "": "(*%s)",
                "post+": "(*%s++)",
                "post-": "(*%s--)",
                "pre+": "(*++%s)",
                "pre-": "(*--%s)",
            }[e.d["st"]] % e.d["n"]
        if k == "sel":
            return "(*(%s ? &%s : &%s))" % (p.pr(e.a[0]), E(e.a[1]), E(e.a[2]))
        if k == "cast":
            return "(%s)%s" % (e.d["t"], p.pr(e.a[0]))
        if k in ("bin", "opasg") and e.d["op"] in "/%" and "ev" not in e.d:
            e.f.add("z")
        if k == "bin":
            a = p.pr(e.a[0])
            b = p.pr(e.a[1])
            if "z" in e.f:
                b = "(%s | 1)" % b
            if "u" in e.f:
                a = "(u%s)%s" % (usual(p.ty(e.a[0]), p.ty(e.a[1]))[1:], a)
            return "%s %s %s" % (a, e.d["op"], b)
        if k == "sh":
            a = p.pr(e.a[0])
            b = p.pr(e.a[1])
            if "s" in e.f:
                b = "(%s & %d)" % (b, bits(p.ty(e)) - 1)
            if "u" in e.f:
                a = "(%s)%s" % (p.ty(e), a)
            return "%s %s %s" % (a, e.d["op"], b)
        if k == "cmp":
            return "%s %s %s" % (p.pr(e.a[0]), e.d["op"], p.pr(e.a[1]))
        if k in ("land", "lor"):
            # np: only the parentheses that are needed
            bare = ("land", "cmp", "bin", "sh", "not") + (("lor",) if k == "lor" else ())
            a, b = [E(x) if "np" in e.d and x.k in bare else p.pr(x) for x in e.a]
            return "%s %s %s" % (a, "&&" if k == "land" else "||", b)
        if k == "not":
            return "!" + p.pr(e.a[0])
        if k in ("neg", "com"):
            a = p.pr(e.a[0])
            if "u" in e.f:
                a = "(%s)%s" % (p.ty(e), a)
            return ("- " if k == "neg" else "~") + a
        if k == "cond":
            return "%s ? %s : %s" % tuple(p.pr(x) for x in e.a)
        if k == "comma":
            return "%s, %s" % (p.pr(e.a[0]), p.pr(e.a[1]))
        if k == "asg":
            return "%s = %s" % (E(e.a[0]), p.pr(e.a[1]))
        if k == "opasg":
            b = p.pr(e.a[1])
            op = e.d["op"]
            if op in ("<<", ">>"):
                if "s" in e.f:
                    b = "(%s & %d)" % (b, bits(promo(p.lty(e.a[0]))) - 1)
            else:
                if "z" in e.f:
                    b = "(%s | 1)" % b
                if "u" in e.f:
                    b = "(u%s)%s" % (promo(p.ty(e.a[1]))[1:], b)
            return "%s %s= %s" % (E(e.a[0]), op, b)
        if k == "inc":
            o = e.d["op"][0] * 2
            l = E(e.a[0])
            return l + o if e.d["op"][1:] == "post" else o + l
        if k in ("pdiff", "pcmp"):
            b = e.d["o"] if not e.d["i"] else "%s + %d" % (e.d["o"], e.d["i"])
            if e.d["i"] and k == "pdiff":
                b = "(%s)" % b
            if k == "pcmp":
                return "%s %s %s" % (e.d["n"], e.d["op"], b)
            return "(i16)(%s - %s)" % ((b, e.d["n"]) if e.d["rev"] else (e.d["n"], b))
        if k == "call":
            return "%s (%s)" % (
                e.d["fn"].name if not e.d.get("fp") else "(*%s_p)" % e.d["fn"].name,
                ", ".join(p.pr(a) if a.k == "comma" else E(a) for a in e.a),
            )
        raise Exception(k)

    def pr(p, e):
        s = p.em(e)
        return (
            s
            if e.k in ("v", "idx", "fld", "pfld", "pidx", "call", "deref", "sel") or (e.k == "c" and s[0] != "-")
            else "(%s)" % s
        )

    def es(p, ss, ind, out):
        T = "    " * ind
        for s in ss:
            k = s.k
            if k == "e":
                out.append(T + p.em(s.a[0]) + ";")
            elif k == "chk":
                out.append(T + "chk (%s);" % p.em(s.a[0]))
            elif k == "if":
                out.append(T + "if (%s) {" % p.em(s.a[0]))
                p.es(s.d["t"], ind + 1, out)
                if s.d["e"]:
                    out.append(T + "} else {")
                    p.es(s.d["e"], ind + 1, out)
                out.append(T + "}")
            elif k == "loop":
                v = s.d["v"]
                n = s.d["n"]
                sty = s.d["sty"]
                end = "}"
                h = {
                    "up": "for (%s = 0; %s < %d; ++%s) {" % (v, v, n, v),
                    "upne": "for (%s = 0; %s != %d; %s++) {" % (v, v, n, v),
                    "upv": "for (%s = 0; %s < %s; ++%s) {" % (v, v, s.d.get("nv"), v),
                    "dn": "for (%s = %d; %s; --%s) {" % (v, n, v, v),
                    "dnge": "for (%s = %d; %s >= 0; --%s) {" % (v, n - 1, v, v),
                    "wdec": "%s = %d; while (%s--) {" % (v, n, v),
                    "dowd": "%s = %d; do {" % (v, n),
                }[sty]
                if sty == "dowd":
                    end = "} while (--%s);" % v
                out.append(T + h)
                p.es(s.d["b"], ind + 1, out)
                out.append(T + end)
            elif k == "sw":
                out.append(T + "switch (%s) {" % p.em(s.a[0]))
                for c, b, brk in s.d["cs"]:
                    out.append(T + ("case %d:" % c if c is not None else "default:"))
                    p.es(b, ind + 1, out)
                    out.append(T + ("    break;" if brk else "    ;"))
                out.append(T + "}")
            elif k == "brk":
                out.append(T + "if (%s) break;" % p.em(s.a[0]))
            elif k == "cont":
                out.append(T + "if (%s) continue;" % p.em(s.a[0]))
            elif k == "ret":
                out.append(T + "return %s;" % p.em(s.a[0]))
            elif k == "ptr":
                out.append(
                    T
                    + "%s = %s%s;"
                    % (
                        s.d["n"],
                        s.d["o"] if s.d["arr"] else "&" + s.d["o"],
                        " + %d" % s.d["i"] if s.d["i"] else "",
                    )
                )
            elif k == "padd":
                out.append(T + "%s %s= %s;" % (s.d["n"], s.d["op"], p.em(s.a[0])))
            elif k == "sasg":
                out.append(T + "%s[%s] = %s[%s];" % (s.d["o"], p.em(s.a[0]), s.d["o"], p.em(s.a[1])))
            elif k == "blk":
                out.append(T + "{")
                for n, t, e in s.d["ds"]:
                    out.append(T + "    %s %s = %s;" % (t, n, p.pr(e)))
                p.es(s.d["b"], ind + 1, out)
                out.append(T + "}")


class St:
    def __init__(s, mem):
        s.mem = mem
        s.fr = [{}]
        s.uid = 0
        s.depth = 0
        s.steps = 0
        s.crc = 0
        s.lim = 200000

    def n(s, x):
        return s.fr[-1].get(x, x)


class Fn:
    pass


class Gen:
    def __init__(g, seed, pre):
        g.r = random.Random(seed)
        g.p = P()
        g.pre = pre
        g.gl = []
        g.fns = []
        g.mk()

    TY = ["u8"] * 5 + ["i8"] * 2 + ["u16"] * 3 + ["i16"] * 4 + ["u32", "i32"]

    def val(g, t):
        r = g.r
        n = bits(t)
        c = r.random()
        if c < 0.5:
            v = r.randint(0, 12)
        elif c < 0.7:
            v = r.choice([0, 1, -1, 127, 128, 255, 256, -128, 32767, -32768, 65535, 254, -2, 100])
        else:
            v = r.getrandbits(n)
        return conv(v, t)

    def const(g, small=False):
        r = g.r
        c = r.random()
        if small or c < 0.55:
            return N("c", v=r.randint(0, 16), t="i16")
        if c < 0.7:
            return N(
                "c", v=r.choice([255, 128, 127, 256, 63, 15, 7, 31, 1000, -1, -5, -128, 240, 0x7F00]), t="i16"
            )
        if c < 0.8:
            return N("c", v=r.choice([1, 255, 65535, 32768, 0xFF00, 40000, 256]), t="u16")
        if c < 0.93:
            return N("c", v=r.randint(-300, 300), t="i16")
        return N("c", v=r.choice([1, 65536, 100000, 0xFF, 0x10000, 70000]), t=r.choice(["i32", "u32"]))

    # objects visible: (name,kind,type,size)   kind: s scalar, a array, S struct arr, p ptr
    def mk(g):
        r = g.r
        pre = g.pre
        for i in range(r.randint(3, 6)):
            t = r.choice(g.TY)
            g.gl.append((pre + "g%d" % i, "s", t, 1, [g.val(t)]))
        for i in range(r.randint(2, 3)):
            t = r.choice(["u8", "u8", "u8", "i8", "u16", "i16", "u32"])
            n = r.choice([4, 8, 16, 32, 32, 128])
            g.gl.append((pre + "a%d" % i, "a", t, n, [g.val(t) for _ in range(n)]))
        for i in range(r.randint(1, 2)):
            s = r.choice("SR")
            n = r.choice([2, 4, 8, 32])
            g.gl.append(
                (
                    pre + "s%d" % i,
                    s,
                    s,
                    n,
                    [
                        {f: g.val(t) if t[0] not in "bs" else conv(r.randint(0, 200), t) for f, t in SD[s].items()}
                        for _ in range(n)
                    ],
                )
            )
        for i in range(r.randint(1, 4)):
            g.mkfn(pre + "f%d" % i, False)
        g.mkfn(pre + "t", True)

    def mkfn(g, name, top):
        r = g.r
        f = Fn()
        f.name = name
        f.rt = r.choice(g.TY) if not top else "u32"
        f.params = [] if top else [("p%d" % i, r.choice(g.TY)) for i in range(r.randint(0, 4))]
        f.locs = []
        g.f = f
        g.R = set()
        g.W = set()
        f.rd = set()
        f.wr = set()
        g.ro = set()
        g.tmp = 0
        g.inner = []
        for i in range(r.randint(1, 5)):
            t = r.choice(g.TY)
            f.locs.append(("v%d" % i, t, [g.val(t)], 1, r.random() < 0.12))
        if r.random() < 0.3:
            t = r.choice(["u8", "i16", "u8"])
            f.locs.append(("la", t, [g.val(t) for _ in range(8)], 8, False))
        objs = [(o[0], o[1], o[2], o[3]) for o in g.gl] + [
            (l[0], "a" if l[3] > 1 else "s", l[1], l[3]) for l in f.locs
        ]
        f.ptrs = {}
        for i in range(r.randint(0, 3)):
            o = r.choice(objs)
            if o[1] == "s" and (r.random() < 0.5 or any(l[0] == o[0] and l[4] for l in f.locs)):
                continue
            f.ptrs["q%d" % i] = o
            f.locs.append(
                ("q%d" % i, "ptr", [(o[0], r.randrange(o[3]) if r.random() < 0.5 else 0)], 1, False)
            )
        g.objs = [o for o in objs] + [(n, "s", t, 1) for n, t in f.params]
        g.nloop = 0
        f.loops = []
        f.body = g.block(r.randint(5, 14) if top else r.randint(1, 6), 2, False)
        for l in [n for n in f.locs]:
            pass
        if top:
            f.locs.append(("zz", "u8", [0], 1, False))
            for o in g.objs:
                if o[1] == "s":
                    f.body.append(N("chk", [N("v", n=o[0], t=o[2])]))
            for o in g.gl:
                if o[1] == "a":
                    f.body.append(
                        N(
                            "loop",
                            v="zz",
                            n=o[3],
                            sty="up",
                            t="u8",
                            b=[N("chk", [N("idx", [N("v", n="zz", t="u8")], n=o[0], t=o[2], sz=o[3])])],
                        )
                    )
                elif o[1] in "SR":
                    f.body.append(
                        N(
                            "loop",
                            v="zz",
                            n=o[3],
                            sty="up",
                            t="u8",
                            b=[
                                N("chk", [N("fld", [N("v", n="zz", t="u8")], n=o[0], s=o[1], fl=fl, sz=o[3])])
                                for fl in SD[o[1]]
                            ],
                        )
                    )
        else:
            f.body.append(N("ret", [g.full(3)]))
        g.fns.append(f)

    # contexts
    def full(g, d):
        g.R = set()
        g.W = set()
        return g.ex(d)

    def rdok(g, n):
        return n not in g.W

    def wrok(g, n):
        return n not in g.W and n not in g.R and n not in g.ro

    def note(g, n, w=False):
        (g.W if w else g.R).add(n)
        if n.startswith(g.pre):
            (g.f.wr if w else g.f.rd).add(n)

    def lv(g, d, w):
        """lvalue; w: will be written; returns node or None"""
        r = g.r
        if d > 0 and r.random() < 0.08:
            l = g.sel(d - 1, w)
            if l:
                return l
        for _ in range(12):
            if g.f.ptrs and r.random() < 0.3:
                q = r.choice(list(g.f.ptrs))
                o = g.f.ptrs[q]
                if not g.rdok(q) or not (g.wrok(o[0]) if w else g.rdok(o[0])):
                    continue
                if o[1] in "SR":
                    g.note(q)
                    g.note(o[0], w)
                    return N("pfld", n=q, s=o[1], fl=r.choice(list(SD[o[1]])))
                c = r.random()
                if c < 0.35 and g.wrok(q) and o[3] > 1:
                    g.note(q, True)
                    g.note(o[0], w)
                    return N(
                        "deref",
                        n=q,
                        t=o[2],
                        st=r.choice(["post+", "post+", "post+", "post-", "pre+", "pre-"]),
                    )
                if c < 0.6 and d > 0 and o[3] > 1:
                    g.note(q)
                    e = g.ex(d - 1) if r.random() < 0.5 else g.const(True)
                    if not (g.wrok(o[0]) if w else g.rdok(o[0])):
                        continue
                    g.note(o[0], w)
                    return N("pidx", [e], n=q, t=o[2])
                g.note(q)
                g.note(o[0], w)
                return N("deref", n=q, t=o[2], st="")
            o = r.choice(g.objs)
            if not (g.wrok(o[0]) if w else g.rdok(o[0])):
                continue
            if o[1] == "s":
                g.note(o[0], w)
                return N("v", n=o[0], t=o[2])
            e = g.const(True) if d <= 0 or r.random() < 0.2 else g.ixe(d - 1)
            if not (g.wrok(o[0]) if w else g.rdok(o[0])):
                continue
            g.note(o[0], w)
            if o[1] == "a":
                if r.random() < 0.15:
                    return N("idx", [e], n=o[0], t=o[2], sz=o[3], at=r.randrange(o[3]))
                return N("idx", [e], n=o[0], t=o[2], sz=o[3])
            return N("fld", [e], n=o[0], s=o[1], fl=r.choice(list(SD[o[1]])), sz=o[3])
        return None

    def sel(g, d, w):
        """*(c ? &a : &b) with two objects of the same type, or None"""

        def ok(l):
            return (
                l is not None
                and l.k != "sel"
                and g.p.lty(l)[0] not in "bs"
                and not (l.k == "v" and any(x[0] == l.d["n"] and x[4] is True for x in g.f.locs))
            )

        c = g.ex(d)
        a = g.lv(d, w)
        if not ok(a):
            return None
        for _ in range(8):
            b = g.lv(d, w)
            if ok(b) and g.p.lty(b) == g.p.lty(a):
                return N("sel", [c, a, b])
        return None

    def ixe(g, d):
        r = g.r
        vs = [o for o in g.objs if o[1] == "s" and g.rdok(o[0])]
        if vs and r.random() < 0.7:
            lp = [o for o in vs if o[0] in g.ro]
            o = r.choice(lp if lp and r.random() < 0.6 else vs)
            g.note(o[0])
            e = N("v", n=o[0], t=o[2])
            c = r.random()
            if c < 0.4:
                return e
            if c < 0.8:
                return N("bin", [e, g.const(True)], op=r.choice(["+", "+", "-", "&", "^", "*"]))
            return N("bin", [g.const(True), e], op=r.choice("+-"))
        return g.ex(d)

    def logic(g, n, d):
        """n operands joined by && and ||, often without parentheses"""
        r = g.r
        if n == 1:
            c = r.random()
            if c < 0.65:
                b = g.const() if r.random() < 0.6 else g.ex(d - 1)
                return N("cmp", [g.ex(d - 1), b], op=r.choice(["<", ">", "<=", ">=", "==", "==", "!="]))
            return N("not", [g.ex(d - 1)]) if c < 0.75 else g.ex(d)
        k = r.randint(1, n - 1)
        a = [g.logic(k, d), g.logic(n - k, d)]
        return N(r.choice(["land", "lor"]), a, **({"np": 1} if r.random() < 0.85 else {}))

    def effect(g, d, v):
        """the value v behind a comma operator, whose code must be kept"""
        return N("comma", [g.ex(d), v])

    def ex(g, d):
        r = g.r
        c = r.random()
        if d <= 0 or c < 0.12:
            if r.random() < 0.7:
                l = g.lv(0, False)
                if l:
                    return l
            return g.const()
        if c < 0.24:
            return g.lv(d, False) or g.const()
        if c < 0.47:
            return N(
                "bin",
                [g.ex(d - 1), g.ex(d - 1) if r.random() < 0.6 else g.const()],
                op=r.choice("++++---**&&|^^/%"),
            )
        if c < 0.50:
            return N("bin", [g.const(), g.ex(d - 1)], op=r.choice("+-*&|^/%"))
        if c < 0.58:
            a = g.ex(d - 1) if r.random() < 0.9 else g.const()
            b = N("c", v=r.randint(0, 9), t="i16") if r.random() < 0.75 else g.ex(d - 2)
            if b.k == "c" and r.random() < 0.15:
                b = g.effect(d - 1, b)
            return N("sh", [a, b], op=r.choice(["<<", ">>", ">>"]))
        if c < 0.68:
            return N(
                "cmp",
                [g.ex(d - 1), g.ex(d - 1) if r.random() < 0.6 else g.const()],
                op=r.choice(["<", ">", "<=", ">=", "==", "!="]),
            )
        if c < 0.72:
            return g.logic(r.choice([2, 2, 3, 4]), d - 1)
        if c < 0.75:
            return N(r.choice(["not", "neg", "com"]), [g.ex(d - 1)])
        if c < 0.82:
            return N("cast", [g.ex(d - 1)], t=r.choice(g.TY))
        if c < 0.88:
            return N("cond", [g.ex(d - 1), g.ex(d - 1), g.ex(d - 1)])
        if c < 0.92:
            fs = [f for f in g.fns if all(g.rdok(x) for x in f.rd) and all(g.wrok(x) for x in f.wr)]
            if fs:
                f = r.choice(fs)
                for x in f.rd:
                    g.note(x)
                for x in f.wr:
                    g.note(x, True)
                return N("call", [g.ex(d - 1) for _ in f.params], fn=f, fp=r.random() < 0.2)
        if c < 0.96:
            l = g.lv(0, True)
            if l:
                return N("inc", [l], op=r.choice(["+post", "-post", "+pre", "-pre"]))
        if c < 0.97 and g.f.ptrs:
            q = r.choice(list(g.f.ptrs))
            o = g.f.ptrs[q]
            if o[3] > 1 and g.rdok(q):
                g.note(q)
                i = r.randrange(o[3]) if r.random() < 0.4 else 0
                if r.random() < 0.6:
                    return N("pdiff", n=q, o=o[0], i=i, rev=r.random() < 0.3)
                return N("pcmp", n=q, o=o[0], i=i, op=r.choice(["<", ">", "<=", ">=", "==", "!="]))
        if c < 0.98:
            l = g.lv(0, True)
            if l:
                return (
                    N("asg", [l, g.ex(d - 1)])
                    if r.random() < 0.5
                    else N("opasg", [l, g.ex(d - 1)], op=r.choice("+-*&|^/%"))
                )
        return g.lv(d, False) or g.const()

    def stmt(g, dep, inl):
        r = g.r
        c = r.random()
        if c < 0.30:
            g.R = set()
            g.W = set()
            e = g.ex(3)
            l = g.top()
            return N("e", [N("asg", [l, e])]) if l else N("chk", [e])
        if c < 0.48:
            g.R = set()
            g.W = set()
            e = g.ex(2) if r.random() < 0.7 else g.const()
            l = g.top()
            return (
                N(
                    "e",
                    [
                        N(
                            "opasg",
                            [l, e],
                            op=r.choice(["+", "+", "-", "*", "&", "|", "^", "/", "%", "<<", ">>"]),
                        )
                    ],
                )
                if l
                else N("chk", [e])
            )
        if c < 0.55:
            g.R = set()
            g.W = set()
            l = g.top()
            return N("e", [N("inc", [l], op=r.choice(["+post", "-post", "+pre", "-pre"]))]) if l else None
        if c < 0.66 or dep <= 0:
            return N("chk", [g.full(3)])
        if c < 0.80:
            if r.random() < 0.4:
                g.R = set()
                g.W = set()
                q = g.logic(r.choice([2, 3, 3, 4, 5]), 1)
            else:
                q = g.full(3)
            return N(
                "if",
                [q],
                t=g.block(r.randint(1, 3), dep - 1, inl),
                e=g.block(r.randint(1, 2), dep - 1, inl) if r.random() < 0.5 else [],
            )
        if c < 0.90:
            t = r.choice(["u8", "u8", "u8", "i8", "u16", "i16", "i16"])
            n = r.randint(1, 9)
            v = "k%d" % g.nloop
            g.nloop += 1
            st = ["up", "up", "up", "upne", "dn", "wdec", "dowd"] + (["dnge"] * 3 if t[0] == "i" else [])
            sty = r.choice(st)
            g.f.locs.append((v, t, [0], 1, False))
            g.objs.append((v, "s", t, 1))
            g.ro.add(v)
            b = g.block(r.randint(1, 4), dep - 1, True)
            if sty == "wdec":
                pass
            return N("loop", v=v, n=n, sty=sty, t=t, b=b)
        if c < 0.94:
            q = g.full(2)
            vals = r.sample(range(0, 9), r.randint(2, 5))
            if r.random() < 0.2:
                vals = [x * r.choice([1, 1, 37, 300]) for x in vals]
                vals = list(dict.fromkeys(vals))
            cs = [(x, g.block(1, dep - 1, False), r.random() < 0.75) for x in vals] + (
                [(None, g.block(1, dep - 1, False), True)] if r.random() < 0.6 else []
            )
            return N("sw", [N("bin", [q, N("c", v=7, t="i16")], op="&")] if r.random() < 0.6 else [q], cs=cs)
        if c < 0.96:
            ds = []
            add = []
            for i in range(r.randint(1, 2)):
                n = "w%d" % g.tmp
                g.tmp += 1
                t = r.choice(g.TY)
                ds.append((n, t, g.full(2)))
                g.f.locs.append((n, t, [0], 1, "inner"))
                add.append((n, "s", t, 1))
            g.objs += add
            b = g.block(r.randint(1, 4), dep - 1, inl)
            for a in add:
                g.objs.remove(a)
            return N("blk", ds=ds, b=b)
        if inl:
            return N(r.choice(["brk", "cont"]), [g.full(2)])
        if g.f.ptrs:
            q = r.choice(list(g.f.ptrs))
            o = g.f.ptrs[q]
            if o[3] > 1 and r.random() < 0.5:
                g.R = set()
                g.W = set()
                e = g.ex(2)
                if q not in g.R | g.W:
                    if r.random() < 0.6:
                        # from one end by any distance, mostly given by a char
                        op = r.choice("+-")
                        e = N("bin", [e, N("c", v=o[3] - 1, t="i16")], op="&")
                        t = r.choice(["u8", "u8", "u8", "u16", "i16", "i32"] + ["i8"] * (o[3] <= 128))
                        if t == "i8" and r.random() < 0.5:
                            e = N("neg", [e])
                            op = "+-"[op == "+"]
                            at = 0 if op == "-" else o[3] - 1
                        else:
                            at = 0 if op == "+" else o[3] - 1
                        to = N("ptr", n=q, o=o[0], i=at, arr=o[1] != "s")
                        return N("blk", ds=[], b=[to, N("padd", [N("cast", [e], t=t)], n=q, op=op, sz=o[3])])
                    return N("padd", [e], n=q, op=r.choice("++-"), sz=o[3])
            return N("ptr", n=q, o=o[0], i=r.randrange(o[3]) if r.random() < 0.5 else 0, arr=o[1] != "s")
        so = [o for o in g.objs if o[1] in "SR"]
        if so:
            o = r.choice(so)
            g.note(o[0], True)
            g.f.rd.add(o[0])
            return N(
                "sasg", [N("c", v=r.randrange(o[3]), t="i16"), N("c", v=r.randrange(o[3]), t="i16")], o=o[0]
            )

    def top(g):
        # assignment target: may be read by rhs, but not have a side effect inside
        R = g.R
        g.R = set()
        l = None
        for _ in range(5):
            l = g.lv(1, True)
            if l is None:
                break
            # reject if l modifies something rhs read
            ls = l.a[1:] if l.k == "sel" else [l]
            mods = [x.d["n"] for x in ls if x.k == "deref" and x.d["st"]]
            idx_mod = (g.W & R) - {
                x.d["n"] if x.k in ("v", "idx", "fld") else g.f.ptrs[x.d["n"]][0] for x in ls
            }
            if not idx_mod and not any(m in R for m in mods):
                break
            return None
        g.R |= R
        return l

    def block(g, n, dep, inl):
        out = []
        for _ in range(n):
            s = g.stmt(dep, inl)
            if s:
                out.append(s)
        return out

    def run(g):
        for _ in range(3000):
            mem = {o[0]: copy.deepcopy(o[4]) for o in g.gl}
            st = St(mem)
            try:
                g.p.callfn(g.fns[-1], [], st)
                return st.crc
            except Fix:
                continue
            except (Brk, Cont):
                raise
        raise Steps

    def emit(g):
        o = []

        def ini(t, v, k):
            if k in ("S", "R"):
                return "{ %s }" % ", ".join(
                    "{ %s }" % ", ".join(ini2(ft, x[f]) for f, ft in SD[k].items()) for x in v
                )
            if len(v) > 1 or k == "a":
                return "{ %s }" % ", ".join(ini2(t, x) for x in v)
            return ini2(t, v[0])

        def ini2(t, v):
            if t == "i32" and v == -(2**31):
                return "(-2147483647L-1L)"
            if t == "i16" and v == -32768:
                return "(-32767-1)"
            return "%d%s" % (v, {"u32": "UL", "i32": "L", "u16": "U"}.get(t, ""))

        for n, k, t, s, v in g.gl:
            o.append(
                "%s %s%s = %s;"
                % ("struct " + k if k in "SR" else t, n, "[%d]" % s if k != "s" else "", ini(t, v, k))
            )
        for f in g.fns:
            o.append("")
            o.append(
                "%s %s (%s)" % (f.rt, f.name, ", ".join("%s %s" % (t, n) for n, t in f.params) or "void")
            )
            o.append("{")
            sy = {x[0]: x for x in g.gl}
            for n, t, v, s, fl in f.locs:
                if fl == "inner":
                    continue
                if t == "ptr":
                    ob = f.ptrs[n]
                    ty = "struct " + ob[1] if ob[1] in "SR" else ob[2]
                    o.append(
                        "    %s* %s = %s%s;"
                        % (ty, n, ("&" if ob[1] == "s" else "") + ob[0], " + %d" % v[0][1] if v[0][1] else "")
                    )
                elif s > 1:
                    o.append("    %s %s[%d];" % (t, n, s))
                else:
                    o.append("    %s%s %s = %s;" % ("register " if fl else "", t, n, ini2(t, v[0])))
            for n, t, v, s, fl in f.locs:
                if s > 1:
                    o += ["    %s[%d] = %s;" % (n, i, ini2(t, x)) for i, x in enumerate(v)]
            g.p.es(f.body, 1, o)
            if f is g.fns[-1]:
                o.append("    return crc;")
            o.append("}")
            if f is not g.fns[-1]:
                o.append(
                    "%s (*%s_p) (%s) = %s;"
                    % (f.rt, f.name, ", ".join(t for n, t in f.params) or "void", f.name)
                )
        return "\n".join(o) + "\n"


HDR = """typedef unsigned char u8; typedef signed char i8; typedef unsigned int u16; typedef signed int i16;
typedef unsigned long u32; typedef signed long i32;
struct S { u8 a; i16 b; i8 c; u16 d; u32 e; u16 f:3; u16 g:7; u16 h:5; i16 i:4; i16 j:9; i16 k:3; u8 p; };
struct R { i16 x; u8 y; };
extern u32 crc; extern void chk (u32 v);
"""
if __name__ == "__main__":
    g = Gen(int(sys.argv[1]), "x_")
    c = g.run()
    print(HDR + g.emit())
    print("/* %08x */" % c)
