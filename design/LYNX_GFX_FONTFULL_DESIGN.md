<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Lynx graphics: proportional fonts with lower-case letters

Status: implemented (2027-01-01). Three fonts by Karri Kaksonen (Arial, Atari and
Haiku) and the builder that draws them.

## 1. Sources

| Font | Source | Cell | Baseline row | Glyph width |
|------|--------|------|--------------|-------------|
| Arial | <https://bitbucket.org/karri/arial> | 12 | 8 | 1–11 px |
| Atari | <https://bitbucket.org/karri/atari> | 8 | 5 | 1–4 px |
| Haiku | <https://bitbucket.org/karri/haiku> | 11 | 7 | 1–9 px |

They are included with the author's permission. The repositories state no license,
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

## 2. Format

One block, found through `gfx_advtab`:

| Offset | Contents |
|--------|----------|
| 0 | 96 advances, for ASCII 32–127 |
| 96 | 4 table indices (ASCII − 32) of the glyphs wider than 8 px, `$FF` = unused |
| 100 | 96 glyphs of `gfx_fontheight` bytes, top row first, ink left-aligned from bit 7, 1 = ink |
| 100 + 96 × rows | columns 8 and up of the wide glyphs, in the order of the list |

Only four glyphs of Arial (`% @ W w`) and of Haiku (`M W m w`) are wider than a
byte. Storing their right-hand part as extra glyph slots keeps the other 92 at one
byte per row. The list starts at offset 96 and the extra slots at slot 96, so the
offset of a list entry is the number of its slot.

## 3. Builder

`buildfull` (`gfx-textfull.s`) packs the string into one 1-bpp sprite like
`buildvar`, so a scaled text keeps its spacing. It names no font, so it links none.

* **Buffer.** 20 characters of 12 pixels need 30 bytes per row, 12 rows and the
  offset bytes: 373 bytes. `text_bitmap` has 177. `buildfull` has its own buffer
  instead of a bigger shared one, which every program with text would pay for. It
  points the text sprite at it for the draw and back at `text_bitmap` afterwards.
* **No folding.** `str_advance`, shared with the width query, folds a–z onto A–Z
  for the caps fonts. Bit 7 of `gfx_pitch` turns that off. `gfx_pitch` has no other
  use while `gfx_advtab` is set, and every selector sets it, so no new variable is
  needed. This makes `str_advance` 3 bytes longer.
* **Limits.** The total advance of 20 characters must fit a byte, so an advance can
  be at most 12 (`MAXADV`); `MAXROWS` is 12. A higher or wider font needs a larger
  value there.

## 4. Selectors and size

`gfx_setfont_arial`, `gfx_setfont_atari` and `gfx_setfont_haiku` follow
`LYNX_GFX_FONTINSERT_DESIGN.md` §4: one function per font and no `GFX_FONT_XXX` id.
Compared with a program that uses only the 8×8 font:

| Font | Code and data | Buffer |
|------|---------------|--------|
| Arial | 1633 bytes | 380 bytes |
| Atari | 1201 bytes | 380 bytes |
| Haiku | 1533 bytes | 380 bytes |

Code (333 bytes, of which the builder is 299) and buffer are shared when a program
uses more than one of them.

## 5. Font sheets

`examples/suzy/fontsheet.c` shows a sheet of each of the seven fonts on the Lynx.
`doc/lynx_gfx_fonts.html` draws the same sheets from the glyph data in the page,
above the glyph table. A new font needs an entry in both: in `fonts[]` of the
example, and in `DATA`, `FONTS` and a `sheet-xxx` heading of the page.

## 6. Verification

The sheets on lynxrun were compared pixel by pixel with sheets composed from the
source PCX images, for all three fonts and all characters. `tests/hardware/examples_check.py`
compares the screen of `suzy/fontsheet` with the recorded one.
