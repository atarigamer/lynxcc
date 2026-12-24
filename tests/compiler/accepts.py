#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Source that lynxcc must accept, and mistakes that it must report.

Assembler sources are assembled and linked, and the bytes are compared. cc65
sources that should fail must give the expected message, and not more than that,
without a crash. Accepted C is executed in the corpus instead
(corpus/forward_arrays.c, corpus/struct_return.c). abccc and abcrom must report input that does not fit. The upstream fixes are listed
in tests/compiler/upstream/FIXES.md.

Usage:  accepts.py
Exit:   0 pass, 1 fail, 0 with SKIP if the tools are not built.
"""

import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CC65, CA65, LD65 = (os.path.join(ROOT, "bin", n) for n in ("cc65", "ca65", "ld65"))

CFG = """
MEMORY { M: file = %O, start = $1234, size = $8000; }
SEGMENTS { CODE: load = M, type = ro; }
"""

# The second module
SYMS = ".export sym, zp\nsym = $5678\nzp = $42\n"
IMP = ".import sym\n"

# (name, source, bytes)
ASM = [
    # An AND with a byte constant fits into a byte (cc65 f64bf76ae, a0280d491)
    ("high byte and mask", IMP + "lda #(sym >> 8) & $ff", "a9 56"),
    ("low byte and mask", IMP + "lda #sym & $ff", "a9 78"),
    ("mask on the left", IMP + "lda #$ff & (sym >> 8)", "a9 56"),
    ("small mask", IMP + "ldx #(sym >> 4) & $0f\nldy #sym & 1", "a2 07 a0 00"),
    ("nested masks", IMP + "lda #((sym & $ff00) >> 8) & $f0", "a9 50"),
    ("mask in .byte", IMP + ".byte sym & $ff, (sym >> 8) & $7f", "78 56"),
    ("mask in an address", IMP + "lda sym & $fff0", "ad 70 56"),
    ("word mask of a word", IMP + ".word sym & $0ff0", "70 06"),
    ("masked local label", "l: lda #(l >> 8) & $ff\n.byte l & $ff", "a9 12 34"),
    ("label defined later", "lda #(l >> 8) & $ff\nldx #l & $ff\nl:", "a9 12 a2 38"),
    ("two symbols", IMP + ".import zp\n.word sym & zp", "40 00"),
    ("zero page symbol", ".importzp zp\nlda zp & $0f", "a5 02"),
    ("or stays a word", IMP + ".word sym | 1", "79 56"),
    # .not inside an expression (cc65 c4cd57533)
    (".not after .and", ".if 1 .and .not 0\n.byte 1\n.endif", "01"),
    (".not after &&", ".if 1 && !0\n.byte 1\n.else\n.byte 2\n.endif", "01"),
    (".not after .or", ".if 0 .or .not 1\n.byte 1\n.else\n.byte 2\n.endif", "02"),
    (".not in front", ".if .not 0\n.byte 1\n.endif", "01"),
    (".not of a compare", ".byte .not 1 = 2, .not 1 = 1", "01 00"),
    (".not of a group", ".byte .not (1 .and 0), 1 + (.not 0)", "01 02"),
    ("double .not", ".byte .not .not 5", "01"),
    (".not of a symbol", IMP + ".byte .not sym, .not (.not sym)", "00 01"),
    (".not .defined", "v = 1\n.if .defined (v) && .not .defined (w)\n.byte 1\n.endif", "01"),
    # Macros: the name is skipped at another place now (cc65 b6ffa4af6)
    ("macro without arguments", ".macro m\n.byte 1\n.endmacro\nm\nm", "01 01"),
    ("macro with arguments", ".macro m p1, p2\n.byte p2, p1\n.endmacro\nm 1, 2\nm {3}, 4", "02 01 04 03"),
    ("empty argument", ".macro m p1, p2\n.ifblank p1\n.byte p2\n.endif\n.endmacro\nm , 2", "02"),
    ("nested macros", ".macro i p1\n.byte p1\n.endmacro\n.macro o p1\ni p1\ni p1+1\n.endmacro\no 1", "01 02"),
    ("recursion with an end", ".macro m n\n.if n > 0\n.byte n\nm n-1\n.endif\n.endmacro\nm 3", "03 02 01"),
    (".define", ".define d 7\n.define e(p1, p2) p1 + p2\n.byte d, e(1, 2), d", "07 03 07"),
    # A string argument was read behind its end
    (".sprintf %s", '.byte .sprintf ("%s-%s", .concat ("a", "b"), "y")', "61 62 2d 79"),
    (".sprintf %s width", '.byte .sprintf ("%4s%-3s.", .concat ("a", "b"), "c")', "20 20 61 62 63 20 20 2e"),
]

# (name, source, message, highest number of lines printed)
ASM_ERRORS = [
    ("recursive macro in .struct",
     ".macro m\n.struct x\nm\n.endstruct\n.endmacro\nm", "Too many nested macro", 5000),
    ("macro used in itself", ".macro m\nm\n.endmacro\nm", "Too many nested macro", 5000),
    ("byte out of range", "lda #$1234 & $fff", "Range error", 5),
    ("word in a byte", IMP + "lda #sym & $fff", "Range error", 5),
]

STRUCT = "struct S { int a, b; } s;\n"
T3 = "struct T { char a, b, c; } t;\n"
RET = "Cannot return a struct or union of %d bytes by value"

# (name, source, message or None if it is accepted, number of errors)
C = [
    ("struct definition, 4 bytes", STRUCT + "struct S g (void) { return s; }", RET % 4, 1),
    ("struct definition, 3 bytes", T3 + "struct T g (void) { return t; }", RET % 3, 1),
    ("struct call, member", T3 + "struct T g (void);\nint f (void) { return g ().b; }", RET % 3, 1),
    ("struct call, assigned", T3 + "struct T g (void);\nvoid f (void) { t = g (); }", RET % 3, 1),
    ("struct call, ignored", T3 + "struct T g (void);\nvoid f (void) { g (); }", RET % 3, 1),
    ("struct call, pointer", T3 + "struct T (*p) (void);\nint f (void) { return p ().a; }", RET % 3, 1),
    ("struct call, large", "struct T { char c[300]; };\nstruct T g (void);\nchar f (void) { return g ().c[5]; }", RET % 300, 1),
    ("union definition", "union U { long l; char c; } u;\nunion U g (void) { return u; }", RET % 4, 1),
    ("array in a returned struct", "struct T { char c[2]; };\nstruct T g (void);\nchar f (void) { return g ().c[1]; }",
     "Cannot use an array in a struct returned by value", None),
    ("struct declaration only", T3 + "struct T g (void);\nint f (void) { return t.a; }", None, 0),
    ("struct pointer return", STRUCT + "struct S* g (void) { return &s; }\nint f (void) { return g ()->b; }", None, 0),
    ("struct definition, 2 bytes", "struct T { char a, b; } t;\nstruct T g (void) { return t; }", None, 0),
    ("struct call, 4 bytes", STRUCT + "struct S g (void);\nint f (void) { s = g (); g (); return g ().a; }", None, 0),
    ("member of div()", "#include <stdlib.h>\nint f (int a, int b) { return div (a, b).quot + div (a, b).rem; }", None, 0),
    # Letters in a number are no identifiers
    ("macro named like part of a number",
     "#define L z\n#define x12 5\n#define e 1\n#if 0x12 != 18 || 5L != 5\n#error\n#endif\n"
     "long a = 5L;\nextern char b[18], b[0x12];\nint c = 0x1e;", None, 0),
    ("macro argument named like part of a number",
     "#define M(L, x1) (5L + 0x1 + L + x1)\nextern char a[9], a[M (1, 2)];", None, 0),
    ("numbers and ##", "#define H(n) 0x##n##L\n#define P(a, b) a##b\n"
     "extern char a[61], a[H (12) + P (1, 2L) + P (0x, 1f)];", None, 0),
    # Expressions in #if
    ("sizeof and cast in #if", "#if sizeof (int) != 2 || (unsigned char) -1 != 255\n#error\n#endif", None, 0),
    ("no evaluation in a skipped part",
     "#if 0\n#if 1 / 0\n#elif )\n#endif\n#elif 1\n#elif 1 / 0\n#error\n#endif", None, 0),
    ("#if without expression", "#if\n#endif\nint a;", "Preprocessor expression expected", 1),
    ("#if with an operand missing", "#if 1 +\n#endif\nint a;", "Preprocessor expression expected", 1),
    ("#if with an unknown function", "#if F (1)\n#endif\nint a;", "Unexpected text in a preprocessor expression", 1),
    ("#if with a division by zero", "#if 1 / 0\n#endif\nint a;", "Division by zero", 1),
    ("#if with a paren missing", "#if (1\n#endif\nint a;", "')' expected", 1),
    # Macros
    ("different redefinition", "#define F 1\n#define F 2\n#undef F\n#ifdef F\n#error\n#endif",
     "Macro redefinition is not identical", 1),
    ("name of a function like macro at the end of a line",
     "#define F(x) x\nint F\n#define G 1\n;\nint a = G;", None, 0),
    # Anonymous members
    ("too many values for an anonymous struct", "struct { struct { int a, b; }; int c; } s = { 1, 2, 3, 4 };",
     "Too many initializers", 1),
    ("name used twice", "struct { int a; struct { int a:3; }; } s;", "Multiple definition for 'a'", 1),
]


def run(args, tmp):
    r = subprocess.run(args, cwd=tmp, capture_output=True, timeout=60,
                       env=dict(os.environ, CC65_HOME=ROOT))
    return r.returncode, (r.stdout + r.stderr).decode("latin1")


def put(tmp, name, text):
    with open(os.path.join(tmp, name), "w") as f:
        f.write(text + "\n")


def check_asm(tmp, source, expected):
    put(tmp, "t.s", source)
    for args in ([CA65, "-o", "t.o", "t.s"],
                 [LD65, "-C", "t.cfg", "-o", "t.bin", "t.o", "syms.o"]):
        code, out = run(args, tmp)
        if code:
            return out.strip()[:200]
    with open(os.path.join(tmp, "t.bin"), "rb") as f:
        got = f.read().hex(" ")
    return None if got == expected else f"got {got}, expected {expected}"


def check_error(tmp, args, message, errors=None, lines=None):
    """message is None if the source must be accepted"""
    code, out = run(args, tmp)
    if message is None:
        return out.strip()[:200] if code else None
    if code != 1 or message not in out:
        return f"exit code {code}, no error '{message}': {out.strip()[:200]}"
    if "Check failed" in out or "Internal" in out:
        return "the compiler crashed"
    if errors is not None and out.count("Error:") != errors:
        return f"{out.count('Error:')} errors instead of {errors}: {out.strip()[:300]}"
    if lines is not None and out.count("\n") > lines:
        return f"{out.count(chr(10))} lines of messages"
    return None


def check_branches(tmp, level):
    """A conversion in a nested ?: jumps to its end, which can be far away."""
    put(tmp, "t.c", """
