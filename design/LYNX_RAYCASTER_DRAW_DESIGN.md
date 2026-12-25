<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: raycaster draw pipeline — one master sprite chain, text last, OPT1 text toggle

Scope: how `examples/games/raycaster.c` issues its per-frame draw calls, and
how to evolve it so that (1) **every** sprite in the frame is painted by a
single chained Suzy engine run instead of a handful of separate
`gfx_sprite()` launches, (2) all glyph text (`gfx_outtextxy`) is emitted after
the last sprite, and (3) the Option-1 button toggles that text on and off at
runtime. This document is the source of truth for that pipeline; it is a plan
for a **lynxcc** example, not an SDK API change.

> **Status — implemented 2026-07-18.** Goals A, B and C are all done and
> GearLynx-verified. Goal A (§2): every sprite in the frame — sky, the 80 wall
> columns, the visible billboards, the gun, the muzzle flash and the three
> status-bar pieces — is now one master `.next` chain launched by a single
> `gfx_sprite(&sky_scb)`; `guard_scb` became `guardscb[NENEMY]` and the variable
> joints (wall tail, enemy links, `gun_scb.next` → flash/hud) are relinked each
> frame in `project_enemies()`, with the static joints set once in `main()`.
> Goal B (§3): `draw_hud` split into the always-drawn status-bar sprites (now
> chain members) and `draw_hud_text` (gated readouts); all glyph text is emitted
> last in one block. Goal C (§4): Opt&nbsp;1 toggles that text block. The frame's
> start-of-game output is byte-hash-identical to the pre-refactor build (the §6
> item-1 regression check). The separate §8 compute-side work is complete:
> §8.1–§8.3 implemented (cast_walls() now issues zero Suzy divides) plus §8.4's
> DDA row pointer; §8.4's other two ideas are documented as declined (the
> accumulator narrowing is numerically unsound and the projection dedup changes
> gameplay — see §8.4).
>
> The second optimization pass (§9) is **implemented 2026-07-18** except for
> its two explicitly-conditional items: §9.3 item 8 is *declined* (the sprite
> launch is synchronous by library design, so there is nothing to overlap —
> see §9.3) and the §9.2/§9.3 items that change pixels are behind the Opt 2
> toggle exactly as planned. Measured on GearLynx (§9.0 method): idle
> 5 → 20 fps, walking 5 → 12.5 fps, turning 5 → 8.5 fps (13.5 fps in the
> Opt 2 half-resolution mode). The start-of-game frame stays byte-identical
> to the pre-§9 build.
>
> A third pass (§9.5) is **implemented 2026-08-04**: the §9.1 item-4
> zero-page hoist had missed the functions' own loop-carried locals, and the
> generated code showed it. §9.5 hoists `cast_walls()`' column counter, slice
> pen and running SCB pointer (item 1), caches the walk/strafe steps in
> `update_camera()` (item 2), gives `update_enemies()` a zero-page running
> pointer (item 3), snapshots the billboard candidates' offsets so
> `project_enemies()` never re-reads `enemy[]` (item 4) and splits the
> turn-frame ray-cache ramp into exact 16.16 zp accumulators (item 5). All
> five are pixel-identical by construction (scratch relocation and re-timing
> of unchanged arithmetic); item 5 is additionally proven bit-exact in
> software over all 256 angles × both quality modes. Declined ideas are
> recorded in §9.5. Neither GearLynx available on this host renders a usable
> headless frame (Linux aarch64 binary; the macOS app's headless screenshot
> is black), so the §9.4 frame-compare sign-off is still owed for this pass.

## 1. Current draw order

`draw()` today runs, in sequence:

1. `gfx_clear()` — floor fill (a screen clear, not a sprite).
2. `gfx_sprite(&sky_scb)` — ceiling band.
3. `gfx_sprite(&wallscb[0])` — the one existing chain: 80 wall columns linked
   `wallscb[i].next = &wallscb[i+1]`, terminated `wallscb[NCOL-1].next = 0`.
4. `draw_enemies()` — a loop of `gfx_sprite(&guard_scb)`, one launch per visible
   billboard, reusing a single SCB whose fields are rewritten each iteration.
5. `gfx_sprite(&gun_scb)`, then conditionally `gfx_sprite(&flash_scb)`.
6. crosshair `gfx_outtextxy(..., "+")`.
7. `draw_hud()` — `gfx_sprite` of panel, highlight edge and face, then the four
   `gfx_outtextxy` readouts.
8. game-over / wave-clear banners (`gfx_outtextxy`).
9. `gfx_updatedisplay()`.

Every sprite is a separate CPU-issued launch, and text is interleaved at steps
6, 7 and 8. The wall run already proves the pattern we want everywhere: build
the SCB fields ahead of time (in `cast_walls()` / `project_enemies()`, where all
the Suzy math lives), link `.next`, then let the engine walk the chain from one
launch.

## 2. Goal A — a single master chain per frame

All of the frame's sprites are `SCB_REHV_PAL` (same struct, `.next` as the first
field, all `BPP_4 | TYPE_NORMAL`, `LITERAL | REHV`, `NO_COLLIDE`), so they can be
linked into one chain regardless of image or size. The engine draws chain
members in list order, and later members paint over earlier ones, so **chain
order is z-order**. The target topology, back-to-front:

