# Ubuntu packaging archive

[Documentation](docs/README.md) / Legacy Ubuntu packaging

> [!NOTE]
> These notes describe the historical GTK Remmina packaging workflow. FlpyLink publishes Linux packages for Debian 13 and Arch Linux. See [Installation and migration](docs/INSTALL.md) for current downloads and [Qt development](qt/README.md) for source builds.

## Historical Launchpad workflow

The inherited [Ubuntu build script](scripts/ubuntu-build.sh) targeted Ubuntu `yakkety`, `wily`, `xenial` and `trusty`. It reads version information from the original top-level CMake project and expects a `debian/changelog` in the archived source. The current FlpyLink release uses [qt/CMakeLists.txt](qt/CMakeLists.txt) and a [separate Debian package builder](packaging/build-deb.sh).

The original workflow required a Launchpad account, a registered public GPG key and matching local signing credentials. Maintainers set `DEBFULLNAME` and `DEBEMAIL` to match the key’s user ID.

| Step | Historical behavior |
| --- | --- |
| Prepare the changelog | The `-d` flag added a development entry. Official packages required a manually maintained `debian/changelog`. |
| Build | The script cleared `build-ubuntu/`, exported the committed source and ran `debuild` for each series. |
| Upload | Maintainers used `dput` to submit the generated `.changes` files to their Launchpad PPA. |
| Update distribution patches | Maintainers managed Debian patches with `quilt`. |
