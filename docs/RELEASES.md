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

## First release

- [v0.16.0 release notes](releases/v0.16.0.md)

v0.16.0 is the first public Remmina Qt release and establishes the SSH/SFTP-focused baseline before native RDP work begins.

## Unified Session Manager

- [v0.20.0 release notes](releases/v0.20.0.md)
