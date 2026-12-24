#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Every operator with every type of operand: cc65 must translate the expression or
report errors, but never stop with an internal error or crash.

Usage:  operand_types.py [--all]    --all also uses the expressions in
                                    statements, five times the work
Exit:   0 pass, 1 fail, 0 with SKIP if the tools are not built.
"""

import concurrent.futures
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CC65 = os.path.join(os.path.dirname(os.path.dirname(HERE)), "bin", "cc65")

DECLS = """struct S { int a; signed b:3; } s, *sp;
void f (void); int g (int); int h (int, ...); void (*fp) (void);
int i, *p, arr[4]; long l; char c; enum { E };
"""
OPERANDS = ["f ()", "s", "sp", "s.b", "p", "arr", "i", "l", "c", "3", "E", "f", "fp",
            '"x"', "undefined"]
BINARY = ("+ - * / % << >> & | ^ && || < <= > >= == != , = += -= *= /= %= &= |= ^= <<= "
          ">>= !* !/ !%").split()
UNARY = ["-%s", "~%s", "!%s", "*%s", "&%s", "++%s", "%s++", "%s--", "sizeof %s", "%s[1]",
         "%s.a", "%s->a", "%s (1)", "(int) %s", "(struct S) %s", "(void) %s",
         "(struct S*) %s", "(%s ? 1 : 2)", "(i ? %s : 2)", "(i ? %s : s)", "1[%s]",
         "g (%s)", "h (1, %s)"]
STATEMENTS = ["%s;", "i = %s;", "if (%s) i = 1;", "return %s;",
              "switch (%s) { case 1: i = 2; }"]


def compile_one(tmp, number, statement):
    src = os.path.join(tmp, f"{number}.c")
    with open(src, "w") as f:
        f.write(DECLS + "int main (void) { " + statement + " return 0; }\n")
    options = ["-Ors"] if number % 2 else []
    r = subprocess.run([CC65, "-t", "lynx", *options, "-o", os.devnull, src],
                       capture_output=True, text=True)
    os.remove(src)
    if r.returncode not in (0, 1) or r.returncode and "Error:" not in r.stderr \
            or any(w in r.stderr for w in ("Internal", "violated", "Check failed")):
        return f"{statement} {' '.join(options)}: exit code {r.returncode}\n{r.stderr}"
    return None


def main():
    if not os.path.exists(CC65):
        print("operand_types: SKIP (toolchain not built)")
        return 0
    tests = [f"{a} {op} {b}" for op in BINARY for a in OPERANDS for b in OPERANDS]
    tests += [form % a for form in UNARY for a in OPERANDS]
    forms = STATEMENTS if "--all" in sys.argv else STATEMENTS[1:2]
    tests = [form % t for t in tests for form in forms]
    with tempfile.TemporaryDirectory() as tmp, \
            concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        bad = [r for r in pool.map(lambda t: compile_one(tmp, *t), enumerate(tests)) if r]
    for r in bad[:10]:
        print("FAIL", r)
    print(f"operand_types: {len(tests)} statements, "
          + (f"{len(bad)} FAILED" if bad else "OK"))
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
