#!/usr/bin/env bash
set -euo pipefail
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET SWAYSOCK SWEETWL_COLUMNS SWEETWL_PID
dir=$(mktemp -d /tmp/sweetbar-sway.XXXXXXXX)
export XDG_RUNTIME_DIR=$dir WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1
cleanup() {
    if (( $? )); then tail -n 60 "$dir"/{sway,bar}.log >&2 || :; fi
    if [[ -n ${bar:-} ]]; then kill "$bar" 2>/dev/null || :; fi
    if [[ -n ${server:-} ]]; then kill "$server" 2>/dev/null || :; fi
    wait || :
    rm -rf "$dir"
}
trap cleanup EXIT
cat > "$dir/config" <<'CONF'
output * mode 960x540
xwayland disable
CONF
sway -c "$dir/config" >"$dir/sway.log" 2>&1 &
server=$!
export SWAYSOCK="$dir/sway-ipc.$UID.$server.sock"
for i in {1..100}; do
    for socket in "$dir"/wayland-*; do
        if [[ -S $socket && -S $SWAYSOCK ]]; then
            export WAYLAND_DISPLAY=${socket##*/}
            break 2
        fi
    done
    sleep .05
done
: "${WAYLAND_DISPLAY:?Sway não iniciou}"
expect() {
    for i in {1..100}; do
        if [[ $(grep -Ec "$1" "$dir/bar.log" || :) -ge ${2:-1} ]]; then return; fi
        kill -0 "$bar" || break
        sleep .05
    done
    echo "Faltou evento $1" >&2
    exit 1
}
height() {
    for i in {1..100}; do
        if swaymsg -r -t get_workspaces | jq -e --argjson h "$1" 'any(.[]; .output == "HEADLESS-1" and .rect.height == $h)' >/dev/null; then return; fi
        sleep .05
    done
    echo "Altura disponível diferente de $1" >&2
    exit 1
}
WAYLAND_DEBUG=client "${1:-./build/sweetbar}" 2>"$dir/bar.log" &
bar=$!
expect 'set_margin\(0, 0, 0, 0\)'
expect 'configure\([0-9]+, 960, 20\)'
expect 'wl_region.*add\(0, 0, [0-9]+, 20\)'
height 520
swaymsg -q 'workspace number 3'
expect 'workspace_handle_v1.*name\("3"\)'
kill -USR1 "$bar"
height 540
kill -USR1 "$bar"
height 520
swaymsg -q 'output HEADLESS-1 mode 1280x720'
expect 'configure\([0-9]+, 1280, 20\)'
height 700
swaymsg -q create_output
expect 'get_layer_surface\(' 3
swaymsg -q 'output HEADLESS-2 unplug'
expect 'layer_surface_v1.*destroy\(' 2
kill -TERM "$bar"
wait "$bar"
bar=
echo "OK — Sway, áreas, reserva de espaço, visibilidade, redimensionamento e segundo monitor"
