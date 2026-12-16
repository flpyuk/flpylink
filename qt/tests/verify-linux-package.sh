#!/usr/bin/env bash
# Same checks for a clean container install and an extracted package tree.
set -euo pipefail

tests="$(cd "$(dirname "$0")" && pwd)"
root="$(realpath "${1:?expected an install root or /}")"
prefix="${root%/}/usr"
bin="$prefix/bin"
lib="$prefix/libexec/remmina-qt"
desktop="$prefix/share/applications/uk.flpy.FlpyLink.desktop"
version="$(sed -n 's/^project(RemminaQtShell VERSION \([^ ]*\).*/\1/p' "$tests/../CMakeLists.txt")"
if [[ ${FLPYLINK_PREVIEW_NUMBER:-0} != 0 ]]; then version+="-rc.$FLPYLINK_PREVIEW_NUMBER"; fi
fail() { echo "Package verification failed: $*" >&2; exit 1; }

for name in flpylink remmina-qt remmina-qt-mcp; do
    target="$lib/remmina-qt"
    if [[ "$name" == remmina-qt-mcp ]]; then target="$lib/remmina-qt-mcp"; fi
    [[ -x "$bin/$name" && "$bin/$name" -ef "$target" ]] || fail "$name launcher"
done
[[ ! -e "$bin/flpylink-mcp" && ! -L "$bin/flpylink-mcp" ]] || fail "obsolete flpylink-mcp alias"
grep -Fxq 'Exec=flpylink %u' "$desktop" || fail "desktop launcher"
grep -Fxq 'Icon=uk.flpy.FlpyLink' "$desktop" || fail "desktop icon name"
[[ -s "$prefix/share/icons/hicolor/scalable/apps/uk.flpy.FlpyLink.svg" ]] || fail "missing icon"
for elf in "$lib/remmina-qt" "$lib/remmina-qt-mcp" "$lib/remmina-qt-askpass" \
           "$lib/kf6/kio/flpylink-sftp-auth.so"; do
    deps="$(LC_ALL=C ldd "$elf")" || fail "cannot inspect $elf"
    if [[ "$deps" == *"not found"* ]]; then fail "$elf: $deps"; fi
done

state="$(mktemp -d)"
trap 'rm -rf -- "$state"' EXIT
mkdir "$state"/{home,data,config,cache,runtime}
chmod 700 "$state/runtime"
export HOME="$state/home" XDG_DATA_HOME="$state/data" XDG_CONFIG_HOME="$state/config"
export XDG_CACHE_HOME="$state/cache" XDG_RUNTIME_DIR="$state/runtime"
unset DISPLAY WAYLAND_DISPLAY QT_QPA_PLATFORM DBUS_SESSION_BUS_ADDRESS PYTHONOPTIMIZE
actual="$(QT_QPA_PLATFORM=offscreen "$bin/flpylink" --version)"
[[ -n "$version" && "$actual" == "FlpyLink $version" ]] || fail "unexpected version: $actual"
if [[ -n "${FLPYLINK_SOURCE_COMMIT:-}" ]]; then
    printf 'commit=%s\nsource_date_epoch=%s\nversion=%s\n' \
        "$FLPYLINK_SOURCE_COMMIT" "${SOURCE_DATE_EPOCH:?expected build epoch}" "$version" |
        python3 -c 'from pathlib import Path; import sys
sys.exit(Path(sys.argv[1]).read_bytes() != sys.stdin.buffer.read())' \
        "$lib/flpylink-source.txt" || fail "wrong packaged revision"
fi
export FLPYLINK_PACKAGE_VERSION="$version"
python3 "$tests/mcp_stdio_test.py" "$bin/flpylink" mcp
python3 "$tests/mcp_stdio_test.py" "$bin/remmina-qt-mcp"
# Exercise the packaged executable pair, not the build directory. Never attach
# to a real desktop, activate its wallet, or contact a remote SSH endpoint.
command -v dbus-send >/dev/null || fail "install dbus-send for the hidden-host and attach test"
command -v dbus-run-session >/dev/null || fail "install dbus-run-session for the isolated GUI test"
dbus-run-session --config-file="$tests/isolated-wallet-bus.conf" -- \
    python3 "$tests/mcp_gui_integration_test.py" "$bin/flpylink" "$bin/flpylink" --mcp-subcommand
echo "$actual: package launchers, desktop icon, runtime dependencies, stdio and shared GUI sessions passed"
