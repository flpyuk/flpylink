# Installation and migration

## Supported release target

The v0.16.0 binary package is built for **Debian Sid amd64** and primarily tested on **KDE Plasma / Wayland**.

Other Linux systems may build the source successfully if they provide compatible Qt 6, KF6/KIO, libsecret, OpenSSH and SSHFS components, but they are not release-tested yet.

## Important protocol warning

The `.deb` conflicts with and replaces the upstream APT `remmina` / `remmina-common` packages. The current packaged Qt client has native SSH and SFTP, but **does not yet provide native RDP, VNC or SPICE sessions**.

If you still depend on those protocols, keep the upstream Remmina package until the corresponding Qt pages are implemented.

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

Download `remmina-qt_0.16.0_amd64.deb` from the GitHub release and install it with APT so dependencies and package conflicts are handled in one transaction:

```bash
sudo apt install ./remmina-qt_0.16.0_amd64.deb
```

Expected command after installation:

```bash
remmina-qt --version
# Remmina Qt 0.16.0
```

Do not run `apt autoremove` blindly after replacing upstream Remmina; APT may mark libraries such as FreeRDP/VTE as automatically installed even if you still use them elsewhere.
## Upgrade

Future `.deb` releases can be installed over the existing package with the same command:

```bash
sudo apt install ./remmina-qt_NEW_VERSION_amd64.deb
```

Profiles and Secret Service credentials stay in the same locations.

## Uninstall

```bash
sudo apt remove remmina-qt
```

This removes package-owned application files but leaves user profiles and credentials untouched. Remove user data manually only if you explicitly want to erase it.

## Build from source

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

The bootstrap/build flow uses repository-private dependency directories so development can proceed without overwriting system Qt/KF6/QTermWidget installations.

For a temporary user-local development install, `dev/install-qt-user.sh` still exists, but release users should prefer the `.deb` so package ownership is explicit.
