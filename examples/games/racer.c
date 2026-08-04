/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in this directory.
*/

/*
** racer.c - Single-file pseudo-3D road racer for the Atari Lynx.
**
** A "dodge the traffic" driving game rendered with the classic segmented
** road technique (the one behind Pole Position / OutRun style games): the
** road is not a bitmap and not a polygon, it is a stack of horizontal
** bands, each one a single 2x1 solid sprite stretched by the SCB hsize /
** vsize fields. Perspective is free - on a flat ground plane the projected
** road half-width is exactly linear in the number of screen rows below the
** horizon, so every band's width is one multiply, no per-band divide.
**
** What this example demonstrates:
**
**   - Hardware-stretched solid sprites as a scanline fill primitive. The
**     whole road, its rumble strips and every obstacle are the same 2x1
**     image (solid_img) drawn at different sizes, colours and positions,
**     all in ONE chained gfx_sprite() call. See doc/sprites.html.
**   - This fork's Suzy hardware math operators !* and !/ (see
**     design/LYNX_CODEGEN_DESIGN.md section 2.6) in a per-frame render
**     loop: band widths, road centres and obstacle placement are all Suzy
**     multiplies. The only divides run once, in build_tables().
**   - A curvature model that costs two adds per band. Curvature is
**     integrated from the near band outwards (dbend accumulates the track's
**     curve, bend accumulates dbend), which bends the road into the
**     familiar parabola without any trigonometry.
**
** Suzy math contract (section 2.6): every !* and !/ site below is in the
** main loop, never in IRQ context, and the graphics library draws sprites
** synchronously, so the math unit is never contended.
**
** The camera sits on the track centreline plus the player's lateral offset,
** so steering slides the ROAD sideways under a car that stays in the middle
** of the screen - the standard arcade presentation. Curves push the car
** outwards (centrifugal drift), so a bend has to be actively steered
** through. Put two wheels on the grass and the drag term bleeds speed off
** until the car has rolled to a stop.
**
** Controls:  left/right  steer
**            A           accelerate
**            B           brake
**            Option 1    restart after a crash
**
** Build:  cl65 -Ors -o racer.lnx racer.c
*/

#include <lynx/lynx.h>
#include <lynx/gfx.h>
#include <lynx/joystick.h>
#include <6502.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Screen and road geometry                                            */
/* ------------------------------------------------------------------ */

#define SCREEN_W    160
#define SCREEN_H    102

/* The vanishing point. Rows 0..HORIZON-1 are sky, rows HORIZON..101 are
** ground. The road bands never quite reach HORIZON: the topmost band's
** top row is BAND_TOP, which leaves a couple of rows of haze so the road
** does not visibly terminate in a hard 2px stub. */
#define HORIZON     28

/* NBAND bands of BAND_H rows each, stacked upwards from the bottom of the
** screen. Band 0 is the nearest (rows 100..101), band NBAND-1 the farthest.
** 36 * 2 = 72 rows, covering rows 30..101. */
#define NBAND       36
#define BAND_H      2
#define BAND_TOP    (SCREEN_H - 2 - (NBAND - 1) * BAND_H)   /* = 30 */

/* Lateral positions - both the player's and each obstacle's - are measured
** in units of one road half-width, with ROAD_UNIT == the right-hand edge.
** So px == 0 is the centreline and |px| > ROAD_UNIT is off the tarmac. */
#define ROAD_UNIT   128

/* Half-width of the road at the nearest band, in pixels. Everything else
** scales linearly from here; see build_tables(). */
#define HALFW_NEAR  64

/* Depth. The track is a ring of NSEG segments, each SEG_LEN depth units
** long; the player's position "pos" and each obstacle's "oz" are absolute
** depth values in those units. NSEG is a power of two so the wrap is a
** mask, and pos itself wraps for free at 65536 (an exact whole number of
** laps, since NSEG * SEG_LEN divides 65536). */
#define NSEG        64
#define SEG_MASK    (NSEG - 1)
#define SEG_LEN     32

