<img align="right" src="assets/icon.png" width="64" alt="">

# marebar

A configurable Wayland bar written in C11. Arrange modules on the left,
center and right of each output. Pick a font and colors, bind clicks to
shell commands or pipe in text from your own program.

![One possible layout with workspaces, a column counter and a clock](assets/marebar.png)

The capsule above is part of the [Ondas profile for Maré](https://github.com/Levi1Queda/mare/tree/main/rice/ondas). Edit `config.h` or use command-line flags to arrange the modules.

## Build

On Linux or FreeBSD, install a C11 compiler, GNU Make, `pkg-config`, `wayland-scanner`,
`wayland-protocols` with `ext-workspace-v1` and the development files for
`wayland-client`, `wayland-cursor`, `fontconfig` and `freetype2`.

```sh
git clone https://github.com/Levi1Queda/marebar.git
cd marebar
make
./build/marebar
```

On FreeBSD, use `gmake` in place of `make` throughout. To install the build
requirements and run the tests on FreeBSD 15.2, use

```sh
pkg install gmake pkgconf wayland wayland-protocols fontconfig freetype2
gmake check
```

Marebar uses native evdev headers and a nonblocking pipe for signal delivery.
It does not link directly to `epoll-shim`. FreeBSD's Wayland package may
pull it in as a dependency.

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

For a compact capsule with an underlined active workspace and dots for the
others, try

![Marebar capsule with the second workspace active](assets/preview.png)

```sh
./build/marebar -C -H 30 -L apps --spacing 10 --workspace-padding 5 \
    --underline 2 --inactive-label '·' -B 152433 -F d7edff -A 53dfc1 \
    --muted 89a6bf --selected ffffff --hover 294157
```

Append `--check` to validate the layout, colors, clock formats and numeric
options without connecting to Wayland. It does not load fonts or run click commands.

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
| `network` | Reports link state as `wifi`, `wired` or `offline`. Left-click runs `.network`. |
| `battery` | Shows the first readable battery on Linux or aggregate ACPI charge on FreeBSD. Highlights at or below 25% when not charging. Hidden if unavailable. |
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
| `.padding` | 6 | `--padding` | Horizontal padding on each side of a label |
| `.space_padding` | 6 | `--workspace-padding` | Horizontal padding for workspace names |
| `.spacing` | 0 | `--spacing` | Gap between visible modules in a row |
| `.underline` | 0 | `--underline` | Active workspace underline thickness, or 0 for a filled background |

Padding and spacing accept 0 to 1024 px. Gaps ignore pointer input.
Workspaces stay together as one module. Use `--active-label` and
`--inactive-label` to replace their names with literal text. An empty label
hides that group. In `config.h`, set `.workspace_active` and
`.workspace_inactive` to strings or leave them at `NULL` for the original names.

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
| `.muted` | `0xbbbbbb` | `--muted` | Inactive workspaces |
| `.accent` | `0x005577` | `-A` | Active workspace and alerts |
| `.selected` | `0xeeeeee` | `--selected` | Active workspace and alert text |
| `.hover` | `0x444444` | `--hover` | Hover background |

## Refresh intervals

`.clock` takes two `strftime` formats. To show seconds in both views, change
`.tick` from 60 seconds to 1.

```c
.clock = { "%H:%M:%S", "%d.%m  %H:%M:%S" },
.tick = 1,
```

`-T` changes the first format and `--alt-time` changes the second.
Either sets a one-second refresh unless you supply `--tick` (1 to 60 seconds).
Both formats must be nonempty. Day and month names follow the time locale.
For a clock that switches to the date on click and wakes once a minute, use

```sh
./build/marebar -T '%H:%M' --alt-time '%Y-%m-%d' --tick 60
```

Network and battery readings run only when enabled. Set `.interval`
or pass `--interval` to change their 15-second refresh period.

Linux reads network and battery data from sysfs. FreeBSD checks link state
with `getifaddrs` and reads `hw.acpi.battery.life` and `hw.acpi.battery.state`
with `sysctlbyname`. No polling subprocesses are needed.

## Click commands

Each command runs through `/bin/sh -c`. Set a field to `NULL` or pass an
empty command to disable the action.

```c
.menu = "fuzzel",
.terminal = "foot",
.network = "nm-connection-editor",
.custom = NULL,
```

Override these fields at launch with `--menu-command`, `--terminal-command`,
`--network-command` and `--status-command`, respectively.

## External text

Enable `-s` or set `.stdin_status = true` and put `status` in one region.
To display a single centered message, run

```sh
printf '%s\n' 'Build complete' | ./build/marebar -s -l '' -c status -r ''
```

The bar reads up to 1023 bytes of literal text per line. It does not execute
input or interpret markup. An empty line clears the label. Closing the pipe
leaves the last line visible. Long status labels yield space to other modules
across the bar.

## Session integration

- Send `SIGUSR1` to the bar to toggle visibility and free or restore reserved
  space. Send `SIGHUP` to refresh network and battery readings.
- `MARE_COLUMNS` names a FIFO carrying `index total` pairs, one per line.
  The bar reconnects when the FIFO is recreated and retries if it is missing
  or its writer disconnects.
  All outputs show the same counter. Scroll events send `SIGUSR1` or
  `SIGUSR2` to the process identified by `MARE_PID`.

## Install

Run `make install PREFIX="$HOME/.local"` and add `$HOME/.local/bin` to
`PATH`. Repeat the install after rebuilding. To remove the installed copy,
run `make uninstall PREFIX="$HOME/.local"`.

## License

[MIT](LICENSE). The [Wayland protocols](protocol/) retain their original notices.
