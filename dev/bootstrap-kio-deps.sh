#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps-kio"
pkgs="$deps/pkgs"
mkdir -p "$pkgs"
cd "$pkgs"

packages=(
  libkf6kio-dev libkf6kiocore6
  libkf6coreaddons-dev libkf6coreaddons6
)

apt download "${packages[@]}"
for deb in *.deb; do
  dpkg-deb -x "$deb" "$deps"
done

echo "Private KIO headers prepared in $deps"