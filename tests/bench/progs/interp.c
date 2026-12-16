/* Bytecode interpreter: a switch dispatch loop over a small VM. */
#include "../bench.h"
static const u8 prog[] = { 1,5, 2, 1,3, 3, 4, 5,0, 6 };
volatile u8 interp_iters = 120;
NOINLINE u32 bench (void)
{
    u8 it, pc, sp_, op;
    u16 st[8];
    u32 acc = 0;
    for (it = 0; it < interp_iters; ++it) {
        pc = 0; sp_ = 0;
        for (;;) {
            op = prog[pc++];
            switch (op) {
            case 1: st[sp_++] = prog[pc++] + it; break;
            case 2: st[sp_ - 1] = st[sp_ - 1] * 2; break;
            case 3: --sp_; st[sp_ - 1] += st[sp_]; break;
            case 4: st[sp_ - 1] ^= 0x55; break;
            case 5: ++pc; st[sp_] = st[sp_ - 1]; ++sp_; break;
            case 6: acc += st[sp_ - 1] + sp_; goto done;
            default: goto done;
            }
        }
    done: ;
    }
    return acc;
}
