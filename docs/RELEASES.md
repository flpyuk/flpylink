# Releases

## Versioning

During the migration period, FlpyLink uses `0.x.y` versions:

- minor releases (`0.x.0`) mark user-visible migration/features;
- patch releases (`0.x.y`) contain focused fixes that should not change the compatibility contract;
- Git tags use `vX.Y.Z`; packaging-only revisions may use `vX.Y.Z-N`, where N is the Arch package revision.

A 1.0 version is reserved for the Qt-only core-protocol criteria described in [ROADMAP.md](ROADMAP.md).

## Release artifacts

New builds produce `flpylink_VERSION_amd64.deb` (Debian 13) and `flpylink-VERSION-REV-x86_64.pkg.tar.zst` (Arch Linux/CachyOS). Historical release filenames and notes are retained. Binary artifacts are platform-specific and must state the distribution/architecture they were built and tested on. Release notes should include a SHA-256 checksum for manually downloaded packages.

The source tree remains the authoritative source for license and build instructions. Release packages must not silently bundle credentials, user profiles or machine-specific configuration.

## Release checklist

1. Set the Qt project version and `PKGBUILD` version/revision together. Refresh
   `.SRCINFO` on Arch with `makepkg --printsrcinfo > .SRCINFO`; run
   `bash ci/linux-packages.sh metadata`. Do not reuse a published version.
2. Commit the candidate. Run **FlpyLink Linux CI/CD → Run workflow** on its
   branch, **without a tag**, or run the same checks locally with Docker:
   ```bash
   export FLPYLINK_DIST="$(mktemp -d)"
   CMAKE_BUILD_PARALLEL_LEVEL=2 bash ci/linux-packages.sh check
   bash ci/linux-packages.sh verify
   ```
   Append `debian13` or `archlinux` for one target. Builds read only tracked
   files at HEAD. Use a fresh output directory; no host packages are installed.
3. Require both build and both fresh-install jobs to pass. Download the two
   packages and both SHA-256 files from **that run**, not a previous build
   with the same filename. Use `FLPYLINK_DIST=/path/to/files bash ci/linux-packages.sh verify`
   to check the four files. Confirm the Qt UI and AI workflows on that commit.
4. Only an explicitly approved **push of a matching version tag** publishes
   after those checks. Pull requests, branch pushes and manual runs never
   publish, even if a manual run selects a tag.

## macOS (separate candidate)

See [macOS release candidate and gates](MACOS.md). The manual macOS workflow
does not add an unnotarized DMG to the Linux Release.

## First release

- [v0.16.0 release notes](releases/v0.16.0.md)

v0.16.0 is the first public Remmina Qt release and establishes the SSH/SFTP-focused baseline before native RDP work begins.

## Unified Session Manager

- [v0.20.0 release notes](releases/v0.20.0.md)
