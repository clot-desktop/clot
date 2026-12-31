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
# Beside a session that is already running (this one started to try something), take another
# socket and leave alone the services that session relies on.
second=""
if pgrep -u "$(id -u)" -f -- "--screen $socket( |\$)" >/dev/null 2>&1; then
    second=1
    socket="$socket-2"
fi
rm -f "$socket"
# The session before this one is where a problem usually is: keep its logs.
for old in "$log" "${log%.log}-pieces.log"; do
    [ ! -f "$old" ] || mv -f "$old" "$old.old"
done
pids=""
: >"${log%.log}-pieces.log"
# Apps with their own title bar (Firefox, GTK) show the buttons this setting names, and by
# default only close. Ours has all three while the session lasts.
layout_key="org.gnome.desktop.wm.preferences button-layout"
layout="$(gsettings get $layout_key 2>/dev/null)" || layout=""
[ -z "$layout" ] || gsettings set $layout_key 'appmenu:minimize,maximize,close' || true
trap 'kill $pids 2>/dev/null || true; rm -f "$socket"
    leave_portals
    [ -z "$layout" ] || gsettings set $layout_key "$layout" || true' EXIT
# File dialogs and the like are drawn by services that systemd and D-Bus start, not us: they
# must be told where the screen is, and whatever already runs has to start over.
portals="xdg-desktop-portal.service xdg-desktop-portal-gtk.service plasma-xdg-desktop-portal-kde.service"
restart_portals() {
    [ -z "$second" ] || return 0
    systemctl --user reset-failed $portals 2>/dev/null || true
    systemctl --user stop $portals 2>/dev/null || true
}
leave_portals() {
    [ -z "$second" ] || return 0
    systemctl --user unset-environment WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE QT_QPA_PLATFORM 2>/dev/null || true
    restart_portals
}
# Logging out stops the script too: leave through the trap above.
trap 'exit 0' HUP INT TERM
# Programs the compositor starts for a shortcut inherit these.
export XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=clot CLOT_BIN="$clot"
export QT_QPA_PLATFORM=wayland
# Apps draw on the GPU if the compositor can read what they draw. If one misbehaves,
# `touch ~/.config/clot/no-gpu` and log in again.
[ ! -f "${XDG_CONFIG_HOME:-$HOME/.config}/clot/no-gpu" ] || export CLOT_NO_GPU=1
# Composing on the GPU too is new: `touch ~/.config/clot/gpu-draw` to use it.
[ ! -f "${XDG_CONFIG_HOME:-$HOME/.config}/clot/gpu-draw" ] || export CLOT_GPU_DRAW=1
if ! "$wm" --gpu >/dev/null 2>&1; then
    export CLOT_NO_GPU=1 GSK_RENDERER=cairo GDK_DISABLE=vulkan,gl
fi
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
[ -n "$second" ] || dbus-update-activation-environment --systemd WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE QT_QPA_PLATFORM || true
restart_portals
for piece in wallpaper "" dock notify; do
    # Why a piece stopped is worth keeping: it goes next to the compositor's log.
    { code=0; "$clot" $piece || code=$?; echo "clot ${piece:-bar} ended with $code"; } >>"${log%.log}-pieces.log" 2>&1 &
    pids="$pids $!"
    sleep 0.2
done
wait "$server" || true
cat "$log" >&2
