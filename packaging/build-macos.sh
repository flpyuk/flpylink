#!/usr/bin/env bash
# Build the native app, test it after moving, and generate an internal DMG.
# This script never pushes a tag, publishes a release or uses a signing identity.
set -euo pipefail
[[ "$(uname -s)" == Darwin ]] || { echo "A real macOS build machine is required" >&2; exit 2; }
arch="$(uname -m)"
case "$arch" in arm64|x86_64) ;; *) echo "Unsupported macOS architecture: $arch" >&2; exit 2;; esac
repo="$(cd "$(dirname "$0")/.." && pwd)"
prefix="${FLPYLINK_MACOS_PREFIX:?Point to a native Qt 6/KF6/QTermWidget dependency prefix}"
prefix="$(cd "$prefix" && pwd -P)"
out="${1:-$repo/dist/macos-$arch}"
mkdir -p "$out"
out="$(cd "$out" && pwd -P)"
state="$(mktemp -d)"
trap 'rm -rf -- "$state"' EXIT
build="$state/build"
app="$state/stage/FlpyLink.app"
export PATH="$prefix/bin:/usr/bin:/bin:/usr/sbin:/sbin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig:$prefix/share/pkgconfig:${PKG_CONFIG_PATH:-}"
export QT_QPA_PLATFORM=offscreen
export LC_ALL=en_US.UTF-8
export PYTHONNOUSERSITE=1
fail() { echo "macOS build: $*" >&2; exit 1; }

# A DMG is always internal. Do not mix stale images or mislabel uncommitted code.
[[ -z "$(ls -A "$out")" ]] || fail "choose an empty output directory"
[[ -z "$(git -C "$repo" status --porcelain --untracked-files=normal)" ]] || fail "commit all source changes first"
commit="$(git -C "$repo" rev-parse HEAD)"
unset FLPYLINK_PREVIEW_NUMBER

tool() {
    local f
    for f in "$prefix/bin/$1" "$prefix/libexec/$1" "$prefix/libexec/qt6/$1" "$prefix/libexec/kf6/$1"; do
        if [[ -x "$f" ]]; then printf '%s\n' "$f"; return; fi
    done
    fail "missing $1 under $prefix"
}
macdeploy="$(tool macdeployqt)"
if [[ -x "$prefix/bin/qtpaths6" ]]; then qtpaths="$prefix/bin/qtpaths6"; else qtpaths="$(tool qtpaths)"; fi
qt_plugins="$("$qtpaths" --query QT_INSTALL_PLUGINS)"
plugin_roots=("$qt_plugins" "$prefix/plugins" "$prefix/lib/plugins" "$prefix/libexec/qt6/plugins")
plugin() {
    local relative="$1" root
    shift
    for root in "${plugin_roots[@]}"; do
        [[ "$root" == "$prefix/"* && -d "$root/$relative" ]] || continue
        local name extension file
        for name in "$@"; do
            for extension in dylib so; do
                file="$root/$relative/$name.$extension"
                if [[ -f "$file" ]]; then printf '%s\n' "$file"; return; fi
            done
        done
    done
    fail "missing installed Qt/KIO plugin $relative: $*"
}
daemon="$(tool dbus-daemon)"
worker="$(tool kioworker)"
lftp="${FLPYLINK_MACOS_LFTP:-$(command -v lftp || true)}"
[[ -n "$lftp" && -x "$lftp" ]] || fail "missing native lftp; cannot ship the parallel transfer feature"

cmake -S "$repo/qt" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$arch" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCMAKE_PREFIX_PATH="$prefix" \
    -DREMMINA_KIO_DEPS=/nonexistent -DREMMINA_QTERMWIDGET_DEPS=/nonexistent \
    -DREMMINA_FREERDP_DEPS=/nonexistent -DREMMINA_VNC_DEPS=/nonexistent \
    -DFLPYLINK_MACOS_DISTRIBUTION=ON -DBUILD_TESTING=ON
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
dbusrun="$(tool dbus-run-session)"
"$dbusrun" --config-file="$repo/qt/tests/isolated-wallet-bus.conf" -- \
    ctest --test-dir "$build" -R '^(sshagent-password-sftp-isolation|sshagent-private-session-reuse|flpylink-mcp-live-file-tabs|remmina-mcp-stdio|flpylink-mcp-subcommand|remmina-mcp-remote-operations|remote-file-sftp-only-and-ftp-modes|sessionwindow-groups-ssh-tabs|sessionworkspace-ssh-files|sftp-listing-animation-empty-cache|terminal-keyboard-semantics|ssh-askpass-in-window-dialog|remmina-mcp-shared-gui-session(-fontless)?|profileeditor-protocol-tabs|selection-transition-does-not-crash)$' \
        --output-on-failure --no-tests=error
# Do not let CMake quietly drop a foundational test.
for test in flpylink-mcp-live-file-tabs remmina-mcp-stdio flpylink-mcp-subcommand \
            sessionworkspace-ssh-files sftp-listing-animation-empty-cache \
            ssh-askpass-in-window-dialog remmina-mcp-shared-gui-session; do
    ctest --test-dir "$build" -N -R "^${test}$" | grep -Eq 'Total Tests: 1$' || fail "missing $test"
