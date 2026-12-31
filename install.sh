#!/bin/sh
# Installs the Clot session. Run as root. `./install.sh remove` takes it out.
set -eu
cd "$(dirname "$0")"
if [ "${1:-}" = remove ]; then
    rm -f /usr/local/bin/clot /usr/share/wayland-sessions/clot.desktop
    rm -f /usr/local/bin/clot-wm /usr/local/bin/clot-wm-session /usr/share/wayland-sessions/clot-wm.desktop
    rm -rf /usr/local/share/clot
    rm -f /usr/share/xdg-desktop-portal/clot-portals.conf
    echo "Clot removed (labwc stays installed)."
    exit 0
fi
[ -x clot ] || { echo "build it first: blood build clot.main -o clot" >&2; exit 1; }
if command -v pacman >/dev/null; then
    # IBM Plex Mono is the font of DESIGN.md.
    pacman -S --needed labwc ttf-ibm-plex
else
    command -v labwc >/dev/null || { echo "install labwc first" >&2; exit 1; }
fi
install -Dm755 clot /usr/local/bin/clot
install -Dm644 session/clot-portals.conf /usr/share/xdg-desktop-portal/clot-portals.conf
for f in autostart environment rc.xml themerc-override; do
    install -Dm644 "session/$f" "/usr/local/share/clot/labwc/$f"
done
install -Dm644 session/clot.desktop /usr/share/wayland-sessions/clot.desktop
# The session on our own compositor, if it was built.
if [ -x compositor/wm ]; then
    install -Dm755 compositor/wm /usr/local/bin/clot-wm
    install -Dm755 compositor/start.sh /usr/local/bin/clot-wm-session
    install -Dm644 session/clot-wm.desktop /usr/share/wayland-sessions/clot-wm.desktop
fi
echo "Done: log out and pick Clot on the login screen."
