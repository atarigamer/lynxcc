/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in this directory.
*/

/*
** fontsheet.c - One sheet per Lynx graphics font, to compare how they look.
**
** Each page shows every character of one font at its native size: the name,
** the characters from space to ~, 16 per row, and a line of text. The fonts
** without lower-case letters show their capitals in those rows.
**
** Up or down switches to a game screen in the same font, with a title at twice
** the size, a menu, a status line and a message box. It is laid out from
** gfx_gettextwidth and gfx_gettextheight, so it fits every font.
**
** Every font has a selector function that links only that font. This program
** uses all of them through a table of function pointers, so it links them all;
** a game would call only the ones it needs.
**
** Controls:
**   A or right  next font
**   B or left   previous font
**   up or down  sheet / game screen
**
** Build:  cl65 -Ors -o fontsheet.lnx fontsheet.c
*/

#include <lynx/lynx.h>
#include <lynx/gfx.h>
#include <lynx/joystick.h>
#include <6502.h>

/* The page shown at the start: an index into fonts[]. */
#ifndef FIRST_FONT
#define FIRST_FONT 4
#endif
/* 0 starts with the sheet, 1 with the game screen. */
#ifndef FIRST_PAGE
#define FIRST_PAGE 0
#endif

typedef struct {
    void (*select) (void);
    const char* name;
} font_t;

static const font_t fonts[] = {
    { gfx_setfont_bitmap,     "System 8x8"   },
    { gfx_setfont_compact,    "Compact 5x5"  },
    { gfx_setfont_variable,   "Proportional" },
    { gfx_setfont_insertgame, "INSERT GAME"  },
    { gfx_setfont_arial,      "Arial"        },
    { gfx_setfont_atari,      "Atari"        },
    { gfx_setfont_haiku,      "Haiku"        },
    { gfx_setfont_bllbig,     "bll big"      },
    { gfx_setfont_bllsmall,   "bll small"    },
    { gfx_setfont_bllsmall2,  "bll small2"   },
    { gfx_setfont_blllittle,  "bll little"   },
    { gfx_setfont_thyrumbits, "Thyrum Bits"  }
};
#define FONT_COUNT (sizeof (fonts) / sizeof (fonts[0]))

static void draw_sheet (unsigned char n)
{
    static char line[17];
    unsigned char c = ' ';
    unsigned char height, pitch, x, y;

    fonts[n].select ();
    height = gfx_gettextheight ("");
    pitch = (height < 11) ? height + 2 : (height > 12) ? 12 : height;

    gfx_setcolor (COLOR_BLACK);
    gfx_clear ();

    gfx_setcolor (COLOR_YELLOW);
    gfx_outtextxy (4, 1, fonts[n].name);

    gfx_setcolor (COLOR_WHITE);
    for (y = 14; c < 0x80; y += pitch) {
        for (x = 0; x < 16; ++x) {
            line[x] = c++;
        }
        if (c == 0x80) {
            line[15] = '\0';            /* 127 has no glyph */
        }
        gfx_outtextxy (4, y, line);
    }

    gfx_setcolor (COLOR_GREEN);
    gfx_outtextxy (4, 101 - height, "The quick brown fox");
}

/* One solid pixel, stretched to a box by the SCB. The last pixels of a literal
** row are blank: Suzy drops the final one.
*/
static unsigned char pixel_img[] = { 0x03, 0x10, 0x00, 0x00 };

static SCB_REHV_PAL box_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, pixel_img, 0, 0, 0x0100, 0x0100,
    { 0, 0, 0, 0, 0, 0, 0, 0 }
};

static void box (int x, int y, unsigned char w, unsigned char h,
                 unsigned char color)
{
    box_scb.hpos = x;
    box_scb.vpos = y;
    box_scb.hsize = (unsigned)w << 8;
    box_scb.vsize = (unsigned)h << 8;
    box_scb.penpal[0] = color;          /* pixel value 1 */
    gfx_sprite (&box_scb);
}

/* A crystal, 7x10 pixels. Pixel values: 1 light, 2 middle, 3 dark. */
static unsigned char crystal_img[] = {
    0x05, 0x00, 0x01, 0x00, 0x00,
    0x05, 0x00, 0x11, 0x20, 0x00,
    0x05, 0x01, 0x11, 0x22, 0x00,
    0x05, 0x11, 0x12, 0x22, 0x30,
    0x05, 0x11, 0x12, 0x22, 0x30,
    0x05, 0x11, 0x12, 0x22, 0x30,
    0x05, 0x11, 0x12, 0x22, 0x30,
    0x05, 0x01, 0x12, 0x23, 0x00,
    0x05, 0x00, 0x12, 0x30, 0x00,
    0x05, 0x00, 0x02, 0x00, 0x00,
    0x00
};

