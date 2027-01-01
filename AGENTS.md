# Notes for agents

Clot is a Wayland desktop written in Blood. Blood is pre-alpha and changes between releases,
so check these notes against your version. Everything below was observed with **0.0.26**.

## Grow with Blood

Clot improves with every Blood release. When a new one is out:

1. `blood update --check`, then `blood update`. `blood guide upgrading` explains how to migrate.
2. `blood test` and `blood build clot.main -o clot`.
3. Go through the notes below. Drop what is no longer true and update the version.
4. See what the release makes possible: less C in `bar.c`, simpler code, new features.

## Read first

- `blood` lives in `~/.blood/bin` (it may not be on `PATH`).
- The toolchain ships its own docs: `blood guide language|std|ffi|ownership`, and
  `~/.blood/default/share/skill/SKILL.md`. Trust those over memory of other languages.

## Build and check

```sh
blood test
blood build clot.main -o clot
cd compositor && blood test && blood build wm.main -o wm --lto full
```

- **Passing tests do not mean it compiles.** `blood test` only checks what the tests reach:
  9 tests passed while two untested functions did not type-check. Always build as well.
- `test verdict cache disabled ... native link inputs could not be proved` is only a note.
- `blood lint` reports `empty_catch_swallow` for the places that skip unreadable input on purpose.

## Things that were not obvious

### C callbacks cannot use services

A function handed to C as a `fn(...)` value cannot `provide` an `extern service`:

- a plain function is rejected with `service_wiring`;
- an `@export` function may `provide`, but cannot be used as a `fn(...)` value.

So C never calls Blood here. Blood owns the main loop and asks C for the next event
(`bar_next` in `bar.c`). Keep new input types as events, not callbacks.

### Services

- `main` does `provide { Bar }`; helpers declare `needs { Bar }`.
- File and process access are services too: `needs { std.sys.Fs }`, `needs { std.sys.Process }`.

### FFI

- Every C symbol named in Blood, imports and `@export` alike, must match `ffi.symbols`
  in `package.blood`.
- `[u8]` arrives in C as `(const uint8_t *, size_t)`; `mut x: u32` as `uint32_t *`.
- Pass a `str` as `std.bytes.of_str(s)`.

### Strings

- `"$name"` and `"${a.b}"` interpolate; `$$` writes a literal `$`.

### Standard library

- Command arguments are added with a free function, not a method:

  ```blood
  let cmd = std.sys.command("wpctl")
  std.sys.arg(mut cmd, "get-volume")   // cmd.arg("get-volume") does not exist
  std.sys.timeout(mut cmd, 500000000)  // nanoseconds
  ```

- `std.os.args()[0]` is the first argument, not the program name.

### Types

- There are no anonymous functions: `let f = fn(x: u32) -> u32 { x }` does not parse. Write a
  named one.
- An untyped range such as `for i in 1..7` makes `i` a `u64`, and calling `i.to_u64()` on it
  is an error, not a no-op.
- A `Vec<u8>` can be passed to C as a `mut [u8]` buffer directly:
  `Bar.note_text(0, mut buffer)`.

### Shape of the C side

C owns the protocols (Wayland in `bar.c`, D-Bus in `notify.c`) and queues what arrives.
Blood keeps the state and decides what to do. Time-based work goes through `bar_wake_at`,
which produces an `EVENT_TICK`.

### System calls without C

- `std.os` has Unix sockets (`unix_listen`, `unix_accept`, `write_all`) under
  `provide { std.os.Libc }`.
- Other libc calls can be declared in an `extern service` with no C source, only their names
  in `ffi.symbols`. `recvmsg` (to receive file descriptors), `malloc` and `mmap` work this way,
  with `std.ffi.MutPtr.from_raw` under `std.Unsafe` to read memory.
- `std.os.Fd` is linear: `defer std.os.close_quiet(move fd)` right after opening it, or every
  `?` afterwards is rejected with `linear_not_consumed`.
- A linear value cannot be parked in an `Option` with `std.mem.replace`. Get the descriptor
  first, then run the loop that uses it in the same scope.
- `provide` inside an ordinary function body can be refused (`unsupported construct`):
  declare `needs` instead.
- A Wayland server built only this way serves a real client, nested in a window: see
  `compositor/`.

## Compositor notes

