#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression: tuning of the zero page locals pool
(design/LYNX_LLVMMOS_GAP_DESIGN.md sec. 14).

1. A long local used only outside loops stays on the C stack (sec. 14.1).
   In the pool each access to a long is inline (about 12 bytes) instead
   of a 5 byte runtime call, so a long that saves cycles only once or
   twice, such as timer readings around a loop, made functions larger for
   no gain (suzybench's t_hw_x8 and friends grew by 17-32 bytes each). A
   long used inside a loop is still promoted, and so are the other loop
   locals of the same function.
2. A function body that starts with a loop counts the uses in that loop
   (sec. 14.4): the scan used to lose the loop keyword the scanner had
   already read, so strcpy/strcmp-shaped functions never got their
   pointer parameters promoted.

Execution coverage: corpus/zp_locals.c, corpus/zp_inner_locals.c,
corpus/zp_loop_first.c and the lynxsmith batches. Pins today's shapes on
purpose: update alongside a legitimate change.

Usage:  zp_locals_tuning.py     (auto-locates ../../bin/cc65)
Exit:   0 pass, 1 fail, 0 with SKIP if bin/cc65 is not built.
"""

import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CC65 = os.path.join(ROOT, "bin", "cc65")

SRC = r"""
unsigned long timer (void);
unsigned sink;
unsigned k8;

unsigned long timed (void)
{
    unsigned a = 0x1234, i; unsigned long s, e;
    s = timer ();
    for (i = 0; i < 1000; ++i) {
        sink += a * k8;
        a += 0x2B7D;
    }
    e = timer ();
    return s - e;
}

unsigned long hot_long (unsigned char n)
{
    unsigned long acc = 1;
    unsigned char i;
    for (i = 0; i < n; ++i) acc = acc * 3 + i;
    return acc;
}

void scopy (char* d, const char* s) { while ((*d++ = *s++) != 0) ; }
unsigned char sum_for (const unsigned char* p, unsigned char n)
{ for (; n != 0; --n) sink += *p++; return n; }
"""

# (codesize, label, pattern, present?, what)
CHECKS = [
    (100, "_timed",    r"zplocals\+\d+\+3",            False, "longs s/e not in the pool"),
    (100, "_timed",    r"zplocals",                    True,  "loop locals still in the pool"),
    (100, "_hot_long", r"zplocals\+\d+\+3",            True,  "long used in a loop promoted"),
    (500, "_timed",    r"zplocals\+\d+\+3",            False, "also at --codesize 500"),
    (500, "_hot_long", r"zplocals\+\d+\+3",            True,  "long used in a loop, --codesize 500"),
    (100, "_scopy",    r"regswap2(.|\n)*regswap2",     True,  "{ while: both pointers promoted"),
    (100, "_sum_for",  r"regswap2",                     True,  "{ for: pointer promoted"),
]


def body_of(asm, label):
    m = re.search(r"\.proc\s+%s:.*?\.endproc" % re.escape(label), asm, re.S)
    if not m:
        print("FAIL: no %s in generated asm" % label)
        sys.exit(1)
    return m.group(0)


def compile_at(tmp, codesize):
    c = os.path.join(tmp, "repro.c")
    s = os.path.join(tmp, "repro%d.s" % codesize)
    with open(c, "w") as f:
        f.write(SRC)
    r = subprocess.run([CC65, "-Ors", "--codesize", str(codesize), "-o", s, c],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print("FAIL: cc65 errored:\n" + r.stderr)
        sys.exit(1)
    return open(s).read()


def main():
    if not os.path.exists(CC65):
        print("SKIP: bin/cc65 not built")
        return 0

    with tempfile.TemporaryDirectory() as tmp:
        asm = {cs: compile_at(tmp, cs) for cs in sorted({c[0] for c in CHECKS})}

    failures = 0
    for cs, label, pattern, present, what in CHECKS:
        found = re.search(pattern, body_of(asm[cs], label)) is not None
        if found != present:
            print("FAIL %-10s %s (pattern %r %s)"
                  % (label, what, pattern, "missing" if present else "found"))
            failures += 1
        else:
            print("PASS %-10s %s" % (label, what))

    if failures:
        return 1
    print("zero-page locals tuning codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
