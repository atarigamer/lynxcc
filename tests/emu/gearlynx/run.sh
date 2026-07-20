#!/usr/bin/env bash
#
# Launch Gearlynx (Atari Lynx emulator) headless with its MCP server, for
# automated ROM verification inside the Linux sandbox.
#
# Built from source (github.com/drhelius/Gearlynx, v1.2.19) against a headless
# SDL3 3.4.10 because the released binaries target a newer glibc than the
# sandbox provides. See README.md for the full build recipe.
#
# Usage:
#   ./run.sh [extra gearlynx args] <rom.lnx>
#
# Env:
#   GLYNX_PORT   MCP HTTP port (default 7777)
#   GLYNX_BIOS   path to lynxboot.img (default: ./lynxboot.img next to this script)
#   GLYNX_BIN    explicit emulator binary (overrides the selection below)
#
# The MCP server then listens on http://127.0.0.1:$GLYNX_PORT/mcp (JSON-RPC).
#
# Emulator selection: GLYNX_BIN if set; otherwise the bundled headless
# binary next to this script when it is executable on this platform (it is
# a Linux ELF — not runnable on macOS); otherwise a host Gearlynx install,
# so macOS runs the suite against e.g. a devtools or /Applications copy of
# Gearlynx.app. A host install reads its own config for BiosPath (point it
# at the lynxboot.img beside this script, or keep an equivalent copy); the
# portable-config regeneration below only applies to the bundled binary.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE"                       # so the MCP resources dir (./mcp) resolves

PORT="${GLYNX_PORT:-7777}"

BIN="${GLYNX_BIN:-$HERE/gearlynx}"
if ! "$BIN" --version >/dev/null 2>&1; then
    BIN=""
    for cand in "${GLYNX_BIN:-}" \
                "$HOME/devtools/GearLynx/Gearlynx.app/Contents/MacOS/gearlynx" \
                "/Applications/Gearlynx.app/Contents/MacOS/gearlynx" \
                "$HOME/Applications/Gearlynx.app/Contents/MacOS/gearlynx"; do
        if [ -n "$cand" ] && "$cand" --version >/dev/null 2>&1; then
            BIN="$cand"
            break
        fi
    done
    if [ -z "$BIN" ]; then
        echo "gearlynx: no runnable emulator (bundled binary is not executable" >&2
        echo "here and no host Gearlynx.app found; set GLYNX_BIN)" >&2
        exit 1
    fi
fi

if [ "$BIN" = "$HERE/gearlynx" ]; then
    export LD_LIBRARY_PATH="$HERE/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

    BIOS="${GLYNX_BIOS:-$HERE/lynxboot.img}"

    # Portable mode keeps config/state beside the binary instead of ~/.config.
    touch "$HERE/portable.ini"

    # Regenerate config each launch: the BIOS path is absolute and the sandbox
    # mount path changes between sessions, so it cannot be baked in once.
    # Version=2 stops Gearlynx treating the file as outdated and wiping BiosPath.
    cat > "$HERE/config.ini" <<EOF
[General]
Version=2

[Emulator]
BiosPath=$BIOS
EOF
fi

exec "$BIN" --headless --mcp-http --mcp-http-port "$PORT" "$@"
