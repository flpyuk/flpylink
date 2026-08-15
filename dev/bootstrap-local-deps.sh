#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps"
pkgs="$deps/pkgs"
mkdir -p "$pkgs"
cd "$pkgs"

packages=(
  libsodium-dev libsodium26
  libssh-dev libssh-4
  libjson-glib-dev libjson-glib-1.0-0
  libcurl4-openssl-dev libcurl4t64
  libssl-dev libssl3t64
  freerdp3-dev libwinpr3-dev
  libwinpr3-3 libfreerdp3-3 libfreerdp-client3-3 winpr-utils
)

apt download "${packages[@]}"
for deb in *.deb; do
  dpkg-deb -x "$deb" "$deps"
done

pcdir="$deps/usr/lib/x86_64-linux-gnu/pkgconfig"
if [[ -d "$pcdir" ]]; then
  while IFS= read -r -d '' pc; do
    sed -i "s|^prefix=/usr$|prefix=$deps/usr|" "$pc"
  done < <(find "$pcdir" -maxdepth 1 -name '*.pc' -print0)
fi

echo "Local dependencies prepared in $deps"