```
sky ─▶ wall0 ─▶ … ─▶ wall79 ─▶ [enemy0 ─▶ … ─▶ enemyN-1] ─▶ gun ─▶ [flash] ─▶ hudPanel ─▶ hudEdge ─▶ face ─▶ 0
```

This z-order is correct by construction: ceiling behind walls; billboards in
front of walls; the gun in front of billboards; the muzzle flash over the gun;
the opaque status bar (panel, then its 1-px highlight edge, then the face) over
everything at the bottom. The gun's sprite reaches ~row 82 (into the top of the
bar); because the panel comes later in the chain it correctly covers the gun's
lower edge, exactly as the separate-call order does today.

### 2.1 Static vs per-frame links

Most links never change and are set once in `main()`:

- `sky_scb.next = &wallscb[0]` (new — folds the sky into the wall run).
- `wallscb[i].next = &wallscb[i+1]` for `i < NCOL-1` (unchanged).
- `hud_scb.next = &hudlt_scb`, `hudlt_scb.next = &face_scb`, `face_scb.next = 0`
  (the status bar is a fixed 3-SCB tail).

Only the joints around the variable-length middle are relinked each frame, in
`project_enemies()` after the draw list is known:

- `wallscb[NCOL-1].next` → first enemy SCB if `draw_n > 0`, else `&gun_scb`.
- enemy SCBs chained `guardscb[k].next = &guardscb[k+1]`; the last enemy
  `.next = &gun_scb`.
- `gun_scb.next` → `&flash_scb` when the flash is active this frame, else
  `&hud_scb`.
- `flash_scb.next = &hud_scb` (static; only reached when linked in).

The whole frame is then one call: `gfx_sprite(&sky_scb)`.

### 2.2 Enemies need an SCB array

Chaining forbids reusing one `guard_scb` for every billboard — each link must be
a distinct SCB because the members coexist in the list with different `data`
(normal vs attack frame), `hpos`, `vpos` and `hsize`/`vsize`. Replace the single
`guard_scb` with `static SCB_REHV_PAL guardscb[NENEMY]`. `project_enemies()`
already computes and sorts the visible set far-to-near into `draw_*[]`; it fills
`guardscb[0..draw_n-1]` from those arrays (same values it stores today) and links
them. The shared penpal / control bytes are initialised once in `main()`.
`draw_enemies()` disappears — its work is now the relink in `project_enemies()`
plus the single master launch.

### 2.3 Suzy-math contract still holds

Chaining requires no CPU work between SCBs, which is already satisfied: every
divide/multiply for the frame is done in `cast_walls()` and `project_enemies()`
*before* the launch, and the per-frame relink is only pointer stores (no Suzy
access). The sprite engine shares Suzy's math registers, so keeping all math
strictly ahead of the one launch is exactly the existing rule, now enforced by
construction because there is a single launch.

## 3. Goal B — text drawn last

Split `draw_hud()` into two:

- `draw_hud_panel()` — nothing; the panel/edge/face are now chain members
  launched in §2. (The function is removed; the SCBs are linked, not called.)
- `draw_hud_text()` — the four `gfx_outtextxy` readouts (WV / SC / HP / EN) with
  their `gfx_setcolor` states.

`draw()` becomes: clear → build/relink chain → `gfx_sprite(&sky_scb)` → **text
block** → `gfx_updatedisplay()`. The text block, in order, is the HUD readouts,
the crosshair, and the game-state banner. Each `gfx_outtext` remains its own
engine launch (glyphs are sprites; batching does not chain them), so this is a
structural tidy, not a speedup — but it means the frame is exactly one sprite
chain followed by a short, self-contained text pass, which is what makes the
toggle in §4 a one-line gate.

Z-order is preserved: all text overlays sprite surfaces it should sit on (HUD
digits over the panel, crosshair over the 3D view, banner over all), and drawing
them after the master chain keeps them on top.

## 4. Goal C — OPT1 toggles text

Add `static unsigned char show_text = 1;`. In the main loop's input handling,
where `pressed` is already computed as the rising edge
(`joy & ~prev_joy`), toggle on Option 1:

```c
if (pressed & JOY_OPT1_MASK) show_text ^= 1;   /* JOY_OPT1_MASK = 0x08 */
```

`JOY_OPT1_MASK` lives in `<lynx/lynx.h>` and occupies bit 3 of the low byte, so
the example's existing `unsigned char joy = joy_read()` already carries it (no
need to widen to the full `int` the way `JOY_PAUSE_MASK` (bit 8) would require).
Using the debounced `pressed` edge — not the raw level — makes each press flip
the state once.

`draw()` gates the entire text block on the flag:

```c
if (show_text) {
    draw_hud_text();
    gfx_outtextxy(SCREEN_W/2 - 4, VIEW_CY - 4, "+");   /* crosshair */
    /* game-over / wave-clear banner */
}
```

With text off the master sprite chain is unchanged, so the status-bar panel and
face still frame the view — you get a clean, glyph-free screen (useful for
screenshots and for seeing the raw 3D view). Default is on. The banner is text,
so in the rare case of dying with text off the "A = NEW GAME" prompt is hidden;
that is acceptable for a debug/clean-view toggle, and pressing A still restarts.

## 5. Expected effect

- Sprite dispatch drops from up to ~90 CPU-issued `gfx_sprite()` launches per
  frame (1 sky + 1 wall-chain + up to 6 enemies + gun + flash + 3 HUD) to a
  single launch that the engine walks via `.next`. The wall columns are already
  one run; the win here is folding the sky, the per-enemy loop and the HUD tail
  into the same run, removing the per-launch CPU issue/wait overhead — most
  visible when several billboards are on screen.
