# Yu Yu Hakusho

![Maré with Yusuke, Puu, two Foot windows and the clock](desktop.png)

Ink green on cream paper. The first two windows sit to the left of Yusuke's
Spirit Gun. A third window or **Super+R** brings back scrolling columns.
**Super+M** maximizes the current window. **Super+B** toggles sweetbar.

## Run

Build with the dependencies for [Maré](../../README.md) and its bundled
sweetbar. To use a compatible checkout, set `SWEETBAR_SRC` to its absolute
path. Install swaybg, Foot,
Fuzzel and Python 3.10+. Tested with Foot 1.28 and Fuzzel 1.15. The clock
also uses GTK 3, gtk-layer-shell, PyGObject and Pycairo. To skip it,
set `YUYU_CLOCK=0`.

From the Maré root, run

```sh
./rice/yuyu/install
```

Start from a local TTY with `~/.local/bin/yuyu`. The installer leaves your
login command, application settings and other Maré profiles in place.
To try it without installing, run `./rice/yuyu/build` and start
`./build/yuyu/yuyu` from a TTY. Use `yuyu --check` to validate the Foot and
Fuzzel configuration without starting a session.

- **Super+Enter** opens Foot. In Bash, the opening terminal runs `puu`
  to show system information. Run it again in any themed terminal.
  Pass a command like `yuyu foot nano` to replace the opening terminal.
- **Super+D** or a left click on the center title opens Fuzzel.
  Right-click for Foot. Older sweetbar builds show a text title.
- Click the time to switch date formats. The analog clock updates each
  minute and stays below the windows on the first display.
- **Super+Shift+E** ends the session.

Edit [config/layout.h](config/layout.h) for window sizes and [config.h](config.h)
for the bar. Reinstall after changes. The font is scoped to this session.
To uninstall, remove the `~/.local/bin/yuyu` link and the profile directory
`${XDG_DATA_HOME:-$HOME/.local/share}/mare/yuyu`.

## Credits

The wallpaper is AI-generated fan art of Yusuke Urameshi from Yoshihiro
Togashi's *Yu Yu Hakusho*. The desktop draws on the sparse borders in
[berry](https://www.reddit.com/r/suckless/comments/1youy2m/berry_smaller_xorg/)
and the clock and two-color illustration in
[TWM](https://www.reddit.com/r/unixporn/comments/1ypeteb/twm_openbsd_80_on_technically_1990s_japanese/).
[CozetteVector 1.30.0](https://github.com/the-moonwitch/Cozette/releases/tag/v.1.30.0)
is bundled under its [MIT license](fonts/LICENSE).
