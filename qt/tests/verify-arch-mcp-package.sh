#!/usr/bin/env bash
# Verify public launchers and MCP protocol from an extracted Arch package.
set -euo pipefail

package="$(realpath "${1:?usage: $0 flpylink.pkg.tar.zst}")"
tests="$(cd "$(dirname "$0")" && pwd)"
state="$(mktemp -d)"
trap 'rm -rf -- "$state"' EXIT
mkdir "$state"/{extract,home,data,config,cache,runtime}
chmod 700 "$state/runtime"
bsdtar -xf "$package" -C "$state/extract"
bin="$state/extract/usr/bin"
test ! -e "$bin/flpylink-mcp" && test ! -L "$bin/flpylink-mcp" || {
    echo 'Unexpected removed MCP alias in package' >&2
    exit 1
}
test -x "$bin/flpylink"
test -x "$bin/remmina-qt"
test -x "$bin/remmina-qt-mcp"
test -f "$state/extract/usr/share/applications/uk.flpy.FlpyLink.desktop"
export HOME="$state/home" XDG_DATA_HOME="$state/data" XDG_CONFIG_HOME="$state/config"
export XDG_CACHE_HOME="$state/cache" XDG_RUNTIME_DIR="$state/runtime"
unset DISPLAY WAYLAND_DISPLAY QT_QPA_PLATFORM
python3 "$tests/mcp_stdio_test.py" "$bin/flpylink" mcp
python3 "$tests/mcp_stdio_test.py" "$bin/remmina-qt-mcp"
QT_QPA_PLATFORM=offscreen "$bin/flpylink" --version | grep -Eq '^FlpyLink [0-9]'
echo 'Verified Arch launchers: removed alias absent, both MCP launch modes and GUI version work'

