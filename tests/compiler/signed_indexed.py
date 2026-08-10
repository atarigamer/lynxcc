#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression: signed-char indexed accesses keep the direct
indexed form.

cc65 2.19's optimizer folded address-add + dereference into the direct
indexed shape (`lda/sta _sym,y`) only when the char access was unsigned:
the folding peepholes matched the zero-extending helper `ldauidx` but not
the signed `ldaidx`, whose replacement additionally needs a sign-extension
tail (`bpl`/`dex`). Signed reads fell back to pointer-add + `jsr ldaidx`
(~3x the cycles), signed stores to pointer-add + `staspidx`, and the front
end's redundant sign extension broke the store folds even when the stored
value was unsigned. Fixed in `compiler/cc65/coptptrload.c` and
`compiler/cc65/coptptrstore.c`; full analysis in
design/LYNX_SIGNED_INDEXED_FOLD_DESIGN.md.

This test compiles a set of repro functions with the freshly built cc65
and asserts the emitted code uses the direct indexed form (with the
sign-extension tail) and no longer carries the unfolded signature
(`jsr ldaidx` / `jsr staspidx` after a pointer-add). It pins today's
codegen shapes on purpose: if the code generator legitimately changes,
update the expectations here alongside it.

Usage:  signed_indexed.py          (auto-locates ../../bin/cc65)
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
static signed char sarr[80];
signed char gs;

/* variable index, signed result: direct indexed load + bpl/dex tail */
signed char ld_var (unsigned char i) { return sarr[i]; }

/* variable index, int result (the old double-sign-extension shape) */
int ld_int (unsigned char i) { return sarr[i]; }

/* variable-index store of an unsigned value into the signed array */
void st_var (unsigned char i, unsigned char v) { sarr[i] = v; }

/* variable-index store of a signed scalar */
void st_sval (unsigned char i) { sarr[i] = gs; }

/* compound assignment (read-modify-write) through the signed array */
void cpd_add (unsigned char i, signed char v) { sarr[i] += v; }
void cpd_sub (unsigned char i, signed char v) { sarr[i] -= v; }
"""

# Each check: (function label, regex that must match inside the function
# body, human-readable description).
CHECKS = [
    ("_ld_var",  r"lda\s+_sarr,y", "direct indexed load for the signed read"),
    ("_ld_var",  r"bpl\s+\S+\s*\n\s*dex", "sign-extension tail behind the load"),
    ("_ld_int",  r"lda\s+_sarr,y", "direct indexed load for the int read"),
    ("_st_var",  r"sta\s+_sarr,", "direct indexed store into the signed array"),
    ("_st_sval", r"sta\s+_sarr,y", "direct indexed store of the signed value"),
]

# The regression itself: no folded body may still carry the unfolded
# runtime helpers (pointer-add + call) the quirk produced.
ABSENT = [
    ("_ld_var",  r"ldaidx"),
    ("_ld_int",  r"ldaidx"),
    ("_st_var",  r"staspidx"),
    ("_st_sval", r"staspidx"),
    ("_cpd_add", r"ldaidx"),
    ("_cpd_sub", r"ldaidx"),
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
        # Same flags the examples use; the quirk showed at every -O level.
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
            print("FAIL %-10s unfolded signature present: %s" % (label, pattern))
            failures += 1

    if failures:
        return 1
    print("signed indexed codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
