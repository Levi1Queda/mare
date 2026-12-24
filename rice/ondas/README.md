# Ondas

A Maré profile built around near-black water, slate-blue grain and
ivory foam. The first two windows use different sizes and offsets to
leave the wave visible. A third window or **Super+R** uses the normal
scrolling layout.

## Run

Build with the usual [Maré dependencies](../../README.md) and the
`wayland-client` and `wayland-cursor` development files for sweetbar.
The build uses the bundled bar. Set `SWEETBAR_SRC` to use a compatible checkout.

```sh
./rice/ondas/build
```

Start `./build/ondas/ondas` from a TTY. The profile uses the
installed Foot, Fuzzel and swaybg. Use `--check` to validate its Foot and
Fuzzel configuration without starting Maré. Cozette's bundled 13 px
bitmap strike is selected through session-local Fontconfig. GTK apps use
Adwaita Dark.

The top capsule shows workspaces, the focused column, network, battery
when available, and the clock. Click a workspace to switch, scroll the
column counter to move between columns, or click it to open Fuzzel.
Click the clock to show the date. **Super+B** toggles the bar and its
27 px reservation.

The wallpaper has three colors. `#0B1015` is the shadow of the water
and the terminal surface. `#7298B4` comes from the blue water and marks
focus, selection and the active workspace. `#EBE8DA` is the ivory used
for foam and text. Window frames use 4 px black and 4 px steel, switching
the steel to blue on focus.

## Credits

[Crashing ocean wave with white foam and dark water](https://unsplash.com/photos/crashing-ocean-wave-with-white-foam-and-dark-water-tiBUJ0Hiwx8)
by Jan Hildebrand, [Unsplash License](https://unsplash.com/license).
Original 8064 × 6048. The wallpaper is a 16:9 crop converted to luminance,
contrast-adjusted and mapped to three colors with Floyd–Steinberg
dithering at 960 × 540. It is doubled using nearest-neighbor scaling
to preserve the grain in the 1920 × 1080 indexed PNG.

[Cozette 1.30.0](https://github.com/the-moonwitch/Cozette/releases/tag/v.1.30.0)
by Ines is bundled under the [MIT license](fonts/LICENSE).
