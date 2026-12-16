#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression: byte arrays indexed by an unsigned char
variable plus or minus a constant use the direct indexed form
(design/LYNX_LLVMMOS_GAP_DESIGN.md G1).

`arr[j + c]` with `unsigned char j` is exactly `(arr + c)[j]` for every j
(16-bit address arithmetic), so ArrayRef folds c into the base and the
peepholes emit `lda/sta _arr+c,y`. Before, the subscript was computed as a
16-bit int into ptr1 (`ina / bne / inx / sta ptr1 / ... / lda (ptr1),y`).
Also pins the OptStackOps relaxation that lets `arr[i] = <rhs with a
duplicate load>` keep its pointer in zero page instead of
`jsr pushax ... jsr staspidx`.

Execution coverage of the same forms is in corpus/schar_subscript.c.
Pins today's shapes on purpose: update alongside a legitimate change.

Usage:  uchar_index_offset.py     (auto-locates ../../bin/cc65)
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
unsigned char gj;
signed char sa[64];

unsigned char ld_gplus (void)            { return a[gj + 1]; }
unsigned char ld_pminus (unsigned char j) { return a[j - 2]; }
void st_plus (unsigned char j, unsigned char v) { a[j + 3] = v; }
signed char ld_signed_elem (unsigned char j) { return sa[j + 1]; }
void shift_down (unsigned char j) { a[j] = a[j + 1]; }

/* not the form: a signed index, a wrapped (cast) index, an int array */
signed char gs;
unsigned char ld_sidx (void)              { return a[gs + 1]; }
unsigned char ld_cast (unsigned char j)   { return a[(unsigned char) (j + 1)]; }
int ia[8];
int ld_int_elem (unsigned char j)         { return ia[j + 1]; }
"""

CHECKS = [
    ("_ld_gplus",       r"ldy\s+_gj\s*\n\s*ldx\s+#\$00\s*\n\s*lda\s+_a\+1,y",
     "ldy j / lda _a+1,y"),
    ("_ld_pminus",      r"lda\s+_a-2,y", "lda _a-2,y"),
    ("_st_plus",        r"sta\s+_a\+3,[xy]", "sta _a+3,x|y"),
    ("_ld_signed_elem", r"lda\s+_sa\+1,y", "lda _sa+1,y for a signed element"),
    ("_shift_down",     r"lda\s+_a\+1,y", "rhs as lda _a+1,y"),
    # not the form: these must keep computing the 16-bit (or wrapped) index
    ("_ld_cast",        r"ina", "the (unsigned char) cast keeps the wrap"),
]

ABSENT = [
    ("_ld_gplus",   r"ptr1"),
    ("_ld_pminus",  r"ptr1|decax"),
    ("_st_plus",    r"ptr1|staspidx"),
    ("_shift_down", r"staspidx|pushax"),
    ("_ld_sidx",    r"_a\+1,y"),       # signed index: never zero-extended
    ("_ld_cast",    r"_a\+1,y"),       # (u8)(j+1) wraps 255 -> 0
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
            print("FAIL %-16s missing %s (pattern %r)" % (label, what, pattern))
            failures += 1
        else:
            print("PASS %-16s %s" % (label, what))

    for label, pattern in ABSENT:
        if re.search(pattern, body_of(asm, label)):
            print("FAIL %-16s unexpected: %s" % (label, pattern))
            failures += 1

    if failures:
        return 1
    print("uchar index offset codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
