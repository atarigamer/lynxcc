/* Byte-pointer string loops: copy, length, reverse, compare. */
#include "../bench.h"
static char src[48], dst[48];
volatile u8 strops_seed = 'a';
static NOINLINE void scopy (char* d, const char* s) { while ((*d++ = *s++) != 0) ; }
static NOINLINE u8 slen (const char* s) { const char* p = s; while (*p) ++p; return (u8) (p - s); }
static NOINLINE void srev (char* s, u8 n)
{
    char* e = s + n - 1;
    while (s < e) { char t = *s; *s++ = *e; *e-- = t; }
}
static NOINLINE i8 scmp (const char* a, const char* b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return (i8) (*a - *b);
}
NOINLINE u32 bench (void)
{
    u8 i, n, k;
    u32 acc = 0;
    char c = strops_seed;
    for (i = 0; i < 47; ++i) { src[i] = c; c = (char) (c == 'z' ? 'a' : c + 1); }
    src[47] = 0;
    for (k = 0; k < 8; ++k) {
        scopy (dst, src);
        n = slen (dst);
        srev (dst, n);
        acc = acc * 31 + (u8) scmp (dst, src) + n + (u8) dst[k];
    }
    return acc;
}
