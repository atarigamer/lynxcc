/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/


/*
** player.c - the player: movement with steps, falls and jump pads, weapons,
** and the moving sectors (doors, lifts, crushers, lights).
*/

#include <lynx/joystick.h>
#include "game.h"
#include "voice.h"

int             pz;
unsigned char   ang, haskey, muzzle, wdrop, trig, shake, bobs;
unsigned char   bump;                   /* height still to climb on screen */
unsigned char   refuse, lastsec, cool, prevopt;
int             pvz;                     /* 1/64 unit per frame */
signed char     vf, vs;                 /* speed forward and sideways */
unsigned        noise;

static unsigned char    turning, hurttm, crouch;
static unsigned char    k __zeropage, s __zeropage, h __zeropage, a __zeropage, z __zeropage;

#define RADIUS          56
#define BODY            20
#define EYE             17
#define STEP            10
#define GRAVITY         9

void __fastcall__ hurt_player (unsigned char d)
{
    if (god || over) return;
    if (STATE.skill == 0) d -= d >> 2;
    else if (STATE.skill == 2) d += d >> 1;
    if (d >= STATE.health) {
        STATE.health = 0;
        over = OVER_DEAD;
        overtm = 150;
        flash_red = 60;
        au_sfx (SFX_DIE);
        return;
    }
    STATE.health -= d;
    d += 12;
    if (d > flash_red) flash_red = d > 40 ? 40 : d;
    au_sfx (SFX_HURT);
}

/* May the player stand at nx, ny? */
static unsigned char free_at (void)
{
    rad = RADIUS;
    if (!probe ()) return 0;
    z = pz >> 6;
    if (pfl > z + STEP) return 0;
    if (pfl > z) z = pfl;
    if (pcl < z + BODY) return 0;
    range = 100;
    for (k = 0; k != nnear; ++k) {
        i = nearby[k];
        t = th_type[i];
        if (t < T_FIRE || t >= T_ROCKET || th_state[i] >= A_DIE) continue;
        if (th_z[i] > z + BODY || z > th_z[i] + 30) continue;
        if (!within (i)) continue;
        /* in the way, unless this is a step out of it */
        look (i);
        if (nx != um_px) {
            if ((nx > um_px) == (ddx < 0)) return 0;
        } else if ((ny > um_py) == (ddy < 0)) return 0;
    }
    return 1;
}

static void __fastcall__ slide_x (int m)
{
    nx = um_px + m;
    ny = um_py;
    if (m && free_at ()) um_px = nx;
}

static void __fastcall__ slide_y (int m)
{
    nx = um_px;
    ny = um_py + m;
    if (m && free_at ()) um_py = ny;
}

static signed char __fastcall__ ease (signed char v, signed char want)
{
    unsigned char k = dt + dt;
    if (v < want) { v += k; if (v > want) v = want; }
    else if (v > want) { v -= k; if (v < want) v = want; }
    return v;
}

static void __fastcall__ open_door (unsigned char s);

