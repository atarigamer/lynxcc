/* Sieve of Eratosthenes over a byte flag array (u8 loop counters). */
#include "../bench.h"
static u8 flags[256];
volatile u8 sieve_n = 250;
NOINLINE u32 bench (void)
{
    u8 n = sieve_n, i, j;
    u16 count = 0;
    for (i = 2; i < n; ++i) flags[i] = 1;
    for (i = 2; i < n; ++i) {
        if (flags[i]) {
            ++count;
            for (j = i + i; j < n && j >= i; j += i) flags[j] = 0;
        }
    }
    return count;
}