- New Wayland object ids must be consecutive. Allocate them in the order they are sent,
  never as fixed constants, or the host answers `invalid arguments`.
- The host keeps a `wl_buffer` until it gets another one, so a window needs two.
- `WM_DEBUG=1` prints each presented frame, `WM_CLICK="x y"` clicks after two seconds.
- The `screenshot` argument shows what the compositor composed, not what the host window
  displays. A frozen window looks fine there: check the frame count too.

- Qt apps (Konsole was the test) need `wl_output`, `wl_shm.format` events, `wl_region` and
  `wl_shm_pool.resize`; keep the pool's descriptor to remap it. Server-side decorations
  through `zxdg_decoration_manager_v1` keep the app from drawing a title bar.
- Iterating `c.surfaces` while `c` comes from `for c in mut clients` can be refused
  (`live_view`): move the loop into a `fn(mut c: Client)`.
- An untyped list literal in a `for` needs a type: bind it first, `let a: [u32; 3] = [..]`.

- A buffer to hand to C is a `Vec<u8>`: `let v: Vec<u8> = []` and `push` in a loop.
  `[0u8; 16]` is an array and does not convert.

- GTK4 crashes with `VK_ERROR_SURFACE_LOST_KHR` without `linux-dmabuf`: run it with
  `GSK_RENDERER=cairo GDK_DISABLE=vulkan,gl`.
- A window has its `order` before it draws; focus must look at mapped windows only.
- Window positions are signed: a window may be pushed out of any side, keeping 40 px in.
  Turn one into `u32` only after clipping it to the screen or the surface. `nothing()` is
  at 0,0, so check `is_empty` before subtracting from an area.
- Ids the server creates (task handles, data offers) start at `0xff000000`, count up and get
  no `delete_id`.
- Testing menus: `WM_CLICK` on an app's menu button. Testing the clipboard: two small GTK4
  apps in Python, one `set`s and one `read_text_async`s.

## Driving the screen

- `compositor/native.blood`: logind `TakeControl`/`TakeDevice` over sd-bus, DRM dumb buffers,
  evdev and xkbcommon. It only runs from a text console, so ask the user to try it.
- A panel that refreshes itself shows old pixels until `DRM_IOCTL_MODE_DIRTYFB`.
- `SET_MASTER` is not needed, nor allowed, on a descriptor lent by logind.
- While we hold the session the kernel ignores Ctrl+Alt+Fn: we call `Seat.SwitchTo`.
- C variadic functions work when declared with fixed arguments of integer and pointer size.
- A function name must be unique across the files of a namespace.

- Each `xdg_surface.configure` needs a new serial: Qt silently ignores one it has already
  applied, so with a constant serial only the first size ever takes effect.

- Firefox draws its whole window on a sub-surface: without painting those it is a black box.
- Send `wl_callback.done` for frames about once per refresh, not at commit, or apps redraw
  as fast as they can.
- Send a new size only after the app has drawn the last one, and draw the frame at the size
  of what it drew, so the border never runs ahead of the contents.

## Drawing only what changed

- `compositor/damage.blood` lists what each frame paints and compares it with the last one.
  Anything new that changes how a surface is drawn must go into `Item`, or it stays stale.
- `WM_DEBUG=1` (nested mode) compares every partial frame with a full redraw and prints
  `damage check` if they differ. Run real apps with it after touching the drawing.
- `WM_CLICK="x y x2 y2"` drags, to test moving and resizing.
- On the screen, frames go out by page flip; `~/.local/state/clot/wm.log` gets the timings
  every 120 frames.
- `str` never copies: a `@derive(Copy)` struct cannot hold one.
- `max` is not a bare name: use `std.num.max`.

## Speed

- Measure first: `./wm --bench x` in `compositor/` times drawing on a made-up desktop, and
  prints a number for each picture, so a faster way can be checked to draw the same. Times
  vary a lot: alternate old and new builds and compare the best of a dozen runs each.
- `blood build` already optimizes (`--dev` does not). `--lto full` (needs `lld`) made fading
  twice as fast and dragging a quarter faster. `BLOOD_CPU=native` added nothing.
- One pixel at a time through `read_word`, `write_word` or `Vec.push` cost ten times more
  than whole rows through `wmemcpy` and `wmemset`. A `[u32]` reaches C as pointer and
  length, so `wmemcpy(to: u64, from: [u32])` needs no count.
