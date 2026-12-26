# Installation and migration

## Supported release targets

The release CI baselines are **Debian 13 amd64** and **Arch Linux x86_64**, primarily tested for the Qt/KDE desktop path. CachyOS uses the Arch package format and can install the same `.pkg.tar.zst` artifact with pacman.

Other Linux systems may build the source successfully if they provide compatible Qt 6, KF6/KIO, libsecret, OpenSSH components, but they are not release-tested yet.

## Important protocol warning

The FlpyLink Debian package conflicts with and replaces the legacy `remmina-qt` package and the upstream APT `remmina` / `remmina-common` packages. The Arch package replaces legacy `remmina-qt` and conflicts with upstream pacman `remmina`. FlpyLink supports SSH, SFTP, FTP, direct RDP and VNC sessions. SPICE and advanced RDP channel features remain unavailable.

If you still depend on those protocols, keep the upstream Remmina package until the corresponding Qt pages are implemented.

## Migrating from RemminaQt

FlpyLink keeps the previous profile and wallet formats, Qt settings paths and D-Bus identifiers so existing configurations continue to work. Launch the desktop with `flpylink`. For [MCP clients](MCP.md), set the command to `flpylink` with the single argument `mcp`.

## User data

The package manager leaves the following user data in place.

- `~/.local/share/remmina/*.remmina`
- `~/.local/share/remmina/.trash/`
- `~/.config/remmina/remmina.pref`
- `~/.config/Remmina/Remmina Qt.conf` (includes SSH panel layout and saved forwarding rules)
- credentials in KWallet or Secret Service

To back up existing profiles and preferences in their default Linux locations, run this Bash snippet before an upgrade.

```bash
(
  umask 077
  paths=()
  for path in .local/share/remmina .config/remmina .config/Remmina; do
    [[ -d "$HOME/$path" ]] && paths+=("$path")
  done
  (( ${#paths[@]} )) && tar -C "$HOME" -caf "flpylink-$(date +%Y%m%d-%H%M%S).tar.zst" "${paths[@]}"
)
```

Keep this archive private. Wallet entries and SSH private keys stored outside these directories need separate backups.

## Install the release package

Download your package and its matching `.sha256` file from the [v0.22.0 release](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0). Run the commands for your system in the download directory. Continue only if the checksum matches.

### Debian 13

```bash
sha256sum --check flpylink_0.22.0_amd64.deb.sha256 &&
  sudo apt install ./flpylink_0.22.0_amd64.deb
```

Review the packages that `apt autoremove` proposes after replacing upstream Remmina. APT may mark libraries such as FreeRDP or VTE as automatically installed even if you still use them elsewhere.

### Arch Linux / CachyOS

```bash
sha256sum --check flpylink-0.22.0-1-x86_64.pkg.tar.zst.sha256 &&
  sudo pacman -U ./flpylink-0.22.0-1-x86_64.pkg.tar.zst
```

You can also build the package directly from a source checkout.

```bash
makepkg -si
```

See [Arch packaging](../Arch-Packaging.md) for package-maintenance details.

## Upgrade

1. Save drafts and finish transfers. Quitting disconnects active sessions and stops SSH port forwarding.
2. Choose **退出 FlpyLink** (Quit FlpyLink) from the tray menu. Closing a window may leave the desktop process running.
3. Use the [package commands above](#install-the-release-package) to upgrade in place. Profiles and credentials stay in their existing locations.
4. Run `flpylink --version` and check for `FlpyLink 0.22.0`. Reopen the desktop and reconnect any MCP clients so they use the updated helper and tool list.

After an SSH login, SFTP can reuse the matching private key in FlpyLink's temporary agent. Quitting clears the agent. If you open SFTP first after a restart and previously saved a passphrase only for SSH, the file tab may ask you to unlock the key once. See [SFTP credentials](SECURITY.md#sftp).

## Uninstall

```bash
# Debian
sudo apt remove flpylink

# Arch Linux / CachyOS
sudo pacman -R flpylink
```

This removes package-owned application files but leaves user profiles and credentials untouched. Remove user data manually only if you explicitly want to erase it.

## Build from source

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

The bootstrap/build flow uses repository-private dependency directories so development can proceed without overwriting system Qt/KF6/QTermWidget installations.

For a temporary user-local development install, `dev/install-qt-user.sh` still exists, but release users should prefer the native `.deb` or `.pkg.tar.zst` package so package ownership is explicit.

## GitHub Actions artifacts

The [Linux workflow](../.github/workflows/debian13.yml) builds and tests both
packages, checks fresh installs and upgrades, then assembles one candidate for
the commit. Only a matching tag push to the upstream repository can publish
a [release](RELEASES.md) with both packages, their checksums and a manifest.
