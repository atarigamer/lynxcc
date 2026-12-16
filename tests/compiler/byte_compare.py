#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression: relational compares of two zero-extended
bytes are done inline as an 8-bit compare even when the rhs is not a
direct load (design/LYNX_LLVMMOS_GAP_DESIGN.md G2).

OptStackOps used to inline `tosultax` and friends only for a direct rhs
(immediate, absolute, zero page, stack slot); an indexed or pointer rhs
fell back to `jsr pusha0 ... jsr tosulta0` (tosicmp, ~50 cycles). With
both high bytes known zero it now stores the lhs byte to zero page and
does `cmp zp` plus the mirrored unsigned boolean. Also pins the codeinfo
entries for axlong/axulong: unknown to the register tracker, they made
every later zero-page register look live and blocked OptStackOps in front
of any long conversion (e.g. passing a compare result as a long).

Execution coverage: corpus/ubyte_compare.c. Pins today's shapes on
purpose: update alongside a legitimate change.

Usage:  byte_compare.py     (auto-locates ../../bin/cc65)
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
unsigned char a[64];
unsigned char gj, gk;
unsigned long sink (unsigned long c, unsigned long v);

unsigned char gt_idx (unsigned char j)  { return a[j] > a[j + 1]; }
unsigned char lt_br (unsigned char j, unsigned char k)
{ if (a[j] < a[k]) return 1; return 0; }
unsigned char ge_ptr (unsigned char* p, unsigned char* q) { return *p >= *q; }
unsigned long as_long (unsigned char i, unsigned char j)
{ return sink (0, (unsigned long) (a[i] < a[j])); }
unsigned char direct (void) { return gj < gk; }
"""

CHECKS = [
    ("_gt_idx",  r"cmp\s+(ptr1|sreg|ptr2)\s*\n\s*jsr\s+boolult", "cmp zp / boolult"),
    ("_lt_br",   r"cmp\s+(ptr1|sreg|ptr2)", "cmp zp"),
    ("_ge_ptr",  r"cmp\s+(ptr1|sreg|ptr2)\s*\n\s*jsr\s+boolule", "cmp zp / boolule"),
    ("_as_long", r"cmp\s+(ptr1|sreg|ptr2)\s*\n\s*jsr\s+boolugt", "cmp zp before axlong"),
    ("_direct",  r"lda\s+_gj\s*\n\s*cmp\s+_gk", "direct operands still fold"),
]

ABSENT = [
    ("_gt_idx",  r"tos\w+|pusha0"),
    ("_lt_br",   r"tos\w+|pusha0"),
    ("_ge_ptr",  r"tos\w+"),
    ("_as_long", r"tos\w+|pusha0"),
]


def body_of(asm, label):
    m = re.search(r"\.proc\s+%s:.*?\.endproc" % re.escape(label), asm, re.S)
    if not m:
        print("FAIL: no %s in generated asm" % label)
        sys.exit(1)
    return m.group(0)


def main():
    if not os.path.exists(CC65):
        print("SKIP: bin/cc65 not built")
        return 0

    with tempfile.TemporaryDirectory() as tmp:
        c = os.path.join(tmp, "repro.c")
        s = os.path.join(tmp, "repro.s")
        with open(c, "w") as f:
            f.write(SRC)
        r = subprocess.run([CC65, "-Ors", "--codesize", "500", "-o", s, c],
                           capture_output=True, text=True)
        if r.returncode != 0:
            print("FAIL: cc65 errored:\n" + r.stderr)
            return 1
        asm = open(s).read()

    failures = 0
    for label, pattern, what in CHECKS:
        if not re.search(pattern, body_of(asm, label)):
            print("FAIL %-10s missing %s (pattern %r)" % (label, what, pattern))
            failures += 1
        else:
            print("PASS %-10s %s" % (label, what))

    for label, pattern in ABSENT:
        if re.search(pattern, body_of(asm, label)):
            print("FAIL %-10s unexpected: %s" % (label, pattern))
            failures += 1

    if failures:
        return 1
    print("byte compare codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
