/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in this directory.
*/

/*
** raycaster.c - Single-file Wolfenstein-3D-style raycaster for the
** Atari Lynx. A companion to breakout.c / invaders.c.
**
** Where invaders.c shows off coloured sprites + direct Mikey audio,
** this one leans on the hardware the Lynx makes cheap:
**
**   1. Hardware sprite SCALING as a fill primitive. Every vertical
**      wall slice is ONE 2x1 solid sprite stretched by the SCB's
**      vsize field to the slice height the raycaster computed. 80
**      such scaled sprites paint the whole 3D view - no per-pixel
**      plotting, Suzy does the column fills. The sky/ceiling band,
**      the billboard enemies and the whole status-bar panel are scaled
**      sprites too. With the floor, whose light falls off with the
**      distance, they are all members of ONE chained engine run, so
**      there is no per-frame screen clear at all. The order of the
**      chain also clips the enemies: a wall column in front of an
**      enemy is linked after it and covers it (design 9.7).
**
**   2. Suzy hardware math. The wall-hit distance inside a cell is a
**      hardware multiply (`!*`); the billboard rotation
**      and projection are the FUSED multiply-divide the fork recognises
**      as one op (`lat !* PROJH !/ depth`). The per-column delta-distances and
**      slice height WERE Suzy divides but are now reciprocal-table
**      lookups (recip[]/slicelut[], built once at startup - see the
**      cast_walls() header), so cast_walls() issues no divide at all.
**      All of it runs in the main loop (never in IRQ, per
**      design/LYNX_CODEGEN_DESIGN.md 2.6) so the math unit is never
**      contended - and all of it runs BEFORE any sprite is launched,
**      since the sprite engine shares Suzy's math registers.
**
**   3. Cheap per-frame ray setup. The camera-plane sweep across the 80
**      columns is a linear ramp, so instead of a divide + multiply per
**      column the ray direction is stepped INCREMENTALLY - a 16-bit
**      fraction plus an integer part fed by the fraction's carry, the
**      old 32-bit accumulators split at bit 16 (design 9.5) - and
**      because those per-column values depend only on the view ANGLE,
**      the whole ramp runs only on frames the player turns
**      (rebuild_raycache); walking reuses the cached tables, and a
**      frame where nothing moved skips the cast entirely. The DDA inner
**      loop itself is add/index/load/test on
**      a flat 256-byte map with the hot scalars in the zero page, and
**      the walk/strafe steps are cached per turn in update_camera() so
**      movement is plain adds too (design 9.5).
**
**   4. A Wolfenstein-style status bar across the bottom 22 rows: an
**      animated soldier face, WAVE / SCORE / HEALTH / enemies-left.
**      Because the bar is opaque, the 3D view only has to be rendered
**      into the top 80 rows - a third fewer scaled-sprite fill pixels
**      than a full-screen view, which is where a chunk of the speed-up
**      comes from.
**
** Gameplay: you are in a 16x16 maze with patrolling guards. Pad
** up/down walks, left/right turns (hold B to strafe), A fires your
** pistol at whatever shows under the crosshair. Clear every guard to
** advance a wave. Guards that reach you chip your health; at zero
** it's game over (A restarts). Opt 1 toggles the HUD/text overlay
** for a clean, glyph-free view; Opt 2 toggles a half-resolution
** fast mode (40 double-width columns - half the raycast per frame).
**
** All fixed-point math is integer. Positions are 8.8 in map cells;
** angles are 0..255 = full circle via a 256-entry signed sine LUT.
**
** Build:  cl65 -Ors -o raycaster.lnx raycaster.c
*/

#include <lynx/lynx.h>
#include <lynx/gfx.h>
#include <lynx/joystick.h>
#include <6502.h>
#include <string.h>
#include <zeropage.h>

/* ------------------------------------------------------------------ */
/* Geometry / tuning                                                   */
/* ------------------------------------------------------------------ */

#define SCREEN_W    160
#define SCREEN_H    102

#define VIEW_H      80              /* 3D viewport height (rows 0..79) */
#define VIEW_CY     40              /* viewport vertical centre        */
#define HUD_Y       80              /* status bar top row              */
#define HUD_H       22              /* status bar height (80..101)     */

#define NCOL        80              /* ray columns; each COLW wide    */
#define COLW        2               /* SCREEN_W / NCOL                */
#define CAMSTEP     1638            /* 8.8 camera-plane step / column  */
                                    /* = 512*256/80 (sweep -256..+256) */

/* Opt 2 low-res mode (design 9.3 item 9): half the columns, each twice
** as wide. Halves the whole cast (and the ray-cache rebuild on turns)
** at a visible coarsening - an explicit quality/speed tradeoff. */
#define NCOL_LO     40
#define CAMSTEP_LO  3276            /* = 512*256/40                    */

#define MAPW        16
#define MAPH        16

#define FOV         169             /* 0.66 * 256 (camera-plane scale)*/
#define PROJK       1280            /* slice height = PROJK / perp     */
#define PROJH       121             /* horizontal billboard projection */
#define ABSCALE     4096            /* DDA delta-dist numerator        */
#define DDMAX       255             /* clamp so fracX*ddX fits 16 bits */
#define MAXSLICE    VIEW_H          /* wall never overdraws the HUD    */
#define RECIP_MAX   430             /* recip[] domain: max clamped |ray|  */
#define SLICE_N     641             /* slicelut[] entries (indexed perp>>1)*/

#define MOVESPEED   26              /* 8.8 cell step per frame         */
#define TURNSPEED   4               /* angle units per frame           */

#define NENEMY      6
#define ENEMY_SPEED 10              /* 8.8 cell step per frame         */
#define ATTACK_DIST (256 + 64)      /* 8.8: ~1.25 cells               */
#define WAKE_DIST   (256 * 8)       /* enemies wake within 8 cells     */
#define GUARD_R     64              /* 8.8: guards keep this off walls */
#define BODY_DIST   192             /* 8.8: player can't get closer    */
#define SPAWN_CLEAR (256 * 4)       /* 8.8: no spawn nearer the player */
#define AIM_TOL     7               /* px half-width of the crosshair  */
#define AIM_X0    (SCREEN_W / 2 - AIM_TOL)    /* first and last screen  */
#define AIM_X1    (SCREEN_W / 2 + AIM_TOL)    /* column of the crosshair */
#define FIRE_COOL   8               /* frames between shots            */
#define ENEMY_HP    2

/* Hardware pens. 16 total (4bpp); two wall materials leave room for   */
/* the dedicated status-bar steel colours (7/8).                       */
#define PEN_NONE    0
#define PEN_SKY     1               /* ceiling band                    */
#define PEN_FLOOR   2
#define PEN_FLRDK   3               /* floor dark (at the horizon)     */
#define PEN_WALLA   4               /* stone; +1 = dark (N/S face)     */
#define PEN_WALLB   6               /* brick; +1 = dark                */
#define PEN_HUD     8               /* status-bar panel                */
#define PEN_HUDLT   9               /* status-bar highlight edge       */
#define PEN_EUNI    10              /* enemy uniform                   */
#define PEN_ESKIN   11              /* enemy / face skin               */
#define PEN_GUN     12              /* gun metal + grip + face detail  */
#define PEN_FLASH   13              /* muzzle flash / warning / text   */
#define PEN_FLRMD   14              /* floor, between PEN_FLRDK/FLOOR  */
#define PEN_WARN    PEN_FLASH
#define PEN_TEXT    PEN_FLASH

/* Game states */
#define ST_PLAY     0
#define ST_OVER     1
#define ST_WIN      2

/* ------------------------------------------------------------------ */
/* Map. 0 = open, 1..3 = wall types (folded to two materials). Stored  */
/* as a FLAT 256-byte array indexed (mapY << 4) | mapX so the DDA in   */
/* cast_walls() walks it with +/-1 (X step) and +/-16 (Y step) index   */
/* adds - no row multiply, and the whole map coordinate fits one byte  */
/* (design/LYNX_RAYCASTER_DRAW_DESIGN.md 9.1 item 3).                  */
/*                                                                     */
/* INVARIANT: every border cell is a wall (nonzero). The DDA inner     */
/* loop carries NO bounds tests (9.1 item 2) - each step moves exactly */
/* one axis, so a ray can never leave the map without first hitting    */
/* the border ring. Keep the ring closed when editing the layout.      */
/* ------------------------------------------------------------------ */

