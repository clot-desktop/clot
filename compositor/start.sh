#!/bin/sh
# Runs Clot on the real screen, without another window manager. From a text console
# (Ctrl+Alt+F5): ./start.sh
# Leaves with Ctrl+Alt+Backspace. While it is being tested it also stops by itself after
# three minutes; CLOT_SECONDS=0 removes that limit.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
clot="$here/../clot"
socket="$XDG_RUNTIME_DIR/clot-wm"
log="$here/start.log"
rm -f "$socket"
pids=""
trap 'kill $pids 2>/dev/null || true; rm -f "$socket"' EXIT
XKB_DEFAULT_LAYOUT="${XKB_DEFAULT_LAYOUT:-es}" WM_SECONDS="${CLOT_SECONDS:-180}" \
    "$here/wm" --screen "$socket" "$here/start.ppm" 2>"$log" &
server=$!
while [ ! -S "$socket" ]; do
    kill -0 "$server" 2>/dev/null || { cat "$log" >&2; exit 1; }
    sleep 0.1
done
export WAYLAND_DISPLAY="$socket" XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=clot
export QT_QPA_PLATFORM=wayland GSK_RENDERER=cairo GDK_DISABLE=vulkan,gl
unset DISPLAY
for piece in wallpaper "" dock; do
    "$clot" $piece >/dev/null 2>&1 &
    pids="$pids $!"
    sleep 0.2
done
wait "$server" || true
cat "$log" >&2
