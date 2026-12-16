#!/usr/bin/env bash
# Real KIO SFTP round trip. Home, known_hosts, D-Bus, the agent and every
# uploaded file are disposable. No remote endpoint or user profile is used.
set -euo pipefail
umask 077
build="$(realpath "$1")"
[[ -x "$build/sftp-listing-ui-test" && "$(id -u)" != 0 ]] || exit 77
for tool in bwrap dbus-run-session sshd ssh-keygen ssh-add ssh-agent python3 getent timeout; do
    command -v "$tool" >/dev/null || { echo "Missing isolated test tool: $tool" >&2; exit 77; }
done
bwrap --ro-bind / / -- true 2>/dev/null || { echo 'User namespaces unavailable' >&2; exit 77; }
user="$(id -un)"
home="$(getent passwd "$(id -u)" | cut -d: -f6)"
[[ -d "$home" && "$home" != / ]] || exit 77
data="$(mktemp -d "$build/sftp-transfers.XXXXXXXX")"
trap 'rm -rf -- "$data"' EXIT
mkdir -p "$data/home/.ssh" "$data/remote/listing" "$data/runtime"
cp "$(dirname "$0")/isolated-wallet-bus.conf" "$data/bus.conf"
ssh-keygen -q -t ed25519 -N '' -f "$data/host"
ssh-keygen -q -t ed25519 -N '' -f "$data/client"
port="$(python3 - "$data/remote/listing" <<'PY'
from pathlib import Path
import socket, sys
for i in range(391):
    (Path(sys.argv[1]) / f"页面 {i} #.html").write_bytes(b"fixture")
with socket.socket() as sock:
    sock.bind(("127.0.0.1", 0))
    print(sock.getsockname()[1])
PY
)"
printf '[127.0.0.1]:%s %s\n' "$port" "$(cut -d' ' -f1,2 "$data/host.pub")" > "$data/home/.ssh/known_hosts"
cat > "$data/sshd.conf" <<END
AddressFamily inet
ListenAddress 127.0.0.1
Port $port
HostKey /tmp/flpy-fixture/host
PidFile /tmp/flpy-fixture/sshd.pid
AuthorizedKeysFile /tmp/flpy-fixture/client.pub
StrictModes no
PubkeyAuthentication yes
AuthenticationMethods publickey
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
AllowUsers $user
DisableForwarding yes
ForceCommand internal-sftp -d /tmp/flpy-fixture/remote
Subsystem sftp internal-sftp
LogLevel VERBOSE
END

# Overlay the real account home resolved by libssh, not just $HOME.
bwrap --ro-bind / / --tmpfs /tmp --dev /dev --proc /proc \
    --ro-bind "$build" /tmp/flpy-build --bind "$data" /tmp/flpy-fixture \
    --bind "$data/home" "$home" --tmpfs /run/user --chdir /tmp/flpy-fixture --clearenv \
    --setenv PATH /usr/bin --setenv HOME "$home" --setenv USER "$user" \
    --setenv XDG_RUNTIME_DIR /tmp/flpy-fixture/runtime --setenv LANG C.UTF-8 \
    --setenv QT_QPA_PLATFORM offscreen --setenv FLPYLINK_TEST_TREE_FILES 96 \
    --setenv FLPYLINK_TEST_LISTING_FIXTURE 1 \
    dbus-run-session --config-file=/tmp/flpy-fixture/bus.conf -- bash -c '
        set -eu
        "$1" -D -e -f /tmp/flpy-fixture/sshd.conf >server.log 2>&1 &
        server=$!
        export SSH_AUTH_SOCK=/tmp/flpy-fixture/agent
        ssh-agent -D -a "$SSH_AUTH_SOCK" >agent.log 2>&1 &
        agent=$!
        trap "kill $agent $server 2>/dev/null || true; wait || true" EXIT
        for attempt in {1..50}; do
            [[ -S "$SSH_AUTH_SOCK" ]] && grep -q "Server listening on 127.0.0.1" server.log && break
            kill -0 "$agent" "$server"
            sleep 0.1
        done
        grep -q "Server listening on 127.0.0.1" server.log
        ssh-add -q /tmp/flpy-fixture/client
        timeout 180 /tmp/flpy-build/sftp-listing-ui-test SFTP "127.0.0.1:$2" "$USER" \
            "sftp://$USER@127.0.0.1:$2/tmp/flpy-fixture/remote/"
    ' fixture "$(command -v sshd)" "$port"
grep -q 'Accepted publickey for' "$data/server.log"
python3 - "$data/remote" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
site = root / "tree-site"
expected = [(root / "test-deploy/index.html", b"loopback deployment\n"),
            (site / "new.txt", b"explicit overwrite"), (site / "extra.txt", b"leave me on server"),
            (site / ".well-known/hello", b"hidden fixture"), (site / "file ü #.html", bytes.fromhex("000126ff"))]
for i in range(96):
    expected.append((site / f"assets/chunk-{i % 8}/index-{i}.dat", f"batch item:{i}\n".encode()))
if not (site / "assets/empty/sub").is_dir() or any(path.read_bytes() != body for path, body in expected):
    sys.exit("Transferred fixture did not match the source")
print("OpenSSH/KIO loopback: verified 391 listed names and 101 byte-exact deployed files")
PY