static const unsigned char worldmap[MAPH * MAPW] = {
    1,1,1,1,1,1,1,1,2,2,2,2,2,2,2,2,
    1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,
    1,0,0,0,3,3,0,0,0,0,2,2,0,0,0,2,
    1,0,0,0,3,0,0,0,0,0,0,2,0,0,0,2,
    1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,
    1,0,0,0,0,0,1,1,1,0,0,0,0,0,0,2,
    1,0,0,0,0,0,1,0,1,0,0,0,3,3,0,2,
    1,0,0,0,0,0,1,0,0,0,0,0,0,3,0,3,
    3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,
    3,0,0,2,2,0,0,0,0,0,0,0,0,0,0,1,
    3,0,0,2,0,0,0,3,3,3,0,0,0,0,0,1,
    3,0,0,0,0,0,0,0,0,0,0,0,1,1,0,1,
    3,0,0,0,0,0,0,0,0,0,0,0,0,1,0,1,
    3,0,0,0,1,1,0,0,0,0,0,0,0,0,0,1,
    3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,
    3,3,3,3,3,1,1,1,1,1,2,2,2,2,1,1,
};

/* ------------------------------------------------------------------ */
/* Signed 8.8 sine LUT, 256 steps = full circle.                       */
/* ------------------------------------------------------------------ */

static const int sintab[256] = {
       0,    6,   13,   19,   25,   31,   38,   44,   50,   56,   62,   68,   74,   80,   86,   92,
      98,  104,  109,  115,  121,  126,  132,  137,  142,  147,  152,  157,  162,  167,  172,  177,
     181,  185,  190,  194,  198,  202,  206,  209,  213,  216,  220,  223,  226,  229,  231,  234,
     237,  239,  241,  243,  245,  247,  248,  250,  251,  252,  253,  254,  255,  255,  256,  256,
     256,  256,  256,  255,  255,  254,  253,  252,  251,  250,  248,  247,  245,  243,  241,  239,
     237,  234,  231,  229,  226,  223,  220,  216,  213,  209,  206,  202,  198,  194,  190,  185,
     181,  177,  172,  167,  162,  157,  152,  147,  142,  137,  132,  126,  121,  115,  109,  104,
      98,   92,   86,   80,   74,   68,   62,   56,   50,   44,   38,   31,   25,   19,   13,    6,
       0,   -6,  -13,  -19,  -25,  -31,  -38,  -44,  -50,  -56,  -62,  -68,  -74,  -80,  -86,  -92,
     -98, -104, -109, -115, -121, -126, -132, -137, -142, -147, -152, -157, -162, -167, -172, -177,
    -181, -185, -190, -194, -198, -202, -206, -209, -213, -216, -220, -223, -226, -229, -231, -234,
    -237, -239, -241, -243, -245, -247, -248, -250, -251, -252, -253, -254, -255, -255, -256, -256,
    -256, -256, -256, -255, -255, -254, -253, -252, -251, -250, -248, -247, -245, -243, -241, -239,
    -237, -234, -231, -229, -226, -223, -220, -216, -213, -209, -206, -202, -198, -194, -190, -185,
    -181, -177, -172, -167, -162, -157, -152, -147, -142, -137, -132, -126, -121, -115, -109, -104,
     -98,  -92,  -86,  -80,  -74,  -68,  -62,  -56,  -50,  -44,  -38,  -31,  -25,  -19,  -13,   -6,
};

#define SINE(a)   sintab[(unsigned char)(a)]
#define COSINE(a) sintab[(unsigned char)((a) + 64)]

/* ------------------------------------------------------------------ */
/* Sprite image data (4bpp literal: count byte incl. itself, then     */
/* pixel-pair bytes, then a trailing 0x00 pad byte; 0 count ends the  */
/* sprite). The pad works around Suzy's last-pixel bug (it drops the  */
/* final pixel of every literal line); value 0 maps to PEN_NONE (pen  */
/* 0, transparent), so the 0x00 pad is invisible - and it keeps the   */
/* stretched wall/sky/HUD fill full-width. See                        */
/* design/LYNX_SPRITE_PADBYTE_DESIGN.md.                              */
/* ------------------------------------------------------------------ */

/* 2x1 solid block: every wall slice, the sky/ceiling band and the     */
/* status-bar panels are this image stretched by the SCB hsize/vsize.  */
static unsigned char solid_img[] = {
    0x03, 0x11, 0x00,
    0x00
};

/* Floor shading, FLOORT_W x FLOOR_H pixels at 2bpp, computed once by      */
/* build_floor(). The floor band is FLOORT_N of these tiles side by side,  */
/* drawn at 1:1: a dither pattern only blends into a shade when its pixels */
/* are screen pixels, stretching it turns it into a pattern of blocks.     */
/* Each line: offset byte, 8 bytes of pixels, $00 pad. Pixel values are    */
/* 1 (dark) to 3 (bright); 0 is only the pad and maps to pen 0.            */
#define FLOOR_H     (VIEW_H - VIEW_CY)
#define FLOORT_W    32
#define FLOORT_N    5               /* SCREEN_W / FLOORT_W                 */
#define FLOORT_LINE (FLOORT_W / 4 + 2)
static unsigned char floor_img[FLOOR_H * FLOORT_LINE + 1];

/* Guard, 16x16. value 1 = uniform, 2 = face. */
static unsigned char guard_img[] = {
    0x0A, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x12, 0x22, 0x22, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x12, 0x22, 0x22, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x12, 0x11, 0x11, 0x12, 0x11, 0x10, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00,
    0x0A, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x11, 0x10, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00,
    0x0A, 0x00, 0x11, 0x10, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00,
    0x00
};

/* Guard, attack frame (arms out). */
static unsigned char guard_img2[] = {
    0x0A, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x12, 0x22, 0x22, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x12, 0x22, 0x22, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x0A, 0x10, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x01, 0x00,
    0x0A, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x0A, 0x01, 0x11, 0x12, 0x11, 0x11, 0x12, 0x11, 0x10, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00,
    0x0A, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x11, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x11, 0x10, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00,
    0x0A, 0x00, 0x11, 0x10, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00,
    0x00
};

/* Pistol viewmodel, 24x20. value 1 = metal, 2 = grip. */
static unsigned char gun_img[] = {
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x01, 0x11, 0x12, 0x22, 0x22, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x11, 0x22, 0x22, 0x22, 0x21, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x02, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x02, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x02, 0x22, 0x22, 0x22, 0x22, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00
};

/* Muzzle flash, 12x12. */
static unsigned char flash_img[] = {
    0x08, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x11, 0x11, 0x00, 0x00, 0x00,
    0x08, 0x01, 0x00, 0x11, 0x00, 0x10, 0x00, 0x00,
    0x08, 0x00, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x08, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00,
    0x08, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x08, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00,
    0x08, 0x00, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x08, 0x01, 0x00, 0x11, 0x00, 0x10, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x11, 0x11, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00,
    0x00
};

/* Status-bar soldier face, 16x16. value 1 = skin, 2 = hair/eyes/mouth. */
static unsigned char face_img[] = {
    0x0A, 0x00, 0x02, 0x22, 0x22, 0x22, 0x20, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00,
    0x0A, 0x02, 0x21, 0x11, 0x11, 0x11, 0x12, 0x20, 0x00, 0x00,
    0x0A, 0x02, 0x11, 0x11, 0x11, 0x11, 0x11, 0x20, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x12, 0x21, 0x11, 0x22, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x12, 0x21, 0x11, 0x22, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x12, 0x22, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x22, 0x22, 0x22, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x12, 0x22, 0x21, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x21, 0x11, 0x11, 0x11, 0x12, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x02, 0x21, 0x11, 0x12, 0x20, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00,
    0x00
};