- Text cost is unchanged (still one launch per string) but is now skippable
  wholesale via OPT1.
- Frame output with `show_text = 1` should be **pixel-identical** to the current
  build; this is the primary regression check.

## 6. Verification plan

1. Golden parity: with text on, a fresh 90-frame-from-reset GearLynx capture must
   match the pre-change frame (the change is pure draw-call restructuring). If a
   golden is later minted for `games/raycaster` it should be added to the
   `gearlynx_check.py` `EXAMPLES` list at that time; today the raycaster is not
   in the curated golden set (like `sybil`/`invaders`).
2. Chain integrity: sweep the view with several guards visible and confirm all
   billboards, the gun, the flash and the bar render in one frame (no dropped or
   mis-z-ordered sprite), including the `draw_n == 0` and flash-inactive link
   variants.
3. Toggle: press Option 1 and confirm all glyph text (HUD readouts, crosshair,
   banner) disappears while the panel/face sprites remain, and a second press
   restores it. Verify the edge debounce (holding OPT1 does not flicker).

## 7. Follow-through when implemented

Per the repo rule that docs track code in the same pass: flip this document's
status to *implemented*, refresh the `doc/samples.html` raycaster bullets
(mention the single master chain and the OPT1 clean-view toggle) and its
Controls line (add "Opt 1 toggles the HUD/text"), update the screenshot if the
default view changed, and note the SCB-array / chain refactor in the
`lynxcc-raycaster-sample` memory. No public SDK header or `funcref` entry
changes — this is entirely internal to the example.

## 8. Compute-side optimizations

Goals A–C above restructure *draw dispatch*. This section covers the orthogonal
axis: the per-frame **compute** in `cast_walls()` and `project_enemies()`. The
guiding idea is the one the DDA line algorithm is built on — replace a
per-step divide with work done once up front (an incremental add, or a
precomputed table) — extended past the ray-direction ramp the file already
steps incrementally.

### 8.1 Hoist invariant wall-SCB fields (implemented 2026-07-18)

`cast_walls()` rewrote six SCB fields for all 80 columns every frame, but only
three vary. `sprctl0`, `sprctl1`, `sprcoll`, `data` (always `solid_img`),
`hsize` (always `0x0100`) and `hpos` (`col*COLW`, fixed per column) are
constant for the life of the program. They are now initialised **once** in
`main()`, alongside the existing `.next` chain links; the per-frame loop writes
only `vpos`, `vsize` and `penpal[0]`.

This removes ~5 stores × 80 = ~400 redundant stores per frame plus the per-column
`col*COLW` multiply, and it is **pixel-identical by construction**: the hoisted
fields were already being set to those exact constants every frame, and
`wallscb[]` is touched nowhere but `cast_walls()` and this one-time init. It is
the same "fill the SCB ahead of the launch" principle Goal A applies to the
chain, applied to the fields themselves. This is the safe baseline optimization.

### 8.2 Reciprocal LUT for the delta-distance divides (implemented 2026-07-18)

`cast_walls()` issues three Suzy divides per column — 240 per frame:

```c
ddX = ABSCALE !/ arX;      /* 4096 / arX */
ddY = ABSCALE !/ arY;      /* 4096 / arY  — same map */
...
lh  = PROJK  !/ perp;      /* 1280 / perp */
```

A reciprocal is nonlinear, so — unlike the ray-direction ramp — it cannot be
*incrementally added*; but it can be precomputed into a table, which is the same
DDA spirit (divide once, look up thereafter). `ddX` and `ddY` are the **same
function** `4096/ar`, and after the small-value clamp `ar` lies in ~`[16, 430]`,
so a single shared table `recip[RECIP_MAX+1]` (`RECIP_MAX = 430`) with the
`DDMAX` clamp pre-baked replaces both divides with two indexed reads. Because the
clamped quotient never exceeds `DDMAX = 255` it is stored as `unsigned char`, so
the table is ~431 bytes, not the ~860 first estimated. It is filled once at
startup (`build_tables()`) rather than shipped as a `const` blob — that spends
~431 bytes of RAM plus a one-off startup loop instead of ROM. Since the Suzy
divide and C `/` both truncate, `recip[ar]` is bit-for-bit the old `ABSCALE !/ ar`
result, so §8.2 alone is output-identical; an indexed read (~10 cycles) beats the
Suzy divide's operand-store + poll and frees the shared math unit for the sprite
engine. `arX`/`arY` are clamped to `RECIP_MAX` before indexing (their true max is
~425, so the clamp is a safety bound, not a visible change).

### 8.3 Reciprocal LUT for the slice-height divide (implemented 2026-07-18)

`lh = PROJK !/ perp` is clamped to `1..MAXSLICE (80)` and so is non-trivial only
for `perp < 1280`; `lh` fits in a byte. `slicelut[SLICE_N]` (`SLICE_N = 641`,
`unsigned char`, indexed `perp>>1`) with the clamp baked in removes the third and
last per-column divide, taking `cast_walls()` from 240 hardware divides/frame to
zero (verified in `raycaster.s`: no `suzyudiv` remains in the wall cast; the one
left is the enemy-height divide in `project_enemies()`). Dropping the low bit of
`perp` quantizes the slice height by at most ±1 px on some columns, so unlike 8.2
this is NOT output-identical — a start-of-game frame differs from the pre-LUT
build in ~0.56 % of pixels (a few wall-edge rows), which is why 8.5 calls for a
frame compare, not a byte-exact check. Cost across 8.2 + 8.3 is ~1.1 KB of table
(here in RAM, built at startup); staged after the free 8.1 win rather than bundled
with it. Weigh the RAM/ROM placement against the cart budget
(`design/LYNX_CART_SIZES_DESIGN.md`) if ported to a size-critical target.

