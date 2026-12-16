/* Bubble sort of 64 bytes (nested u8 loops, array swaps). */
#include "../bench.h"
static u8 a[64];
volatile u8 bubble_seed = 77;
NOINLINE u32 bench (void)
{
    u8 i, j, t, s = bubble_seed;
    u32 sum = 0;
    for (i = 0; i < 64; ++i) { s = s * 5 + 17; a[i] = s; }
    for (i = 0; i < 63; ++i)
        for (j = 0; j < 63 - i; ++j)
            if (a[j] > a[j + 1]) { t = a[j]; a[j] = a[j + 1]; a[j + 1] = t; }
    for (i = 0; i < 64; ++i) sum = sum * 3 + a[i];
    return sum;
}
