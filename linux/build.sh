#!/bin/bash
# Builds the editor and the command line into `build`. With --install, also puts them into the user's own programs and menu.
set -euo pipefail
root=$(dirname "$(dirname "$(readlink -f "$0")")")
tools=${TOOLS:-$root/../tools}
wgpu=$(readlink -m "${WGPU:-$tools/wgpu-native-29}")
version=$(sed -n 's/.*toolchain: "\(.*\)".*/\1/p' "$root/workspace.blood")
[ -d "$tools/blood-$version/bin" ] && PATH="$(readlink -f "$tools/blood-$version/bin"):$PATH"

fail() { echo "$1" >&2; exit 1; }
command -v blood > /dev/null || fail "Blood $version is missing. See linux/README.md."
[ -f "$wgpu/lib/libwgpu_native.a" ] || fail "wgpu-native 29 is missing from $wgpu. See linux/README.md."
if [ ! -x "$wgpu/bin/wgpu-clang" ]; then
    missing=
    for p in wayland-client:libwayland-dev xkbcommon:libxkbcommon-dev xcb:libxcb1-dev dbus-1:libdbus-1-dev freetype2:libfreetype-dev harfbuzz:libharfbuzz-dev fontconfig:libfontconfig-dev; do
        pkg-config --exists "${p%:*}" || missing="$missing ${p#*:}"
    done
    [ -z "$missing" ] || fail "Development packages are missing: sudo apt install$missing"
    mkdir -p "$wgpu/bin" "$wgpu/static"
    ln -sf ../lib/libwgpu_native.a "$wgpu/static/"
    install -m 755 "$root/linux/wgpu-clang" "$wgpu/bin/"
fi

export BLOOD_CC="$wgpu/bin/wgpu-clang"
cd "$root"
mkdir -p build
blood build app -o build/bloodpix
blood build cli -o build/bloodpix_cli
[ "${1:-}" = --install ] || exit 0

data=${XDG_DATA_HOME:-$HOME/.local/share}
install -Dm 755 -t "$HOME/.local/bin" build/bloodpix build/bloodpix_cli
install -Dm 644 linux/bloodpix.png "$data/icons/hicolor/256x256/apps/bloodpix.png"
install -Dm 644 linux/bloodpix-mime.xml "$data/mime/packages/bloodpix.xml"
mkdir -p "$data/applications"
# xdg-open doesn't find a program whose path is in quotes, so they're there only if the path needs them.
program=$HOME/.local/bin/bloodpix
case $program in *[!A-Za-z0-9_./-]*) program="\"$program\"" ;; esac
sed "s|^Exec=bloodpix|Exec=$program|" linux/bloodpix.desktop > "$data/applications/bloodpix.desktop"
command -v update-mime-database > /dev/null && update-mime-database "$data/mime"
command -v update-desktop-database > /dev/null && update-desktop-database "$data/applications"
echo "Installed into $HOME/.local"
