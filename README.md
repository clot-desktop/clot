<p align="center">
  <img src="assets/logo.svg" alt="clot" width="440">
</p>

<p align="center">
  <b>A Wayland desktop written in <a href="https://github.com/anomalyco/blood">Blood</a>.</b><br>
  Near black, blood red, everything made of dots.
</p>

<p align="center">
  <img src="assets/desktop.png" alt="The Clot bar, notifications, dock and wallpaper" width="900">
</p>
<p align="center"><sub>Composited from frames Clot rendered in a virtual compositor, with a sample app list.</sub></p>

> **Early days.** Clot is an experiment on a pre-alpha language. The bar runs on KWin;
> the standalone `labwc` session has not been tested yet.

## What's in it

| Piece | What it does |
|---|---|
| **Bar** | Launcher, terminal and file manager buttons; background apps, network, Bluetooth, volume, battery, clock and power |
| **Battery panel** | Battery state and health, brightness and volume sliders, audio output and input, power mode |
| **Appearance** | Theme, accent, wallpaper and task bar, applied at once; from the gear on the start menu |
| **Start menu** | Pinned apps as a grid and every `.desktop` app as a list; search as you type, arrows and Enter; settings and power |
| **Power menu** | Suspend, log out, restart, shut down; the last three ask twice |
| **Notifications** | Cards under the top right corner; click to dismiss |
| **Wallpaper** | The mark, large and faint, or your own picture |
| **Session** | `labwc` as the compositor, themed to match |

No toolkit: Wayland (`wlr-layer-shell`), cairo and pango through a small C file, everything
else in Blood.

The top bar shows the apps running in the background (their tray icons: left click to open,
right click for the menu), the network, Bluetooth, volume, battery and clock. The network
and Bluetooth icons open a panel under them: a switch, the networks or paired devices, and
the password right there. The volume and battery icons open the sliders; the wheel over the
volume icon still changes it. Minimized windows stay on the task bar at the bottom.

## Build

