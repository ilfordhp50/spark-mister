# Research: how a front end gets on screen on MiSTer

December 2026, before Stage 1. Sources: Zaparoo Frontend
(`ZaparooProject/zaparoo-frontend`), Zaparoo Core (`ZaparooProject/zaparoo-core`,
GPL-3.0) and stock `MiSTer-devel/Main_MiSTer`.

## What Zaparoo's frontend actually is

- **Not Qt.** It's Rust with the [Slint](https://slint.dev) toolkit, using Slint's
  software renderer, built as one static armv7 musl binary.
- **License: PolyForm Noncommercial**, which isn't compatible with GPL-3.0.
  Spark can't reuse its code, only learn from how it works.
- **It doesn't run on stock Main.** A Zaparoo frontend release ships three pieces
  that have to match: the frontend, a forked Main (`MiSTer_Zaparoo`, from
  `ZaparooProject/Main_MiSTer`) that launches it and gives it a private
  "scanout lease", and a custom menu core (`menu_zaparoo.rbf`). That's the
  opposite of Spark's "runs on an unmodified MiSTer" rule.
- Useful details it confirms: it draws into `/dev/fb0` (with a `/dev/mem`
  fallback on kernels whose `MiSTer_fb` driver can't be mmapped, and only
  aligned word writes, because unaligned stores to that mapping can fault); it
  reads input as keyboard keys from `/dev/input/event*`; it ships a static
  binary because the MiSTer's glibc is old.

## How Zaparoo Core does it on stock Main (the path Spark uses)

Zaparoo Core (GPL-3.0) also needs the screen on stock Main, for its console
launchers. Its `pkg/platforms/mister/console_manager.go` shows the recipe:

1. On stock Main, `/dev/fb0` is only on screen while Main's **console mode** is
   on. Main turns it on when it gets **F9** while the menu core is loaded
   (`menu.cpp`, `KEY_F9` → `video_chvt(1)` + `video_fb_enable(1)`), as long
   as `fb_terminal=1` in MiSTer.ini (the default).
2. Zaparoo presses F9 on a **virtual keyboard** (`/dev/uinput`), retrying with
   back-off, and checks `/sys/class/tty/tty0/active` reads `tty1` to know it
   worked. It switches to another VT first so the check means something.
3. **F12** turns console mode off again and opens Main's menu.

Stock Main's `/dev/MiSTer_cmd` commands (`input.cpp`):

| Command | What it does |
| --- | --- |
| `load_core <path>` | Loads an `.rbf`, `.mra` or `.mgl`. Main restarts itself with that core. |
| `fb_cmd1 <fmt> <rb> <w> <h>` | Sets the framebuffer size and format (only while console mode is on). Main integer-scales and centres it. This is what `vmode -r` sends. |
| `fb_cmd0` / `fb_cmd2` | Framebuffer at a divisor of the output resolution. |
| `video_mode <modeline>` | Custom video mode. |
| `screenshot [scaled] [name]` | Screenshot. |
| `volume mute\|unmute\|0-7` | Volume. |

There's no command to turn console mode on; that's why the F9 trick exists.

Input while console mode is on (`input.cpp`, `joy_digital`): Main turns the
mapped controller into keys on its own virtual keyboard: D-pad = arrows,
A = Enter, B = Esc, X = Space, Y = Tab, L = Page Up, R = Page Down. When the
framebuffer isn't showing, Main `EVIOCGRAB`s every input device, so no other
program sees key presses then.

Game launching: Zaparoo Core writes an MGL to `/tmp` and sends
`load_core /tmp/xxx.mgl`. Paths are written as `../../../../..` + the absolute
path so they work from any games folder. Per-system core paths, slots and
delays are in its `mister/catalog/catalog.json`; Spark's system table follows
it. `/tmp/CORENAME` holds the loaded core's name (`MENU` for the menu).

## Decision: SDL2 + C++, not Qt

| | Qt | SDL2 (what Spark uses) | Slint/Rust (what Zaparoo uses) |
| --- | --- | --- | --- |
| Size on the card | 30–60 MB of libraries | **2.9 MB**, one static file | one static file |
| Start-up on the Cortex-A9 | slowest (QML engine) | **instant** | fast |
| Cross-compiling for the MiSTer's old glibc | painful (build Qt itself) | **easy** (static, built in CI in ~1 min) | easy with musl, but a Rust toolchain |
| Drawing to `/dev/fb0` | linuxfb plugin | Spark copies its own pixels | custom platform |
| Input | needs evdev plumbing anyway | Spark reads evdev itself | custom |
| Language | C++ | **C++** (same as the Ember firmware) | Rust |
| License with GPL-3.0 | fine (LGPL) | fine (zlib) | fine (Slint's GPL option) |

Qt's big win would be its widgets, and Spark doesn't need them: a couch UI is
a few big lists and tiles. SDL2 gives software rendering, text (SDL_ttf with
FreeType) and later image loading for box art (SDL_image), and the same code
opens a window on a PC for quick work. Spark draws into SDL's software
renderer at 640×480 and copies the pixels to `/dev/fb0` itself, so none of
SDL's video drivers are used on the MiSTer.

Slint is the strongest alternative if Spark ever wants smooth animated
transitions everywhere; it's proven on exactly this hardware by Zaparoo.