signed char a, b, c; int i, j, k, r;
int f (int x) { return x; }
void g (void) {
    r = i ? (signed char) (j ? (signed char) f (1) : (signed char) (
        f (i*3+j/5+k%7) + f (j*5+k/3+i%9) + f (k*7+i/9+j%5) + f (k*i+j*3+i/5) + f (j*k*i*5))) + 1 : 2;
    r += (a ? b : (c = (signed char) (
        f (i*3+j/5+k%7) + f (j*5+k/3+i%9) + f (k*7+i/9+j%5) + f (k*i+j*3) + f (i-j*k))));
}
""")
    for args in ([CC65, "-t", "lynx", *level, "-o", "t.s", "t.c"], [CA65, "-t", "lynx", "-o", "t.o", "t.s"]):
        code, out = run(args, tmp)
        if code:
            return out.strip()[:200]
    return None


def check_charmap(tmp):
    """#pragma charmap changes only what follows, and no asm statement."""
    put(tmp, "t.c", """
#pragma charmap (0x61, 0x42)
const char* f (void) { return "1a"; }
const char g[] = "2a";
#pragma charmap (0x61, 0x61)
const char* h (void) { return "3a"; }
#pragma charmap (0x61, 0x43)
char k (void) { asm ("lda #$1a"); return 'a'; }
const char* l (void) { return "4a"; }
#pragma charmap (0x61, 0x44)
""")
    code, out = run([CC65, "-t", "lynx", "-o", "t.s", "t.c"], tmp)
    if code:
        return out.strip()[:200]
    with open(os.path.join(tmp, "t.s")) as f:
        text = f.read().lower()
    want = ("$31,$42,$00", "$32,$42,$00", "$33,$61,$00", "$34,$43,$00", "lda     #$1a", "lda     #$43")
    return ", ".join("no " + w for w in want if w not in text) or None