/* Status-bar face, hurt frame (gritted / open mouth). */
static unsigned char face_img2[] = {
    0x0A, 0x00, 0x02, 0x22, 0x22, 0x22, 0x20, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00,
    0x0A, 0x02, 0x21, 0x11, 0x11, 0x11, 0x12, 0x20, 0x00, 0x00,
    0x0A, 0x02, 0x11, 0x11, 0x11, 0x11, 0x11, 0x20, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x22, 0x11, 0x11, 0x11, 0x22, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x12, 0x21, 0x11, 0x22, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x12, 0x22, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x11, 0x22, 0x22, 0x22, 0x11, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x12, 0x22, 0x22, 0x22, 0x21, 0x10, 0x00, 0x00,
    0x0A, 0x01, 0x12, 0x11, 0x11, 0x11, 0x21, 0x10, 0x00, 0x00,
    0x0A, 0x00, 0x12, 0x22, 0x22, 0x22, 0x21, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x21, 0x11, 0x11, 0x11, 0x12, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x02, 0x21, 0x11, 0x12, 0x20, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00,
    0x00
};

/* ------------------------------------------------------------------ */
/* Palette. 32 bytes: 16 green nibbles then 16 blue/red (GCOLMAP).     */
/* 12-bit colours written $GRB and split into the two halves. The      */
/* hardware wants blue in the high nibble of the second half, so R and */
/* B change places.                                                    */
/* ------------------------------------------------------------------ */

#define GRB_G(c)    ((unsigned char)(((c) >> 8) & 0x0F))
#define GRB_BR(c)   ((unsigned char)((((c) & 0x0F) << 4) | (((c) >> 4) & 0x0F)))

static unsigned char pal[32];

static const unsigned int pen_base[16] = {
    0x000,      /* 0  transparent / black      */
    0x335,      /* 1  ceiling (blue-grey)      */
    0x342,      /* 2  floor bright (olive)     */
    0x121,      /* 3  floor dark (horizon)     */
    0x9AA,      /* 4  wall A lit (grey stone)  */
    0x566,      /* 5  wall A dark              */
    0x2D3,      /* 6  wall B lit (brick red)   */
    0x081,      /* 7  wall B dark              */
    0x225,      /* 8  HUD panel (steel blue)   */
    0x78A,      /* 9  HUD highlight edge       */
    0x214,      /* 10 enemy uniform (SS blue)  */
    0x9D7,      /* 11 enemy / face skin        */
    0x666,      /* 12 gun metal + grip         */
    0xFC0,      /* 13 flash / warning / text   */
    0x231,      /* 14 floor middle            */
    0x000       /* 15 (unused)                */
};

static void pal_init (void)
{
    unsigned char i;
    for (i = 0; i < 16; ++i) {
        pal[i]      = GRB_G (pen_base[i]);
        pal[16 + i] = GRB_BR (pen_base[i]);
    }
}

/* ------------------------------------------------------------------ */
/* Sound: direct Mikey audio (same scheme as invaders.c).             */
/* ------------------------------------------------------------------ */

#define FB_TONE     0x01
#define FB_NOISE    0x3F

static void snd_voice (struct _mikey_audio* c, unsigned char vol,
                       unsigned char fb, unsigned char clk,
                       unsigned char reload)
{
    c->control  = 0;
    c->feedback = fb;
    c->shiftlo  = 0;
    c->other    = 0;
    c->reload   = reload;
    c->dac      = 0;
    c->volume   = vol;
    c->control  = 0x18 | clk;
}

static void snd_silence (struct _mikey_audio* c)
{
    c->control = 0;
    c->volume  = 0;
    c->dac     = 0;
}

static unsigned char shot_t;        /* channel A: pistol crack   */
static unsigned char kill_t, kill_v;/* channel B: enemy death    */
static unsigned char hurt_t, hurt_p;/* channel D: player hurt    */

static void sfx_shot (void)
{
    shot_t = 4;
    snd_voice (&MIKEY.channel_a, 0x50, FB_NOISE, 1, 0x20);
}

static void sfx_kill (void)
{
    kill_v = 0x48;
    kill_t = 14;
    snd_voice (&MIKEY.channel_b, kill_v, FB_NOISE, 4, 0x60);
}

static void sfx_hurt (void)
{
    hurt_p = 90;
    hurt_t = 10;
    snd_voice (&MIKEY.channel_d, 0x40, FB_TONE, 4, hurt_p);
}

static void sfx_update (void)
{
    if (shot_t) {
        if (--shot_t == 0) snd_silence (&MIKEY.channel_a);
    }
    if (kill_t) {
        if (kill_v > 5) kill_v -= 5;
        MIKEY.channel_b.volume = kill_v;
        if (--kill_t == 0) snd_silence (&MIKEY.channel_b);
    }
    if (hurt_t) {
        hurt_p += 6;
        MIKEY.channel_d.reload = hurt_p;
        if (--hurt_t == 0) snd_silence (&MIKEY.channel_d);
    }
}

/* ------------------------------------------------------------------ */
/* Sprite control blocks                                               */
/* ------------------------------------------------------------------ */

/* One SCB per ray column, chained into a single engine run. */
static SCB_REHV_PAL wallscb[NCOL];

/* Ceiling band: top VIEW_CY rows of the viewport. */
static SCB_REHV_PAL sky_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, solid_img, 0, 0, 0x5000, (unsigned)VIEW_CY << 8,
    { (PEN_NONE << 4) | PEN_SKY, 0, 0, 0, 0, 0, 0, 0 }
};

/* Floor band: rows VIEW_CY..VIEW_H-1, chain members right after the sky.
** Replaces the old full-screen gfx_clear() - sky + floor + opaque HUD panel
** cover every row, so nothing needs a clear (design 9.1 item 1: ~62 % of the
** cleared pixels were repainted the same frame anyway). FLOORT_N tiles share
** floor_img; init_floor() fills the SCBs. */
static SCB_REHV_PAL floorscb[FLOORT_N];

/* One SCB per visible billboard, so they can coexist as distinct members of
** the single master chain (each with its own data/hpos/vpos/size). The shared
** control and penpal bytes are initialised once in main(); project_enemies()
** fills and links the first draw_n of these each frame. */
static SCB_REHV_PAL guardscb[NENEMY];

static SCB_REHV_PAL gun_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, gun_img, 66, 58, 0x0200, 0x0200,
    { (PEN_NONE << 4) | PEN_GUN, (PEN_GUN << 4) | PEN_NONE, 0, 0, 0, 0, 0, 0 }
};

static SCB_REHV_PAL flash_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, flash_img, 74, 44, 0x0200, 0x0200,
    { (PEN_NONE << 4) | PEN_FLASH, 0, 0, 0, 0, 0, 0, 0 }
};

/* Status-bar panel (full width) + a 1px highlight along its top edge. */
static SCB_REHV_PAL hud_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, solid_img, 0, HUD_Y, 0x5000, (unsigned)HUD_H << 8,
    { (PEN_NONE << 4) | PEN_HUD, 0, 0, 0, 0, 0, 0, 0 }
};

static SCB_REHV_PAL hudlt_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, solid_img, 0, HUD_Y, 0x5000, 0x0100,
    { (PEN_NONE << 4) | PEN_HUDLT, 0, 0, 0, 0, 0, 0, 0 }
};

/* Status-bar face (centred in the panel). */
static SCB_REHV_PAL face_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, face_img, 72, HUD_Y + 3, 0x0100, 0x0100,
    { (PEN_NONE << 4) | PEN_ESKIN, (PEN_GUN << 4) | PEN_NONE, 0, 0, 0, 0, 0, 0 }
};

/* ------------------------------------------------------------------ */
/* Game state                                                          */
/* ------------------------------------------------------------------ */

static int  posX, posY;             /* 8.8 cell coords            */
static unsigned char ang;           /* 0..255 = full circle       */
static int  dirX, dirY;             /* 8.8 unit vector            */
static int  planeX, planeY;         /* camera plane (FOV scaled)  */
static int  mvFwdX, mvFwdY;         /* walk step: dir*MOVESPEED>>8, cached
                                    ** per turn (design 9.5 item 2)       */

static unsigned int zbuf[NCOL];     /* per-column wall perp dist  */

typedef struct {
    int  x, y;                      /* 8.8 cell coords            */
    unsigned char alive;
    unsigned char hp;
    unsigned char hurtflash;        /* attack-frame timer         */
    unsigned char cool;             /* attack cooldown            */
} Enemy;

static Enemy enemy[NENEMY];

