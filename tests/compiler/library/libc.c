/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/* C library calls with results that library_check.py compares with those of
** the host C library: the same source is built for sim65 and for the host. Only
** calls whose result the standard defines are made (plus itoa and friends, which
** the host build defines itself).
*/

void putch (char);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <setjmp.h>
#ifndef __CC65__
#include <stdint.h>
#define INT int16_t
#define UNS uint16_t
#define LNG int32_t
#define ULG uint32_t
#define LF(x) x
static char* itoa16 (int v, char* b, int r) {
    char t[40];
    int n = 0;
    char* p = b;
    unsigned u = (uint16_t)v;
    if (r == 10 && v < 0) {
        *p++ = '-';
        u = (uint16_t)-v;
    }
    do {
        t[n++] = "0123456789ABCDEF"[u % r];
        u /= r;
    } while (u);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return b;
}
static char* ltoa32 (int32_t v, char* b, int r) {
    char t[40];
    int n = 0;
    char* p = b;
    uint32_t u = v;
    if (r == 10 && v < 0) {
        *p++ = '-';
        u = -(uint32_t)v;
    }
    do {
        t[n++] = "0123456789ABCDEF"[u % r];
        u /= r;
    } while (u);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return b;
}
#define itoa itoa16
#define ltoa ltoa32
#define stricmp strcasecmp
#define strnicmp strncasecmp
#include <strings.h>
#define atol(x) ((int32_t)atol (x))
#else
#include <cc65.h>
#define INT int
#define UNS unsigned
#define LNG long
#define ULG unsigned long
#endif
static char b[700], c[700];
void outs (const char* s) {
    while (*s)
        putch (*s++);
}
static void ln (const char* s) {
    outs (s);
    outs ("\n");
}
static int sg (int x) {
    return x < 0 ? -1 : x > 0;
}
static void pn (LNG v) {
    char t[16];
    ltoa (v, t, 10);
    ln (t);
}
static const INT iv[] = {0,    1,     -1,    10,     -10,        255,   256, -256,
                         1000, -1000, 32767, -32767, -32767 - 1, 12345, 7,   -7};
static const LNG lv[] = {0,          1,          -1,          65535L,
                         65536L,     -65536L,    2147483647L, -2147483647L - 1,
                         123456789L, -987654321L};
static int ci (const void* a, const void* b) {
    INT x = *(const INT*)a, y = *(const INT*)b;
    return x < y ? -1 : x > y;
}
static jmp_buf jb;
struct pair { char name; INT key; INT value; };
static const struct pair pairs[] = { { 'a', 0, 10 }, { 'b', 2, 20 }, { 'c', 3, 30 } };
static int cp (const void* key, const void* member) {
    return *(const INT*)key - ((const struct pair*)member)->key;
}
static INT srt[60];
/* malloc and realloc with sizes close to 64 KB. The result is only defined for
** a 16-bit size_t, so the host prints what must come out.
*/
static void heap (void) {
#ifdef __CC65__
    static const unsigned sizes[] = {
        65535U, 65534U, 65533U, 65532U, 65531U, 65530U, 65500U, 65280U,
        65279U, 65000U, 60000U
    };
    unsigned char i, k, ok;
    unsigned char* p;
    unsigned char* q;
    unsigned char* top;

    p = malloc (20);
    for (k = 0; k < 20; ++k)
        p[k] = k + 1;
    for (i = 0; i < sizeof (sizes) / sizeof (sizes[0]); ++i) {
        pn (malloc (sizes[i]) == 0);
        /* p is the last block on the heap */
        pn (realloc (p, sizes[i]) == 0);
        /* And now it is not */
        q = malloc (10);
        memset (q, 0xEE, 10);
        pn (realloc (p, sizes[i]) == 0);
        for (ok = 1, k = 0; k < 20; ++k)
            if (p[k] != k + 1)
                ok = 0;
        for (k = 0; k < 10; ++k)
            if (q[k] != 0xEE)
                ok = 0;
        free (q);
        pn (ok);
    }

    /* The heap still works: grow and shrink at the top and below it */
    p = realloc (p, 300);
    for (ok = 1, k = 0; k < 20; ++k)
        if (p[k] != k + 1)
            ok = 0;
    memset (p, 0x55, 300);
    top = malloc (8);
    memset (top, 0x66, 8);
    p = realloc (p, 400);
    pn (ok && p[0] == 0x55 && p[299] == 0x55 && top[0] == 0x66 && top[7] == 0x66);
    p = realloc (p, 5);
    pn (p[4] == 0x55 && top[0] == 0x66);
    pn (realloc (top, 0) == 0);
    free (p);
#else
    int i;
    for (i = 0; i < 11 * 4 + 3; ++i)
        pn (1);
#endif
}

