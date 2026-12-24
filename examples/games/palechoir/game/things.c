/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/


/*
** things.c - everything that is not the building: the choir, their shots,
** pick-ups, barrels and effects. Structure of arrays, indexed by one byte.
*/

#include "game.h"
#include "voice.h"
#include "assets.h"

unsigned char   th_type[NTHING], th_state[NTHING], th_tm[NTHING], th_dir[NTHING], th_hp[NTHING], th_z[NTHING];
int             th_x[NTHING], th_y[NTHING];
unsigned char   th_step[NTHING];        /* actors: which foot; thinks to dodge in the high nibble */
static int      dy_vx[NDYN], dy_vy[NDYN], dy_vz[NDYN], dy_z[NDYN];

unsigned char   nactors, aim, nfuse, nextdyn;
static unsigned char turn, aimdist;

/* Scratch of the inner loops; look() and friends share i, t, tx ... (fast.s) */
static unsigned char k __zeropage, n __zeropage, st __zeropage, r __zeropage, v __zeropage;
static unsigned char sk __zeropage, ek __zeropage;
static int vx __zeropage, vy __zeropage, vz __zeropage;

/* acolyte, penitent, warden, Cantor */
static const unsigned char a_speed[4]  = { 5, 10, 5, 6 };
static const unsigned char a_range[4]  = { 11, 0, 12, 14 };     /* cells; 0 = melee */
static const unsigned char a_chance[4] = { 70, 0, 90, 150 };    /* of 256, per think */
static const unsigned char a_pain[4]   = { 200, 120, 80, 12 };
static const unsigned char a_scale[4]  = { 166, 166, 172, 230 };
static const unsigned char a_score[4]  = { 10, 15, 30, 250 };

static unsigned char* const it_frame[9] = {
    0, 0, 0, 0, it_key, it_smg, it_thur, it_relic, 0     /* 0: read from the cart */
};
static unsigned char* const fx_frame[5] = { fx_orb, fx_orb, 0, fx_puff, fx_gib };
static const unsigned char fx_life[5] = { 200, 200, 18, 8, 50 };

/* A free projectile or effect slot, 0 if there is none. */
unsigned char __fastcall__ spawn (unsigned char type, int x, int y, unsigned char z)
{
    for (sk = NSTAT + NDYN; sk != NSTAT; ) {
        --sk;
        if (!th_type[sk]) {
            th_type[sk] = type;
            th_x[sk] = x;
            th_y[sk] = y;
            th_z[sk] = z;
            th_tm[sk] = fx_life[type - T_ROCKET];
            th_state[sk] = 0;
            aim_dyn (sk, 0, 0, 0);
            dy_z[sk - NSTAT] = z << 6;
            return sk;
        }
    }
    return 0;
}

void __fastcall__ aim_dyn (unsigned char s, int x, int y, int z)
{
    s -= NSTAT;
    dy_vx[s] = x;
    dy_vy[s] = y;
    dy_vz[s] = z;
}

static void __fastcall__ gibs (unsigned char s)
{
    static unsigned char c;
    c = 5;
    do {
        if (spawn (T_GIB, th_x[s], th_y[s], th_z[s] + 12)) {
            aim_dyn (sk, (signed char)rnd () >> 3, (signed char)rnd () >> 3, 60 + rnd ());
        }
    } while (--c);
}