/* Guard posts, {x, y} in map cells. Every one must be an open cell of
** worldmap[]. There are more posts than guards: spawn_wave() leaves out the
** ones near the player, and at most three are within SPAWN_CLEAR of any
** open cell, so all NENEMY guards always find a post. */
#define NSPAWN      10
static const unsigned char espawn[NSPAWN][2] = {
    { 8,  7}, {11, 11}, { 3, 13}, {13,  4}, { 5,  9},
    { 9,  2}, {14, 13}, { 8, 13}, { 2,  6}, {14,  8}
};

/* The guard a shot would hit: the nearest one showing under the crosshair in
** the frame on screen, or NO_TARGET. Set by project_enemies(). */
#define NO_TARGET   0xFF
static unsigned char target;

/* Running enemy pointer for update_enemies(), in the zero page (design
** 9.5 item 3) - see the zp-scalar block in the raycast section for the
** same pattern applied to cast_walls(). Declared here, ahead of its use. */
static __zeropage__ Enemy* en;

/* Pre-projected billboard draw list (built by project_enemies, far->near,
** already clipped against the wall z-buffer). Kept separate from the
** draw pass so all Suzy math finishes before any sprite is launched. */
static unsigned char draw_n;   /* visible billboards -> guardscb[0..draw_n-1] */

static int  health;
static unsigned int score;
static unsigned char alive_cnt;
static unsigned char wave;
static unsigned char state;
static unsigned char fire_cool;
static unsigned char flash_t;       /* muzzle flash frames        */
static unsigned char gunkick;       /* recoil offset frames       */
static unsigned char faceflash;     /* hurt-face timer            */

static unsigned char joy, prev_joy, pressed;
static unsigned char show_text = 1;     /* Opt 1 toggles HUD/text     */

/* Opt 2 quality toggle (design 9.3 item 9): 80 crisp or 40 fat columns. */
static unsigned char lowres;            /* nonzero: NCOL_LO wide columns  */
static unsigned char ncol = NCOL;       /* active column count            */
static unsigned char colshift = 1;      /* screen x -> column: sx>>colshift */
static int  camstep = CAMSTEP;          /* 8.8 camera-plane step / column */

/* HUD strings. */
static char hud_wave[]  = "WV 01";
static char hud_score[] = "SC 000";
static char hud_hp[]    = "HP 100";
static char hud_left[]  = "EN 0";

/* ------------------------------------------------------------------ */

static unsigned char walkable (int x, int y)
{
    int cx = x >> 8;
    int cy = y >> 8;
    if (cx < 0 || cx >= MAPW || cy < 0 || cy >= MAPH) return 0;
    return worldmap[(cy << 4) | cx] == 0;
}

static void fmt2 (unsigned int v, char* p)
{
    p[0] = '0' + (char)((v / 10) % 10);
    p[1] = '0' + (char)(v % 10);
}

static void fmt3 (unsigned int v, char* p)
{
    p[0] = '0' + (char)((v / 100) % 10);
    p[1] = '0' + (char)((v / 10) % 10);
    p[2] = '0' + (char)(v % 10);
}

static unsigned char raydirty;      /* view angle changed: ray cache stale */
static unsigned char njoint;        /* wall links that link_chain() cut   */
static __zeropage__ unsigned char aim0, aim1;   /* crosshair columns, first
                                    ** and one past the last              */

static void update_camera (void)
{
    dirX = COSINE (ang);
    dirY = SINE (ang);
    planeX = (int)(((long)(-dirY) * FOV) >> 8);
    planeY = (int)(((long)dirX * FOV) >> 8);
    /* The walk/strafe steps are dir*MOVESPEED>>8 and depend only on the
    ** camera, so cache them here (design 9.5 item 2): update_player() then
    ** walks with plain adds instead of four long multiplies per frame. */
    mvFwdX = (int)(((long)dirX * MOVESPEED) >> 8);
    mvFwdY = (int)(((long)dirY * MOVESPEED) >> 8);
    raydirty = 1;                   /* cast_walls() rebuilds the ray cache */
}

/* Configure the wall run for the current quality setting: column count,
** width, spacing and the intra-run .next links. The static sprctl/data
** fields cover all NCOL SCBs (set once in main()), so flipping back and
** forth just relinks the first ncol of them. */
static void set_quality (void)
{
    unsigned char i;
    if (lowres) { ncol = NCOL_LO; colshift = 2; camstep = CAMSTEP_LO; }
    else        { ncol = NCOL;    colshift = 1; camstep = CAMSTEP;    }
    for (i = 0; i < ncol; ++i) {
        wallscb[i].hpos  = (int)i << colshift;
        wallscb[i].hsize = lowres ? 0x0200 : 0x0100;  /* 2px src -> COLW */
        wallscb[i].next  = (char*)&wallscb[i + 1];  /* last: link_chain() */
    }
    njoint = 0;                     /* the columns are in order again   */
    aim0 = AIM_X0 >> colshift;
    aim1 = (AIM_X1 >> colshift) + 1;
    raydirty = 1;                   /* column rays changed: full recast */
}

/* ------------------------------------------------------------------ */

/* |dx| + |dy| from the player to a point, all 8.8. */
static unsigned int player_dist (int x, int y)
{
    x -= posX;
    y -= posY;
    if (x < 0) x = -x;
    if (y < 0) y = -y;
    return x + y;
}

static void spawn_wave (void)
{
    unsigned char i;
    int x, y;
    alive_cnt = 0;
    for (i = 0; i < NSPAWN && alive_cnt < NENEMY; ++i) {
        x = ((int)espawn[i][0] << 8) + 128;
        y = ((int)espawn[i][1] << 8) + 128;
        if (player_dist (x, y) <= SPAWN_CLEAR) continue;
        en = &enemy[alive_cnt];
        en->x = x;
        en->y = y;
        en->alive = 1;
        en->hp = ENEMY_HP;
        en->hurtflash = 0;
        en->cool = 0;
        ++alive_cnt;
    }
    target = NO_TARGET;
}

static void new_game (void)
{
    posX  = (2 << 8) + 128;
    posY  = (2 << 8) + 128;
    ang   = 32;                     /* look into the maze         */
    health = 100;
    score = 0;
    wave  = 1;
    fire_cool = 0;
    flash_t = 0;
    gunkick = 0;
    faceflash = 0;
    state = ST_PLAY;
    update_camera ();
    spawn_wave ();
}

/* ------------------------------------------------------------------ */
/* Player movement + actions                                           */
/* ------------------------------------------------------------------ */

/* Does a guard stand in the way of a step to (nx, ny)? Only a step towards
** the guard is refused, so the player can always back off. Without this the
** player could walk into a guard, where it is too close to be drawn. */
static unsigned char guard_in_way (int nx, int ny)
{
    unsigned char i;
    unsigned int d;
    en = enemy;
    for (i = 0; i < NENEMY; ++i, ++en) {
        int dx, dy;
        if (!en->alive) continue;
        dx = en->x - nx;
        dy = en->y - ny;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        d = dx + dy;
        if (d < BODY_DIST && d < player_dist (en->x, en->y)) return 1;
    }
    return 0;
}

static void try_move (int nx, int ny)
{
    /* axis-separated so we slide along walls */
    if (walkable (nx, posY) && !guard_in_way (nx, posY)) posX = nx;
    if (walkable (posX, ny) && !guard_in_way (posX, ny)) posY = ny;
}

static void update_player (void)
{
    if (joy & JOY_LEFT_MASK) {
        if (joy & JOY_BTN_2_MASK) {                 /* strafe left */
            try_move (posX + mvFwdY, posY - mvFwdX);
        } else {
            ang -= TURNSPEED;
            update_camera ();
        }
    }
    if (joy & JOY_RIGHT_MASK) {
        if (joy & JOY_BTN_2_MASK) {                 /* strafe right */
            try_move (posX - mvFwdY, posY + mvFwdX);
        } else {
            ang += TURNSPEED;
            update_camera ();
        }
    }
    if (joy & JOY_UP_MASK) {
        try_move (posX + mvFwdX, posY + mvFwdY);
    }
    if (joy & JOY_DOWN_MASK) {
        try_move (posX - mvFwdX, posY - mvFwdY);
    }

    if (fire_cool) --fire_cool;
    if ((joy & JOY_BTN_1_MASK) && fire_cool == 0) {
        fire_cool = FIRE_COOL;
        flash_t = 3;
        gunkick = 4;
        sfx_shot ();

        /* What you see is what you hit: project_enemies() noted the guard
        ** under the crosshair when it built the frame now on screen. */
        if (target != NO_TARGET) {
            en = &enemy[target];
            sfx_kill ();
            if (--en->hp == 0) {
                en->alive = 0;
                target = NO_TARGET;
                score += 1;
                if (--alive_cnt == 0) state = ST_WIN;
            } else {
                en->hurtflash = 4;
            }
        }
    }

    if (gunkick) --gunkick;
    if (faceflash) --faceflash;
}

