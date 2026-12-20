#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
root="$tmp/test root"
prefix="$root/usr"
stage() {
    "${MAKE:-make}" -s DESTDIR="$root" PREFIX=/usr "$@"
}
stage install
cmp build/sweetbar "$prefix/bin/sweetbar"
test -x "$prefix/bin/sweetbar"
cmp LICENSE "$prefix/share/licenses/sweetbar/LICENSE"
test "$(find "$prefix" -type f | wc -l)" -eq 2
stage uninstall
test ! -e "$prefix/bin/sweetbar"
test ! -e "$prefix/share/licenses/sweetbar/LICENSE"
echo 'OK — instalação e remoção em diretório temporário'