void __fastcall__ hit_thing (unsigned char s, unsigned char dmg)
{
    static unsigned char a;

    if (th_state[s] >= A_DIE) return;
    a = th_type[s];
    if (a == T_BARREL) {
        if (!th_state[s]) { th_state[s] = 1; th_tm[s] = 6; ++nfuse; }
        return;
    }
    if (a < T_ACOLYTE || a > T_CANTOR) return;
    a -= T_ACOLYTE;
    if (a == 3) dmg = (dmg + 1) >> 1;           /* the Cantor is made of sterner stuff */
    if (th_hp[s] <= dmg) {
        STATE.score += a_score[a];
        ++STATE.kills;
        th_state[s] = A_DIE;
        th_tm[s] = 12;
        if (a == 3) {
            th_tm[s] = 60;
            overtm = 220;
            over = OVER_DONE;
            au_song (0);
            au_sfx (SFX_BELL);
            shake = 120;
            talk (RANK_NEWS, V_CANTOR3);
            return;
        }
        au_sfx (SFX_DIE);
        if (dmg > 45) {
            th_type[s] = 0;
            gibs (s);
            say (HUE_ORANGE, "ASHES TO ASHES");
            talk (RANK_ITEM, V_ASHES);
        } else {
            talk (RANK_CHOIR, V_ACOLYTE + 2 + (a << 2) + (rnd () & 1));
        }
        return;
    }
    th_hp[s] -= dmg;
    if (rnd () < a_pain[a]) {
        th_state[s] = A_PAIN;
        th_tm[s] = 12;
        au_sfx (SFX_HIT);
    } else if (th_state[s] == A_IDLE) {
        th_state[s] = A_CHASE;
    }
}

/* Blows up slot s, which must be a dynamic thing or a barrel. */
static void __fastcall__ explode (unsigned char s)
{
    static unsigned char h;

    look (s);
    nx = tx;
    ny = ty;
    th_type[s] = 0;
    spawn (T_BOOM, tx, ty, tz > 12 ? tz - 12 : 0);
    au_sfx (SFX_BOOM);
    shake = 14;
    if (dist < 0x1C0) hurt_player (44 - (unsigned char)(dist >> 4));
    for (ek = 0; ek != lev.nthings; ++ek) {
        if (th_type[ek] < T_BARREL) continue;
        for (h = 0, range = 100; h != 3; ++h) {         /* rings of 0.4, 0.9 and 2 cells */
            if (h == 1) range = 230;
            if (h < 2 ? within (ek) : (unsigned char)((th_x[ek] >> 8) - (nx >> 8) + 2) < 5
                                      && (unsigned char)((th_y[ek] >> 8) - (ny >> 8) + 2) < 5) {
                hit_thing (ek, h == 0 ? 100 : h == 1 ? 70 : 40);
                break;
            }
        }
    }
}

/* ---- the choir ---------------------------------------------------------- */

static void shoot (void)
{
    static unsigned char d;

    look (i);
    if (t == T_ACOLYTE) {
        au_sfx (SFX_RIFLE);
        /* far shots miss more often */
        if ((rnd () | 32) > (unsigned char)(dist >> 4)) hurt_player (4 + (rnd () & 7));
        return;
    }
    if (t == T_PENITENT) {
        if (dist < 0x160 && (unsigned char)(tz + 24) > (unsigned char)(pz >> 6)) hurt_player (8 + (rnd () & 7));
        return;
    }
    /* an orb: straight at the camera, 24/256 cell a frame */
    au_sfx (SFX_ORB);
    d = dist >> 4;                              /* 1/16 cells */
    if (d < 8) d = 8;
    vx = ddx / d;                               /* 16 * unit vector */
    vy = ddy / d;
    vz = (um_eye - 20 - tz) * 96 / d;
    n = 1;
    if (t == T_CANTOR) {                /* a fan of three, of five once wounded */
        n = th_hp[i] < 120 ? 5 : 3;
        if (STATE.skill == 0) n -= 1;
    }
    do {
        if (!spawn (T_ORB, tx + vx * 6, ty + vy * 6, tz + 14)) break;
        --n;
        /* the Cantor's come as a fan */
        ma = n == 0 ? 0 : n == 1 ? 96 : n == 2 ? -96 : n == 3 ? 192 : -192;
        aim_dyn (sk, vx + (vx >> 1) - mulq (vy), vy + (vy >> 1) + mulq (vx), vz);
    } while (n);
}

static const signed char stepx[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };

static unsigned char walk_ahead (void)
{
    static signed char m;

    look (i);
    if (dist < 0xB0) return 1;                  /* close enough: stay, but stay facing */
    k = th_dir[i];
    m = a_speed[t - T_ACOLYTE] * dt;
    if (k & 1) m -= m >> 2;
    v = stepx[k];
    nx = tx;
    ny = ty;
    if (v == 1) nx += m; else if (v) nx -= m;
    v = stepx[(k - 2) & 7];
    if (v == 1) ny += m; else if (v) ny -= m;
    rad = 60;
    if (!probe ()) return 0;
    if (pfl > tz + 10 || pfl + 26 < tz || pcl < pfl + 24) return 0;
    if (sectype[cell ()] == SEC_HURT) return 0;
    tx = nx;
    ty = ny;
    tz = pfl;
    put ();
    return 1;
}

/* Two lines of each kind; talk () sees to it that they do not chatter. */
static void chant (void)
{
    talk (RANK_CHOIR, V_ACOLYTE + ((t - T_ACOLYTE) << 2) + (rnd () & 1));
}

static void think (void)
{
    static unsigned char sees;

    look (i);
    if (dist > 0x0F00) return;
    lz = tz + 18;
    if (um_eye > lz) lz = um_eye;
    sees = los (i);
    if (th_state[i] == A_IDLE) {
        if (noise && dist < 0x500) sees = 1;
        else if (sees && ((oct - th_dir[i] + 2) & 7) > 4 && dist > 0x200) return;       /* back turned */
        if (!sees) return;
        th_state[i] = A_CHASE;
        if (!(rnd () & 1)) au_sfx (SFX_SIGHT);
        chant ();
    }
    r = rnd ();
    if (r < 20 && dist < 0x800) chant ();
    if (th_step[i] & 0xF0) {
        th_step[i] -= 0x10;
    } else {
        v = oct;
        if (sees && t != T_PENITENT && dist < 0x280) {  /* sidestep, do not close in */
            v += (r & 1) ? 2 : 6;
            th_step[i] |= 0x20;
        } else if ((r & 0x60) == 0) {                   /* weave */
            v += (r & 2) ? 1 : 7;
            th_step[i] |= 0x10;
        }
        th_dir[i] = v & 7;
    }
    if (!sees) return;
    v = t - T_ACOLYTE;
    if (a_range[v] ? (unsigned char)(dist >> 8) < a_range[v] && rnd () < a_chance[v] + (STATE.skill << 5)
                   : dist < 0x130) {
        th_dir[i] = oct;
        th_state[i] = A_AIM;
        th_tm[i] = t == T_PENITENT || STATE.skill == 2 ? 14 : 22;
    }
}

static void actor (void)
{
    st = th_state[i];
    if (th_tm[i] > dt) { th_tm[i] -= dt; if (st != A_CHASE) return; v = 0; }
    else { th_tm[i] = 0; v = 1; }
    if (st == A_CHASE) {
        if (v) { th_tm[i] = t == T_PENITENT ? 5 : 8; th_step[i] = (th_step[i] & 0xF0) | ((th_step[i] + 1) & 3); }
        if (!walk_ahead ()) {
            th_dir[i] = (k + ((rnd () & 1) ? 1 : 7)) & 7;
            th_step[i] = (th_step[i] & 3) | 0x30;
        }
        return;
    }
    if (st == A_AIM) { shoot (); th_tm[i] = 10; }
    /* aim, fire, chase; pain, chase; die, dead */
    th_state[i] = st == A_AIM ? A_FIRE : st == A_DIE ? A_DEAD : A_CHASE;
}

/* ---- projectiles and effects -------------------------------------------- */