def check_sprintf(tmp):
    """Compare .sprintf with the % operator of Python for many formats."""
    lines, expected = [], []
    for flags in ("", "-", "0", "+", " ", "#", "-+", "+0", "-0", "#0", "-#", "+ ", "0 "):
        for size in ("", "1", "7", ".0", ".2", "7.3", "2.5"):
            for conv, values in (("d", (0, 42, -7)), ("u", (0, 9)), ("x", (0, 255)),
                                 ("X", (0, 171)), ("o", (0, 8)), ("s", ("", "abcd")), ("c", (65,))):
                if (conv in "sc" and set(flags) - {"-"}) or (conv == "c" and "." in size):
                    continue        # Undefined in C
                for value in values:
                    text = f"%{flags}{size}{conv}"
                    if conv in "uxXo" or "." in size and (value == 0 or "0" in flags):
                        # Where Python and C differ: a sign for unsigned values,
                        # 0o, 0x for zero, no digits, 0 flag with a precision
                        plain = flags.replace("+", "").replace(" ", "") if conv in "uxXo" else flags
                        if "." in size:
                            plain = plain.replace("0", "")
                        if "#" in plain and (conv == "o" or value == 0):
                            continue
                        if ".0" in size and value == 0:
                            continue
                        want = f"%{plain}{size}{conv}" % value
                    else:
                        want = text % value
                    arg = f'"{value}"' if conv == "s" else value
                    lines.append(f'.byte .sprintf ("{text}", {arg}), 10')
                    expected.append(want)
    put(tmp, "t.s", "\n".join(lines))
    for args in ([CA65, "-o", "t.o", "t.s"], [LD65, "-C", "t.cfg", "-o", "t.bin", "t.o"]):
        code, out = run(args, tmp)
        if code:
            return out.strip()[:200]
    with open(os.path.join(tmp, "t.bin"), "rb") as f:
        got = f.read().decode().split("\n")
    bad = [f"{line}: {g!r}, not {want!r}" for line, g, want in zip(lines, got, expected) if g != want]
    return "; ".join(bad[:5]) or None


