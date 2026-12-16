# macOS release candidate

This is a native Qt 6 build, not a Linux VM or an Electron shell. The candidate
target is macOS 15+ on Apple Silicon. Intel can run the same workflow on
`macos-15-intel`, but needs its own tested dependency set and DMG. Do not promise
Universal 2 until Qt, KIO plugins/helpers, FreeRDP, LibVNCServer, QTermWidget, D-Bus
and lftp all ship and pass for both slices.

## Build and stage

Start **FlpyLink macOS candidate** manually, selecting the candidate branch
and Apple Silicon or Intel. GitHub only offers manual dispatch after the
workflow exists on the default branch. For the first run, use an authorized
QA repository with this implementation on its default branch, or run the
script on a Mac; do not merge or push solely to enable an unauthorized run.
The workflow has read-only repository permissions and retains only an
explicitly named **internal** DMG, its SHA-256 and a CPU-specific
`*.dmg.build.json` record. It never uses release credentials, tags or
publishes an asset. Use a clean Git checkout and empty output folder.
The app's Resources include the source commit. An ad hoc build record is
not proof of notarization, Keychain behavior or a successful native run.

For a matching local macOS development environment:

```bash
export FLPYLINK_MACOS_PREFIX="$HOME/CraftRoot"
# Supply native CMake, Ninja, pkgconf, lftp and the dependencies below.
bash packaging/build-macos.sh
```

A complete dependency prefix must contain Qt6 (including Cocoa and QtDBus),
KF6 KIO and CoreAddons, both FTP/SFTP workers (KIO plus kio-extras/libssh),
QTermWidget6 with key maps and color schemes, FreeRDP 3, LibVNCClient, and
D-Bus command-line helpers. If needed, use `ci/provision-macos.sh` with an
empty prefix on an isolated Mac. It bootstraps KDE Craft and the LXQt sources.
The script does not use sudo. Make sure redistributed third-party
libraries, fonts and other assets are accompanied by their required licenses
and notices before public publication.

The CMake distribution flag refuses to build if KIO, QTermWidget, RDP, VNC or
Keychain credential support is missing. Packaging also requires the actual
local-file, FTP and SFTP plugin files, Cocoa plugin, lftp, the KIO subprocess and the
private D-Bus helper. It checks every Mach-O architecture and link path,
moves the app to a path with spaces, and tests both stdio launches from it.
It never falls back to a build with SSH or SFTP disabled.

A Mac can register the inside-bundle command
`/Applications/FlpyLink.app/Contents/MacOS/flpylink` with arguments `["mcp"]`.
The compatibility helper sits at `Contents/MacOS/remmina-qt-mcp`. Finder and
stdio clients can use an existing session bus or the app's per-user Unix
socket; the app never starts TCP D-Bus or grants a file/terminal authorization.
SSH passwords and passphrases use the macOS login Keychain instead of
Secret Service/KWallet. Linux credentials are not automatically imported.
Background askpass disables Keychain UI and reports failure instead of
unlocking or showing a prompt.

## Required before calling a Mac build supported

- **Native builds:** Mac job must successfully build and attest the actual
  Cocoa/Qt, KIO/SSH, RDP/VNC and credential components; attaching a source
  build log alone is not sufficient. Run first on arm64, then Intel separately.
  Craft Qt can load libdbus by name at runtime. If the clean-bundle D-Bus
  check fails despite the client library being present, test a Qt dependency
  prefix built with `FEATURE_dbus_linked=ON`; do not add a Brew-only search
  path or weaken the macOS hardened-runtime policy to pass verification.
- **Fresh Mac desktop:** Mount the DMG, drag the app to Applications and
  open from Finder with no development prefix or Homebrew on PATH. First
  run must not rely on DISPLAY/WAYLAND_DISPLAY or a hand-started D-Bus agent.
- **Actual SSH and file transfer:** On an isolated local test endpoint,
  open an interactive SSH terminal, prove text input/output and clean close,
  and in the native files tab list, upload and download a fixture over SFTP;
  compare the file hash. The GitHub-hosted workflow also gates the DMG on a
  manual merge, KIO upload/download against an isolated OpenSSH loopback server and
  verifies the bytes. This fixture does not touch an existing known_hosts or
  run in a personal login. It does not replace interactive terminal and
  packaged-app checks. Test FTP, RDP and VNC on test endpoints before claiming
  their macOS parity. Mocked rows and fake SSH echo do not count.
- **Keychain:** Store an ephemeral test credential using the GUI, reopen the
  app, reuse it and then remove it through the GUI. A background MCP action
  must fail without prompting when the Keychain is locked or the item is
  missing; no password may appear on the MCP wire or a log. The automated
  bundle test only probes the status, not the contents of a real wallet.
- **MCP:** Register both launches in separate trusted stdio test clients.
  Verify both discover the GUI session, permissions default off, explicit
  local/remote grants work, and revocation actually stops access.
- **Distribution:** The internal DMG uses ad hoc signing only. Before a
  public macOS release, use a properly authorized Developer ID certificate,
  notarize and staple the DMG, then verify Gatekeeper on a clean Mac. Do not
  ask users to turn off Gatekeeper. No signing credentials are required
  or read by the internal workflow.

The offscreen tests cover transport orchestration with fixtures, KIO
metadata, app-relative linking, and stdio. They do not replace the Finder,
physical terminal, real transfers, Keychain persistence or Gatekeeper steps.
