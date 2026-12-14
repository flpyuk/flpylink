# Arch Linux / CachyOS packaging

FlpyLink ships an Arch `PKGBUILD` at the repository root. It builds against
system Qt 6, KF6/KIO, QTermWidget, FreeRDP, LibVNCClient and libsecret packages
instead of the Debian-oriented private dependency directories used by the local
development bootstrap scripts.

## Build and install

From the repository root:

```bash
makepkg -si
```

`makepkg` resolves the dependencies through pacman, runs the CTest suite and
produces a package named like:

```text
flpylink-VERSION-REV-x86_64.pkg.tar.zst
```

Install an already-built release package with:

```bash
sudo pacman -U ./flpylink-VERSION-REV-x86_64.pkg.tar.zst
```

The package replaces the former `remmina-qt` package and conflicts with the upstream Arch `remmina` package because both
install shared Remmina desktop integration files. User profiles and Secret
Service credentials under the home directory are not package-owned and are
left untouched.

## Release maintenance

When changing the application version, keep these values in sync:

- `qt/CMakeLists.txt`: `project(RemminaQtShell VERSION ...)`
- `PKGBUILD`: `pkgver=...`
- Git tag: `v...`

Then regenerate `.SRCINFO`:

```bash
makepkg --printsrcinfo > .SRCINFO
```

Tags matching `v*` are built in a clean Arch Linux container by GitHub Actions.
The workflow runs the package tests, installs the resulting package into a
second fresh Arch Linux container, checks both CLI entry points and verifies
that the installed ELF binaries have no unresolved shared libraries. The
verified `.pkg.tar.zst` and SHA-256 file are then attached to the GitHub Release
alongside the Debian package.