/* ------------------------------------------------------------------ */
/* Enemy AI: wake near the player, walk toward them, bite on contact.  */
/* ------------------------------------------------------------------ */

/* Is there no wall between the guard `en` and the player, (dx, dy) away?
** Biting distance is little more than a cell, so three points will do. */
static unsigned char can_reach (int dx, int dy)
{
    dx /= 4;
    dy /= 4;
    return walkable (en->x + dx, en->y + dy) &&
           walkable (en->x + 2 * dx, en->y + 2 * dy) &&
           walkable (en->x + 3 * dx, en->y + 3 * dy);
}

static void update_enemies (void)
{
    unsigned char i;
    /* Running enemy pointer in the zero page (design 9.5 item 3): the old
    ** `Enemy* e = &enemy[i]` stack local was reloaded into a pointer pair
    ** before EVERY member access; ++en is a constant add. */
    en = enemy;
    for (i = 0; i < NENEMY; ++i, ++en) {
        int dx, dy, adx, ady, nx, ny;
        if (!en->alive) continue;
        if (en->hurtflash) --en->hurtflash;
        if (en->cool) --en->cool;

        dx = posX - en->x;
        dy = posY - en->y;
        adx = dx < 0 ? -dx : dx;
        ady = dy < 0 ? -dy : dy;

        if (adx + ady > WAKE_DIST) continue;        /* still asleep */

        if (adx + ady <= ATTACK_DIST && can_reach (dx, dy)) {
            en->hurtflash = 6;                      /* show attack frame */
            if (en->cool == 0) {
                en->cool = 24;
                health -= 6;
                faceflash = 8;
                sfx_hurt ();
                if (health <= 0) { health = 0; state = ST_OVER; }
            }
            continue;
        }

        /* step toward the player, axis-separated wall avoidance. Testing
        ** GUARD_R ahead of the step keeps the body out of the wall. */
        nx = dx > 0 ? ENEMY_SPEED : -ENEMY_SPEED;
        ny = dy > 0 ? ENEMY_SPEED : -ENEMY_SPEED;
        if (walkable (en->x + nx + (dx > 0 ? GUARD_R : -GUARD_R), en->y))
            en->x += nx;
        if (walkable (en->x, en->y + ny + (dy > 0 ? GUARD_R : -GUARD_R)))
            en->y += ny;
    }
}

/* ------------------------------------------------------------------ */
/* Reciprocal lookup tables (design/LYNX_RAYCASTER_DRAW_DESIGN.md 8.2/8.3).*/
/*                                                                     */
/* cast_walls() used three Suzy divides per column (240/frame): the two */
/* delta-distance reciprocals ABSCALE/ar and the slice height PROJK/perp.*/
/* A reciprocal is nonlinear so it cannot be stepped incrementally the  */
/* way the ray direction is, but it can be precomputed once and looked  */
/* up - the same "divide once" idea DDA is built on. Both delta-distance */
/* divides are the SAME map (ABSCALE/ar, DDMAX-clamped) so they share    */
/* recip[]; slicelut[] holds PROJK/perp clamped to [1,MAXSLICE]. Built   */
/* once at startup (build_tables), so the frame loop issues zero divides */
/* here - only the in-cell first-step Suzy multiplies remain.           */
/* ------------------------------------------------------------------ */

static unsigned char recip[RECIP_MAX + 1];  /* ABSCALE/ar, DDMAX-clamped  */
static unsigned char slicelut[SLICE_N];      /* PROJK/perp, indexed perp>>1*/
static unsigned char vposlut[SLICE_N];       /* (VIEW_H - slicelut[i]) / 2 */

static void build_tables (void)
{
    unsigned int a, q;

    recip[0] = DDMAX;                        /* ar<16 never used; keep safe */
    for (a = 1; a <= RECIP_MAX; ++a) {
        q = ABSCALE / a;
        recip[a] = (q > DDMAX) ? DDMAX : (unsigned char)q;
    }

    /* slicelut[i] answers PROJK/perp for perp in {2i, 2i+1} (the low bit is
    ** dropped by the perp>>1 index); i==0 stands in for the clamped perp>=1. */
    for (a = 0; a < SLICE_N; ++a) {
        unsigned int perp = a ? (a << 1) : 1;
        q = PROJK / perp;
        if (q > MAXSLICE) q = MAXSLICE;
        if (q < 1) q = 1;
        slicelut[a] = (unsigned char)q;
        /* parallel table: the wall slice's screen row for that height, so
        ** cast_walls() skips the signed (VIEW_H - lh) / 2 per column
        ** (design 9.1 item 4). */
        vposlut[a] = (unsigned char)((VIEW_H - q) / 2);
    }
}

/* ------------------------------------------------------------------ */
/* Floor shading. The floor r rows below the horizon is PROJK/32/r      */
/* cells away, so its light must rise fast below the horizon and level  */
/* off near the player: light(r) = 48r / (r + 20), 0 at the horizon to  */
/* 31 at the bottom row. An ordered dither (4x4 Bayer matrix) turns     */
/* those steps into the three floor pens.                               */
/* ------------------------------------------------------------------ */

static void init_floor (void)
{
    static const unsigned char bayer[4][4] = {
        {  0,  8,  2, 10 },
        { 12,  4, 14,  6 },
        {  3, 11,  1,  9 },
        { 15,  7, 13,  5 }
    };
    unsigned char r, x, light, four;
    unsigned char* p = floor_img;

    for (r = 0; r < FLOOR_H; ++r) {
        light = (r * 48u) / (r + 20u);
        four = 0;                       /* the pattern repeats every 4 px */
        for (x = 0; x < 4; ++x)
            four = (four << 2) | (1 + ((light + bayer[r & 3][x]) >> 4));
        *p++ = FLOORT_LINE;
        memset (p, four, FLOORT_W / 4);
        p += FLOORT_W / 4;
        *p++ = 0;                       /* pad */
    }
    *p = 0;                             /* end of sprite */

    for (r = 0; r < FLOORT_N; ++r) {
        SCB_REHV_PAL* s = &floorscb[r];
        s->sprctl0   = BPP_2 | TYPE_NORMAL;
        s->sprctl1   = LITERAL | REHV;
        s->sprcoll   = NO_COLLIDE;
        s->data      = floor_img;
        s->hpos      = (int)r * FLOORT_W;
        s->vpos      = VIEW_CY;
        s->hsize     = 0x0100;
        s->vsize     = 0x0100;
        s->penpal[0] = (PEN_NONE << 4) | PEN_FLRDK;
        s->penpal[1] = (PEN_FLRMD << 4) | PEN_FLOOR;
        s->next      = (char*)(s + 1);  /* the last: project_enemies() */
    }
}

/* ------------------------------------------------------------------ */
/* Raycast the 80 wall columns into the chained wallscb[] + zbuf[].    */
/*                                                                     */
/* Second optimization pass (design 9.1/9.2):                          */
/*                                                                     */
/*  - The per-column ray quantities that depend only on the view ANGLE */
/*    (delta-distances and step directions) live in a cache rebuilt    */
/*    only when the player turns (rebuild_raycache). Walk-only frames  */
/*    skip the whole 32-bit camera-plane ramp, the small-ray clamps,   */
/*    the abs and both recip[] lookups for every column.               */
/*  - If neither the position nor the angle changed, the cast is       */
/*    skipped outright: zbuf[] and every wall SCB still hold exactly   */
/*    last frame's (correct) values.                                   */
/*  - The DDA inner loop is add/index/load/test only: flat map index   */
/*    stepped +/-1 or +/-16, no bounds tests (see the worldmap border  */
/*    invariant), and the hot scalars are __zeropage statics instead   */
/*    of cc65 stack-frame locals.                                      */
/*                                                                     */
/* Third pass (design 9.5 item 1): the 9.1 zp hoist missed this        */
/* function's own loop-carried locals - the column counter, the slice  */
/* pen and the running SCB pointer. They are __zeropage statics now    */
/* too (col/pen/wscb), so the per-column cstepX/cstepY loads, the      */
/* zbuf[] store and the three SCB field stores no longer go through    */
/* stack-relative pointer arithmetic. The old `side = 0; tex = 0;`     */
/* inits before the DDA walk were dead stores (the do/while assigns    */
/* both before any read) and are gone.                                 */
/*                                                                     */
/* The in-cell first-step is still a Suzy multiply, and no sprite is   */
/* launched here, so the math unit is exclusive.                       */
/* ------------------------------------------------------------------ */

