#!/usr/bin/env bash
# Real KIO FTP round trip in a private loopback-only network namespace.
# No user profiles or real FTP credentials. pyftpdlib is a test dependency.
set -euo pipefail
umask 077
count="${FLPYLINK_TEST_TREE_FILES:-96}"
flat="${FLPYLINK_TEST_TREE_FLAT:-0}"
[[ "$count" =~ ^[1-9][0-9]{0,3}$ && "$count" -le 2000 && "$flat" =~ ^[01]$ ]] ||
    { echo "Expected 1..2000 files and FLPYLINK_TEST_TREE_FLAT=0 or 1" >&2; exit 2; }
build="$(realpath "$1")"
[[ -x "$build/sftp-listing-ui-test" && "$(id -u)" != 0 ]] || exit 77
for tool in bwrap dbus-run-session python3 getent; do
    command -v "$tool" >/dev/null || { echo "Missing isolated test tool: $tool" >&2; exit 77; }
done
bwrap --unshare-net --ro-bind / / -- true 2>/dev/null || { echo 'User namespaces unavailable' >&2; exit 77; }
home="$(getent passwd "$(id -u)" | cut -d: -f6)"
[[ -d "$home" && "$home" != / ]] || exit 77
data="$(mktemp -d "$build/ftp-transfers.XXXXXXXX")"
trap 'rm -rf -- "$data"' EXIT
mkdir -p "$data/home" "$data/remote/www/listing" "$data/runtime"
cp "$(dirname "$0")/isolated-wallet-bus.conf" "$data/bus.conf"
packages=()
if [[ -n "${FLPYLINK_TEST_FTP_SITE:-}" ]]; then
    [[ -d "$FLPYLINK_TEST_FTP_SITE/pyftpdlib" ]] || exit 77
    packages=(--ro-bind "$(realpath "$FLPYLINK_TEST_FTP_SITE")" /tmp/flpy-packages
              --setenv FLPYLINK_FIXTURE_PACKAGES 1)
fi

bwrap --unshare-net --ro-bind / / --tmpfs /tmp --dev /dev --proc /proc \
    --ro-bind "$build" /tmp/flpy-build --bind "$data" /tmp/flpy-fixture \
    --bind "$data/home" "$home" --tmpfs /run/user --chdir /tmp/flpy-fixture --clearenv \
    --setenv PATH /usr/bin --setenv HOME "$home" --setenv USER "$(id -un)" \
    --setenv XDG_RUNTIME_DIR /tmp/flpy-fixture/runtime --setenv LANG C.UTF-8 \
    --setenv FLPYLINK_TEST_PROXY "${FLPYLINK_TEST_PROXY:-}" \
    --setenv QT_QPA_PLATFORM offscreen --setenv FLPYLINK_TEST_TREE_FILES "$count" \
    --setenv FLPYLINK_TEST_TREE_FLAT "$flat" --setenv FLPYLINK_TEST_LISTING_FIXTURE 1 \
    "${packages[@]}" dbus-run-session --config-file=/tmp/flpy-fixture/bus.conf -- python3 -IB - <<'PY'
from pathlib import Path
import logging, subprocess, threading, sys, os
if os.environ.get("FLPYLINK_FIXTURE_PACKAGES"):
    sys.path.insert(0, "/tmp/flpy-packages")
try:
    from pyftpdlib.authorizers import DummyAuthorizer
    from pyftpdlib.handlers import FTPHandler
    from pyftpdlib.servers import FTPServer
except ImportError as error:
    print(f"Missing test-only pyftpdlib dependency: {error}", file=sys.stderr)
    sys.exit(77)
logging.basicConfig(level=logging.WARNING)
root = Path("remote/www")
for i in range(391):
    (root / "listing" / f"页面 {i} #.html").write_bytes(b"fixture")
auth = DummyAuthorizer()
auth.add_user("fixture", "fixture-only", str(root.resolve().parent), perm="elradfmwMT")
FTPHandler.authorizer = auth
FTPHandler.permit_foreign_addresses = False
server = FTPServer(("127.0.0.1", 0), FTPHandler)
port = server.socket.getsockname()[1]
worker = threading.Thread(target=lambda: server.serve_forever(timeout=0.25,handle_exit=False),daemon=True)
worker.start()
try:
    result=subprocess.run(["/tmp/flpy-build/sftp-listing-ui-test","FTP",f"127.0.0.1:{port}","fixture",
                           f"ftp://fixture@127.0.0.1:{port}/www/"],timeout=180)
    if result.returncode:
        sys.exit(result.returncode)
finally:
    server.close_all()
PY
python3 "$(dirname "$0")/verify-transfer-tree.py" "$data/remote/www" "$count" "$flat" FTP
