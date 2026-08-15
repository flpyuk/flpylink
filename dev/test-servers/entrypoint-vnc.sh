#!/bin/sh
set -eu

secret=/run/secrets/remmina-qt-test-password
if [ ! -r "$secret" ]; then
    echo "missing Podman secret: $secret" >&2
    exit 2
fi

passwd_file=/tmp/remmina-test-vnc.passwd
cat "$secret" | vncpasswd -f > "$passwd_file"
chown remtest:remtest "$passwd_file"
chmod 0600 "$passwd_file"

exec su - remtest -c \
  "tigervncserver :0 -fg -localhost no -geometry 1280x800 -depth 24 -SecurityTypes VncAuth -PasswordFile $passwd_file -xstartup /usr/bin/startxfce4"