- Blood has no address of a vector's buffer. `memset` of zero bytes on a `mut [u32]`
  returns it (`Sys.address_of`).
- `compose_rect` in `damage.blood` does not paint what is covered. If something starts
  drawing with holes or transparency, `cover_of` must know, or old pixels stay. A test
  compares it with painting everything.

## GPU

- `compositor/gpu.blood` calls GBM, EGL and OpenGL ES straight from Blood, on a render node.
  Extension functions come from `eglGetProcAddress` and are called through `@indirect`.
- Apps hand over `linux-dmabuf` buffers, and only their damaged part is read back into
  `sf.pixels` (3.4 ms for 1920x1080 on an Alder Lake iGPU). Composing did not change.
  Do not map a dmabuf to read it: it is tiled and uncached.
- Bind the `EGLImage` to its texture again before every read, or the GPU returns what it saw
  the first time. One screenshot will not show it: scroll or click, then look.
- Mesa needs version 4 of the protocol with a feedback object, or it falls back to software.
- It can be tried without a screen: the nested compositor uses the real GPU even inside a
  virtual KWin. `WAYLAND_DEBUG=1` on the app shows whether it sends `create_immed` or
  `wl_shm` pools. `wm --gpu` answers whether the GPU is usable; `CLOT_NO_GPU=1` turns it off.

## Composing on the GPU

- Off unless `CLOT_GPU_DRAW=1`, which the session sets if `~/.config/clot/gpu-draw` exists. `render.blood` draws the CPU's scene through `Screen.gpu`,
  `lend.blood` samples apps' dmabufs instead of copying them, and `scanout.blood` copies each
  frame into GBM buffers the card shows.
- `./wm --bench x` times CPU and GPU and counts differing pixels. `./wm --gpu-screen` tries
  the whole screen path except the page flip, without touching the screen: the card can be
  opened from the running session.
- Composing alone is not faster: handing the quads over costs the processor about as much
  as painting. The gain is in not copying apps' buffers and the finished frame.
- A borrowed buffer is released when the next one replaces it, and outlives its
  `wl_buffer` until then. Set nearest filtering on an imported texture or it samples black.
- With `WM_DEBUG` the nested compositor borrows and also copies, so the damage check can
  redraw on the CPU. Rounding differs by up to 4 levels, and stretched frames pick some
  pixels differently, so frames of animations are still reported: look at which frames.

## Floating bars

- A layer surface's exclusive zone does not include its margin on that edge: the compositor
  adds it (as wlroots does), or windows go under a floating bar.
- Panels and menus are ARGB with rounded corners. `card` in `main.blood` draws the frame.

## Text and animation

- A window on its way is painted stretched: `Surface.drawn` says where this frame, and its
  sub-surfaces are scaled with it (Firefox draws everything on one). Clicks use the final
  place. To screenshot a movement, make `TRAVEL_MS` huge for one build.
- `compositor/font.blood` is IBM Plex Mono (SIL OFL) pre-rendered to coverage values by
  `compositor/font.py`, so the compositor needs no font library. Characters are `u32` there:
  `char` is not a type.
- Round corners are painted by drawing the same content several times, through the pieces
  `rounded_pieces` gives: whole rows at full strength and single pixels of the curve at
  less. It works for copies, fills and stretched drawing alike. An item that is cut has a
  `mask`, its sub-surfaces too, and it only hides what `solid_part` of the mask covers.
- Animations live in `compositor/animate.blood`. A surface's `shade` must be in its damage
  `Item`, and its `area` must be where it is drawn that frame, which `entry_of` may move.
- To capture a panel arriving, make `ANIMATION_MS` huge for one build. A notification lasts
  five seconds, so take the screenshot before that.

## Apps with their own title bar

- Never name a destroyed surface in an event: a `leave` for one is a fatal protocol error
  (Firefox crashed on it). Anything that remembers a surface must forget it in `surface_gone`.
- Their resize handles live in the shadow, outside the window geometry, where we send no
  pointer: the compositor resizes them from a band around the window instead.
- `WM_CLICK` takes several gestures separated by commas, a second apart. To wait, click on
  empty desktop.

## Themes

- Blood names colors by number (`0x01000000` and up) and `set_color` in `bar.c` looks them
  up. `theme.blood` and `compositor/skin.blood` read the same files: change both.
