# Architecture

Remmina Qt is intentionally layered around compatibility boundaries. The project does not treat the existing Remmina data format as disposable migration input; profiles and credentials remain first-class shared data.

```mermaid
flowchart TD
    A[MainWindow / ProfileEditor] --> B[ProfileModel / ProfileDocument]
    B --> C[.remmina profiles]
    A --> D[SessionWindow]
    D --> E[SSH SessionPage]
    D --> F[SFTP SessionPage]
    D --> G[RDP / VNC native pages]
    D --> H[Future SPICE page]
    E --> H[QTermWidget + OpenSSH]
    F --> I[KDE KIO SFTP]
    F --> J[In-memory directory cache + KIO transfers]
    E --> K[remmina-qt-askpass]
    F --> K
    K --> L[Secret Service / org.remmina.Password]
```

## UI layer

`MainWindow` owns profile discovery, filtering, groups/tags, actions, tray integration and the connection list. `ProfileEditor` edits only an allowlisted set of profile keys and preserves unknown upstream/plugin keys.
## Profile/data layer

`ProfileDocument` is deliberately conservative:

- reads the `[remmina]` section without interpreting secret values;
- changes only allowlisted fields;
- preserves unknown/plugin-specific lines;
- writes atomically through `QSaveFile`;
- creates `.bak` before editing an existing profile;
- keeps secret markers such as `password=.` separate from the actual Secret Service value.

The profile model exposes Remmina-compatible `group=` and comma-separated `labels=` metadata. Tag normalization only occurs when the Qt editor explicitly saves the labels field. `ProfileConnection` is the shared non-GUI adapter that discovers/resolves profiles and translates SSH-related fields into safe OpenSSH/SCP arguments and environment settings.

## Automation layer

`remmina-qtctl` is a small `QCoreApplication` frontend over `ProfileConnection`. It selects a saved profile by name or path, then either replaces itself with OpenSSH/SFTP/SCP for interactive/process-correct behavior, builds a remote command for non-interactive operations, or talks to the running GUI over the per-user D-Bus service. `session list/view/send/key` uses that last path to inspect and operate the exact QTermWidget/PTY of an open SSH tab without creating another SSH connection. Credential values are never part of the CLI contract; password authentication is delegated to `remmina-qt-askpass` and automation sets a no-prompt guard so missing credentials fail closed.

## Session layer

`SessionWindow` is the shared top-level window for native sessions. It uses movable/closable Qt tabs and honors Remmina's existing `tab_mode` preference (group, protocol, all, or separate windows). Tab switches restore SSH terminal focus, middle-click closes a tab, cloning recreates the active page from the same in-memory profile, and the session menu can surface the existing connection manager for opening another saved profile. For SSH tabs it also brokers the live agent surface used by the main-window D-Bus object: enumerate ephemeral tab IDs, read the current emulated screen, and inject text/key events into the existing PTY.

SSH, SFTP, RDP and VNC are separate native page types inside the same `SessionWindow`. RDP and VNC keep their blocking protocol event loops on worker threads and marshal framebuffer updates to the GUI thread. A shared session-page capability contract remains a future cleanup for title, reconnect, fullscreen/scaling, clipboard and lifecycle behavior.
## SSH

The SSH page embeds QTermWidget and launches the system OpenSSH client. `remmina-qtctl session list/view/send/key` reaches the running GUI through `org.remmina.RemminaQt` on the per-user D-Bus session bus. No second SSH process is created: screen reads come from QTermWidget's emulated buffer after stripping its scrollback prefix, and injected text/keys go back into the same PTY. The session ID is intentionally ephemeral and dies with the tab. A bundled/private QTermWidget build supplies the terminal library, color schemes and keytab resources; the Linux keytab lookup has a fallback to the application-private resource directory.

Saved passwords are supplied through `SSH_ASKPASS` using `remmina-qt-askpass`, so credentials are not placed in the SSH command line.

## SFTP

The SFTP page uses KDE KIO jobs for directory listing, upload, download, rename, delete and cached-open operations. Same-endpoint moves use KIO/SFTP remote rename. Same-endpoint copy cannot rely on generic KIO copy because the SFTP worker may fall back to a client-side get+put relay, so the GUI first executes remote `cp -a`; only an explicit user-approved fallback may use KIO copy. KJob byte counters and speed signals feed the in-window transfer queue. Cached files opened in local applications are watched with `QFileSystemWatcher`; content changes are confirmed by SHA-256 rather than timestamps alone. When the application becomes active again, the page can offer to upload the edited cache file, and performs a KIO stat check against the download-time remote size/mtime before overwriting.

For password/keyboard-interactive SFTP, the page isolates the KIO/libssh worker from `SSH_AUTH_SOCK` to prevent slow/false GCR SSH-Agent authentication paths while preserving the original agent socket for native SSH sessions.

The Qt SFTP page never creates FUSE/SSHFS mounts. Dragging local files **into** the window still uploads through KIO; remote drag-out is deliberately disabled. Use **Download** (or double-click for cached-open) to get a real local file. Navigation cancels obsolete KIO jobs and can show recent directory entries from an in-memory cache while revalidating. Initial keyring lookup runs asynchronously to avoid freezing the window. The list displays loading, empty and error states.
## Credential boundary

Actual passwords live in the desktop Secret Service using the upstream Remmina schema `org.remmina.Password`, keyed by absolute profile path plus a secret key such as `password`, `ssh_passphrase` or `gateway_password`.

The helper supports lookup/store/delete and profile-to-profile secret copying. Profile duplication therefore keeps credentials without exposing the secret value to the main UI or writing it into the copied `.remmina` file.

See [SECURITY.md](SECURITY.md) for the rules that changes in this area must preserve.

## Packaging boundary

Release packages install the Qt executable, `remmina-qtctl` and askpass helper under `/usr/libexec/remmina-qt`, `/usr/bin/remmina-qt` and `/usr/bin/remmina-qtctl` launchers, application metadata, QTermWidget resources and the application-private QTermWidget shared library.

The Debian 13 CI package relies on Debian 13 system Qt/KF6/KIO/QTermWidget/FreeRDP/LibVNCClient/OpenSSH libraries and tools. It conflicts with the upstream `remmina` / `remmina-common` packages because the packaged fork is intended to become the installed client rather than silently running two competing desktop entries.

## Upstream code

The repository still contains the original Remmina source tree and Git history. The Qt frontend lives under `qt/` and is migrated incrementally. Changes to inherited Remmina code should preserve upstream attribution and licensing even when the long-term goal is to stop depending on its GTK runtime.
