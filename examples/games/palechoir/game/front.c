/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/




/*
** front.c - the front end of Pale Choir: title, menu, backstory, briefings,
** the tally after each level, and the ending. It is the program the cart boots;
** it starts the game program and gets control back from it (state.h).
**
** Pictures are 160 x 102 literal sprites, read into the level arena.
*/

#include <6502.h>
#include <string.h>
#include <lynx/gfx.h>
#include <lynx/joystick.h>
#include "state.h"
#include "audio.h"
#include "songs.h"

extern unsigned char text_x __zeropage, text_y __zeropage, text_pen __zeropage;
void __fastcall__ text (const char* s);
void __fastcall__ number (unsigned char n);

static unsigned         prev, hit;
static unsigned short   pal[16];
static unsigned char    have_pic;

/* ---- palettes --------------------------------------------------------------- */

#define GREY    0
#define RED     1
#define GOLD    2
#define DAWN    3

/* Set a palette at brightness 0-16. */
static void __fastcall__ shade (unsigned char kind, unsigned char bright)
{
    static unsigned char k, r, g, b, v;

    for (k = 0; k != 16; ++k) {
        v = ((unsigned)k * bright) >> 4;
        r = g = b = v;
        if (kind == RED) {
            g = b = v > 10 ? v - 6 : v >> 2;
        } else if (kind == GOLD) {
            b = v >> 2;
            g = v - (v >> 2);
        } else if (kind == DAWN) {              /* sea blue, rose, then gold */
            if (k < 5) { b = v + (v >> 1) + 1; r = v >> 1; }
            else if (k < 10) { g = v - (v >> 1); b = v - (v >> 2); }
            else { b = v - (v >> 1); }
            if (bright == 0) b = 0;
        }
        pal[k] = ((unsigned)g << 8) | (b << 4) | r;
    }
    gfx_setpalette16 (pal);
}

static void __fastcall__ wait (unsigned char frames)
{
    static unsigned char start;
    start = vbl;
    while ((unsigned char)(vbl - start) < frames) ;
}

static void __fastcall__ fade (unsigned char kind, unsigned char in)
{
    static unsigned char k;
    for (k = 0; k <= 16; k += 2) {
        shade (kind, in ? k : 16 - k);
        wait (3);
    }
}

/* ---- drawing ------------------------------------------------------------------- */

static void poll (void)
{
    static unsigned now;
    now = joy_read ();
    hit = now & ~prev;
    prev = now;
}

#define GO      (JOY_BTN_A_MASK | JOY_BTN_B_MASK)

