#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression for the N1-N4 optimiser passes
(compiler/cc65/coptnarrow.c, design/LYNX_LLVMMOS_GAP_DESIGN.md section 17):

  N1  OptNarrowX: x*5+17 on a byte is inline 8-bit code, no mulax5/incaxy;
      OptStackOps: (i8)(*a - *b) is eor #$FF / sec / adc, no tossubax.
  N2  OptPtrPostInc/OptPtrAlias: *d++ = *s++ and *e-- = v on zero page
      pointers use (zp),y directly and step the pointer in place; no
      regsave copy, no incax1/decax1.
  N3  OptLongOps: x ^= x << 13 and acc += x on zero page longs are inline,
      no tosxoreax/laddeq.
  N4  OptBoolBranch/OptCarryBranch: j < 63 - i branches on the compare
      flags, no boolugt and no rol-into-A.

  N5  OptIdxLoad/OptIdxStore: a[j] = a[j+1] and prog[pc++] index the
      array with X/Y, no ptr1.
  N6  OptParamSwap: the last parameter is swapped into zero page in A/X
      before the entry push (16-bit form from --codesize 165).

Execution coverage: corpus/narrow_ops.c. Pins today's shapes on purpose:
update alongside a legitimate change.

Usage:  narrow_ops.py     (auto-locates ../../bin/cc65)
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
typedef unsigned char u8; typedef signed char i8; typedef unsigned long u32;
u8 g, h, arr[64];
void mul5 (void)
{ u8 s = g; u8 i; for (i = 0; i < 10; ++i) { s = s * 5 + 17; arr[i] = s; } h = s; }
i8 diff (const char* a, const char* b)
{ while (*a && *a == *b) { ++a; ++b; } return (i8) (*a - *b); }
void copy (char* d, const char* s) { while ((*d++ = *s++) != 0) ; }
void back (u8* e, u8 n) { while (n--) *e-- = n; }
u32 xs (u32 x)
{ u8 i; u32 acc = 0; for (i = 0; i < 8; ++i) { x ^= x << 13; acc += x; } return acc; }
u8 bub (void)
{ u8 i, j, n = 0;
  for (i = 0; i < 63; ++i) for (j = 0; j < 63 - i; ++j) if (arr[j] > arr[j+1]) ++n;
  return n; }
void sw (u8 j) { u8 t = arr[j]; arr[j] = arr[j+1]; arr[j+1] = t; }
static const u8 prog[] = { 1, 2, 3, 4, 5 };
u8 rd (void)
{ u8 pc = 0, s = 0, op; do { op = prog[pc++]; s += op; } while (op != 5); return s; }
u8 ps1 (u8 a, u8 b) { u8 i, s = 0; for (i = 0; i < b; i++) s += arr[i] + a; return s; }
unsigned ps2 (unsigned n) { unsigned s = 0; while (n) { s += n; n--; } return s; }
"""

CHECKS = [
    ("_mul5", r"asl\s+a\s*\n\s*asl\s+a\s*\n\s*clc\s*\n\s*adc\s+ptr1", "x*5 inline"),
    ("_mul5", r"adc\s+#\$11", "+17 inline"),
    ("_diff", r"eor\s+#\$FF\s*\n\s*sec\s*\n\s*adc", "8-bit subtract"),
    ("_copy", r"lda\s+\(zplocals\+\d+\),y\s*\n\s*sta\s+\(zplocals\+\d+\),y",
     "copy through the zp pointers"),
    ("_copy", r"inc\s+zplocals\+\d+\s*\n\s*bne", "pointer stepped in place"),
    ("_back", r"dec\s+zplocals\+\d+\+1", "post-decrement in place"),
    ("_xs",   r"eor\s+zplocals\+\d+\s*\n", "inline long xor"),
    ("_xs",   r"adc\s+zplocals\+\d+\s*\n\s*sta\s+zplocals", "inline long +="),
    ("_bub",  r"cmp\s+(ptr1|sreg|ptr2)\s*\n\s*beq", "branch on the compare"),
    ("_sw",   r"lda\s+_arr\+1,y\s*\n\s*sta\s+_arr,x", "a[j] = a[j+1] indexed"),
    ("_rd",   r"tay\s*\n\s*lda\s+_prog,y", "prog[pc++] indexed"),
    ("_ps1",  r"\.proc\s+_ps1:.*?\n\s*ldx\s+zplocals\+\d+\s*\n\s*sta\s+zplocals\+\d+"
              r"\s*\n\s*txa\s*\n\s*jsr\s+pusha", "8-bit param swapped before push"),
]

# Compiled again with --codesize 500, as the SDK examples are
CHECKS500 = [
    ("_ps2",  r"\.proc\s+_ps2:.*?\n\s*ldy\s+zplocals\+\d+\s*\n\s*sta\s+zplocals"
              r".*?\n\s*tya\s*\n\s*jsr\s+pushax", "16-bit param swapped before push"),
]

ABSENT = [
    ("_mul5", r"jsr\s+(mulax5|incaxy)"),
    ("_diff", r"jsr\s+tossuba"),
    ("_copy", r"regsave|ptr1"),
    ("_back", r"regsave|decax1"),
    ("_xs",   r"tosxoreax|laddeq"),
    ("_bub",  r"boolugt|rol\s+a"),
    ("_sw",   r"ptr1"),
    ("_rd",   r"ptr1"),
    ("_ps1",  r"ldy\s+#\$00\s*\n\s*ldx\s+#<\(zplocals-regbank\+\d+\)\s*\n\s*jsr\s+regswap1"),
]

ABSENT500 = [
    ("_ps2",  r"regswap2"),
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

    failures = 0
    for extra, checks, absent in (([], CHECKS, ABSENT),
                                  (["--codesize", "500"], CHECKS500, ABSENT500)):
        with tempfile.TemporaryDirectory() as tmp:
            c = os.path.join(tmp, "repro.c")
            s = os.path.join(tmp, "repro.s")
            with open(c, "w") as f:
                f.write(SRC)
            r = subprocess.run([CC65, "-Ors"] + extra + ["-o", s, c],
                               capture_output=True, text=True)
            if r.returncode != 0:
                print("FAIL: cc65 errored:\n" + r.stderr)
                return 1
            asm = open(s).read()

        for label, pattern, what in checks:
            if not re.search(pattern, body_of(asm, label), re.S):
                print("FAIL %-10s missing %s (pattern %r)" % (label, what, pattern))
                failures += 1
            else:
                print("PASS %-10s %s" % (label, what))

        for label, pattern in absent:
            if re.search(pattern, body_of(asm, label)):
                print("FAIL %-10s unexpected: %s" % (label, pattern))
                failures += 1

    if failures:
        return 1
    print("narrow ops codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
