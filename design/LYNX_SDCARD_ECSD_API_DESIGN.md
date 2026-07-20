<!--
SPDX-License-Identifier: CC-BY-4.0
Lynx Game Development SDK documentation, (c) 2026 the lynxcc authors,
licensed under Creative Commons Attribution 4.0 International.
See doc/licenses.html.
-->

# Design: ElCheapoSD cartridge API (`sdcard_ecsd_*`)

Status: **DESIGN ONLY** (2026-07-03). Targets **ElCheapoSD firmware v1.01**. This
document is the source of truth for a new **lynxcc** subsystem, `sdcard_ecsd_*`, giving
a running Lynx program full access to BennVenn's ElCheapoSD flash cartridge: directory
enumeration and navigation, ROM launching by index *or* filename, **real file
create/read/write on the SD card**, and PCM audio streaming. It sits beside
`sdcard_gd_*` for the RetroHQ SD/GD cart.

## 0. What changed in v1.01 (supersedes the earlier draft)

Earlier revisions of this design were written against the older firmware exposed by the
shipping ROM menu, where the only bulk path was a directory listing streamed into cart
memory and the only writable store was a small `CONFIG` byte area. **v1.01 removes that
limitation.** The design is rewritten accordingly:

| Area | Old assumption | v1.01 reality |
|---|---|---|
| File read | Impossible | **`LOAD`** — copy any file (or a range) into cart SRAM |
| File write | Impossible | **`NEW`** + **`SAVE`** — create a file, write ≤108 B per frame |
| Launch by name | Index only (`OPEN`) | **`BOOTNAME`** — boot a ROM by 8.3 filename |
| Navigation | `BACK` only | **`ROOT`** added |
| Audio | — | **`&F`/`&P`/`&S`** PCM streaming off the card |
| Config store | The whole storage story | Legacy; superseded by real files (§8) |

Consequently the old "no arbitrary file access" section is gone, and the API is now a
genuine storage API — much closer in capability to `sdcard_gd_*`.

## 1. Scope

Groups (§4–§8): presence/version, directory browse & launch, file I/O, audio streaming,
and the legacy config store. Everything is derived from the v1.01 command reference
(`CART_COMMANDS.md`) plus the shipping menu source (`ecsd.c`, `ecsdcom.s`, `Main.c`).

**Separate save path, unchanged:** a game may still persist to the on-board physical
93C46 via the standard `eeprom_*` API, which the MCU backs up to / restores from a
`SAVES` directory on ROM change. That is independent of this API — though with v1.01,
writing a real save *file* (§6) is now the better option for anything non-trivial.

## 2. Transport

### 2.1 Command mailbox — the MCU's emulated EEPROM

The Lynx talks to the cart's STM32 by driving an **emulated 93C46 serial EEPROM** over
CS/CLK/Din. Commands and replies share a **128-byte buffer** (`ECSDbuffer[128]` on the
Lynx, `ByteBuffer[128]` on the STM32), addressed as 64 16-bit cells via the `_BV`
primitives in `ecsdcom.s`:

```
unsigned  lynx_eeread_BV (unsigned char cell);
void      lynx_eewrite_BV(unsigned int addr, unsigned int val);
```

`SendCommand()` is the one helper every command uses:

```
1. Write the payload pairwise into cells 0.. :  cell[n/2] = (T[n]<<8) | T[n+1]
2. Write 0x55 to cell 0x3F                      ("process this instruction")
3. Poll cell 0x3F until it reads 0xAA55         (bounded spin → timeout)
4. On 0xAA55, read cells back = 128-byte reply. No ack → "ERROR!" (timeout).
```

Rules that apply to **every** command:

- **Payload length is padded to an even number of bytes** (the mailbox is written as
  16-bit words) — an odd payload gets a trailing `0x00`.
- **Multi-byte numeric arguments are big-endian.**
- **The reply lands at `ECSDbuffer[0]`**, usually a short status string (§3.2).

### 2.2 Bulk channel — cart SRAM

Bulk data from the card does **not** come back through the mailbox. `DIR` and `LOAD`
place their output in **cart SRAM**, which the Lynx then reads as memory:

