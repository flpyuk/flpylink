#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/../.." && pwd)"
dir="$repo/dev/test-servers"
secret=remmina-qt-test-password
pod=remmina-qt-test

if ! podman secret exists "$secret" 2>/dev/null; then
  openssl rand -hex 20 | podman secret create "$secret" - >/dev/null
  echo "Created Podman test secret."
fi

build_network=()
if env | grep -qiE '^(http|https|all)_proxy=https?://(127\.0\.0\.1|localhost)(:|/)'; then
  build_network=(--network=host)
fi

podman build "${build_network[@]}" -f "$dir/Containerfile.rdp" \
  -t localhost/remmina-qt-test-rdp:debian13 "$dir"
podman build "${build_network[@]}" -f "$dir/Containerfile.vnc" \
  -t localhost/remmina-qt-test-vnc:debian13 "$dir"
podman build "${build_network[@]}" -f "$dir/Containerfile.ssh" \
  -t localhost/remmina-qt-test-ssh:debian13 "$dir"

podman pod rm -f "$pod" >/dev/null 2>&1 || true
podman pod create --name "$pod" \
  -p 127.0.0.1:12222:22 \
  -p 127.0.0.1:13389:3389 \
  -p 127.0.0.1:15900:5900 >/dev/null

podman run -d --name remmina-qt-test-rdp --pod "$pod" \
  --secret "$secret,type=mount,target=$secret" \
  localhost/remmina-qt-test-rdp:debian13 >/dev/null
podman run -d --name remmina-qt-test-vnc --pod "$pod" \
  --secret "$secret,type=mount,target=$secret" \
  localhost/remmina-qt-test-vnc:debian13 >/dev/null
podman run -d --name remmina-qt-test-ssh --pod "$pod" \
  --secret "$secret,type=mount,target=$secret" \
  localhost/remmina-qt-test-ssh:debian13 >/dev/null

for _ in $(seq 1 30); do
  if podman ps --filter pod="$pod" --format '{{.Names}}' | \
       grep -q '^remmina-qt-test-rdp$' && \
     podman ps --filter pod="$pod" --format '{{.Names}}' | \
       grep -q '^remmina-qt-test-vnc$' && \
     podman ps --filter pod="$pod" --format '{{.Names}}' | \
       grep -q '^remmina-qt-test-ssh$'; then
    echo "SSH: 127.0.0.1:12222"
    echo "RDP: 127.0.0.1:13389"
    echo "VNC: 127.0.0.1:15900"
    exit 0
  fi
  sleep 1
done

echo "Test servers did not become ready." >&2
podman ps -a --filter pod="$pod"
exit 1
