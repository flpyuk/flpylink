#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps-secret"
pkgs="$deps/pkgs"
mkdir -p "$pkgs"
cd "$pkgs"

rm -f ./*.deb
apt download libsecret-1-dev libsecret-1-0
for deb in ./*.deb; do
  dpkg-deb -x "$deb" "$deps"
done

echo "libsecret development files prepared in $deps"
