# Local integration servers

These rootless Podman fixtures provide real protocol endpoints for native Qt
SSH/SFTP/RDP/VNC development without touching production servers.

- OpenSSH: `127.0.0.1:12222`
- XRDP: `127.0.0.1:13389`
- TigerVNC: `127.0.0.1:15900`
- Desktop: XFCE in the RDP/VNC Debian 13 containers
- Credentials: a random Podman secret named `remmina-qt-test-password`

The shared test password is never committed to the repository or written as
plaintext into a `.remmina` profile. `create-test-profiles.sh` pipes it directly
from Podman secret storage to `remmina-qt-askpass --store` for RDP/VNC fixtures.

`cli-smoke.sh` deliberately avoids Secret Service. It creates a temporary,
passphrase-free SSH key, authorizes it only inside the disposable SSH container,
uses an isolated temporary profile directory, and removes the key afterward.
It validates `remmina-qtctl` exec/upload/download/list/remove operations and the
SFTP Enter-key directory navigation against the real OpenSSH/KIO stack.

```bash
./dev/test-servers/up.sh
./dev/test-servers/create-test-profiles.sh   # only needed for RDP/VNC smoke
./dev/build-qt.sh
./dev/test-servers/cli-smoke.sh
./dev/test-servers/smoke.sh                  # RDP/VNC framebuffer smoke
./dev/test-servers/down.sh
```

The RDP/VNC smoke test requires a graphical user session/Secret Service but
renders Qt offscreen. The CLI/SFTP-keyboard smoke does not require stored user
credentials or privilege escalation.