static SCB_REHV_PAL pic_scb = {
    BPP_4 | TYPE_BACKNONCOLL, LITERAL | REHV, NO_COLLIDE, 0, ARENA, 0, 0, 0x0100, 0x0100,
    { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
};
static unsigned char texel[] = { 3, 0x80, 0x80, 0 };
static SCB_REHV_PAL box_scb = {
    BPP_4 | TYPE_NORMAL, PACKED | REHV, NO_COLLIDE, 0, texel, 0, 0, 0, 0, { 0x00 }
};

static void __fastcall__ box (unsigned char x, unsigned char y, unsigned char w, unsigned char h, unsigned char pen)
{
    box_scb.hpos = x;
    box_scb.vpos = y;
    box_scb.hsize = w << 8;
    box_scb.vsize = h << 8;
    box_scb.penpal[0] = pen;
    gfx_sprite (&box_scb);
}

static void __fastcall__ picture (unsigned char file)
{
    cart_open (file);
    cart_read (ARENA, 102 * 82 + 1);
    have_pic = 1;
}

/* Start a page: wait for a free one and lay down the backdrop */
static void page (void)
{
    while (gfx_busy ()) ;
    if (have_pic) gfx_sprite (&pic_scb);
    else gfx_clear ();
}

static void __fastcall__ at (unsigned char x, unsigned char y, const char* s)
{
    text_x = x + 1;                             /* a dark edge to stand out from pictures */
    text_y = y + 1;
    text_pen = 0;
    text (s);
    text_x = x;
    text_y = y;
    text_pen = 15;
    text (s);
}

static void __fastcall__ centred (unsigned char y, const char* s)
{
    at (80 - strlen (s) * 3, y, s);
}

/* ---- telling things ---------------------------------------------------------------- */

/* A page of text typed letter by letter over a picture. Lines end in \n; at most
** six of 26 letters. Returns 1 if the player pressed Option 1 to skip the lot. */
static unsigned char __fastcall__ tell (unsigned char file, unsigned char kind, const char* s)
{
    static char line[27];
    static unsigned char shown, n, c, y, skip;
    static const char* p;

    shade (kind, 0);
    picture (file);
    shown = 0;
    skip = 0;
    poll ();
    for (;;) {
        page ();
        box (0, 54, 160, 48, 0x01);
        n = 0;
        y = 57;
        c = 0;
        text_pen = 14;
        for (p = s; ; ++p) {
            if (*p == '\n' || *p == 0 || n == shown) {
                line[c] = 0;
                text_x = 3;
                text_y = y;
                text (line);
                c = 0;
                y += 7;
                if (*p == 0 || n == shown) break;
                ++n;
                continue;
            }
            if (c != sizeof (line) - 1) line[c++] = *p;     /* cut a line that is too long */
            ++n;
        }
        gfx_updatedisplay ();
        if (shown == 0) fade (kind, 1);
        if (*p) shown += 2;
        poll ();
        if (hit & JOY_OPT1_MASK) { skip = 1; break; }
        if (hit & GO) {
            if (*p == 0) break;
            shown = 255;                        /* the rest at once */
        }
        if (shown != 255 && (shown & 6) == 0 && *p) au_sfx (SFX_TICK);
    }
    au_sfx (SFX_TICK);
    fade (kind, 0);
    return skip;
}

static void story (void)
{
    if (tell (FILE_ROCK, GREY,
        "OUT PAST THE LAST LIGHT\n"
        "STANDS THE ROCK, AND ON IT\n"
        "THE ABBEY OF SAINT AVEL.\n"
        "IN 1911 THE SEA TOOK THE\n"
        "CAUSEWAY. NOBODY CAME TO\n"
        "ASK AFTER THE MONKS.")) return;
    if (tell (FILE_CHOIR, GREY,
        "THEY WENT ON SINGING. THEY\n"
        "CAST A BELL FROM DROWNED\n"
        "SHIPS AND TUNED IT TO ONE\n"
        "NOTE, AND THE NOTE DRANK\n"
        "THE COLOUR FROM THE WORLD."
        )) return;
    if (tell (FILE_CANTOR, GREY,
        "NOW ALL IS GREY. PAIN AND\n"
        "FIRE AND GRACE STILL SHOW.\n"
        "THE CANTOR MEANS TO RING\n"
        "ONCE MORE, FOR THE LIGHT\n"
        "ITSELF.")) return;
    tell (FILE_ROCK, RED,
        "THE LANTERN GUARD SENT\n"
        "TWELVE. YOU ARE CAPTAIN\n"
        "ODILE MARR, ONE EYE, ONE\n"
        "PISTOL, AND THE ONLY ONE\n"
        "WHO REACHED THE QUAY.\n"
        "BREAK THE BELL.");
}

static const char* const brief[5] = {
    "1. THE LANDING\n"
    "\n"
    "CLIMB FROM THE QUAY TO THE\n"
    "GATEHOUSE. THE WALL WALK\n"
    "RUNS TO A YARD WITH A\n"
    "DOOR INTO THE ROCK.",
    "2. THE REFECTORY\n"
    "\n"
    "THE CHAPEL IS LOCKED. ITS\n"
    "TUNING FORK LIES PAST THE\n"
    "KITCHEN FIRES. EMBER\n"
    "PLATES WILL THROW YOU UP.",
    "3. THE OSSUARY\n"
    "\n"
    "THEY BURY THEIR OWN HERE,\n"
    "AND NOT ALL STAY BURIED.\n"
    "WARDENS THROW FIRE. KEEP\n"
    "MOVING.",
    "4. THE ORGAN LOFT\n"
    "\n"
    "THE STAIR WINDS UP INSIDE\n"
    "THE TOWER. THE FORK IS IN\n"
    "THE SACRISTY, THE WAY OUT\n"
    "ON THE ROOF.",
    "5. THE PALE BELL\n"
    "\n"
    "THE CANTOR WAITS UNDER THE\n"
    "OPEN SKY. THE PLATES IN\n"
    "THE CORNERS REACH THE\n"
    "STORES. FINISH IT."
};
static const unsigned char brief_pic[5] = { FILE_ROCK, FILE_CHOIR, FILE_CHOIR, FILE_ROCK, FILE_CANTOR };

/* ---- starting and ending a level ------------------------------------------------------ */

static void enter_level (void)
{
    tell (brief_pic[STATE.level], GREY, brief[STATE.level]);
    STATE.playing = 1;
    au_song (0);
    shade (GREY, 0);
    cart_exec (FILE_GAME);
}

static void __fastcall__ ratio (unsigned char y, const char* name, unsigned char n, unsigned char of)
{
    text_pen = 14;
    text_x = 16;
    text_y = y + 1;
    text (name);
    text_x = 80;
    text_y = y;
    number (n);
    text_x = 110;
    text_y = y + 1;
    text ("OF");
    text_x = 122;
    text_y = y;
    number (of);
}

static void __fastcall__ big (unsigned char y, unsigned v)     /* up to 9999 */
{
    static char s[5];
    static unsigned char k, d;
    static const unsigned unit[4] = { 1000, 100, 10, 1 };

    for (k = 0; k != 4; ++k) {
        d = '0';
        while (v >= unit[k]) { v -= unit[k]; ++d; }
        s[k] = d;
    }
    text_x = 96;
    text_y = y;
    text (s);
}

static void tally (void)
{
    static unsigned char m;
    static unsigned s;

    have_pic = 0;
    shade (GREY, 0);
    m = 0;
    for (s = STATE.seconds; s >= 60; s -= 60) ++m;
    /* everything found and nobody spared earns a bonus */
    if (STATE.kills == STATE.nkills) STATE.score += 100;
    if (STATE.relics == STATE.nrelics) STATE.score += 100;
    for (;;) {
        page ();
        box (0, 0, 160, 16, 0x02);
        centred (6, "THE WAY IS OPEN");
        ratio (22, "CHOIR", STATE.kills, STATE.nkills);
        ratio (36, "RELICS", STATE.relics, STATE.nrelics);
        ratio (50, "SECRETS", STATE.secrets, STATE.nsecrets);
        text_x = 16;
        text_y = 65;
        text ("TIME");
        text_x = 80;
        text_y = 64;
        number (m);
        text_x = 110;
        text_y = 65;
        text ("M");
        text_x = 122;
        text_y = 64;
        number ((unsigned char)s);
        text_x = 16;
        text_y = 79;
        text ("SCORE");
        big (79, STATE.score);
        if (vbl & 32) centred (92, "PRESS A");
        gfx_updatedisplay ();
        if (pal[15] == 0) fade (GREY, 1);
        poll ();
        if (hit & GO) break;
    }
    fade (GREY, 0);
}

static void ending (void)
{
    au_song (song_dawn);
    tell (FILE_CANTOR, GOLD,
        "THE BELL CRACKS ON ITS OWN\n"
        "LAST NOTE. THE CANTOR HAS\n"
        "NO FACE UNDER THE MASK,\n"
        "ONLY A LONG BREATH OUT.");
    tell (FILE_DAWN, DAWN,
        "OVER THE BROKEN TOWER THE\n"
        "SUN COMES UP RED, AND THEN\n"
        "GOLD. YOU HAD FORGOTTEN\n"
        "GOLD. ODILE MARR SITS DOWN\n"
        "ON THE QUAY AND LOOKS AT\n"
        "THE SEA. IT IS BLUE.");
    picture (FILE_DAWN);
    poll ();
    do {
        page ();
        centred (8, "PALE CHOIR");
        centred (20, "THE END");
        at (24, 90, "SCORE");
        big (90, STATE.score);
        gfx_updatedisplay ();
        if (pal[15] == 0) fade (DAWN, 1);
        poll ();
    } while (!(hit & GO));
    fade (DAWN, 0);
    STATE.playing = 0;
}

/* ---- menu ------------------------------------------------------------------------------- */

static void controls (void)
{
    have_pic = 0;
    prev = 0xFFFF;
    do {
        page ();
        centred (3, "CONTROLS");
        at (4, 16, "PAD        WALK AND TURN");
        at (4, 25, "A          FIRE");
        at (4, 34, "B HELD     SIDESTEP");
        at (4, 43, "OPTION 1   CHANGE WEAPON");
        at (4, 52, "OPTION 2   MAP");
        at (4, 61, "PAUSE      PAUSE, OPTIONS");
        at (4, 75, "WALK INTO DOORS TO OPEN.");
        at (4, 84, "SOME WALLS ARE DOORS TOO.");
        gfx_updatedisplay ();
        poll ();
    } while (!(hit & GO));
    picture (FILE_TITLE);
}

/* Lines of a menu at the lower left; returns the row chosen, 255 for B */
static unsigned char __fastcall__ choose (const char* const* item, unsigned char count, unsigned char row)
{
    static unsigned char k, y;

    prev = 0xFFFF;
    for (;;) {
        page ();
        y = 102 - count * 7;
        for (k = 0; k != count; ++k) {
            if (k == row) box (2, y - 1, 76, 7, 0x03);
            at (10, y, item[k]);
            if (k == row) at (3, y, ">");
            y += 7;
        }
        gfx_updatedisplay ();
        if (pal[15] == 0) fade (GREY, 1);
        poll ();
        if (hit & JOY_UP_MASK) { row = row ? row - 1 : count - 1; au_sfx (SFX_TICK); }
        if (hit & JOY_DOWN_MASK) { row = row + 1 == count ? 0 : row + 1; au_sfx (SFX_TICK); }
        if (hit & JOY_BTN_A_MASK) { au_sfx (SFX_PISTOL); return row; }
        if (hit & JOY_BTN_B_MASK) return 255;
    }
}

static const char* m_main[5] = { "NEW GAME", "CONTINUE", "THE STORY", "CONTROLS", "MUSIC ON" };
static const char* const m_skill[3] = { "NOVICE", "VIGIL", "MARTYRDOM" };

static void title (void)
{
    static unsigned char k, row;

    au_song (song_hymn);
    shade (GREY, 0);
    picture (FILE_TITLE);
    row = STATE.playing ? 1 : 0;
    for (;;) {
        m_main[4] = au_musicon ? "MUSIC ON" : "MUSIC OFF";
        k = choose (m_main, 5, row);
        if (k != 255) row = k;
        switch (k) {
            case 0:
                k = choose (m_skill, 3, 0);
                if (k == 255) break;
                STATE.skill = k;
                STATE.level = 0;
                STATE.health = 100;
                STATE.rockets = 0;
                STATE.weapons = 1;
                STATE.weapon = 0;
                STATE.score = 0;
                STATE.deaths = 0;
                fade (GREY, 0);
                story ();
                enter_level ();
                break;
            case 1:
                if (!STATE.playing) { au_sfx (SFX_REFUSE); break; }
                fade (GREY, 0);
                enter_level ();
                break;
            case 2:
                fade (GREY, 0);
                story ();
                picture (FILE_TITLE);
                break;
            case 3:
                controls ();
                break;
            case 4:
                au_musicon ^= 1;
                STATE.music = au_musicon;
                break;
        }
    }
}

void main (void)
{
    static unsigned char mode;

    cart_init ();
    gfx_init ();
    au_init ();
    CLI ();
    if (STATE.magic != STATE_MAGIC) {
        memset (&STATE, 0, sizeof (STATE));
        STATE.magic = STATE_MAGIC;
        STATE.sound = STATE.music = 1;
    }
    au_sfxon = STATE.sound;
    au_musicon = STATE.music;
    mode = STATE.mode;
    STATE.mode = MODE_BOOT;
    if (mode == MODE_DONE) {
        if (STATE.level == 4) {
            tally ();
            ending ();
        } else {
            au_song (song_hymn);
            tally ();
            ++STATE.level;
            if (STATE.health < 50) STATE.health = 50;
            enter_level ();
        }
    }
    title ();
}
