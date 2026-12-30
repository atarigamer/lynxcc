<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Lynx graphics: the "INSERT GAME" font

Status: implemented (2026-12-31). A fourth bitmap font: the lettering of the
screen the Atari Lynx shows when it cannot load a cartridge.

## 1. Source

The font sheet by K-Retro Gaming, licensed CC BY 4.0:
<https://atarilynxvault.com/pages/insert-game-font-from-atari-lynx>
(`InsertGame.png`, 68×74 pixels, 1 image pixel per font pixel). It holds A–Z,
0–9, `-` and `+`: 38 glyphs, all 5 rows high. `M` and `W` are 5 px wide, `G`,
`K`, `N` and `Q` 4 px, the rest 3 px. The words `INSERT GAME FONT` at the top of
the sheet use the same shapes.

The other 32 slots (space, punctuation, `@`, brackets) are copied from
`gfx-fontvar.s`, which has the same cap height and a 1-px stroke. In
`gfx-fontinsert.s` the glyphs taken from the sheet are marked `[X]`.

## 2. Format

That of the proportional font (`LYNX_GFX_FONTVAR_DESIGN.md` §3): the same 70
slots with a–z folded onto A–Z, 5 bytes per glyph, ink left-aligned from bit 7,
and an advance per glyph (ink width + 1). 420 bytes.

## 3. One builder for both proportional fonts

`buildvar` used to name `gfx_fontvar` and `gfx_fontadv`, so it always linked
that font. It now reads the font through `gfx_advtab`, the pointer the width
query already used. A font in this format is one block: 70 advances, directly
followed by the glyphs, so glyph `t` is at `gfx_advtab + 70 + 5t`, which is
`gfx_advtab + 5(t + 14)`. Both font files assert the layout. `buildvar` is 14
bytes longer than before, and its output for the proportional font is the same
(the recorded screen of `suzy/fontvar` did not change).

## 4. Selecting it

```c
void gfx_setfont_insertgame (void);     /* gfx-setfontinsert.s */
```

There is deliberately no `GFX_FONT_INSERTGAME` constant. `gfx_setfont` gets the
font at run time, so it has to reference every builder and font it can select,
and the linker keeps them all. A fourth id would have added 420 bytes and more to
every program that calls `gfx_setfont`. A function per font lets the linker
leave out the fonts that are not used. `gfx_setfont` still switches back to the
other fonts, because it sets all four font variables.

`gfx_font` and `build8x8` are linked with any text output, since they are the
default (`gfx_buildptr` in `gfx-text.s`).

## 5. Verification

`examples/suzy/fontinsert.c` prints all glyphs from the sheet at 1× and the title
at 3×, centred with `gfx_gettextwidth`. `tests/hardware/examples_check.py`
compares its screen with the recorded one. Its map file shows `gfx-fontinsert.o`
and `gfx-textvar.o`, but neither `gfx-fontvar.o` nor `gfx-font5x5.o`.
