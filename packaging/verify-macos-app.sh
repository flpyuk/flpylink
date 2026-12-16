#!/usr/bin/env bash
# Run only against the relocated staged app, without the Craft or Brew PATH.
set -euo pipefail
app="${1:?expected relocated FlpyLink.app}"
repo="$(cd "$(dirname "$0")/.." && pwd)"
bin="$app/Contents/MacOS"
state="$(mktemp -d)"
daemon_pid=""
cleanup() {
    if [[ -n "$daemon_pid" ]]; then kill "$daemon_pid" 2>/dev/null || :; wait "$daemon_pid" 2>/dev/null || :; fi
    rm -rf -- "$state"
}
trap cleanup EXIT
mkdir -p "$state"/{home,cache,config,data}
export HOME="$state/home" XDG_CONFIG_HOME="$state/config" XDG_DATA_HOME="$state/data" XDG_CACHE_HOME="$state/cache"
export CFFIXED_USER_HOME="$HOME" QT_QPA_PLATFORM=offscreen PYTHONNOUSERSITE=1
unset PYTHONOPTIMIZE
unset DBUS_SESSION_BUS_ADDRESS DISPLAY WAYLAND_DISPLAY SSH_AUTH_SOCK QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH \
      DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH DYLD_FALLBACK_LIBRARY_PATH DYLD_FALLBACK_FRAMEWORK_PATH
export PATH="$bin:/usr/bin:/bin:/usr/sbin:/sbin"
python="$(/usr/bin/xcrun --find python3)"
[[ -x "$bin/flpylink" && "$bin/flpylink" -ef "$bin/remmina-qt" ]]
[[ -x "$bin/kioworker" && -x "$bin/dbus-daemon" && -x "$bin/lftp" ]]
[[ -x "$bin/remmina-qt-askpass" && -x "$bin/remmina-qt-mcp" ]]
[[ ! -e "$bin/flpylink-mcp" && ! -L "$bin/flpylink-mcp" ]]
"$bin/lftp" --version | grep -Eq '^LFTP \| Version [0-9]'
"$bin/dbus-daemon" --version | grep -F 'D-Bus Message Bus Daemon'
"$bin/remmina-qt-askpass" --backend-status | grep -Fx 'active=keychain'
version="$(sed -n 's/^project(RemminaQtShell VERSION \([^ ]*\).*/\1/p' "$repo/qt/CMakeLists.txt")"
[[ "$("$bin/flpylink" --version)" == "FlpyLink $version" ]]
# No inherited D-Bus address here: smoke the app's own bootstrap before
# switching the synthetic shared-GUI fixture to its separate clean bus.
"$bin/flpylink" --verify-macos-bundle | grep -Fx 'bus=ready ssh=ready file=ready ftp=ready sftp=ready'

# Both names from the moved DMG must work over stdio on a private session bus.
export FLPYLINK_PACKAGE_VERSION="$version"
export DBUS_SESSION_BUS_ADDRESS="unix:path=$state/bus"
"$bin/dbus-daemon" --config-file="$app/Contents/Resources/flpylink-bus.conf" \
    --address="$DBUS_SESSION_BUS_ADDRESS" --nofork >"$state/dbus.log" 2>&1 &
daemon_pid="$!"
for i in {1..50}; do
    [[ -S "$state/bus" ]] && break
    kill -0 "$daemon_pid" 2>/dev/null || break
    sleep 0.1
done
[[ -S "$state/bus" ]] || { cat "$state/dbus.log" >&2; exit 1; }
"$python" "$repo/qt/tests/mcp_stdio_test.py" "$bin/flpylink" mcp
"$python" "$repo/qt/tests/mcp_stdio_test.py" "$bin/remmina-qt-mcp"
"$python" "$repo/qt/tests/mcp_gui_integration_test.py" "$bin/remmina-qt" "$bin/remmina-qt-mcp"
"$python" "$repo/qt/tests/mcp_gui_integration_test.py" "$bin/remmina-qt" "$bin/flpylink" --mcp-subcommand
echo "Verified relocated macOS app and both MCP launch modes"