### 8.4 Smaller wins

- **DDA inner loop — IMPLEMENTED 2026-07-18.** `worldmap[mapY][mapX]` cost a
  `×MAPW` each iteration. `cast_walls()` now caches `const unsigned char* row =
  worldmap[mapY]` and refreshes it only on a Y-step; each step moves exactly one
  axis, so the per-iteration bounds test is split to test only the stepped axis
  (the other is still valid from the previous step). `row[mapX]` replaces the
  double index. Pixel-identical (byte-identical GearLynx frame vs the 8.2/8.3
  build); it only removes the row multiply and half the bounds compares from the
  hot loop.
- **Duplicated projection — DECLINED (behaviour change, negligible gain);
  superseded by §9.7,** which draws distant guards too and takes the target
  from the draw list. The original reasoning: the
  hitscan in `update_player()` recomputes `depthC`/`lat`/`proj` per enemy that
  `project_enemies()` also computes. Reusing the draw list is NOT a safe swap:
  the hitscan runs *before* `project_enemies()` in the frame and deliberately
  considers **every** alive enemy, including those `project_enemies()` culls
  (`sh < 6` too far, or occluded), so reusing the list would shrink the hittable
  set (you could no longer shoot a distant guard) — a gameplay change to save
  ≤ `NENEMY` fused muldivs, and only on the frames the trigger is pulled. Left as
  two independent projections on purpose.
- **Accumulator width — DECLINED (unsound as specified).** `accX/accY` step in
  16.16 (two 32-bit adds × 80/frame), but a **24-bit** accumulator cannot hold
  them: `|accX|` reaches `planeX<<16` with `planeX` up to `FOV = 169`, i.e.
  ~11.08 M, past the signed-24-bit limit (±8.39 M), so it would overflow. cc65
  also has no 24-bit integer type, so this is not expressible in portable C
  (it would need hand-written asm), and any narrower accumulator drops fractional
  precision and stops being pixel-identical. Kept as `long`. A genuine win here
  would be an asm-coded 3-byte-mantissa step, out of scope for a C example.

### 8.5 Verification note

8.1 is a pure code move and must stay pixel-identical (screenshot compare, not a
byte-identical `.lnx` — relocating the field init changes generated code
ordering). 8.2 is also output-identical (the table stores the same truncated
`ABSCALE/ar` the Suzy divide produced), so 8.1 + 8.2 together still render frame-
identically to their predecessor. 8.3 drops the low bit of `perp`, so it is the
first change that alters pixels (~0.56 % of a start frame, ±1 px wall edges) and
must be signed off with a GearLynx frame compare and a visual check rather than a
byte/pixel-exact guarantee; 8.4's implemented item (the DDA row pointer) is again
pure and verified byte-identical, while its other two ideas were declined (§8.4).

## 9. Second optimization pass — implemented 2026-07-18

With §2–§4 and §8 done, the frame is a single sprite-chain launch and
`cast_walls()` issues zero Suzy divides. The remaining per-frame cost is
(a) cc65-generated **compute** in the 80-column loop — 32-bit accumulator
stepping, clamps, stack-frame locals, signed arithmetic — and (b) redundant
**Suzy fill**: the full-screen `gfx_clear()` paints ~16.3 k pixels of which
~62 % are immediately overpainted by the sky band (rows 0–39) and the opaque
HUD panel (rows 80–101). The plan below is ordered cheapest-first; each phase
is independently shippable and independently verifiable.

### 9.0 Measure first (done 2026-07-18)

Before changing anything, instrument frame time: read a free-running Mikey
timer at the top of the main loop (or count VBLs per `gfx_updatedisplay`) and
capture a baseline ms/frame on GearLynx, plus a bracket around `cast_walls()`
alone. The perceived slowness is almost certainly a low frame rate making
`MOVESPEED`/`TURNSPEED` feel sluggish; the measurement decides when the pass
is done and whether §9.3's tradeoff items are needed at all. The
instrumentation is temporary and must be removed (or compiled out) before any
golden capture.

**Done.** Method used: a throwaway build with a `loopcnt` counter bumped once
per main-loop iteration, read via the emulator's `read_memory` while stepping
display frames (no source change survives; the shipped ROM is uninstrumented).
Baseline: **~5 fps** (200 ms/frame) regardless of input; a second build calling
`cast_walls()` twice measured 3 fps, putting the cast at **~133 ms ≈ ⅔ of the
frame** and everything else (project, draw, text, VBL waits) at ~67 ms. After
the pass: idle 20 fps, walking 12.5 fps, turning 8.5 fps (the turn frames pay
the `rebuild_raycache()` ramp), Opt 2 low-res turning 13.5 fps.

### 9.1 Pixel-identical, low risk (implemented 2026-07-18)

