# Arch Linux and CachyOS packaging

[Documentation](docs/README.md) / Arch packaging

For prebuilt packages, use the [download and checksum instructions](docs/INSTALL.md#arch-linux--cachyos). This guide covers building the current checkout into a pacman package and checking it before distribution.

## Build and install

Install the Arch `base-devel` tools first. Run the following command as a regular user from the repository root.

```bash
makepkg -si
```

`makepkg -si` resolves dependencies with pacman, builds the Qt client and installs the package. The [PKGBUILD](PKGBUILD) uses system Qt 6, KF6/KIO, QTermWidget, FreeRDP, LibVNCClient and libsecret. Generated build files stay under `.makepkg/`. The package uses the filename pattern `flpylink-VERSION-REV-x86_64.pkg.tar.zst`.

> [!IMPORTANT]
> Installing FlpyLink replaces the former `remmina-qt` package and conflicts with upstream `remmina` because both install shared desktop integration files. Review pacman’s proposed changes first. Existing [profiles and credentials](docs/INSTALL.md#user-data) remain in place.

## Check a package before installation

To build without installing FlpyLink, use `makepkg -s` in a clean checkout. Both build commands run the [native Linux tests](ci/test-linux.sh). Inspect the resulting package from the repository root.

```bash
package="$(makepkg --packagelist)"
pacman -Qip "$package"
bash qt/tests/verify-arch-mcp-package.sh "$package"
```

The verification script extracts the package into a temporary directory, checks library dependencies and launchers, and exercises MCP and shared GUI sessions with an isolated home and D-Bus.

| Installed path | Purpose |
| --- | --- |
| `/usr/bin/flpylink` | Desktop launcher and the `flpylink mcp` subcommand |
| `/usr/libexec/flpylink/` | Application binaries, private helpers and KIO plugins |
| `/usr/libexec/flpylink/flpylink-source.txt` | Source revision and version in CI release packages |

## Release maintenance

1. Keep the project version in [qt/CMakeLists.txt](qt/CMakeLists.txt) and `pkgver` in [PKGBUILD](PKGBUILD) in sync. Reset `pkgrel` to `1` for a new application version. Increment it for a packaging revision.
2. Regenerate [.SRCINFO](.SRCINFO) and inspect the diff.
3. Check the release metadata and the [tag format](docs/RELEASES.md#version-and-channel) before publishing.

```bash
makepkg --printsrcinfo > .SRCINFO
git diff -- PKGBUILD .SRCINFO qt/CMakeLists.txt
bash ci/linux-packages.sh metadata
```

The [Linux workflow](.github/workflows/debian13.yml) builds in a clean Arch container and checks fresh installs and upgrades in separate containers. The [release policy](docs/RELEASES.md) covers the combined Debian and Arch package manifest and checksums.