/* How far ahead the renderer looks, and how far ahead obstacles are drawn.
** Bands past this share the last visible segment, which is invisible in the
** 2px-tall haze at the horizon. At full speed the car covers this much
** track in a bit under a second, which is the player's reaction window. */
#define ZFAR        320

/* ------------------------------------------------------------------ */
/* Car dynamics                                                        */
/* ------------------------------------------------------------------ */

#define SPD_MAX     200         /* flat out, on tarmac                 */
#define SPD_ACCEL   2           /* per frame while A is held           */
#define SPD_BRAKE   6           /* per frame while B is held           */
#define SPD_DRAG    1           /* per frame coasting                  */
#define SPD_OFFDRAG 4           /* per frame with a wheel on the grass */
#define SPD_CRASH   40          /* speed retained after hitting a cone */

/* How far off the road the car may wander. Capped so that the near edge of
** the tarmac never leaves the screen - the player always has something to
** steer back towards. */
#define PX_LIMIT    200
#define PX_ONROAD   118         /* |px| below this = fully on tarmac   */

#define CAR_Y       84          /* top row of the player's car sprite  */
#define CAR_W       24
#define CAR_H       12

/* ------------------------------------------------------------------ */
/* Obstacles                                                           */
/* ------------------------------------------------------------------ */

#define NOBS        8
#define OBS_SRC     8           /* obstacle source image is 8x8        */
#define OBS_HITZ    24          /* crash if closer than this in depth  */
#define OBS_HITX    40          /* ...and laterally within this        */
#define OBS_GAP     90          /* spacing between successive obstacles */

/* Game states */
#define ST_READY    0
#define ST_DRIVE    1
#define ST_CRASH    2

/* ------------------------------------------------------------------ */
/* Sprite image data: 4bpp totally literal. Each line starts with its   */
/* byte count (including itself), then the pixel-pair bytes, then a     */
/* trailing 0x00 pad byte; a count of 0 ends the sprite. The pad works  */
/* around Suzy's last-pixel bug (it drops the final pixel of every      */
/* literal line); value 0 maps to pen 0 (transparent) in every penpal   */
/* below, so the pad is invisible - and it leaves the stretched road    */
/* and rumble bands full width. See design/LYNX_SPRITE_PADBYTE_DESIGN.md */
/* ------------------------------------------------------------------ */

/* 2x1 solid block. Every road band, every rumble strip and the sky are
** this one image, stretched by the SCB hsize/vsize and recoloured by the
** SCB penpal. */
static unsigned char solid_img[] = {
    0x03, 0x11, 0x00,
    0x00
};

/* Traffic cone, 8x8: value 1 = cone body, 2 = the reflective band.
** Line count = 1 (itself) + 4 pixel-pair bytes + 1 pad = 6. */
static unsigned char cone_img[] = {
    0x06, 0x00, 0x11, 0x00, 0x00, 0x00,
    0x06, 0x00, 0x11, 0x00, 0x00, 0x00,
    0x06, 0x01, 0x11, 0x11, 0x00, 0x00,
    0x06, 0x01, 0x22, 0x22, 0x10, 0x00,
    0x06, 0x11, 0x11, 0x11, 0x10, 0x00,
    0x06, 0x11, 0x11, 0x11, 0x10, 0x00,
    0x06, 0x12, 0x22, 0x22, 0x21, 0x00,
    0x06, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x00
};

/* Player car seen from behind, 12x6, hardware-doubled to 24x12.
** value 1 = body, 2 = highlight/glass, 3 = tyres and shadow.
** Line count = 1 (itself) + 6 pixel-pair bytes + 1 pad = 8. */
static unsigned char car_img[] = {
    0x08, 0x00, 0x02, 0x22, 0x22, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x21, 0x11, 0x11, 0x20, 0x00, 0x00,
    0x08, 0x01, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x08, 0x31, 0x11, 0x11, 0x11, 0x11, 0x30, 0x00,
    0x08, 0x31, 0x11, 0x11, 0x11, 0x11, 0x30, 0x00,
    0x08, 0x33, 0x00, 0x00, 0x00, 0x00, 0x33, 0x00,
    0x00
};

/* ------------------------------------------------------------------ */
/* Palette pens                                                        */
/* ------------------------------------------------------------------ */

