/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/*
** umbra.h - the Umbra 3D engine for the Atari Lynx.
**
** Textured walls, sectors with their own floor and ceiling heights (stairs,
** pits, ledges, lifts, doors that slide up, crushers), distance and sector
** lighting, open sky, and scaled billboards that walls and ledges hide pixel
** column by pixel column. Every pixel is painted by Suzy from ONE sprite chain.
** The design and its limits: design/LYNX_UMBRA_ENGINE_DESIGN.md.
**
** World: a 32 x 32 grid. Positions are 8.8 cells, angles 0-255, heights 0-255
** in 1/32 cell (= one wall texel). A map byte is a sector number (0-47) or,
** with bit 7 set, a solid wall whose low 4 bits pick the texture.
**
** INVARIANT: every border cell must be solid. Rays carry no bounds test.
**
** One frame:
**   set um_px / um_py / um_eye / um_hor;  um_look (angle) when it changed;
**   um_begin ();
**   for each thing: set um_t*;  um_sprite ();
**   um_draw (first_overlay_scb);          -- weapon, status bar, ...
*/

#ifndef UMBRA_H
#define UMBRA_H

#include <lynx/lynx.h>
#include <zeropage.h>

#define UM_VIEW_H       84              /* 3D rows; the overlay must cover the rest */
#define UM_HORIZON      42
#define UM_NCOL         80              /* ray columns, 2 pixels each */
#define UM_MAPW         32
#define UM_NSEC         48              /* sectors in the table */
#define UM_MAXSTRIPS    216             /* um_nstrips never exceeds this: a frame that
                                        ** reaches it has lost strips on the right */
#define UM_SOLID        0x80
#define UM_SKY          0               /* ceiling flat number of open sky */

/* um_tflags */
#define UM_MIRROR       0x80
#define UM_BRIGHT       0x40            /* ignore distance darkening */
#define UM_DARK(n)      (n)             /* 0-15 extra light levels down */

/* Camera (zero page) */
extern int           um_px __zeropage, um_py __zeropage;
extern int           um_dirx __zeropage, um_diry __zeropage;
extern unsigned char um_eye __zeropage, um_hor __zeropage;
extern unsigned char um_glow __zeropage;        /* brightens everything (muzzle flash) */

/* Billboard parameters: feet position, texel scale (0 = one texel per wall
** texel, else n/256 of that), frame and flags */
extern int            um_tx __zeropage, um_ty __zeropage;
extern unsigned char  um_tz __zeropage, um_tscale __zeropage, um_tflags __zeropage;
extern unsigned char* um_tframe __zeropage;
/* ... and results of um_sprite: screen columns covered, distance in 1/8 cell */
extern unsigned char  um_sx0 __zeropage, um_sx1 __zeropage, um_sidx __zeropage;

/* World */
extern unsigned char um_map[1024];
extern unsigned char um_secf[UM_NSEC], um_secc[UM_NSEC];          /* floor / ceiling height */
extern unsigned char um_secff[UM_NSEC], um_seccf[UM_NSEC];        /* floor / ceiling flat   */
extern unsigned char um_seclo[UM_NSEC], um_secup[UM_NSEC];        /* riser / drop texture   */
extern unsigned char um_secdk[UM_NSEC];                      /* darkness 0-7           */
extern unsigned char um_texlo[16], um_texhi[16];        /* texture addresses      */
                                                        /* (built with UM_STREAM, high byte 0
                                                        ** = fetch it: see texcol in umbra.s) */
extern unsigned char um_flatlo[8], um_flathi[8];        /* flat column addresses  */
extern unsigned char um_bgfloor, um_bgceil;             /* flats of the backdrop  */

extern unsigned char um_zb[UM_NCOL];    /* wall distance per column, 1/8 cell */
extern unsigned char um_nstrips;        /* wall strips in this frame          */
extern unsigned char* um_chain;
extern const void*    um_tail;

int __fastcall__ um_sin (unsigned char angle);  /* signed 8.8 */
int __fastcall__ um_cos (unsigned char angle);

void um_init (void);                    /* once, before anything else */
void __fastcall__ um_detail (unsigned char low);  /* 1: half the columns, faster */
                                        /* call it before um_cast, never between that
                                        ** and um_draw: it resizes strips already laid out */
void um_rays (void);
void um_cast (void);
unsigned char um_sprite (void);         /* nonzero if it reached the screen */
void um_link (void);

void __fastcall__ um_look (unsigned char angle);
void __fastcall__ um_setsky (unsigned char* image);  /* 128 x 52 at 3bpp, or 0 */
void um_begin (void);
void __fastcall__ um_draw (const void* overlay);

#endif
