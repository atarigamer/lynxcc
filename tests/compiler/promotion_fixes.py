#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression: integer promotions of unsigned char, and the
chained-ternary stack-offset fix.

Three miscompiles reported from the Return to Sender game, all fixed in
compiler/cc65 (full analysis in design/LYNX_PROMOTION_FIXES_DESIGN.md):

1. `x + (up ? s : -s)` with unsigned char s: unary minus kept the operand's
   unsigned char type, so the ternary converted -s back to a byte
   (`jsr negax` / `ldx #$00`) and -6 became +250. Unary - and ~ now
   integer-promote (expr.c UnaryOp).
2. A chained ternary at -O read the wrong stack byte: when OptStackOps
   removed a push it inserted the corrected `ldy` in front of a labelled
   stack load, i.e. before the label, where only the fall-through path ran
   it (coptstop.c AdjustStackOffset).
3. `sy + h > 93` with int sy and unsigned char h compared unsigned: int +
   unsigned char was typed unsigned int. An unsigned char now promotes to
   (signed) int (expr.c promoteint, codegen.c g_typeadjust), while
   operations whose operands are all known non-negative keep the cheaper
   unsigned code (expr.c NonNegAdjust / E_NONNEG).

This test compiles repros with the freshly built cc65 and checks the emitted
code. It pins today's codegen shapes on purpose: if the code generator
legitimately changes, update the expectations here alongside it. Runtime
behaviour across -O levels and against the host is covered by the audit
corpus (corpus/int_promote.c, corpus/suzy_promote.c).

Usage:  promotion_fixes.py          (auto-locates ../../bin/cc65)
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
unsigned char out[4];
unsigned char r, g, h;

/* note 1: ternary with a negated unsigned char */
int neg_tern (int x, unsigned char up, unsigned char s)
{ return x + (up ? s : -s); }

/* note 2: chained ternary (the bug showed at -O) */
void chain (unsigned char i)
{
    unsigned char k = i;
    out[i] = k == 0 ? 4 : k == 1 ? 6 : k == 2 ? 3 : 90;
}

/* note 3: int + unsigned char compared */
void cmp_mix (int sy, unsigned char h) { r = (sy + h > 93); }

/* non-negative operands keep the unsigned code */
unsigned char mask_mod (void) { return (g & h) % 4; }
unsigned int  prod_shr (void) { return (g * h) >> 8; }
"""

# (opt flags, function label, regex that must match, description)
CHECKS = [
    ("-Ors", "_cmp_mix",  r"eor\s+#\$80",
     "signed compare (overflow fix-up) for int + unsigned char"),
    ("-Ors", "_mask_mod", r"and\s+#\$03",
     "(uchar & uchar) % 4 is still AND #3"),
    ("-Ors", "_prod_shr", r"tosumula0|tosumulax|umul|mula0y",
     "uchar * uchar still uses the unsigned multiply"),
]

# (opt flags, function label, regex that must NOT match, description)
ABSENT = [
    ("",     "_neg_tern", r"jsr\s+negax\s*\n\s*ldx\s+#\$00",
     "negated value truncated to a byte (note 1)"),
    ("-Ors", "_neg_tern", r"jsr\s+negax\s*\n\s*ldx\s+#\$00",
     "negated value truncated to a byte (note 1)"),
    ("-O",   "_chain",    r"^L\w+:\s+lda\s+\(sp\),y",
     "labelled stack load without its Y reload (note 2)"),
    ("-Ors", "_chain",    r"^L\w+:\s+lda\s+\(sp\),y",
     "labelled stack load without its Y reload (note 2)"),
    ("-Ors", "_mask_mod", r"tosmod",
     "(uchar & uchar) % 4 through the software modulo"),
    ("-Ors", "_prod_shr", r"asrax|tosasrax",
     "(uchar * uchar) >> 8 as an arithmetic shift"),
]


def body_of(asm, label):
    m = re.search(r"\.proc\s+%s:.*?\.endproc" % re.escape(label), asm, re.S)
    if not m:
        print("FAIL: no %s in generated asm" % label)
        sys.exit(1)
    return m.group(0)


def compile_at(tmp, opt):
    c = os.path.join(tmp, "repro.c")
    s = os.path.join(tmp, "repro%s.s" % opt)
    with open(c, "w") as f:
        f.write(SRC)
    args = [CC65, "-t", "lynx"] + ([opt] if opt else []) + ["-o", s, c]
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode != 0:
        print("FAIL: cc65 %s errored:\n%s" % (opt, r.stderr))
        sys.exit(1)
    return open(s).read()


def main():
    if not os.path.exists(CC65):
        print("SKIP: bin/cc65 not built")
        return 0

    asm = {}
    with tempfile.TemporaryDirectory() as tmp:
        for opt in ("", "-O", "-Ors"):
            asm[opt] = compile_at(tmp, opt)

    failures = 0
    for opt, label, pattern, what in CHECKS:
        if not re.search(pattern, body_of(asm[opt], label)):
            print("FAIL %-4s %-10s missing %s" % (opt, label, what))
            failures += 1
        else:
            print("PASS %-4s %-10s %s" % (opt, label, what))

    for opt, label, pattern, what in ABSENT:
        if re.search(pattern, body_of(asm[opt], label), re.M):
            print("FAIL %-4s %-10s %s" % (opt, label, what))
            failures += 1
        else:
            print("PASS %-4s %-10s no %s" % (opt, label, what))

    if failures:
        return 1
    print("promotion fixes codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