#define PEN_NONE    COLOR_BLACK         /* value 0: transparent        */
#define PEN_SKY     COLOR_LIGHTBLUE
#define PEN_GRASS   COLOR_GREEN
#define PEN_ROAD_A  COLOR_DARKGREY
#define PEN_ROAD_B  COLOR_GREY
#define PEN_RUMB_A  COLOR_WHITE
#define PEN_RUMB_B  COLOR_RED
#define PEN_CONE    COLOR_PEACH
#define PEN_CONEB   COLOR_WHITE
#define PEN_CAR     COLOR_RED
#define PEN_GLASS   COLOR_LIGHTBLUE
#define PEN_TYRE    COLOR_BLACK

/* ------------------------------------------------------------------ */
/* Sprite control blocks                                               */
/* ------------------------------------------------------------------ */

/* Sky band, rows 0..HORIZON-1. The ground is the gfx_clear() colour, so
** there is no separate grass sprite: the grass is simply whatever the sky
** and the road bands do not cover. */
static SCB_REHV_PAL sky_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, solid_img, 0, 0, 0x5000, (unsigned)HORIZON << 8,
    { (PEN_NONE << 4) | PEN_SKY, 0, 0, 0, 0, 0, 0, 0 }
};

/* Two SCBs per band: the rumble strip (slightly wider, drawn first so the
** road lands on top of it) and the tarmac. The whole array is chained
** far-to-near so nearer bands paint over farther ones - the painter's
** algorithm, which is all the depth sorting a road needs. */
static SCB_REHV_PAL rumbscb[NBAND];
static SCB_REHV_PAL roadscb[NBAND];

/* One SCB per obstacle. project_obstacles() fills and chains the visible
** ones each frame, far-to-near, after the road. */
static SCB_REHV_PAL conescb[NOBS];

static SCB_REHV_PAL car_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, car_img, (SCREEN_W - CAR_W) / 2, CAR_Y, 0x0200, 0x0200,
    { (PEN_NONE << 4) | PEN_CAR, (PEN_GLASS << 4) | PEN_TYRE, 0, 0, 0, 0, 0, 0 }
};

/* ------------------------------------------------------------------ */
/* Precomputed per-band tables (build_tables)                          */
/* ------------------------------------------------------------------ */

/* Projected road half-width, in pixels, at each band. */
static unsigned char halfw[NBAND];

/* Rumble strip overhang, in pixels, at each band. */
static unsigned char rumbw[NBAND];

/* Depth of each band ahead of the camera, in track depth units. This is
** the one genuinely non-linear quantity (depth goes as 1/rows-below-
** horizon), which is why the stripes bunch up towards the vanishing
** point. Built with Suzy divides, once. */
static unsigned int zoff[NBAND];

/* Reverse lookup: band index for a given depth, quantised to SEG_LEN. Used
** to place obstacles without searching zoff[] every frame. */
static unsigned char bandof[(ZFAR / SEG_LEN) + 1];

/* Road centre in screen x at each band, rebuilt every frame. */
static int cx[NBAND];

/* ------------------------------------------------------------------ */
/* The track: a ring of curvature values, one per segment. 0 is straight,
** positive bends right, negative bends left. Magnitudes are in 1/64 px of
** screen bend per band, accumulated twice - see render_road().          */
/* ------------------------------------------------------------------ */

static const signed char curve[NSEG] = {
     0,  0,  0,  0,  0,  0,      /* start straight               */
     2,  3,  4,  4,  3,  2,      /* long sweeping right          */
     0,  0,  0,                  /* short straight               */
    -3, -5, -6, -6, -5, -3,      /* tight left                   */
     0,  0,  0,  0,              /* breather                     */
     4,  6,  6,  4,              /* hard right                   */
     0,  0,
    -2, -3, -3, -2,              /* gentle left                  */
     0,  0,  0,  0,  0,  0,      /* back straight                */
     5,  6,  5,                  /* right hairpin entry          */
     6,  6,  5,  3,              /* ...and exit                  */
     0,  0,
    -4, -6, -6, -4,              /* mirrored left                */
     0,  0,  0,
     3,  3,  2,                  /* kink                         */
     0,  0,  0,  0
};