static void dynamic (void)
{
    static int z;

    if (th_tm[i] <= dt) { th_type[i] = 0; return; }
    th_tm[i] -= dt;
    if (t == T_BOOM || t == T_PUFF) return;
    n = i - NSTAT;
    vx = dy_vx[n];
    vy = dy_vy[n];
    vz = dy_vz[n];
    z = dy_z[n];
    look (i);
    k = dt;
    do {                                        /* one frame of time at a step */
        tx += vx;
        ty += vy;
        if (t == T_GIB) vz -= 9;
        z += vz;
        tz = z >> 6;
        if ((k & 1) && k != 1) continue;        /* looking at every other is enough */
        nx = tx;
        ny = ty;
        rad = 12;
        if (z < 0 || !probe () || tz < pfl || tz >= pcl) {
            if (t == T_GIB) {                   /* gibs stay where they land */
                vx = vy = vz = 0;
                if (tz < pfl) z = pfl << 6;
                break;
            }
            tx -= vx + vx;                      /* back out of the wall */
            ty -= vy + vy;
            put ();
            if (t == T_ROCKET) explode (i);
            else { th_type[i] = 0; spawn (T_PUFF, tx, ty, tz); }
            return;
        }
        if (t == T_ORB) {
            nx = um_px;
            ny = um_py;
            put ();
            range = 80;
            if (within (i) && tz + 8 > (unsigned char)(pz >> 6) && tz < (unsigned char)(pz >> 6) + 24) {
                th_type[i] = 0;
                hurt_player (10 + (rnd () & 7));
                return;
            }
        } else if (t == T_ROCKET) {
            range = 100;
            for (v = 0; v != lev.nthings; ++v) {
                if (th_type[v] < T_BARREL || th_state[v] >= A_DIE || !within (v)) continue;
                if (tz + 4 < th_z[v] || tz > th_z[v] + 34) continue;
                put ();
                explode (i);
                return;
            }
        }
    } while (--k);
    put ();
    dy_vx[n] = vx;
    dy_vy[n] = vy;
    dy_vz[n] = vz;
    dy_z[n] = z;
}

/* ---- pick-ups ------------------------------------------------------------- */

static const char* const it_name[9] = {
    0, "MONK'S SOUP", "FIELD DRESSING", "CENSER ROUNDS", "THE TUNING FORK", "SUBMACHINE GUN",
    "THE THURIBLE", "A RELIC BELL", "DIVINITY"
};

static const unsigned char it_hue[9] = {
    0, HUE_GREEN, HUE_GREEN, HUE_CYAN, HUE_GOLD, HUE_CYAN, HUE_CYAN, HUE_GOLD, HUE_GOLD
};

static void take (void)
{
    n = nearby[t];
    i = th_type[n];
    if (i == 0 || i >= T_FIRE || !within (n)) return;
    if ((unsigned char)((unsigned char)(pz >> 6) - th_z[n] + 20) > 44) return;
    say (it_hue[i], it_name[i]);
    v = STATE.health;
    switch (i) {
        case T_SOUP:
        case T_MED:
            if (v >= 100) { msgtm = 0; return; }
            v += i == T_SOUP ? 15 : 40;
            break;
        case T_AMMO:
            STATE.rockets += 4;
            break;
        case T_KEY:
            haskey = 1;
            break;
        case T_SMG:
            STATE.weapons |= 2;
            STATE.weapon = 1;
            wdrop = 40;
            break;
        case T_THUR:
            STATE.weapons |= 4;
            STATE.rockets += 6;
            STATE.weapon = 2;
            wdrop = 40;
            break;
        case T_RELIC:
            STATE.score += 25;
            ++STATE.relics;
            break;
        case T_HALO:
            god = 225;                          /* 15 seconds */
            v = 100;
            break;
    }
    STATE.health = v > 100 ? 100 : v;
    if (STATE.rockets > 50) STATE.rockets = 50;
    talk (RANK_ITEM, i);                        /* the lines are in the same order */
    au_sfx (i == T_HALO ? SFX_PAD : SFX_PICKUP);
    flash_gold = 10;
    th_type[n] = 0;
}

