<img align="right" src="assets/icon.png" width="64" alt="">

# Maré 0.4.0

Maré is a scrolling Wayland compositor for Linux and FreeBSD. Windows sit
side by side in columns. As you move focus, the screen scrolls to reveal
the next column and each window keeps its width.

![Three windows in Maré scrolling horizontally as focus moves between them](assets/scrolling.gif)

Maré runs native Wayland apps. Xwayland is disabled. The [Ondas](rice/ondas/)
profile includes the look shown above.

## Build and run

Install Git, GNU Make, GNU tar, a C23 compiler, Meson 1.8+, Ninja, `pkg-config`,
`wayland-scanner` and `wayland-protocols` with `ext-workspace-v1`. You also need
the development packages for `wayland-server`, `xkbcommon`, `libinput`, `libudev`,
`libdrm`, `libseat`, `gbm`, `pixman-1`, `fontconfig` and `freetype2`.

```sh
git clone https://github.com/Levi1Queda/mare.git
cd mare
make
./build/mare
```

Start from a local TTY as your regular user with `XDG_RUNTIME_DIR` set and
seat access through logind or seatd. Install Foot and Fuzzel for the default
terminal and launcher shortcuts.

The default keyboard layout is Brazilian Portuguese (ThinkPad). To use a US
layout and open Foot at startup, run this command.

```sh
XKB_DEFAULT_LAYOUT=us XKB_DEFAULT_VARIANT= ./build/mare foot
```

## Controls

| Shortcut | Action |
| --- | --- |
| Super + Enter / D | Open Foot / Fuzzel |
| Super + ← / → (or H / L) | Focus the previous / next column. Add Shift to move it. |
| Super + Home / End | Focus the first / last column. Add Shift to move it. |
| Super + C / R | Center the window / cycle column widths |
| Super + Space / M / F | Toggle floating / maximized / fullscreen |
| Super + 1–9 or ↑ / ↓ | Switch workspace. Add Shift to move the window and follow it. |
| Super + Tab | Return to the previous workspace |
| Super + Page Up / Page Down | Switch displays. Add Shift to move the column too. |
| Super + left / right drag | Move a floating window / resize a window |
| Super + B | Toggle the bar or restart it after it exits |
| Super + Q / Super + Shift + E | Close the focused window / exit Maré |

Click to focus or hold Super and scroll to move between columns. See
[config/input.h](config/input.h) for all shortcuts and default programs, and
[config/layout.h](config/layout.h) for widths, borders and spacing. Rebuild
and restart after editing either file.

## Optional bar

[Marebar](vendor/marebar/) shows workspaces and the focused column. Build
it with the `wayland-client` and `wayland-cursor` development packages.

```sh
make -C vendor/marebar
PATH="$PWD/vendor/marebar/build:$PATH" ./build/mare
```

Maré finds `marebar` on `PATH`. Set `MAREBAR` to use another executable or
run `MAREBAR= ./build/mare` to disable the bar.

## Install

Run `make install PREFIX="$HOME/.local"` for a per-user install and add
`$HOME/.local/bin` to your `PATH`. For a login manager, install under a
system prefix it searches. For example, `sudo make install PREFIX=/usr`
installs the **Maré** entry in `/usr/share/wayland-sessions`. Remove Maré
with `make uninstall` using the same prefix.

## Display support

The default [neuSWC fork](https://github.com/Levi1Queda/neuswc) supports
three-finger swipes and experimental display hotplug. Windows move to
the same numbered workspaces on a surviving display. If every display
disconnects, Maré keeps the windows until one returns.

Pass `NEUSWC=upstream` to Make when building, installing or testing with
[upstream neuSWC](https://git.sr.ht/~shrub900/neuswc), which detects displays at
startup. On DRM builds, set `MARE_DISABLE_DMABUF=1` when starting Maré to
use shared memory if you run into graphics issues.

## Tests and packaging

Run `make check-both` to test both neuSWC builds with simulated displays.
The UI tests require Bash, Foot and the `wayland-client` development
package. Use `make check-sanitize` for ASan/UBSan or `make dist` to create
`build/mare.tar.gz` with dependency sources for offline builds.

[MIT license](LICENSE). Bundled dependencies and assets keep their own licenses.
