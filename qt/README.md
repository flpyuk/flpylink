# Qt frontend internals

<img src="branding/flpylink.svg" width="76" height="76" alt="FlpyLink logo" />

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
- `SessionWindow`: shared tabbed native-session container; `SessionManager`: authoritative desktop SSH registry for both GUI and MCP, with background attach and human input control.
- `SshSessionPage`: QTermWidget + system OpenSSH, including the shared-GUI-session agent surface.
- `SftpSessionPage`: KIO file manager, transfer queue, remote-first copy/move, asynchronous directory browsing and cache without FUSE mounts.
- `remmina-qt-mcp`: the sole stdio AI bridge, with saved-profile discovery, unified desktop SSH sessions, bounded SSH exec and SCP/remote-file tools ([guide](../docs/MCP.md)).
- `remmina-qt-askpass`: selectable KWallet / Secret Service bridge for OpenSSH and non-interactive MCP authentication.

## Tests

```bash
ctest --test-dir build-qt --output-on-failure
```

The hermetic suite includes a fake-SSH QTermWidget test, stdio MCP protocol tests, headless SSH/PTY/SCP fake-process tests, and an isolated D-Bus/MCP shared-GUI-session integration test. `dev/test-servers/up.sh` starts optional rootless OpenSSH/XRDP/TigerVNC fixtures for manual network integration.

## Current boundary

SSH, SFTP, direct RDP and VNC are native Qt sessions. RDP uses FreeRDP 3 with a worker-thread event loop and Qt framebuffer/input integration; VNC uses LibVNCClient with the same worker/GUI split. SPICE and advanced RDP channels remain pending.

## Development after v0.16.0 / 0.18 baseline

- External file drops now highlight the actual remote directory target; dropping over non-directory space is visually distinguished as the current directory.
- SFTP remote items support internal copy/cut/paste with `Ctrl+C`, `Ctrl+X` and `Ctrl+V`; cut/move uses KIO's remote rename path, while copy first runs remote `cp -a`. A KIO copy relay is only offered as an explicit fallback because it may download and re-upload payload.
- Files opened from SFTP are downloaded to the local cache and watched for edits. When Remmina regains focus after a content change, the user can upload/overwrite, skip the sync, or defer the decision; a remote stat conflict check runs before overwrite.
- Cut items are shown in a subdued italic state until moved or replaced in the internal remote clipboard.
