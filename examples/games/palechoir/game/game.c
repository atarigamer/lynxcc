/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/



/*
** game.c - the game program of Pale Choir: loads a level, runs it, and hands
** the result back to the front end. The 3D engine is ../engine.
**
**   D-pad     walk and turn           A        fire
**   B held    left / right sidestep   Option 1 change weapon
**   Pause     pause, options          Option 2 map
*/

#include <6502.h>
#include <lynx/gfx.h>
#include <lynx/joystick.h>
#include "game.h"
#include "assets.h"

struct level            lev;
unsigned char           sectype[UM_NSEC], secarg[UM_NSEC];
unsigned char           dt, over, overtm;
unsigned char           flash_red, flash_gold, god;

static unsigned         seed = 0xACE1;
static const char*      msg;
unsigned char           msgtm;
static unsigned char    msghue;
unsigned char           lowdet;
static unsigned char    calm;
unsigned                ticks;          /* frames of play, for the clock */
unsigned char           second;

unsigned char rnd (void)
{
    seed = (seed >> 1) ^ ((seed & 1) ? 0xB400 : 0);
    return (unsigned char)seed ^ (unsigned char)(seed >> 8);
}

void __fastcall__ say (unsigned char hue, const char* text)
{
    msghue = hue;
    msg = text;
    msgtm = 100;
}

void __fastcall__ talk (unsigned char rank, unsigned char line)
{
    static unsigned char now, last;

    if (rank == RANK_CHOIR) {
        if (sp_on || (unsigned char)(second - last) < 4) return;
        last = second;
    } else if (sp_on && rank < now) {
        return;
    }
    now = rank;
    speak (line);
}

/* ---- status bar and weapon ------------------------------------------------- */

#define PENS    { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
/* The status bar has its own palette, see raster.s */
#define STEEL   { 0x04, 0xCC, 0xDD, 0xFF }
#define GOLD    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0A, 0xEE, 0xFF }
#define GOLDKEY { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xAE, 0xEF }
#define SPR(next, img, x, y, w, h, first) \
    { BPP_4 | TYPE_NORMAL, PACKED | REHV, NO_COLLIDE, (char*)(next), (unsigned char*)(img), \
      x, y, w, h, first }

static unsigned char dot[] = { 3, 0x80, 0x80, 0 };      /* one texel of value 1, packed */

enum { O_FLASH, O_GUN, O_AIM, O_EDGE, O_BAR, O_WELL1, O_WELL2, O_WELL3, O_FACE,
       O_WICON, O_KEY, O_RELIC, O_COUNT };
extern SCB_REHV_PAL hud[O_COUNT];

/* The weapon in hand and the face are read from the cart when they change */
static unsigned char gun_buf[GUN_MAX], face_buf[FACE_MAX];
static unsigned char gun_is, face_is;

SCB_REHV_PAL hud[O_COUNT] = {
    SPR (&hud[O_GUN],   ov_wp_flash,    66,  28, 0x0100, 0x0100, PENS),
    SPR (&hud[O_AIM],   gun_buf,        66,  50, 0x0100, 0x0100, PENS),
    SPR (&hud[O_EDGE],  dot,            80,  42, 0x0100, 0x0100, { 0x0C }),
    /* pen 0 shows only in a background sprite */
    { BPP_4 | TYPE_BACKNONCOLL, PACKED | REHV, NO_COLLIDE, (char*)&hud[O_BAR], dot, 0, 84, 0xA000, 0x0200, { 0x00 } },
    SPR (&hud[O_WELL1], dot,            0,   86, 0xA000, 0x1000, { 0x02 }),
    SPR (&hud[O_WELL2], dot,            24,  87, 0x2100, 0x0D00, { 0x01 }),
    SPR (&hud[O_WELL3], dot,            66,  87, 0x3400, 0x0D00, { 0x01 }),
    SPR (&hud[O_FACE],  dot,            122, 87, 0x2400, 0x0D00, { 0x01 }),
    SPR (&hud[O_WICON], face_buf,       4,   86, 0x0100, 0x0100, PENS),
    { BPP_3 | TYPE_NORMAL, PACKED | REHV, NO_COLLIDE, (char*)&hud[O_KEY], 0,
      70, 88, 0x0100, 0x0100, STEEL },
    SPR (&hud[O_RELIC], ov_it_key,      109, 87, 0x00A0, 0x00A0, GOLDKEY),
    SPR (0,             ov_it_relic,    125, 88, 0x00B0, 0x00B0, GOLD)
};

