# Linux release policy

[Documentation](README.md) / Release engineering

[Versions](#version-and-channel) · [Local builds](#local-verification-no-tag-or-publish) · [Upgrades](#upgrade-tests) · [Publication](#candidate-review-and-publication) · [Other platforms](#other-platforms)

For downloads and user-facing changes, see [v0.22.0](releases/v0.22.0.md) and [installation](INSTALL.md). This guide describes the [Linux workflow](../.github/workflows/debian13.yml) for maintainers.

**Build both packages → verify clean installs → test upgrades → check one manifest → publish from a matching tag.** Only a tag push to `flpyuk/flpylink` can publish.

## Version and channel

Use `0.x.0` for features and `0.x.y` for focused fixes. A 1.0 release has
additional [protocol and data-compatibility requirements](ROADMAP.md).
Update Qt's project version in `qt/CMakeLists.txt` and `pkgver` in
`PKGBUILD` together. Reset `pkgrel=1` on a new version. For a packaging-only
change increase `pkgrel`. Refresh `.SRCINFO` on Arch with
`makepkg --printsrcinfo > .SRCINFO`. Never reuse a published package version.

| Event or ref (example) | Debian 13 amd64 | Arch x86_64 | Public behavior |
| --- | --- | --- | --- |
| Branch / PR | 0.22.0 | 0.22.0-1 | CI artifacts only |
| `preview-0.22.0-rc.1` | 0.22.0~rc.1 | 0.22.0rc1-1 | Prerelease, never Latest |
| `v0.22.0` | 0.22.0 | 0.22.0-1 | Stable release |
| `v0.22.0-2` with `pkgrel=2` | 0.22.0-2 | 0.22.0-2 | Packaging revision |

A manual run against a tag stops at candidate artifacts. Previews change the
version reported by the GUI and MCP to `0.22.0-rc.1`. For testers who need to
upgrade to the stable build, distribute a numbered preview rather than a
branch build: the branch version may sort equal to the future stable one.
Use a higher RC number after publishing a preview. Both package managers sort
the new preview after the previous stable 0.21.0-3 packages and before 0.22.0.

## Local verification (no tag or publish)

Use a clean checkout, Python ≥3.9, Bash, GNU tools and Docker on x86_64 Linux.
Builds use `git archive`, disposable Linux roots and distribution dependencies;
they never install packages on the development machine. Host Git credentials,
untracked sources and the developer's desktop wallet are not build inputs.

```bash
bash ci/linux-packages.sh metadata
python3 -B ci/test-release.py
# Print routes only; these do not run gh, create tags or upload anything.
GITHUB_EVENT_NAME=push GITHUB_REF=refs/tags/preview-0.22.0-rc.1 python3 ci/release.py dry-run
GITHUB_EVENT_NAME=push GITHUB_REF=refs/tags/v0.22.0 python3 ci/release.py dry-run

# Run the following in a fresh shell. Omit the next line for branch builds.
export GITHUB_REF=refs/tags/preview-0.22.0-rc.1
export FLPYLINK_DIST="$(mktemp -d)"
CMAKE_BUILD_PARALLEL_LEVEL=4 bash ci/linux-packages.sh check
bash ci/linux-packages.sh verify
python3 ci/release.py assets "$FLPYLINK_DIST"
(cd "$FLPYLINK_DIST" && sha256sum --strict -c SHA256SUMS)
```

Keep the same ref and checkout for verification. Append `debian13` or
`archlinux` to `build`, `verify`, `smoke`, `upgrade` or `check` to target one.
`check` builds, runs the required suite without skipped tests, then installs
in fresh roots. `ci/native_tests.py` checks the CTest inventory and a new
JUnit report against the same names. The [test inventory](../ci/native_tests.py)
lists 32 shared tests, including SSH panels and MCP connection approval.
Linux adds three tests for the private SFTP worker, mock wallet and desktop
session discovery, bringing its total to 35. The
release gate rejects omitted, disabled, failed, skipped and duplicate cases.
A test of a relocated `.app`-style settings layout on Linux is not a Mac run.

### Installed package checks

Both fresh installs and upgrades use the installed
`flpylink` / `flpylink mcp` launchers with a private D-Bus, an offscreen GUI
and a synthetic SSH process to check tab reuse, hidden startup and reattachment.
This requires `dbus-run-session` and `dbus-send` when testing extracted packages.
On minimal systems install a CJK font for the interface and a fixed-pitch face
for terminals (suggested packages: `fonts-noto-cjk` and `fonts-dejavu-core`
on Debian, `noto-fonts-cjk` and `ttf-dejavu` on Arch).
`check both` also assembles the manifest; for independent builds
run `bash ci/linux-packages.sh bundle` after checking both.

### Upgrade tests

The upgrade gate uses the pinned **0.20.1 preview** packages as its baseline.
To run the same checks locally, download both packages first.

```bash
export FLPYLINK_UPGRADE_FROM="$(mktemp -d)"
gh release download preview-0.20.1-rc.1 --repo flpyuk/flpylink \
  --pattern '*.deb' --pattern '*.pkg.tar.zst' --dir "$FLPYLINK_UPGRADE_FROM"
bash ci/linux-packages.sh upgrade
```

The baseline SHA-256 values are pinned in `qt/tests/upgrade_linux.py` and
checked **before** installation. The script compares versions with each native
package manager, opens a synthetic legacy profile via MCP, upgrades, checks the
installed GUI and helper bytes and reported versions, then compares the profile
and two preferences files byte-for-byte. This is not a test of a real wallet or
of replacing an already-running process. Restart the GUI after an upgrade.

### Optional native Wayland check

The standard Linux suite uses Qt's offscreen platform. To exercise native Qt
Wayland separately, run the following as a non-root user after building the
GUI, helpers, private KIO worker and editor test:

```bash
bash qt/tests/run-wayland-ui.sh build-qt
# Optional: save the four wide/narrow synthetic draft images to a new directory.
bash qt/tests/run-wayland-ui.sh build-qt build-qt/wayland-screenshots
```

This needs Bash, Linux user namespaces, bubblewrap, D-Bus, the Qt Wayland
plugin, Xvfb, xauth, xdpyinfo, xdotool, wayland-info, Weston with the X11
backend, desktop shell and Pixman renderer, Python 3 and standard shell
tools. Tested with Weston 15. To use local test-only dependencies rather
than install them, set `FLPYLINK_TEST_XVFB` to an Xvfb executable and
`FLPYLINK_TEST_WESTON_PREFIX` to an extracted Weston prefix (the directory
containing `bin/weston`, `lib/` and `share/weston/`). The fixture never downloads
software. Exit 77 means unavailable, not passed.

Xvfb supplies a private virtual seat for Weston, not an X11 fallback for
FlpyLink. The test removes DISPLAY from Qt, uses a disposable home, network
namespace and D-Bus, and checks native Wayland keyboard-enter events before
operating the connection manager, new-profile dialog and activity window.
It exercises the editor at 125% and 150% Qt scaling, including wide and
stacked draft comparisons. This is not a test of a particular user's
compositor, GPU or physical monitor. It is separate from the release gate.

### Isolated file transfers

For real SSH/SFTP behavior on an isolated Linux test machine, after a native
Qt build run both tests below as a non-root user with bubblewrap, user
namespaces, OpenSSH and D-Bus. They use ephemeral keys, a loopback-only server,
a temporary home and private bus. Exit 77 means unavailable, not passed.
```bash
bash qt/tests/run-sftp-passphrase-loopback.sh build-qt
bash qt/tests/run-sftp-transfers-loopback.sh build-qt
```

The optional FTP fixture needs Python 3.9+ with `pyftpdlib` installed for
the test interpreter, or a read-only test dependency directory supplied
as `FLPYLINK_TEST_FTP_SITE`. Both file fixtures run the actual Qt/KIO client
and disposable server in the same **private network namespace**. No outside
server, GUI session, password store or production files are used. A larger,
flat directory can be tested explicitly:

```bash
export FLPYLINK_TEST_TREE_FILES=1517 FLPYLINK_TEST_TREE_FLAT=1
bash qt/tests/run-sftp-transfers-loopback.sh build-qt
bash qt/tests/run-ftp-transfers-loopback.sh build-qt
```

The passphrase fixture tests an already unlocked key with a stale or missing
public key file, an unrelated agent identity, unattended access and wallet
reuse after restarting the client. A successful key match must allow listing
without a second passphrase prompt.

The Linux SFTP transfer fixture also starts the GUI's private agent. It keeps two tabs
on the same server open concurrently and verifies that the server accepted
the distinct temporary keys for the desktop-agent and private-key profiles.
The release suite requires the app-local KIO auth plugin and the system
SFTP worker. Verify the installed plugin in the private `kf6/kio` directory under
`/usr/libexec/flpylink` on Arch or `/usr/libexec/remmina-qt` on Debian.

Both tests exercise a manual review before any AI grant: cancellation, a
changed source, skip-existing, explicit overwrite and hidden-file exclusion.
They then check 391 paged directory entries, preview, recursive upload,
skip-existing, explicit overwrite, cancellation through both MCP and Qt,
revocation, recursive download and file content. The larger fixture verifies
1,524 deployed files per transport (including seven fixed controls). These
are optional local integration checks, not a hosted CI or WAN speed claim.

## Candidate review and publication

1. Download one `flpylink-linux-candidate` artifact after both builds, clean installs and upgrades pass. Keep packages from the same run together.
2. Compare `source_commit` in `release-manifest.json` with the reviewed commit. Verify `SHA256SUMS` before installation.
3. Check the installed revision in `/usr/libexec/flpylink/flpylink-source.txt` on Arch or `/usr/libexec/remmina-qt/flpylink-source.txt` on Debian. Minimal Arch roots can omit `/usr/share/doc`.
4. Tag only an approved release. After the tag workflow succeeds, verify the release page, its notes and the six public assets.

| Public asset | Count | Purpose |
| --- | --- | --- |
| `.deb` and `.pkg.tar.zst` | 2 | Debian and Arch installers |
| `.sha256` | 2 | Individual package checksums |
| `release-manifest.json` | 1 | Commit, version, architecture, sizes and hashes |
| `SHA256SUMS` | 1 | Both packages and the manifest |

Per-build records (`*.build.json`) stay internal. The release tooling rejects mixed commits, wrong versions, linked files, stale artifacts, malformed hashes and moved tags. It never overwrites a release.

> [!NOTE]
> Checksums detect inconsistent files. Publisher authentication requires a separate signature. Distribution repositories change over time, so rebuilding a recorded commit can produce different package bytes.

## Other platforms

The [macOS candidate](MACOS.md) uses a separate manual workflow for one CPU architecture at a time. Windows has no installer. The Linux workflow rejects extra files or platform targets, including Windows executables and macOS disk images.

<details>
<summary>Requirements for a future Windows release</summary>

1. A native Qt build can start the paired GUI and stdio subcommand from an
   installed path containing spaces, without `/proc/self/exe`, `execv` or
   a POSIX compatibility layer. Windows terminal lifetime, resize, key events
   and transport ownership need a native implementation, not just `forkpty`.
2. Secret storage, no-prompt behavior, desktop IPC and per-tab authorization
   have native equivalents with a tested path for missing credentials.
   The KIO/SSH, terminal, RDP and VNC dependency set is deployable on the
   target CPU without a developer PATH.
3. A clean Windows runner and a standard-user desktop pass install, GUI,
   SSH/SFTP, MCP, upgrade, preferences preservation, uninstall, architecture,
   checksum and signing checks on the actual installer. A successful WSL
   build is a Linux result only.

</details>

## Earlier milestones

- [v0.21.0-3 · Profile proxies and global file grants](releases/v0.21.0.md)
- [v0.20.0 · Unified Session Manager](releases/v0.20.0.md)
- [v0.16.0 · First public Remmina Qt baseline](releases/v0.16.0.md)
