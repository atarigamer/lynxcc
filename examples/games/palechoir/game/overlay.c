/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/




/*
** overlay.c - code that is not needed while a frame is being built: loading a
** level, the map, the pause menu and "continue?". It is linked to run inside the engine's
** strip pool, above the 600 bytes the map image takes there; game.c reads it
** from the cart before each use and then has the engine set the pool up again.
*/

#include <string.h>
#include <lynx/gfx.h>
#include <lynx/joystick.h>
#include "game.h"
#include "assets.h"

#pragma code-name ("OVERLAY")
#pragma rodata-name ("OVLDATA")
#pragma data-name ("OVLDATA")

#define PENS    { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }

/* ---- loading ------------------------------------------------------------- */

static void load_level (void)
{
    static unsigned char k;
    static unsigned char* p;

    cart_open (FILE_LEVEL + STATE.level);
    /* the map and all the engine's tables follow each other in its memory */
    cart_read (um_map, 1024 + 7 * UM_NSEC + 16 * 2 + 8 * 2 + 2);
    cart_read (sectype, UM_NSEC);
    cart_read (secarg, UM_NSEC);
    cart_read (&lev, sizeof (lev));
    p = ARENA;                          /* the thing list, unpacked below */
    cart_read (p, NSTAT * 4);
    for (k = 0; k != NSTAT; ++k) {
        th_x[k] = (*p++ << 8) | 0x80;
        th_y[k] = (*p++ << 8) | 0x80;
        th_type[k] = *p++;
        th_dir[k] = *p++;
    }
    cart_read (ARENA, lev.arena);
    memcpy (st_tex, lev.tex, sizeof (st_tex));
    cart_open (FILE_VOICE);
    sp_init ();
    cart_open (FILE_BANK);
    st_init (ARENA + lev.arena);        /* all the rest is a cache */
}

static const unsigned char a_hp[4] = { 22, 36, 75, 250 };       /* acolyte, penitent, warden, Cantor */

static void things_start (void)
{
    static unsigned char d, n, alive;

    nactors = 0;
    nfuse = nextdyn = 0;
    alive = 0;
    aim = 255;
    n = lev.nthings;
    for (i = 0; i != NTHING; ++i) {
        th_state[i] = 0;
        if (i >= n) { th_type[i] = 0; continue; }
        /* the pack was read over these arrays: x, y, type, dir | skill << 4 */
        t = th_type[i];
        d = th_dir[i];
        if (t >= T_ACOLYTE) nactors = i + 1;
        if ((d >> 4) > STATE.skill) { th_type[i] = 0; continue; }
        th_dir[i] = d & 7;
        nx = th_x[i];
        ny = th_y[i];
        th_z[i] = um_secf[cell ()];
        th_step[i] = 0;
        th_tm[i] = i << 2;
        th_hp[i] = 10;
        if (t >= T_ACOLYTE) {
            th_hp[i] = a_hp[t - T_ACOLYTE];
            ++alive;
        }
        if (t == T_RELIC) ++STATE.nrelics;
    }
    STATE.nkills = alive;
}

void movers_start (void)
{
    static unsigned char x, y, s, k;
    static unsigned char* p;

    p = um_map;
    nmove = 0;
    for (y = 0; y != 32; ++y) {
        for (x = 0; x != 32; ++x) {
            s = *p++;
            if (s >= 64) continue;
            t = sectype[s];
            if (t == 0 || t == SEC_PAD || t == SEC_HURT || t == SEC_EXIT || t == SEC_TRIGGER) continue;
            for (k = 0; k != nmove; ++k) {
                if (mv_s[k] == s) break;
            }
            if (k != nmove || nmove == NMOVE) continue;
            mv_s[k] = s;
            mv_st[k] = 0;
            mv_tm[k] = k << 3;
            mv_home[k] = t == SEC_LIFT ? um_secf[s] : t >= SEC_FLICKER ? um_secdk[s] : um_secc[s];
            if (t == SEC_SECRET) ++STATE.nsecrets;
            ++nmove;
        }
    }
}

void player_start (void)
{
    um_px = (lev.px << 8) | 0x80;
    um_py = (lev.py << 8) | 0x80;
    nx = um_px;
    ny = um_py;
    lastsec = cell ();
    pz = um_secf[lastsec] << 6;
    ang = lev.ang;
    um_look (ang);
    pvz = 0;
    vf = vs = 0;
    haskey = muzzle = trig = bump = refuse = shake = 0;
    noise = 0;
    cool = 20;
    prevopt = 0xFF;
    wdrop = 40;
}

void ov_start (void)
{
    load_level ();
    memset (seen, 0, sizeof (seen));
    STATE.kills = STATE.relics = STATE.nrelics = STATE.secrets = STATE.nsecrets = 0;
    STATE.seconds = 0;
    over = overtm = flash_red = flash_gold = god = 0;
    ticks = 0;
    things_start ();
    movers_start ();
    player_start ();
}

/* ---- the map ----------------------------------------------------------------- */

extern unsigned char um_pool[];

static SCB_REHV_PAL map_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE, 0, um_pool, 32, 3, 0x0300, 0x0300, PENS
};

