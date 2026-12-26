# Architecture

FlpyLink is intentionally layered around compatibility boundaries. The project does not treat the existing Remmina data format as disposable migration input; profiles and credentials remain first-class shared data.

```mermaid
flowchart TD
    A[MainWindow / ProfileEditor] --> B[ProfileModel / ProfileDocument]
    B --> C[.remmina profiles]
    A --> D[SessionWindow]
    D --> E[SSH workspace]
    D --> F[SFTP / FTP file browser]
    D --> G[RDP / VNC native pages]
    E --> H[QTermWidget + OpenSSH]
    E --> M[Host metrics, processes and forwarding]
    M -->|Control socket| H
    F --> I[KDE KIO workers]
    F --> J[In-memory directory cache + transfers]
    H --> K[FlpyLink askpass helper]
    F --> K
    K --> L[Desktop wallet]
    H --> N[App-private SSH agent]
    F -->|Check configured key| N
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

`flpylink mcp` launches the sole AI automation bridge, a local stdio MCP process (`mcpserver.cpp`) whose `initialize.instructions` and `tools/list` publish its capabilities. It uses `ProfileConnection` to resolve saved profiles. Independent OpenSSH/SCP operations in `mcpoperations.cpp` are bounded and noninteractive. They stop if a required password is unavailable. The desktop process owns persistent SSH sessions through a single SessionManager. GUI tools use the per-user `org.remmina.RemminaQt` D-Bus API. There is no TCP listener.

Before Qt initializes D-Bus on Linux, `McpDesktop::prepare` can recover a missing bus address from the same user's private runtime directory. It can also identify a single owned Wayland socket if no display settings were supplied. This lets the bridge reach an existing host or start one in the background. The wallet helper inherits the same environment. Explicit session settings and isolation are preserved.

[`session_open`](MCP.md#open-a-saved-connection) sends a saved profile selector to the desktop host. The host resolves the profile, validates the route and checks required credentials before opening a native SSH, FTP, SFTP, RDP or VNC tab. SPICE, Remmina SSH tunnels and RD Gateway are unsupported. The bridge never retries an unanswered open request.

When a required password or SFTP key file is unavailable, `ConnectionRequests` displays a nonblocking desktop dialog and returns `awaiting_confirmation` with an opaque `request_id`. One decision can be pending for up to two minutes. Duplicate requests for that profile share the ID. On approval, the host rechecks the profile and file policy before starting ordinary GUI login. The read-only `session_open_status` call never starts a host or a connection. The host keeps up to 16 completed results available for five minutes across MCP client disconnects.

`SessionWindow` tracks tab IDs and origins. Newly confirmed tabs have `origin=gui` and `user_confirmed=true` in `tab_list`. These count toward the eight-tab limit alongside automatic sessions and background terminals. Only SSH provides a `session_id` matching the `tab_id` and supports terminal control. Only `ssh_pty_start` supports the opt-in process-local fallback. RDP and VNC remain under human control.

The host reuses matching FTP and SFTP tabs to preserve grants and revocations. New tabs follow the usual per-tab or global policy. Both automatic and locally confirmed file tabs require a successful initial directory listing before MCP file operations. `tab_list` reports `file_session_ready` separately from the grant flags.

## Session layer

`SessionWindow` is the shared top-level window for native sessions. It uses movable/closable Qt tabs and honors Remmina's existing `tab_mode` preference (group, protocol, all, or separate windows). Tab switches restore SSH terminal focus, middle-click closes a tab, cloning recreates the active page from the same in-memory profile, and the session menu can surface the existing connection manager for opening another saved profile. For SSH tabs, the SessionManager registry is authoritative for the GUI activity list and main-window D-Bus object. GUI-origin and MCP-origin tabs share IDs, process state, visibility and input ownership; attaching to a background session reveals its existing terminal rather than reconnecting. Temporary remote operations publish bounded activity metadata without command contents.

SSH, RDP and VNC have separate native pages inside the same `SessionWindow`. FTP and SFTP share `SftpSessionPage`. RDP and VNC keep their blocking protocol event loops on worker threads and marshal framebuffer updates to the GUI thread. A shared session-page capability contract remains a future cleanup for title, reconnect, fullscreen/scaling, clipboard and lifecycle behavior.

## SSH

The SSH page embeds QTermWidget and launches the system OpenSSH client. FlpyLink's `session_list/view/send/key` MCP tools reach the running GUI through `org.remmina.RemminaQt` on the per-user D-Bus session bus. No second SSH process is created: screen reads come from QTermWidget's emulated buffer after stripping its scrollback prefix, and injected text/keys go back into the same PTY. The session ID is intentionally ephemeral and dies with the tab or desktop host, not with an MCP client. MCP-origin terminals retain bounded output with a cursor per MCP client, separate from the GUI's display. Explicitly opted-in true-headless PTYs retain the old process-local mode. Linux release packages use the distribution’s QTermWidget library and data. Development builds may use an application-private resource directory for key maps.

OpenSSH requests saved passwords through `SSH_ASKPASS`. The helper supplies them without putting credentials on the command line.

### SSH workspace

Each desktop SSH terminal starts OpenSSH with a private control socket in a
temporary directory owned by the user. Multiplexing ends with the terminal.
`SshWorkspace` watches for the socket after login and owns the panels, splitters
and sampling lifecycle. Manual connections restore panel visibility per saved
profile, destination and user. Displaying SFTP still requires an explicit action.

`SshMonitor` requests a separate channel on that socket for each sample, with
no PTY and no fallback login. About every three seconds, visible panels request
Linux counters from `/proc`, `awk`, `df`, `ps` (procps) and `getconf` as needed.
CPU and network rates use successive samples. The process table is limited to
2048 rows and excludes command arguments and environment variables. Search and
sorting run locally. A confirmed termination sends SIGTERM or SIGKILL only after
rechecking the PID and kernel start time. Users need permission on the host.

`SshForwardPanel` uses OpenSSH control requests to start and cancel individual
local, remote and SOCKS forwards. The default bind address is 127.0.0.1.
Changing the bind address can expose services to other clients. The server
controls which forwards it permits and how remote ports bind. A running rule
means the listener was accepted. Its destination may still be unreachable.
Folding a panel preserves the listeners. Closing the SSH connection releases them.
Only manual SSH connections start rules marked for automatic startup. MCP
requests, including those confirmed in the desktop dialog, start with panels
collapsed and do not auto-start saved rules.

The `ssh-monitor`, `ssh-monitor-panel`, `ssh-forward-panel` and
`sessionworkspace-ssh-files` tests cover the collector, process actions,
forwarding lifecycle, terminal identity and independent panel toggles.

### Split-view directory preview

“跟随预览” is opt-in and limited to the file tab created by that specific live GUI SSH session. With both panes visible, it reads framed OSC 7 reports (`file://host/absolute/path`) from that terminal alone. It never interprets shell prompts, typed commands, or QTermWidget’s local working directory as a remote path. Reconnecting, hiding the split workspace or changing input ownership stops the preview. Standalone file tabs are never opted in.