done

if [[ "${GITHUB_ACTIONS:-}" == true && "${RUNNER_ENVIRONMENT:-}" == github-hosted ]]; then
    bash "$repo/ci/macos-loopback.sh" "$build/sftp-listing-ui-test"
fi

cmake --install "$build" --prefix "$state/stage"
mv "$state/stage/remmina-qt.app" "$app"
bin="$app/Contents/MacOS"
plugins="$app/Contents/PlugIns/kf6/kio"
resources="$app/Contents/Resources"
platforms="$app/Contents/PlugIns/platforms"
mkdir -p "$resources" "$plugins" "$platforms"
ln -s remmina-qt "$bin/flpylink"
offscreen="$(plugin platforms libqoffscreen qoffscreen)"
cp -L "$offscreen" "$platforms/libqoffscreen.dylib"
cp -L "$daemon" "$bin/dbus-daemon"
cp -L "$worker" "$bin/kioworker"
cp -L "$lftp" "$bin/lftp"
cp "$repo/packaging/flpylink-bus.conf" "$resources/"
cp "$repo/LICENSE" "$resources/FlpyLink-LICENSE.txt"
cp "$repo/docs/MCP.md" "$resources/MCP.md"
printf 'commit=%s\n' "$commit" > "$resources/flpylink-source.txt"

icons="$state/FlpyLink.iconset"
mkdir -p "$icons"
for n in 16 32 128 256 512; do
    sips -z "$n" "$n" "$repo/qt/branding/flpylink.png" --out "$icons/icon_${n}x${n}.png" >/dev/null
    sips -z "$((n*2))" "$((n*2))" "$repo/qt/branding/flpylink.png" --out "$icons/icon_${n}x${n}@2x.png" >/dev/null
done
iconutil -c icns "$icons" -o "$resources/FlpyLink.icns"
/usr/libexec/PlistBuddy -c 'Add :LSMinimumSystemVersion string 15.0' "$app/Contents/Info.plist"
for name in file ftp sftp; do
    # Frameworks installs kio_ftp; kio-extras currently gives kio_sftp the
    # OUTPUT_NAME sftp. Select only from the installed Qt plugin directories.
    worker_plugin="$(plugin kf6/kio "kio_$name" "libkio_$name" "$name" "lib$name")"
    cp -L "$worker_plugin" "$plugins/"
done
for name in kb-layouts color-schemes; do
    source="$prefix/share/qtermwidget6/$name"
    [[ -d "$source" ]] || fail "missing QTermWidget $name"
    cp -R "$source" "$bin/"
    cp -R "$source" "$resources/"
done

# Ask Qt to deploy dependency closure for the main process, helpers and KIO
# plugins. The independent Mach-O audit below refuses unresolved dev paths.
flags=()
for f in "$bin/"{dbus-daemon,kioworker,lftp,remmina-qt-mcp,remmina-qt-askpass} "$plugins/"* "$platforms/libqoffscreen.dylib"; do
    flags+=("-executable=$f")
done
"$macdeploy" "$app" -always-overwrite -no-strip -libpath="$prefix/lib" "${flags[@]}"
test -f "$app/Contents/PlugIns/platforms/libqcocoa.dylib" || fail "Cocoa platform plugin missing"
# Craft QtDBus may resolve libdbus by name at runtime, invisible to otool.
# Require the client library as well as dbus-daemon. The clean-runtime
# smoke below is authoritative about whether Qt can actually load it.
compgen -G "$app/Contents/Frameworks/libdbus-1*.dylib" >/dev/null ||
    fail "libdbus-1 client is missing; QtDBus and bundled dbus-daemon must share a deployed native library"
python3 "$repo/packaging/verify-macos-macho.py" "$app" "$arch"

# Internal testing on Apple Silicon needs ad hoc signatures after modifying
# Mach-O load commands. This is not a Developer ID signature or notarization.
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
mkdir "$state/Relocated App"
mv "$app" "$state/Relocated App/FlpyLink.app"
app="$state/Relocated App/FlpyLink.app"
bash "$repo/packaging/verify-macos-app.sh" "$app"

version="$(sed -n 's/^project(RemminaQtShell VERSION \([^ ]*\).*/\1/p' "$repo/qt/CMakeLists.txt")"
dmg="FlpyLink-$version-macos-$arch-internal.dmg"
stage="$(dirname "$app")"
ln -s /Applications "$stage/Applications"
hdiutil create -quiet -volname FlpyLink -format UDZO -srcfolder "$stage" "$state/$dmg"
hdiutil verify "$state/$dmg"
mv "$state/$dmg" "$out/"
(cd "$out" && shasum -a 256 "$dmg" > "$dmg.sha256" && shasum -a 256 -c "$dmg.sha256")
[[ "$(git -C "$repo" rev-parse HEAD)" == "$commit" ]] || fail "source changed during build"
git -C "$repo" diff --quiet "$commit" -- || fail "tracked files changed during build"
python3 "$repo/ci/release.py" record-macos "$out" "$arch"
printf '%s\n' "$out/$dmg"
