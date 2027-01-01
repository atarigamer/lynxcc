<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Lynx graphics: linking only the fonts a program uses

Status: implemented (2027-01-01).

## 1. Rule

A font is linked only if the program uses it:

| The program | Fonts linked |
|-------------|--------------|
| draws no text | none |
| draws text and selects no font | 8×8 |
| calls `gfx_setfont_xxx` functions | exactly those |
| calls `gfx_setfont` | 8×8, 5×5, proportional (plus any selected by function) |

Each selector names only its own font and builder
(`LYNX_GFX_FONTINSERT_DESIGN.md` §4). That left the 8×8 font, which every program
with text carried because `gfx_buildptr` starts with its builder.

## 2. The font that text starts with

`build8x8` is a module of its own (`gfx-text8x8.s`), and `gfx_buildptr` starts with
the symbol `gfx_startbuild`. Which module supplies it is decided by ld65, which goes
through a library in the order of its modules and takes one when it exports a symbol
that is missing at that point. `libraries.mk` adds them to the library in alphabetical order (`$(sort)`):

| Module | Exports | Imports |
|--------|---------|---------|
| `gfx-setfontbitmap` | selector | `gfx_selbuild` |
| `gfx-setfont…` (the others) | selector | `gfx_startbuild` |
| `gfx-startfont1` | `gfx_selbuild` = `build8x8` | `build8x8` |
| `gfx-startfont2` | `gfx_startbuild` = `gfx_selbuild` | `gfx_selbuild` |
| `gfx-startfont3` | `gfx_selbuild`: an `rts` | |
| `gfx-text` | `gfx_outtext` … | `gfx_startbuild` |
| `gfx-textstart` | `gfx_startbuild` = `build8x8` | `build8x8` |

* No selector: nothing needs `gfx_startbuild` before `gfx-text`, so `gfx-textstart`
  supplies it.
* Another font only: `gfx-startfont2` supplies it and `gfx-startfont3` the `rts`. The
  8×8 font is not linked.
* The 8×8 font and another: `gfx-startfont1` comes before `gfx-startfont3`, and text
  starts with the 8×8 font.

The names carry the order, so they must not be changed without checking it. Each of
these modules exports one symbol, so it is never linked for another reason and the two
definitions of a symbol never meet. ar65 warns that both symbols are duplicated in the
library. That is expected.

If a selector is only found missing after `gfx-text` was linked, for instance because a
library that comes later calls it, the 8×8 font is linked as well. That costs space and
nothing else.

## 3. Consequence

A program that draws text in the 8×8 font without selecting it, and then selects
another font, has no 8×8 font: the first text does not appear. Such a program must call
`gfx_setfont_bitmap`. The linker can't tell this use from a program that selects its
font first. This and the three fonts of `gfx_setfont` are described for users in
`doc/lynx_gfx_fonts.html` ("Which fonts are linked") and `doc/migrating.html` §10. An
`rts` draws nothing, which is safe; starting with a null pointer would
crash.

## 4. Size

Compared with a program that uses only the 8×8 font, one that uses only the 5×5 font is
264 bytes smaller, and one with a proportional caps font 168 bytes. All programs that
use another font are about 870 bytes smaller than before.

## 5. Verification

`tests/compiler/font_link_check.py` links programs for each row of §1 and for
combinations, and compares the font modules in their map files.
