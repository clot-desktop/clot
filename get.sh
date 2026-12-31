#!/bin/sh
# Installs or updates Clot:
#   curl -fsSL https://raw.githubusercontent.com/clot-desktop/clot/main/get.sh | sh
# Run it as your own user; it asks for sudo when it needs it. Arch Linux and derivatives.
set -eu

REPO="${CLOT_REPO:-https://github.com/clot-desktop/clot.git}"
SRC="${CLOT_SRC:-$HOME/.local/share/clot-src}"

say() { printf '\033[31m::\033[0m %s\n' "$*"; }
die() { echo "clot: $*" >&2; exit 1; }

# Everything runs from main, so a download cut in half does nothing.
main() {
    [ "$(id -u)" != 0 ] || die "run it as your own user, not as root"
    command -v pacman >/dev/null || die "only Arch Linux and derivatives for now; see the README"
    command -v sudo >/dev/null || die "sudo is needed"
    # The script itself arrives on stdin, so questions are answered from the terminal.
    (: </dev/tty) 2>/dev/null || die "run it from a terminal"

    say "Installing dependencies"
    sudo pacman -S --needed git curl clang pkgconf wayland cairo pango lld mesa libglvnd libxkbcommon systemd-libs librsvg labwc ttf-ibm-plex xdg-desktop-portal xdg-desktop-portal-gtk </dev/tty

    PATH="$HOME/.blood/bin:$PATH"
    if ! command -v blood >/dev/null; then
        say "Installing Blood"
        installer=$(mktemp)
        curl -fsSL https://blood-lang.org/install.sh -o "$installer"
        sh "$installer" </dev/tty
        rm -f "$installer"
    fi

    say "Downloading Clot to $SRC"
    if [ -d "$SRC/.git" ]; then
        git -C "$SRC" pull --ff-only
    else
        git clone --depth 1 "$REPO" "$SRC"
    fi

    say "Building"
    cd "$SRC"
    blood build clot.main -o clot
    (cd compositor && blood build wm.main -o wm --lto full)

    say "Installing the session"
    sudo ./install.sh </dev/tty
}

main "$@"
