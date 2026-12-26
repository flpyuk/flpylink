#!/usr/bin/env bash
# Real SftpSessionPage + KIO + OpenSSH, without user HOME or SSH agent access.
set -euo pipefail
umask 077

build="$(realpath "${1:?usage: $0 path-to-qt-build}")"
test -x "$build/sftp-passphrase-loopback-test"
for tool in bwrap dbus-run-session sshd ssh-keygen ssh-add ssh-agent python3 getent timeout; do
    command -v "$tool" >/dev/null || { echo "Missing fixture tool: $tool" >&2; exit 77; }
done
test "$(id -u)" != 0 || { echo "Fixture expects a non-root desktop user." >&2; exit 77; }
bwrap --unshare-net --ro-bind / / -- true 2>/dev/null || { echo "User namespaces are unavailable." >&2; exit 77; }

user="$(id -un)"
home="$(getent passwd "$(id -u)" | cut -d: -f6)"
test -d "$home" && test "$home" != / || exit 77
sshd="$(command -v sshd)"
data="$(mktemp -d "$build/sftp-key-loopback.XXXXXX")"
trap 'rm -rf -- "$data"' EXIT
mkdir -m 700 -p "$data/home/.ssh" "$data/home/remote/sftp-regression-folder" "$data/runtime"
printf '#!/bin/sh\necho fixture-only-not-a-real-secret\n' > "$data/home/fixture-askpass"
chmod 700 "$data/home/fixture-askpass"
ssh-keygen -q -t ed25519 -N '' -f "$data/server"
ssh-keygen -q -t ed25519 -N 'fixture-only-not-a-real-secret' -f "$data/home/.ssh/id_ed25519"
ssh-keygen -q -t ed25519 -N 'fixture-other-key' -f "$data/home/.ssh/other"
ssh-keygen -q -t ed25519 -N 'fixture-only-not-a-real-secret' -f "$data/home/.ssh/native-deploy"
cat "$data/home/.ssh/id_ed25519.pub" "$data/home/.ssh/native-deploy.pub" > "$data/authorized_keys"
port="$(python3 - <<'PY'
import socket
with socket.socket() as s:
    s.bind(("127.0.0.1", 0))
    print(s.getsockname()[1])
PY
)"
printf '[127.0.0.1]:%s %s\n' "$port" "$(cut -d' ' -f1,2 "$data/server.pub")" > "$data/home/.ssh/known_hosts"
cat > "$data/sshd_config" <<EOF
ListenAddress 127.0.0.1
Port $port
HostKey /tmp/flpy-fixture/server
PidFile /tmp/flpy-fixture/sshd.pid
AuthorizedKeysFile /tmp/flpy-fixture/authorized_keys
StrictModes no
PubkeyAuthentication yes
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
AllowUsers $user
ForceCommand internal-sftp -d $home/remote
Subsystem sftp internal-sftp
LogLevel VERBOSE
EOF
cat > "$data/profile.remmina" <<EOF
[remmina]
name=Isolated key regression
server=127.0.0.1:$port
username=$user
protocol=SFTP
ssh_auth=1
ssh_privatekey=$home/.ssh/id_ed25519
EOF
cp -- "$data/profile.remmina" "$data/another.remmina"
cp "$(dirname "$0")/isolated-wallet-bus.conf" "$data/bus.conf"
sed 's/^ssh_privatekey=.*/ssh_privatekey=/' "$data/profile.remmina" > "$data/unspecified.remmina"

# Mount the fixture home over the real path returned by getpwuid(3), not
# just $HOME. The true wallet, known_hosts, GUI socket and agent are hidden.
if bwrap --unshare-net --ro-bind / / --tmpfs /tmp --dev /dev --proc /proc \
    --ro-bind "$build" /tmp/flpy-build --bind "$data" /tmp/flpy-fixture \
    --bind "$data/home" "$home" --tmpfs /run/user --chdir /tmp/flpy-fixture --clearenv \
    --setenv PATH /usr/bin --setenv HOME "$home" --setenv USER "$user" \
    --setenv XDG_RUNTIME_DIR /tmp/flpy-fixture/runtime --setenv LANG C.UTF-8 \
    --setenv QT_QPA_PLATFORM offscreen dbus-run-session --config-file=/tmp/flpy-fixture/bus.conf -- bash -c '
        set -eu
        "$1" -D -e -f /tmp/flpy-fixture/sshd_config > sshd.log 2>&1 &
        daemon=$!
        trap "kill $daemon 2>/dev/null || true" EXIT
        sleep 0.3
        kill -0 "$daemon"
        timeout 55 /tmp/flpy-build/sftp-passphrase-loopback-test \
            /tmp/flpy-fixture/profile.remmina /tmp/flpy-fixture/another.remmina /tmp/flpy-fixture/unspecified.remmina
    ' fixture "$sshd"; then
    count="$(grep -c 'Accepted publickey for' "$data/sshd.log" || true)"
    test "$count" -eq 7 || { cat "$data/sshd.log" >&2; exit 1; }
    selected="$(ssh-keygen -lf "$data/home/.ssh/native-deploy.pub" | cut -d' ' -f2)"
    selected_count="$(grep 'Accepted publickey for' "$data/sshd.log" | grep -Fc -- "$selected" || true)"
    test "$selected_count" -eq 2 || { cat "$data/sshd.log" >&2; exit 1; }
    printf 'Real loopback SFTP listed directories across seven GUI processes and fresh agents.\n'
else
    cat "$data/sshd.log" >&2
    exit 1
fi