All four items are in, plus one found-along-the-way fix: `&wallscb[col]`
inside the column loop was a *software* multiply by `sizeof (SCB_REHV_PAL)`
(23, not a power of two) per column; it is now a running pointer bumped with
`++s`. Item 1 took the "better" branch: a `floor_scb` chain member
(`sky -> floor -> walls`), and the `gfx_clear()`/`gfx_setcolor` pair is gone.
Item 2's border-wall invariant is documented at the `worldmap` definition.
Item 3's flat map also feeds item 2: the DDA inner loop is now
add / index-step (`±1`/`±16`) / load / test only. Item 4: the hot scalars are
`__zeropage__` statics, `col` is a byte, `vposlut[]` (filled beside
`slicelut[]` in `build_tables()`) replaces the signed `(VIEW_H - lh) / 2`,
and only the `vsize` high byte is stored per column (the low byte stays 0
from BSS) — see the §9.4 miscompile note for how that store must be written.

1. **Drop the full-screen clear.** `gfx_clear()` (a 1 bpp stretched pen-fill
   sprite, see `libraries/graphics/gfx-clear.s`) fills all 102 rows with
   `PEN_FLOOR`, but only rows 40–79 survive to scan-out. Either call
   `gfx_clearrows (VIEW_CY, VIEW_H - VIEW_CY)` instead, or — better — fold a
   40-row floor band sprite into the master chain (`sky -> floor -> walls`)
   and delete the clear call plus its `gfx_setcolor`, saving ~10 k fill pixels
   and one CPU-issued engine launch per frame. Pixel-identical either way.
2. **Delete the DDA bounds tests.** The `worldmap` border is fully walled
   (every edge cell is nonzero) and each DDA step moves exactly one axis, so a
   ray can never leave the map: the `mapX/mapY` range tests in the inner loop
   are dead code. Keep the 40-step guard as the safety net. If implemented,
   document the border-wall invariant at the map definition — the data now
   carries a correctness obligation.
3. **Flat 256-byte map.** Store the map as a flat array indexed
   `(mapY << 4) | mapX` in a single byte, stepping `±1` (X) or `±16` (Y).
   This removes the row-pointer refresh on Y-steps and lets the map coordinate
   live in one `unsigned char` — combined with item 2 the inner loop becomes:
   add side, add step to the index, load, test.
4. **Codegen hygiene in the hot loop.** Hoist `cast_walls()` locals to
   `__zeropage` statics (`<zeropage.h>`, the fork's zeropage attribute);
   narrow `int` locals to `unsigned char`/`unsigned int` where ranges allow
   (`col`, map coords, `guard`); replace the signed
   `(VIEW_H - (int)lh) / 2` with a `vposlut[]` parallel to `slicelut[]`
   (same index, byte entries); and stop rewriting the always-zero low byte of
   `vsize` (init once, store only the high byte per frame).

### 9.2 Algorithmic (implemented 2026-07-18)

All three items are in. Item 5 lives in `rebuild_raycache()` (four `NCOL`-byte
arrays `cddX/cddY/cstepX/cstepY`; `update_camera()` sets a `raydirty` flag,
`cast_walls()` rebuilds on entry when it is set — the cache is a pure function
of `ang`, and with the flat map the cached Y step is `±MAPW` directly). Item 6
is the `lastX/lastY` early-out at the top of `cast_walls()`. Item 7 indexes
`slicelut[depthC >> 5]` (the `>>4` then `>>1`), whose baked-in clamp replaces
the old `sh > VIEW_H` test; `depthC < 8192` keeps the index in range. With it,
`project_enemies()`' divide is gone and the frame issues no mid-frame Suzy
divide at all — the remaining Suzy ops are the two first-step multiplies per
column and the two fused muldivs (billboard + hitscan projections).

5. **Angle-dirty ray cache.** Per-column `ddX/ddY/stepX/stepY` depend only on
   `ang` (256 quantized values) — not on position. Cache them in four 80-byte
   arrays rebuilt only when the player turns; walking and idle frames then
   skip the entire 32-bit `accX/accY` ramp, the small-ray clamps, the abs, and
   both `recip[]` lookups for every column. Turning frames pay today's cost.
   Output-identical (the cached values are exactly what the ramp computes).
6. **Idle skip.** If neither `posX/posY` nor `ang` changed this frame, skip
   `cast_walls()` entirely — `zbuf[]` and the wall SCBs are still valid
   (enemies still reproject against the stale-but-correct z-buffer). Free
   frames while the player is aiming or firing from a standstill.
7. **`slicelut` for the enemy height.** `sh = PROJK !/ (depthC >> 4)` in
   `project_enemies()` is the same map as `slicelut` (clamped to `VIEW_H`);
   replacing it accepts the same ±1 px quantization as §8.3 on ≤ `NENEMY`
   sprites. Minor on its own, but it removes the last mid-frame Suzy divide,
   which §9.3 item 8 requires.

### 9.3 Bigger levers — resolved 2026-07-18 (item 8 declined, item 9 done)

8. **Overlap CPU with the sprite engine — DECLINED (nothing to overlap).**
   The premise fails on the library contract: `gfx_sprite()` /
   `gfx_draw_sprite` is *synchronous* — it busy-waits (via `CPUSLEEP`) until
   the engine has walked the whole chain, precisely so that the engine is
   provably idle on entry to every graphics call and unguarded SCB-register
   access plus the Suzy math helpers stay legal
   (`libraries/graphics/gfx-core.s`; design/LYNX_GFX_DESIGN.md §5). The CPU
   therefore never gets the chain-walk time back, and `gfx_busy()` reports
   the pending page-*swap*, not engine business, so the sketched
   "wait before the first Suzy computation" has nothing to wait on. Doing
   this for real means an asynchronous launch primitive plus a busy-guard in
   every gfx entry point — an SDK design change (compare `suzyasync.s` for
   the math unit), out of scope for an example. §9.0's numbers also show the
   prize is small: the frame is CPU-compute-bound, not fill-bound.
9. **Column count tradeoff — IMPLEMENTED as the Opt 2 runtime toggle.**
   `NCOL_LO = 40` double-width columns (`hsize 0x0200`, hpos spacing 4,
   `CAMSTEP_LO = 3276`); `set_quality()` reconfigures the wall run's
   hpos/hsize/`.next` links and the `ncol`/`colshift`/`camstep` globals and
   marks the ray cache dirty, so flipping is safe mid-game (the hitscan and
   occlusion `sx >> colshift` column mapping follows it). Halves both the
   cast and the turn-frame cache rebuild: turning 8.5 → 13.5 fps measured.
   The interlace variant was not taken (its turn-fast artifacts fight the
   whole point of speeding turns up). Default remains full resolution, so
   golden captures are unchanged.

### 9.4 Verification (done 2026-07-18)

Per phase: full rebuild, GearLynx frame compare, fps re-measure against the
§9.0 baseline. Items 1–6 must be pixel-identical by construction (item 1 via
frame compare since code layout shifts; items 2–5 change no computed value);
item 7 inherits §8.3's ±1 px caveat; items 8–9 need a visual/behavioural
check, and item 9 changes pixels by design. The raycaster is still not in the
curated golden set, so comparisons are fresh 90-frames-from-reset captures,
per §6.

**Results.** The post-§9 repo build's 90-frame-from-reset capture is
*byte-identical* (same PNG SHA-256) to the pre-§9 baseline — items 1–6 as
required, and item 7's ±1 px caveat does not surface on the start frame (no
billboard is visible there). Chain integrity was checked with a guard on
screen (`draw_n > 0`, attack frame, both quality modes) and the Opt 2 toggle
verified live in both directions (`ncol` 80 → 40 → 80). The full curated
golden suite passes (the standing `mikey/setbpp` drift predates this work).
fps numbers are in §9.0.

