#!/usr/bin/env bash
set -euo pipefail

app="$1"
cli="$2"
tmp="$(mktemp -d)"
cleanup() {
  if [[ -n "${app_pid:-}" ]]; then
    kill "$app_pid" 2>/dev/null || true
    wait "$app_pid" 2>/dev/null || true
  fi
  rm -rf "$tmp"
}
trap cleanup EXIT

mkdir -p "$tmp/data/remmina" "$tmp/config"
cat > "$tmp/fake-ssh" <<'SH'
#!/bin/sh
printf 'READY_AGENT_SCREEN\n'
while IFS= read -r line; do
  printf 'ECHO:%s\n' "$line"
done
SH
chmod +x "$tmp/fake-ssh"
cat > "$tmp/data/remmina/test.remmina" <<'PROFILE'
[remmina]
name=Agent Shared Session Test
server=example.invalid
protocol=SSH
username=tester
ssh_auth=1
PROFILE

export LANG=C.UTF-8
export QT_QPA_PLATFORM=offscreen
export REMMINA_QT_SSH="$tmp/fake-ssh"
export XDG_CONFIG_HOME="$tmp/config"
export XDG_DATA_HOME="$tmp/data"

"$app" "$tmp/data/remmina/test.remmina" >"$tmp/gui.log" 2>&1 &
app_pid=$!

session_id=""
for _ in $(seq 1 80); do
  sessions="$($cli session list 2>/dev/null || true)"
  session_id="$(awk 'NR==2 {print $1}' <<<"$sessions")"
  [[ -n "$session_id" ]] && break
  sleep 0.05
done
[[ -n "$session_id" ]] || { cat "$tmp/gui.log" >&2; exit 10; }

view=""
for _ in $(seq 1 60); do
  view="$($cli session view "$session_id")"
  grep -q 'READY_AGENT_SCREEN' <<<"$view" && break
  sleep 0.05
done
grep -q 'READY_AGENT_SCREEN' <<<"$view"

$cli session send "$session_id" -- 'hello agent'
$cli session key "$session_id" Enter
for _ in $(seq 1 60); do
  view="$($cli session view "$session_id")"
  grep -q 'ECHO:hello agent' <<<"$view" && break
  sleep 0.05
done
grep -q 'ECHO:hello agent' <<<"$view"

if $cli session view ssh-does-not-exist >/dev/null 2>&1; then
  echo "stale session id unexpectedly succeeded" >&2
  exit 11
fi
