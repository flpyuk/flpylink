#!/usr/bin/env bash
# Real KIO SFTP round trip with transient keys on a disposable macOS runner.
set -euo pipefail
[[ "$(uname -s)" == Darwin &&
   "${GITHUB_ACTIONS:-}" == true &&
   "${RUNNER_ENVIRONMENT:-}" == github-hosted ]] || {
    echo 'Only run on an ephemeral GitHub-hosted Mac; libssh reads the account known_hosts.' >&2
    exit 2
}
testbin="${1:?expected native sftp-listing-ui-test}"
prefix="${FLPYLINK_MACOS_PREFIX:?}"
sshd="$(brew --prefix openssh)/sbin/sshd"
test -x "$sshd"
account="$(id -un)"
account_home="$(python3 -c 'import os,pwd; print(pwd.getpwuid(os.getuid()).pw_dir)')"
sshdir="$account_home/.ssh"
known="$sshdir/known_hosts"
tmp="$(mktemp -d /tmp/flpy-sftp.XXXXXXXX)"
server_pid=""
agent_pid=""
created_known=0
created_dir=0
cleanup() {
    if [[ -n "$server_pid" ]]; then kill "$server_pid" 2>/dev/null || :; wait "$server_pid" 2>/dev/null || :; fi
    if [[ -n "$agent_pid" ]]; then kill "$agent_pid" 2>/dev/null || :; wait "$agent_pid" 2>/dev/null || :; fi
    if [[ "$created_known" == 1 && -f "$known" && ! -L "$known" ]] && cmp -s "$known" "$tmp/pin"; then
        rm -- "$known"
    fi
    if [[ "$created_dir" == 1 ]]; then rmdir "$sshdir" 2>/dev/null || :; fi
    rm -rf -- "$tmp"
}
trap cleanup EXIT
umask 077
if [[ ! -e "$sshdir" ]]; then mkdir "$sshdir"; created_dir=1; fi
[[ -d "$sshdir" && ! -L "$sshdir" && ! -e "$known" && ! -L "$known" ]] || {
    echo 'Test runner already has a known_hosts; refusing to touch it' >&2
    exit 2
}
mkdir "$tmp/remote" "$tmp/config" "$tmp/data"
ssh-keygen -q -t ed25519 -N '' -f "$tmp/host"
ssh-keygen -q -t ed25519 -N '' -f "$tmp/client"
port="$(python3 - <<'PY'
import socket
with socket.socket() as sock:
    sock.bind(("127.0.0.1", 0))
    print(sock.getsockname()[1])
PY
)"
printf '[127.0.0.1]:%s %s\n' "$port" "$(cut -d' ' -f1,2 "$tmp/host.pub")" > "$tmp/pin"
(set -o noclobber; cat "$tmp/pin" > "$known")
created_known=1

cat > "$tmp/sshd.conf" <<END
AddressFamily inet
ListenAddress 127.0.0.1
Port $port
HostKey $tmp/host
PidFile $tmp/sshd.pid
AuthorizedKeysFile $tmp/client.pub
StrictModes no
PubkeyAuthentication yes
AuthenticationMethods publickey
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
AllowUsers $account
AllowAgentForwarding no
AllowTcpForwarding no
X11Forwarding no
ForceCommand internal-sftp -d $tmp/remote
Subsystem sftp internal-sftp
LogLevel VERBOSE
END
"$sshd" -D -e -f "$tmp/sshd.conf" >"$tmp/server.log" 2>&1 &
server_pid="$!"
ssh-agent -D -a "$tmp/agent" >"$tmp/agent.log" 2>&1 &
agent_pid="$!"
export SSH_AUTH_SOCK="$tmp/agent" QT_QPA_PLATFORM=offscreen
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data"
for _ in {1..50}; do
    [[ -S "$SSH_AUTH_SOCK" ]] && grep -q 'Server listening on 127.0.0.1' "$tmp/server.log" && break
    kill -0 "$server_pid" "$agent_pid" 2>/dev/null || { tail -12 "$tmp/server.log"; exit 1; }
    sleep 0.1
done
[[ -S "$SSH_AUTH_SOCK" ]] && grep -q 'Server listening on 127.0.0.1' "$tmp/server.log"
ssh-add "$tmp/client"
"$prefix/bin/dbus-run-session" --config-file="$(dirname "$0")/../qt/tests/isolated-wallet-bus.conf" -- \
    "$testbin" SFTP "127.0.0.1:$port" "$account" "sftp://$account@127.0.0.1:$port$tmp/remote/" ||
    { tail -12 "$tmp/server.log"; exit 1; }
grep -Fq 'Accepted publickey for' "$tmp/server.log"
test "$(shasum -a 256 "$tmp/remote/test-deploy/index.html" |cut -d' ' -f1)" = \
     "$(printf 'loopback deployment\n' |shasum -a 256 |cut -d' ' -f1)"
test "$(shasum -a 256 "$tmp/remote/manual-site/index.html" |cut -d' ' -f1)" = \
     "$(printf 'approved revision' |shasum -a 256 |cut -d' ' -f1)"
test "$(shasum -a 256 "$tmp/remote/manual-site/图标 ü #.svg" |cut -d' ' -f1)" = \
     "$(printf 'fixture icon' |shasum -a 256 |cut -d' ' -f1)"
[[ -d "$tmp/remote/manual-site/empty" && ! -e "$tmp/remote/manual-site/.git" &&
   ! -e "$tmp/remote/manual-site/.env" && ! -e "$tmp/remote/manual-site/after-review.txt" ]]
echo 'Native KIO SFTP verified the manual merge and byte-exact MCP round trip on loopback'
