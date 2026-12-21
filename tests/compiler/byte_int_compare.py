#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression (design/LYNX_LLVMMOS_GAP_DESIGN.md G4, sec. 12):

1. A relational compare of a zero-extended byte against a computed int
   (`j < 63 - i`) is done inline: `cpx #$00 / bne` decides by the rhs high
   byte, else `cmp zp` plus the mirrored unsigned boolean. It used to be
   `jsr pusha0 ... jsr tosicmp`.
2. add/and/or/xor are inlined even when the rhs loads A more than once or
   stores to another variable (`crc ^= *p++ << 8`), since those ops only
   fold the lhs.
3. OptCondBranches2 no longer turns a labelled `jeq` after `rol a` into a
   carry test (the other path into the label has no `rol`).

Execution coverage: corpus/byte_int_compare.c. Pins today's shapes on
purpose: update alongside a legitimate change.

Usage:  byte_int_compare.py     (auto-locates ../../bin/cc65)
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
unsigned crc;
unsigned char* p;
int k;
unsigned char lt_sub (unsigned char j, unsigned char i) { return j < 63 - i; }
unsigned char ult_sum (unsigned char j, unsigned u) { return j < u + k; }
void xor_store (void) { crc ^= (unsigned) *p++ << 8; }
unsigned char join (unsigned char j, unsigned char i, unsigned char c)
{ if (c ? (j >= 63 - i) : (j < 9 - i)) return 1; return 2; }
"""

CHECKS = [
    ("_lt_sub",    r"cpx\s+#\$00\s*\n\s*bne\s+L\w+\s*\n\s*cmp\s+(ptr1|sreg|ptr2)\s*\n\s*jsr\s+boolugt",
                   "cpx #0 / bne / cmp zp / boolugt"),
    ("_lt_sub",    r"cpx\s+#\$80", "rhs sign test on the high byte path"),
    ("_ult_sum",   r"cmp\s+(ptr1|sreg|ptr2)\s*\n\s*jsr\s+boolugt", "unsigned inline compare"),
    ("_xor_store", r"eor\s+_crc\+1\s*\n\s*sta\s+_crc\+1", "xor inlined past the p++ store"),
]

ABSENT = [
    ("_lt_sub",    r"tos\w+|pusha0"),
    ("_ult_sum",   r"tos\w+|pusha0"),
    ("_xor_store", r"tosxorax|pushax|lda\s+#\$00\s*\n\s*eor"),   # low byte ^ 0: S3
    ("_join",      r"tos\w+"),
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
    print("byte-vs-int compare codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