**Compiler note (found by item 4's vsize store).** The fork (inherited from
upstream cc65 2.19) miscompiled `((unsigned char*)&s->member)[k] = v` for a
struct pointer `s` and **constant** `k`: the member offset was dropped and
the store landed at `((unsigned char*)s)[k]` (here: the wall heights were
written over `sprctl1` at offset 1 instead of `vsize+1`, leaving every
`vsize` zero — no walls). The initial workaround was a two-step byte-pointer
variable; the compiler has since been **fixed** (ArrayRef's constant-
subscript path now adds the pending member offset instead of overwriting
it), the workaround has been removed, and this store is the live regression
canary. Full analysis, fix and test coverage:
`design/LYNX_MEMBER_ADDR_CAST_FIX_DESIGN.md` and
`tests/compiler/member_addr_cast.py`.

### 9.5 Third pass — missed locals, cached steps (implemented 2026-08-04)

Re-reading the *generated* code (`raycaster.s`) after §9 showed that item 4's
zero-page hoist covered the DDA scalars but **not** the functions' own
loop-carried locals; every per-column and per-enemy access through them was
stack-relative pointer arithmetic. A codegen review of `_cast_walls`,
`_update_player` and `_update_enemies` sized the waste at roughly 150–200
cycles per column and a few hundred per enemy, i.e. low single-digit
milliseconds per frame at 4 MHz. All three items below are pixel-identical by
construction: they relocate scratch storage and re-time unchanged arithmetic;
no computed value changes.

1. **`cast_walls()` loop locals → zero page.** `col`, `pen` and the running
   SCB pointer (now `wscb`) become file-scope `__zeropage__` statics in the
   existing zp-scalar block, so the loop test, the `zbuf[]` store and the
   three SCB field stores stop reloading through the stack frame, and `++wscb`
   is a zp 16-bit add. Two follow-ons found while verifying the asm:
   - `cstepX[col]`/`cstepY[col]` read as a **signed** result compiled to a
     pointer-add + `jsr ldaidx` even with the subscript in the zero page;
     cc65 only emitted the direct indexed load (`lda _cstepX,y`) when the
     read result type was `unsigned char` (probed: array element signedness
     is irrelevant, the result type decides). The reads route through a zp
     `unsigned char stmp` (`stmp = (unsigned char)cstepX[col]; stepX =
     (signed char)stmp;`) — same byte values (±1/±16), same sign tests.
     The compiler quirk itself was fixed on 2026-08-06 (signed reads now
     keep the direct indexed form; design/LYNX_SIGNED_INDEXED_FOLD_DESIGN.md),
     so this routing is retained by choice, not requirement.
   - The `side = 0; tex = 0;` inits before the DDA walk were dead stores —
     the `do`/`while` body assigns both before any read and always runs at
     least once. Removed.
2. **Walk/strafe steps cached per turn.** `update_player()` recomputed
   `(long)dirX/dirY * MOVESPEED >> 8` four times per walking frame — four
   `tosmuleax` software long multiplies. All four depend only on the camera
   basis, so `update_camera()` (the only writer of `dirX/dirY`) now caches
   `mvFwdX/mvFwdY`; movement and strafing are plain 16-bit adds with bit-
   identical values.
