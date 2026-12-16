/* Naive recursive Fibonacci (call/return and argument passing cost). */
#include "../bench.h"
volatile u8 fib_n = 16;
static NOINLINE u16 fib (u8 n) { return n < 2 ? n : (u16) (fib (n - 1) + fib (n - 2)); }
NOINLINE u32 bench (void) { return fib (fib_n); }
