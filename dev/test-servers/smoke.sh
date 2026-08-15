#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/../.." && pwd)"
profile_dir="${XDG_DATA_HOME:-$HOME/.local/share}/remmina"
smoke="$repo/build-qt/remote-session-smoke-test"

[[ -x "$smoke" ]] || { echo "Run dev/build-qt.sh first." >&2; exit 2; }

QT_QPA_PLATFORM=offscreen "$smoke" VNC \
  "$profile_dir/remmina-qt-test-vnc.remmina"
QT_QPA_PLATFORM=offscreen "$smoke" RDP \
  "$profile_dir/remmina-qt-test-rdp.remmina"
