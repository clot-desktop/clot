#!/bin/sh
# Opens the compositor in a window with the wallpaper and the bar inside. Extra arguments
# name more Clot pieces: `./run.sh launcher`
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
clot="$here/../clot"
[ -f "$clot" ] || clot="$here/clot"
dir=$(mktemp -d)
pids=""
trap 'kill $pids 2>/dev/null || true; rm -rf "$dir"' EXIT
"$here/wm" "$dir/wayland-0" &
server=$!
while [ ! -S "$dir/wayland-0" ]; do
    kill -0 "$server" 2>/dev/null || exit 1
    sleep 0.1
done
export WAYLAND_DISPLAY="$dir/wayland-0"
# Apps opened from inside must not fall back to the outer desktop.
export QT_QPA_PLATFORM=wayland
unset DISPLAY
for piece in wallpaper "" "$@"; do
    "$clot" $piece &
    pids="$pids $!"
    sleep 0.2
done
wait "$server" || true
