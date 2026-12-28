#!/bin/bash
# Local macOS build (README). Use the same profile with and without optional ships.
set -eu
cd "$(dirname "$0")"
home="$PWD/work/local"
if [ ! -x "$home/build/host/stl" ] || [ ! -f "$home/game/Legacy.exe" ]; then
    echo "Build the game first (README, Local build on Apple Silicon)." >&2
    exit 1
fi
game="$home/game"
if [ -f "$PWD/work/picard/game/skirmish-pack.txt" ] && [ "${STL_STOCK:-0}" != 1 ]; then
    game="$PWD/work/picard/game"
    export STL_USER="${STL_USER:-$home/User}"
fi
export STL_DEFAULT_WINDOWED=1
# Keep diagnostics after Finder closes Terminal. Leave redirected runs alone.
if [ -t 2 ]; then
    log="$home/last-run.log"
    if [ -f "$log" ]; then mv -f "$log" "$home/previous-run.log" || true; fi
    exec 2> >(tee "$log" >&2)
fi
exec "$home/build/host/stl" --game "$game" --run "$@"
