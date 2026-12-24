/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/* game.h - level pack layout, thing and sector types, shared game variables */

#ifndef GAME_H
#define GAME_H

#include "../engine/umbra.h"
#include "state.h"
#include "audio.h"

/* Things. The first NSTAT come from the level (actors first), the rest are
** projectiles and effects. fast.s knows NTHING. */
#define NSTAT           70
#define NDYN            14
#define NTHING          (NSTAT + NDYN)

#define T_SOUP          1
#define T_MED           2
#define T_AMMO          3
#define T_KEY           4
#define T_SMG           5
#define T_THUR          6
#define T_RELIC         7
#define T_HALO          8
#define T_FIRE          16
#define T_BARREL        17
#define T_ACOLYTE       32
#define T_PENITENT      33
#define T_WARDEN        34
#define T_CANTOR        35
#define T_ROCKET        64
#define T_ORB           65
#define T_BOOM          66
#define T_PUFF          67
#define T_GIB           68

/* Sector types; arg in brackets */
#define SEC_DOOR        1               /* (open ceiling) */
#define SEC_LOCKED      2               /* the same, needs the fork */
#define SEC_SECRET      3               /* the same, looks like a wall */
#define SEC_LIFT        4               /* (other floor) goes there when boarded */
#define SEC_CRUSH       5               /* (low ceiling) */
#define SEC_PAD         6               /* (launch speed / 4) */
#define SEC_HURT        7               /* (damage) */
#define SEC_EXIT        8
#define SEC_FLICKER     9
#define SEC_PULSE       10              /* (depth) */
#define SEC_TRIGGER     11              /* (sector whose ceiling opens to its arg) */

struct level {
    unsigned char       px, py, ang;    /* cell, angle */
    unsigned char       nthings, nsec;
    unsigned char*      sky;
    unsigned char*      song;
    unsigned char       tex[16];        /* bank objects of the wall textures */
    char                name[20];
    unsigned            arena;
};

/* Actor and barrel states */
#define A_IDLE          0
#define A_CHASE         1
#define A_AIM           2
#define A_FIRE          3
#define A_PAIN          4
#define A_DIE           5
#define A_DEAD          6

/* game.c */
extern unsigned char    seen[128], lowdet, second;
extern unsigned         ticks;
#define TINT_GREY       0
#define TINT_RED        1
#define TINT_GOLD       2
#define TINT_BLACK      3
#define TINT_WHITE      4
void __fastcall__ tint (unsigned char kind, unsigned char amount);
extern struct level     lev;
extern unsigned char    sectype[UM_NSEC], secarg[UM_NSEC];
extern unsigned char    dt;             /* frames since the last picture, 1-8 */
extern unsigned char    over;           /* level ends: 1 done, 2 dead */
extern unsigned char    overtm;
#define OVER_DONE       1
#define OVER_DEAD       2
extern unsigned char    flash_red, flash_gold, god;     /* colour effects */
unsigned char rnd (void);
void __fastcall__ say (unsigned char hue, const char* text);
extern unsigned char    msgtm;

/* player.c */
extern int              pz;             /* feet, 1/64 of a height unit */
extern unsigned char    ang, haskey, muzzle, wdrop;
extern unsigned char    trig, shake, bump, refuse, lastsec, cool, prevopt;
extern int              pvz;
extern signed char      vf, vs;
#define NMOVE           28              /* moving sectors */
extern unsigned char    mv_s[], mv_st[], mv_tm[], mv_home[], nmove;
extern unsigned         noise;
extern unsigned char    bobs;           /* walk cycle */
void __fastcall__ player_move (unsigned joy);
void __fastcall__ player_fire (unsigned joy);
void __fastcall__ hurt_player (unsigned char damage);
void movers (void);

/* things.c */
extern unsigned char    th_type[], th_state[], th_tm[], th_dir[], th_hp[], th_z[];
extern int              th_x[], th_y[];
extern unsigned char    th_step[], nactors, aim, nfuse, nextdyn;
void things_move (void);
void things_draw (void);
void __fastcall__ hit_thing (unsigned char i, unsigned char damage);
unsigned char __fastcall__ spawn (unsigned char type, int x, int y, unsigned char z);
void __fastcall__ aim_dyn (unsigned char i, int vx, int vy, int vz);


/* text.s */
extern unsigned char    text_x __zeropage, text_y __zeropage, text_pen __zeropage;
void __fastcall__ text (const char* s);
void __fastcall__ number (unsigned char n);     /* three digits, larger */

/* raster.s: palettes of their own for the message line and the status bar */
#define HUE_GREY        0
#define HUE_GREEN       1               /* health */
#define HUE_CYAN        2               /* weapons, ammunition */
#define HUE_GOLD        3               /* key, relics, divinity */
#define HUE_ORANGE      4               /* warnings, and worse */
#define HUE_VIOLET      5               /* places */
#define HUE_RED         6               /* pain */
extern unsigned char    ras_on, ras_msg, ras_life;
void __fastcall__ ras_bar (unsigned char hue);
void ras_off (void);
void ras_show (void);

/* speech.s: lines of voice.h */
extern unsigned char    sp_on;
void sp_init (void);
void __fastcall__ speak (unsigned char line);
void sp_feed (void);
void sp_stop (void);
/* game.c: speaks unless something of a higher rank is being said */
#define RANK_CHOIR      1               /* and not again for a few seconds */
#define RANK_ITEM       2
#define RANK_NEWS       3
void __fastcall__ talk (unsigned char rank, unsigned char line);

/* stream.s: artwork read from the cart during play. Objects are in assets.h. */
extern unsigned char    st_tex[16];
void __fastcall__ st_init (unsigned char* cache);
unsigned char* __fastcall__ frame (unsigned char object);
void __fastcall__ fetch (void* dest, unsigned char object);

/* overlay.c: code that runs in the strip pool, loaded by game.c when needed */
void ov_start (void);
void ov_map (void);
unsigned char ov_pause (void);
unsigned char ov_continue (void);
void ov_boot (void);

/* fast.s */
extern int              nx __zeropage, ny __zeropage;
extern unsigned char    rad __zeropage, pfl __zeropage, pcl __zeropage;
extern unsigned char    nvis __zeropage, nnear __zeropage, lz __zeropage;
extern unsigned char    vis[], nearby[];
/* the thing at hand and what look() found out about it */
extern unsigned char    i __zeropage, t __zeropage;
extern int              tx __zeropage, ty __zeropage, ddx __zeropage, ddy __zeropage, ma __zeropage;
extern unsigned char    tz __zeropage, oct __zeropage, range __zeropage;
extern unsigned         dist __zeropage;
void __fastcall__ look (unsigned char thing);
void put (void);
unsigned char __fastcall__ within (unsigned char thing);        /* range of nx, ny */
int __fastcall__ mulq (int b);                                  /* (ma * b) >> 8 */
unsigned char cell (void);                                      /* map byte at nx, ny */
unsigned char probe (void);
void cull (void);
unsigned char __fastcall__ los (unsigned char thing);

#endif
