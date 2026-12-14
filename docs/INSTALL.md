# Installation and migration

## Supported release targets

The release CI baselines are **Debian 13 amd64** and **Arch Linux x86_64**, primarily tested for the Qt/KDE desktop path. CachyOS uses the Arch package format and can install the same `.pkg.tar.zst` artifact with pacman.

Other Linux systems may build the source successfully if they provide compatible Qt 6, KF6/KIO, libsecret, OpenSSH components, but they are not release-tested yet.

## Important protocol warning

The FlpyLink Debian package conflicts with and replaces the legacy `remmina-qt` package and the upstream APT `remmina` / `remmina-common` packages. The Arch package replaces legacy `remmina-qt` and conflicts with upstream pacman `remmina`. Current `main` provides native SSH, SFTP, direct RDP and VNC sessions. SPICE and advanced RDP channel features are not yet implemented.

If you still depend on those protocols, keep the upstream Remmina package until the corresponding Qt pages are implemented.

## Migrating from RemminaQt

FlpyLink was formerly named RemminaQt. It keeps existing Remmina-profile and wallet formats and the previous D-Bus identifiers so local configurations continue to work. Use `flpylink` and `flpylink mcp` for new launches. Download the FlpyLink-named package from [Releases](https://github.com/flpyuk/flpylink/releases) when it is available; older releases keep their original names. Replace the filename placeholders below with the downloaded asset.

## User data

Package installation/removal does not own these user files:

- `~/.local/share/remmina/*.remmina`
- `~/.local/share/remmina/.trash/`
- `~/.config/remmina/remmina.pref`
- desktop Secret Service entries under `org.remmina.Password`
A package transaction should therefore preserve existing profiles and saved passwords. Even so, backing up the profile/config files before replacing an established installation is recommended:

```bash
tar -C "$HOME" -caf remmina-profile-backup.tar.zst \
  .local/share/remmina .config/remmina
```

This archive does **not** contain Secret Service credentials; those remain in your desktop keyring.

## Install the release package

### Debian 13

Download the `.deb` from the GitHub release and install it with APT so dependencies and package conflicts are handled in one transaction:

```bash
sudo apt install ./flpylink_VERSION_amd64.deb
```

Do not run `apt autoremove` blindly after replacing upstream Remmina; APT may mark libraries such as FreeRDP/VTE as automatically installed even if you still use them elsewhere.

### Arch Linux / CachyOS

Download the `.pkg.tar.zst` from the same GitHub release and install it through pacman:

```bash
sudo pacman -U ./flpylink-VERSION-REV-x86_64.pkg.tar.zst
```

Or build the package directly from a source checkout:

```bash
makepkg -si
```

See `Arch-Packaging.md` for package-maintenance details.

Expected command after either installation:

```bash
flpylink --version
```

## Upgrade

Install a newer release package over the existing package with the native package manager:

```bash
# Debian
sudo apt install ./flpylink_VERSION_amd64.deb

# Arch Linux / CachyOS
sudo pacman -U ./flpylink-VERSION-REV-x86_64.pkg.tar.zst
```

Profiles and Secret Service credentials stay in the same locations.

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

Every push to `main` and pull request runs the Debian 13 build inside a clean
`debian:13` container. The workflow compiles against Debian 13 system headers,
runs the hermetic CTest suite, builds a `.deb`, and uploads the package plus
its SHA-256 file as a workflow artifact.

Every push to `main`, pull request, release tag and manual workflow dispatch also
builds the root `PKGBUILD` inside a clean Arch Linux container. That package runs
the CTest suite during `makepkg`, then a second fresh Arch Linux container
installs the resulting `.pkg.tar.zst` and verifies both command entry points and
linked libraries.

After all Debian and Arch build/install checks succeed for a tag, the verified
`.deb`, `.pkg.tar.zst`, and their SHA-256 files are uploaded to the matching
GitHub Release (or a new release is created when one does not exist).
