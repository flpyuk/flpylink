#!/usr/bin/env bash
set -euo pipefail

secret=remmina-qt-test-password
profile_dir="${XDG_DATA_HOME:-$HOME/.local/share}/remmina"
rdp="$profile_dir/remmina-qt-test-rdp.remmina"
vnc="$profile_dir/remmina-qt-test-vnc.remmina"
askpass="${REMMINA_QT_ASKPASS:-/usr/libexec/flpylink/flpylink-askpass}"
if [[ -z ${REMMINA_QT_ASKPASS:-} && ! -x "$askpass" ]]; then
  askpass=/usr/libexec/remmina-qt/remmina-qt-askpass
fi

if [[ ! -x "$askpass" ]]; then
  repo="$(cd "$(dirname "$0")/../.." && pwd)"
  askpass="$repo/build-qt/remmina-qt-askpass"
fi
[[ -x "$askpass" ]] || { echo "remmina-qt-askpass not found" >&2; exit 2; }
[[ -n "${DBUS_SESSION_BUS_ADDRESS:-}" ]] || {
  echo "Run this from the graphical user session so Secret Service is available." >&2
  exit 2
}
podman secret exists "$secret" || { echo "Run up.sh first." >&2; exit 2; }
mkdir -p "$profile_dir"

safe_profile() {
  local file="$1" expected="$2"
  if [[ -e "$file" ]] && ! grep -qx "name=$expected" "$file"; then
    echo "Refusing to overwrite non-test profile: $file" >&2
    exit 3
  fi
}
safe_profile "$rdp" "FlpyLink Test RDP"
safe_profile "$vnc" "FlpyLink Test VNC"

cat > "$rdp" <<'EOF'
[remmina]
name=FlpyLink Test RDP
group=FlpyLink Tests
labels=local,test,rdp
server=127.0.0.1:13389
protocol=RDP
username=remtest
domain=
password=.
resolution=1280x800
cert_ignore=1
EOF
cat > "$vnc" <<'EOF'
[remmina]
name=FlpyLink Test VNC
group=FlpyLink Tests
labels=local,test,vnc
server=127.0.0.1:15900
protocol=VNC
username=
password=.
EOF
chmod 0600 "$rdp" "$vnc"

for profile in "$rdp" "$vnc"; do
  podman run --rm --secret "$secret,type=mount,target=$secret" \
    --entrypoint cat localhost/remmina-qt-test-vnc:debian13 \
    "/run/secrets/$secret" | \
    REMMINA_PROFILE_PATH="$profile" REMMINA_SECRET_KEY=password \
      "$askpass" --store
  REMMINA_PROFILE_PATH="$profile" REMMINA_SECRET_KEY=password \
    "$askpass" --check >/dev/null
  echo "Prepared $(basename "$profile")"
done