- `DIR` writes 64-byte directory records at SRAM address `N * 64` for entry *N*.
- `LOAD` writes file bytes at a **destination SRAM address you choose** (e.g.
  `0x78000`).

The library reads that back through the cc65 cart descriptor (`lseek(1, addr, SEEK_SET)`
then `read(1, dst, len)`), wrapped as `sdcard_ecsd_sram_read()` (§6.2). This is a
read-only path from the Lynx side; writing to the card goes through `SAVE`.

## 3. Conventions

### 3.1 Filenames — 8.3, 11 bytes

Every name argument is **11 bytes: uppercase, space-padded, no dot**. `GAME.LNX` is sent
as `"GAME    LNX"`; `AUDIO.DAT` as `"AUDIO   DAT"`. The library provides a converter so
callers can use ordinary strings:

```c
#define SDCARD_ECSD_NAME_LEN 11
/* "GAME.LNX" -> {'G','A','M','E',' ',' ',' ',' ','L','N','X'} */
void sdcard_ecsd_name(unsigned char dst[SDCARD_ECSD_NAME_LEN], const char *dotted);
```

### 3.2 Result codes

Commands reply with a short status string; the library maps it to an enum:

```c
typedef enum {
    SDCARD_ECSD_OK = 0,     /* "DONE"                                        */
    SDCARD_ECSD_ETIMEOUT,   /* "ERROR!"    no reply from the STM32           */
    SDCARD_ECSD_ENOFILE,    /* "NOFILE"    name not found                    */
    SDCARD_ECSD_EFOLDER,    /* "FOLDER"    name is a directory, not a file   */
    SDCARD_ECSD_EEOF,       /* "EOF"       offset past end of file           */
    SDCARD_ECSD_EEXISTS,    /* "EXISTS"    (NEW) name already taken          */
    SDCARD_ECSD_ENOSPACE,   /* "NOSPACE"   (NEW) card full                   */
    SDCARD_ECSD_EDIRFULL,   /* "DIRFULL"   (NEW) no free directory entry     */
    SDCARD_ECSD_ENOTFOUND   /* "NOT FOUND" (BOOTNAME) ROM not in this dir    */
} sdcard_ecsd_result;
```

## 4. Presence and version

```c
/* 1 if a VERSION command acks (cart present and responding), else 0. Cache it. */
signed char sdcard_ecsd_available(void);

/* Firmware version string, e.g. "FW V1.01" (8 chars + NUL). */
void        sdcard_ecsd_version(char out[9]);
```

**Feature gating.** `NEW`/`LOAD`/`SAVE`/`BOOTNAME`/`ROOT` and the audio channel require
v1.01. Older firmware never acks those keywords, so an unsupported command surfaces as
`SDCARD_ECSD_ETIMEOUT` rather than a hang. A program needing file I/O should check the
version string once at start-up.

## 5. Directory browse & launch

### 5.1 Entry format

`DIR` writes fixed **64-byte** records into cart SRAM at `N * 64`:

```c
#define SDCARD_ECSD_FILE        '1'   /* record byte 55: a file      */
#define SDCARD_ECSD_DIR         '2'   /* record byte 55: a folder    */
#define SDCARD_ECSD_ENTRY_SIZE  64

typedef struct {                 /* raw 64-byte on-wire record            */
    char           lfn[47];      /*  0..46  long file name, NUL-padded    */
    char           sfn[8];       /* 47..54  8-char short (DOS) name        */
    unsigned char  type;         /* 55      SDCARD_ECSD_FILE / _DIR        */
    unsigned long  size;         /* 56..59  file size (big-endian)         */
    unsigned long  location;     /* 60..63  cluster location (big-endian)  */
} sdcard_ecsd_entry;
```

### 5.2 Calls