You need [Blood](https://github.com/anomalyco/blood) 0.0.26, Clang, `wayland-client`,
`pangocairo`, `xkbcommon`, `libsystemd`, `librsvg`, `lld`, EGL, OpenGL ES and `gbm` (Mesa), plus
`konsole` and `dolphin` for the default buttons, `wpctl` for the volume, `pactl` to pick the
speakers and microphone and, for the power modes, `powerprofilesctl`.

```sh
blood test
blood build clot.main -o clot
```

The `c_flags` in `package.blood` came from `pkg-config` on Arch Linux. On another distro,
replace them with the output of `pkg-config --cflags wayland-client pangocairo xkbcommon libsystemd librsvg-2.0`.

## Try it

Inside a compositor that supports layer shell (KWin, labwc, Sway, Hyprland):

```sh
./clot              # the bar
./clot launcher     # the start menu
./clot dock         # the task bar
./clot power        # the power menu
./clot battery      # battery, brightness, sound devices and power mode
./clot appearance   # theme, accent, wallpaper and task bar
./clot wallpaper    # the wallpaper
./clot notify       # notifications (only one daemon can run per session)
```

## Configure

`~/.config/clot/config`, all keys optional. The appearance panel writes `theme`, `accent`,
`wallpaper` and `dock` for you. Those four apply at once; restart Clot for the others.

```
theme = sello      # or: gota, or a folder of yours
accent = #dc1f3a   # instead of the theme's
wallpaper = /home/you/Pictures/a.jpg   # instead of the theme's
terminal = konsole
files = dolphin
dock = autohide    # or: always, off
dock_delay = 600   # milliseconds before it hides
dock_margin = 8    # pixels above the screen edge
dock_pinned = org.kde.konsole, org.kde.dolphin, firefox   # .desktop names; empty for none
menu_pinned = firefox, org.kde.dolphin, Alacritty          # top of the start menu, up to 8
```

The dock is the floating task bar of icons at the bottom: click one to bring its window up,
click the focused one to minimize it. It needs `wlr-foreign-toplevel-management` (labwc, Sway,
Hyprland and the experimental compositor; not KWin).

## Make a theme

A theme is a folder, `~/.config/clot/themes/<name>/`, with a text file called `theme` and
any picture it uses. It shows up in the appearance panel; editing the config applies it
again. This one has every key, set as in `sello`:

```
ground = #0a0a0a        # desktop
surface = #17171a       # bar, windows, menus
raised = #202024        # title bars
line = #2a2a30          # borders and rules
control = #2c2c32       # buttons and empty tracks
selection = #2a2a30     # the chosen row
text = #f2f2f2
dim = #8a8a8a           # secondary text
accent = #dc1f3a        # fills, marks, close button
accent_text = #ff4258   # red words: lighter, to stay readable
corners = 12            # 0 to 16; 0 also gives bare window buttons
bar = floating          # or: edge
# wallpaper = picture.jpg   # in this folder, or a full path; the mark if left out
```

Leave out what you do not want to change. The names `sello` and `gota` are built in; a
folder with one of those names adjusts it.

## Install the session

On Arch Linux and derivatives, one line installs the dependencies and Blood, builds Clot
and adds the session. Run it again to update.

```sh
curl -fsSL https://raw.githubusercontent.com/clot-desktop/clot/main/get.sh | sh
```

By hand, from a clone:

```sh
sudo ./install.sh          # then pick "Clot" on the login screen
sudo ./install.sh remove
```

The session uses a Spanish keyboard layout. Change it in `session/environment`.

| Keys | Action |
|---|---|
| <kbd>Super</kbd> + <kbd>Space</kbd> | launcher |
| <kbd>Super</kbd> + <kbd>Enter</kbd> | terminal |
| <kbd>Super</kbd> + <kbd>Esc</kbd> | power menu |
| <kbd>Super</kbd> + <kbd>Q</kbd> | close window |
| <kbd>Super</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd> | log out |

## Layout

```
main.blood        bar, the mark and the entry point
status.blood      network, volume and battery
sound.blood       audio outputs and inputs
notify.blood      notifications
dock.blood        task bar
config.blood      config file
start.blood       start menu
launcher.blood    .desktop apps and the power menu
flyout.blood      network and Bluetooth panels
panel.blood       battery, sliders and power mode
theme.blood       themes
appearance.blood  appearance panel
wallpaper.blood   wallpaper
bar.c             Wayland, drawing and input
notify.c          D-Bus notification service
session/          labwc config and login entry
assets/           logo (assets/logo.py regenerates it) and screenshot
```

## Compositor experiment

`compositor/` is a Wayland compositor written only in Blood. It runs in a window of your
current desktop, can be resized and hosts Clot's own pieces and ordinary windows. Menus, copy
and paste between its own apps and the task bar work.

| | |
|---|---|
| Look | title bars and corners from the theme; windows travel, grow and shrink as they move, open and minimize |
| Move a window | drag its title bar, or <kbd>Alt</kbd> + left drag |
| Resize it | drag an edge or corner, or <kbd>Alt</kbd> + right drag |
| Minimize, maximize, close | the title bar buttons; dragging a maximized window restores it |
| Half or a quarter of the screen | drag to a side or a corner (the top maximizes), or <kbd>Super</kbd> + arrows |
| Resize snapped windows | drag the edge between them: the neighbour follows. Drag one away to free it |
| Launcher, terminal, power menu | <kbd>Super</kbd> + <kbd>Space</kbd>, <kbd>Enter</kbd>, <kbd>Esc</kbd>; asking again closes a menu |
| Close a window, leave | <kbd>Super</kbd> + <kbd>Q</kbd>, <kbd>Super</kbd> + <kbd>Shift</kbd> + <kbd>E</kbd> |
| Next window | <kbd>Alt</kbd> + <kbd>J</kbd> |
| Free windows or tiles | <kbd>Alt</kbd> + <kbd>T</kbd> |

Each app's window opens where you last left one.

On the touchpad, tap with one, two or three fingers for a left, right or middle click; tap and
touch again to drag; or hold the pad down with one finger and move with another.

It can also drive the screen itself, without another window manager: from a text console
(<kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>F5</kbd>) run `compositor/start.sh`, and leave with
<kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>Backspace</kbd>. This is very new, and it stops by
itself after three minutes unless `CLOT_SECONDS=0`.

Pointer speed there is set in `~/.config/clot/config`, in percent:

```
touchpad_speed = 100
mouse_speed = 100
```

`sudo ./install.sh` also adds it to the login screen as "Clot (own window manager,
experimental)", next to the labwc session. Its log is `~/.local/state/clot/wm.log`.

Apps can draw on the GPU (`linux-dmabuf`: OpenGL and Vulkan). The compositor itself composes on
the CPU, and the GPU reads back for it what each app changed. If an app misbehaves,
`touch ~/.config/clot/no-gpu` and log in again: everything draws in software, as before.

Composing on the GPU too is new, and spares the processor. It is off by default: turn it on
for the session with `touch ~/.config/clot/gpu-draw` and log in again (remove the file to go
back). If the GPU cannot do it, the CPU composes as before. To try it once from a text
console, without installing: `CLOT_GPU_DRAW=1 compositor/start.sh`.

It does not yet share the clipboard with the outer desktop or drag and drop.

```sh
cd compositor && blood build wm.main -o wm --lto full && ./run.sh
```

## Next

Clot grows with Blood: every new release of the language is a chance to improve the desktop
and move more of it out of C.

- [ ] Our own compositor, much later
