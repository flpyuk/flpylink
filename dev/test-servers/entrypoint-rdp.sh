#!/bin/sh
set -eu

secret=/run/secrets/remmina-qt-test-password
if [ ! -r "$secret" ]; then
    echo "missing Podman secret: $secret" >&2
    exit 2
fi

password=$(cat "$secret")
printf 'remtest:%s\n' "$password" | chpasswd
unset password

mkdir -p /run/xrdp
rm -f /run/xrdp/xrdp.pid /run/xrdp/xrdp-sesman.pid
/usr/sbin/xrdp-sesman --nodaemon &
sesman_pid=$!
trap 'kill "$sesman_pid" 2>/dev/null || true' EXIT INT TERM
exec /usr/sbin/xrdp --nodaemon