```c
/* DIR — list the current directory, optionally filtered by 3-char extensions.
   `exts` is `nexts` entries of 3 chars each ("LNX","DAT",...); nexts 0 = list all.
   Entries land in cart SRAM (read them with sdcard_ecsd_sram_read at N*64, or let
   this fill `buf` with up to `max` of them). Counts come back via *files/*folders. */
sdcard_ecsd_result sdcard_ecsd_dir_list(const char *exts, unsigned char nexts,
                                        sdcard_ecsd_entry *buf, unsigned int max,
                                        unsigned int *files, unsigned int *folders);

/* OPEN — act on entry number `entry_no` from the LAST dir_list():
     folder -> the cart navigates into it (call dir_list() again);
     file   -> the cart boots it (call sdcard_ecsd_reset() to hand over).
   Index-based: always dir_list() first. */
sdcard_ecsd_result sdcard_ecsd_open(unsigned int entry_no);

/* BOOTNAME — find and load a ROM by 8.3 name in the current directory.
   Returns SDCARD_ECSD_ENOTFOUND if absent; on OK call sdcard_ecsd_reset(). */
sdcard_ecsd_result sdcard_ecsd_boot_name(const unsigned char name[SDCARD_ECSD_NAME_LEN]);

/* LAST — load the most recently booted ROM; on OK call sdcard_ecsd_reset(). */
sdcard_ecsd_result sdcard_ecsd_boot_last(void);

sdcard_ecsd_result sdcard_ecsd_back(void);   /* BACK — up one directory */
sdcard_ecsd_result sdcard_ecsd_root(void);   /* ROOT — jump to root     */

/* Free the EEPROM bus and restart the console into the loaded ROM. Does not return. */
void               sdcard_ecsd_reset(void);
```

### 5.3 Behaviour notes

- **`open()` is dual-purpose** — the cart decides descend-vs-boot from the entry type.
  A menu inspects `entry.type` only to know whether to re-`dir_list()` or `reset()`; the
  index passed is the same either way.
- **Loading and launching are separate.** `open()` (on a file), `boot_name()`, and
  `boot_last()` only *load* the ROM; **`reset()`** transfers control and never returns.
  Keeping them separate lets a caller check for `ENOTFOUND` and recover — the reason
  `boot_name()` does not auto-reset.
- **`open()` indices are relative to the last listing** — any navigation invalidates
  them; re-list after `open()` on a folder, `back()`, or `root()`.
- **`dir_list()` clobbers the SRAM listing area** each call; copy out what you need.

## 6. File I/O

### 6.1 Create

```c
/* NEW — allocate `size` bytes for `name` in the current directory. The size is
   reserved up front; SAVE will not grow the file beyond it.
   -> OK / EEXISTS / ENOSPACE / EDIRFULL */
sdcard_ecsd_result sdcard_ecsd_file_new(const unsigned char name[SDCARD_ECSD_NAME_LEN],
                                        unsigned long size);
```

### 6.2 Read

```c
/* LOAD — copy file bytes into cart SRAM at `sram_dest`. `length` 0 = whole file.
   -> OK / ENOFILE / EFOLDER / EEOF */
sdcard_ecsd_result sdcard_ecsd_file_load(const unsigned char name[SDCARD_ECSD_NAME_LEN],
                                         unsigned long sram_dest,
                                         unsigned long offset,
                                         unsigned long length);

/* Copy from cart SRAM into Lynx RAM (lseek/read on the cart descriptor). */
signed char        sdcard_ecsd_sram_read(void *dst, unsigned long sram_addr,
                                         unsigned int len);

/* Convenience: LOAD into a scratch SRAM window, then copy into Lynx RAM. */
sdcard_ecsd_result sdcard_ecsd_file_read(const unsigned char name[SDCARD_ECSD_NAME_LEN],
                                         unsigned long offset,
                                         void *dst, unsigned int len);
```

Large assets (images, level data) should stay in SRAM and be read piecemeal with
`sram_read()` rather than copied wholesale into the Lynx's 64 KB.

### 6.3 Write

