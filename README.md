<img align="right" src="assets/icon.svg" width="64" alt="">

# sweetbar

A configurable Wayland bar written in C11. Arrange modules on the left,
center and right of each output. Pick a font and colors, bind clicks to
shell commands or pipe in text from your own program.

![One possible layout with workspaces, a column counter and a clock](assets/sweetbar.png)

The screenshot shows the defaults. Try a different layout with command-line
flags, or edit `config.h` to make it yours.

## Build

On Linux, install a C11 compiler, GNU Make, `pkg-config`, `wayland-scanner`,
`wayland-protocols` with `ext-workspace-v1` and the development files for
`wayland-client`, `wayland-cursor`, `fontconfig` and `freetype2`.

```sh
git clone https://github.com/Levi1Queda/sweetbar.git
cd sweetbar
make
./build/sweetbar
```

Run inside a Wayland session with `swc_panel` or `wlr-layer-shell` v3 or later.

## Configure

For a 26 px bottom bar with workspaces on the left, a centered clock and
network and battery indicators on the right, run

```sh
./build/sweetbar -b -H 26 -m 8 -g 4 -B 161821 -F d8dee9 -A 405a78 \
    -l areas -c relogio -r rede,bateria
```

Each list runs from left to right. Use each module once at most. Pass
`''` to leave a region empty. Flags apply only to that run.

| Module | What it does |
| --- | --- |
| `areas` | Click to switch workspaces on this output. Requires `ext-workspace-v1`. |
| `menu` | Run one command on left-click and another on right-click. |
| `colunas` | Show the focused column when the session supplies a count. Scroll to change focus. |
| `relogio` | Click to switch between two time and date formats. |
| `rede` | Show network link state. Click to open a network tool. |
| `bateria` | Show the charge level when a battery is available. |
| `status` | Display the last line read from standard input with `-s`. |

The first build copies [config.def.h](config.def.h) to `config.h`. Edit
`struct config cfg` there, run `make` and restart the bar. Your local copy
survives `make clean` and stays out of Git.

For example, replace these fields in `cfg` to change the menu label,
left-click command and font, and disable right-click.

```c
.title = "apps",
.menu = "wofi --show drun",
.terminal = NULL,
.font = "monospace:pixelsize=15",
```

The default click commands use Fuzzel and Foot. Both are optional.
See the [configuration guide](CONFIG.md) for spacing, colors, refresh
intervals, signals and all click actions.

## Pipe in text

This example puts a custom label in the center and leaves both ends empty.
Each new line replaces the label. An empty line clears it.

```sh
printf '%s\n' 'Build complete' | ./build/sweetbar -s -l '' -c status -r ''
```

## Install

Run `make install PREFIX="$HOME/.local"` and add `$HOME/.local/bin` to
`PATH`. Repeat the install after rebuilding. To remove the installed copy,
run `make uninstall PREFIX="$HOME/.local"`.

## Tests

`make check` exercises the default layout, input, rendering, click actions
and installation. `make check-asan` runs the unit tests with AddressSanitizer
and UndefinedBehaviorSanitizer.

## License

[MIT](LICENSE). The [Wayland protocols](protocol/) retain their original notices.
