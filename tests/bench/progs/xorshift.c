/* 32-bit xorshift PRNG (long shifts and xor). */
#include "../bench.h"
volatile u32 xorshift_seed = 2463534242UL;
NOINLINE u32 bench (void)
{
    u32 x = xorshift_seed, acc = 0;
    u8 i;
    for (i = 0; i < 64; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        acc += x;
    }
    return acc;
}
