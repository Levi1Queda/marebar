#!/usr/bin/env bash
set -euo pipefail
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET SWAYSOCK SWEETBAR
export XDG_RUNTIME_DIR=$(mktemp -d /tmp/sweetbar.XXXXXXXX)
export SWEETWL_TEST_DUAL=1 PATH="$PWD/build:$PATH"
log=$XDG_RUNTIME_DIR/log
cleanup() {
    if (( $? )); then tail -60 "$log" >&2; fi
    if [[ -n ${pid:-} ]]; then kill "$pid" 2>/dev/null || true; fi
    wait || true
    rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT
coproc SWC { WAYLAND_DEBUG=client exec "$1/build/headless" 2>"$log"; }
pid=$SWC_PID
expect() {
    for i in {1..80}; do
        if [[ $(grep -Ec "$1" "$log" || :) -ge $2 ]]; then return; fi
        sleep .05
    done
    echo "Faltou evento $1 ($2 vezes)" >&2
    exit 1
}
expect 'swc_panel.*docked\(960\)' 2
expect 'wl_surface.*enter\(wl_output' 2
expect 'workspace_enter\(' 18
expect "swc_panel.*\.dock\(0," 2
expect "set_strut\(20," 2
printf 'a2b9' >&"${SWC[1]}"
expect 'workspace_handle_v1.*state\(1\)' 4
bars=0
for child in $(cat "/proc/$pid/task/$pid/children"); do
    if [[ $(readlink "/proc/$child/exe") == "$PWD/build/sweetbar" ]]; then
        ((++bars))
    fi
done
[[ $bars == 1 && -p "$XDG_RUNTIME_DIR/sweetwl-$pid.fifo" ]]
printf v >&"${SWC[1]}"  # Super+B
expect 'set_strut\(0,' 2
expect 'wl_surface.*leave\(wl_output' 2
printf v >&"${SWC[1]}"
expect "set_strut\(20," 4
expect 'wl_surface.*enter\(wl_output' 4
printf E >&"${SWC[1]}"
wait "$pid"
[[ ! -e "$XDG_RUNTIME_DIR/sweetwl-$pid.fifo" ]]
pid=
echo "OK — início automático, dois monitores, áreas e Super+B"