void __fastcall__ player_move (unsigned joy)
{
    static signed char want;
    static int f, r, x;

    /* turning starts slow so that aiming is possible, then speeds up */
    if (!(joy & JOY_BTN_B_MASK) && (joy & (JOY_LEFT_MASK | JOY_RIGHT_MASK))) {
        turning += dt;
        if (turning > 24) turning = 24;
        t = turning < 7 ? dt : turning < 14 ? dt + (dt >> 1) : dt + dt;
        ang = (joy & JOY_LEFT_MASK) ? ang - t : ang + t;
        um_look (ang);
    } else {
        turning = 0;
    }
    want = 0;
    if (joy & JOY_UP_MASK) want = 15;
    if (joy & JOY_DOWN_MASK) want = -11;
    vf = ease (vf, want);
    want = 0;
    if (joy & JOY_BTN_B_MASK) {
        if (joy & JOY_LEFT_MASK) want = -12;
        if (joy & JOY_RIGHT_MASK) want = 12;
    }
    vs = ease (vs, want);
    if (vf || vs) {
        f = vf * (signed char)dt;
        r = vs * (signed char)dt;
        ma = um_dirx;
        x = mulq (f);
        r = mulq (r);                   /* the sideways part of y, for later */
        ma = um_diry;
        f = mulq (f);
        x -= mulq (vs * (signed char)dt);
        slide_x (x);
        slide_y (f + r);
        bobs += dt * 5;
    }
    if (refuse) refuse = refuse > dt ? refuse - dt : 0;

    /* doors open when walked into */
    if (vf > 0) {
        nx = um_px + um_dirx - (um_dirx >> 2);
        ny = um_py + um_diry - (um_diry >> 2);
        s = cell ();
        if (s < 64) {
            t = sectype[s];
            if (t >= SEC_DOOR && t <= SEC_SECRET) {
                if (t == SEC_LOCKED && !haskey) {
                    if (!refuse) {
                        say (HUE_ORANGE, "IT WANTS THE FORK");
                        talk (RANK_NEWS, V_LOCKED);
                        au_sfx (SFX_REFUSE);
                        refuse = 90;
                    }
                } else {
                    open_door (s);
                }
            }
        }
    }

    /* height */
    nx = um_px;
    ny = um_py;
    rad = RADIUS;
    probe ();
    s = cell ();
    f = pfl << 6;
    if (pz > f) {                       /* in the air */
        pvz -= GRAVITY * dt;
        pz += pvz * dt;
        if (pz <= f) {
            if (pvz < -260) { bump = 0; crouch = 6; }
            pz = f;
            pvz = 0;
        } else {
            r = (pcl - BODY) << 6;
            if (pz > r) { pz = r; if (pvz > 0) pvz = 0; }
        }
    } else if (pz < f) {                /* a step up, or a lift under the feet */
        bump += (f - pz) >> 6;
        pz = f;
        pvz = 0;
    }
    if (pz == f) {
        t = sectype[s];
        if (t == SEC_PAD && um_secf[s] == pfl) {
            pvz = secarg[s] << 2;
            pz += pvz * 2;
            au_sfx (SFX_PAD);
        } else if (t == SEC_HURT && um_secf[s] == pfl) {
            if (hurttm > dt) hurttm -= dt;
            else { hurttm = 30; hurt_player (secarg[s]); }
        }
    }
    if (s != lastsec) {
        lastsec = s;
        t = sectype[s];
        if (t == SEC_EXIT) {
            if (!over) { over = OVER_DONE; overtm = 40; au_sfx (SFX_PAD); }
        } else if (t == SEC_TRIGGER) {
            sectype[s] = 0;
            trig = secarg[s];
            say (HUE_ORANGE, "SOMETHING STIRS");
            talk (RANK_NEWS, V_STIRS);
            au_sfx (SFX_SIGHT);
            noise = 90;
        }
    }

    /* the eye follows a step smoothly, and bobs */
    if (bump) {
        t = dt + (dt >> 1);
        bump = bump > t ? bump - t : 0;
        if (bump > 20) bump = 20;
    }
    z = (pz >> 6) + EYE - bump;
    if (crouch) { crouch = crouch > dt ? crouch - dt : 0; z -= crouch; }
    if (vf || vs) z += um_sin (bobs) >> 7;
    if (over == OVER_DEAD) z = (pz >> 6) + 5 + (overtm >> 4);
    if (z > pcl - 3) z = pcl - 3;
    um_eye = z;
    um_hor = UM_HORIZON;
    if (shake) {
        shake = shake > dt ? shake - dt : 0;
        um_hor += (rnd () & 3) - 1;
    }
}

/* ---- weapons ---------------------------------------------------------- */

static const unsigned char period[3] = { 17, 7, 50 };

void __fastcall__ player_fire (unsigned joy)
{
    static unsigned char w;
    static int d;

    if (muzzle) muzzle = muzzle > dt ? muzzle - dt : 0;
    if (wdrop) wdrop = wdrop > dt + dt ? wdrop - dt - dt : 0;
    cool = cool > dt ? cool - dt : 0;
    if (noise) noise = noise > dt ? noise - dt : 0;
    w = STATE.weapon;
    if ((unsigned char)joy & JOY_OPT1_MASK) {
        if (!prevopt) {
            prevopt = 1;
            do {
                if (++w == 3) w = 0;
            } while (!(STATE.weapons & (1 << w)) || (w == 2 && !STATE.rockets));
            if (w != STATE.weapon) { STATE.weapon = w; wdrop = 40; cool = 14; }
            return;
        }
    } else {
        prevopt = 0;
    }
    if (!(joy & JOY_BTN_A_MASK)) return;
    if (cool) return;
    noise = 60;
    muzzle = 5;
    cool = period[w];
    if (w == 2) {
        z = um_eye - 5;
        i = spawn (T_ROCKET, um_px + (um_dirx >> 2), um_py + (um_diry >> 2), z);
        if (i) {
            d = 0;                      /* slope towards whatever is aimed at */
            if (aim != 255) {
                d = (int)th_z[aim] + 14 - z;
                w = um_sidx;            /* things_draw leaves the target's distance here */
                if (w < 4) w = 4;
                d = (d << 6) / (int)w;  /* it flies 1/8 cell in 1 frame */
            }
            aim_dyn (i, um_dirx >> 3, um_diry >> 3, d);
        }
        au_sfx (SFX_BOOM);
        if (--STATE.rockets == 0) { STATE.weapon = (STATE.weapons & 2) ? 1 : 0; wdrop = 40; }
        return;
    }
    au_sfx (w);                         /* SFX_PISTOL, SFX_SMG */
    if (aim != 255) {
        hit_thing (aim, (w ? 8 : 12) + (rnd () & 7));
    } else if (um_zb[40] < 100) {       /* dust off the wall */
        d = um_zb[40];
        if (d > 2) d -= 2;
        ma = d << 5;
        spawn (T_PUFF, um_px + mulq (um_dirx), um_py + mulq (um_diry), um_eye - 2);
    }
}

/* ---- moving sectors --------------------------------------------------- */

