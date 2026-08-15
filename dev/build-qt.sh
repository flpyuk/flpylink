#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps-qt/usr"
build="$repo/build-qt"

if [[ ! -d "$deps/lib/x86_64-linux-gnu/cmake/Qt6" ]]; then
  echo "Qt private dependencies are missing. Run dev/bootstrap-qt-deps.sh first." >&2
  exit 1
fi

cmake -S "$repo/qt" -B "$build" \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH="$deps"

cmake --build "$build" -j"$(nproc)"
echo "Built: $build/remmina-qt"
