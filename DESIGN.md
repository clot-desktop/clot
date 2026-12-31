# Clot design

A near-black desktop with one red, set in a monospace face. It belongs to the same family as
[Blood](https://blood-lang.org) but has a mark of its own: never use Blood's drop or wordmark.

This is the target. So far the bar, dock, menus, panels, notifications, wallpaper, window
frames and most of the motion follow `sello`. `gota` has its colors, square corners, edge to
edge bar and bare window buttons; the rest of it, and the settings app, are still to come.

## One mark, two themes

- **The mark** is the seal: a `C` that a clot closes.
- **`sello`** (default): rounded and floating, familiar to anyone coming from Plasma or GNOME.
- **`gota`**: flat, square and loud, close to Blood's own pages.

## Mark

On a 100 x 100 box:

```svg
<path d="M74 27A34 34 0 1 0 74 73" fill="none" stroke="#f2f2f2" stroke-width="18" stroke-linecap="round"/>
<circle cx="79" cy="50" r="15" fill="#dc1f3a"/>
```

- The ring is the text color and the clot is always red. On light backgrounds the ring is
  `#0a0a0a`.
- The wordmark is `clot`, lowercase, IBM Plex Mono SemiBold, letter spacing -0.04em, to the
  right of the mark.
- Keep free space around it of at least a quarter of the mark's width. The smallest size is
  16 px.
- Do not rotate it, outline it, add effects or recolor the clot.

## Colors

| Token | `sello` | `gota` | Used for |
|---|---|---|---|
| `ground` | `#0a0a0a` | `#0a0a0a` | desktop |
| `surface` | `#17171a` | `#121212` | bar, windows, menus |
| `raised` | `#202024` | `#181818` | title bars |
| `line` | `#2a2a30` | `#262626` | borders and rules |
| `control` | `#2c2c32` | `#2a2a2a` | buttons and empty tracks |
| `selection` | `#2a2a30` | `#dc1f3a` | the chosen row |
| `text` | `#f2f2f2` | `#f2f2f2` | text and the ring |
| `dim` | `#8a8a8a` | `#8a8a8a` | secondary text |
| `accent` | `#dc1f3a` | `#dc1f3a` | fills, marks, close button |
| `accent_text` | `#ff4258` | `#ff4258` | red words and links |

Text needs a contrast of at least 4.5:1. `accent` does not reach it on a surface (3.7:1), so
it is for shapes, never for small text: use `accent_text`. White on `accent` is fine (4.9:1).

## Type

IBM Plex Mono everywhere, Regular and SemiBold.

| Size (px) | Used for |
|---|---|
| 11 | hints and secondary values |
| 13 | everything else |
| 13 SemiBold | window titles and headings in panels |
| 20 SemiBold | page headings in settings |

`sello` writes in lowercase. `gota` puts bar labels and headings in uppercase, with letter
spacing 0.08em.

## Shape and size

Logical pixels, at 100% scale. Spacing goes in steps of 4.

| | `sello` | `gota` |
|---|---|---|
| Corners: windows and panels | 12 | 0 |
| Corners: rows and buttons | 8 | 0 |
| Bar | 36 tall, floating 8 from the edges | 32 tall, edge to edge |
| Title bar | 32 | 32 |
| Window buttons | 20 round | 22 wide, bare symbols |
| List row | 32 | 32 |
| Slider | 8 track, 18 round knob | 14 solid bar over a hatched track |
| Notification | plain card | card with a 3 red left edge |
| Chosen bar item | brighter text | brighter text, 3 red underline |

Anything clickable is at least 28 x 28, even when it looks smaller.

## Pieces

- **Window buttons:** minimize, maximize, close, in that order, on the right. Only close is red.
- **Task bar:** icons only. A short line of accent under the focused window's, a dot under the
  other running ones.
- **Sliders** (volume, brightness): continuous, with the value in percent beside them.
- **Wallpaper:** the mark, large and very faint, off center to the right.
- **Icons:** simple line or solid shapes in `text` or `dim`; red only when something needs
  attention.
- **Words:** short, plain English. No exclamation marks.

## Start menu

It opens from the corner, under its button, with the search field ready to type in.

- `sello`: pinned apps as a grid of icons, then all apps as a list, then a footer with the
  user, settings, lock and power.
- `gota`: a narrow column of categories in uppercase beside the list, the chosen app filled
  in red, and the same footer.

Typing searches at once, arrows move, Enter opens, Esc closes.

## Motion

Things move from where they were to where they go, so the eye can follow.

| What | How | Time (ms) |
|---|---|---|
| Hover and press | color eases; a press shrinks a little | 80 |
| Window opens or closes | fades and grows from 80% | 240 |
| Snap, maximize, restore | slides and resizes to the new place | 300 |
| Minimize | shrinks into its place on the dock | 300 |
| Menus and panels | drop 24 px from the bar or their button while fading in | 240 |
| Panels in the middle | grow from 80% | 240 |
| Notifications | slide in from the right | 200 |
| Workspaces | slide sideways | 220 |

Everything starts fast and ends soft. Nothing waits for an animation: keys and clicks act at
once. All of it can be turned off.

## What a theme can change

Today: every color in the table above (the token names are the keys of a theme file), the
radius of windows and panels, whether the bar floats, and the wallpaper. Anything missing
falls back to `sello`. A theme with square corners also gets bare window buttons.

Still to come: the measures above, the font, the style of sliders and of the chosen row, and
animations.

The mark keeps its shape in every theme.
