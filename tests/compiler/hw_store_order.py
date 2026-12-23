#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression: 16-bit hardware registers are written low byte
first.

On the Lynx, writing the low byte of a 16-bit Suzy register clears its high
byte, and writing some high bytes starts the hardware (MATHA starts a
multiply, MATHE a divide). So `SUZY.hoff = x;` or `FACTOR_A = x;` must store
the low byte first. The code generator always did, but four peephole passes
inherited from cc65 2.19 rewrote the pair to store the high byte first:
OptStore5 (lda/ldx/sta/stx), OptLoad2 (inline ldaxysp), OptTransfers3
(tax + store moved up) and OptShift5 (16-bit >> 1). `volatile` does not help:
the cc65 back end does not see it. Fixed by CE_IsIOAccess in
compiler/cc65/codeent.c, which keeps those passes away from stores to fixed
numeric addresses, and OptStore4 away from removing a read of a register that
was just written; design/LYNX_HW_REGISTER_ORDER_DESIGN.md has the details.

This test compiles directed repros plus a fixed-seed batch of random
register-assignment functions at every -O level and runs the same static
order check the compiler audit uses (cartbuild.scan_hw_order). A control
function on plain RAM pins that OptStore5 still fires there, so the guard
stays narrow.

Usage:  hw_store_order.py [--seeds N]   (auto-locates ../../bin/cc65)
Exit:   0 pass, 1 fail, 0 with SKIP if bin/cc65 is not built.
"""

import os
import random
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CC65 = os.path.join(ROOT, "bin", "cc65")
sys.path.insert(0, os.path.join(HERE, "harness"))
import cartbuild  # noqa: E402

LEVELS = [[], ["-O"], ["-Oi"], ["-Or"], ["-Ors"], ["-Oirs"]]

DIRECTED = r"""
#include <lynx/lynx.h>
unsigned gv, gw; unsigned char gc; long gl; unsigned *gp; unsigned char *gbp;
unsigned arr[4];

/* OptStore5: lda/ldx/sta/stx */
void r_var(void)        { SUZY.hoff = gv; }
void r_char(void)       { SUZY.hoff = gc; }
void r_cast(void)       { SUZY.hoff = (unsigned)gl; }
void r_ptr(void)        { SUZY.sprbase = gbp; MIKEY.scrbase = gbp; }
void r_math(void)       { FACTOR_B = gv; FACTOR_A = gw; }
void r_two(void)        { SUZY.hoff = gv; SUZY.voff = gv; }
void r_long(void)       { DIVIDEND1 = gv; DIVIDEND0 = gw; DIVISOR = gc; }
/* OptLoad2: inline ldaxysp */
void r_arg(unsigned x)  { SUZY.hoff = x; }
void r_args(unsigned a, unsigned b) { FACTOR_B = a; FACTOR_A = b; }
void r_local(void)      { unsigned x = gv * 3; SUZY.hoff = x; SUZY.voff = x; }
/* OptTransfers3: tax ... stx moved up */
void r_hi(void)         { SUZY.hoff = gv << 8; }
void r_hi2(void)        { SUZY.hoff = (unsigned)gc << 8; }
void r_mul(unsigned a)  { SUZY.hoff = a * 256; }
/* OptShift5: >> 1 */
void r_shr(void)        { SUZY.hoff = gv >> 1; }
void r_sar(int a)       { SUZY.hoff = a >> 1; }
/* shapes that were already right; keep them right */
void r_const(void)      { SUZY.hoff = 0x1234; }
void r_dec(void)        { --SUZY.hoff; }
void r_add(void)        { SUZY.hoff += 5; }
void r_idx(unsigned char i) { ((unsigned*)0xFC00)[i] = gv; }
void r_dlong(long l)    { DIVIDEND = l; }

/* OptStore4: a register is read back, it may not hold what was written */
void r_back(void)       { SUZY.hoff = gv; gw = SUZY.hoff; }

