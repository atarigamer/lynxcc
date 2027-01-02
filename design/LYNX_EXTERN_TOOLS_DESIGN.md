<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Vendored External Tools Design (`tools/extern/`)

Status: **IMPLEMENTED 2026-07-10**. Source of truth for how third-party tools
are vendored into the SDK and built with the rest of `tools/`. First tool:
`sprpck`. Supersedes the root-level `extern/` placeholder proposed in
`LYNX_SDK_LAYOUT_DESIGN.md` §3/§11 — vendored tools live under `tools/extern/`,
not a top-level `extern/`.

---

## 1. Goal and constraints

Bring genuinely third-party tools into the tree while keeping three things true
at once:

1. **A live link to the upstream repository** is preserved, so the tool can be
   re-synced and its provenance is auditable.
2. **The upstream licence is respected** — the tool is not relicensed, and its
   copyright/licence files are retained.
3. **The tool builds with the rest of lynxcc** — one `make`, output into the
   shared root `bin/`, no manual per-tool build step.

The hard rule that shapes the whole design: **external code is never modified.**
That rules out editing upstream Makefiles, adding SPDX headers, reformatting, or
dropping metadata files into the vendored tree.

## 2. Location and linkage

Each tool is a **git subtree** at `tools/extern/<tool>/`, added with:

```
git subtree add  --prefix tools/extern/<tool> <url> <branch> --squash
git subtree pull --prefix tools/extern/<tool> <url> <branch> --squash   # to update
```

Subtree (not submodule) is chosen deliberately: the working tree stays
single-clone and always buildable, upstream files are physically present for the
build to consume, and the squashed merge commit records the exact upstream SHA
for provenance. A submodule would fight the "self-contained, always-buildable
tree" invariant the SDK relies on and force `--recursive` clones.

The vendored prefix (`tools/extern/<tool>/`) is treated as **read-only**. All
project-owned artefacts live *outside* the prefix so a `subtree pull` never
collides with them:

- `tools/extern/README.md` — policy + provenance registry (pinned commits).
- `tools/Makefile` — the `EXTERN_PROGS` list and `EXTERN_template` build glue.
- `doc/licenses.html` — the upstream licence registry entry.

> Note: the sandbox proxy blocks Codeberg, so `subtree add`/`pull` for
> `sprpck` are run on a developer machine, not in-sandbox.

## 3. Build integration

The tool cannot carry SDK build files, so `tools/Makefile` compiles its sources
directly. Vendored tools are declared next to the project's own `PROGS`:

```make
EXTERN_PROGS    = sprpck
sprpck_SRC      = extern/sprpck/src   # the tool's own (unmodifiable) source dir
sprpck_CPPFLAGS = -DUNIX              # upstream-required defines
ALL_PROGS       = $(PROGS) $(EXTERN_PROGS)
```

`EXTERN_template` mirrors the existing `PROG_template` but (a) globs
`$($1_SRC)/*.c` instead of `$1/*.c`, (b) compiles with `EXTERN_CFLAGS`
(`-O3 -w` — optimisation and dependency generation kept, strict `-Wall -Wextra`
dropped because we may not fix warnings in code we do not own) plus the tool's
own `$($1_CFLAGS)` and `$($1_CPPFLAGS)`, and (c) still emits objects to
`../wrk/$1` and the binary to the shared `../bin/$1`. Because the output paths
match, the existing `all`/`clean`/`mostlyclean`/`install`/`zip`/`avail` targets
treat vendored tools identically once they iterate `$(ALL_PROGS)` instead of
`$(PROGS)`.

Per-tool source globs matter because upstream layouts differ: `sprpck` keeps its
sources in `src/` (`io.c`, `sprpck.c`), so a flat `$1/*.c` glob would miss them;
`lynxdir` keeps its `.cpp` sources at its repo root, so `lynxdir_SRC =
extern/lynxdir` and the glob picks them up there.

Both extern templates also append an optional per-program flag override —
`$($1_CFLAGS)` for C tools, `$($1_CXXFLAGS)` for C++ tools — after the shared
`EXTERN_CFLAGS`/`EXTERN_CXXFLAGS`. Since GCC and Clang let the last `-O` on a
compile line win, a tool can downgrade (or raise) its optimisation level from
project-owned build glue without touching the pristine vendored tree (§3.2).

