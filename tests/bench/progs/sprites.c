/* Game-loop style update of an array of structs (move, bounce, count). */
#include "../bench.h"
struct obj { i16 x, y; i8 dx, dy; u8 alive; };
static struct obj objs[16];
volatile u8 sprites_frames = 50;
NOINLINE u32 bench (void)
{
    u8 i, f, frames = sprites_frames;
    u32 acc = 0;
    for (i = 0; i < 16; ++i) {
        objs[i].x = i * 9; objs[i].y = i * 5;
        objs[i].dx = (i8) ((i & 3) - 1) | 1; objs[i].dy = (i8) ((i & 1) ? 2 : -1);
        objs[i].alive = 1;
    }
    for (f = 0; f < frames; ++f) {
        for (i = 0; i < 16; ++i) {
            struct obj* o = &objs[i];
            if (!o->alive) continue;
            o->x += o->dx; o->y += o->dy;
            if (o->x < 0 || o->x > 159) o->dx = (i8) -o->dx;
            if (o->y < 0 || o->y > 101) o->dy = (i8) -o->dy;
            acc += (u16) o->x + (u16) o->y;
        }
    }
    return acc;
}
