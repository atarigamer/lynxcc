/* 8x8 -> 16 fixed-point dot products (u8 multiply, u16 accumulate). */
#include "../bench.h"
static u8 m[8][8];
static u8 v[8];
volatile u8 fixmul_seed = 11;
NOINLINE u32 bench (void)
{
    u8 r, c, s = fixmul_seed;
    u32 total = 0;
    for (r = 0; r < 8; ++r) {
        v[r] = s; s += 13;
        for (c = 0; c < 8; ++c) { m[r][c] = s; s = s * 3 + 1; }
    }
    for (r = 0; r < 8; ++r) {
        u16 acc = 0;
        for (c = 0; c < 8; ++c) acc += (u16) m[r][c] * v[c] >> 4;
        total += acc;
    }
    return total;
}
