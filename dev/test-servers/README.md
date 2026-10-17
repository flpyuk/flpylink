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

MCP automation is tested hermetically with fake SSH/SCP executables and an
isolated profile directory in `qt/tests/mcp_remote_operations_test.py`.
Real OpenSSH/KIO fixture testing can be performed manually with the rootless
SSH container and a temporary, passphrase-free test key. Never reuse production
credentials in integration tests.

```bash
./dev/test-servers/up.sh
./dev/test-servers/create-test-profiles.sh   # only needed for RDP/VNC smoke
./dev/build-qt.sh
ctest --test-dir build-qt --output-on-failure -R remmina-mcp
./dev/test-servers/smoke.sh                  # RDP/VNC framebuffer smoke
./dev/test-servers/down.sh
```

The RDP/VNC smoke test requires a graphical user session/Secret Service but
renders Qt offscreen. The CLI/SFTP-keyboard smoke does not require stored user
credentials or privilege escalation.