3. **`update_enemies()` running pointer.** `Enemy* e = &enemy[i]` was a stack
   local reloaded into `ptr1` before *every* member access (~15 per enemy)
   after a ×8 index build. It is now the zp static `en`, stepped with the
   loop (`for (...; ++en)`), so member accesses are zp→ptr1 copies and the
   index build is gone.
4. **`project_enemies()` dx/dy + hurtflash snapshot.** Loop 1 computed
   `dx/dy` and discarded them; loop 2 recomputed both from `e->x/e->y` and
   re-indexed `enemy[order[i]]` for the hurt flash. The draw-list scratch
   (`order[]/depth[]` plus new parallel `edx[]/edy[]` and byte `ehurt[]`)
   moved from the stack to file scope, the loop counters to zp
   (`di/dj/dn`), loop 1 runs on the shared running pointer `en` and loop 2
   on `wscb` as the guard-SCB pointer, so the projection pass never touches
   `enemy[]` and every array indexes directly. The descending-depth sort
   swaps the five arrays in lockstep, keeping each candidate's values
   associated. Same expressions as before, so pixel-identical; the
   `depthC`/`lat` products stay software multiplies — `|dx·dirX|` reaches
   ~1.05 M on a full-map diagonal, which overflows the 16-bit `!*` result.
5. **`rebuild_raycache()` 16.16 accumulator split.** The 32-bit stack
   accumulators (`ldeaxysp`/`laddeqysp`/`tosaddax` per column) are split into
   a zp 16-bit fraction plus a zp integer part stepped with an explicit
   carry (`nfr = rampFX + dFX; rampIX += dIX + (nfr < rampFX)`, the test as
   an `if` so cc65 inlines the branch instead of calling `boolult`). This is
   *not* the declined §8.4 24-bit narrowing: no precision is dropped, the
   carry reproduces the old high word exactly, and `|int part| ≤ |planeX| +
   ncol·(dAX>>16) ≈ 169 + 80·8 ≪ 32767`. The ramp's ray/abs/clamp scalars
   (`rayX/rayY/arX/arY`) are zp too, and the cache-array writes route
   through `stmp` for the same reason as item 1's reads: cc65 only emits
   direct indexed *stores* (`sta _cddX,y`) for a plain unsigned-char value —
   which is also why `cstepX/cstepY` became unsigned-char arrays holding the
   same two's-complement step bytes. The remaining `tosmuleax` calls are the
   two one-off `planeX/Y * camstep` steps. (The "direct indexed stores only
   for unsigned-char values" limitation quoted above was lifted by the
   2026-08-06 signed-fold compiler change —
   design/LYNX_SIGNED_INDEXED_FOLD_DESIGN.md; the unsigned step arrays and
   the `stmp` routing stay as-is by choice.)

**Declined in this review** (kept here so the omissions don't read as
oversights):

- *First-step multiplies → LUT.* `fracX·ddX>>8` could become per-frame
  incremental tables, but building the four 256-entry tables (fwd/back ×
  X/Y) costs roughly what the 160 Suzy multiplies they replace cost
  (~80–100 cycles each); marginal win, +1 KB RAM, more complexity.
- *Ray cache precomputed for all 256 angles.* 256 angles × 4 arrays × 80
  columns ≈ 82 KB per quality mode — does not fit.
- *`zbuf` narrowed to bytes.* `depthC>>4 ≤ 511`, so all `zbuf` values ≥ 512
  compare identically and clamping at 512 would preserve every occlusion /
  hitscan result — but 512 does not fit in a byte, and clamping at 255/256
  flips the `>=` edge case. A running `unsigned int*` pointer store was also
  probed and generates *worse* code (regsave copy + post-increment, ~24
  instructions vs ~15). Kept as is.
- *Cull billboard projection beyond `WAKE_DIST` before the multiplies.*
  Unsafe: large `adx+ady` does not force large `depthC` (an enemy can be far
  off-axis), so a visible `sh ≥ 6` billboard just beyond 8 cells would pop
  out — a behaviour change.
- *Skip HUD text redraws when unchanged.* Impossible — the opaque HUD panel
  sprite repaints the text area every frame, so the text must be redrawn
  after it. (The text pass is already one engine launch per string, not per
  glyph: `gfx_outtext` composes the whole string into `text_bitmap`.)
- *Crosshair as a chained sprite.* Would save one small launch per frame but
  moves the glyph from the font builder to a custom image and splits the
  "all text last, gated on `show_text`" pipeline of §3–§4 for a marginal win.

**Verification.** Items 1–5 were verified by construction argument plus
generated-code inspection (no stack frame left in `_cast_walls`, zero
`ldaidx` calls, movement reduced to adds, `_rebuild_raycache` free of
per-column 32-bit stack helpers, `project_enemies` with no `enemy[]` access
in the projection pass). Item 5's split was additionally proven bit-exact in
software: replaying the old 32-bit accumulators and the new split form over
all 256 view angles × both quality modes × every column, using the committed
`sintab[]`, yields identical `rayX/rayY` on every step — hence identical
cache contents. Item 4 keeps every arithmetic expression unchanged (the
values are merely computed once and carried), and item 2's cached steps are
the same expressions relocated to `update_camera()`.

