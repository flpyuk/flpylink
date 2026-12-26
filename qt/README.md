# Qt frontend internals

<img src="branding/flpylink.svg" width="76" height="76" alt="FlpyLink logo" />

This directory contains the Qt 6 frontend used by FlpyLink.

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

Run these commands from the repository root. The development build can use repository-private dependencies. Debian 13 and Arch Linux release builds use the distribution's Qt, KF6/KIO and QTermWidget packages.

## Main components

- `MainWindow` manages profile search, groups, tags and tray actions. `ProfileDocument`, `ProfileModel` and `ProfileEditor` preserve existing profile data.
- `SessionWindow` hosts native session tabs. `SessionManager` tracks SSH sessions, background attachment and input ownership across the GUI and MCP.
- `SshSessionPage` hosts QTermWidget and OpenSSH. [`SshWorkspace`](../docs/ARCHITECTURE.md#ssh-workspace) manages collapsible panels. `SshMonitor` and `SshForwardPanel` use the terminal's OpenSSH control socket.
- `SftpSessionPage` handles FTP and SFTP browsing, cached listings, the transfer queue and remote-first file operations. Before opening an SFTP directory with a configured private key, the page checks whether FlpyLink's private agent can already sign with that key.
- [`flpylink mcp`](../docs/MCP.md) starts the stdio bridge in `mcpserver.cpp`. `McpDesktop` locates the Linux session bus. `ConnectionRequests` and `ConnectionApprovalDialog` handle requests that need a local decision before login.
- `secretaskpass.cpp` connects OpenSSH to KWallet or Secret Service on Linux. Unattended requests cannot display a password dialog.

## Tests

```bash
ctest --test-dir build-qt --output-on-failure
```

The hermetic suite covers SSH monitoring, process actions, port forwarding, the MCP protocol, local approval and shared sessions on an isolated D-Bus. For an optional Linux test with an encrypted OpenSSH key, a private agent and a real KIO listing, run the [isolated loopback fixture](../docs/RELEASES.md#isolated-file-transfers) as a non-root user.

```bash
bash qt/tests/run-sftp-passphrase-loopback.sh build-qt
```

`dev/test-servers/up.sh` starts optional rootless OpenSSH/XRDP/TigerVNC fixtures for manual network integration.

## Current boundary

SSH, SFTP, FTP, direct RDP and VNC are native Qt sessions. RDP uses FreeRDP 3 with a worker-thread event loop and Qt framebuffer/input integration. VNC uses LibVNCClient with the same worker/GUI split. SPICE and advanced RDP channels remain pending.

## SFTP file operations

- External file drops now highlight the actual remote directory target; dropping over non-directory space is visually distinguished as the current directory.
- SFTP remote items support internal copy/cut/paste with `Ctrl+C`, `Ctrl+X` and `Ctrl+V`; cut/move uses KIO's remote rename path, while copy first runs remote `cp -a`. A KIO copy relay is only offered as an explicit fallback because it may download and re-upload payload.
- Files opened externally from SFTP are downloaded to the local cache and watched for edits. When FlpyLink regains focus after a content change, the user can upload, skip the sync or defer the decision. A remote stat check runs before overwrite.
- Cut items are shown in a subdued italic state until moved or replaced in the internal remote clipboard.
