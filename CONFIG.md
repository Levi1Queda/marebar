# Configuring sweetbar

Run `./build/sweetbar -h` to list the options. Flags override the compiled
defaults for one run. The first build copies [config.def.h](config.def.h)
to `config.h`. Edit `cfg` in that local file, run `make` and restart the bar.
Neither `make clean` nor a rebuild overwrites your changes. If you run an
installed copy, reinstall with the same `PREFIX` first.

## Layout

Each region takes a comma-separated list with no spaces. Items appear in
list order. Each module can appear only once across all three regions.

```c
.layout = {
    [Left]   = "areas,menu,colunas",
    [Center] = "",
    [Right]  = "status,relogio",
},
```

Use `-l`, `-c` and `-r` to replace individual lists. Pass `''` to empty a
region. When moving the clock to the center, remove it from the right in
the same command.

```sh
./build/sweetbar -c relogio -r status,bateria
```

Module names are in Portuguese and are case-sensitive.

| Module | Behavior |
| --- | --- |
| `areas` | Lists workspaces for the output via `ext-workspace-v1`. Click to activate. |
| `menu` | Shows `.title` (`[]=`). Left-click runs `.menu` and right-click runs `.terminal`. |
| `colunas` | Shows the focused column and total, such as `2/3`. Scroll to focus a neighbor. Clicks work as on `menu`. |
| `status` | Shows the latest line of standard input. Left-click runs `.custom` if set. |
| `rede` | Reports physical link state as `wifi`, `cabo` (wired) or `offline`. Left-click runs `.network`. |
| `bateria` | Shows the first battery with a readable capacity. Highlights at or below 25% when not charging. Hidden if unavailable. |
| `relogio` | Click to toggle between the two time formats in `.clock`. |

## Geometry

```sh
./build/sweetbar -b -H 24 -m 8 -g 4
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

## Fonts and colors

`.font` accepts a Fontconfig pattern. The default is `monospace:pixelsize=13`.
Use `-f` for the font and `-L` for the menu label. Write colors as `0xRRGGBB`
in C and as six hex digits on the command line.

```sh
./build/sweetbar -f 'monospace:pixelsize=14' -L menu -A 005577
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

`./build/sweetbar -T '%H:%M:%S'` changes the first format and sets `.tick`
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
printf '%s\\n' 'Build complete' | ./build/sweetbar -s -l '' -c status -r ''
```

The bar reads up to 1023 bytes of literal text per line. It does not execute
input or interpret markup. An empty line clears the label. Closing the pipe
leaves the last line visible. Long labels are clipped to preserve later
modules in the same region.

## Session integration

- Send `SIGUSR1` to the bar to toggle visibility and free or restore reserved
  space. Send `SIGHUP` to refresh network and battery readings.
- `SWEETWL_COLUMNS` names a FIFO carrying `index total` pairs, one per line.
  All outputs show the same counter. Scroll events send `SIGUSR1` or
  `SIGUSR2` to the process identified by `SWEETWL_PID`.