/* Functions that the host doesn't have: it prints what they should give */
#ifdef __CC65__
#include <inttypes.h>
#define NUM(call, want) pn (call)
#define STR(call, want) ln (call)
#else
#define NUM(call, want) pn (want)
#define STR(call, want) ln (want)
#endif
static void special (void) {
    static char s[600], t[20];
    static UNS k;
    static UNS bad;
    static INT first;
    (void) t;
    for (k = 0; k < 600; ++k)
        s[k] = (char) (k % 251);
#ifdef __CC65__
    _swap (s, s + 300, 257);
#endif
    NUM (s[0], 300 % 251);
    NUM (s[256], 556 % 251);
    NUM (s[257], 257 % 251);
    NUM (s[300], 0);
    NUM (s[556], 256 % 251);
    NUM (s[557], 557 % 251);
#ifdef __CC65__
    bzero (s + 1, 256);
    _bzero (s + 300, 3);
#endif
    NUM (s[0], 300 % 251);
    NUM (s[1], 0);
    NUM (s[256], 0);
    NUM (s[257], 257 % 251);
    NUM (s[302], 0);
    NUM (s[303], 3);
    strcpy (s, "Az[@`{09\x80");
    STR (strlower (s), "az[@`{09\x80");
    STR (strupper (s), "AZ[@`{09\x80");
    STR (strlwr (s), "az[@`{09\x80");
    STR (strupr (s), "AZ[@`{09\x80");
    NUM (isascii (0x7F) != 0, 1);
    NUM (isascii (0x80) != 0, 0);
    NUM (isascii (0x141) != 0, 0);
    NUM (toascii ('A'), 0x41);
    NUM (imaxabs (-70000L) == 70000L, 1);
    NUM (strtoimax ("-70000x", 0, 10) == -70000L, 1);
    NUM (strtoumax ("0xFFFFFFFF", 0, 0) == 0xFFFFFFFFUL, 1);
    strcpy (s, "  one \"two  three\" \"\" four\"five");
    STR (strqtok (s, " "), "one");
    STR (strqtok (0, " "), "two  three");
    STR (strqtok (0, " "), "");
    STR (strqtok (0, " "), "four");
    STR (strqtok (0, " "), "five");
    NUM (strqtok (0, " ") == 0, 1);
    /* The same seed gives the same numbers, all from 0 to RAND_MAX */
    srand (4711);
    first = rand ();
    bad = 0;
    for (k = 0; k < 1000; ++k)
        bad += (UNS) rand () > RAND_MAX;
    NUM (bad, 0);
    srand (4711);
    NUM (rand () == first, 1);
    /* A block that is added to the heap is used, whole */
#ifdef __CC65__
    k = _heapmemavail ();
    _heapadd (s, 600);
    bad = _heapmemavail () - k;
#endif
    NUM (bad, 600);
    NUM (_heapmaxavail () <= _heapmemavail (), 1);
#ifdef __CC65__
    {
        void* p = malloc (100);
        bad = _heapblocksize (p) >= 100 && _heapblocksize (p) < 110;
        free (p);
        bad += _heapmemavail () == k + 600;
    }
#endif
    NUM (bad, 2);
    /* Flags in any order, a negative width, no characters, 0x and zeros */
    pn (sprintf (s, "%0+5d|%0-5d|%0 5d|%#06x|%#x|%-+5d|", 42, 42, 42, 255, 0, 7));
    ln (s);
    pn (sprintf (s, "%*d|%*s|%.0s|%.*s|%.*s|", -5, 42, -4, "ab", "gone", 0, "gone", -1, "all"));
    ln (s);
}

