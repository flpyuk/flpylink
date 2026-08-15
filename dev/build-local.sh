#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps/usr"
build="$repo/build-modern"
export PKG_CONFIG_PATH="$deps/lib/x86_64-linux-gnu/pkgconfig"

cmake -S "$repo" -B "$build" \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH="$deps" \
  -DCMAKE_LIBRARY_PATH="$deps/lib/x86_64-linux-gnu" \
  -DCMAKE_INCLUDE_PATH="$deps/include" \
  -DREMMINA_RUNTIME_PLUGINDIR="$repo/.run/plugins" \
  -DWITH_GCRYPT=OFF -DWITH_AVAHI=OFF -DWITH_FREERDP3=ON -DWITH_CUPS=OFF \
  -DWITH_LIBVNCSERVER=OFF -DWITH_SPICE=OFF \
  -DWITH_LIBSECRET=OFF -DHAVE_LIBAPPINDICATOR=OFF \
  -DWITH_VTE=OFF -DWITH_WWW=OFF -DWITH_PYTHONLIBS=OFF \
  -DWITH_TRANSLATIONS=OFF -DWITH_NEWS=OFF -DWITH_STATS=OFF \
  -DWITH_TIP=OFF -DWITH_MANPAGES=OFF -DWITH_ICON_CACHE=OFF \
  -DWITH_UPDATE_DESKTOP_DB=OFF

cmake --build "$build" -j"$(nproc)"
mkdir -p "$repo/.run/plugins"
find "$build/plugins" -type f -name 'remmina-plugin-*.so' -exec ln -sf {} "$repo/.run/plugins/" \;
echo "Built: $build/src/remmina"
