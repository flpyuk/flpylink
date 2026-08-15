#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
binary="$repo/build-qt/remmina-qt"

if [[ ! -x "$binary" ]]; then
  "$repo/dev/build-qt.sh"
fi

if ! locale charmap 2>/dev/null | grep -qi 'UTF-8'; then
  export LC_ALL=C.UTF-8
fi

backend="${REMMINA_BACKEND:-/usr/bin/remmina}"
exec "$binary" --backend "$backend" "$@"
