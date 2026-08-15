#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps-terminal"
pkgs="$deps/pkgs"
mkdir -p "$pkgs"
cd "$pkgs"

packages=(libqtermwidget-dev libqtermwidget6-2 qtermwidget-data)
apt download "${packages[@]}"
for deb in *.deb; do
  dpkg-deb -x "$deb" "$deps"
done

echo "QTermWidget dependencies prepared in $deps"