static const unsigned char gunx[3]   = { 80 - 8, 80 - 17, 80 - 21 };
static const unsigned char guny[3]   = { 86 - GUN1_H, 86 - GUN2_H, 88 - GUN3_H };
static const unsigned char flashx[3] = { 66, 66, 66 };

/* First overlay sprite of this frame */
static void* hud_update (void)
{
    static unsigned char w;
    static signed char sway;
    static unsigned char f;

    if (god) f = 7;
    else if (flash_red > 8) f = 6;
    else {                              /* she looks about, and bleeds */
        f = second & 7;
        f = f == 2 ? 1 : f == 5 ? 2 : 0;
        if (STATE.health < 50) f += 3;
    }
    if (f != face_is) { face_is = f; fetch (face_buf, B_FACE + f); }

    w = STATE.weapon;
    hud[O_WICON].data = (unsigned char*)(w == 2 ? it_thur : it_smg) + 4;
    hud[O_WICON].hsize = w == 1 ? 0x0100 : w ? 0x00B0 : 0x0090;
    hud[O_WICON].penpal[1] = w == 2 ? 0xAA : 0xCC;          /* brass or steel */
    hud[O_WICON].penpal[2] = w == 2 ? 0xEE : 0xDD;
    hud[O_KEY].sprctl1 = haskey ? PACKED | REHV : PACKED | REHV | SKIP;
    hud[O_AIM].sprctl1 = over ? LITERAL | REHV | SKIP : LITERAL | REHV;
    sway = um_sin (bobs >> 1) >> 6;
    f = w + w + (muzzle != 0);
    if (f != gun_is) { gun_is = f; fetch (gun_buf, B_GUN + f); }
    hud[O_GUN].hpos = gunx[w] + sway;
    hud[O_GUN].vpos = guny[w] + (sway > 0 ? sway : -sway) + wdrop
                    + (over == OVER_DEAD ? 60 : 0);
    if (muzzle > 1) {
        hud[O_FLASH].hpos = flashx[w];
        hud[O_FLASH].vpos = guny[w] - 14;
        return &hud[O_FLASH];
    }
    return &hud[O_GUN];
}

static void __fastcall__ figure (unsigned char x, unsigned char n)
{
    text_x = x;
    number (n);
}

static void hud_numbers (void)
{
    text_y = 90;
    text_pen = 9;
    figure (26, STATE.health);
    text_pen = 13;
    if (STATE.weapon == 2) figure (80, STATE.rockets);
    text_pen = 14;
    figure (128, STATE.relics);
}

/* ---- the palette: greys, and what colours them ---------------------------- */

unsigned short pal[16];
static unsigned char  shown_tint = 255;

/* Move the grey ramp towards a tint; amount 0-8 */
void __fastcall__ tint (unsigned char kind, unsigned char amount)
{
    static unsigned char k, a, r, g, b;
    static unsigned part, full;

    if (amount == 0) kind = 0;
    k = (kind << 4) | amount;
    if (k == shown_tint) return;
    shown_tint = k;
    part = 0;                           /* k * (8 - amount) */
    a = 8 - amount;
    for (k = 0; k != 16; ++k) {
        b = part >> 3;
        r = g = k;
        switch (kind) {
            case TINT_RED:
                g = b;
                r = k + (amount >> 1);
                if (r > 15) r = 15;
                break;
            case TINT_GOLD:
                g = k - ((k * amount) >> 5);
                r = k + (amount >> 2);
                if (r > 15) r = 15;
                break;
            case TINT_BLACK:
                r = g = b;
                break;
            case TINT_WHITE:
                full = k + amount + amount;
                r = full > 15 ? 15 : full;
                g = r;
                b = r;
                break;
            default:
                b = k;
        }
        pal[k] = ((unsigned)g << 8) | (b << 4) | r;
        part += a;
    }
    if (!ras_on) gfx_setpalette16 (pal);        /* else raster.s does it, on its row */
}