/* Per-column ray cache, a pure function of ang (design 9.2 item 5).
** The step arrays store their signed values (+/-1, +/-16) as plain bytes
** in unsigned arrays (design 9.5 item 5): cc65 emits direct indexed
** loads AND stores (`lda/sta _cstepX,y`) only for unsigned-char arrays;
** signed-char arrays fall back to pointer arithmetic on both paths. The
** bytes are unchanged two's-complement values, and cast_walls() reads
** them back into signed zp vars before sign-testing. */
static unsigned char cddX[NCOL];    /* delta-distance per X cell        */
static unsigned char cddY[NCOL];    /* delta-distance per Y cell        */
static unsigned char cstepX[NCOL];  /* flat-map index step on X: +/-1   */
static unsigned char cstepY[NCOL];  /* flat-map index step on Y: +/-16  */

static int lastX, lastY;            /* position of the last full cast   */

/* Hot DDA scalars, hoisted to the zero page (design 9.1 item 4): file-
** scope __zeropage statics use the fast zp addressing modes instead of
** stack-frame locals. Plain scratch, only touched from the main loop.
** The third pass (design 9.5 item 1) added the loop-carried locals the
** 9.1 hoist missed - the wall loop's column counter, slice pen and
** running SCB pointer - which otherwise sit in the stack frame and turn
** every per-column array/SCB access into stack-relative pointer
** arithmetic. update_enemies()' running enemy pointer (item 3) is the
** same pattern; it is declared in the game-state section, ahead of use. */
static __zeropage__ unsigned int  sideX;
static __zeropage__ unsigned int  sideY;
static __zeropage__ unsigned int  perp;
static __zeropage__ unsigned int  pi;
static __zeropage__ unsigned char ddX;
static __zeropage__ unsigned char ddY;
static __zeropage__ unsigned char mi;
static __zeropage__ unsigned char mi0;
static __zeropage__ unsigned char fracX;
static __zeropage__ unsigned char fracY;
static __zeropage__ unsigned char tex;
static __zeropage__ unsigned char side;
static __zeropage__ unsigned char guard;
static __zeropage__ signed char   stepX;
static __zeropage__ signed char   stepYi;
static __zeropage__ unsigned char col;      /* column loop counter          */
static __zeropage__ unsigned char pen;      /* slice pen (material + shade) */
static __zeropage__ SCB_REHV_PAL* wscb;     /* running SCB pointer: walls in
                                            ** cast_walls, guards in
                                            ** project_enemies (9.5 item 4) */
static __zeropage__ unsigned char stmp;     /* byte step read routing, below*/

/* Camera-plane ramp scratch (design 9.5 item 5). The old 32-bit stack
** accumulators are split into a 16-bit integer part plus a 16-bit fraction
** stepped with an explicit carry. This is EXACTLY the same 16.16 arithmetic,
** not the declined design-8.4 narrowing: the carry propagates the fraction
** overflow into the integer part, reproducing the old accumulator's high
** word bit for bit, and only that high word was ever consumed (accX >> 16).
** Range is safe: |rampIX| <= |planeX| + ncol * (dAX >> 16) ~= 169 + 80 * 8,
** far inside int. All zp/BSS, so the turn-frame ramp carries no stack
** traffic. */
static __zeropage__ int  rayX, rayY;            /* dir + ramp offset        */
static __zeropage__ unsigned int arX, arY;      /* |rayX| / |rayY|          */
static __zeropage__ int  rampIX, rampIY;        /* ramp integer part        */
static __zeropage__ unsigned int rampFX, rampFY;/* ramp fraction (16 bit)   */
static __zeropage__ unsigned int nfr;           /* fraction-step temp       */
static int dIX, dIY;                            /* ramp step, integer part  */
static unsigned int dFX, dFY;                   /* ramp step, fraction part */

static void rebuild_raycache (void)
{
    long dAX = (long)planeX * camstep;
    long dAY = (long)planeY * camstep;
    dIX = (int)(dAX >> 16);
    dIY = (int)(dAY >> 16);
    dFX = (unsigned int)dAX;              /* low 16 bits; dAX = dIX<<16 + dFX */
    dFY = (unsigned int)dAY;
    rampIX = -planeX;                     /* accX started at -(planeX << 16) */
    rampIY = -planeY;
    rampFX = 0;
    rampFY = 0;

    for (col = 0; col < ncol; ++col) {
        rayX = dirX + rampIX;
        rayY = dirY + rampIY;
        if (rayX < 16 && rayX > -16) rayX = (rayX < 0) ? -16 : 16;
        if (rayY < 16 && rayY > -16) rayY = (rayY < 0) ? -16 : 16;

        arX = (rayX < 0) ? -rayX : rayX;
        arY = (rayY < 0) ? -rayY : rayY;
        if (arX > RECIP_MAX) arX = RECIP_MAX;
        if (arY > RECIP_MAX) arY = RECIP_MAX;
        /* Cache writes go through the zp stmp: cc65 emits a direct
        ** indexed store (`sta _cddX,y`) only for a plain unsigned-char
        ** value; a ternary or a recip[] load used in-line compiles to
        ** pointer-add + (ptr1). Values are exactly the old ones: the
        ** DDMAX-clamped reciprocals and the two's-complement steps. */
        stmp = recip[arX];              /* was ABSCALE !/ arX, DDMAX-clamped */
        cddX[col] = stmp;               /* frac*dd stays < 2^16             */
        stmp = recip[arY];
        cddY[col] = stmp;
        stmp = (rayX < 0) ? -1 : 1;
        cstepX[col] = stmp;
        stmp = (rayY < 0) ? -MAPW : MAPW;
        cstepY[col] = stmp;

        /* The old accX += dAX / accY += dAY, split at bit 16: step the
        ** fraction, then the integer part plus the fraction's carry.
        ** (The carry test is an `if`, not a value: cc65 inlines the
        ** compare+branch but would call boolult for `(nfr < rampFX)`
        ** used as arithmetic.) */
        nfr = rampFX + dFX;
        rampIX += dIX;
        if (nfr < rampFX) ++rampIX;
        rampFX = nfr;
        nfr = rampFY + dFY;
        rampIY += dIY;
        if (nfr < rampFY) ++rampIY;
        rampFY = nfr;
    }
}