OSC 7 is untrusted display input, **not** evidence of a shell’s actual working directory. The strip only displays in-memory SFTP snapshots from the last 15 seconds. The confirmed file directory is the preview root; if an AI transfer grant exists it must match that directory. Every descendant must be an unambiguous non-link directory from a fresh direct listing. Unknown or expired paths require manual browsing. This is not live directory synchronization or a canonical remote path check: no network request, PTY command, editable destination, model change or grant can result from a report.

## SFTP

The SFTP page uses KDE KIO jobs for directory listing, upload, download, rename, delete and cached-open operations. Same-endpoint moves use KIO/SFTP remote rename. Same-endpoint copy cannot rely on generic KIO copy because the SFTP worker may fall back to a client-side get+put relay, so the GUI first executes remote `cp -a`; only an explicit user-approved fallback may use KIO copy. KJob byte counters and speed signals feed the in-window transfer queue. Cached files opened in local applications are watched with `QFileSystemWatcher`; content changes are confirmed by SHA-256 rather than timestamps alone. When the application becomes active again, the page can offer to upload the edited cache file, and performs a KIO stat check against the download-time remote size/mtime before overwriting.

For password/keyboard-interactive SFTP, the page isolates the KIO/libssh worker from `SSH_AUTH_SOCK` to prevent slow/false GCR SSH-Agent authentication paths while preserving the original agent socket for native SSH sessions.

The Qt SFTP page never creates FUSE/SSHFS mounts. Dragging local files **into** the window still uploads through KIO; remote drag-out is deliberately disabled. Use **Download** (or double-click for cached-open) to get a real local file. Navigation cancels obsolete KIO jobs and can show recent directory entries from an in-memory cache while revalidating. Initial keyring lookup runs asynchronously to avoid freezing the window. The list displays loading, empty and error states.

## Credential boundary

Actual passwords live in the desktop Secret Service using the upstream Remmina schema `org.remmina.Password`, keyed by absolute profile path plus a secret key such as `password`, `ssh_passphrase` or `gateway_password`.

The helper supports lookup/store/delete and profile-to-profile secret copying. Profile duplication therefore keeps credentials without exposing the secret value to the main UI or writing it into the copied `.remmina` file.

See [SECURITY.md](SECURITY.md) for the rules that changes in this area must preserve.

## Packaging boundary

Arch packages expose only `/usr/bin/flpylink`. The GUI, MCP and askpass executables live together in `/usr/libexec/flpylink`. The `flpylink mcp` subcommand invokes the private MCP executable.

Debian 13 also exposes `/usr/bin/flpylink` and keeps the compatibility launchers
`remmina-qt` and `remmina-qt-mcp`. The GUI, MCP and askpass binaries live under
`/usr/libexec/remmina-qt`. Both Linux packages use system Qt, KF6/KIO,
QTermWidget, FreeRDP, LibVNCClient and OpenSSH. See the [installation guide](INSTALL.md)
for package conflicts and migration steps.

## Upstream code

The repository still contains the original Remmina source tree and Git history. The Qt frontend lives under `qt/` and is migrated incrementally. Changes to inherited Remmina code should preserve upstream attribution and licensing even when the long-term goal is to stop depending on its GTK runtime.

## SSH key reuse across GUI SSH and KIO SFTP

The primary desktop host starts a private `ssh-agent` in a user-only runtime
directory and stops it on exit. On Linux the agent also exits if its parent
dies. Explicit SSH Agent profiles continue to use the original desktop agent.
Password-mode SFTP on Linux isolates the agent environment per KIO worker.

For a configured private key, manual and MCP-managed desktop SSH terminals use
`AddKeysToAgent=yes` and `IdentitiesOnly=yes`. Before its first listing, an
SFTP tab runs an asynchronous `ssh-add -T` check against that private agent.
The public identity comes from the configured OpenSSH key file, so a missing
or stale adjacent `.pub` file cannot change the result. The tab verifies the
socket and key identity again before accepting the result. KIO establishes its
own connection and verifies the remote host.

If the agent cannot use the key, the existing SFTP unlock flow applies. The
desktop can remember a passphrase in the wallet after successful decryption.
The entry belongs to that profile and key. Unattended requests cannot prompt.
See [credential handling](SECURITY.md) for the exact scope.
