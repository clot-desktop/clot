#!/bin/sh
# Instala la sesion "Clot". Correr como root. `./instalar.sh quitar` la saca.
set -eu
cd "$(dirname "$0")"
if [ "${1:-}" = quitar ]; then
    rm -f /usr/local/bin/clot /usr/share/wayland-sessions/clot.desktop
    rm -rf /usr/local/share/clot
    echo "Clot quitada (labwc queda instalado)."
    exit 0
fi
[ -x clot ] || { echo "falta compilar: blood build clot.main -o clot" >&2; exit 1; }
pacman -S --needed labwc
install -Dm755 clot /usr/local/bin/clot
for f in autostart environment rc.xml themerc-override; do
    install -Dm644 "sesion/$f" "/usr/local/share/clot/labwc/$f"
done
install -Dm644 sesion/clot.desktop /usr/share/wayland-sessions/clot.desktop
echo "Listo: cerra sesion y elegi Clot en la pantalla de login."
