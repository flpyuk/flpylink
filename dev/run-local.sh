#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"

runtime="$repo/.run"
mkdir -p "$runtime/config" "$runtime/cache" "$runtime/data"
export XDG_CONFIG_HOME="$runtime/config"
export XDG_CACHE_HOME="$runtime/cache"
export XDG_DATA_HOME="$runtime/data"
export LD_LIBRARY_PATH="$repo/.deps/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

exec dbus-run-session -- "$repo/build-modern/src/remmina" --no-tray-icon "$@"
