#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Compiler codegen regression for the S1-S5 optimiser passes
(compiler/cc65/coptinline.c, design/LYNX_LLVMMOS_GAP_DESIGN.md section 18):

  S1  OptMulByte/OptAddrReuse: scb[i].a = ..; scb[i].b = .. with a 23-byte
      element uses mula0y once, no pusha0/tosmula0, and the second element
      address is not computed (also with a 5-byte element and mulax5).
  S2  OptLongConst/OptLongAddByte/OptLongMulByte: long ^ / & constant,
      long + byte and long * byte work on EAX in place or through muleaxy;
      no pusheax, no tos..eax helper.
  S3  OptShiftInPlace/OptNoOpByte: crc = (crc << 1) ^ k shifts the zero
      page variable in place (asl/rol), crc ^= b << 8 has no eor #0.
  S4  OptPostDecTest: while (n--) decrements n in place, no regsave/decax1.
  S5  OptCarrySign: j < 63 - i branches on the carry, no sbc #$00 / tax.

Execution coverage: corpus/inline_ops.c. Pins today's shapes on purpose:
update alongside a legitimate change.

Usage:  inline_ops.py     (auto-locates ../../bin/cc65)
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
typedef unsigned char u8; typedef unsigned int u16; typedef unsigned long u32;
typedef struct { u8 a; u16 b; u8 pad[20]; } scb23;
scb23 scb[8];
typedef struct { u8 x, y, z, w, v; } five;
five fv[8];
u8 arr[64];
void setscb (void)
{ u8 i; for (i = 0; i < 8; ++i) { scb[i].a = i; scb[i].b = 300; } }
void setfive (void)
{ u8 i; for (i = 0; i < 8; ++i) { fv[i].x = i; fv[i].w = 7; } }
u32 lmix (u32 x)
{ u8 i; for (i = 0; i < 8; ++i) { x = x * 3u + arr[i]; x = x & 0x0F0F0F0FUL; }
  return x; }
u32 lc (const u32* p) { return (p[1] ^ 0x5555AAAAUL) & 0x00FFFF00UL; }
u16 crc (const u8* p, u16 len)
{ u16 c = 0xFFFF; u8 b;
  while (len--) {
    c ^= (u16) *p++ << 8;
    for (b = 0; b < 8; ++b) c = (c & 0x8000) ? (u16) ((c << 1) ^ 0x1021) : (u16) (c << 1);
  }
  return c; }
u32 tri (void)
{ u8 i, j, t; u32 sum = 0;
  for (i = 0; i < 63; ++i)
    for (j = 0; j < 63 - i; ++j)
      if (arr[j] > arr[j + 1]) { t = arr[j]; arr[j] = arr[j + 1]; arr[j + 1] = t; }
  for (i = 0; i < 64; ++i) sum = sum * 3 + arr[i];
  return sum; }
"""

CHECKS = [
    ("_setscb", r"ldy\s+#\$17\s*\n\s*jsr\s+mula0y", "element address through mula0y"),
    ("_lmix",   r"ldy\s+#\$03\s*\n\s*jsr\s+muleaxy", "long * 3 through muleaxy"),
    ("_lmix",   r"adc\s+_arr,y\s*\n\s*bcc", "long + byte in place"),
    ("_lc",     r"lda\s+sreg\s*\n\s*eor\s+#\$55\s*\n\s*sta\s+sreg", "long ^ constant on EAX"),
    ("_crc",    r"asl\s+zplocals\+\d+\s*\n\s*rol\s+zplocals\+\d+\+1", "shift in place"),
    ("_crc",    r"bne\s+L\w+\s*\n\s*dec\s+zplocals\+\d+\+1\s*\n\s*L\w+:\s*dec\s+zplocals",
     "len-- in place"),
    ("_crc",    r"cmp\s+#\$FF", "len-- tested as $FFFF"),
    ("_tri",    r"sbc\s+zplocals\+\d+\s*\n\s*bcc", "63 - i: sign from the carry"),
]

# Compiled again with --codesize 500, as the SDK examples are
CHECKS500 = [
    ("_setscb", r"ldy\s+#\$17\s*\n\s*jsr\s+mula0y",
     "23-byte element through mula0y at --codesize 500 too"),
]

ABSENT = [
    ("_setscb", r"tosmula0|pusha0"),
    ("_lmix",   r"tosandeax|tosaddeax|tosumul"),
    ("_tri",    r"pusheax|tosaddeax|tosumul"),
    ("_lc",     r"pusheax|tosxoreax|tosandeax"),
    ("_crc",    r"shlax1|regsave|decax1|lda\s+#\$00\s*\n\s*eor"),
    ("_tri",    r"sbc\s+#\$00"),
]

ABSENT500 = [
    ("_setscb", r"tosmula0"),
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

        # S1: the element address is computed once per iteration (23-byte
        # elements through mula0y, 5-byte ones through mulax5)
        for label, sym in (("_setscb", "_scb"), ("_setfive", "_fv")):
            n = len(re.findall(r"adc\s+#<\(%s\)" % sym, body_of(asm, label)))
            if n != 1:
                print("FAIL %-10s element address computed %d times" % (label, n))
                failures += 1

    if failures:
        return 1
    print("inline ops codegen: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