static void cast_walls (void)
{
    if (raydirty) {
        rebuild_raycache ();
        raydirty = 0;
    } else if (posX == lastX && posY == lastY) {
        /* Idle skip (design 9.2 item 6): nothing the cast depends on     */
        /* changed, so zbuf[] and the wall SCBs are still exactly right.  */
        return;
    }
    lastX = posX;
    lastY = posY;

    /* Position-derived values shared by all 80 columns. */
    mi0   = (unsigned char)(((posY >> 8) << 4) | (posX >> 8));
    fracX = (unsigned char)posX;
    fracY = (unsigned char)posY;

    /* Running SCB pointer: &wallscb[col] would be a (software) multiply by
    ** sizeof(SCB_REHV_PAL) per column; ++wscb is a constant add. Kept in
    ** the zero page so the per-column SCB stores stay zp-relative. */
    wscb = wallscb;
    for (col = 0; col < ncol; ++col, ++wscb) {
        ddX    = cddX[col];
        ddY    = cddY[col];
        /* Read the byte steps through an unsigned-char temp: cc65 emits
        ** a direct indexed load (`lda _cstepX,y`) only when the read
        ** result is unsigned char; a signed result falls back to a
        ** pointer-add + ldaidx call per column. The byte value is
        ** unchanged (+/-1, +/-16), so the signed zp vars sign-test as
        ** before (design 9.5 item 1). */
        stmp   = (unsigned char)cstepX[col];
        stepX  = (signed char)stmp;
        stmp   = (unsigned char)cstepY[col];
        stepYi = (signed char)stmp;

        /* first-step distances: Suzy multiply, >>8 back to step units.
        ** 256u, not 256: (256 - fracX) is a signed int, and the product
        ** (up to 256 * 255) overflows int, so a signed multiply would
        ** sign-extend through the >> 8. */
        if (stepX < 0) sideX = (fracX !* ddX) >> 8;
        else           sideX = ((256u - fracX) !* ddX) >> 8;
        if (stepYi < 0) sideY = (fracY !* ddY) >> 8;
        else            sideY = ((256u - fracY) !* ddY) >> 8;

        /* DDA walk. No bounds tests: the worldmap border ring is solid   */
        /* wall (see the invariant at its definition), so every ray hits. */
        /* No side/tex init needed: the loop body assigns both before any */
        /* read, and it always runs at least once.                        */
        mi = mi0;
        guard = 40;
        do {
            if (sideX < sideY) { sideX += ddX; mi += stepX;  side = 0; }
            else               { sideY += ddY; mi += stepYi; side = 1; }
            tex = worldmap[mi];
            if (tex) break;
        } while (--guard);

        perp = (side == 0) ? (sideX - ddX) : (sideY - ddY);
        if (perp < 1) perp = 1;
        zbuf[col] = perp;

        pi = perp >> 1;                             /* was PROJK !/ perp   */
        if (pi >= SLICE_N) pi = SLICE_N - 1;        /* same clamped lh = 1 */

        /* two wall materials, lit for E/W faces, dark (+1) for N/S */
        pen = (tex >= 2) ? PEN_WALLB : PEN_WALLA;
        if (side == 1) ++pen;

        /* Invariant fields (sprctl0/1, sprcoll, data, hpos, hsize) are set
        ** once in main(); only these vary per frame. The vsize low byte is
        ** always zero (whole-pixel heights) and wallscb[] is BSS, so only
        ** the high byte is ever written (design 9.1 item 4). This store
        ** once miscompiled (member offset dropped - fixed in the compiler,
        ** see design/LYNX_MEMBER_ADDR_CAST_FIX_DESIGN.md); it doubles as a
        ** live regression canary for that fix. */
        wscb->vpos      = vposlut[pi];
        ((unsigned char*)&wscb->vsize)[1] = slicelut[pi];
        wscb->penpal[0] = (PEN_NONE << 4) | pen;
    }
}

/* ------------------------------------------------------------------ */
/* Project the billboard enemies into the draw list (far->near), clip  */
/* them against the walls and pick the shot's target. All Suzy fused-  */
/* multiply-divide projection happens here, so the later draw pass     */
/* launches sprites with the math unit idle.                           */
/*                                                                     */
/* Clipping is a matter of draw order (design 9.7): a wall column that */
/* is nearer than a guard is taller than it, so drawing the column     */
/* AFTER the guard hides exactly the part behind the wall. Columns are */
/* sorted into layers: layer 0 is drawn before all guards, layer k     */
/* after the k-th guard and before the next, nearer one. A column goes */
/* after the nearest guard that it covers. Neighbours mostly share a   */
/* layer and stay linked, only the joints between layers change.       */
/* ------------------------------------------------------------------ */

/* Draw-list build scratch (design 9.5 item 4). File scope instead of the
** old stack arrays/locals so the loops index them directly; the third
** pass also records each candidate's offsets and hurt frame ONCE (edx/
** edy/ehurt), so the projection pass never touches enemy[] again - the
** old second loop recomputed dx/dy from e->x/e->y and re-indexed
** enemy[order[i]] for the hurtflash. Only touched from the main loop. */
static int order[NENEMY], depth[NENEMY];    /* candidate set, far->near */
static int edx[NENEMY], edy[NENEMY];        /* its cached 8.8 offsets   */
static unsigned char ehurt[NENEMY];         /* its hurtflash snapshots  */
static __zeropage__ unsigned char di, dj, dn;
static unsigned char layer[NCOL];           /* draw layer of each column */
static SCB_REHV_PAL* tail[NENEMY + 1];      /* last SCB of each layer    */
static unsigned char joint[NCOL];           /* columns with a cut link    */
static unsigned char clipped;               /* layer[] is not all zero    */
static __zeropage__ unsigned int gdist;     /* guard shows where zbuf[] is
                                            ** at least this              */
static __zeropage__ unsigned int* zp;       /* running zbuf[] pointer     */
static __zeropage__ unsigned char c0, c1;   /* guard's columns, first and
                                            ** one past the last          */

/* Link the chain from the last floor tile to the gun: layer 0, guard 1,
** layer 1, guard 2, ... Pointer stores only (no Suzy access), so the all-
** math-before-the-single-launch contract still holds. */
static void link_chain (void)
{
    /* mend the links cut for the last frame */
    while (njoint) {
        wscb = &wallscb[joint[--njoint]];
        wscb->next = (char*)(wscb + 1);
    }

    floorscb[FLOORT_N - 1].next = (char*)&wallscb[0];
    tail[0] = &wallscb[ncol - 1];
    for (di = 0; di < draw_n; ++di)
        tail[di + 1] = &guardscb[di];

    if (clipped) {
        /* cut the run of columns wherever the layer changes */
        tail[0] = &floorscb[FLOORT_N - 1];
        dj = 0;                                 /* layer of the last column */
        wscb = wallscb;
        for (col = 0; col < ncol; ++col, ++wscb) {
            dn = layer[col];
            if (dn == dj) continue;
            if (col) {
                tail[dj] = wscb - 1;
                joint[njoint] = col - 1;
                ++njoint;
            }
            tail[dn]->next = (char*)wscb;
            dj = dn;
        }
        tail[dj] = wscb - 1;
    }

    for (di = 0; di < draw_n; ++di)
        tail[di]->next = (char*)&guardscb[di];
    tail[draw_n]->next = (char*)&gun_scb;
    gun_scb.next = flash_t ? (char*)&flash_scb : (char*)&hud_scb;
}