/* ------------------------------------------------------------------ */
/* Game state                                                          */
/* ------------------------------------------------------------------ */

static unsigned int pos;                /* camera depth along the track */
static int          px;                 /* lateral offset, ROAD_UNIT/side */
static int          speed;              /* 0..SPD_MAX                   */
static unsigned int metres;             /* distance score               */
static unsigned char state;
static unsigned char offroad;
static unsigned char lean;              /* steering lean, for the car   */
static unsigned char shake;             /* crash/rumble wobble counter  */

static unsigned int  obs_z[NOBS];       /* obstacle depth               */
static int           obs_x[NOBS];       /* obstacle lateral offset      */

static unsigned int joy, prev_joy, pressed;

static char hud[21] = "KMH 000   M 00000";

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

/* Cheap deterministic PRNG - obstacles only need "not obviously periodic",
** and this keeps the whole example free of stdlib. */
static unsigned int rngstate = 0x2A69;

static unsigned int rnd (void)
{
    rngstate ^= rngstate << 7;
    rngstate ^= rngstate >> 9;
    rngstate ^= rngstate << 8;
    return rngstate;
}

/* Format n as five decimal digits into d[0..4]. Suzy divide + modulo. */
static void fmt5 (unsigned int n, char* d)
{
    d[4] = '0' + (char)(n !% 10);  n = n !/ 10;
    d[3] = '0' + (char)(n !% 10);  n = n !/ 10;
    d[2] = '0' + (char)(n !% 10);  n = n !/ 10;
    d[1] = '0' + (char)(n !% 10);  n = n !/ 10;
    d[0] = '0' + (char)(n !% 10);
}

static void fmt3 (unsigned int n, char* d)
{
    d[2] = '0' + (char)(n !% 10);  n = n !/ 10;
    d[1] = '0' + (char)(n !% 10);  n = n !/ 10;
    d[0] = '0' + (char)(n !% 10);
}

/* ------------------------------------------------------------------ */
/* One-time table construction                                         */
/* ------------------------------------------------------------------ */

static void build_tables (void)
{
    unsigned char b, i;
    unsigned int  dy, z;

    for (b = 0; b < NBAND; ++b) {
        /* Rows below the horizon at this band's top row. Band b's top row
        ** is (SCREEN_H - 2 - b * BAND_H), so this shrinks by BAND_H per
        ** band and reaches BAND_TOP - HORIZON at the far end. */
        dy = (unsigned int)(SCREEN_H - 2 - HORIZON) - (unsigned int)b * BAND_H;

        /* Projected half-width is linear in dy on a flat ground plane.
        ** (dy * 57) >> 6 is dy * 0.89, chosen so the nearest band comes
        ** out at HALFW_NEAR pixels - which leaves a strip of grass down
        ** each side of the screen instead of running the tarmac off the
        ** edge. One Suzy multiply. */
        z = (unsigned int)(dy !* 57) >> 6;
        if (z > HALFW_NEAR) z = HALFW_NEAR;
        halfw[b] = (unsigned char)z;

        /* Rumble overhang: a couple of pixels near, tapering to 1 far. */
        rumbw[b] = (unsigned char)(1 + (z >> 4));

        /* Depth goes as the reciprocal of dy. The constant is
        ** (SCREEN_H - 2 - HORIZON) * SEG_LEN, so the nearest band sits
        ** exactly one segment ahead of the camera. */
        z = (unsigned int)((SCREEN_H - 2 - HORIZON) * SEG_LEN) !/ dy;
        if (z > ZFAR) z = ZFAR;
        zoff[b] = z;
    }

    /* Reverse map, coarse: for each SEG_LEN-sized depth bucket, the
    ** nearest band at least that far away. zoff[] is monotonically
    ** increasing in b, so one sweep fills it. */
    b = 0;
    for (i = 0; i <= ZFAR / SEG_LEN; ++i) {
        while (b < NBAND - 1 && zoff[b] < (unsigned int)i * SEG_LEN) {
            ++b;
        }
        bandof[i] = b;
    }
}

