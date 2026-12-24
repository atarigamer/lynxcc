<!--
SPDX-License-Identifier: MIT
Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
See the LICENSE file in the examples directory.
-->

# Pale Choir

A first-person shooter for the Atari Lynx, and **Umbra**, the reusable 3D engine
under it.

In 1911 the sea took the causeway to the abbey of Saint Avel. The monks went on
singing. They cast a bell from drowned ships, and its note drank the colour from
the world. You are Captain Odile Marr of the Lantern Guard, the only one of
twelve to reach the quay. Climb the rock and break the bell.

Everything is grey, except pain (red), fire (orange), divinity (gold) and the
morning after. The status bar has
colours of its own, and messages colour their line and the bar's background.

## Playing

| Input | Action |
|---|---|
| Pad | walk and turn |
| A | fire |
| B held + left/right | sidestep |
| Option 1 | change weapon |
| Option 2 | map |
| Pause | pause; music, sound, detail, leave |

Doors have glowing arrows; walk into them to open them. Some walls are doors too. Glowing plates throw you
into the air, and you can steer while you fly. Locked doors want the tuning fork.
Barrels explode. When you die you may continue, which starts the level again with
the weapons you brought to it, or go back to the title.

Five levels, three difficulties, three weapons, four kinds of enemy. Enemies are
seen from eight directions, and their artwork, the walls, the weapons and the
face are read from the cart as they are needed, in the middle of play. Sister and
choir speak; their voices are synthesised by `tools/speak.c`.

## Building

`make` builds `palechoir.lnx` (a 1024-byte-block cart image) with nothing but the toolchain.
The packed levels, pictures and sprites are committed; to change them:

- `make art` renders `art/*.pgm` from the shapes described in `tools/render.c`
- `make assets` packs the art, the levels (`tools/levels.py`) and the songs
  (`tools/songs.py`), and checks every level for unreachable places and traps

## Files

| Path | What it is |
|---|---|
| `engine/` | Umbra: `umbra.h` is the interface, `umbra.s` the caster |
| `game/game.c` | main loop, status bar, palette effects |
| `game/player.c` | movement, weapons, doors, lifts, crushers |
| `game/things.c`, `fast.s` | enemies, missiles, items |
| `game/stream.s` | the artwork cache: reads from the cart what is about to be drawn |
| `game/raster.s` | palettes of their own for the message line and the status bar |
| `game/speech.s` | speech, read from the cart while it plays |
| `game/overlay.c` | level start, map, pause, "continue?": loaded only when needed |
| `game/front.c` | title, menu, story, briefings, results, ending |
| `game/audio.s` | three-voice music and two-slot effects from the VBL interrupt |
| `game/chain.s`, `cart.s`, `*.cfg` | cart directory, loader, memory layout |
| `tools/` | art renderer, speech synthesiser, packer, levels, songs, test bench, automatic player |

To use the engine alone, take `engine/` and read `engine/umbra.h`; the memory
layout and limits are in `design/LYNX_UMBRA_ENGINE_DESIGN.md`.

## Testing

`make lynxtest` builds a small scriptable Lynx test bench. `tools/autoplay.py`
plays the levels on it, collecting everything, and reports the outcome:

    python3 tools/autoplay.py 1 2 3 4 5 --skill 1

Its frame rates are estimates: the bench models the hardware's timing only
approximately. The game has not been run on a console.
