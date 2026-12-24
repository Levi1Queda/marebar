<img align="right" src="assets/icon.png" width="64" alt="">

# marebar

A configurable Wayland bar written in C11. Arrange modules on the left,
center and right of each output. Pick a font and colors, bind clicks to
shell commands or pipe in text from your own program.

![One possible layout with workspaces, a column counter and a clock](assets/marebar.png)

The capsule above is part of the [Ondas profile for Maré](https://github.com/Levi1Queda/mare/tree/main/rice/ondas). Edit `config.h` or use command-line flags to arrange the modules.

## Build

On Linux, install a C11 compiler, GNU Make, `pkg-config`, `wayland-scanner`,
`wayland-protocols` with `ext-workspace-v1` and the development files for
`wayland-client`, `wayland-cursor`, `fontconfig` and `freetype2`.

```sh
git clone https://github.com/Levi1Queda/marebar.git
cd marebar
make
./build/marebar
```

Run inside a Wayland session with `swc_panel` or `wlr-layer-shell` v3 or later.

## Configure

For a 26 px bottom bar with workspaces on the left, a centered clock and
network and battery indicators on the right, run

```sh
./build/marebar -b -H 26 -m 8 -g 4 -B 161821 -F d8dee9 -A 405a78 \
    -l workspaces -c clock -r network,battery
```

Each list runs from left to right. Use each module once at most. Pass
`''` to leave a region empty. Flags apply only to that run.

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
Run `./build/marebar -h` for options or `./build/marebar -v` for the version.

Module names are case-sensitive.

| Module | Behavior |
| --- | --- |
| `workspaces` | Lists workspaces for the output via `ext-workspace-v1`. Click to activate. |
| `menu` | Shows `.title` (`[]=`). Left-click runs `.menu` and right-click runs `.terminal`. |
| `columns` | Shows the focused column and total, such as `2/3`. Scroll to focus a neighbor. Clicks work as on `menu`. |
| `status` | Shows the latest line of standard input. Left-click runs `.custom` if set. |
| `network` | Reports physical link state as `wifi`, `wired` or `offline`. Left-click runs `.network`. |
| `battery` | Shows the first battery with a readable capacity. Highlights at or below 25% when not charging. Hidden if unavailable. |
| `clock` | Click to toggle between the two time formats in `.clock`. |

## Geometry

```sh
./build/marebar -b -H 24 -m 8 -g 4
```

This places a 24 px bar at the bottom with 8 px side margins and a 4 px
gap from the bottom edge. The default reserved height includes the gap.

| Field | Default | Flag | Meaning |
| --- | --- | --- | --- |
| `.top` | `true` | `-t`, `-b` | Top or bottom edge |
| `.reserve` | `true` | `-n` | Disable space reservation with `-n` |
| `.height` | 20 | `-H` | Bar height in pixels, 4 to 512 |
| `.margin` | 0 | `-m` | Margin on each side |
| `.gap` | 0 | `-g` | Distance from the chosen edge |
| `.padding` | 6 | — | Horizontal padding on each side of a label |
| `.space_padding` | 6 | — | Horizontal padding for workspace names |

Use `-C` or set `.capsule = true` to gather the modules from all three
zones into a centered capsule with transparent sides. The bar still
reserves space along its full edge.

## Fonts and colors

`.font` accepts a Fontconfig pattern. The default is `monospace:pixelsize=13`.
Scalable and monochrome bitmap faces are supported. Use `-f` for the font
and `-L` for the menu label. Write colors as `0xRRGGBB`
in C and as six hex digits on the command line.

```sh
./build/marebar -f 'monospace:pixelsize=14' -L menu -A 005577
```

| Field | Default | Flag | Used for |
| --- | --- | --- | --- |
| `.bg` | `0x222222` | `-B` | Background |
| `.fg` | `0xbbbbbb` | `-F` | Text |
| `.muted` | `0xbbbbbb` | — | Inactive workspaces |
| `.accent` | `0x005577` | `-A` | Active workspace and alerts |
| `.selected` | `0xeeeeee` | — | Text on the accent background |
| `.hover` | `0x444444` | — | Hover background |

## Refresh intervals

`.clock` takes two `strftime` formats. To show seconds in both views, change
`.tick` from 60 seconds to 1.

```c
.clock = { "%H:%M:%S", "%d.%m  %H:%M:%S" },
.tick = 1,
```

`./build/marebar -T '%H:%M:%S'` changes the first format and sets `.tick`
to 1. Network and battery readings run only when enabled. Set `.interval`
to change their 15-second refresh period.

## Click commands

Each command runs through `/bin/sh -c`. Set a field to `NULL` to disable the
action. These programs are only needed when you click their modules.

```c
.menu = "fuzzel",
.terminal = "foot",
.network = "nm-connection-editor",
.custom = NULL,
```

## External text

Enable `-s` or set `.stdin_status = true` and put `status` in one region.
To display a single centered message, run

```sh
printf '%s\n' 'Build complete' | ./build/marebar -s -l '' -c status -r ''
```

The bar reads up to 1023 bytes of literal text per line. It does not execute
input or interpret markup. An empty line clears the label. Closing the pipe
leaves the last line visible. Long labels are clipped to preserve later
modules in the same region.

## Session integration

- Send `SIGUSR1` to the bar to toggle visibility and free or restore reserved
  space. Send `SIGHUP` to refresh network and battery readings.
- `MARE_COLUMNS` names a FIFO carrying `index total` pairs, one per line.
  The bar retries when the FIFO is missing or its writer disconnects.
  All outputs show the same counter. Scroll events send `SIGUSR1` or
  `SIGUSR2` to the process identified by `MARE_PID`.

## Install

Run `make install PREFIX="$HOME/.local"` and add `$HOME/.local/bin` to
`PATH`. Repeat the install after rebuilding. To remove the installed copy,
run `make uninstall PREFIX="$HOME/.local"`.

## License

[MIT](LICENSE). The [Wayland protocols](protocol/) retain their original notices.