```c
#define SDCARD_ECSD_SAVE_MAX 64    /* payload bytes per SAVE frame — see §10.1 */

/* SAVE — write up to SDCARD_ECSD_SAVE_MAX bytes into an existing file at `offset`.
   -> OK / ENOFILE / EFOLDER / EEOF */
sdcard_ecsd_result sdcard_ecsd_file_save(const unsigned char name[SDCARD_ECSD_NAME_LEN],
                                         unsigned long offset,
                                         const void *src, unsigned char len);

/* Convenience: chunk an arbitrary-length buffer over successive SAVE frames. */
sdcard_ecsd_result sdcard_ecsd_file_write(const unsigned char name[SDCARD_ECSD_NAME_LEN],
                                          unsigned long offset,
                                          const void *src, unsigned int len);
```

Writes are **mailbox-rate** (one command per ≤108 bytes), so they are far slower than
`LOAD`. Create the file once with `file_new()`, then write at explicit save points.

### 6.4 Typical save-file usage

```c
unsigned char name[SDCARD_ECSD_NAME_LEN];
sdcard_ecsd_name(name, "SAVE01.DAT");

if (sdcard_ecsd_file_read(name, 0, &save, sizeof save) != SDCARD_ECSD_OK) {
    sdcard_ecsd_file_new(name, sizeof save);       /* first run */
    new_game(&save);
}
...
sdcard_ecsd_file_write(name, 0, &save, sizeof save);   /* at a save point */
```

## 7. Audio streaming (`&` channel)

The cart can stream headerless **signed 8-bit mono PCM** from a `.DAT` file. The STM32
drives sample bytes onto the cart **data bus**; the Lynx reads `$FCB2` in an HBLANK timer
IRQ and writes `$FD22`.

```c
sdcard_ecsd_result sdcard_ecsd_audio_file(const unsigned char name[SDCARD_ECSD_NAME_LEN]);
void               sdcard_ecsd_audio_play(void);   /* fire-and-forget; bus -> audio */
sdcard_ecsd_result sdcard_ecsd_audio_stop(void);   /* stops and restores the bus    */
```

Critical rules to document:

- **Bus conflict.** While audio is playing the data bus carries PCM, so **no `LOAD` or
  SRAM read may occur** — call `audio_stop()` first. Mailbox commands (CS/CLK/Din) *are*
  safe during playback.
- **`audio_play()` does not wait for a reply** — it fires the mailbox and returns,
  because the bus is immediately reconfigured for audio.
- **Timing is open-loop** — the clip runs until stopped; size on-screen time to the clip.
- **IRQ ownership.** The HBLANK handler (`lda $FCB2 / sta $FD22`) and Timer 1 setup are
  the caller's; the library supplies the commands, not the interrupt. This overlaps the
  existing **lynxcc** sound engine's timer/IRQ usage — §11 open item 4.

## 8. Legacy config store (`sdcard_ecsd_config_*`)

