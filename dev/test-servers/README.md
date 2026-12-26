# Local integration servers

[Documentation](../../docs/README.md) / Test servers

Use these rootless Podman fixtures to exercise native protocol sessions on your own machine. The standard [MCP tests](../../qt/README.md#tests) run with isolated profiles and synthetic SSH/SCP executables. They can run without the containers.

| Service | Local endpoint | Test |
| --- | --- | --- |
| OpenSSH | `127.0.0.1:12222` | SSH terminal and SFTP browsing |
| XRDP | `127.0.0.1:13389` | RDP framebuffer on XFCE |
| TigerVNC | `127.0.0.1:15900` | VNC framebuffer on XFCE |

## Start the fixtures

From the repository root, [build the Qt client](../../qt/README.md#build) in `build-qt`. Start the containers as your regular user.

```bash
./dev/test-servers/up.sh
```

For manual SSH and KIO testing use a temporary test key. For an automated SSH/SFTP round trip with ephemeral keys, use the [isolated loopback tests](../../docs/RELEASES.md#isolated-file-transfers).

## Check RDP and VNC

Use a graphical user session with the desktop wallet available. Qt renders the framebuffer checks offscreen.

> [!NOTE]
> The profile script creates or refreshes two entries in your user profile directory and stores the fixture password in the wallet. It pipes the random Podman secret `remmina-qt-test-password` directly to the askpass helper. Test profiles contain only the `password=.` marker. Keep the fixture’s RDP certificate override confined to localhost.

```bash
./dev/test-servers/create-test-profiles.sh
./dev/test-servers/smoke.sh
```

## Stop the fixtures

```bash
./dev/test-servers/down.sh
```

This removes the pod. It leaves the Podman secret, test profiles and their wallet entries available for the next run.
