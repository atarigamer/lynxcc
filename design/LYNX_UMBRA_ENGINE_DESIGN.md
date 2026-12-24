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
That return must happen before a cast. `um_detail` resizes every strip in the pool,
so between cast and draw it leaves gaps between the strips for one frame.

### Speed

Sampled from 24 random places in each level on the test bench (section 6), with
the whole game running and artwork streaming from the cart: median 10-12 frames a
second, 8 at worst, 16-20 at best. About half of the sampled views were in low
detail. Of a frame, Suzy takes some 12 ms and the rest is the CPU: the caster,
then building the chain. Reading from the cart costs some 2.6 ms per object, and
7% of the time while the player keeps turning in a busy room.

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
| `$8860-$BDB7` | arena: the level's sky, flats and song, then the artwork cache; or a picture |
| `$BDB8-$BDF7` | `struct state`, which survives a change of program |
| `$BDF8-$BEB7` | cart reader, resident so that one program can load the other |
| `$BEB8-$C037` | C stack |
| `$C038-` | the two screen pages |

Level packs contain absolute addresses, so run `make assets` after moving the
arena; `mkassets.py` takes the address from `exe.cfg`.

The overlay (`game/overlay.c`) holds what runs only between frames: loading a
level, the map, the pause menu and the "continue?" screen. Its initialised data has its own segment,
`OVLDATA`, because cc65 emits a function's local tables inside that function's
code when code and data share a segment. The linker names the overlay file after
the program (`game.bin.ovl`): with a fixed name, linking the front end would
overwrite the game's overlay with an empty one.

### Artwork streamed from the cart

Enemy frames, wall textures, some items, weapons in the hand and faces stay on the cart until
they are first seen (`game/stream.s`). Memory holds 21-23 cache cells of 552
bytes, against 128 objects in the bank, so a level may use every kind of enemy
and 16 wall textures.

- *The bank* (`gen/bank.bin`) starts on a cart block, and no object crosses a
  block. Reading one is therefore a seek and a tight loop with no block checks.
  `game/bank.inc` holds each object's block and offset, two bytes in all.
- *Billboards* take one cell. `frame (object)` returns the address, reading it on
  a miss.
- *Textures* take an even cell and the next. The cart has only their pens (513
  bytes); the reader builds the column directory and 16 Suzy columns from them.
  Columns 16-31 must mirror or repeat the first 16, and the packer checks it.
- *The engine's side*: assembled with `UM_STREAM`, `texcol` calls `um_miss` for a
  texture whose `um_texhi` is 0, in the middle of the cast, so nothing pops in.
  Without `UM_STREAM` the engine needs no cache and all textures must be loaded.
- *Eviction* takes the cell unused for longest, but never one used in this frame,
  because the sprite chain points into it. When every cell is in use, an enemy is
  shown in a similar frame that is present, and a wall in another texture.
  `st_full` counts these cases and `st_lost` the enemies not drawn at all; the
  samples above gave 20 of the first, all in level 4, and none of the second.
- *Weapon and face* have fixed buffers of their own, read when they change.

Reads happen only while Suzy is idle: `gfx_sprite` returns when it has finished.

## 5. The game

The cart holds a directory (`cart.s`) of 14 files: the front end, the game, five
levels, five pictures, the overlay and the artwork bank. It uses 138 KB of 256. The programs start each other through
`cart_exec` and talk through `struct state`.

Levels are written in Python (`tools/levels.py`). The packer walks each with the
player's own movement rules and reports items out of reach,
places without a way back, or a missing exit.

Doors are drawn with pens above 7, which darkness does not shade, so they show at
any distance. Secret doors look like the wall around them.

The screen uses 16 greys. Effects replace the palette: red when hurt, orange near
explosions, gold while invulnerable, and at last a full-colour morning.

### Three palettes on one screen

The status bar has 16 colours of its own, and so has the line of a message while
one shows. `game/raster.s` changes the palette during the picture:

| When | Rows | Palette |
|---|---|---|
| vertical blank | 0-8 | with a message: pens 1 and 15 only, strip and letters |
| row 8, or the blank without a message | 9-83 | the view, with whatever tint it has |
| row 84 | 84-101 | the status bar |

Pens of the bar: 0 black, 1-3 wells, bar and edge, 4 shadow, 5-8 skin, 9 health
(green, yellow below 50, red below 25), 10 hair and brass, 11 blood, 12-13 steel,
14-15 gold. Pens 1-3 follow the hue of a message: green for health, cyan for arms,
gold for the key, relics and divinity, orange for warnings, violet for places; red
while she is hurt. The face is the only artwork stored as pens of the bar;
`portrait` in `tools/render.c` picks them by the part of the head a pixel shows.

Timer 1 runs once for each change and calls a little early; the handler then waits
for `TIM2CNT`, which shows 101 on row 0. The changes start on rows of one tone, so
the row they take is not noticed. `ras_off` must run before other screens (map,
pause) appear; `overlay` in `game.c` does that. The continue screen shows the face,
so it calls `ras_show` to use the bar's palette throughout.

## 6. Testing

`tools/lynxtest.c` is a scriptable host program that models the CPU, Suzy, Mikey,
the cart and the joypad well enough to run the game, take screenshots, and
profile by symbol. Its timing is approximate. `tools/autoplay.py` plays on it: it
finds paths with the live sector heights, fights, and collects.

Results on the test bench: made invulnerable, the player finishes every level with
every enemy, relic and secret. On Novice without help it won 19 of 20 runs. On
Vigil it won 8 of 15: every level but the fourth at least once. It fights plainly and does not take cover, so
read this as "can be finished", not as a measure of difficulty.

The player also found a pocket in level 3 between a dais and two braziers with no
way out. The level checker now treats braziers as solid.

Neither the engine nor the game has been run on a console.