The older `CONFIGR`/`CONFIGW` byte store (one persistent byte per command at
`addr = 256 + offset`, offsets 0–7 owned by the menu's settings, ceiling 256) **is not
listed in the v1.01 command reference**. It is retained here only as a legacy facility,
provisional pending confirmation that v1.01 still implements it:

```c
signed char sdcard_ecsd_config_read (unsigned int offset, unsigned char *out);
signed char sdcard_ecsd_config_write(unsigned int offset, unsigned char val);
```

**New code should not use it.** With real file I/O available (§6), settings and saves
belong in a file: per-title, arbitrarily sized, and not shared cart-wide. The menu's
reserved offsets 0–7 (sort, sort length, theme, sounds, DOS names, hide extensions,
scroll delay, hide system folders) remain out of bounds to non-menu builds via the
`SDCARD_ECSD_MENU_BUILD` compile-time switch.

## 9. Reproducing the menu

The API is deliberately sufficient to rebuild the shipping ROM menu:
`available()`/`version()` for the splash, `dir_list()` with the `LNX`/`LYX`/`O` filter,
cursor movement over the returned entries, `open()` + (`dir_list()` | `reset()`),
`back()`, `root()`, `boot_last()`, and a settings screen (now backed by a file rather
than the config store). `boot_name()` additionally enables a favourites/resume feature
the original could not implement.

## 10. Constraints and gotchas

- **`SAVE` cannot grow a file** beyond the size reserved by `NEW` — size it up front.
- **≤64 bytes per `SAVE`** (§10.1); large writes are many round-trips.
- **`OPEN` is index-based**, `BOOTNAME` is name-based — prefer the latter when the name
  is known, since indices are invalidated by navigation.
- **Audio and bulk reads are mutually exclusive** (§7).
- **Even-length payloads** and **big-endian** numerics are handled inside the library;
  callers never pad manually.

### 10.1 `SAVE` payload ceiling — fixed at 64 bytes

**Decision: `SDCARD_ECSD_SAVE_MAX` is 64.** This is deliberately well below the
firmware's documented maximum, chosen for safety rather than throughput.

The reasoning: the v1.01 reference states a 108-byte maximum, which produces a frame of
exactly 128 bytes (4 `SAVE` + 11 name + 4 offset + 1 length + 108 payload). That fills
the mailbox *including cell `0x3F`* — the cell `SendCommand` then overwrites with the
`0x55` process magic. If `0x3F` is part of the shared 128-byte buffer, the last two
payload bytes are clobbered (safe ceiling 106); if the STM32 latches the buffer before
acting on the magic, 108 is fine. Rather than depend on which is true, the API fixes the
ceiling at **64**, giving an 84-byte frame with ~44 bytes of headroom — comfortably clear
of the boundary under either interpretation, and a convenient power-of-two chunk for
callers.

`file_write()` chunks transparently at this size, so the only visible effect is more
round-trips on large writes. If the ceiling is ever confirmed safe at 106/108, raising
the constant is a one-line change requiring no API alteration.

## 11. Library placement, docs, and examples

- `libraries/sdcard-ecsd/` — `lynx-sdcard-ecsd.c` (mailbox framing, browse/launch, file
  I/O, audio) plus `sdcard_ecsd_reset` in asm. The `_BV` primitives and
  `SendCommand`/`GetResponse` move out of the menu's private copy into this library.
  Wire into `libraries.mk` and the SDK lib manifest as `sdcard-ecsd.lib`, mirroring
  `sdcard-gd`.
- Docs, same pass as code:
  - `include/lynx/sdcard-ecsd.h` doc comments; `asminc/lynx/` for the exported asm.
  - `doc/sdcard-ecsd.html`, carded on `index.html`, per `design/DOC_STRUCTURE_DESIGN.md`
    and `design/DOC_SVG_STYLE_DESIGN.md`. Diagrams: the mailbox frame; the
    `LOAD` → SRAM → Lynx-RAM data path; the audio bus-ownership states.
  - `doc/funcref.html` — `sdcard_ecsd_*` sections, re-sorted per the funcref convention.
  - Examples: a **minimal menu** (proves §9) and a **file save/load** sample; an audio
    clip sample if the IRQ interaction (open item 4) resolves cleanly.
  - Cross-reference `LYNX_SDCARD_GD_API_DESIGN.md` (sibling cart).

## 12. Open items (confirm with the cart author)

1. ~~**`SAVE` ceiling**~~ — resolved: fixed at a conservative **64** bytes (§10.1). Only
   worth revisiting if write throughput becomes a problem.
2. **`DIR` reply casing** — v1.01 documents `"Files:0012 Folders:0003"`; the older menu
   parsed `"FILES:.... FOLDERS:...."`. Confirm the exact string so the count parser is
   robust (parse case-insensitively by position regardless).
3. **Config store in v1.01** — does `CONFIGR`/`CONFIGW` still exist (§8)? If dropped,
   delete the legacy section; if kept, confirm the offset ceiling.
4. **Audio vs the sound engine** — the PCM path needs Timer 1 + an HBLANK IRQ that may
   collide with the existing **lynxcc** sound engine's timer usage. Decide whether the
   library ships the handler, and document the conflict.
5. **`SAVES?` and the EEPROM backup** — not in the v1.01 list; confirm whether the
   physical-EEPROM backup/restore to the `SAVES` directory still applies, since it
   affects the guidance in §1.
6. **The `*` streaming channel** — deliberately omitted from the v1.01 reference. Worth
   knowing whether it is a faster bulk path we should expose later.
