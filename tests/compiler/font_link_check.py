#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
A font is linked only if the program uses it (design/LYNX_GFX_FONTLINK_DESIGN.md).

Small programs are linked, and the font modules in their map files compared with the
expected ones. The result depends on the order of the modules in the library.

Usage:  font_link_check.py
Exit:   0 pass, 1 fail, 0 with SKIP if the tools are not built.
"""

import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CL65 = os.path.join(ROOT, "bin", "cl65")
LIB = os.path.join(ROOT, "lib", "lynx-graphics.lib")

# selector: (font module, builder module)
FONTS = {
    "bitmap": ("font", "text8x8"),
    "compact": ("font5x5", "text5x5"),
    "variable": ("fontvar", "textvar"),
    "insertgame": ("fontinsert", "textvar"),
    "arial": ("fontarial", "textfull"),
    "atari": ("fontatari", "textfull"),
    "haiku": ("fonthaiku", "textfull"),
    "bllbig": ("fontbllbig", "textfull"),
    "bllsmall": ("fontbllsmall", "textfull"),
    "bllsmall2": ("fontbllsmall2", "textfull"),
    "blllittle": ("fontblllittle", "textfull"),
    "thyrumbits": ("fontthyrumbits", "textfull"),
}
TEXT = 'gfx_outtext ("Hi");'


def sel(*names):
    return "".join("gfx_setfont_%s ();" % n for n in names)


# (body of main, fonts, what text starts with: 8x8, nothing, or None = no text)
CASES = [
    ("gfx_clear ();", [], None),
    (TEXT, ["bitmap"], "textstart"),
    ("gfx_setfont (n);" + TEXT, ["bitmap", "compact", "variable"], "startfont1"),
    ("gfx_setfont (n);" + sel("arial") + TEXT,
     ["bitmap", "compact", "variable", "arial"], "startfont1"),
    (TEXT + sel("arial", "bitmap"), ["arial", "bitmap"], "startfont1"),
    (sel("arial", "bllbig") + TEXT, ["arial", "bllbig"], "startfont3"),
]
CASES += [(sel(f) + TEXT, [f], "textstart" if f == "bitmap" else "startfont3")
          for f in FONTS]


def main():
    if not (os.path.exists(CL65) and os.path.exists(LIB)):
        print("SKIP: toolchain not built")
        return 0
    known = {m for pair in FONTS.values() for m in pair}
    env = dict(os.environ, CC65_HOME=ROOT)
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        src, out, mapf = (os.path.join(tmp, n) for n in ("t.c", "t.lnx", "t.map"))
        for body, fonts, start in CASES:
            with open(src, "w") as f:
                f.write("#include <lynx/gfx.h>\nunsigned char n;\n"
                        "void main (void) { gfx_init (); %s }\n" % body)
            r = subprocess.run([CL65, "-Ors", "-m", mapf, "-o", out, src],
                               env=env, capture_output=True, text=True)
            if r.returncode or r.stderr:
                print("FAIL: %s\n%s" % (body, r.stderr))
                bad += 1
                continue
            with open(mapf) as f:
                mods = set(re.findall(r"\(gfx-(\w+)\.o\)", f.read()))
            want = {m for n in fonts for m in FONTS[n]}
            if mods & known != want or (start and start not in mods):
                print("FAIL: %s\n  linked   %s\n  expected %s, start %s"
                      % (body, sorted(mods), sorted(want), start))
                bad += 1
    print("font_link_check: %d programs, %d failed" % (len(CASES), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
