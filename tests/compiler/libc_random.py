#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.

"""
Random calls of the C library: the same source runs on sim65 and on the host.

Every program makes 200 calls whose results the C standard defines, with
random formats, strings, bases, sizes, alignments and overlaps, and prints what
they return and what they wrote. Memory from the heap is checked in the program
against patterns, since its addresses mean nothing.

Usage:  libc_random.py [--seeds A-B]    default 0-24, B exclusive
Exit:   0 pass, 1 fail, 0 with SKIP if the tools, sim65 or a host C compiler
        are missing.
"""

import argparse
import concurrent.futures
import os
import random
import re
import subprocess
import sys
import tempfile

import library_check as lib

HEAD = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
void putch (char);
#ifdef __CC65__
#define INT int
#define UNS unsigned
#define LNG long
#define ULG unsigned long
#define L "l"
#define ABS(x) abs (x)
#else
#include <errno.h>
#include <stdint.h>
#include <strings.h>
#define INT int16_t
#define UNS uint16_t
#define LNG int32_t
#define ULG uint32_t
#define L ""
#define ABS(x) ((INT) abs (x))
#define stricmp strcasecmp
#define strnicmp strncasecmp
static char* number (ULG u, char* b, int r) {
    char t[40]; int n = 0; char* p = b;
    do t[n++] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[u % r]; while (u /= r);
    while (n) *p++ = t[--n];
    *p = 0;
    return b;
}
#define ultoa(v, b, r) number (v, b, r)
#define utoa(v, b, r) number ((UNS) (v), b, r)
#endif
#ifdef __CC65__
#define H ""
#define STRTOL strtol
#define STRTOUL strtoul
#else
#define H "h"
/* strtol and strtoul of a 32 bit long */
static LNG STRTOL (const char* s, char** end, int base) {
    long long v = strtoll (s, end, base);
    return v > 2147483647 ? 2147483647 : v < -2147483647 - 1 ? -2147483647 - 1 : v;
}
static LNG STRTOUL (const char* s, char** end, int base) {
    const char* q = s; int minus; unsigned long long v;
    while (*q == ' ' || *q == '\t' || *q == '\n') ++q;
    minus = *q == '-';
    errno = 0;
    v = strtoull (s, end, base);
    if (errno == ERANGE) return -1;
    if (minus) v = -v;
    if (v > 4294967295u) return -1;
    return (LNG) (ULG) (minus ? -v : v);
}
#endif
static char a[600], b[600];
static char* e;
static INT m, n;
static LNG o, p;
static void outs (const char* s) { while (*s) putch (*s++); putch ('\n'); }
static void num (LNG v) {
    char t[12]; char* q = t + 11; ULG u = v;
    *q = 0;
    if (v < 0) u = -u;
    do *--q = '0' + (char) (u % 10); while (u /= 10);
    if (v < 0) *--q = '-';
    outs (q);
}
static int sign (int v) { return v < 0 ? -1 : v > 0; }
/* The bytes of a[0 .. size), as a checksum */
static void sum (const char* q, UNS size) {
    UNS i, h = 1;
    for (i = 0; i < size; ++i) h = (UNS) (h * 31U + (unsigned char) q[i]);
    num (h);
}
static void fill (char* q, UNS size, UNS seed) {
    UNS i;
    for (i = 0; i < size; ++i) q[i] = (char) (seed = (UNS) (seed * 5U + 77U)) & 0x7F;
}
static int vsn (char* q, size_t size, const char* f, ...) {
    va_list ap; int r;
    va_start (ap, f); r = vsnprintf (q, size, f, ap); va_end (ap);
    return r;
}
static int vsc (const char* s, const char* f, ...) {
    va_list ap; int r;
    va_start (ap, f); r = vsscanf (s, f, ap); va_end (ap);
    return r;
}
static unsigned char width;             /* Element size of qsort and bsearch */
static int compare (const void* x, const void* y) { return memcmp (x, y, width); }
static void sorted (UNS count) {
    UNS i;
    qsort (a, count, width, compare);
    sum (a, count * width);
    for (i = 0; i < count; ++i) {
        e = bsearch (a + i * width, a, count, width, compare);
        if (e == 0 || memcmp (e, a + i * width, width) || (e - a) % width) num (i);
    }
}
/* Random heap calls: blocks keep their contents and never overlap */
static void heap (UNS seed) {
    static char* block[8];
    static UNS size[8];
    UNS i, k, s, bad = 0;
    char* q;
    for (i = 0; i < 150; ++i) {
        seed = (UNS) (seed * 25173U + 13849U);
        k = (seed >> 5) & 7;
        s = 1 + (seed >> 8) % 200;
        if (block[k] == 0) {
            if (seed & 0x10) {
                q = calloc (s, 2);
                s *= 2;
                for (n = 0; n < (INT) s; ++n) bad += q[n] != 0;
            } else {
                q = malloc (s);
            }
        } else {
            for (n = 0; n < (INT) size[k]; ++n) bad += block[k][n] != (char) (n + k);
            if (seed & 0x8000U) {
                q = realloc (block[k], s);
                for (n = 0; n < (INT) (s < size[k] ? s : size[k]); ++n) {
                    bad += q[n] != (char) (n + k);
                }
            } else {
                free (block[k]);
                q = 0;
            }
        }
        if ((block[k] = q) != 0) {
            for (n = 0; n < (INT) s; ++n) q[n] = (char) (n + k);
        }
        size[k] = s;
    }
    for (k = 0; k < 8; ++k) { free (block[k]); block[k] = 0; }
    num (bad);
}
"""

EDGE = [0, 1, 2, 7, 9, 10, 15, 16, 99, 100, 127, 128, 255, 256, 9999, 10000, 32767]
LONG_EDGE = EDGE + [32768, 65535, 65536, 99999, 1000000, 2 ** 31 - 1]


class Program:
    def __init__(self, seed):
        self.rng = random.Random(seed)
        self.lines = []
        kinds = [getattr(self, n) for n in dir(self) if n.startswith("call_")]
        while len(self.lines) < 200:
            # The number names the call in the output
            self.lines.append(f'outs ("@{len(self.lines)}"); ' + self.rng.choice(kinds)())

    def source(self):
        parts = [self.lines[i:i + 20] for i in range(0, len(self.lines), 20)]
        return (HEAD + "".join(f"static void part{i} (void) {{\n    " + "\n    ".join(part)
                               + "\n}\n" for i, part in enumerate(parts))
                + "int run (void) { " + " ".join(f"part{i} ();" for i in range(len(parts)))
                + " return 0; }\n")

    def int(self):
        r = self.rng
        v = r.choice(EDGE) if r.random() < .5 else r.getrandbits(r.randint(1, 15))
        return -v if r.random() < .4 else v

    def long(self):
        r = self.rng
        v = r.choice(LONG_EDGE) if r.random() < .5 else r.getrandbits(r.randint(1, 31))
        return -v if r.random() < .4 else v

    def text(self, limit=12, chars="abcAB zZ09._"):
        return "".join(self.rng.choice(chars) for _ in range(self.rng.randint(0, limit)))

    def format(self):
        """Returns a format string and its arguments."""
        r, text, args = self.rng, "", []
        for _ in range(r.randint(1, 4)):
            text += self.text(4).replace("%", "") + "%"
            conv = r.choice("dduxXocs%")
            if conv == "%":
                text += "%"
                continue
            flags = {"d": "-+ 0", "u": "-0", "c": "-", "s": "-"}.get(conv, "-0#")
            text += "".join(f for f in flags if r.random() < .3)
            size = r.choice(("", "", str(r.randint(1, 24)), "*"))
            if size == "*":
                args.append(str(r.randint(-15, 15)))
            text += size
            # A precision has no effect on numbers, see doc/funcref.html
            if conv == "s" and r.random() < .4:
                size = r.choice((".", "." + str(r.randint(0, 14)), ".*"))
                if size == ".*":
                    args.append(str(r.randint(-3, 14)))
                text += size
            if conv == "c":
                args.append(f"'{r.choice('xyz')}'")
            elif conv == "s":
                args.append(f'"{self.text()}"')
            elif r.random() < .4:
                text += '" L "'
                args.append(f"({'LNG' if conv == 'd' else 'ULG'}) {self.long()}L")
            else:
                args.append(f"({'INT' if conv == 'd' else 'UNS'}) {self.int()}")
            text += conv
        return f'"{text}"', "".join(", " + a for a in args)

    def call_printf(self):
        fmt, args = self.format()
        r = self.rng.random()
        if r < .4:
            call = f"sprintf (b, {fmt}{args})"
        else:
            size = self.rng.choice((0, 1, 2, 5, 10, 20, 200))
            call = f"{'vsn' if r < .7 else 'snprintf'} (b, {size}, {fmt}{args})"
        return f"b[0] = 0; num ({call}); outs (b);"

    def digits(self, base):
        r = self.rng
        digit = "0123456789abcdefghijklmnopqrstuvwxyz"
        text = "".join(r.choice(digit[:base]) for _ in range(r.choice((0, 1, 3, 5, 9, 12, 36))))
        return text.upper() if r.random() < .3 else text

    def call_strtol(self):
        r = self.rng
        base = r.choice((0, 0, 10, 16, 8, 2, 36, r.randint(2, 36)))
        prefix = r.choice(("", "", "0", "0x", "0X")) if base in (0, 16) else r.choice(("", "0"))
        sign = r.choice(("", "", "-", "+", "- ", "+-"))
        # A lone 0x is left out: the C standard parses the 0, some libraries don't
        body = self.digits(base or 10) or "1"
        text = (r.choice(("", " ", "\\t\\n ")) + sign + prefix + body
                + r.choice(("", " ", "z", "!", "8", "g")))
        func = r.choice(("strtol", "strtoul"))
        return (f'strcpy (a, "{text}"); o = {func.upper()} (a, &e, {base}); num (o); '
                "num (e - a);")

    def call_atoi(self):
        return f'num (atoi (" {self.int()}{self.text(3, "x .")}"));'

    def call_atol(self):
        return f'num (atol ("{self.long()}{self.text(3, "x .")}"));'

    def call_radix(self):
        base = self.rng.randint(2, 16)
        if self.rng.random() < .5:
            return f"outs (ultoa ((ULG) {self.long()}L, b, {base}));"
        return f"outs (utoa ((UNS) {self.int()}, b, {base}));"

    def call_abs(self):
        return f"num (ABS ({self.int()}));"

    def call_div(self):
        x, y = self.int(), self.int() or 3
        return f"{{ div_t d; d = div ((INT) {x}, (INT) {y}); num (d.quot); num (d.rem); }}"

    def call_scanf(self):
        r, text, fmt, args, shows = self.rng, "", "", [], []
        names = iter(("&m", "&n"))
        longs = iter(("&o", "&p"))
        strings = iter(("a", "b"))
        for _ in range(r.randint(1, 4)):
            kind = r.choice("dduxxills[c%")
            text += r.choice((" ", "  ", "\\n"))
            fmt += " " if kind in "[c" or r.random() < .5 else ""
            if kind in "duxi":
                name = next(names, None)
                if name is None:
                    break
                value = abs(self.int()) if kind != "d" else self.int()
                width = r.choice(("", "", "2", "3"))
                text += r.choice(("", "", "+")) if value >= 0 else ""
                # Libraries don't agree on a number that ends after 0x
                if kind == "x" and not width and r.random() < .4:
                    text += "0x"
                text += format(value, "x" if kind == "x" else "d")
                fmt += f"%{width}{kind}" if r.random() < .8 else f"%*{kind}"
                if "*" not in fmt[-3:]:
                    args.append("(H " + name + ")")
                shows.append(f"num ({name[1]});")
            elif kind == "l":
                name = next(longs, None)
                if name is None:
                    break
                text += str(self.long())
                fmt += '%" L "d'
                args.append(name)
                shows.append(f"num ({name[1]});")
            elif kind in "s[":
                name = next(strings, None)
                if name is None:
                    break
                text += self.text(8, "abcxyz") or "a"
                fmt += r.choice(("%s", "%3s") if kind == "s"
                                else ("%[a-c]", "%[^x]", "%5[a-z]", "%[abc]", "%[]a-z]"))
                args.append(name)
                shows.append(f"outs ({name});")
            elif kind == "c":
                name = next(strings, None)
                if name is None:
                    break
                text += "Q"
                fmt += "%c"
                args.append(name)
                shows.append(f"num ({name}[0]);")
            else:
                text += r.choice("%!")
                fmt += "%%"
        text += r.choice(("", " ", "9", "x"))
        # Nor on the end of the input after a suppressed conversion
        if r.random() < .15 and "*" not in fmt:
            text = text[:r.randrange(len(text) + 1)].rstrip("\\")
        if text.endswith("0x"):
            text = text[:-1]
        fmt = fmt.replace("%d", '%" H "d').replace("%u", '%" H "u').replace("%x", '%" H "x').replace("%i", '%" H "i')
        for w in "23":
            for c in "duxi":
                fmt = fmt.replace(f"%{w}{c}", f'%{w}" H "{c}')
        func = r.choice(("sscanf", "vsc"))
        args = "".join(", " + a.replace("(H ", "(void*) (") for a in args)
        return (f"m = n = 1; o = p = 1; memset (a, 0, 20); memset (b, 0, 20); "
                f'num ({func} ("{text}", "{fmt}"{args})); ' + " ".join(shows))

    def call_memory(self):
        r = self.rng
        size = r.choice((0, 1, 2, 5, 127, 128, 129, 255, 256, 257, r.randrange(300)))
        x, y = r.randrange(280), r.randrange(280)
        if r.random() < .4:
            y = max(0, min(280, x + r.randint(-6, 6)))
        # The compiler inlines some calls with a constant size
        text = r.choice((str(size) if size else "n", "n"))
        call = r.choice((f"memmove (a + {y}, a + {x}, {text})",
                         f"memcpy (b + {y}, a + {x}, {text})",
                         f"memset (a + {x}, {r.randint(0, 300)}, {text})",
                         f"memset (a + {x}, 0, {text})"))
        return (f"fill (a, 600, {r.randrange(1000)}); n = {size}; e = {call}; "
                f"num (e - {call.split('(')[1][0]}); sum (a, 600); sum (b, 600);")

    def call_compare(self):
        r = self.rng
        size = r.choice((0, 1, 3, 200, 256, 257, 300))
        x, y, at = r.randrange(200), r.randrange(200), r.randrange(300)
        change = f"b[{y + at}] ^= {r.choice((1, 64, 128))};" if r.random() < .7 else ""
        find = r.randrange(128)
        return (f"fill (a, 600, {r.randrange(1000)}); memcpy (b + {y}, a + {x}, 300); {change} "
                f"num (sign (memcmp (a + {x}, b + {y}, {size}))); "
                f"e = memchr (a + {x}, {find}, {size}); num (e ? e - a : -1);")

    def call_string(self):
        r = self.rng
        chars = r.choice(("ab", "abAB", "abcdeXYZ"))
        s, t = self.text(9, chars), self.text(4, chars)
        x, y = r.randrange(300), r.randrange(300)
        size = r.randrange(12)
        pair = f"a + {x}, b + {y}"
        call = r.choice((
            f"num (sign (strcmp ({pair})));", f"num (sign (strncmp ({pair}, {size})));",
            f"num (sign (stricmp ({pair})));", f"num (sign (strnicmp ({pair}, {size})));",
            f"num (sign (strcoll ({pair})));", f"num (strspn ({pair}));",
            f"num (strcspn ({pair}));", f"e = strstr ({pair}); num (e ? e - a : -1);",
            f"e = strpbrk ({pair}); num (e ? e - a : -1);",
            f"e = strchr (a + {x}, '{r.choice(chars)}'); num (e ? e - a : -1);",
            f"e = strrchr (a + {x}, '{r.choice(chars)}'); num (e ? e - a : -1);",
            f"num (strcat ({pair}) - a); outs (a + {x});",
            f"num (strncat ({pair}, {size}) - a); outs (a + {x});",
            f"memset (a, 'x', 400); num (strncpy ({pair}, {size}) - a); sum (a, 400);",
            f"memset (a, 'x', 400); num (strxfrm (a + {x}, b + {y}, 20)); outs (a + {x});",
            f"e = strdup (a + {x}); outs (e); free (e);",
            f"for (e = strtok ({pair}); e; e = strtok (0, b + {y})) outs (e); sum (a, 320);",
        ))
        return (f'memset (a, 0, 400); strcpy (a + {x}, "{s}"); strcpy (b + {y}, "{t}"); ' + call)

    def call_sort(self):
        r = self.rng
        width = r.choice((1, 2, 3, 7, 16))
        count = r.randrange(0, min(60, 590 // width))
        return (f"fill (a, 600, {r.randrange(1000)}); width = {width}; "
                f"sorted ({count});")

    def call_heap(self):
        if self.rng.random() < .85:
            return self.call_string()
        return f"heap ({self.rng.randrange(1, 60000)});"


def check(seed):
    """Return the calls of a program that behave in another way than here."""
    program = Program(seed)
    flags = lib.LEVELS[seed % len(lib.LEVELS)]
    with tempfile.TemporaryDirectory() as tmp:
        lib.make_config(tmp)
        src = os.path.join(tmp, "calls.c")
        with open(src, "w") as f:
            f.write(program.source())
        try:
            want = lib.run_host(tmp, src)
            got = lib.run_sim(tmp, flags, [src], 300000000)
        except subprocess.CalledProcessError as error:
            return [str(error)]
    want, got = (re.split(r"^@\d+\n", text, flags=re.M)[1:] for text in (want, got))
    bad = [f"{line}\n    host {w!r}\n    sim65 {g!r}"
           for line, w, g in zip(program.lines, want, got) if w != g]
    if len(want) != len(got) and not bad:
        bad = [f"{len(got)} calls instead of {len(want)}"]
    return bad


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seeds", default="0-24")
    args = parser.parse_args()
    if lib.missing() or lib.host_compiler() is None:
        print("libc_random: SKIP (toolchain, sim65 or host C compiler missing)")
        return 0
    first, last = map(int, args.seeds.split("-"))
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for seed, bad in zip(range(first, last), pool.map(check, range(first, last))):
            if bad:
                failed += 1
                print(f"FAIL seed {seed} {' '.join(lib.LEVELS[seed % len(lib.LEVELS)])}: "
                      + "".join("\n  " + text[:600] for text in bad[:3]))
    print(f"libc_random: {last - first} programs, " + (f"{failed} FAILED" if failed else "OK"))
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