/* ------------------------------------------------------------------ */
/* Reset                                                               */
/* ------------------------------------------------------------------ */

static void scatter_obstacle (unsigned char i, unsigned int ahead)
{
    unsigned int r = rnd ();

    obs_z[i] = ahead;
    /* Spread across the tarmac but never dead centre on the racing line
    ** at spawn - leaves the player a gap to aim for. */
    obs_x[i] = ((int)(r & 0x7F) - 64) << 1;      /* -128 .. +126 */
    if (obs_x[i] > -30 && obs_x[i] < 30) {
        obs_x[i] += (r & 0x80) ? 70 : -70;
    }
}

static void new_game (void)
{
    unsigned char i;

    pos     = 0;
    px      = 0;
    speed   = 0;
    metres  = 0;
    offroad = 0;
    lean    = 0;
    shake   = 0;
    state   = ST_READY;

    for (i = 0; i < NOBS; ++i) {
        scatter_obstacle (i, (unsigned int)(i + 2) * OBS_GAP);
    }
}

/* ------------------------------------------------------------------ */
/* Simulation                                                          */
/* ------------------------------------------------------------------ */

static void drive (void)
{
    signed char c;
    int         d;
    unsigned char i;

    /* Throttle and brakes. Coasting always bleeds a little speed, and a
    ** wheel on the grass bleeds a lot - which is the "driving off the
    ** track slows you gradually to a stop" rule: SPD_OFFDRAG outweighs
    ** SPD_ACCEL, so the car cannot be powered along the verge. */
    if (joy & JOY_BTN_1_MASK) {
        speed += SPD_ACCEL;
    } else if (joy & JOY_BTN_2_MASK) {
        speed -= SPD_BRAKE;
    } else {
        speed -= SPD_DRAG;
    }
    if (offroad) {
        speed -= SPD_OFFDRAG;
    }
    if (speed > SPD_MAX) speed = SPD_MAX;
    if (speed < 0)       speed = 0;

    /* Steering authority grows with speed: a stationary car will not turn. */
    d = 1 + (speed >> 5);
    lean = 0;
    if (joy & JOY_LEFT_MASK) {
        px -= d;
        lean = 1;
    }
    if (joy & JOY_RIGHT_MASK) {
        px += d;
        lean = 2;
    }

    /* Centrifugal drift: the curve the car is sitting in pushes it towards
    ** the outside of the bend, in proportion to speed. This is what makes
    ** a corner something to be driven rather than watched. */
    c = curve[(pos >> 5) & SEG_MASK];
    if (c) {
        px -= (c !* speed) >> 8;
    }

    if (px >  PX_LIMIT) px =  PX_LIMIT;
    if (px < -PX_LIMIT) px = -PX_LIMIT;

    offroad = (px > PX_ONROAD || px < -PX_ONROAD);

    /* Advance along the track. */
    pos += (unsigned int)(speed >> 5);
    metres += (unsigned int)(speed >> 5);

    /* Obstacles: recycle any the car has driven past, and test the ones
    ** that are now on top of it. Depths are unsigned and always ahead of
    ** pos, so the subtraction wraps correctly as pos advances. */
    for (i = 0; i < NOBS; ++i) {
        unsigned int dz = obs_z[i] - pos;

        if (dz > 0x8000u) {                     /* wrapped = passed it */
            scatter_obstacle (i, pos + (unsigned int)NOBS * OBS_GAP);
            continue;
        }
        if (dz < OBS_HITZ) {
            d = obs_x[i] - px;
            if (d < 0) d = -d;
            if (d < OBS_HITX) {
                state = ST_CRASH;
                shake = 24;
                if (speed > SPD_CRASH) speed = SPD_CRASH;
                scatter_obstacle (i, pos + (unsigned int)NOBS * OBS_GAP);
            }
        }
    }

    if (state == ST_CRASH) {
        /* Not a game over - just a big loss of momentum. Punish, resume. */
        if (--shake == 0) state = ST_DRIVE;
    }
}

/* ------------------------------------------------------------------ */
/* Rendering                                                           */
/* ------------------------------------------------------------------ */

