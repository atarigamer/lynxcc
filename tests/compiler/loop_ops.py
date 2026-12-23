#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression for the loop, compare and extension passes
(compiler/cc65/coptloop.c, design/LYNX_LLVMMOS_GAP_DESIGN.md section 19):

  OptLoopRotate   the loop condition is tested at the bottom, and only there
                  if it is known to hold at the start; a loop whose start
                  value is unknown or too large keeps the test at the top.
  OptCmpZeroHigh  two bytes compared as int: no txa / sbc #$00.
  OptReloadLocal  a zero page local is not loaded again behind the compare.
  OptLongExtend   a signed char converted to long calls along once, and the
                  sign is not extended into X before.
  F_SaveZpHw      five zero page bytes are restored without a loop if there is
                  a return value to keep.

Execution coverage: corpus/loop_rotate.c. Pins today's shapes on purpose:
update alongside a legitimate change.

Usage:  loop_ops.py     (auto-locates ../../bin/cc65)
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
typedef unsigned char u8; typedef unsigned int u16;
u8 d[16]; u8 n; signed char sc; long l;
void fill (void)  { u8 i; for (i = 0; i < 16; ++i) d[i] = i; }
void upto (void)  { u8 i; for (i = 0; i < n; ++i) d[i] = 1; }
void never (void) { u8 i; for (i = 20; i < 16; ++i) d[i] = 1; }
void bytes (u8 a) { u8 i, m = n; for (i = a; i < m; ++i) d[i] = 1; }
void ext (void)   { l += sc; }
u16 w[16];
void words (u8 k) { u8 i; for (i = k; i < 16; ++i) w[i] = 0; }
long ret (void)   { return sc; }
u8 five (u8 k)
{ u8 a, b, c, e, r = 0;
  for (a = 0; a < k; ++a) for (b = 0; b < k; ++b) for (c = 0; c < k; ++c)
    for (e = 0; e < k; ++e) r += a ^ b ^ c ^ e;
  return r; }
"""

CHECKS = [
    ("_fill",  r"cmp\s+#\$10\s*\n\s*bcc\s+L", "condition at the bottom"),
    ("_upto",  r"cmp\s+_n\s*\n\s*bcs\s+L.*cmp\s+_n\s*\n\s*bcc\s+L",
     "unknown limit: tested at the top once, then at the bottom"),
    ("_never", r"cmp\s+#\$10\s*\n\s*bcs\s+L", "false at the start: test at the top stays"),
    ("_bytes", r"cmp\s+zplocals\+\d+\s*\n\s*bc[cs]", "byte compare without the high byte"),
    ("_words", r"lda\s+(zplocals\+\d+)\s*\n\s*cmp\s+#\$10\s*\n\s*bcs\s+L\w+\s*\n"
               r"L\w+:\s*ldx\s+#\$00\s*\n\s*asl\s+a", "local still in A behind the compare"),
    ("_ext",   r"lda\s+_sc\s*\n\s*jsr\s+along", "sign extended by along alone"),
    ("_ret",   r"jmp\s+along", "one conversion call"),
    ("_five",  r"(pla\s*\n\s*sta\s+zplocals\+\d+\s*\n\s*){5}", "five bytes restored in line"),
]

ABSENT = [
    ("_fill",  r"\b(bra|jmp)\b|bcs"),
    ("_upto",  r"\b(bra|jmp)\b"),
    ("_bytes", r"sbc"),
    ("_ext",   r"axlong|\bbpl\b"),
    ("_ret",   r"axlong"),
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
        r = subprocess.run([CC65, "-Ors", "-o", s, c], capture_output=True, text=True)
        if r.returncode != 0:
            print("FAIL: cc65 errored:\n" + r.stderr)
            return 1
        with open(s) as f:
            asm = f.read()

    failures = 0
    for label, pattern, what in CHECKS:
        if re.search(pattern, body_of(asm, label), re.S):
            print("PASS %-7s %s" % (label, what))
        else:
            print("FAIL %-7s missing %s (pattern %r)" % (label, what, pattern))
            failures += 1
    for label, pattern in ABSENT:
        if re.search(pattern, body_of(asm, label)):
            print("FAIL %-7s unexpected: %s" % (label, pattern))
            failures += 1

    if failures:
        return 1
    print("loop ops codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
