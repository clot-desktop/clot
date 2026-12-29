#!/bin/sh
# Opens the compositor in a window and runs a Clot piece inside it. `./run.sh wallpaper`
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
clot="$here/../clot"
[ -f "$clot" ] || clot="$here/clot"
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
"$here/wm" "$dir/wayland-0" &
server=$!
while [ ! -S "$dir/wayland-0" ]; do
    kill -0 "$server" 2>/dev/null || exit 1
    sleep 0.1
done
WAYLAND_DISPLAY="$dir/wayland-0" "$clot" "$@" || true
wait "$server" || true