static void project_enemies (void)
{
    dn = 0;
    en = enemy;
    for (di = 0; di < NENEMY; ++di, ++en) {
        int dx, dy, depthC;
        if (!en->alive) continue;
        dx = en->x - posX;
        dy = en->y - posY;
        /* rotate into the view: fused muldivs, so the 8.8 products are
        ** full 32 bit ones without a software long multiply */
        depthC = (dx !* dirX !/ 256) + (dy !* dirY !/ 256);
        if (depthC <= 16) continue;                 /* behind camera */
        order[dn] = di;
        depth[dn] = depthC;
        edx[dn] = dx;
        edy[dn] = dy;
        ehurt[dn] = en->hurtflash;
        ++dn;
    }
    /* sort descending depth (draw far first) */
    for (di = 0; di + 1 < dn; ++di)
        for (dj = di + 1; dj < dn; ++dj)
            if (depth[dj] > depth[di]) {
                int t = depth[di]; depth[di] = depth[dj]; depth[dj] = t;
                t = order[di]; order[di] = order[dj]; order[dj] = t;
                t = edx[di]; edx[di] = edx[dj]; edx[dj] = t;
                t = edy[di]; edy[di] = edy[dj]; edy[dj] = t;
                t = ehurt[di]; ehurt[di] = ehurt[dj]; ehurt[dj] = (unsigned char)t;
            }

    if (clipped) {
        memset (layer, 0, sizeof (layer));
        clipped = 0;
    }
    target = NO_TARGET;
    draw_n = 0;
    wscb = guardscb;                  /* running guard-SCB pointer (zp scratch) */
    for (di = 0; di < dn; ++di) {
        int dx = edx[di];
        int dy = edy[di];
        int depthC = depth[di];
        int lat = (dy !* dirX !/ 256) - (dx !* dirY !/ 256);
        int projh = PROJH;                                   /* var so !*!/ fuses */
        int proj = lat !* projh !/ depthC;                   /* Suzy fused MDV */
        int sx  = SCREEN_W / 2 + proj;
        /* Billboard height: same reciprocal map as the wall slices, so the
        ** slicelut[] lookup replaces the last mid-frame Suzy divide (design
        ** 9.2 item 7; the VIEW_H clamp is baked into the table). The >>5
        ** index never overruns: depthC < 8192, so depthC>>5 < 256.        */
        int sh  = slicelut[(unsigned)depthC >> 5];  /* was PROJK !/ (depthC>>4) */
        int left = sx - (sh >> 1);
        int right = left + sh - 1;

        if (right < 0 || left >= SCREEN_W) continue;
        c0 = left < 0 ? 0 : (unsigned char)left >> colshift;
        c1 = right >= SCREEN_W ? ncol : ((unsigned char)right >> colshift) + 1;
        gdist = ((unsigned)depthC >> 4) + 1;

        /* find the first column where the guard shows; none: skip it */
        zp = &zbuf[c0];
        for (col = c0; col < c1; ++col, ++zp)
            if (*zp >= gdist) break;
        if (col == c1) continue;
        ++draw_n;

        /* draw the nearer wall columns after this guard */
        if (col != c0) {
            memset (layer + c0, draw_n, col - c0);
            clipped = 1;
        }
        for (++col, ++zp; col < c1; ++col, ++zp)
            if (*zp < gdist) {
                layer[col] = draw_n;
                clipped = 1;
            }

        /* If it shows under the crosshair it is the target. The nearest
        ** guard comes last and wins. */
        if (c0 < aim0) c0 = aim0;
        if (c1 > aim1) c1 = aim1;
        zp = &zbuf[c0];
        for (col = c0; col < c1; ++col, ++zp)
            if (*zp >= gdist) {
                target = (unsigned char)order[di];
                break;
            }

        wscb->data  = ehurt[di] ? guard_img2 : guard_img;
        wscb->hpos  = left;
        wscb->vpos  = (VIEW_H - sh) / 2;
        wscb->hsize = (unsigned)sh << 4;            /* 16px src -> sh */
        wscb->vsize = wscb->hsize;
        ++wscb;
    }

    link_chain ();
}

/* Status-bar glyph readouts (WV / SC / HP / EN). Gated on show_text. */
static void draw_hud_text (void)
{
    fmt2 (wave, hud_wave + 3);
    fmt3 (score, hud_score + 3);
    fmt3 ((unsigned)health, hud_hp + 3);
    fmt2 (alive_cnt, hud_left + 3);

    gfx_setcolor (PEN_TEXT);
    gfx_outtextxy (4, HUD_Y + 2, hud_wave);
    gfx_outtextxy (4, HUD_Y + 12, hud_score);
    gfx_setcolor (health <= 25 ? PEN_WARN : PEN_TEXT);
    gfx_outtextxy (110, HUD_Y + 2, hud_hp);
    gfx_setcolor (PEN_TEXT);
    gfx_outtextxy (110, HUD_Y + 12, hud_left);
}

static void draw (void)
{
    while (gfx_busy ()) {}

    /* No screen clear: the sky, floor and HUD-panel chain members are opaque
    ** and cover every row between them (design 9.1 item 1). */

    /* Per-frame field updates for chain members that are not touched by
    ** project_enemies() (no Suzy math here — just field/pointer stores). The
    ** gun kicks down on recoil; the face shows its hurt frame on faceflash. */
    gun_scb.vpos  = 58 + (gunkick ? 4 : 0);
    face_scb.data = faceflash ? face_img2 : face_img;

    /* One launch walks the whole master chain, back-to-front:
    ** sky -> floor -> walls -> [enemies] -> gun -> [flash] -> hud
    ** panel/edge/face. link_chain() has made the variable joints. */
    gfx_sprite (&sky_scb);
    if (flash_t) --flash_t;         /* flash was linked in for this frame */

    /* All glyph text (crosshair, HUD readouts, banners) is drawn last and
    ** gated on show_text so Opt 1 flips to a clean, glyph-free view. */
    if (show_text) {
        gfx_setcolor (PEN_TEXT);
        gfx_outtextxy (SCREEN_W / 2 - 4, VIEW_CY - 4, "+");   /* crosshair */

        draw_hud_text ();

        if (state == ST_OVER) {
            gfx_setcolor (PEN_WARN);
            gfx_outtextxy (44, 30, "GAME OVER");
            gfx_setcolor (PEN_TEXT);
            gfx_outtextxy (28, 44, "A = NEW GAME");
        } else if (state == ST_WIN) {
            gfx_setcolor (PEN_TEXT);
            gfx_outtextxy (32, 30, "WAVE CLEAR!");
            gfx_outtextxy (28, 44, "A = NEXT WAVE");
        }
    }

    gfx_updatedisplay ();
}

/* ------------------------------------------------------------------ */

void main (void)
{
    unsigned char i;

    gfx_init ();
    CLI ();
    while (gfx_busy ()) {}

    build_tables ();                /* reciprocal LUTs for cast_walls()   */
    init_floor ();                  /* floor shading and its SCBs         */

    /* Initialise every wall-SCB field that never changes; cast_walls()
    ** rewrites only vpos, the vsize high byte and penpal[0]. The hpos
    ** spacing and hsize depend on the Opt 2 quality setting and are
    ** (re)built by set_quality(); the chain links depend on which guards
    ** the columns cover and are made by link_chain(). */
    for (i = 0; i < NCOL; ++i) {
        SCB_REHV_PAL* s = &wallscb[i];
        s->sprctl0 = BPP_4 | TYPE_NORMAL;
        s->sprctl1 = LITERAL | REHV;
        s->sprcoll = NO_COLLIDE;
        s->data    = solid_img;
    }
    set_quality ();                 /* hpos/hsize for 80-col mode */

    /* Shared control/penpal bytes for the billboard SCBs (data/pos/size and
    ** the .next links are filled per frame by project_enemies()). */
    for (i = 0; i < NENEMY; ++i) {
        guardscb[i].sprctl0   = BPP_4 | TYPE_NORMAL;
        guardscb[i].sprctl1   = LITERAL | REHV;
        guardscb[i].sprcoll   = NO_COLLIDE;
        guardscb[i].penpal[0] = (PEN_NONE << 4) | PEN_EUNI;
        guardscb[i].penpal[1] = (PEN_ESKIN << 4) | PEN_NONE;
    }

    /* Static joints of the single master sprite chain (the whole frame is one
    ** gfx_sprite(&sky_scb) launch). Back-to-front z-order:
    **   sky -> floor -> walls -> [enemies] -> gun -> [flash]
    **       -> hud panel -> edge -> face
    ** A wall column that covers part of an enemy comes after it instead.
    ** Everything between the floor and the gun, and gun->{flash|hud}, is
    ** linked by link_chain(); the rest is fixed here and in init_floor(). */
    sky_scb.next   = (char*)&floorscb[0];
    flash_scb.next = (char*)&hud_scb;   /* only reached when flash is linked in */
    hud_scb.next   = (char*)&hudlt_scb;
    hudlt_scb.next = (char*)&face_scb;
    face_scb.next  = 0;                 /* end of chain */

    MIKEY.mstereo = 0x00;
    snd_silence (&MIKEY.channel_a);
    snd_silence (&MIKEY.channel_b);
    snd_silence (&MIKEY.channel_c);
    snd_silence (&MIKEY.channel_d);

    pal_init ();
    gfx_setpalette (pal);
    gfx_setframerate (60);
    gfx_setcollisiondetection (0);

    new_game ();
    prev_joy = 0;

    for (;;) {
        joy = (unsigned char)joy_read ();
        pressed = joy & (unsigned char)~prev_joy;
        prev_joy = joy;

        if (pressed & JOY_OPT1_MASK) show_text ^= 1;   /* clean-view toggle */
        if (pressed & JOY_OPT2_MASK) {                 /* quality toggle    */
            lowres ^= 1;
            set_quality ();
        }

        if (state == ST_PLAY) {
            update_player ();
            update_enemies ();
        } else if (pressed & JOY_BTN_1_MASK) {
            if (state == ST_WIN) {
                ++wave;
                spawn_wave ();
                state = ST_PLAY;
            } else {
                new_game ();
            }
        }

        cast_walls ();
        project_enemies ();
        sfx_update ();
        draw ();
    }
}
