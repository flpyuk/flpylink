#!/usr/bin/env bash
# Optional Linux smoke test. Only Weston sees the private X server. No keys
# may be sent before both isolated displays and the synthetic seat are ready.
set -euo pipefail
umask 077
skip() { printf 'Wayland fixture unavailable: %s\n' "$*" >&2; exit 77; }
(( $# >= 1 && $# <= 2 )) || { echo "usage: $0 build-dir [new-screenshot-dir]" >&2; exit 2; }
[[ "$(id -u)" != 0 ]] || skip 'use a non-root account'
for tool in bwrap dbus-run-session python3 getent timeout xauth xdpyinfo xdotool wayland-info awk; do
    command -v "$tool" >/dev/null || skip "$tool"
done
if [[ ! -v FLPYLINK_TEST_XVFB ]]; then
    FLPYLINK_TEST_XVFB="$(command -v Xvfb)" || skip Xvfb
fi
[[ -x "$FLPYLINK_TEST_XVFB" ]] || skip 'missing Xvfb executable'
bwrap --unshare-net --unshare-pid --ro-bind / / -- true 2>/dev/null || skip 'user namespaces'
home="$(getent passwd "$(id -u)" | cut -d: -f6)"
[[ -d "$home" && "$home" != / ]] || skip 'cannot mask the real home'
build="$(realpath "$1")"
if (( $# == 2 )); then
    [[ ! -e "$2" && ! -L "$2" ]] || { echo 'Choose a new screenshot directory' >&2; exit 2; }
fi
temp="$(mktemp -d "$build/wayland.XXXXXXXX")"
trap 'rm -rf -- "$temp"' EXIT
mkdir -p "$temp"/{client,home,runtime,shots}
for name in remmina-qt remmina-qt-mcp remmina-qt-askpass remotetexteditor-test; do
    install -m755 "$build/$name" "$temp/client/$name"
done
if [[ -d "$build/kf6" ]]; then cp -R "$build/kf6" "$temp/client/"; fi
cp "$(dirname "$0")/isolated-wallet-bus.conf" "$temp/bus.conf"
install -m755 "$FLPYLINK_TEST_XVFB" "$temp/Xvfb"
modules=()
if [[ -v FLPYLINK_TEST_WESTON_PREFIX ]]; then
    [[ -x "$FLPYLINK_TEST_WESTON_PREFIX/bin/weston" ]] || skip 'missing Weston executable'
    modules=(--ro-bind "$(realpath "$FLPYLINK_TEST_WESTON_PREFIX")" /tmp/weston)
else
    command -v weston >/dev/null || skip weston
fi
cat >"$temp/exercise.sh" <<'GUEST'
set -euo pipefail
ulimit -c 0
test "$XDG_RUNTIME_DIR" = /tmp/fixture/runtime
test ! -e /dev/dri && test ! -e /run/user
mkdir -p /tmp/.X11-unix
export DISPLAY=:71 XAUTHORITY="$XDG_RUNTIME_DIR/Xauthority"
touch "$XAUTHORITY"
xauth add :71 MIT-MAGIC-COOKIE-1 "$(od -An -N16 -tx1 /dev/urandom | tr -d ' ')"
./Xvfb :71 -extension GLX -screen 0 1960x1250x24 -dpi 96 -auth "$XAUTHORITY" -nolisten tcp -noreset >x.log 2>&1 &
server=$!
cleanup() {
    if [[ -v gui ]]; then kill "$gui" 2>/dev/null || true; fi
    if [[ -v compositor ]]; then kill "$compositor" 2>/dev/null || true; fi
    kill "$server" 2>/dev/null || true
    wait || true
}
trap cleanup EXIT
for n in {1..100}; do if xdpyinfo >/dev/null 2>&1; then break; fi; sleep .04; done
xdpyinfo >/dev/null
# Avoid Weston’s on-screen keyboard covering the test on a desktop seat.
printf '[shell]\nlocking=false\npanel-position=none\nanimation=none\n\n[input-method]\npath=\n' >weston.ini
(
    if [[ -x /tmp/weston/bin/weston ]]; then
        export PATH="/tmp/weston/bin:/usr/bin" LD_LIBRARY_PATH=/tmp/weston/lib:/tmp/weston/lib/weston
        export WESTON_DATA_DIR=/tmp/weston/share/weston
        WESTON_MODULE_MAP="$(for file in /tmp/weston/lib/{libweston-*,weston}/*.so /tmp/weston/lib/weston/weston-*; do
            if test -f "$file"; then printf '%s=%s;' "$(basename "$file")" "$file"; fi
        done)"
        export WESTON_MODULE_MAP
    fi
    exec weston --backend=x11 --renderer=pixman --shell=desktop --width=1920 --height=1200 \
        --scale=1 --socket=flpy-screen --config=/tmp/fixture/weston.ini --idle-time=0
) >weston.log 2>&1 &
compositor=$!
export WAYLAND_DISPLAY=flpy-screen
for n in {1..100}; do
    if test -S "$XDG_RUNTIME_DIR/flpy-screen" && wayland-info >display.log 2>&1; then break; fi
    kill -0 "$compositor"
    sleep .04
done
grep -q 'keyboard' display.log
kill -0 "$server" "$compositor"
xdotool mousemove 820 560
outer="$(xdotool getmouselocation --shell | sed -n 's/^WINDOW=//p')"
test -n "$outer" && test "$outer" != 0
xdotool windowfocus --sync "$outer"
export QT_QPA_PLATFORM=wayland QT_SCALE_FACTOR_ROUNDING_POLICY=PassThrough
# Keep the synthetic keyboard outside the Qt process. An XCB fallback would
# have no DISPLAY and could not satisfy the Wayland toplevel assertions.
wait_for_title() {
    for n in {1..100}; do
        if grep -F 'xdg_toplevel' gui.log | grep -F 'set_title(' | grep -F "$1" >/dev/null; then return; fi
        kill -0 "$gui"
        sleep .04
    done
    echo "Missing native Wayland title: $1" >&2
    exit 1
}
wait_for_keyboard() {
    # Seeing a title is not enough: configure, paint and seat focus are separate
    # compositor events. Wait for the next surface before sending its shortcut.
    for n in {1..100}; do
        if awk '/wl_keyboard.*\.enter\(/ {n++} END {exit n < wanted}' wanted="$1" gui.log; then return; fi
        kill -0 "$gui"
        sleep .04
    done
    echo "Missing native Wayland keyboard enter event $1" >&2
    exit 1
}
for scale in 1.25 1.50; do
    export QT_SCALE_FACTOR="$scale"
    env -u DISPLAY -u XAUTHORITY FLPYLINK_TEST_WORKSPACE_WIDTH=1050 FLPYLINK_TEST_WORKSPACE_FONT_PT=11 \
        FLPYLINK_TEST_TEXT_HUNKS_SHOT="/tmp/fixture/shots/wide-$scale.png" \
        FLPYLINK_TEST_TEXT_HUNKS_NARROW="/tmp/fixture/shots/narrow-$scale.png" \
        timeout 25 ./client/remotetexteditor-test
    python3 -IB - "$scale" <<'PY'
from pathlib import Path
import struct
import sys
scale = float(sys.argv[1])
for role, size in (("wide", (1050, 620)), ("narrow", (490, 650))):
    data = (Path("shots") / (role + "-" + sys.argv[1] + ".png")).read_bytes()
    if not data.startswith(b"\x89PNG\r\n\x1a\n") or data[-8:-4] != b"IEND":
        raise SystemExit("Missing or incomplete Qt image")
    actual = struct.unpack(">II", data[16:24])
    if any(abs(a - b * scale) > 2 for a, b in zip(actual, size)):
        raise SystemExit(f"Unexpected {role} image size at {scale}: {actual}")
PY
    env -u DISPLAY -u XAUTHORITY WAYLAND_DEBUG=client ./client/remmina-qt >gui.log 2>&1 &
    gui=$!
    wait_for_title 'FlpyLink'
    wait_for_keyboard 1
    xdotool key --clearmodifiers ctrl+n
    wait_for_title '新建连接'
    wait_for_keyboard 2
    xdotool key --clearmodifiers Escape
    wait_for_keyboard 3
    xdotool key --clearmodifiers ctrl+shift+m
    wait_for_title '活动会话'
    wait_for_keyboard 4
    grep -E 'wl_keyboard.*\.key\(' gui.log >/dev/null
    grep -E 'wl_surface.*\.commit\(' gui.log >/dev/null
    kill "$gui"
    wait "$gui" || [[ "$?" == 143 ]]
    unset gui
    echo "Wayland $scale: editor review, wide/narrow images, manager, connection dialog and activity shortcut passed"
done
GUEST

result=0
timeout 85 bwrap --die-with-parent --unshare-net --unshare-pid --unshare-ipc \
    --ro-bind / / --tmpfs /tmp --dev /dev --proc /proc --tmpfs /run \
    --bind "$temp" /tmp/fixture --bind "$temp/home" "$home" --chdir /tmp/fixture --clearenv \
    --setenv PATH /usr/bin --setenv HOME "$home" --setenv USER "$(id -un)" \
    --setenv XDG_RUNTIME_DIR /tmp/fixture/runtime --setenv LANG C.UTF-8 \
    --setenv XDG_CONFIG_HOME "$home/.config" --setenv XDG_DATA_HOME "$home/.local/share" \
    --setenv XDG_CACHE_HOME "$home/.cache" --setenv XDG_SESSION_TYPE wayland \
    --setenv LIBGL_ALWAYS_SOFTWARE true --setenv QT_QUICK_BACKEND software \
    "${modules[@]}" dbus-run-session --config-file=/tmp/fixture/bus.conf -- bash /tmp/fixture/exercise.sh || result=$?
if (( result )); then
    # Do not dump the raw Wayland protocol stream.
    tail -n 8 "$temp"/{x,weston}.log 2>/dev/null >&2 || true
    exit "$result"
fi
if (( $# == 2 )); then
    mkdir -- "$2"
    cp "$temp"/shots/*.png "$2/"
fi
