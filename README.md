# Remmina Qt

**Remmina Qt** is an experimental Qt 6 / KDE frontend derived from [Remmina](https://gitlab.com/Remmina/Remmina).
Its goal is to keep Remmina's mature profile format and credential storage while gradually replacing the GTK desktop/session UI with native Qt components.

> This is an independent fork and is **not an official Remmina release**.

[![Release](https://img.shields.io/github/v/release/ifloppy/remmina-qt?display_name=tag)](https://github.com/ifloppy/remmina-qt/releases)
[![License](https://img.shields.io/badge/license-GPL--2.0%2B-blue)](COPYING)

**Current release: v0.16.0**

- Native Qt connection manager, profile editor, preferences, tray and session window.
- Native SSH sessions using QTermWidget + system OpenSSH.
- Native SFTP file manager using KDE KIO, with a controllable transfer queue.
- Remmina-compatible groups and `labels=` tags.
- Existing Remmina Secret Service credentials are reused without writing passwords into profile files.
## Protocol status

| Protocol | Status | Backend |
|---|---|---|
| SSH | ✅ Native | Qt + QTermWidget + OpenSSH |
| SFTP | ✅ Native | Qt + KIO + SSHFS for external drag-out |
| RDP | 🛠 Planned | Native FreeRDP page is the next major milestone |
| VNC | 🛠 Planned | Native Qt session page planned |
| SPICE | 🛠 Planned | Native Qt session page planned |
| X2Go / WWW / EXEC | ⏳ Not yet migrated | Later roadmap |

The packaged release intentionally does **not** bundle the legacy GTK Remmina executable. If you install the `.deb`, RDP/VNC/SPICE are currently unavailable until their native Qt pages are implemented.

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
- **Tabbed SSH sessions** with copy/paste, search, reconnect, fullscreen and SFTP integration.
- **SFTP file manager** with back/forward/home navigation, mouse side buttons, upload/download, rename, delete and context menus.
- **Transfer queue** with size, transferred bytes, live speed, ETA, progress, pause/resume/cancel and a resizable pane.
- **External SFTP drag-out** through a read-only SSHFS-backed local `file://` path, avoiding a second Dolphin/KIO login.
- **Single-instance + tray integration** for Plasma desktop use.

## Install

The first binary release targets **Debian Sid amd64** and is primarily tested on **KDE Plasma / Wayland**.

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

The next priority is a **native RDP session page backed by FreeRDP 3** inside the same `SessionWindow` used by SSH and SFTP. After that, the project will work toward RDP feature completeness, VNC, SPICE, packaging/CI and eventually a Qt-only 1.0 release.

See [docs/ROADMAP.md](docs/ROADMAP.md) for milestones and acceptance criteria.

## Documentation

- [Installation and migration](docs/INSTALL.md)
- [Roadmap](docs/ROADMAP.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Security model](docs/SECURITY.md)
- [Release policy and history](docs/RELEASES.md)
- [中文说明](README.zh-CN.md)

## Contributing

Bug reports, design discussion and pull requests are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) before changing profile persistence, credential handling or protocol session code.

## Upstream and license

This repository is derived from the Remmina project and retains its history, copyright notices and GPL licensing. The original Remmina project lives at <https://gitlab.com/Remmina/Remmina>.

Remmina Qt is distributed under **GNU GPL v2 or later**, subject to the notices and exceptions in [COPYING](COPYING), [LICENSE](LICENSE) and [LICENSE.OpenSSL](LICENSE.OpenSSL). Existing upstream authors remain credited in [AUTHORS](AUTHORS).
