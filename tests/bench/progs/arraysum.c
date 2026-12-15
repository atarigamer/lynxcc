/* Sum of a signed int array through a pointer parameter. */
#include "../bench.h"
static i16 data[100];
volatile i16 arraysum_k = -37;
static NOINLINE i16 sum (const i16* p, u8 n)
{
    i16 s = 0;
    u8 k;
    for (k = 0; k < n; ++k) s += p[k];
    return s;
}
NOINLINE u32 bench (void)
{
    u8 i;
    i16 k = arraysum_k;
    for (i = 0; i < 100; ++i) data[i] = (i16) (k * i);
    return (u16) sum (data, 100);
}