void things_move (void)
{
    nx = um_px;
    ny = um_py;
    range = 150;
    for (t = 0; t != nnear; ++t) take ();
    if (nfuse) {
        for (i = nactors; i != lev.nthings; ++i) {
            if (th_type[i] == T_BARREL && th_state[i]) {
                if (th_tm[i] > dt) { th_tm[i] -= dt; continue; }
                --nfuse;
                th_z[i] += 12;
                explode (i);
            }
        }
    }
    if (nactors) {
        /* a turn to think goes to two of them a frame */
        k = 0;
        do {
            if (++turn >= nactors) turn = 0;
            i = turn;
            t = th_type[i];
            if (t && th_state[i] <= A_CHASE) {
                think ();
                k += 6;
            }
        } while (++k < 12);
        for (i = 0; i != nactors; ++i) {
            t = th_type[i];
            if (t && th_state[i] != A_IDLE && th_state[i] != A_DEAD) actor ();
        }
    }
    um_glow = muzzle ? 2 : 0;
    for (i = NSTAT; i != NTHING; ++i) {
        t = th_type[i];
        if (!t) continue;
        if (t == T_BOOM) um_glow = 3;
        dynamic ();
    }
}

/* ---- drawing ---------------------------------------------------------------- */

/* A small sprite, at an offset in a sheet of them */
static void __fastcall__ part (unsigned char sheet, unsigned int offset)
{
    um_tframe = frame (sheet);
    if (um_tframe) um_tframe += offset;
}

void things_draw (void)
{
    aim = 255;
    aimdist = 255;
    for (k = 0; k != nvis; ++k) {
        i = vis[k];
        t = th_type[i];
        look (i);
        um_tx = tx;
        um_ty = ty;
        um_tz = tz;
        um_tflags = 0;
        um_tscale = 128;
        if (t >= T_ROCKET) {
            um_tframe = fx_frame[t - T_ROCKET];
            if (t == T_BOOM) {
                um_tscale = 0;
                part (B_SHEET + 1, th_tm[i] < 7 ? S_BOOM3 : th_tm[i] < 13 ? S_BOOM2 : S_BOOM1);
                if (!um_tframe) continue;
            }
            um_sprite ();
            continue;
        }
        if (t < T_ACOLYTE) {
            if (t < T_FIRE) {
                um_tframe = it_frame[t];
                if (!um_tframe) {
                    if (t == T_SOUP) part (B_SHEET + 1, S_SOUP);
                    else if (t == T_HALO) part (B_SHEET + 2, S_HALO);
                    else part (B_SHEET, t == T_MED ? S_MED : S_AMMO);
                    if (!um_tframe) continue;
                }
                if (t >= T_RELIC) um_tz += 5 + (um_sin ((vbl << 1) + (i << 5)) >> 7);
            } else if (t == T_FIRE) {
                um_tframe = dc_fire1;
                if (((vbl >> 3) + i) & 1) um_tflags = UM_MIRROR;
                um_tscale = 170;
            } else {
                part (B_SHEET, S_BARREL);
                if (!um_tframe) continue;
                um_tscale = 210;
                if (th_state[i]) um_tflags = UM_BRIGHT;
            }
            if (um_sprite () && t == T_BARREL) goto target;
            continue;
        }
        st = th_state[i];
        um_tscale = a_scale[t - T_ACOLYTE];
        if (st < A_AIM) {
            r = (oct - th_dir[i]) & 7;          /* seen from: 0 front ... 4 back */
            if (r > 4) { r = 8 - r; um_tflags = UM_MIRROR; }
            v = th_step[i] & 3;                 /* left, passing, right, passing */
            if (v == 3) v = 1;
            r = r + r + r + v;
        } else {
            r = st + (F_AIM - A_AIM);           /* aim, fire, pain, falling, dead */
            if (st == A_AIM && th_tm[i] < 5) um_tflags = UM_BRIGHT;     /* the tell */
            if (st == A_DIE) {
                v = th_tm[i] >> (t == T_CANTOR ? 4 : 2);
                if (v < 2) r += 2 - v;
            } else if (st == A_DEAD) {
                r = F_DEAD;
            }
        }
        um_tframe = frame (B_ACTOR + (t - T_ACOLYTE) * NFRAME + r);
        if (!um_tframe) continue;
        if (!um_sprite () || st >= A_DIE) continue;
target:
        if (um_sx0 <= 84 && um_sx1 >= 76 && um_sidx < aimdist && um_sidx < um_zb[40] + 4) {
            aim = i;
            aimdist = um_sidx;
        }
    }
    um_sidx = aimdist;
}
