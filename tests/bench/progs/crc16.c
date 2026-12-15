/* CRC-16/CCITT over a 256-byte buffer (bit loop, 16-bit shifts and xor). */
#include "../bench.h"
static u8 buf[256];
volatile u8 crc16_seed = 3;
static NOINLINE u16 crc16 (const u8* p, u16 len)
{
    u16 crc = 0xFFFF;
    u8 b;
    while (len--) {
        crc ^= (u16) *p++ << 8;
        for (b = 0; b < 8; ++b)
            crc = (crc & 0x8000) ? (u16) ((crc << 1) ^ 0x1021) : (u16) (crc << 1);
    }
    return crc;
}
NOINLINE u32 bench (void)
{
    u16 i;
    u8 s = crc16_seed;
    for (i = 0; i < 256; ++i) { buf[i] = s; s += 7; }
    return crc16 (buf, 256);
}
