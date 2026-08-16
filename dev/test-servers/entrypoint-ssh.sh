#!/usr/bin/env bash
set -euo pipefail

secret=/run/secrets/remmina-qt-test-password
[[ -r "$secret" ]] || { echo "missing test secret" >&2; exit 2; }

password="$(cat "$secret")"
printf 'remtest:%s\n' "$password" | chpasswd
unset password

ssh-keygen -A >/dev/null 2>&1
mkdir -p /run/sshd
exec /usr/sbin/sshd -D -e \
  -o PasswordAuthentication=yes \
  -o KbdInteractiveAuthentication=yes \
  -o PermitRootLogin=no \
  -o UsePAM=no