/* Walk the bands from near to far, integrating the track's curvature into
** a screen-space bend, and fill in both SCBs for each band. */
static void render_road (void)
{
    unsigned char b;
    int           bend  = 0;    /* accumulated lateral offset, 1/64 px  */
    int           dbend = 0;    /* its rate of change per band          */
    int           hw, rw, c;
    unsigned char seg;
    unsigned char wob;

    wob = shake ? (unsigned char)(shake & 1) : 0;

    for (b = 0; b < NBAND; ++b) {
        seg    = (unsigned char)((pos + zoff[b]) >> 5) & SEG_MASK;
        dbend += curve[seg];
        bend  += dbend;

        hw = halfw[b];
        rw = rumbw[b];

        /* Road centre: the track's own bend, minus the camera's lateral
        ** offset scaled into this band's perspective. One Suzy multiply
        ** per band - and the reason the road slides sideways under a car
        ** that never leaves the middle of the screen. */
        c = (SCREEN_W / 2) + (bend >> 6) - ((px !* hw) >> 7);
        cx[b] = c;

        /* Rumble strip: the wider band underneath. */
        rumbscb[b].hpos  = c - hw - rw;
        rumbscb[b].hsize = (unsigned int)(hw + rw) << 8;
        rumbscb[b].penpal[0] = (PEN_NONE << 4) |
                               ((seg & 1) ? PEN_RUMB_A : PEN_RUMB_B);

        /* Tarmac, painted on top of it. */
        roadscb[b].hpos  = c - hw;
        roadscb[b].hsize = (unsigned int)hw << 8;
        roadscb[b].penpal[0] = (PEN_NONE << 4) |
                               ((seg & 1) ? PEN_ROAD_A : PEN_ROAD_B);

        if (wob) {
            rumbscb[b].hpos += 1;
            roadscb[b].hpos += 1;
        }
    }
}

/* Place the visible obstacles and chain them behind the road, ahead of the
** player's car. Returns the head of that tail chain. */
static SCB_REHV_PAL* project_obstacles (void)
{
    signed char   i;
    unsigned char b, sz;
    unsigned int  dz;
    int           hw;
    /* The chain always ends at the player's car, so seeding head with it
    ** means the cones simply splice in front and no tail fix-up is needed. */
    SCB_REHV_PAL* head = &car_scb;
    SCB_REHV_PAL* s;

    /* Far to near, so nearer cones overlap farther ones. Obstacles are
    ** spawned in ascending depth order and recycled to the back, so
    ** walking the array backwards is very nearly depth order already;
    ** the residual error is a cone-width and invisible. */
    for (i = NOBS - 1; i >= 0; --i) {
        dz = obs_z[i] - pos;
        if (dz > ZFAR) continue;                /* behind, or past ZFAR */

        b  = bandof[dz >> 5];
        hw = halfw[b];
        sz = (unsigned char)(hw >> 2);          /* drawn size in pixels */
        if (sz == 0) sz = 1;                    /* a speck at the haze  */

        s = &conescb[i];
        /* hsize: OBS_SRC source pixels stretched to sz. sz is hw>>2 and
        ** OBS_SRC is 8, so the 8.8 scale factor is just hw << 3. */
        s->hsize = (unsigned int)hw << 3;
        s->vsize = (unsigned int)hw << 3;
        s->hpos  = cx[b] + ((obs_x[i] !* hw) >> 7) - (sz >> 1);
        s->vpos  = (SCREEN_H - 2 - b * BAND_H) - sz;
        s->next  = (char*)head;
        head = s;
    }

    return head;
}

