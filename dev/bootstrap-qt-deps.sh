#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps-qt"
pkgs="$deps/pkgs"
mkdir -p "$pkgs"
cd "$pkgs"

packages=(
  qt6-base-dev qt6-base-dev-tools
  qmake6 qmake6-bin libvulkan-dev
  libqt6core6t64 libqt6gui6
  libqt6widgets6 libqt6network6 libqt6dbus6
)

apt download "${packages[@]}"
for deb in *.deb; do
  dpkg-deb -x "$deb" "$deps"
done

mkdir -p "$deps/usr/bin"
ln -sf /usr/bin/qtpaths6 "$deps/usr/bin/x86_64-linux-gnu-qtpaths6"
echo "Qt development dependencies prepared in $deps"

"$repo/dev/bootstrap-kio-deps.sh"
"$repo/dev/bootstrap-terminal-deps.sh"
"$repo/dev/bootstrap-secret-deps.sh"
