# FlpyLink

<img src="qt/branding/flpylink.svg" width="76" height="76" alt="FlpyLink logo" />

**FlpyLink** is an experimental Qt 6 / KDE frontend derived from [Remmina](https://gitlab.com/Remmina/Remmina).
Its goal is to keep Remmina's mature profile format and credential storage while gradually replacing the GTK desktop/session UI with native Qt components.

> FlpyLink (formerly RemminaQt) is an independent project, **not an official Remmina release**.

[![Release](https://img.shields.io/github/v/release/flpyuk/flpylink?display_name=tag)](https://github.com/flpyuk/flpylink/releases)
[![FlpyLink Linux CI/CD](https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml/badge.svg)](https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml)
[![License](https://img.shields.io/badge/license-GPL--2.0%2B-blue)](COPYING)

**Current downloads:** [Releases](https://github.com/flpyuk/flpylink/releases)

- Native Qt connection manager, profile editor, preferences, tray and session window.
- The GUI and MCP see the same ordered remote tab list. [AI] marks activity on the affected tab, not simply a tab created by AI.
- Run `flpylink` for the desktop app and `flpylink mcp` for agents. Existing Remmina profiles and desktop keyring entries are reused.
- MCP-only AI integration (`flpylink mcp`) for saved profiles, unified GUI/MCP SSH sessions, background terminals, independent SSH commands and remote file operations without exposing saved credentials.
- Native SSH sessions using QTermWidget + system OpenSSH, with an agent bridge that can inspect and operate the exact GUI PTY the user is viewing.
- Native SFTP file manager using KDE KIO, with a controllable transfer queue and server-side-first remote copy/move semantics.
- If FTP login succeeds but the directory data connection stalls, FlpyLink can use a saved login to browse servers supporting Unix-style `STAT -la` over the control connection. Refresh retries the normal listing. Uploads and downloads still require a working data connection.
- Remmina-compatible groups and `labels=` tags.
- Existing Remmina Secret Service credentials are reused without writing passwords into profile files.
## Protocol status

| Protocol | Status | Backend |
|---|---|---|
| SSH | ✅ Native | Qt + QTermWidget + OpenSSH |
| SFTP | ✅ Native | Qt + KIO |
| RDP | ✅ Native MVP | Qt + FreeRDP 3; direct sessions, framebuffer, mouse/keyboard, saved password, certificate prompt |
| VNC | ✅ Native MVP | Qt + LibVNCClient; framebuffer, mouse/keyboard and saved password |
| SPICE | 🛠 Planned | Native Qt session page planned |
| X2Go / WWW / EXEC | ⏳ Not yet migrated | Later roadmap |

The Qt-only client no longer bundles the legacy GTK Remmina executable. On `main`, SSH, SFTP, direct RDP and VNC are native Qt sessions. SPICE and advanced RDP channels are still pending.

## Why this fork?

The project started as a practical migration experiment for a KDE Plasma / Wayland desktop. Rather than rewriting protocol logic and user data all at once, it keeps compatibility boundaries stable and replaces one layer at a time:

- keep `.remmina` profiles readable by Remmina;
- keep the `org.remmina.Password` Secret Service schema;
- keep session grouping preferences such as `tab_mode`;
- move user-facing windows, terminals and file management to Qt/KDE;
- retire the GTK backend only after native protocol pages are ready.
## What’s new in 0.21.0

In a blank SSH / SFTP profile click **Paste address** to fill out a connection
from `dev@example.org:2222` or `sftp://dev@example.org`. This does not save
or connect; passwords, commands and remote paths are not accepted.
In the connection manager, press **Ctrl+K** to combine search terms with
an exact protocol filter. Press **Down** or **Enter** to select the first
match, **Up** for the last, then **Enter** in the list to connect. Pin
profiles with **Ctrl+Shift+P**. In session windows **Ctrl+Shift+P** opens
the search for tabs, actions and copy-only SSH snippets. Use **Ctrl+Tab**
or **Ctrl+Shift+Tab** to cycle through categories. In an SSH tab choose
**Terminal appearance** to preview a color scheme, mono font and size without
starting a shell. Save it for new tabs only if desired. Split the terminal and
its files, switch the layout with **Ctrl+Shift+L**, or navigate per-tab folder
marks with **Ctrl+Shift+B**. Use **Upload → Preview and upload folder
contents** to merge a site into the open FTP/SFTP folder without an extra
wrapper, deletions or an AI grant. Review excludes hidden entries and keeps
existing files by default. The built-in file editor compares the current
draft with the last synchronized snapshot without contacting the server.
Press **Ctrl+Shift+D**, cycle through changed regions with **F7** and
**Shift+F7**, and jump back to the draft. Choosing review in the upload
prompt cancels the pending upload, so you must confirm separately.
When a conflict is detected you can compare the freshly read server copy
with your draft instead of overwriting unseen changes.

In SSH tabs, toggle **性能** (Linux performance), **进程** (processes) and
**端口转发** (port forwarding) independently. Drag dividers to resize panels.
Search for **收起所有面板** with **Ctrl+Shift+P** to focus on the terminal.
Hidden panels pause sampling. Forwarding rules keep running until stopped or
disconnected. Saved rules can start automatically on manual logins.
See the [SSH workspace](docs/ARCHITECTURE.md#ssh-workspace) for details.

Open **AI / MCP** in the sidebar to copy the executable path or the complete
stdio configuration and review file permissions. The optional global access
switch grants local and remote `/` to all current and future FTP/SFTP tabs.
It defaults to off. You can also [grant either root on one tab](docs/MCP.md#approving-live-ftpsftp-transfers).

Use **Ctrl+Shift+M** in the manager to filter activity, take over SSH
input or revoke a single tab’s file grant. In file tabs, AI directory
transfers now show live counts and a stop control separate from the manual
queue. See [release notes and shortcuts](docs/releases/v0.21.0.md) before upgrading.
These features may be newer than the latest published release.

## Highlights

- **Qt-native connection manager** with groups, tag filters, search, card-based profiles and KDE Global Menu support.
- **Compatible profile editor** that preserves unknown Remmina keys and writes backups before edits.
- **Credential-safe duplication**: copying a profile also copies saved password, SSH passphrase and gateway password entries inside Secret Service.
- **Tabbed SSH sessions** with copy/paste, search, reconnect, fullscreen, SFTP integration, automatic focus on tab switches, cloning and middle-click close; a per-tab ephemeral ID lets `flpylink mcp` share the exact visible terminal with an AI/automation agent.
- **Session connection manager access** from an already-connected window, so another saved profile can be opened without returning manually to the original window.
- **SFTP file manager** with back/forward/home navigation, mouse side buttons, Enter-to-open, upload/download, rename, delete and context menus; same-host copy/move prefer remote server-side operations instead of download/re-upload relays.
- **Remote file edit sync**: files opened through SFTP are watched locally; changed content is offered for upload when Remmina becomes active again, with a remote-change conflict check before overwrite.
- **Transfer queue** with size, transferred bytes, live speed, ETA, progress, pause/resume/cancel and a resizable pane.
- **Unified SSH Session Manager** with background terminals, shared session IDs across MCP clients, terminal attachment and human input takeover. Temporary SSH/SCP activity is listed separately.
- **Single-instance + tray integration** for Plasma desktop use.

## Per-profile proxies on Linux

Edit an SSH, SFTP, FTP, RDP or VNC profile and choose a proxy in the basic settings. Default preserves the existing connection behavior. Direct bypasses the system proxy. SOCKS5 and HTTP CONNECT accept a `host:port` endpoint without proxy authentication. Reopen the session to apply changes.

FTP uses the same route for control and passive data connections. For direct or proxied SFTP, use the actual hostname and verify the host key in `~/.ssh/known_hosts` first. These explicit modes skip SSH configuration aliases.

## AI integration (MCP only)

Use `tab_list` to check existing tabs. To open a saved connection, find its name with `profile_list` and call [`session_open`](docs/MCP.md#open-a-saved-connection). It opens the profile's native SSH, SFTP, FTP, RDP or VNC tab. File permissions still apply and remote desktops remain under human control.

Use `file_*` on an authorized FTP or SFTP tab to reuse the connection. The `sftp_*` tools start separate SSH connections. When a new desktop session requires missing credentials, FlpyLink shows the profile file, group and labels. You have two minutes to connect or decline locally. The agent can check the decision with `session_open_status`.

FlpyLink exposes one local **stdio MCP server**: `flpylink mcp`. It automatically describes its tools and schemas to compatible AI clients (saved profiles, shared desktop SSH sessions, independent SSH commands and opt-in headless PTYs, remote filesystem operations, SCP transfers). Agents do not need an extra CLI, passwords, or separate documentation discovery.

In your trusted MCP client, register a **stdio server** with command `/usr/bin/flpylink` and args `["mcp"]`. Desktop SSH sessions require the same desktop user's D-Bus session; the host starts invisibly when needed. Sessions survive an MCP client's disconnect, and users can take over input. See [MCP integration](docs/MCP.md).

## Install

Binary CI/CD targets **Debian 13 amd64** and **Arch Linux x86_64** using system development/runtime packages. KDE Plasma / Wayland remains the primary desktop test environment. Replace the filename placeholders with the actual downloaded assets.

```bash
sudo apt install ./flpylink_VERSION_amd64.deb
# Arch Linux / CachyOS
sudo pacman -U ./flpylink-VERSION-REV-x86_64.pkg.tar.zst
```

The package conflicts with and replaces the APT `remmina` / `remmina-common` packages. User profiles and Secret Service credentials are stored outside the package and are not removed by the package transaction.

Before replacing an existing Remmina installation, read [docs/INSTALL.md](docs/INSTALL.md).
## Data compatibility

FlpyLink deliberately reuses the existing Remmina data model:

- profiles: `~/.local/share/remmina/*.remmina`
- preferences: `~/.config/remmina/remmina.pref`
- saved credentials: Secret Service schema `org.remmina.Password`
- profile groups: `group=`
- profile tags: `labels=tag1,tag2`

Passwords are not migrated into plaintext files. See [docs/SECURITY.md](docs/SECURITY.md) for the credential and SFTP security model.

## Build from source

Development dependencies are bootstrapped into repository-private directories; the bootstrap scripts do not install system packages automatically.

```bash
git clone https://github.com/flpyuk/flpylink.git
cd flpylink
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

For component details, see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
## Roadmap

Native RDP and VNC MVP pages now share the same `SessionWindow` as SSH/SFTP. The next priorities are RDP channel/feature completeness (clipboard, audio, drives, RD Gateway, dynamic resolution and multi-monitor), VNC polish, then native SPICE and broader quality work toward 1.0.

See [docs/ROADMAP.md](docs/ROADMAP.md) for milestones and acceptance criteria.

## Documentation

- [Installation and migration](docs/INSTALL.md)
- [Roadmap](docs/ROADMAP.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Security model](docs/SECURITY.md)
- [Release policy and history](docs/RELEASES.md)
- [Development TODO](docs/TODO.md)
- [中文说明](README.zh-CN.md)

## Contributing

Bug reports, design discussion and pull requests are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) before changing profile persistence, credential handling or protocol session code.

## Upstream and license

This repository is derived from the Remmina project and retains its history, copyright notices and GPL licensing. The original Remmina project lives at <https://gitlab.com/Remmina/Remmina>.

FlpyLink is distributed under **GNU GPL v2 or later**, subject to the notices and exceptions in [COPYING](COPYING), [LICENSE](LICENSE) and [LICENSE.OpenSSL](LICENSE.OpenSSL). Existing upstream authors remain credited in [AUTHORS](AUTHORS).
