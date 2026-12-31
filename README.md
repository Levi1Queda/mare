<img align="right" src="assets/icon.png" width="64" alt="">

# Maré 0.4.0

A scrolling Wayland compositor for Linux and FreeBSD. Open two windows and each gets
half the screen. Open a third and the viewport slides to bring it into
view. The first two keep their widths.

![Three columns in Maré scrolling horizontally as keyboard focus moves between them](assets/scrolling.gif)

The Ondas profile shows three Foot windows. **Super+Left** and
**Super+Right** move focus and slide the viewport to reveal the focused
column. Each window keeps its width.

The default layout has one-pixel borders, no gaps and no animation.
The bundled [Marebar](https://github.com/Levi1Queda/marebar) is optional. It shows workspaces
and the focused column.

[Ondas](rice/ondas/) pairs a three-color, dithered ocean photo with bitmap
type, a compact marebar capsule and asymmetric window placement.

> **Early development.** Native Wayland clients only. Xwayland is disabled.
> Start from a local TTY or a login manager. The in-memory test backend
> does not exercise physical display modes or seat switching. Display hotplug
> is experimental on the default fork and still needs hardware validation.

0.4 is the last release before 1.0. It clears held pointer buttons and cancels
drags and gestures when the session becomes inactive. The compositor also
cleans up and exits with an error if it loses its connection to the seat.

## Build

You need Git, GNU Make, GNU tar, a C23-capable compiler, Meson 1.8 or later,
Ninja, `pkg-config`, `wayland-scanner` and `wayland-protocols` with
`ext-workspace-v1`. Install the development files for these packages.

| Component | pkg-config packages |
| --- | --- |
| Display and input | `wayland-server`, `xkbcommon`, `libinput`, `libudev`, `libdrm`, `libseat` |
| Rendering | `gbm`, `pixman-1`, `fontconfig`, `freetype2` |

```sh
git clone https://github.com/Levi1Queda/mare.git
cd mare
make
```

By default Maré uses the [maintained fork of neuSWC](https://github.com/Levi1Queda/neuswc).
To build with [upstream neuswc](https://git.sr.ht/~shrub900/neuswc) instead,
pass `NEUSWC=upstream` to Make, including when installing or testing.

```sh
make NEUSWC=upstream
make NEUSWC=upstream install PREFIX="$HOME/.local"
make                         # Switch back to the fork
```

Make caches each variant separately and points `build/mare` at the
selected executable. You can switch without cleaning. Both builds share
[neuwld](https://git.sr.ht/~shrub900/neuwld) and link the selected libraries
statically. Make looks for the pinned sources in the `make dist` archive, then
in sibling Git checkouts, then fetches the required commits into `build/`.

Both variants support click-to-focus, tiling, floating windows, dragging,
workspaces, client fullscreen requests, the Super+F shortcut, XDG minimum
sizes and keyboard focus restoration when a layer surface closes. The
[upstream client patch](patches/neuswc-upstream-clients.patch) also announces
output scale for layer-shell clients such as Fuzzel. The fork supports
three-finger swipes. With upstream, clients should bind `wl_output` before
the workspace manager to receive output associations. Subsurface stacking
follows the selected library.

Both builds apply a [clipping patch](patches/neuswc-clip.patch). When you
resize or center a column, its neighbors stay visible up to the edge of
their display. The portions beyond that edge cannot cover windows or
receive clicks on the next display.

## Graphics acceleration

On both DRM builds, Maré advertises [Linux DMA-BUF v4](https://wayland.app/protocols/linux-dmabuf-v1)
for single-plane, linear XRGB8888 and ARGB8888 buffers. This lets Wayland
clients such as Firefox use the display GPU for rendering and, when the
driver and codec support it, hardware video decoding. The final composition
still uses Pixman. The [neuwld patch](patches/neuwld-dmabuf.patch) uses GBM
to read each new frame, including when a client reuses a buffer.

Install the GBM development package (`mesa-libgbm-devel` on Fedora).
If the render node or the required formats are unavailable, clients can
still use shared memory. To compare the two paths, start a session with
`MARE_DISABLE_DMABUF=1 ./build/mare`. In Firefox, open `about:support`
and check **Compositing**, the active GPU and the video decoding status.
Restart the session after replacing the compositor executable.

## Connecting and disconnecting displays

The default build applies a [local patch](patches/neuswc-hotplug.patch) to
the pinned fork. It listens for DRM hotplug events through udev and checks
the preferred modes again when the session becomes active. When a connector
query is inconclusive, the fork keeps the existing display and retries up to
four times at 250 ms intervals. If the kernel rejects a mode change, it
tries to restore the previous configuration before updating the layout.
Upstream keeps the outputs it found at startup.

When a display disappears, Maré appends its windows to the same numbered
workspaces on the focused display, or the first remaining display if the
focused one was removed. The destination keeps its active workspace. If both
displays were showing that workspace, focus follows the active window.
Floating windows are fitted to the available space and drags are cancelled.

When the last display disappears, Maré keeps the workspaces in memory
until a display returns. Adding another display gives it empty workspaces.
Windows already moved to a surviving display stay there.

## Try a session

Use a local TTY as your regular user with a valid `XDG_RUNTIME_DIR` and
seat access through logind or seatd. Install **Foot** and **Fuzzel** for the
default terminal and launcher shortcuts. The compiled keyboard layout is
Brazilian Portuguese with the ThinkPad variant. For a US keyboard, run

```sh
XKB_DEFAULT_LAYOUT=us XKB_DEFAULT_VARIANT= ./build/mare foot
```

The optional command after `mare` runs once at startup. Press
**Super+Shift+E** to exit. Build the bundled marebar with the
`wayland-client` and `wayland-cursor` development files.

```sh
make -C vendor/marebar
PATH="$PWD/vendor/marebar/build:$PATH" ./build/mare
```

Maré looks for `marebar` on `PATH`. Set `MAREBAR` to a different executable
or use `MAREBAR= ./build/mare` to start without a bar. Custom bars can read
the focused column from `MARE_COLUMNS` and send navigation signals to
`MARE_PID`. If the bar exits, press **Super+B** to start it again.
Launch failures are logged with the program name and the compositor keeps running.

## Controls

| Shortcut | Action |
| --- | --- |
| Super + Enter / D | Open Foot / Fuzzel |
| Super + H / L or ← / → | Focus the previous / next column |
| Super + Shift + H / L or ← / → | Move the focused column left / right |
| Super + Home / End | Focus the first / last column (add Shift to move it) |
| Super + C | Center the focused column or floating window |
| Super + Tab | Return to the previous workspace on this output |
| Super + Ctrl + 1–9 | Send the focused window without following it |
| Super + Page Up / Page Down | Cycle outputs in registration order (add Shift to move the column and follow it) |
| Super + R | Cycle widths through ½, ⅔, full and ⅓ of the usable width |
| Super + M | Maximize or restore, keeping the border and bar visible |
| Super + Space | Float the window or return it to the strip |
| Super + Ctrl + ← / → | Shrink / grow the width by 24 pixels |
| Super + Ctrl + ↑ / ↓ | Shrink / grow a floating window’s height by 24 pixels |
| Super + left drag | Move a floating window |
| Super + right drag | Resize a column horizontally or a floating window in both directions |
| Super + F | Toggle fullscreen within the usable area |
| Super + 1–9 or ↑ / ↓ | Switch to a numbered or adjacent workspace |
| Add Shift to a workspace shortcut | Move the focused window and follow it |
| Super + B | Toggle marebar and its reserved space, or restart the bar after it exits |
| Super + Q | Close the focused window |
| Super + Shift + E | End the session |

Floating windows stay in place as the strip scrolls underneath. They keep
their last floating size and position when you toggle back and forth.
Maximizing uses the available area without requesting fullscreen from the
client. Press **Super+M** again to restore the previous layout.

You can also click to focus, hold Super and scroll to step through columns,
or, with the fork, swipe with three fingers horizontally for columns and vertically for
workspaces. Edit [config/input.h](config/input.h) for shortcuts and programs
or [config/layout.h](config/layout.h) for widths, borders and spacing.
Rebuild and restart to apply changes.

## Install

```sh
make install PREFIX="$HOME/.local"
"$HOME/.local/bin/mare" -v
```

Add `$HOME/.local/bin` to your session's `PATH`. `make install` installs
the executable, license notices and the Wayland session entry. To select
**Maré** in a login manager, use a system prefix it searches. For example,
`sudo make install PREFIX=/usr` places the entry in `/usr/share/wayland-sessions`
and the executable on the system `PATH`. Install the bar separately with
`make -C vendor/marebar install PREFIX="$HOME/.local"`. To remove Maré,
run `make uninstall` with the same prefix.

## Verify and package

- `make check` verifies the version and exercises seat deactivation, resumption,
  connection loss and device cleanup with a simulated seat. On the fork it also
  tests DRM connector enumeration,
  delayed detection, rollback after failed mode changes and late page flips
  with simulated hardware. It checks that each display can repaint while
  the other waits for a page flip.
- `make check-ui` runs the in-memory tests with one and two simulated
  monitors. A separate Wayland client and server test checks DMA-BUF
  feedback, import failures and buffer reuse with a simulated GBM driver.
  The layout tests check that scrolling preserves column widths and that focus
  follows the right window after closing one mid-drag or moving the last
  window out of a workspace. It compares displayed pixels, screen captures
  and click targets on both displays after centering and resizing columns.
  Both variants check client-requested fullscreen, XDG minimum sizes,
  output scale and keyboard focus after closing a layer. Ten simulated
  reconnects check window order, keyboard focus, fullscreen geometry,
  workspace events and the bar FIFO. The fork also checks mode changes
  in place and removal with three outputs. For hotplug, upstream drives
  the compositor callbacks on fixed outputs.
  Both variants simulate leaving the seat mid-drag and check focus, fresh
  input, failed client launches, bar restart and FIFO and socket cleanup
  on SIGTERM.
  These tests require Bash, Foot, the development files for
  `wayland-client` and the default bindings and layout.
- `make check-both` runs `check` and `check-ui` against upstream and the
  fork, leaving the fork selected.
- `make check-sanitize` repeats both suites with AddressSanitizer and
  UndefinedBehaviorSanitizer. Install the compiler's sanitizer runtimes
  (on Fedora, `libasan` and `libubsan`). Only Maré and its test code are
  instrumented. The separate `-san` binaries share the normal libraries.
  [Known upstream leaks](tests/upstream.supp) are counted in the test log
  and suppressed only for upstream UI tests. The fork runs without suppressions.
- `make bench` uses the same setup with ten terminals. It reports compositor
  RSS and CPU time per focus switch over 1,000 switches between the last two
  visible windows. This excludes frame presentation and client CPU time.
  Compare several runs on the same machine.
- `make dist` builds `build/mare.tar.gz` with sources for both variants
  for offline builds, plus the desktop profiles and marebar source. The
  system build dependencies are still required.
- `make clean` clears build output and downloaded sources.

## Before 1.0

Validate on hardware with the maintained fork. Start from a TTY and from a
login manager, visit another VT during a drag, suspend and resume, and
reconnect a keyboard, mouse and display. Verify the picture, focus and
input after each return. Exit with **Super+Shift+E** and with SIGTERM, then
start again. Record the GPU, driver and seat backend along with the results.

Test Foot, Fuzzel, Thunar, Firefox in native Wayland mode and a native Qt
client. Check menus and dialogs, copy and paste between applications,
fullscreen and focus after closing the active window.

## See also

- [Wpet](https://levi1queda.github.io/Wpet/) — a pixel desktop cat for Wayland, built in Blood with [blood-wayland](https://levi1queda.github.io/blood-wayland/) and tested on Maré.

## License

Maré is available under the [MIT license](LICENSE).
Bundled dependencies and desktop assets retain their license notices.
