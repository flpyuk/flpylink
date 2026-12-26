# Architecture

[Documentation](README.md) / Architecture

[Profiles](#profiledata-layer) · [MCP](#automation-layer) · [Sessions](#session-layer) · [SSH](#ssh-workspace) · [SFTP](#sftp) · [Credentials](#credential-boundary)

FlpyLink runs native protocol sessions in a Qt desktop process. The desktop owns live tabs, their SSH processes and file permissions. An MCP client starts a separate stdio process that can attach to those tabs over the user’s D-Bus session.

```mermaid
flowchart TD
    User[Desktop user] --> GUI[Qt desktop]
    Client[MCP client] -->|stdio| Bridge[flpylink mcp]
    Bridge -->|User D-Bus| GUI
    Bridge -->|Independent calls| Tasks[OpenSSH / SCP]
    GUI --> Profiles[Saved profiles]
    GUI --> Manager[Session window]
    Manager --> Terminal[SSH workspace]
    Manager --> Files[FTP / SFTP]
    Manager --> Remote[RDP / VNC]
    Terminal --> SSH[QTermWidget + OpenSSH]
    Files --> KIO[KIO workers]
    Remote --> Frame[FreeRDP / LibVNCClient]

    classDef host fill:#132641,stroke:#779dce,color:#f2f7ff
    classDef session fill:#dff7f2,stroke:#2e9182,color:#123d3a
    classDef endpoint fill:#e7effb,stroke:#7599c8,color:#153965
    class GUI,Bridge,Manager host
    class Terminal,Files,Remote session
    class Client,User,Profiles,Tasks,SSH,KIO,Frame endpoint
```

See the [source map](../qt/README.md#source-map) for implementation files and the [security model](SECURITY.md) for credential and permission boundaries.

## UI layer

`MainWindow` owns profile discovery, filtering, groups/tags, actions, tray integration and the connection list. `ProfileEditor` edits only an allowlisted set of profile keys and preserves unknown upstream/plugin keys.

## Profile/data layer

`ProfileDocument` reads the `[remmina]` section and preserves unknown lines. It edits only allowed fields, backs up an existing file to `.bak` and writes atomically with `QSaveFile`. A marker such as `password=.` stays in the profile. The corresponding secret stays in the wallet.

The profile model exposes Remmina-compatible `group=` and comma-separated `labels=` metadata. Tag normalization only occurs when the Qt editor explicitly saves the labels field. `ProfileConnection` is the shared non-GUI adapter that discovers/resolves profiles and translates SSH-related fields into safe OpenSSH/SCP arguments and environment settings.

## Automation layer

`flpylink mcp` launches the sole AI automation bridge, a local stdio MCP process (`mcpserver.cpp`) whose `initialize.instructions` and `tools/list` publish its capabilities. It uses `ProfileConnection` to resolve saved profiles. Independent OpenSSH/SCP operations in `mcpoperations.cpp` are bounded and noninteractive. They stop if a required password is unavailable. The desktop process owns persistent SSH sessions through a single SessionManager. GUI tools use the per-user `org.remmina.RemminaQt` D-Bus API. There is no TCP listener.

Before Qt initializes D-Bus on Linux, `McpDesktop::prepare` can recover a missing bus address from the same user's private runtime directory. It can also identify a single owned Wayland socket if no display settings were supplied. This lets the bridge reach an existing host or start one in the background. The wallet helper inherits the same environment. Explicit session settings and isolation are preserved.

[`session_open`](MCP.md#open-a-saved-connection) sends a saved profile selector to the desktop host. The host resolves the profile, validates the route and checks required credentials before opening a native SSH, FTP, SFTP, RDP or VNC tab. SPICE, Remmina SSH tunnels and RD Gateway are unsupported. The bridge never retries an unanswered open request.

When a required password or SFTP key file is unavailable, `ConnectionRequests` displays a nonblocking desktop dialog and returns `awaiting_confirmation` with an opaque `request_id`. One decision can be pending for up to two minutes. Duplicate requests for that profile share the ID. On approval, the host rechecks the profile and file policy before starting ordinary GUI login. The read-only `session_open_status` call never starts a host or a connection. The host keeps up to 16 completed results available for five minutes across MCP client disconnects.

`SessionWindow` tracks tab IDs and origins. Newly confirmed tabs have `origin=gui` and `user_confirmed=true` in `tab_list`. These count toward the eight-tab limit alongside automatic sessions and background terminals. Only SSH provides a `session_id` matching the `tab_id` and supports terminal control. Only `ssh_pty_start` supports the opt-in process-local fallback. RDP and VNC remain under human control.

The host reuses matching FTP and SFTP tabs to preserve grants and revocations. New tabs follow the usual per-tab or global policy. Both automatic and locally confirmed file tabs require a successful initial directory listing before MCP file operations. `tab_list` reports `file_session_ready` separately from the grant flags.

## Session layer

`SessionWindow` groups movable tabs according to the existing `tab_mode` preference. Users can group by profile group, protocol or a single window, or keep separate windows.

| Operation | State and lifetime |
| --- | --- |
| Switch tabs | Restore focus to the selected SSH terminal. |
| Clone a session | Create a new page from its in-memory profile. |
| Attach to a background SSH session | Reveal the same terminal with its existing ID and input owner. |
| Close a tab | End its live session. Disconnecting an MCP client leaves desktop-managed tabs available. |

`SessionManager` supplies SSH IDs, process state, visibility and input ownership to both the activity dialog and D-Bus. Temporary operations publish bounded activity metadata without command contents.

SSH, RDP and VNC have separate native pages inside the same `SessionWindow`. FTP and SFTP share `SftpSessionPage`. RDP and VNC keep their blocking protocol event loops on worker threads and marshal framebuffer updates to the GUI thread. A shared session-page capability contract remains a future cleanup for title, reconnect, fullscreen/scaling, clipboard and lifecycle behavior.

## SSH

The SSH page embeds QTermWidget and launches the system OpenSSH client. Linux packages use the distribution’s QTermWidget library and data. Development builds may use an application-private directory for key maps.

- `session_list` discovers live terminals. `session_view` reads the visible QTermWidget screen after stripping scrollback.
- `session_send` and `session_key` write to the same PTY without starting another connection.
- MCP-origin terminals retain bounded output with a cursor per MCP client. The explicitly enabled headless mode keeps PTYs local to the MCP process.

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

**跟随预览** is an opt-in preview for the file tab paired with one live SSH terminal. While both panes are visible it accepts framed OSC 7 reports (`file://host/absolute/path`) from that terminal. Shell prompts, typed commands and QTermWidget’s local working directory never supply a remote path.

1. The last confirmed file directory acts as the root. An active AI transfer grant must match it.
2. Each descendant must be an unambiguous directory, without a symlink, in a direct listing cached within the last 15 seconds.
3. Unrecognized or expired paths require manual navigation. Reconnecting, hiding the split view or changing input ownership stops the preview.

An OSC 7 report can only change the preview strip. It cannot issue network requests or PTY commands, navigate the file model, change an editable destination or grant access.

## SFTP

`SftpSessionPage` uses KDE KIO jobs without SSHFS or FUSE mounts. Keyring lookups and listings run asynchronously. Navigation cancels obsolete jobs and can display a cached directory during revalidation. The view handles loading, empty and error states.

| Operation | Data path |
| --- | --- |
| Browse and transfer | KIO handles listing, upload, download, rename and deletion. KJob byte counts and speed signals drive the queue. Eligible parallel downloads use [lftp](SFTP_TRANSFERS.md#parallel-sftp-downloads). |
| Move on one endpoint | KIO asks the SFTP worker for a remote rename. |
| Copy on one endpoint | The GUI tries remote `cp -a`. A KIO fallback may relay the payload through the client and requires explicit confirmation. |
| Drag and drop | A local drop starts upload. Remote drag-out is disabled. Download or open a cached copy to get a local file. |
| Open externally | `QFileSystemWatcher` tracks cached files. SHA-256 confirms content changes. Before overwriting, the client checks remote size and modification time against the download snapshot. |

### SSH key reuse across GUI SSH and KIO SFTP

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

## Credential boundary

On Linux the helper supports KWallet and Secret Service. Secret Service uses the Remmina schema `org.remmina.Password` with the absolute profile path and a key such as `password`, `ssh_passphrase` or `gateway_password`.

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
