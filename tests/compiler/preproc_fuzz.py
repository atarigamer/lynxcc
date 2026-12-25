#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Random macros and #if expressions, compared with the preprocessor and the
arithmetic of the host compiler.

The macro programs have object like and function like macros that use each other,
#, ##, names of function like macros without arguments, macro calls over several
lines, and tokens with and without space in between. The tokens that remain must
be the ones of `cc -E`. White space in a string made by # is not compared. The
#if expressions are compared with the same expressions in a host program, where
an int has the 32 bits of a preprocessor value here.

Usage:  preproc_fuzz.py [--seeds A-B]      (B is exclusive, default 0-200)
Exit:   0 pass, 1 fail, 0 with SKIP if there is no compiler.
"""

import argparse
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CC65 = os.path.join(ROOT, "bin", "cc65")
EXPRESSIONS = 1000

TOKEN = re.compile(r'''"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\d[\w.]*|\w+|\+\+|--|->|<<=|>>=|<<|>>'''
                   r"|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|##|\S")
OPERATORS = "+ - * < > & | = ! ; ? % ^ ~".split()
SIGNS = "+-<>&|=!*%^/"


def macro_program(seed):
    r = random.Random(seed)
    functions, objects, out = {}, [], []

    def tokens(params, count, depth, in_macro=False):
        items = []
        for _ in range(count):
            x = r.random()
            if x < .25 and params:
                items.append(r.choice(params))
            elif x < .33:
                items.append(str(r.randint(0, 99)))
            elif x < .52:
                items.append(r.choice(OPERATORS))
            elif x < .6:
                items.append(r.choice(["ab", "cd", "e", '"s t"', "'c'"]))
            elif x < .8 and functions and depth:
                name = r.choice(list(functions))
                gap = "" if in_macro else r.choice(["", "", "", "\n", " /* c */ "])
                args = (gap + ",").join(tokens(params, r.randint(0, 3), depth - 1, in_macro)
                                        for _ in range(functions[name]))
                items.append(name + r.choice(["", "", " "]) + "(" + gap + args + ")")
            elif x < .87 and functions:
                items.append(r.choice(list(functions)))
            elif objects:
                items.append(r.choice(objects))
            else:
                items.append("q")
        text = ""
        for item in items:
            # Without a space only where the source has two tokens anyway
            if text and (r.random() < .45
                         or (re.match(r"[\w\"']", item) and re.search(r"[\w\"']$", text))
                         or (text[-1] in SIGNS and item[0] in SIGNS)):
                text += " "
            text += item
        return text

    for i in range(7):
        name = f"M{i}"
        if r.random() < .6:
            params = ["x", "y", "z"][:r.randint(1, 3)]
            body = tokens(params, r.randint(1, 5), 2, True)
            if r.random() < .3:
                body = "#" + r.choice(params) + " " + body
            if r.random() < .4:
                body += " " + r.choice(["x", "w", "M"]) + r.choice(["##", " ## "]) + r.choice(params)
            if r.random() < .2:
                body += f" {r.choice(params)}##{r.choice(params)}##{r.choice(['x', '1', 'k'])}"
            out.append(f"#define {name}({','.join(params)}) {body}")
            functions[name] = len(params)
        else:
            out.append(f"#define {name} {tokens([], r.randint(0, 3), 2, True)}")
            objects.append(name)
    for i in range(6):
        out.append(f"L{i}: {tokens([], r.randint(1, 4), 3)} ;" + r.choice(["", " // x", " /* y */"]))
    return "\n".join(out) + "\n"


def split_lines(text):
    """The tokens behind each L<n>:, without white space in strings"""
    result, key = {}, None
    text = "\n".join(line for line in text.split("\n") if not line.startswith("#"))
    for token in TOKEN.findall(text):
        if re.fullmatch(r"L\d", token):
            key = token
            result[key] = []
        elif key:
            result[key].append(re.sub(r"\s", "", token) if token[0] == '"' else token)
    return result


def run(args, tmp):
    return subprocess.run(args, cwd=tmp, capture_output=True, text=True, timeout=60)


def preprocess(tmp, source):
    """Return the output of cc65 -E and its messages"""
    with open(os.path.join(tmp, "t.c"), "w") as f:
        f.write(source)
    r = run([CC65, "-t", "lynx", "-E", "-o", "t.i", "t.c"], tmp)
    if r.returncode:
        return None, r.stderr.strip()[:200]
    with open(os.path.join(tmp, "t.i")) as f:
        return f.read(), None


def check_macros(tmp, cc, seed):
    """Return None, a message, or "skip" if the program is not valid"""
    source = macro_program(seed)
    with open(os.path.join(tmp, "h.c"), "w") as f:
        f.write(source)
    host = run([cc, "-E", "-P", "-std=c99", "h.c"], tmp)
    if host.returncode or host.stderr:
        return "skip"
    text, message = preprocess(tmp, source)
    if message is not None:
        return message
    want, got = split_lines(host.stdout), split_lines(text)
    for key in want:
        if want[key] != got.get(key):
            return f"{key}: got {' '.join(got.get(key, []))}, expected {' '.join(want[key])}"
    return None


def expression(r, depth):
    x = r.random()
    if depth == 0 or x < .12:
        return r.choice(["0", "1", "2", "7", "0x7fff", "0x8000", "0xffff", "65536", "2147483647",
                         "0x80000000", "0xFFFFFFFF", "5U", "40000", str(r.randint(0, 99)), "undefined"])
    if x < .25:
        return r.choice("-~!+") + " " + expression(r, depth - 1)
    a, b = expression(r, depth - 1), expression(r, depth - 1)
    if x < .33:
        return f"({a} ? {b} : {expression(r, depth - 1)})"
    if x < .45:
        return f"(({a}) {r.choice(['<<', '>>'])} {r.randint(0, 31)})"
    if x < .55:
        return f"(({a}) {r.choice('/%')} (({b}) | 1))"
    op = r.choice("+ - * & | ^ < > <= >= == != && ||".split())
    return r.choice(["(%s) %s (%s)", "(%s %s %s)"]) % (a, op, b)


def check_expressions(tmp, cc, seed):
    r = random.Random(seed)
    items = [expression(r, 4) for _ in range(EXPRESSIONS)]
    text, message = preprocess(tmp, "".join(f"#if {e}\nT{i}\n#endif\n" for i, e in enumerate(items)))
    if message is not None:
        return message
    with open(os.path.join(tmp, "e.c"), "w") as f:
        f.write("#include <stdio.h>\n#define undefined 0\nint main (void) {\n")
        f.writelines(f'if ({e}) puts ("T{i}");\n' for i, e in enumerate(items))
        f.write("return 0; }\n")
    # Newer clang versions reject "a < b >= c" even with -w.
    r = run([cc, "-w", "-Wno-error=parentheses", "-fwrapv", "-O0",
             "-o", "e.x", "e.c"], tmp)
    if r.returncode:
        return "host compiler: " + r.stderr.strip()[:200]
    want = set(run([os.path.join(tmp, "e.x")], tmp).stdout.split())
    got = set(re.findall(r"^T\d+", text, re.M))
    bad = sorted((items[int(t[1:])] for t in want ^ got), key=len)
    return f"{len(bad)} wrong, such as #if {bad[0]}" if bad else None


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", default="0-200")
    first, last = map(int, ap.parse_args(argv).seeds.split("-"))
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not os.path.exists(CC65) or not cc:
        print("preproc_fuzz: SKIP (toolchain or host compiler missing)")
        return 0
    failed = skipped = 0
    with tempfile.TemporaryDirectory() as tmp:
        for seed in range(first, last):
            why = check_macros(tmp, cc, seed)
            if why == "skip":
                skipped += 1
            elif why:
                failed += 1
                print(f"FAIL seed {seed}: {why}")
        why = check_expressions(tmp, cc, first)
        if why:
            failed += 1
            print(f"FAIL #if, seed {first}: {why}")
    print(f"preproc_fuzz: {last - first - skipped} macro programs, {EXPRESSIONS} expressions, "
          f"{skipped} skipped, {failed} failures")
    return failed != 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
