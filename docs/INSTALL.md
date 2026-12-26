# Installation and migration

[Documentation](README.md) / Installation

[Install a package](#install-the-release-package) · [Upgrade](#upgrade) · [Back up user data](#user-data) · [Uninstall](#uninstall) · [Build from source](#build-from-source)

FlpyLink publishes Linux packages for **Debian 13 amd64** and **Arch Linux x86_64**. CachyOS uses the Arch package. Both packages install the desktop app and its MCP helper together.

> [!IMPORTANT]
> Both packages replace the former `remmina-qt` package and conflict with upstream `remmina`. Debian also replaces `remmina-common`. Review the package manager’s proposed changes before confirming. If your work requires SPICE or advanced RDP channels, keep your current client. FlpyLink supports SSH, SFTP, FTP, direct RDP and VNC.

## Install the release package

Download **both files** for your system from [FlpyLink v0.22.0](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0). Keep the original filenames in the same folder and run the matching command from that folder. Each command checks the download before starting the installer.

### Debian 13

[Download .deb](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink_0.22.0_amd64.deb) · [Download SHA-256 checksum](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink_0.22.0_amd64.deb.sha256)

```bash
sha256sum --check flpylink_0.22.0_amd64.deb.sha256 &&
  sudo apt install ./flpylink_0.22.0_amd64.deb
```

If you later run `apt autoremove`, review the list first. Other applications may still use libraries such as FreeRDP or VTE.

### Arch Linux / CachyOS

[Download .pkg.tar.zst](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink-0.22.0-1-x86_64.pkg.tar.zst) · [Download SHA-256 checksum](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink-0.22.0-1-x86_64.pkg.tar.zst.sha256)

```bash
sha256sum --check flpylink-0.22.0-1-x86_64.pkg.tar.zst.sha256 &&
  sudo pacman -U ./flpylink-0.22.0-1-x86_64.pkg.tar.zst
```

The `-1` in the filename is the Arch package revision. To build your own package, see [Arch packaging](../Arch-Packaging.md).

### First launch

Run `flpylink --version` in your desktop session. Both packages report `FlpyLink 0.22.0`. Open **FlpyLink** from the application menu or run `flpylink`.

| If you see… | Check |
| --- | --- |
| Missing Chinese characters | Install `fonts-noto-cjk` on Debian or `noto-fonts-cjk` on Arch. |
| Poor terminal font rendering | Try `fonts-dejavu-core` on Debian or `ttf-dejavu` on Arch. |
| An older version on the command line | Run `type -a flpylink`. A development install in `~/.local/bin` may take precedence over `/usr/bin/flpylink`. |

## Upgrade

1. Save drafts and finish transfers. Quitting disconnects active sessions and stops SSH port forwarding.
2. Choose **退出 FlpyLink** (Quit FlpyLink) from the tray menu. Closing a window may leave the desktop process running.
3. [Install the new package](#install-the-release-package) over the existing version. Your profiles, preferences and wallet entries stay in place.
4. [Check the version](#first-launch), reopen FlpyLink and reconnect any MCP clients to refresh their tool lists.

### Migrating from RemminaQt

FlpyLink keeps the previous profile format, wallet entries, Qt settings paths and D-Bus identifiers. Use `flpylink` to launch the desktop app. For [MCP clients](MCP.md), set the command to `/usr/bin/flpylink` with the single argument `mcp`.

After SSH login, SFTP can reuse a matching key in FlpyLink’s temporary agent. Quitting clears the agent. If you previously saved the passphrase only for SSH, opening SFTP first after a restart may require one unlock. See [SFTP credentials](SECURITY.md#sftp).

## User data

The package manager leaves these items in place on upgrade and removal.

| Data | Default Linux location |
| --- | --- |
| Connection profiles and trash | `~/.local/share/remmina/*.remmina` and `~/.local/share/remmina/.trash/` |
| Shared preferences | `~/.config/remmina/remmina.pref` |
| Qt preferences, SSH layouts and forwarding rules | `~/.config/Remmina/Remmina Qt.conf` |
| Saved credentials | KWallet or Secret Service |

<details>
<summary>Back up profiles and preferences before upgrading</summary>

Run this in Bash from a private directory outside the folders listed above. It creates a timestamped archive there using GNU tar and Zstandard. Adjust the paths if you use custom XDG directories.

```bash
(
  umask 077
  paths=()
  for path in .local/share/remmina .config/remmina .config/Remmina; do
    [[ -d "$HOME/$path" ]] && paths+=("$path")
  done
  if (( ${#paths[@]} )); then
    archive="flpylink-$(date +%Y%m%d-%H%M%S).tar.zst"
    tar -C "$HOME" -caf "$archive" "${paths[@]}" && printf 'Saved %s\n' "$archive"
  else
    printf 'No default profile or settings directories found.\n'
  fi
)
```

Keep the archive private. Make separate backups of your wallet and any SSH private keys stored outside these directories.

</details>

## Uninstall

| System | Command |
| --- | --- |
| Debian | `sudo apt remove flpylink` |
| Arch Linux / CachyOS | `sudo pacman -R flpylink` |

These commands remove the application. Delete [user data](#user-data) separately only if you intend to erase it.

## Build from source

On Debian amd64, run the following from the repository root. The bootstrap scripts use APT to download dependencies into the checkout. The build uses private Qt, KF6 and QTermWidget directories.

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

For a temporary development install under `~/.local`, see [the user install script](../dev/install-qt-user.sh). Other distributions may work with compatible dependencies. See the [Qt development guide](../qt/README.md) for the build and test workflow.

## GitHub Actions artifacts

The [Linux workflow](../.github/workflows/debian13.yml) tests fresh installs and upgrades before assembling a candidate. Only a matching tag push to the project repository can publish the packages, checksums and manifest. See the [release policy](RELEASES.md) for details.
