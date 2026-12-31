# Roadmap: the basics of a full desktop

Clot already has windows, a bar, a dock, a launcher, a power menu, notifications, Wi-Fi,
Bluetooth, a tray, copy and paste, and GPU drawing for apps. What follows is missing, ordered
by how much it shows in daily use. It all targets Clot's own compositor.

## 1. Daily use

- [ ] Fullscreen (videos and games)
- [ ] The pointer takes the app's shape: text, hand, resize
- [ ] Alt+Tab with a list of windows
- [ ] Special (Fn) keys: volume, mute, microphone, brightness, media, airplane mode, screenshot
- [ ] Volume and brightness sliders: any value, no fixed levels; keys step 1% and speed up when held
- [ ] An on-screen indicator while they change
- [ ] Screenshots: the whole screen or a region
- [ ] A prompt for the administrator password, and apps that start on login

## 2. Session and power

- [ ] Lock screen (Super+L, and on suspend)
- [ ] Turn the screen off when idle (not during a video), and warn on low battery

## 3. Themes

- [ ] One theme file used by the bar, dock, menus, notifications and window frames
- [ ] Colors, wallpaper (your image or the clot), font, corners, transparency and animations
- [ ] Bundled themes `sello` (default) and `gota`, as in [DESIGN.md](DESIGN.md), applied
      without restarting
- [ ] Your own themes, with no programming: a folder in `~/.config/clot/themes/` holding a
      text file and its images
- [ ] A guide to every option and a template to copy; anything missing or wrong in a theme
      falls back to the default
- [ ] Install a theme from a folder or a git repository, and a repository in `clot-desktop`
      where people add theirs

## 4. Windows, menu and motion

- [x] Snap by dragging: a side edge for half the screen, a corner for a quarter, the top to
      maximize, with an outline showing where the window will land; Super+arrows does the same
- [x] Resize a snapped window from its edges, the window beside it following; dragging it
      away gives back its former size
- [ ] Workspaces (Super+1 to 4) and show the desktop
- [ ] A new start menu, as in [DESIGN.md](DESIGN.md)
- [x] Windows that travel to where they snap or maximize, grow as they open and shrink down
      when minimized; title bar buttons that answer the pointer
- [x] Menus and panels that drop from where they belong, and notifications that slide in
      from the side
- [ ] Windows that fade out on closing, and a response to the pointer on the bar and the dock

## 5. Screens, scaling and keyboard

- [ ] Several monitors, plugged in at any time
- [ ] Display scaling: make everything bigger or smaller (100%, 125%, 150%, any value), set
      per monitor, with sharp text on HiDPI screens
- [ ] Separate sizes for text, the pointer, icons, the bar, the dock and title bars
- [ ] Choose each monitor's resolution and refresh rate
- [ ] Choose the keyboard layout in the config

## 6. Compatibility

- [ ] XWayland, for Steam and older apps (the largest item here)
- [ ] Drag and drop, clipboard history, screen sharing, hardware video

## 7. Settings app

In its own repository under `clot-desktop`.

- [ ] Pick and edit themes, keyboard, monitors, pointer and dock, applied without restarting

## How things are checked

Each feature is tried by using it (clicks, scrolling, keys), not only with a screenshot.