int run (void) {
    int i, j;
    INT k;
    char* e;
    div_t d;
    UNS q;
    for (i = 0; i < 16; ++i) {
        ln (itoa (iv[i], b, 10));
        ln (itoa (iv[i], b, 2));
        ln (itoa (iv[i], b, 16));
        ln (ltoa (iv[i], b, 10));
        pn (atoi (itoa (iv[i], b, 10)));
        sprintf (b, "[%d|%5d|%-5d|%05d|%u|%x|%X|%#x]", iv[i], iv[i], iv[i], iv[i],
                 (UNS)iv[i], (UNS)iv[i], (UNS)iv[i], (UNS)iv[i] | 1);
        ln (b);
        sprintf (b, "[%o|%#o|%+d|% d|%-07d|%+06d]", (UNS)iv[i], (UNS)iv[i], iv[i], iv[i],
                 iv[i], iv[i]);
        ln (b);
        sprintf (b, "[%.1d|%.1d|%8.1d|%-8.1d|%.1x|%.1u]", iv[i], iv[i], iv[i], iv[i],
                 (UNS)iv[i], (UNS)iv[i]);
        ln (b);
        for (j = 1; j < 16; ++j) {
            if (iv[i] == -32767 - 1 && iv[j] == -1)
                continue;
            d = div (iv[i], iv[j]);
            pn (d.quot);
            pn (d.rem);
        }
    }
#ifdef __CC65__
#define LM "l"
#else
#define LM ""
#endif
    for (i = 0; i < 10; ++i) {
        ln (ltoa (lv[i], b, 10));
        ln (ltoa (lv[i], b, 16));
        pn (atol (ltoa (lv[i], b, 10)));
        sprintf (b, "[%" LM "d|%12" LM "d|%" LM "x|%" LM "u|%012" LM "d|%" LM "o]", lv[i],
                 lv[i], lv[i], lv[i], lv[i], lv[i]);
        ln (b);
#ifdef __CC65__
        pn (strtol (ltoa (lv[i], b, 10), &e, 10));
        pn (e - b);
        pn (labs (lv[i]));
#else
        pn (strtol (ltoa (lv[i], b, 10), &e, 10));
        pn (e - b);
        pn (lv[i] < 0 ? -(uint32_t)lv[i] : lv[i]);
#endif
    }
    {
        static const char* const n[] = {"0", "0x1F", "017", "  42x", "-9", "+7",
                                        "",  "z",    "0x",  "099",   "08"};
        static const char bs[] = {0, 10, 16, 8, 36};
        for (i = 0; i < 11; ++i)
            for (j = 0; j < 5; ++j) {
                if (i == 8)
                    continue;
                pn (strtol (n[i], &e, bs[j]));
                pn (e - n[i]);
                pn (strtoul (n[i], &e, bs[j]));
                pn (e - n[i]);
            }
    }
    for (i = 0; i < 128; ++i) {
        j = 0;
        if (isalnum (i))
            j |= 1;
        if (isalpha (i))
            j |= 2;
        if (isdigit (i))
            j |= 4;
        if (islower (i))
            j |= 8;
        if (isupper (i))
            j |= 16;
        if (isspace (i))
            j |= 32;
        if (isprint (i))
            j |= 64;
        if (ispunct (i))
            j |= 128;
        if (isgraph (i))
            j |= 256;
        if (isxdigit (i))
            j |= 512;
        if (isblank (i))
            j |= 2048;
        pn (j);
        pn (tolower (i));
        pn (toupper (i));
    }
    for (k = 0; k < 520; k += 13) {
        for (i = 0; i < k; ++i)
            b[i] = 'a' + i % 23;
        b[k] = 0;
        pn (strlen (b));
        strcpy (c, b);
        pn (strcmp (b, c));
        strcat (c, "Zq");
        pn (sg (strcmp (b, c)));
        pn (sg (strcmp (c, b)));
        pn (sg (strncmp (b, c, k)));
        pn (sg (strncmp (b, c, k + 1)));
        pn (strchr (c, 'Z') - c);
        pn (strrchr (c, 'a') ? strrchr (c, 'a') - c : -1);
        pn (strchr (c, 0) - c);
        pn (strrchr (c, 0) - c);
        pn (strrchr (c, '!') ? 1 : 0);
        pn (strstr (c, "Zq") - c);
        pn (strstr (c, "Zz") ? 1 : 0);
        pn (strcspn (c, "!Z"));
        pn (strspn (c, "abcdefghijklmnopqrstuvwxyz"));
        pn (strpbrk (c, "!Z") - c);
        pn (strpbrk (c, "!") ? 1 : 0);
        memset (c, 'x', sizeof c);
        strncpy (c, b, k + 5);
        pn (c[k + 4]);
        pn (c[k + 5]);
        strcpy (c, "ab");
        strncat (c, b, k / 2);
        pn (strlen (c));
        memset (c, 'y', sizeof c);
        memcpy (c + 3, b, k);
        pn (c[2]);
        pn (c[3 + k]);
        pn (sg (memcmp (c + 3, b, k)));
        memmove (c + 5, c + 3, k);
        pn (sg (memcmp (c + 5, b, k)));
        memmove (c + 1, c + 5, k);
        pn (sg (memcmp (c + 1, b, k)));
        pn (memchr (b, 'c', k) ? (char*)memchr (b, 'c', k) - b : -1);
        c[0] = c[600] = 7;
        memset (c + 1, 3, k);
        q = 0;
        for (i = 0; i < 601; ++i)
            q = q * 31 + (unsigned char)c[i];
        pn ((INT)q);
        strcpy (c, b);
        for (e = c; *e; ++e)
            *e = toupper (*e);
        pn (stricmp (b, c));
        pn (strnicmp (b, c, k));
    }
    for (j = 2; j < 60; j += 5) {
        q = j * 77;
        for (i = 0; i < j; ++i) {
            q = q * 25173 + 13849;
            srt[i] = (INT)q % 50;
        }
        qsort (srt, j, sizeof (INT), ci);
        for (i = 0; i < j; ++i)
            pn (srt[i]);
        for (k = -50; k < 50; k += 9) {
            INT* p = bsearch (&k, srt, j, sizeof (INT), ci);
            pn (p ? *p : 99);
        }
    }
    /* The key is the first argument of the compare function */
    for (k = 0; k < 5; ++k) {
        const struct pair* p = bsearch (&k, pairs, 3, sizeof (struct pair), cp);
        pn (p ? p->value : 99);
    }
    pn (atoi ("\n12"));
    pn (atoi (" \t\v\f\r\n-7x"));
    pn (atol ("\r\n+70000"));
#ifdef __CC65__
    pn (calloc (300, 300) != 0);        /* The size does not fit into 16 bits */
    pn (calloc (256, 256) != 0);
    pn (calloc (3, 3) != 0);
#else
    pn (0);
    pn (0);
    pn (1);
#endif
    k = setjmp (jb);
    pn (k);
    if (k < 3)
        longjmp (jb, k + 1);
    strcpy (b, "one,two;;three");
    for (e = strtok (b, ",;"); e; e = strtok (0, ",;"))
        ln (e);
    {
        int x = 0, y = 0;
        char s[10];
        unsigned u = 0;             /* %x writes a full unsigned on the host */
        pn (sscanf ("12 -34 ab ff", "%d %d %s %x", &x, &y, s, &u));
        pn (x);
        pn (y);
        ln (s);
        pn (u);
        pn (sscanf ("abc-12", "%[a-c]-%d", s, &x));
        ln (s);
        pn (x);
    }
    pn (snprintf (b, 5, "%s-%d", "abc", 123));
    ln (b);
    sprintf (b, "%.2s|%5s|%-5s|%c|%%", "abc", "de", "fg", 'h');
    ln (b);
    /* %c with a zero byte counts and writes the byte like any other */
    memset (b, '#', 12);
    pn (sprintf (b, "a%cb", 0));
    for (i = 0; i < 6; ++i)
        pn (b[i]);
    memset (b, '#', 12);
    pn (sprintf (b, "%3c|%-3c|", 0, 0));
    for (i = 0; i < 10; ++i)
        pn (b[i]);
    memset (b, '#', 12);
    pn (snprintf (b, 3, "%c%c%c%c", 'x', 0, 'y', 'z'));
    for (i = 0; i < 5; ++i)
        pn (b[i]);
    pn (sprintf (b, "%c", 0));
    pn (sprintf (b, "%5c%d", 'q', 42));
    ln (b);
    pn (sprintf (b, "%s|%c|%s", "", 'c', "tail"));
    ln (b);
    heap ();
    special ();
    return 0;
}
