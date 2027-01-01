<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Lynx graphics: proportional fonts with lower-case letters

Status: implemented (2027-01-01). Three fonts by Karri Kaksonen (Arial, Atari and
Haiku), four from 42Bastian Schick's new_bll, Thyrum Bits by AtariLynx Lover and
Karri Kaksonen, and the builder that draws them.

## 1. Sources

| Font | Source | Cell | Baseline row | Glyph width |
|------|--------|------|--------------|-------------|
| Arial | <https://bitbucket.org/karri/arial> | 12 | 8 | 1–11 px |
| Atari | <https://bitbucket.org/karri/atari> | 8 | 5 | 1–4 px |
| Haiku | <https://bitbucket.org/karri/haiku> | 11 | 7 | 1–9 px |
| BLL big | `font/big.fnt` of <https://codeberg.org/42Bastian/new_bll> | 13 | 11 | advance 3–11 px |
| BLL small | `font/small.fnt` | 9 | 7 | advance 2–7 px |
| BLL small 2 | `font/small2.fnt` | 8 | 6 | advance 2–6 px |
| BLL little | `font/little.fnt` | 7 | 5 | advance 3–6 px |
| Thyrum Bits | `thyrumbits.zip` in <https://forums.atariage.com/topic/228139-theoretical-lynx-font/> | 9 | 6 | 1–7 px |

Karri Kaksonen's fonts are included with the author's permission. The repositories state no license,
so the three font files have a credit and no MPL notice
(`LYNX_LICENSE_POLICY_DESIGN.md` §3.1).

Each source holds one PCX image per character and a `Makefile` with the baseline
of each. The glyphs, their positions and their widths (image width + 1) are taken
over unchanged, including the `g` of Arial, which sits one pixel lower than `p` and
`q`. A space is as wide as in the original: 4, 2 and 4 pixels.

The Atari and Haiku originals have no `[ \ ] ^ ` { | } ~`. Those were drawn for
lynxcc and are marked `[D]` in the font files; `\` is a mirrored `/`.

The originals draw one sprite per character at a position on the baseline. Here a
text is positioned by the top left corner of its first cell, as with every other
Lynx graphics font.

The new_bll fonts (commit 90b58185) are under the Apache License 2.0. Only ASCII
32–127 is taken over, unchanged; the accented letters, arrows and box-drawing
characters are left out. `small_gr.fnt` is the same as `small.fnt` in that range, so
it is not a font of its own here. The advance is the width stored in the font, and
some glyphs have ink in its last column.

Thyrum Bits was posted as C source with one sp65 sprite per character. The glyphs were
decoded from the sprite data, with the baseline at the action point. It has no
`\ ^ ` { | } ~`; those were drawn for lynxcc and are marked `[D]`. Its author
published it for others to use in their games; the font file credits both.

## 2. Format

One block, found through `gfx_advtab`:

| Offset | Contents |
|--------|----------|
| 0 | 96 advances, for ASCII 32–127 |
| 96 | 8 table indices (ASCII − 32) of the glyphs wider than 8 px, `$FF` = unused |
| 104 | 96 glyphs of `gfx_fontheight` bytes, top row first, ink left-aligned from bit 7, 1 = ink |
| 104 + 96 × rows | columns 8 and up of the wide glyphs, in the order of the list |

Only a few glyphs are wider than a byte: `% @ W w` in Arial, `M W m w` in Haiku and
`% / M N W \ m w` in BLL big. Storing their right-hand part as extra glyph slots keeps the
others at one byte per row. The list starts at offset 96 and the extra slots at slot
96, so the offset of a list entry is the number of its slot. An unused entry ends the
list.

## 3. Builder

`buildfull` (`gfx-textfull.s`) packs the string into one 1-bpp sprite like
`buildvar`, so a scaled text keeps its spacing. It names no font, so it links none.

* **Buffer.** 20 characters of 12 pixels and a spare one need 31 bytes per row, 13
  rows and the offset bytes: 417 bytes. The spare pixel is there because Suzy drops
  the last one of a row, which can be ink in the new_bll fonts. `text_bitmap` has 177. `buildfull` has its own buffer
  instead of a bigger shared one, which every program with text would pay for. It
  points the text sprite at it for the draw and back at `text_bitmap` afterwards.
* **No folding.** `str_advance`, shared with the width query, folds a–z onto A–Z
  for the caps fonts. Bit 7 of `gfx_pitch` turns that off. `gfx_pitch` has no other
  use while `gfx_advtab` is set, and every selector sets it, so no new variable is
  needed. This makes `str_advance` 3 bytes longer.
* **Limits.** The total advance of 20 characters must fit a byte, so an advance can
  be at most 12 (`MAXADV`); `MAXROWS` is 13. A higher or wider font needs a larger
  value there.

## 4. Selectors and size

`gfx_setfont_arial`, `_atari`, `_haiku`, `_bllbig`, `_bllsmall`, `_bllsmall2`,
`_blllittle` and `_thyrumbits` follow `LYNX_GFX_FONTINSERT_DESIGN.md` §4: one function per font and no
`GFX_FONT_XXX` id. A program that uses one of them doesn't carry the 8×8 font
(`LYNX_GFX_FONTLINK_DESIGN.md`). Compared with a program that uses only that one:

| Font | Code and data | Buffer |
|------|---------------|--------|
| Arial | +746 bytes | +424 bytes |
| Atari | +314 bytes | +424 bytes |
| Haiku | +646 bytes | +424 bytes |
| BLL big | +898 bytes | +424 bytes |
| BLL small | +410 bytes | +424 bytes |
| BLL small 2 | +314 bytes | +424 bytes |
| BLL little | +218 bytes | +424 bytes |
| Thyrum Bits | +410 bytes | +424 bytes |

The builder (301 bytes) and its buffer are shared when a program uses more than one
of them.

## 5. Font sheets and game screens

`examples/suzy/fontsheet.c` shows a sheet of each of the twelve fonts on the Lynx, and
a game screen that is laid out for the metrics of the font. Built with
`-DFIRST_FONT=n -DFIRST_PAGE=p` it starts on any of these pages.

`doc/lynx_gfx_fonts.html` draws the same sheets from the glyph data in the page,
above the glyph table. Below each sheet it shows the game screen at 1× and 4×. Both
are the same file, `doc/img/font-xxx.png`, a 160×102 capture from lynxrun; the page
scales it by a whole number without smoothing, so every Lynx pixel is a 4×4 square.

A new font needs an entry in `fonts[]` of the example, in `DATA` and `FONTS` of the
page, a `sheet-xxx` section there, and a capture.

## 6. Verification

The sheets on lynxrun were compared pixel by pixel with sheets composed from the
original files (PCX images, `.fnt` and sprite data), for all eight fonts and all characters.
`tests/hardware/examples_check.py` compares the screen of `suzy/fontsheet` with the
recorded one.