static SCB_REHV_PAL crystal_scb = {
    BPP_4 | TYPE_NORMAL, LITERAL | REHV, NO_COLLIDE,
    0, crystal_img, 0, 0, 0x0100, 0x0100,
    { COLOR_WHITE, (COLOR_LIGHTBLUE << 4) | COLOR_VIOLET, 0, 0, 0, 0, 0, 0 }
};

static void crystal (int x, int y)
{
    crystal_scb.hpos = x;
    crystal_scb.vpos = y;
    gfx_sprite (&crystal_scb);
}

/* Draw s centred, moved d pixels to the right and down. */
static void centre (unsigned char y, const char* s, unsigned char color,
                    unsigned char d)
{
    gfx_setcolor (color);
    gfx_outtextxy (((int)(160 - gfx_gettextwidth (s)) >> 1) + d, y + d, s);
}

static void draw_game (unsigned char n)
{
    static const unsigned char stars[] = {
        9, 45,  21, 62,  5, 69,  17, 53,  28, 41,  12, 65,
        150, 47,  139, 60,  155, 64,  133, 42,  144, 54,  136, 69
    };
    static const char* const menu[] = { "Start game", "Options", "High scores" };
    unsigned char height, pitch, x, y, i;

    fonts[n].select ();
    height = gfx_gettextheight ("");
    pitch = (height < 11) ? height + 2 : height;

    /* Night sky, stars, hills and ground. */
    gfx_setcolor (COLOR_BLACK);
    gfx_clear ();
    for (i = 0; i < sizeof (stars); i += 2) {
        box (stars[i], stars[i + 1], 1, 1, COLOR_WHITE);
    }
    for (i = 0; i < 8; ++i) {
        box (i * 3, 79 - i, 52 - i * 6, 1, COLOR_DARKGREY);
        box (104 + i * 2, 79 - i, 56 - i * 4, 1, COLOR_DARKGREY);
    }
    gfx_setcolor (COLOR_GREEN);
    gfx_clearrows (80, 22);

    /* Status line. */
    gfx_setcolor (COLOR_BLUE);
    gfx_clearrows (0, height + 2);
    gfx_setcolor (COLOR_WHITE);
    gfx_outtextxy (3, 1, "Score 01250");
    gfx_setcolor (COLOR_YELLOW);
    gfx_outtextxy (158 - gfx_gettextwidth ("Lives 3"), 1, "Lives 3");

    /* Title, at twice the size with a red edge, between two crystals. */
    y = height + 5;
    gfx_settextscale (0x200, 0x200);
    centre (y, "Star Cave", COLOR_RED, 1);
    centre (y, "Star Cave", COLOR_YELLOW, 0);
    x = (160 - gfx_gettextwidth ("Star Cave")) >> 1;
    gfx_settextscale (0x100, 0x100);
    if (x > 12) {
        crystal (x - 12, y + height - 6);
        crystal (165 - x, y + height - 6);
    }

    /* Menu, between the title and the message box. */
    y += 2 * height;
    y += (unsigned char)(98 - height - y - 3 * pitch) >> 1;
    for (i = 0; i < 3; ++i) {
        centre (y, menu[i], (i == 0) ? COLOR_WHITE : COLOR_LIGHTGREY, 0);
        if (i == 0) {
            x = (160 - gfx_gettextwidth (menu[0])) >> 1;
            gfx_setcolor (COLOR_RED);
            gfx_outtextxy (x - 3 - gfx_gettextwidth (">"), y, ">");
        }
        y += pitch;
    }

    /* Message box. */
    y = 97 - height;
    box (4, y, 152, height + 4, COLOR_WHITE);
    box (5, y + 1, 150, height + 2, COLOR_BLUE);
    gfx_setcolor (COLOR_WHITE);
    gfx_outtextxy (8, y + 2, "Press A to start!");
}

void main (void)
{
    unsigned char font = FIRST_FONT;
    unsigned char page = FIRST_PAGE;
    unsigned char joy, pressed, prev = 0;

    gfx_init ();
    CLI ();
    while (gfx_busy ()) {}
    gfx_setdefpalette ();
    gfx_setframerate (60);
    gfx_setcollisiondetection (0);

    for (;;) {
        joy     = joy_read ();
        pressed = joy & (unsigned char)~prev;
        prev    = joy;

        if (pressed & (JOY_BTN_1_MASK | JOY_RIGHT_MASK)) {
            if (++font == FONT_COUNT) font = 0;
        }
        if (pressed & (JOY_BTN_2_MASK | JOY_LEFT_MASK)) {
            if (font == 0) font = FONT_COUNT;
            --font;
        }
        if (pressed & (JOY_UP_MASK | JOY_DOWN_MASK)) {
            page ^= 1;
        }

        while (gfx_busy ()) {}
        if (page == 0) {
            draw_sheet (font);
        } else {
            draw_game (font);
        }
        gfx_updatedisplay ();
    }
}
