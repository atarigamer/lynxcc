<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Umbra: a 3D engine for the Lynx, and the game Pale Choir

Source of truth for `examples/games/palechoir`. The engine is in `engine/`, and
knows nothing of the game.

## 1. What it does

- Textured walls on a 32 x 32 grid, with textures one cell (32 texels) high.
- Up to 48 *sectors*. A cell belongs to a sector, which has its own floor and
  ceiling height, flats, riser and drop textures and darkness. Changing the
  tables at run time makes lifts, sliding doors, crushers and flickering light.
- Floors and ceilings shaded by row, with one tone sequence per flat.
- Darkness by distance and by sector, and a muzzle-flash glow.
- An open-sky panorama where the ceiling flat is `UM_SKY`.
- Billboards that walls, ledges and doors hide, column by column.
- A horizon that can move (shake) and an eye that can be at any height.

What it does not do: walls off the grid, rooms above rooms, sloped floors, or
textured (perspective) floors. In Doom's terms it has heights and light but not
arbitrary angles.

## 2. The frame

Everything on the screen is painted by Suzy, from one sprite chain:

1. `um_begin` lays the backdrop (sky, floor and ceiling bands) and casts 80 rays,
   each two pixels wide (40 of four pixels in low detail).
2. A ray walks the grid front to back. At every cell border it compares the two
   sectors: a higher floor gives a riser, a lower ceiling gives a drop, and a
   change of flat gives a floor or ceiling strip. A window (`wt`, `wb`) of rows
   still open narrows as it goes; the ray ends at a solid cell or when the window
   shuts. Each height is projected once and shared by the strips that meet there.
3. A strip is one texture column, stretched by Suzy. Strips go into 32 depth
   buckets. `um_sprite` puts billboards into the same buckets.
4. `um_draw` links the buckets far to near, adds the overlay chain, and starts
   Suzy.

Nothing is clipped in software. Nearer strips paint over farther ones, which is
what hides billboards behind walls and ledges at no cost.

A wall two cells tall or more uses its texture at double height, which halves the
sprites it needs.

### Limits

| | |
|---|---|
| Sprite pool | 240 SCBs of 24 bytes, 24 of them for billboards |
| `UM_MAXSTRIPS` | 216. A frame that reaches it has lost strips on the right |
| Map border | must be solid: rays carry no bounds test |
| Heights | 0-255 in 1/32 cell |

The game answers an overflow by casting the frame again in low detail, and goes
back to full detail once the view has been simple (84 strips) for 20 frames.

### Speed

Sampled from 24 random places in each level on the test bench (section 6), with
the whole game running: median 12-14 frames a second, 6-8 at worst, 16-20 at
best. About half of the sampled views were in low detail. Of a frame, Suzy takes
some 12 ms and the rest is the CPU: the caster, then building the chain.

## 3. Hardware notes

- A product must not be read before Suzy has finished: `MATHF` directly after
  the shortest wait is too early. The test bench reports such reads.
- The packer never emits a packed run of one pixel, which does not draw reliably;
  solid boxes therefore use a two-pixel run.
- An SCB must not place its pen palette at an address ending in `$FA`.

## 4. Memory

Both programs are linked with `exe.cfg` as raw images.

| Address | Contents |
|---|---|
| `$0100-$017F` | small tables in the unused half of the CPU stack page |
| `$0200-$71DD` | program and variables |
| `$71DE-$885F` | sprite pool; start-up code, and the overlay at `$7460`, share it |
| `$8860-$BDB7` | arena: the level's sprites, textures and song, or a picture |
| `$BDB8-$BDF7` | `struct state`, which survives a change of program |
| `$BDF8-$BEB7` | cart reader, resident so that one program can load the other |
| `$BEB8-$C037` | C stack |
| `$C038-` | the two screen pages |

Level packs contain absolute addresses, so run `make assets` after moving the
arena; `mkassets.py` takes the address from `exe.cfg`.

The overlay (`game/overlay.c`) holds what runs only between frames: loading a
level, the map and the pause menu. Its initialised data has its own segment,
`OVLDATA`, because cc65 emits a function's local tables inside that function's
code when code and data share a segment. The linker names the overlay file after
the program (`game.bin.ovl`): with a fixed name, linking the front end would
overwrite the game's overlay with an empty one.

## 5. The game

The cart holds a directory (`cart.s`) of 13 files: the front end, the game, five
levels, five pictures and the overlay. The programs start each other through
`cart_exec` and talk through `struct state`.

Levels are written in Python (`tools/levels.py`). The packer walks each with the
player's own movement rules and reports items out of reach,
places without a way back, or a missing exit.

The screen uses 16 greys. Effects replace the palette: red when hurt, orange near
explosions, gold while invulnerable, and at last a full-colour morning.

## 6. Testing

`tools/lynxtest.c` is a scriptable host program that models the CPU, Suzy, Mikey,
the cart and the joypad well enough to run the game, take screenshots, and
profile by symbol. Its timing is approximate. `tools/autoplay.py` plays on it: it
finds paths with the live sector heights, fights, and collects.

Results on the test bench: made invulnerable, the player finishes every level with
every enemy, relic and secret. On Novice without help it won 13 of 15 runs, each
level at least twice. On Vigil it wins levels 1, 2, 4 and 5 some of the time; level
3 has beaten it in every recent run. It fights plainly and does not take cover, so
read this as "can be finished", not as a measure of difficulty.

The player also found a pocket in level 3 between a dais and two braziers with no
way out. The level checker now treats braziers as solid.

Neither the engine nor the game has been run on a console.