No usable frame capture exists on this host. The bundled
`tests/emu/gearlynx` is an aarch64 Linux binary (not runnable on macOS), and
the macOS `Gearlynx.app` tried instead runs `--headless --mcp-http` but
returns a black `get_screenshot` and leaves both display pages empty, so its
MCP cannot produce the §9.4 frame compare either. The frame compare and the
§9.0 fps re-measurement therefore remain owed on a host with a runnable,
rendering emulator; the numbers above are cycle counts from the generated
code, not measurements.


### 9.6 Floor depth gradient and palette repack (implemented 2026-12-15)

> The floor image described here was replaced in §9.7. The palette repack
> stands, except that slot 14 is in use again.

A visual change, not an optimization, and deliberately **not**
pixel-identical. The flat `PEN_FLOOR` band is replaced by `gradfloor_img`, a
16×16 2-pen Bayer 4×4 ordered-dither ramp (all dark at the horizon row,
all bright at the bottom row). `floor_scb` stretches it to the 160×40 band
with `hsize = 0x0A00` (10.0) and `vsize = 0x0280` (2.5). Pixel value 2 maps
to `PEN_FLOOR` and value 3 to the new `PEN_FLRDK` (`0x121`) through penpal
byte 1 (high/low nibble, `design/LYNX_SPRITE_PADBYTE_DESIGN.md` §2); penpal
byte 0 is `$00`, so each line's `$00` pad byte stays pen 0. Cost is the same
single chained floor sprite as §9.1 item 1; only the source image changed.

`PEN_FLRDK` takes slot 3, so the wall, HUD, enemy and gun pens all move up
one slot. To fit in 16 pens:

- `PEN_GRIP` is removed. The gun grip and the face hair/detail now use
  `PEN_GUN` (`0x666`).
- `PEN_WARN` and `PEN_TEXT` are aliases of `PEN_FLASH` (gold `0xFC0`), so
  HUD text, the low-health warning and the crosshair are all drawn gold and
  the warning no longer changes colour. Slots 14 and 15 are now spare
  (`0x000`) and can restore distinct warning/text colours if wanted.

### 9.7 Floor, colours, and guards you can see and hit (implemented 2026-12-25)

**Floor.** §9.6 stretched its 16×16 dither 10×2.5, so every dither pixel was a
10×2.5 block: it read as loose tiles that didn't move with the player. A dither
has to be drawn at 1:1 to blend. `init_floor()` now computes a 32×40 2bpp image
(`floor_img`, 401 bytes of BSS), and five SCBs (`floorscb[]`) lay it side by
side. The light follows the real distance of each row (`PROJK / 32 / r` cells,
`r` rows below the horizon) as `48r / (r + 20)` and is dithered with a 4×4 Bayer
matrix over three pens; the new middle one, `PEN_FLRMD`, takes slot 14.

**Colours.** `pen_base[]` is written `$GRB`, but the second half of the Lynx
palette holds blue in the high nibble. The low byte was stored unchanged, so red
and blue were exchanged everywhere: olive floor, brick and skin came out blue.
`GRB_BR()` exchanges the nibbles.

**Spawns.** Two of the six `espawn[]` posts were wall cells, (12,11) and (10,2).
Those guards could be neither seen, hit nor walked free, so no wave could be
cleared. There are now ten posts, all open and reachable cells, and
`spawn_wave()` skips those within `SPAWN_CLEAR` (4 cells) of the player. At most
three are that near to any open cell, so six always remain.

**Clipping by draw order.** A guard used to be drawn whole or not at all,
decided by the wall column at its centre. A guard with its centre behind a corner was invisible,
one with its centre in the open was drawn over the wall. A wall column with `zbuf[col]` at
or below the guard's depth has a slice at least as high as the guard, both
centred on the horizon, so drawing it *after* the guard hides exactly what is
behind it. The master chain becomes

    sky, floor, layer 0, guard 1, layer 1, guard 2, layer 2, ..., gun, ...

with the guards far to near, and each column in the layer after the nearest guard it
covers (`layer[]`). `link_chain()` changes only the links where neighbouring
columns are in different layers and notes them in `joint[]`, to mend them in the
next frame. Without a clipped guard only the tail is linked, as before.

**What shows is what gets hit.** `project_enemies()` sets `target` to the nearest
guard with a visible column within `AIM_TOL` of the crosshair, and a shot hits
that guard. The old test looked only at the guard's centre, so a guard filling
half the screen could be missed. The `sh < 6` cull is gone: distant guards were
hittable but not drawn.

**Contact.** Guards bite only if no wall is between (`can_reach()`; before, they
bit through walls), keep `GUARD_R` away from walls, and the player can't step
nearer than `BODY_DIST` to one (inside a guard it is too close to be drawn).

**Cost.** The depth and lateral offset of the guards are fused muldivs now
(`dx !* dirX !/ 256`) instead of software long multiplies, which pays for all of
the above. GearLynx core, frames per second before and after: idle 20.4 / 24.0,
turning 11.0 / 12.4, walking 11.4 / 12.9, six guards on screen 17.4 / 20.5.

**Verification** (lynxrun's core, reading the game's variables): 1600 random
scenes in both quality modes compared with a separate calculation of the visible
guards and the target (two differ: one by a step of depth rounding, 1/16 cell,
one where the check sampled the gap between a distant guard's legs); 90,000 frames of random play with waves being cleared and no guard ever
inside a wall.
