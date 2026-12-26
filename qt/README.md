# Qt desktop client

[Documentation](../docs/README.md) / Qt development

This directory contains the desktop UI, native protocol sessions, credential helper and stdio MCP server. Run the commands below from the **repository root**. Use [`qt/CMakeLists.txt`](CMakeLists.txt) as the CMake entry point. The top-level CMake project builds the inherited GTK client.

[Build](#build) · [Run](#run) · [Tests](#tests) · [Source map](#source-map) · [Architecture](../docs/ARCHITECTURE.md)

## Build

Start with CMake 3.21 or newer, a C++20 compiler, pkg-config and Qt 6.6 or newer. A full desktop build also uses KF6/KIO, QTermWidget, FreeRDP 3, LibVNCClient and libsecret. See the [Debian 13 build script](../ci/debian13-build.sh) and [Arch package definition](../PKGBUILD) for the complete dependency lists, including test tools and runtime workers.

Choose one dependency setup per build directory. Use a fresh build directory when changing toolchains.

### System packages on Linux

With distribution development packages installed, configure the same dependency lookup used by the Linux packages. The five path overrides skip repository-local dependency copies that may be left from a previous build.

```bash
cmake -S qt -B build-qt -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
  -DREMMINA_KIO_DEPS=/nonexistent -DREMMINA_QTERMWIDGET_DEPS=/nonexistent \
  -DREMMINA_FREERDP_DEPS=/nonexistent -DREMMINA_VNC_DEPS=/nonexistent \
  -DREMMINA_SECRET_DEPS=/nonexistent
cmake --build build-qt --parallel 4
```

### Private dependencies on Debian

The [bootstrap script](../dev/bootstrap-qt-deps.sh) downloads and extracts packages into repository-local `.deps-*` directories. Its [terminal step](../dev/bootstrap-terminal-deps.sh) rebuilds QTermWidget with a local key map fallback. It expects Debian amd64 paths, APT source repositories for `apt source qtermwidget` and QTermWidget 2.4.0. If the source version differs, use the system package build above.

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
```

> [!TIP]
> Check CMake's status lines for SSH, SFTP, RDP, VNC and the askpass helper. A development build can succeed with optional capabilities disabled. The [Linux test runner](../ci/README.md#native-tests) checks the required test inventory.

## Run

```bash
./build-qt/remmina-qt --version
./build-qt/remmina-qt
```

The build-tree executable retains its historical name. Installed packages expose `flpylink`.
To test the local MCP build, set the client's command to the absolute path of `build-qt/remmina-qt` and pass `["mcp"]`. Keep the matching helper beside the executable. See [MCP configuration](../docs/MCP.md).

The desktop uses a single host per user session. An existing host can receive your launch request. Save edits and finish transfers before quitting it from the tray if you need to test a different build.

## Tests

Run the configured suite, or use `-R` for one area during development.

```bash
ctest --test-dir build-qt --output-on-failure
ctest --test-dir build-qt --output-on-failure -R 'ssh-monitor|ssh-forward|sessionworkspace'
```

| Working on | CTest filter |
| --- | --- |
| Profiles, preferences and credentials | `profile\|preferences\|askpass` |
| Session ownership and MCP | `mcp\|session-activity` |
| File browsing and editor drafts | `sftp\|kio\|draft` |

For a real OpenSSH and KIO check, run the [isolated loopback fixtures](../docs/RELEASES.md#isolated-file-transfers) as a non-root user. The [Podman fixtures](../dev/test-servers/README.md) provide additional SSH, XRDP and TigerVNC endpoints for manual integration tests.

## Source map

| Area | Entry points |
| --- | --- |
| Startup and connection manager | [Application entry](src/main.cpp) · [Main window](src/mainwindow.cpp) · [Profile editor](src/profileeditor.cpp) |
| Profiles and credentials | [Document](src/profiledocument.cpp) · [SSH arguments](src/profileconnection.cpp) · [Askpass](src/secretaskpass.cpp) · [Private agent](src/privateagent.cpp) |
| Session lifecycle | [Native tabs](src/sessionwindow.cpp) · [Shared SSH sessions](src/sessionmanager.h) · [Activity and ownership](src/sessionactivitydialog.cpp) |
| SSH workspace | [Terminal](src/sshsessionpage.cpp) · [Panels](src/sshworkspace.cpp) · [Metrics](src/sshmonitor.cpp) · [Port forwarding](src/sshforwardpanel.cpp) |
| FTP and SFTP | [Browser and transfers](src/sftpsessionpage.cpp) · [Worker isolation](src/sftpauthscope.h) · [Remote editor](src/remotetexteditor.cpp) |
| Remote desktops | [FreeRDP 3](src/rdpsessionpage.cpp) · [LibVNCClient](src/vncsessionpage.cpp) |
| MCP | [Tool schemas and dispatch](src/mcpserver.cpp) · [Independent operations](src/mcpoperations.cpp) · [Desktop discovery](src/mcpdesktop.h) · [Connection requests](src/connectionrequests.cpp) |

See the [security model](../docs/SECURITY.md) for credential and URL handling and the [roadmap](../docs/ROADMAP.md) for protocol limitations.

## SFTP file operations

When investigating a [file transfer](../docs/SFTP_TRANSFERS.md), start with the matching method in [`SftpSessionPage`](src/sftpsessionpage.cpp).

- **Directory listing** — `requestDirectoryListing()` checks the configured identity before starting the KIO job. Keep the generation check so a late reply cannot replace the current folder.
- **Local drops** — `uploadUrls()` receives the highlighted folder or the current directory. Keep drag-out disabled. Users can download or open a cached copy.
- **Remote clipboard** — `pasteClipboard()` uses KIO remote rename for moves. Copies first try remote `cp -a` in `copyRemoteItemsServerSide()`. A fallback through the client requires explicit approval.
- **External edits** — `scanOpenedRemoteFiles()` checks cached copies. After the user approves an upload, `checkRemoteAndUploadOpenedFile()` compares remote metadata before overwriting.
