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

### Standard library

- Command arguments are added with a free function, not a method:

  ```blood
  let cmd = std.sys.command("wpctl")
  std.sys.arg(mut cmd, "get-volume")   // cmd.arg("get-volume") does not exist
  std.sys.timeout(mut cmd, 500000000)  // nanoseconds
  ```

- `std.os.args()[0]` is the first argument, not the program name.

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
