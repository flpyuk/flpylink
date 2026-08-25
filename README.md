# Remmina Qt

**Remmina Qt** is an experimental Qt 6 / KDE frontend derived from [Remmina](https://gitlab.com/Remmina/Remmina).
Its goal is to keep Remmina's mature profile format and credential storage while gradually replacing the GTK desktop/session UI with native Qt components.

> This is an independent fork and is **not an official Remmina release**.

[![Release](https://img.shields.io/github/v/release/ifloppy/remmina-qt?display_name=tag)](https://github.com/ifloppy/remmina-qt/releases)
[![Debian 13 CI/CD](https://github.com/ifloppy/remmina-qt/actions/workflows/debian13.yml/badge.svg)](https://github.com/ifloppy/remmina-qt/actions/workflows/debian13.yml)
[![License](https://img.shields.io/badge/license-GPL--2.0%2B-blue)](COPYING)

**Latest release: v0.16.0 · `main` development version: 0.18.0**

- Native Qt connection manager, profile editor, preferences, tray and session window.
- Profile-driven `remmina-qtctl` automation for SSH commands, shared GUI-terminal control and remote file operations without putting passwords on argv.
- Native SSH sessions using QTermWidget + system OpenSSH, with an agent bridge that can inspect and operate the exact GUI PTY the user is viewing.
- Native SFTP file manager using KDE KIO, with a controllable transfer queue and server-side-first remote copy/move semantics.
- Remmina-compatible groups and `labels=` tags.
- Existing Remmina Secret Service credentials are reused without writing passwords into profile files.
## Protocol status

| Protocol | Status | Backend |
|---|---|---|
| SSH | ✅ Native | Qt + QTermWidget + OpenSSH |
| SFTP | ✅ Native | Qt + KIO + SSHFS for external drag-out |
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
## Highlights

- **Qt-native connection manager** with groups, tag filters, search, card-based profiles and KDE Global Menu support.
- **Compatible profile editor** that preserves unknown Remmina keys and writes backups before edits.
- **Credential-safe duplication**: copying a profile also copies saved password, SSH passphrase and gateway password entries inside Secret Service.
- **Tabbed SSH sessions** with copy/paste, search, reconnect, fullscreen, SFTP integration, automatic focus on tab switches, cloning and middle-click close; a per-tab ephemeral ID lets `remmina-qtctl` share the exact visible terminal with an AI/automation agent.
- **Session connection manager access** from an already-connected window, so another saved profile can be opened without returning manually to the original window.
- **SFTP file manager** with back/forward/home navigation, mouse side buttons, Enter-to-open, upload/download, rename, delete and context menus; same-host copy/move prefer remote server-side operations instead of download/re-upload relays.
- **Remote file edit sync**: files opened through SFTP are watched locally; changed content is offered for upload when Remmina becomes active again, with a remote-change conflict check before overwrite.
- **Transfer queue** with size, transferred bytes, live speed, ETA, progress, pause/resume/cancel and a resizable pane.
- **External SFTP drag-out** through a read-only SSHFS-backed local `file://` path, avoiding a second Dolphin/KIO login.
- **Single-instance + tray integration** for Plasma desktop use.

## Command-line automation

`remmina-qtctl` resolves the same saved profiles as the GUI. Credentials stay behind the existing Secret Service / askpass boundary: passwords are not accepted as CLI arguments and the automation path refuses to fall back to a password dialog.

```bash
remmina-qtctl profile list
remmina-qtctl exec "My server" -- uptime
remmina-qtctl session list
remmina-qtctl session view <session-id>
remmina-qtctl session send <session-id> -- 'systemctl status nginx'
remmina-qtctl session key <session-id> Enter
remmina-qtctl pty "My server"
remmina-qtctl sftp ls "My server" /var/log
remmina-qtctl sftp cp "My server" /srv/app/config.yml /srv/app/config.yml.bak
remmina-qtctl sftp mv "My server" /srv/app/new.yml /srv/app/config.yml
remmina-qtctl sftp get "My server" /var/log/example.log ./example.log
remmina-qtctl sftp put "My server" ./config.yml /tmp/config.yml
```

When a GUI SSH tab is already open, `session list/view/send/key` operate that exact QTermWidget/PTY over the per-user D-Bus session bus: `view` returns the current terminal screen without scrollback, while `send` and `key` inject input into the same PTY the user can see. `pty`/`shell`/`connect` remain available when an agent needs a separate SSH connection.

Profile-based operations reuse host, port, username, authentication mode, private key/certificate, proxy command and related SSH settings. Same-host SFTP `cp` and `mv` are executed on the remote server; `get` and `put` are the explicit client-transfer operations. Interactive CLI automation only uses already-available authentication material and does not prompt for a missing password.

## Install

Binary CI/CD now targets **Debian 13 amd64** using only Debian 13 system development/runtime packages. KDE Plasma / Wayland remains the primary desktop test environment.

```bash
sudo apt install ./remmina-qt_0.16.0_amd64.deb
```

The package conflicts with and replaces the APT `remmina` / `remmina-common` packages. User profiles and Secret Service credentials are stored outside the package and are not removed by the package transaction.

Before replacing an existing Remmina installation, read [docs/INSTALL.md](docs/INSTALL.md).
## Data compatibility

Remmina Qt deliberately reuses the existing Remmina data model:

- profiles: `~/.local/share/remmina/*.remmina`
- preferences: `~/.config/remmina/remmina.pref`
- saved credentials: Secret Service schema `org.remmina.Password`
- profile groups: `group=`
- profile tags: `labels=tag1,tag2`

Passwords are not migrated into plaintext files. See [docs/SECURITY.md](docs/SECURITY.md) for the credential and SFTP security model.

## Build from source

Development dependencies are bootstrapped into repository-private directories; the bootstrap scripts do not install system packages automatically.

```bash
git clone https://github.com/ifloppy/remmina-qt.git
cd remmina-qt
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

Remmina Qt is distributed under **GNU GPL v2 or later**, subject to the notices and exceptions in [COPYING](COPYING), [LICENSE](LICENSE) and [LICENSE.OpenSSL](LICENSE.OpenSSL). Existing upstream authors remain credited in [AUTHORS](AUTHORS).
