# Local RDP/VNC integration servers

These rootless Podman fixtures provide real protocol endpoints for native Qt
RDP/VNC development without touching existing Remmina profiles or passwords.

- XRDP: `127.0.0.1:13389`
- TigerVNC: `127.0.0.1:15900`
- Desktop: XFCE in Debian 13 containers
- Credentials: a random Podman secret named `remmina-qt-test-password`

The password is never committed to the repository or written into a `.remmina`
profile. `create-test-profiles.sh` pipes it from Podman secret storage directly
to `remmina-qt-askpass --store`, so the profile only contains `password=.`.

```bash
./dev/test-servers/up.sh
./dev/test-servers/create-test-profiles.sh
./dev/build-qt.sh
./dev/test-servers/smoke.sh
./dev/test-servers/down.sh
```

The smoke test requires a graphical user session/Secret Service but renders Qt
offscreen. Success means authentication completed and a non-empty framebuffer
was received from each protocol server.