static void colours (void)
{
    static unsigned char k;

    if (flash_red) flash_red = flash_red > dt ? flash_red - dt : 0;
    if (flash_gold) flash_gold = flash_gold > dt ? flash_gold - dt : 0;
    if (over == OVER_DONE) {
        if (STATE.level == 4 && overtm > 30) tint (TINT_GOLD, 8);       /* colour comes back */
        else { k = overtm >> 2; tint (TINT_WHITE, k > 8 ? 0 : 8 - k); }
    } else if (over == OVER_DEAD) {
        if (overtm > 30) tint (TINT_RED, 8);
        else tint (TINT_BLACK, 8 - (overtm >> 2));
    } else if (flash_red) {
        k = flash_red >> 2;
        tint (TINT_RED, k > 8 ? 8 : k + 1);
    } else if (god) {
        k = 6 + (um_sin (vbl << 2) >> 7);
        if (god < 30 && (god & 2)) k = 0;                               /* wearing off */
        tint (TINT_GOLD, k);
    } else if (flash_gold) {
        tint (TINT_GOLD, flash_gold >> 1);
    } else if (STATE.health < 20 && (vbl & 0x30) == 0) {
        tint (TINT_RED, 3);                                             /* heartbeat */
    } else {
        tint (TINT_GREY, 0);
    }
}

/* ---- the map ----------------------------------------------------------------- */

#pragma bss-name (push, "LOWBSS")
unsigned char seen[128];                /* bit per map cell; under the CPU stack */
#pragma bss-name (pop)

/* The dark strip behind a message */
/* ... and the black gap below it, in which the palette changes (raster.s) */
static SCB_REHV_PAL gap = {
    BPP_4 | TYPE_BACKNONCOLL, PACKED | REHV, NO_COLLIDE, 0, dot, 0, 8, 0xA000, 0x0200, { 0x00 }
};
static SCB_REHV_PAL strip = {
    BPP_4 | TYPE_NORMAL, PACKED | REHV, NO_COLLIDE, (char*)&gap, dot, 0, 0, 0xA000, 0x0800, { 0x01 }
};

static void __fastcall__ see (unsigned cell)
{
    seen[cell >> 3] |= 1 << ((unsigned char)cell & 7);
}

/* Walk one ray a frame through the map and remember its cells */
static void scan (void)
{
    static unsigned char k, m, fan;
    static int x, y, dx, dy;

    fan = (fan + 11) & 63;
    m = ang + fan - 32;
    dx = um_cos (m) >> 1;
    dy = um_sin (m) >> 1;
    x = um_px;
    y = um_py;
    for (k = 0; k != 24; ++k) {
        static unsigned c;
        c = (((unsigned)y & 0xFF00) >> 3) | ((unsigned)x >> 8);
        see (c);
        m = um_map[c];
        if (m >= 64 || um_secc[m] < um_secf[m] + 6) break;
        x += dx;
        y += dy;
    }
}

/* ---- pause ------------------------------------------------------------------- */

/* ---- the overlay --------------------------------------------------------------- */

extern unsigned char _OVL_START__[], _OVL_SIZE__[];     /* from exe.cfg */

static void overlay (void)
{
    while (gfx_busy ()) ;
    ras_off ();
    sp_stop ();
    cart_open (FILE_OVERLAY);
    cart_read (_OVL_START__, (unsigned)_OVL_SIZE__);
}

static void engine (void)               /* give the pool back */
{
    um_init ();
    um_detail (lowdet);
}

/* ---- one life ------------------------------------------------------------------ */

static void __fastcall__ detail (unsigned char low)
{
    if (low != lowdet) { lowdet = low; um_detail (low); }
    calm = 0;
}