/* The map is one 32 x 32 sprite, built in the strip pool: the engine does not
** need it between frames, only its presets have to be put back. */
void ov_map (void)
{
    static unsigned char x, y, m, v, k, bit;
    static unsigned char* p;
    static unsigned c;
    static unsigned prev, now;

    prev = 0xFFFF;
    for (;;) {
        p = um_pool;
        c = 0;
        for (y = 0; y != 32; ++y) {
            *p++ = 18;
            for (x = 0; x != 32; ++x, ++c) {
                v = 0;
                bit = 1 << (x & 7);
                if (seen[c >> 3] & bit) {
                    m = um_map[c];
                    if (m >= 64) v = 9;
                    else {
                        k = sectype[m];
                        if (k == SEC_SECRET) v = 9;
                        else if (k == SEC_DOOR || k == SEC_LOCKED) v = 13;
                        else if (k == SEC_EXIT) v = 14;
                        else v = 2 + (um_secf[m] >> 5);
                    }
                }
                if (x == (unsigned)um_px >> 8 && y == (unsigned)um_py >> 8) v = (vbl & 16) ? 15 : 0;
                if (x & 1) *p++ |= v; else *p = v << 4;
            }
            *p++ = 0;
        }
        *p = 0;
        while (gfx_busy ()) ;
        gfx_clear ();
        gfx_sprite (&map_scb);
        gfx_updatedisplay ();
        now = joy_read ();
        if (now & ~prev) break;
        prev = now;
    }
}

/* ---- pause ------------------------------------------------------------------- */

static void __fastcall__ centred (unsigned char y, const char* s)
{
    text_x = 80 - strlen (s) * 3;
    text_y = y;
    text (s);
}

static const char* const on[2] = { "MUSIC  OFF", "MUSIC   ON" };
static const char* const so[2] = { "SOUND  OFF", "SOUND   ON" };
static const char* const de[2] = { "DETAIL AUTO", "DETAIL  LOW" };

unsigned char ov_pause (void)               /* 1 = give up */
{
    static unsigned now, prev, hit;
    static unsigned char row;
    prev = 0xFFFF;
    row = 0;
    text_pen = 15;
    tint (TINT_GREY, 0);
    for (;;) {
        while (gfx_busy ()) ;
        gfx_clear ();
        centred (12, lev.name);
        centred (34, "RESUME");
        centred (44, on[au_musicon]);
        centred (54, so[au_sfxon]);
        centred (64, de[STATE.detail]);
        centred (74, "LEAVE THE ROCK");
        text_x = 24;
        text_y = 34 + row * 10;
        text (">");
        gfx_updatedisplay ();
        now = joy_read ();
        hit = now & ~prev;
        prev = now;
        if (hit & 0x100) return 0;
        if ((hit & JOY_DOWN_MASK) && row < 4) { ++row; au_sfx (SFX_TICK); }
        if ((hit & JOY_UP_MASK) && row) { --row; au_sfx (SFX_TICK); }
        if (hit & (JOY_BTN_A_MASK | JOY_BTN_B_MASK)) {
            switch (row) {
                case 0: return 0;
                case 1: au_musicon ^= 1; STATE.music = au_musicon; break;
                case 2: au_sfxon ^= 1; STATE.sound = au_sfxon; break;
                case 3: STATE.detail ^= 1; break;
                case 4: return 1;
            }
            au_sfx (SFX_TICK);
        }
    }
}

/* ---- after a death ----------------------------------------------------------- */

static SCB_REHV_PAL dead_scb = {
    BPP_4 | TYPE_NORMAL, PACKED | REHV, NO_COLLIDE, 0, ARENA, 62, 12, 0x0200, 0x0200, PENS
};

unsigned char ov_continue (void)            /* 0 = back to the title */
{
    static unsigned now, prev, hit;
    static unsigned char yes, start;
    prev = 0xFFFF;
    yes = 1;
    start = vbl;
    tint (TINT_BLACK, 8);
    fetch (ARENA, B_FACE + 6);              /* the level is loaded again anyway */
    for (;;) {
        while (gfx_busy ()) ;
        gfx_clear ();
        gfx_sprite (&dead_scb);
        text_pen = 15;
        centred (56, "CONTINUE?");
        centred (72, "YES");
        centred (82, "NO");
        text_x = 60;
        text_y = yes ? 72 : 82;
        text (">");
        gfx_updatedisplay ();
        while (gfx_busy ()) ;
        ras_show ();                            /* the face has the colours of the bar */
        now = joy_read ();
        hit = now & ~prev;
        prev = now;
        if ((unsigned char)(vbl - start) < 40 && start) continue;   /* still firing */
        start = 0;
        if (hit & (JOY_UP_MASK | JOY_DOWN_MASK)) { yes ^= 1; au_sfx (SFX_TICK); }
        if (hit & (JOY_BTN_A_MASK | JOY_BTN_B_MASK)) { au_sfx (SFX_TICK); return yes; }
    }
}

/* Once, when the program starts */
void ov_boot (void)
{
    if (STATE.magic != STATE_MAGIC) {           /* started without the front end */
        memset (&STATE, 0, sizeof (STATE));
        STATE.magic = STATE_MAGIC;
        STATE.skill = 1;
        STATE.level = 0;
        STATE.health = 100;
        STATE.weapons = 1;
        STATE.sound = STATE.music = 1;
    }
    au_sfxon = STATE.sound;
    au_musicon = STATE.music;
}