def main():
    if not all(map(os.path.exists, (CC65, CA65, LD65))):
        print("accepts: SKIP (toolchain not built)")
        return 0
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        put(tmp, "t.cfg", CFG)
        put(tmp, "syms.s", SYMS)
        subprocess.run([CA65, "-o", "syms.o", "syms.s"], cwd=tmp, check=True)
        for name, source, expected in ASM:
            results.append((name, check_asm(tmp, source, expected)))
        results.append((".sprintf formats", check_sprintf(tmp)))
        for level in ([], ["-O"], ["-Oirs"]):
            results.append(("far branches " + " ".join(level), check_branches(tmp, level)))
        results.append(("#pragma charmap", check_charmap(tmp)))
        for name, source, message, lines in ASM_ERRORS:
            put(tmp, "t.s", source)
            results.append((name, check_error(tmp, [CA65, "-o", "t.o", "t.s"],
                                              message, lines=lines)))
        for name, source, message, errors in C:
            put(tmp, "t.c", source)
            for level in ([], ["-Ors"]):
                results.append((name, check_error(tmp, [CC65, *level, "-I", os.path.join(ROOT, "include"), "-o", "t.out", "t.c"],
                                                  message, errors=errors)))
        # abccc and abcrom report what they would have cut off
        abccc, abcrom = (os.path.join(ROOT, "bin", n) for n in ("abccc", "abcrom"))
        put(tmp, "count.abc", "|:256 C D :|")
        put(tmp, "long.abc", "C4 " * 6000)
        put(tmp, "good.abc", "|:255 C D :|" + " " * (16383 - 13))
        for name, args, message in (
                ("repeat count", [abccc, "count.abc"], "repeat count 256 is out of range"),
                ("long input", [abccc, "long.abc"], "long.abc is too large"),
                ("5 channels", [abcrom, "-o", "t.lnx", "--channels", "0:a,1:a,2:a,3:a,0:a"],
                 "at most 4 streams")):
            results.append((name, check_error(tmp, args, message)))
        code, out = run([abccc, "--validate", "good.abc"], tmp)
        results.append(("largest input", out if code else None))
    failed = [(name, why) for name, why in results if why]
    for name, why in failed:
        print(f"FAIL {name}: {why}")
    print(f"accepts: {len(results)} checks, {len(failed)} failures")
    return failed != []


if __name__ == "__main__":
    sys.exit(main())