- Pieces that stay up (modes 0, 2, 3 and 4) get `EVENT_THEME` when the config changes. Menus
  (5 and 6) get `EVENT_HOVER` and `EVENT_DRAG`. Every loop ends on an event it does not know,
  so a new event must be handled in each loop that can receive it.
- To switch a theme by hand, write the config file: the edit of a theme file alone is not
  noticed.
- `Bar.text_width` also works between frames, to find what was clicked.
- Surfaces with alpha arrive premultiplied, and the compositor blends their soft edges.

## Snapping

- `compositor/snap.blood`: a snapped window keeps its free size in the float fields, like a
  maximized one, and all of them share one `Split`, which is how the neighbour follows.
- In scripted tests the first gesture can run before the apps have a window: start with a few
  clicks on empty desktop.

## Input

- An app may have several `wl_pointer`s and `wl_keyboard`s (Firefox, `libdecor`): send
  every event to all of them.
- Apps that use `libdecor` crash unless `wl_seat` is at least version 3.
- Touchpads are followed finger by finger (`ABS_MT_*`); gestures are decided at
  `SYN_REPORT`. The kernel repeats only the values that change.
- While a button is held the pointer stays with the surface that got the press.
- Key releases get lost: they go to the other console after a switch, and `SYN_DROPPED`
  swallows them. Track the keys down and let go of all of them in both cases.
- Never log which keys are typed; `wm.log` only counts the keys down.
- `WM_CLICK="x y n"` turns the wheel, `WM_CLICK="57"` presses Super+Space (evdev codes).

## Packages for other Clot apps

Tried with 0.0.26: an app in one repository using a library with C code from another by
Git tag.

- A fetched package's name is lower-case words joined by dots (`clot.ui`), no hyphens, and
  all it declares must be in the namespace of the same name.
- The app needs `allow_ffi: true` on that `Dep`; `blood pkg lock` pins commit and hash.

## File dialogs

Apps ask `xdg-desktop-portal` for them. Its services are started by systemd, so the session
tells them the Wayland socket and restarts them (`compositor/start.sh`), and
`session/clot-portals.conf` picks who draws. The user manager is shared by all of a user's
sessions.

## Testing the dock

It needs a compositor that lists windows, which KWin does not. Run a headless labwc:
`WLR_BACKENDS=headless WLR_RENDERER=pixman labwc -C <empty dir>` with a private
`XDG_RUNTIME_DIR`. Put `dock = always` in a temporary `HOME` to snapshot the open panel.

## Testing the tray and the panels

- The bar is the `StatusNotifierWatcher` (`tray.c`). Never call an app back while handling
  its registration: it is waiting for the reply.
- Test with a small Gio app that exports `/StatusNotifierItem` and a `dbusmenu`, inside the
  private bus. Fake `bluetoothctl` and `wpctl` with scripts first on `PATH`, so tests leave
  the real devices alone.
- `WM_CLICK` only presses the left button, and it types nothing. A click on empty desktop
  closes an open panel, so do not use one there to wait.
- Fake `nmcli` the same way. Names of networks and devices never go through a shell.
- For the battery panel fake `busctl` (brightness) and `powerprofilesctl` too, or a test
  changes the real screen and power mode.
- `WM_CLICK="x y 0"` only moves the pointer: use it to wait with a panel open.

## Testing notifications

Inside the `dbus-run-session` below, start `./clot notify`, then use `notify-send`.
The private bus keeps the user's notification daemon out of it.

## Checking the UI without a screen

`BAR_SNAPSHOT=/path/frame.png` makes every surface write its last frame to a PNG. Run it
inside a throwaway compositor, so the user's session is not touched:

```sh
export XDG_RUNTIME_DIR=$(mktemp -d)
dbus-run-session -- sh -c '
  kwin_wayland --virtual --no-lockscreen --no-global-shortcuts --socket wl-test & K=$!
  sleep 2
  WAYLAND_DISPLAY=wl-test BAR_SNAPSHOT=/tmp/bar.png timeout 3 ./clot
  kill $K'
```

This covers drawing only. Clicks, typing and scrolling need a real session.

## Conventions

- Code, comments, UI, docs and commit messages are in English.
- No AI co-author or attribution lines in commits or pull requests.
- When you learn something about Blood that would have saved you time, add it here.
