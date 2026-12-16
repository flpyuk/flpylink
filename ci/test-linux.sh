#!/usr/bin/env bash
# Keep the PKGBUILD and Debian entry point; both use the same test inventory as macOS.
set -euo pipefail
exec python3 -B "$(dirname "$0")/native_tests.py" linux "${1:?expected a CMake build directory}"