static void draw (void)
{
    SCB_REHV_PAL* tail;

    while (gfx_busy ()) {}

    /* The grass IS the clear colour: sky and road cover everything else,
    ** so no separate ground sprite is needed. */
    gfx_setcolor (PEN_GRASS);
    gfx_clear ();

    car_scb.hpos = (SCREEN_W - CAR_W) / 2;
    if (lean == 1) car_scb.hpos -= 2;
    if (lean == 2) car_scb.hpos += 2;
    if (shake) car_scb.hpos += (shake & 2) ? 3 : -3;
    /* On the grass the car judders. */
    car_scb.vpos = CAR_Y + (offroad ? (int)(pos & 1) : 0);

    render_road ();

    /* Stitch the master chain: sky -> road (far to near) -> cones -> car.
    ** The band links never change, so they are set once in main(); only
    ** the near band's tail link, which depends on how many cones are on
    ** screen this frame, is rewritten here. The whole scene then draws in
    ** a single sprite-engine run. */
    tail = project_obstacles ();
    roadscb[0].next = (char*)tail;

    gfx_sprite (&sky_scb);

    /* HUD */
    fmt3 ((unsigned int)speed, hud + 4);
    fmt5 (metres, hud + 12);
    gfx_setcolor (COLOR_WHITE);
    gfx_outtextxy (2, 2, hud);

    if (state == ST_READY) {
        gfx_outtextxy (30, 46, "A = ACCELERATE");
        gfx_outtextxy (34, 58, "B = BRAKE");
    } else if (offroad) {
        gfx_setcolor (COLOR_YELLOW);
        gfx_outtextxy (48, 14, "OFF TRACK");
    }
    if (state == ST_CRASH) {
        gfx_setcolor (COLOR_RED);
        gfx_outtextxy (56, 14, "CRASH!");
    }

    gfx_updatedisplay ();
}

/* ------------------------------------------------------------------ */
/* Entry point                                                         */
/* ------------------------------------------------------------------ */

void main (void)
{
    unsigned char b;

    gfx_init ();
    CLI ();
    while (gfx_busy ()) {}
    gfx_setdefpalette ();
    gfx_setframerate (60);
    gfx_setcollisiondetection (0);
    gfx_setfont (GFX_FONT_COMPACT);

    build_tables ();

    /* Static SCB fields. Only hpos/hsize/penpal[0] vary per frame, so the
    ** whole road is set up once here: control bytes, the shared image, the
    ** fixed row each band occupies, its two-row height, and the chain
    ** links running from the far band down to the near one. */
    for (b = 0; b < NBAND; ++b) {
        rumbscb[b].sprctl0 = roadscb[b].sprctl0 = BPP_4 | TYPE_NORMAL;
        rumbscb[b].sprctl1 = roadscb[b].sprctl1 = LITERAL | REHV;
        rumbscb[b].sprcoll = roadscb[b].sprcoll = NO_COLLIDE;
        rumbscb[b].data    = roadscb[b].data    = solid_img;
        rumbscb[b].vpos    = roadscb[b].vpos =
            SCREEN_H - 2 - (int)b * BAND_H;
        rumbscb[b].vsize   = roadscb[b].vsize   = (unsigned)BAND_H << 8;

        /* rumble -> road within a band; road -> next nearer band's rumble. */
        rumbscb[b].next = (char*)&roadscb[b];
        if (b) roadscb[b].next = (char*)&rumbscb[b - 1];
    }
    /* Sky feeds the farthest band; the nearest band's tail is relinked
    ** every frame in draw(). */
    sky_scb.next = (char*)&rumbscb[NBAND - 1];

    for (b = 0; b < NOBS; ++b) {
        conescb[b].sprctl0 = BPP_4 | TYPE_NORMAL;
        conescb[b].sprctl1 = LITERAL | REHV;
        conescb[b].sprcoll = NO_COLLIDE;
        conescb[b].data    = cone_img;
        conescb[b].penpal[0] = (PEN_NONE << 4) | PEN_CONE;
        conescb[b].penpal[1] = (PEN_CONEB << 4) | PEN_NONE;
    }
    car_scb.next = 0;

    new_game ();
    prev_joy = 0;

    for (;;) {
        joy = joy_read ();
        pressed = joy & ~prev_joy;
        prev_joy = joy;

        if (state == ST_READY) {
            if (pressed & JOY_BTN_1_MASK) state = ST_DRIVE;
        }
        if (pressed & JOY_OPT1_MASK) {
            new_game ();
        }

        if (state != ST_READY) {
            drive ();
        }

        draw ();
    }
}
