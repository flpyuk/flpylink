# Qt frontend internals

This directory contains the Qt 6 frontend used by Remmina Qt.

For user-facing documentation, start at the repository [README](../README.md). For migration priorities and design boundaries, see:

- [Architecture](../docs/ARCHITECTURE.md)
- [Roadmap](../docs/ROADMAP.md)
- [Security model](../docs/SECURITY.md)

## Build

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

The build intentionally uses repository-private Qt/KIO/QTermWidget development dependencies where needed. Release binaries use system Qt/KF6 runtime libraries plus the packaged private QTermWidget library/resources.

## Main components

- `MainWindow`: connection management, search, groups/tags, tray and app actions.
- `ProfileDocument` / `ProfileModel`: conservative Remmina profile compatibility.
- `ProfileEditor`: Qt editor for migrated/common profile options.
- `SessionWindow`: shared tabbed native-session container.
- `SshSessionPage`: QTermWidget + system OpenSSH.
- `SftpSessionPage`: KIO file manager, transfer queue and SSHFS external drag-out.
- `remmina-qt-askpass`: Secret Service bridge for OpenSSH/SSHFS.

## Tests

```bash
ctest --test-dir build-qt --output-on-failure
```

Some SFTP smoke targets require a real desktop session, a reachable saved profile and Secret Service; these are intentionally separate from the normal hermetic CTest suite.

## Current boundary

SSH and SFTP are native Qt. RDP/VNC/SPICE are not yet implemented in the packaged Qt-only client. The next architectural work is a FreeRDP 3-backed `RdpSessionPage` with a worker-thread event loop and GUI-thread-safe framebuffer/input integration.

## Development after v0.16.0

- External file drops now highlight the actual remote directory target; dropping over non-directory space is visually distinguished as the current directory.
- SFTP remote items support internal copy/cut/paste with `Ctrl+C`, `Ctrl+X` and `Ctrl+V`; cut/paste uses KIO move so correcting a wrong remote upload does not require uploading the data again.
- Cut items are shown in a subdued italic state until moved or replaced in the internal remote clipboard.
