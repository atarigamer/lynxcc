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
** Every font has a selector function that links only that font. This program
** uses all of them through a table of function pointers, so it links them all;
** a game would call only the ones it needs.
**
** Controls:
**   A or right  next font
**   B or left   previous font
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
    { gfx_setfont_haiku,      "Haiku"        }
};
#define FONT_COUNT (sizeof (fonts) / sizeof (fonts[0]))

static void draw_sheet (unsigned char n)
{
    static char line[17];
    unsigned char c = ' ';
    unsigned char height, pitch, x, y;

    fonts[n].select ();
    height = gfx_gettextheight ("");
    pitch = (height < 11) ? height + 2 : height;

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

void main (void)
{
    unsigned char font = FIRST_FONT;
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

        while (gfx_busy ()) {}
        draw_sheet (font);
        gfx_updatedisplay ();
    }
}
