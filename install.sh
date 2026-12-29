#!/bin/sh
# Installs the Clot session. Run as root. `./install.sh remove` takes it out.
set -eu
cd "$(dirname "$0")"
if [ "${1:-}" = remove ]; then
    rm -f /usr/local/bin/clot /usr/share/wayland-sessions/clot.desktop
    rm -rf /usr/local/share/clot
    echo "Clot removed (labwc stays installed)."
    exit 0
fi
[ -x clot ] || { echo "build it first: blood build clot.main -o clot" >&2; exit 1; }
if command -v pacman >/dev/null; then
    pacman -S --needed labwc
else
    command -v labwc >/dev/null || { echo "install labwc first" >&2; exit 1; }
fi
install -Dm755 clot /usr/local/bin/clot
for f in autostart environment rc.xml themerc-override; do
    install -Dm644 "session/$f" "/usr/local/share/clot/labwc/$f"
done
install -Dm644 session/clot.desktop /usr/share/wayland-sessions/clot.desktop
echo "Done: log out and pick Clot on the login screen."