/* control: plain RAM, OptStore5 must still store the high byte first */
void ram_store(void)    { gw = gv; }
"""

# (level, function, regex that must match its body)
CONTROLS = [
    (["-O"], "_ram_store", r"lda\s+_gv\+1\s*\n\s*sta\s+_gw\+1"),
    (["-O"], "_r_var", r"sta\s+\$FC04\s*\n(?:.*\n)*?\s*st[ax]\s+\$FC04\+1"),
    (["-Ors"], "_r_back", r"ld[ax]\s+\$FC04\s*\n"),
]

REGS16 = ["SUZY.hoff", "SUZY.voff", "SUZY.hsizeoff", "SUZY.vsizeoff",
          "FACTOR_A", "FACTOR_B", "DIVISOR", "DIVIDEND0", "DIVIDEND1",
          "SUZY.tiltacc", "SUZY.stretchl", "SUZY.tilt"]
PTRREGS = ["SUZY.sprbase", "SUZY.colbase", "MIKEY.scrbase", "SUZY.scbnext"]
LONGREGS = ["DIVIDEND", "PRODUCT"]


def generate(seed, funcs=40):
    """Random functions that assign expressions to hardware registers."""
    r = random.Random(seed)
    out = ["#include <lynx/lynx.h>",
           "unsigned gu, gv, gw; int gi; unsigned char gc, gd; signed char gs;",
           "long gl; unsigned *gp; unsigned arr[8]; unsigned char carr[8];",
           "unsigned char *gbp; struct S { unsigned a; unsigned char b; } g_, *gsp;",
           "unsigned fu(void); unsigned char fc(void);"]

    def atom(locs):
        return r.choice(["gu", "gv", "gw", "gi", "gc", "gd", "gs", "arr[gc&7]",
                         "carr[gd&7]", "*gp", "g_.a", "gsp->a", "gsp->b",
                         "fu()", "fc()", "(unsigned)gl", "(unsigned)(gl>>16)",
                         "gbp[1]", "gp[2]", "0", "0x100", "0xFF00",
                         hex(r.randint(0, 65535)), str(r.randint(0, 255))]
                        + locs * 3)

    def expr(d, locs):
        if d <= 0 or r.random() < 0.35:
            return atom(locs)
        op = r.choice(["+", "-", "&", "|", "^", "<<", ">>", "*", "?"])
        if op in ("<<", ">>"):
            return "(%s %s %d)" % (expr(d - 1, locs), op,
                                   r.choice([1, 1, 2, 4, 8, 8]))
        if op == "*":
            return "(%s * %d)" % (expr(d - 1, locs), r.choice([2, 3, 4, 256]))
        if op == "?":
            return "(%s ? %s : %s)" % (atom(locs), expr(d - 1, locs),
                                       expr(d - 1, locs))
        return "(%s %s %s)" % (expr(d - 1, locs), op, expr(d - 1, locs))

    for f in range(funcs):
        params = ["p%d" % i for i in range(r.randint(0, 3))]
        sig = ", ".join("%s %s" % (r.choice(["unsigned", "unsigned char",
                                             "int"]), p)
                        for p in params) or "void"
        out.append("void f%d(%s) {" % (f, sig))
        locs = list(params)
        for i in range(r.randint(0, 2)):
            out.append("  %s l%d = %s;" % (
                r.choice(["unsigned", "unsigned char", "int"]), i,
                expr(2, locs)))
            locs.append("l%d" % i)
        for _ in range(r.randint(1, 4)):
            k = r.random()
            if k < 0.6:
                out.append("  %s = %s;" % (r.choice(REGS16), expr(2, locs)))
            elif k < 0.7:
                out.append("  %s = (unsigned char*)(%s);"
                           % (r.choice(PTRREGS), expr(1, locs)))
            elif k < 0.8:
                out.append("  %s = (long)(%s) %s;" % (
                    r.choice(LONGREGS), expr(1, locs),
                    r.choice(["", "<< 8", "+ gl", "* 3"])))
            elif k < 0.9:
                out.append("  %s %s= %s;" % (
                    r.choice(REGS16), r.choice(["+", "-", "|", "&", "^"]),
                    expr(1, locs)))
            else:
                out.append("  if (%s) %s = %s; else %s = %s;" % (
                    atom(locs), r.choice(REGS16), expr(1, locs),
                    r.choice(REGS16), expr(1, locs)))
        out.append("}")
    return "\n".join(out) + "\n"


def compile_c(tmp, name, src, flags):
    c = os.path.join(tmp, name + ".c")
    s = os.path.join(tmp, name + ".s")
    with open(c, "w") as f:
        f.write(src)
    r = subprocess.run([CC65, "-t", "lynx", "-I", os.path.join(ROOT, "include")]
                       + flags + ["-o", s, c], capture_output=True, text=True)
    if r.returncode != 0:
        print("FAIL: cc65 %s errored on %s:\n%s" % (flags, name, r.stderr))
        return None
    return s


def main(argv):
    seeds = 8
    if len(argv) == 2 and argv[0] == "--seeds":
        seeds = int(argv[1])
    if not os.path.exists(CC65):
        print("SKIP: bin/cc65 not built")
        return 0

    failures = 0
    with tempfile.TemporaryDirectory() as tmp:
        sources = [("directed", DIRECTED)]
        sources += [("seed%d" % s, generate(20261216 + s))
                    for s in range(seeds)]
        for name, src in sources:
            for flags in LEVELS:
                s = compile_c(tmp, name, src, flags)
                if s is None:
                    failures += 1
                    continue
                for no, line in cartbuild.scan_hw_order(s):
                    print("FAIL %-8s %-6s line %d: high byte stored before "
                          "low byte: %s" % (name, " ".join(flags) or "-",
                                            no, line.strip()))
                    failures += 1

        for flags, label, pattern in CONTROLS:
            s = compile_c(tmp, "directed", DIRECTED, flags)
            asm = open(s).read() if s else ""
            m = re.search(r"\.proc\s+%s:.*?\.endproc" % re.escape(label),
                          asm, re.S)
            if not m or not re.search(pattern, m.group(0)):
                print("FAIL control %s %s: pattern %r not found"
                      % (label, " ".join(flags), pattern))
                failures += 1
            else:
                print("PASS control %s %s" % (label, " ".join(flags)))

    if failures:
        return 1
    print("hardware register store order: OK (%d sources x %d levels)"
          % (seeds + 1, len(LEVELS)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
