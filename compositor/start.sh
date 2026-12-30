#!/bin/sh
# Runs Clot on the real screen, without another window manager. It is the "Clot" session on
# the login screen once installed, and can be run from a text console: ./start.sh
# Leaves with Ctrl+Alt+Backspace. Run from the source tree, it also stops by itself after
# three minutes; CLOT_SECONDS=0 removes that limit.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
if [ -x "$here/wm" ]; then
    wm="$here/wm" clot="$here/../clot" log="$here/start.log" shot="$here/start.ppm"
    seconds="${CLOT_SECONDS:-180}"
else
    state="${XDG_STATE_HOME:-$HOME/.local/state}/clot"
    mkdir -p "$state"
    wm=/usr/local/bin/clot-wm clot=/usr/local/bin/clot log="$state/wm.log" shot=""
    seconds="${CLOT_SECONDS:-0}"
fi
socket="$XDG_RUNTIME_DIR/clot-wm"
rm -f "$socket"
# The session before this one is where a problem usually is: keep its logs.
for old in "$log" "${log%.log}-pieces.log"; do
    [ ! -f "$old" ] || mv -f "$old" "$old.old"
done
pids=""
: >"${log%.log}-pieces.log"
trap 'kill $pids 2>/dev/null || true; rm -f "$socket"' EXIT
# Programs the compositor starts for a shortcut inherit these.
export XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=clot CLOT_BIN="$clot"
export QT_QPA_PLATFORM=wayland GSK_RENDERER=cairo GDK_DISABLE=vulkan,gl
unset DISPLAY
XKB_DEFAULT_LAYOUT="${XKB_DEFAULT_LAYOUT:-es}" WM_SECONDS="$seconds" \
    "$wm" --screen "$socket" $shot >"$log" 2>&1 &
server=$!
while [ ! -S "$socket" ]; do
    kill -0 "$server" 2>/dev/null || { cat "$log" >&2; exit 1; }
    sleep 0.1
done
export WAYLAND_DISPLAY="$socket"
# The power menu logs out by stopping this.
export CLOT_WM_PID="$server"
for piece in wallpaper "" dock notify; do
    # Why a piece stopped is worth keeping: it goes next to the compositor's log.
    { code=0; "$clot" $piece || code=$?; echo "clot ${piece:-bar} ended with $code"; } >>"${log%.log}-pieces.log" 2>&1 &
    pids="$pids $!"
    sleep 0.2
done
wait "$server" || true
cat "$log" >&2