unsigned char mv_s[NMOVE], mv_st[NMOVE], mv_tm[NMOVE], mv_home[NMOVE], nmove;

static void __fastcall__ open_door (unsigned char s)
{
    for (k = 0; k != nmove; ++k) {
        if (mv_s[k] == s) {
            if (mv_st[k] == 0) {
                if (sectype[s] == SEC_SECRET) {
                    sectype[s] = SEC_DOOR;
                    ++STATE.secrets;
                    say (HUE_VIOLET, "A HIDDEN WAY");
                    talk (RANK_NEWS, V_HIDDEN);
                }
                au_sfx (SFX_DOOR);
            }
            if (mv_st[k] != 2) mv_st[k] = 1;
            return;
        }
    }
}

/* Is anybody in or next to sector s? */
static unsigned char busy (void)
{
    static unsigned char n;

    if (lastsec == s) return 1;
    for (n = 0; n != 4; ++n) {
        nx = um_px;
        ny = um_py;
        if (n == 0) nx += 90;
        else if (n == 1) nx -= 90;
        else if (n == 2) ny += 90;
        else ny -= 90;
        if (cell () == s) return 1;
    }
    for (n = 0; n != nactors; ++n) {
        if (!th_type[n]) continue;
        nx = th_x[n];
        ny = th_y[n];
        if (cell () == s) return 1;
    }
    return 0;
}

void movers (void)
{
    if (trig) {
        h = um_secc[trig] + dt;
        if (h >= secarg[trig]) { h = secarg[trig]; um_secc[trig] = h; trig = 0; }
        else um_secc[trig] = h;
    }
    for (k = 0; k != nmove; ++k) {
        s = mv_s[k];
        t = sectype[s];
        a = secarg[s];
        if (t <= SEC_SECRET) {
            if (mv_st[k] == 0) continue;
            h = um_secc[s];
            if (mv_st[k] == 1) {                /* opening */
                h += dt;
                if (h >= a) { h = a; mv_st[k] = 2; mv_tm[k] = 150; }
                um_secc[s] = h;
            } else if (mv_st[k] == 2) {         /* open */
                if (mv_tm[k] > dt) mv_tm[k] -= dt;
                else if (busy ()) mv_tm[k] = 60;
                else mv_st[k] = 3;
            } else {                            /* closing */
                if (busy ()) { mv_st[k] = 1; continue; }
                if (h <= mv_home[k] + dt) { h = mv_home[k]; mv_st[k] = 0; }
                else h -= dt;
                um_secc[s] = h;
            }
        } else if (t == SEC_LIFT) {
            /* on board; a foot may still be on ground a little higher */
            h = lastsec == s && (unsigned char)((unsigned char)(pz >> 6) - um_secf[s]) < 4;
            if (mv_st[k] == 0) {                /* at home; leaves half a second after boarding */
                if (!h) mv_tm[k] = 30;
                else if (mv_tm[k] > dt) mv_tm[k] -= dt;
                else { mv_st[k] = 1; au_sfx (SFX_DOOR); }
                continue;
            }
            if (mv_st[k] == 2) {
                if (h) mv_tm[k] = 90;
                else if (mv_tm[k] > dt) mv_tm[k] -= dt;
                else mv_st[k] = 3;
                continue;
            }
            t = mv_st[k] == 1 ? a : mv_home[k];
            a = um_secf[s];
            if (a < t) { a += dt; if (a > t) a = t; }
            else if (a > t) { a = a > t + dt ? a - dt : t; }
            um_secf[s] = a;
            if (h) pz = a << 6;
            if (a == t) { mv_st[k] = mv_st[k] == 1 ? 2 : 0; mv_tm[k] = 90; }
        } else if (t == SEC_CRUSH) {
            h = um_secc[s];
            if (mv_st[k] == 0) {                /* up, waiting */
                if (mv_tm[k] > dt) mv_tm[k] -= dt;
                else mv_st[k] = 1;
            } else if (mv_st[k] == 1) {         /* coming down hard */
                a += dt + dt;
                if (h > a) {
                    h -= dt + dt;
                    if (lastsec == s && h < (unsigned char)(pz >> 6) + BODY) {
                        hurt_player (25);
                        mv_st[k] = 2;
                        continue;
                    }
                    um_secc[s] = h;
                } else {
                    mv_st[k] = 2;
                }
            } else {                            /* rising */
                h += dt >> 1 ? dt >> 1 : 1;
                if (h >= mv_home[k]) { h = mv_home[k]; mv_st[k] = 0; mv_tm[k] = 60; }
                um_secc[s] = h;
            }
        } else if (t == SEC_FLICKER) {
            if (mv_tm[k] > dt) { mv_tm[k] -= dt; continue; }
            mv_tm[k] = 4 + (rnd () & 31);
            um_secdk[s] = mv_home[k] + ((rnd () & 3) ? 0 : 3);
        } else {                                /* SEC_PULSE */
            mv_tm[k] += dt;
            h = mv_tm[k];
            if (h & 0x80) h = ~h;
            um_secdk[s] = mv_home[k] + ((h * a) >> 7);
        }
    }
}
