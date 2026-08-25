#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/../.." && pwd)"
build="${REMMINA_QT_BUILD:-$repo/build-qt}"
cli="$build/remmina-qtctl"
image=localhost/remmina-qt-test-ssh:debian13
container=remmina-qt-test-ssh

[[ -x "$cli" ]] || { echo "Build Remmina Qt first." >&2; exit 2; }
podman image exists "$image" || { echo "Run up.sh first." >&2; exit 2; }
podman container exists "$container" || { echo "Run up.sh first." >&2; exit 2; }

tmp="$(mktemp -d)"
profile_dir="$tmp/data/remmina"
profile="$profile_dir/remmina-qt-cli-smoke.remmina"
mkdir -p "$profile_dir"
cleanup() {
  [[ -n "${SSH_AGENT_PID:-}" ]] && ssh-agent -k >/dev/null 2>&1 || true
  rm -rf "$tmp"
}
trap cleanup EXIT
ssh-keygen -q -t ed25519 -N '' -f "$tmp/id_ed25519"
eval "$(ssh-agent -a "$tmp/agent.sock" -s)" >/dev/null
ssh-add "$tmp/id_ed25519" >/dev/null 2>&1
podman cp "$tmp/id_ed25519.pub" "$container:/tmp/remmina-qt-cli.pub"
podman exec "$container" sh -c \
  'install -d -m 700 -o remtest -g remtest /home/remtest/.ssh && cat /tmp/remmina-qt-cli.pub > /home/remtest/.ssh/authorized_keys && chown remtest:remtest /home/remtest/.ssh/authorized_keys && chmod 600 /home/remtest/.ssh/authorized_keys && rm -f /tmp/remmina-qt-cli.pub'

cat > "$profile" <<EOF
[remmina]
name=Remmina Qt CLI Smoke
server=127.0.0.1:12222
protocol=SSH
username=remtest
ssh_auth=1
ssh_privatekey=$tmp/id_ed25519
EOF
chmod 0600 "$profile"

export XDG_DATA_HOME="$tmp/data"
export XDG_CONFIG_HOME="$tmp/config"
mkdir -p "$XDG_CONFIG_HOME"
runtime="/run/user/$(id -u)"
if [[ -d "$runtime" && -S "$runtime/bus" ]]; then
  export XDG_RUNTIME_DIR="$runtime"
  export DBUS_SESSION_BUS_ADDRESS="unix:path=$runtime/bus"
fi
"$cli" profile list | grep -q $'Remmina Qt CLI Smoke\tSSH\t'
profile_summary="$("$cli" profile show "Remmina Qt CLI Smoke")"
grep -q '^Server: configured$' <<<"$profile_summary"
grep -q '^Username: configured$' <<<"$profile_summary"
! grep -q '127\.0\.0\.1\|remtest' <<<"$profile_summary"
profile_details="$("$cli" profile show "Remmina Qt CLI Smoke" --details)"
grep -q '^Server: 127\.0\.0\.1:12222$' <<<"$profile_details"
grep -q '^Username: remtest$' <<<"$profile_details"

exec_result="$("$cli" exec "Remmina Qt CLI Smoke" -- printf CLI_EXEC_OK 2>"$tmp/ssh.log")"
[[ "$exec_result" == "CLI_EXEC_OK" ]] || { echo "CLI exec smoke failed." >&2; exit 3; }

"$cli" exec "Remmina Qt CLI Smoke" -- sh -c \
  'printf REMOTE_TRANSFER_OK > /tmp/remmina-qt-cli-smoke.txt' 2>"$tmp/create.log"
"$cli" sftp get "Remmina Qt CLI Smoke" /tmp/remmina-qt-cli-smoke.txt \
  "$tmp/download.txt" 2>"$tmp/get.log"
grep -qx 'REMOTE_TRANSFER_OK' "$tmp/download.txt"

printf 'LOCAL_TRANSFER_OK\n' > "$tmp/upload.txt"
"$cli" sftp put "Remmina Qt CLI Smoke" "$tmp/upload.txt" \
  /tmp/remmina-qt-cli-upload.txt 2>"$tmp/put.log"
upload_result="$("$cli" exec "Remmina Qt CLI Smoke" -- cat /tmp/remmina-qt-cli-upload.txt \
  2>"$tmp/read-upload.log")"
[[ "$upload_result" == "LOCAL_TRANSFER_OK" ]] || { echo "CLI upload smoke failed." >&2; exit 4; }

"$cli" sftp cp "Remmina Qt CLI Smoke" /tmp/remmina-qt-cli-upload.txt \
  /tmp/remmina-qt-cli-copy.txt 2>"$tmp/cp.log"
copy_result="$("$cli" exec "Remmina Qt CLI Smoke" -- cat /tmp/remmina-qt-cli-copy.txt \
  2>"$tmp/read-copy.log")"
[[ "$copy_result" == "LOCAL_TRANSFER_OK" ]] || { echo "CLI remote copy smoke failed." >&2; exit 6; }
"$cli" --help | grep -q 'remmina-qtctl pty <profile>'

"$cli" sftp ls "Remmina Qt CLI Smoke" /tmp >/dev/null 2>"$tmp/list.log"
"$cli" sftp rm "Remmina Qt CLI Smoke" /tmp/remmina-qt-cli-smoke.txt \
  >/dev/null 2>"$tmp/rm1.log"
"$cli" sftp rm "Remmina Qt CLI Smoke" /tmp/remmina-qt-cli-upload.txt \
  >/dev/null 2>"$tmp/rm2.log"
"$cli" sftp rm "Remmina Qt CLI Smoke" /tmp/remmina-qt-cli-copy.txt \
  >/dev/null 2>"$tmp/rm3.log"

sftp_smoke="$build/sftp-enter-smoke-test"
if [[ -x "$sftp_smoke" ]]; then
  QT_QPA_PLATFORM=offscreen "$sftp_smoke" "$profile" >"$tmp/sftp-enter.log" 2>&1 || {
    echo "SFTP Enter-key smoke failed." >&2
    exit 5
  }
fi

echo "cli-smoke=ok"
