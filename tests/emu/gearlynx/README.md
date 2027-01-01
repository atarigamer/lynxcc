# Gearlynx (headless) — sandbox ROM verification

A headless build of [Gearlynx](https://github.com/drhelius/Gearlynx) v1.2.19, an
accurate Atari Lynx emulator with an embedded **MCP server**. It runs inside the
Linux sandbox with no display, so built `.lnx` ROMs can be booted and inspected
(CPU, memory, Suzy/Mikey, screenshots) programmatically instead of by hand.

## Why a custom build

The official Linux release (`...-ubuntu24.04-arm64`) needs `GLIBC_2.38` /
`GLIBCXX_3.4.32`; the sandbox is Ubuntu 22.04 (glibc 2.35), so it won't run.
This binary is compiled from source against the system glibc and a privately
built headless **SDL3 3.4.10**. The sandbox is **ARM64**, so this is an aarch64
Linux ELF — it runs in the sandbox, *not* on macOS. On hosts where the bundled
binary cannot execute, `run.sh` falls back to a host Gearlynx install
(`GLYNX_BIN` overrides; defaults probe `~/devtools/GearLynx/Gearlynx.app`,
`/Applications/Gearlynx.app`, `~/Applications/Gearlynx.app` — the official
macOS app works headless with its MCP server, and headless `get_screenshot`
returns the same 160×102 PNG as the custom build). A host install reads its
own config for `BiosPath`; point it at the `lynxboot.img` beside this script
(or an equivalent copy) so carts boot. The SDK's own test boot ROM,
`tools/bootrom/lynxtestboot.img`, starts lynxcc carts too, but the golden hashes
were recorded with the original.

The test drivers (`tests/integration/gearlynx_check.py`,
`tests/compiler/harness/emurun.py`) only run when `gearlynx`, `run.sh` and
`lynxboot.img` all exist in this directory, so the fallback applies when the
Linux `gearlynx` is present but cannot execute. On a macOS checkout without
it, symlink `gearlynx` straight to the host binary instead, e.g.
`ln -s ~/devtools/GearLynx/Gearlynx.app/Contents/MacOS/gearlynx gearlynx`;
it is then executable, so `run.sh` uses it directly. In that case, too, the
app reads its own config for `BiosPath`, as above.

## Layout

```
gearlynx        aarch64 Linux binary (stripped, git-ignored)
lib/            libSDL3.so* — headless SDL3 (git-ignored)
mcp/            MCP server resource files (hardware reference TOC)
lynxboot.img    Lynx BIOS, md5 fcd403db... (copyrighted, git-ignored — supply your own)
run.sh          launcher: writes config.ini + starts headless MCP server
```

## Usage

```bash
./run.sh /path/to/rom.lnx          # serves MCP on http://127.0.0.1:7777/mcp
GLYNX_PORT=7800 ./run.sh rom.lnx   # different port
```

Drive it with JSON-RPC over HTTP. The server must be launched and queried in the
**same shell session** (background processes don't survive across separate
sandbox bash calls). Minimal handshake then a tool call:

```bash
C="curl -s -H Content-Type:application/json -H Accept:application/json,text/event-stream http://127.0.0.1:7777/mcp"
$C -d '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"p","version":"1"}}}'
$C -d '{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"get_6502_status","arguments":{}}}'
```

Useful tools: `debug_continue`, `debug_step_frame`, `debug_reset`,
`get_6502_status`, `read_memory`, `get_suzy_registers`, `get_mikey_registers`,
`get_screenshot` (returns a 160×102 PNG, base64), `get_frame_buffer`,
`get_sprite`, `set_breakpoint`. Full list via `tools/list`.

Audio init fails harmlessly (no audio device in the sandbox).

## Rebuild recipe

```bash
# cmake (no root): pip install --break-system-packages cmake
# SDL3 (headless):
git clone --depth 1 --branch release-3.4.10 https://github.com/libsdl-org/SDL.git SDL3
cmake -S SDL3 -B SDL3/build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=$PWD/sdl3-prefix -DSDL_SHARED=ON -DSDL_STATIC=OFF \
  -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_UNIX_CONSOLE_BUILD=ON \
  -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_VULKAN=OFF -DSDL_DBUS=OFF \
  -DSDL_PULSEAUDIO=OFF -DSDL_ALSA=OFF -DSDL_PIPEWIRE=OFF -DSDL_LIBUDEV=OFF -DSDL_RPATH=OFF
cmake --build SDL3/build -j4 && cmake --install SDL3/build

# Gearlynx: drop "-lGL" from platforms/shared/makefiles/Makefile.common
#   (headless uses SDL_Init(0) and never touches GL; glad loads via -ldl)
git clone --depth 1 --branch 1.2.19 https://github.com/drhelius/Gearlynx.git
cd Gearlynx/platforms/linux
PKG_CONFIG_PATH=$PWD/../../../sdl3-prefix/lib/pkgconfig make DEBUG=1 -j4
strip gearlynx

# Then install: copy the binary over ./gearlynx and refresh the MCP resources
cp gearlynx <this dir>/gearlynx
cp -r ../shared/desktop/mcp/resources/hardware/. <this dir>/mcp/resources/hardware/
```

### Shortcut: skip the SDL3 build

`lib/libSDL3.so.0.4.10` is already checked out here, so a version bump only needs
a *header-only* prefix pointing at it — this turns a ~20 min rebuild into ~40 s:

```bash
mkdir -p sdl3-prefix/include sdl3-prefix/lib/pkgconfig
git clone --depth 1 --branch release-3.4.10 https://github.com/libsdl-org/SDL.git SDL3hdr
cp -r SDL3hdr/include/SDL3 sdl3-prefix/include/
echo '#define SDL_REVISION "release-3.4.10"' > sdl3-prefix/include/SDL3/SDL_revision.h
cp -P <this dir>/lib/libSDL3.so* sdl3-prefix/lib/
printf 'libdir=%s/sdl3-prefix/lib\nincludedir=%s/sdl3-prefix/include\nName: sdl3\nDescription: SDL3\nVersion: 3.4.10\nLibs: -L${libdir} -lSDL3\nCflags: -I${includedir}\n' "$PWD" "$PWD" \
  > sdl3-prefix/lib/pkgconfig/sdl3.pc
```

(`SDL_revision.h` is normally generated by CMake, hence the stub. Only redo the
full SDL3 build if Gearlynx starts requiring a newer SDL3 ABI.)