/* Returns OVER_DONE, OVER_DEAD, or 0 when the player gave up. */
static unsigned char play (void)
{
    static unsigned joy, prev;
    static unsigned char last, k;
    static void* top;

    tint (TINT_BLACK, 8);
    au_song (0);
    overlay ();
    ov_start ();
    gun_is = face_is = 255;
    lowdet = 0;
    gfx_clear ();                       /* nothing to see until the first frame */
    gfx_updatedisplay ();
    while (gfx_busy ()) ;
    gfx_clear ();
    engine ();
    um_setsky (lev.sky);
    say (HUE_VIOLET, lev.name);
    au_song (lev.song);
    last = vbl;
    prev = 0xFFFF;

    for (;;) {
        k = vbl;
        dt = k - last;
        last = k;
        if (dt > 8) dt = 8;
        if (dt == 0) dt = 1;

        joy = joy_read ();
        if (over) {
            joy = 0;
            if (overtm <= dt) return over;
            overtm -= dt;
        }
        if (joy & ~prev & 0x100) {
            overlay ();
            if (ov_pause ()) return 0;
            engine ();
            last = vbl;
            prev = 0xFFFF;
            detail (STATE.detail);
            continue;
        }
        if ((unsigned char)(joy & ~prev) & JOY_OPT2_MASK) {
            overlay ();
            ov_map ();
            engine ();
            last = vbl;
            prev = 0xFFFF;
            continue;
        }
        prev = joy;

        ticks += dt;
        if (ticks >= 60) {
            ticks -= 60;
            ++STATE.seconds;
            ++second;
        }
        if (god && (vbl & 3) < dt) --god;
        rnd ();

        player_move (joy);
        movers ();
        sp_feed ();
        cull ();
        things_move ();
        sp_feed ();
        player_fire (joy);
        scan ();
        colours ();

        sp_feed ();
        /* um_detail resizes the strips, so it must not come between cast and draw */
        if (!lowdet) {
            if (STATE.detail == DETAIL_LOW) detail (1);
        } else if (STATE.detail == DETAIL_AUTO) {
            /* back to full detail once the view has been simple for a while */
            if (um_nstrips > 84) calm = 0;
            else if (++calm == 20) detail (0);
        }
        um_begin ();
        if (um_nstrips >= UM_MAXSTRIPS && !lowdet) {
            detail (1);                         /* too much for full detail: cast again */
            um_begin ();
        }
        sp_feed ();
        things_draw ();
        sp_feed ();
        top = hud_update ();
        while (gfx_busy ()) sp_feed ();
        um_draw (top);
        sp_feed ();
        hud_numbers ();
        ras_msg = 0;
        k = god ? HUE_GOLD : HUE_GREY;
        if (msgtm) {
            ras_msg = !over;
            k = msghue;
            gfx_sprite (&strip);
            text_x = 4;
            text_y = 2;
            text_pen = 15;
            text (msg);
            msgtm = msgtm > dt ? msgtm - dt : 0;
        }
        if (flash_red || over == OVER_DEAD) k = HUE_RED;
        ras_life = STATE.health < 25 ? 2 : STATE.health < 50;
        ras_bar (k);
        gfx_updatedisplay ();
        sp_feed ();
    }
}

void main (void)
{
    static unsigned char r, w, a, h;

    cart_init ();
    gfx_init ();
    au_init ();
    CLI ();
    overlay ();
    ov_boot ();
    w = STATE.weapons;
    a = STATE.rockets;
    h = STATE.health;
    while ((r = play ()) == OVER_DEAD) {        /* the level starts over */
        ++STATE.deaths;
        STATE.weapons = w;
        STATE.weapon = (w & 2) ? 1 : 0;
        STATE.rockets = a;
        STATE.health = h < 60 ? 60 : h;
        au_song (0);
        overlay ();
        if (!ov_continue ()) { r = 0; break; }
    }
    STATE.mode = r == OVER_DONE ? MODE_DONE : MODE_QUIT;
    au_song (0);
    ras_off ();
    sp_stop ();
    cart_exec (FILE_FRONT);
}
