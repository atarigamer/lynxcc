/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/* audio.h - tune player and sound effects, see audio.s */

#ifndef AUDIO_H
#define AUDIO_H

#include <zeropage.h>

#define SFX_PISTOL      0
#define SFX_SMG         1
#define SFX_BOOM        2
#define SFX_DOOR        3
#define SFX_PICKUP      4
#define SFX_HURT        5
#define SFX_HIT         6
#define SFX_DIE         7
#define SFX_SIGHT       8
#define SFX_RIFLE       9
#define SFX_ORB         10
#define SFX_PAD         11
#define SFX_REFUSE      12
#define SFX_TICK        13
#define SFX_BELL        14

extern unsigned char vbl __zeropage;            /* counts video frames */
extern unsigned char au_sfxon, au_musicon;

void au_init (void);
void __fastcall__ au_song (const void* song);
void __fastcall__ au_sfx (unsigned char n);

#endif