### 3.1. C++ tools (`EXTERN_CXX_PROGS`)

`EXTERN_template` compiles and links C sources with `$(CC)`. Tools written in
C++ (first case: `lynxdir`, `lynxdir.cpp` + `lynxrom.cpp`) need the C++ driver
for both compilation and linking, so they use a separate, parallel path rather
than overloading the C one:

```make
EXTERN_CXX_PROGS = lynxdir
lynxdir_SRC      = extern/lynxdir     # .cpp sources live at the tool's repo root
ALL_PROGS        = $(PROGS) $(EXTERN_PROGS) $(EXTERN_CXX_PROGS)
```

`EXTERN_CXX_template` is identical in shape to `EXTERN_template` but (a) globs
`$($1_SRC)/*.cpp`, (b) compiles with `EXTERN_CXXFLAGS` (same relaxed `-O3 -w`
policy as `EXTERN_CFLAGS`) plus the tool's own `$($1_CPPFLAGS)`, and (c) both
compiles and **links** with `$(CXX)` so the C++ runtime is pulled in. Objects
still land in `../wrk/$1` and the binary in the shared `../bin/$1`, so the
`all`/`clean`/`install`/`zip`/`avail` targets — which iterate `$(ALL_PROGS)` —
treat C and C++ vendored tools identically. A separate template (rather than a
per-tool language switch inside `EXTERN_template`) keeps each path simple and the
C tools' recipe byte-unchanged.

### 3.2. Per-program flag overrides — the sprpck `-O1` workaround

The per-program `$($1_CFLAGS)` / `$($1_CXXFLAGS)` hook exists because a
vendored tool can harbour bugs we may not patch yet must not ship in an
exploited form. The live case (recorded 2026-08-10):

