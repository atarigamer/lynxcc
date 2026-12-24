/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/*
** state.h - what the two programs on the cart (front end and game) tell each
** other, at a fixed place above the level arena (exe.cfg), and the cart files.
*/

#ifndef STATE_H
#define STATE_H

struct state {
    unsigned      magic;                /* STATE_MAGIC once set up */
    unsigned char mode;                 /* how the game ended: MODE_ */
    unsigned char level;                /* 0-4 */
    unsigned char skill;                /* 0 Novice, 1 Vigil, 2 Martyrdom */
    unsigned char detail;               /* DETAIL_ */
    unsigned char sound, music;
    unsigned char health, rockets;      /* carried from level to level */
    unsigned char weapons, weapon;      /* bit per weapon, the one in hand */
    unsigned      score;
    unsigned char kills, nkills;        /* of the level just finished */
    unsigned char relics, nrelics;
    unsigned char secrets, nsecrets;
    unsigned      seconds;
    unsigned char deaths;
    unsigned char playing;              /* a game can be continued */
};

#define STATE           (*(struct state*)0xBDB8)
#define STATE_MAGIC     0x5043

#define MODE_BOOT       0
#define MODE_DONE       1               /* level finished */
#define MODE_QUIT       2

#define DETAIL_AUTO     0
#define DETAIL_LOW      1

#define FILE_FRONT      0
#define FILE_GAME       1
#define FILE_LEVEL      2               /* + level */
#define FILE_TITLE      7
#define FILE_ROCK       8
#define FILE_CHOIR      9
#define FILE_CANTOR     10
#define FILE_DAWN       11
#define FILE_OVERLAY    12
#define FILE_BANK       13              /* artwork read during play: stream.s */
#define FILE_VOICE      14              /* speech: speech.s */

extern unsigned char ARENA[];           /* from exe.cfg: packs and pictures */

/* chain.s */
void cart_init (void);
void __fastcall__ cart_open (unsigned char file);
void __fastcall__ cart_read (void* dest, unsigned len);
void __fastcall__ cart_exec (unsigned char file);       /* does not return */

#endif