**The bug.** sprpck's `intobyte()` in `extern/sprpck/src/sprpck.c` computes
the mask for a packed run's remaining bits as `(1 << (bit_counter - bits))` —
a **negative shift count**, i.e. undefined behaviour, whenever a line's final
token is shorter than the bits still to pack. The correct mask is
`(1 << (bits - bit_counter)) - 1`. At `-O2` and `-O3` — the shared
`EXTERN_CFLAGS` level — clang exploits the UB and emits **truncated packed
sprite lines** — the visible symptom was a striped `examples/suzy/sprpcktest`
logo in the GearLynx golden. At `-O0`/`-O1` the packer is correct: all 26
lines of the sample logo decode pixel-identical to the pre-2.5 (2.4) output
(2.5's minimal packer may emit a slightly smaller, still valid stream, so the
byte comparison against 2.4 is *not* the check — decoding is). The bad line is
not new in 2.5: the 2.4 pin (`b4cdc2202a`) has it too, and on 2026-12-15 a
macOS clang `-O3` build of that pin also failed the `suzy/sprpcktest` golden
while an `-O1` build passed. It is still present in the 2.5 pin `ca574db663`
(merged in PR #6), whose `-O3` build fails the golden and whose `-O1` build
matches it exactly, so there is no upstream fix to sync yet.

**The decision.** Per §1 the vendored tree is never modified, so the fix is a
build flag, not a patch: `sprpck_CFLAGS = -O1` in `tools/Makefile` overrides
`-O3` via the hook (last `-O` on the compile line wins), keeping the subtree
pristine and `git subtree pull` collision-free. Alternatives considered and
declined: a documented one-line local patch (breaks the pristine-tree invariant
the whole design rests on) and reverting the subtree to the 2.4 pin (loses
2.5's bit-minimal shortest-path packer).

**Known risk and canary.** The UB stays latent: a future compiler version or
flag change could resurrect the corruption silently. The regression canary is
the `suzy/sprpcktest` GearLynx golden (`tests/golden/suzy__sprpcktest.sha256`
in the curated golden suite), which renders the packed logo and fails on any
truncated line. The workaround stays until upstream fixes `intobyte()`; a
later subtree pull past that fix can drop `sprpck_CFLAGS` again. The `-O1`
cost is immaterial — sprpck is a host build tool, not target-path code.

### 3.3. Functions a platform lacks (`tools/compat/`)

`lynxdir` calls `strcasestr()` and `random()`, which the Windows C library does
not have. The vendored tree stays pristine, so `tools/compat/lynxdir_win32.h`
supplies both, and `lynxdir_CXXFLAGS = -include compat/lynxdir_win32.h` includes
it ahead of every lynxdir source. The header is empty on other systems.
`random()` becomes `rand()`; lynxdir only uses the low 8 bits, to fill unused ROM
space. `strcasestr` is a macro for a function with its own name, so that the
build does not break if a later Windows C library adds the real one.

## 4. Licence handling

Each tool keeps its own licence as a distinct component; it is **not** absorbed
into the SDK's MPL-2.0. The upstream `LICENSE` file stays in the vendored tree,
and an entry is added to `doc/licenses.html` §4 (bundled third-party components)
recording the licence, copyright, and that the code is unmodified.

Apache-2.0 (sprpck's licence) coexists cleanly with the MPL-2.0 fork under the
SDK's existing per-component model: it is one more third-party bucket, kept
segregated so the "fork-authored files are MPL, everything else keeps its own
notice" invariant (`LYNX_LICENSE_POLICY_DESIGN.md`) holds. Apache §4(b)'s
"state that you changed the files" obligation is moot precisely because the
vendored code is never changed; the project-owned build glue that lives outside
the tree is the only thing the SDK authored.

**Tools with no declared licence.** `lynxdir` ships **no licence file** — its
upstream repository declares only `(c) Björn Spruck 2010-2017`, which under
default copyright law reserves all rights. The vendoring policy still applies
(byte-identical, not relicensed), but the `doc/licenses.html` §4.4 entry and the
`tools/extern/README.md` registry both **flag this explicitly**: the tool is used
as-is pending an explicit grant from the author, and anyone redistributing the
SDK must resolve it upstream or drop `tools/extern/lynxdir/`. Vendoring an
unlicensed tool is a deliberate, documented exception — not the norm — and the
preferred resolution is an upstream licence.

## 5. Current tools

| Tool | Upstream | Pinned | Licence | Notes |
|------|----------|--------|---------|-------|
| `sprpck` | codeberg.org/42Bastian/sprpck (`main`) | `ca574db663` (2.5) | Apache-2.0 | Lynx sprite/bitmap packer. Complementary to `sp65` (adds action points, PI1/BMP input, batch mode, LYXASS palette, `-p0` cc65-object output). Documented on `doc/sprpck.html`; exercised by the `examples/suzy/sprpcktest` sample (BMP + ASCII SPS inputs, `.spr` linked via ca65 `.incbin`). Host build at `-O1` (§3.2) to sidestep an upstream `intobyte()` UB exploited at `-O3`. |
| `lynxdir` | github.com/bspruck/lynxdir (`master`) | `3e46f9610b` | **None declared** (all rights reserved, © 2010–2017 Björn Spruck) | Lynx ROM builder (C++). Needs `tools/compat/lynxdir_win32.h` on Windows (§3.3). `.mak`-driven cart assembly with EPYX/BLL/NewMini loaders. Overlaps `lnx`/`lnx bll` but covers loader layouts and multi-file ROM assembly it does not; not wired into `cl65` or examples. Documented on `doc/lynxdir.html`; no example sample. Licence caveat flagged in §4.4 and the README. |

## 6. Adding another tool (checklist)

1. `git subtree add --prefix tools/extern/<tool> <url> <branch> --squash`.
2. In `tools/Makefile`: append `<tool>` to `EXTERN_PROGS` (C) or
   `EXTERN_CXX_PROGS` (C++, §3.1); define `<tool>_SRC` and any `<tool>_CPPFLAGS`,
   plus an optional `<tool>_CFLAGS`/`<tool>_CXXFLAGS` override (§3.2) only if
   the pristine source misbehaves at the shared `-O3`.
3. Add the tool to the `tools/extern/README.md` registry (pinned commit, licence).
4. Add its upstream licence entry to `doc/licenses.html` §4 and regenerate the
   doc search index (`make -C doc doc-search-index`). If the tool declares **no**
   licence, flag that explicitly in both the registry and §4 rather than leaving
   it blank.
5. Full rebuild; confirm `bin/<tool>` builds and the rest of the tree is
   unchanged.
