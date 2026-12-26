# Security model

FlpyLink inherits sensitive connection data from existing Remmina installations. Preserving that data without widening exposure is a core design constraint.

## Credentials

Saved credentials remain in the desktop Secret Service under the upstream Remmina schema:

- schema: `org.remmina.Password`
- profile identity: absolute `.remmina` path
- common keys: `password`, `ssh_passphrase`, `gateway_password`

A `.remmina` profile may contain a marker such as `password=.`, but the actual password is not written there by the Qt frontend.

## Askpass helper

`remmina-qt-askpass` is the narrow bridge between OpenSSH and Secret Service. Saved credentials are looked up without placing them in process arguments, URLs or logs.

When a saved password is available, the helper returns it before initializing the GUI platform. This allows non-interactive OpenSSH authentication without requiring an X11/Wayland prompt.

For automation, `REMMINA_ASKPASS_NO_PROMPT=1` changes the failure mode: the helper may return an already-stored credential, but it must not open a password dialog when no saved credential is available.

## MCP-only automation

`session_open` selects an existing profile from the desktop's own list. It accepts no host, command, credential or protocol override. Unsupported tunnels and gateways fail before a connection attempt. The desktop never delegates this call to an external Remmina backend.

If the desktop cannot read a required saved password or SFTP key file, it can return `awaiting_confirmation`. Only the local **连接** button can start the interactive login. The dialog displays the target, saved profile, group, labels, path and access scope. It defaults to **拒绝** and expires after two minutes. FlpyLink rechecks the saved profile and applicable global file setting before proceeding. A change invalidates the decision. The read-only `session_open_status` tool cannot approve a request or supply credentials.

Opening a tab does not prove that login succeeded. For both automatic and locally confirmed file tabs, MCP operations require a file grant and a successful initial directory listing. Global access supplies the grant only. Reusing an existing tab preserves its grant or revocation. A locally confirmed SSH terminal uses the usual GUI shared input and visible-screen-only access. RDP and VNC provide no remote input or screen API to MCP.

`flpylink mcp` uses saved profile names/paths as credential handles. It does not accept any password parameter, write secrets to `.remmina` fields, or expose wallet values through tools. Automated credential lookup uses the private askpass helper with `REMMINA_ASKPASS_NO_PROMPT=1`. Independent commands and background PTYs stop before connecting if a required password is unavailable. Desktop approval never authorizes or retries these separate operations.

On Linux, the bridge can restore a missing session bus address only for the login user's own private runtime directory and socket. It preserves explicit bus addresses, including empty values, and skips recovery with a different home or runtime directory, mismatched real and effective UIDs or explicit headless PTY mode.

The server is a local stdio child process registered by a trusted MCP client; it has no HTTP/TCP listener. The `tools/list` schema identifies read-only versus write-capable operations. GUI-session tools work through the current desktop user's D-Bus service and expose only the visible SSH terminal screen, not scrollback or credentials. Standalone SSH/PTY and remote file tools use OpenSSH/SCP, enforce bounded output and timeouts, and terminate owned PTYs on exit. Agents should obtain authorization for destructive operations.

## MCP and remembered private-key passphrases

`flpylink mcp` is a subprocess-only stdio server. It has no network
listener or separate credential endpoint; the existing D-Bus GUI session
still limits terminal access to the desktop session. The MCP client must be
trusted because sending keys/text can run commands on the remote host.

The optional private-key passphrase is saved under the pre-existing
`ssh_passphrase` secret key only in KWallet / Secret Service. The connection
file may contain `remmina_qt_remember_passphrase=1` and/or a non-secret
`ssh_passphrase=.` marker, never the passphrase itself. The custom Qt askpass
password dialog is interactive only; the existing non-interactive CLI
fail-closed behavior remains unchanged. On KDE the askpass helper opens
KWallet from a headless Qt core application, so saving and reusing a credential
does not depend on a display server. Forgetting a credential also clears any
copy in the other installed backend; an absent backend or missing entry is
already forgotten.

## Profile editing and duplication

`ProfileDocument` only updates allowlisted non-secret keys and preserves unknown lines. Existing profiles are backed up before edits.

Duplicating a profile copies secrets **inside Secret Service** from the source profile path to the new profile path. Secret values are not routed through the main-window UI and are not serialized into the copied profile.

## Workspace data boundaries

Connection favorites store path-derived hashes in local Qt settings, not
keys or credentials. Remote directory marks live only for the lifetime of a
file tab and are shown only on the matching endpoint. A mark cannot grant
or expand MCP file access. Quick switching reads existing tab labels, not
terminal output; command snippets are fixed copy-only examples, never history.
Listing snapshots are bounded and revoked with their tab's authorization.

The interactive directory-content upload is not an MCP grant. It holds a
separate in-memory review in the selected tab, excludes hidden entries,
rejects symlinks, and does not delete extra target files. Overwrite is
opt-in and unavailable when the required remote metadata is missing.
Before writing, it re-plans against the reviewed paths, types, sizes and
reported modification times. This detects many changes, not all: timestamps
can be coarse, a file can change after the check, and no server lock or
content hash is taken. A stop does not roll back files already written.
The MCP upload contract remains separate and can include hidden files.

## Profile proxy settings on Linux

The optional `flpylink_proxy` field stores only a route (`direct`, `socks5://host:port` or `http://host:port`). An empty field preserves existing behavior, including legacy SSH ProxyCommand settings. Explicit routes override that command. SSH tunnels use socat. The application-private KIO worker isolates explicit file routes by tab and authentication context and requires a trusted SFTP host key before authentication. Plain FTP remains unencrypted through a proxy. Use only a trusted proxy.

## SFTP

If a native SFTP profile is in private-key mode without a path, FlpyLink asks the user to select the local key before contacting the server. It does not evaluate arbitrary SSH config commands or search the account's keys for an unlockable one. If selected, the app saves only the chosen path to the connection profile after successful local key unlock; canceling either dialog leaves the profile unchanged. Users can keep a selection limited to one tab.

Before the first KIO request, each private-key SFTP tab checks whether the application-owned SSH agent can sign with the exact key configured for this connection. The asynchronous `ssh-add -T` probe reads the public identity from the OpenSSH key file through a file descriptor so a missing or stale adjacent `.pub` cannot change which identity is tested. This reuses a key unlocked by an SSH terminal without copying its passphrase. The tab rechecks the agent socket and key identity before accepting the result. KIO still verifies the remote host.

If the key is absent or its format does not support this check, SFTP follows its existing unlock flow. The OS wallet entry is scoped to the profile, canonical key path and key-envelope digest. Only successful local decryption permits saving the passphrase. A legacy SSH-only saved phrase has no key binding, so opening SFTP first after restarting FlpyLink can still require an initial unlock. Replacing the key or duplicating a profile does not copy the original native SFTP credential. Unattended requests cannot prompt.

KIO receives authenticated internal URLs only inside the process/job boundary. Displayed URLs, item-model URLs and external drag MIME must never include passwords.

SFTP no longer starts SSHFS or offers remote drag-out. Real local files are created only after explicit downloads or cached-open actions using KIO, while local-to-remote drops remain supported. External applications never receive authenticated remote URLs.

On Linux, SFTP uses separate KIO worker pools for desktop-agent, password/
keyboard-interactive and normal private-key operation. The application-local
KIO plugin in `kf6/kio` beside the GUI executable selects the worker environment
before handing its channel to the distribution's SFTP plugin. It does not
install a system protocol handler. The desktop socket link exists only in
the GUI agent's private runtime directory. A missing socket does not cause
the app to substitute its own keys. Password workers remove `SSH_AUTH_SOCK`
without changing other tabs. SSH configuration and other authentication
methods supported by KIO/libssh still apply; this is mode isolation, not a
per-key sandbox. Other builds retain the temporary password-mode suppression.
The parallel downloader's SSH child and remote-copy process also use the
profile's selected agent. Interactive and MCP URLs remain ordinary SFTP URLs.

Same-host GUI copy prefers remote `cp -a`, and same-host move uses remote rename; if remote copy is unavailable, any KIO fallback that may relay payload through the client requires explicit user approval rather than silently changing the data path.

## RDP and VNC

Native RDP and VNC pages reuse the same Secret Service `password` entry as the profile editor. The protocol workers receive the password in process memory; it is not added to command-line arguments or serialized into profile URLs.

Automatic RDP connections reject untrusted certificates even if the profile sets `cert_ignore=1`. Interactive RDP connections, including those started by a local confirmation, use the normal FreeRDP certificate checks and GUI prompts. In that mode `cert_ignore=1` disables verification and should be limited to controlled test environments. The local Podman XRDP fixture uses it only for repeatable localhost smoke tests.

The repository's RDP/VNC integration-test password is generated as a Podman secret. Test profile files contain only `password=.`; `create-test-profiles.sh` pipes the secret directly into `remmina-qt-askpass --store` without printing it.

## Rules for contributors

Changes touching credentials or remote URLs must preserve these invariants:

1. Never put passwords, passphrases or gateway passwords in argv, log output or visible URLs.
2. Never convert saved secrets into plaintext `.remmina` values.
3. Do not expose authenticated `sftp://user:password@host/...` URLs through drag-and-drop, clipboard or desktop services.
4. Tests may check whether a secret exists or whether two temporary test secrets match, but must not print real credential values.
5. Preserve unknown profile fields and avoid destructive migrations without an explicit backup/rollback path.

## Reporting security issues

Do not post credentials, private keys, host secrets or sensitive profile contents in public issues. Use GitHub private security reporting when available; otherwise open a minimal public issue asking for a private contact channel without including the sensitive details.

## In-window SSH authentication on Wayland

GUI-owned OpenSSH sessions pass only a random socket path and one-time token in the child environment; no password or passphrase is placed on argv, environment variables, disk, or MCP tool results. The user-only Qt local socket forwards interactive SSH authentication prompts to a modal FlpyLink-owned dialog, preventing an askpass window from being hidden behind Wayland windows. If the user chooses "remember" for an SSH private-key passphrase, only `remmina-qt-askpass` saves the secret in the configured wallet. Cancelling a prompt does not save or return any secret; MCP automation continues to fail closed without an interactive dialog.

## Ephemeral GUI-only SSH Agent

To avoid asking again when a private-key SSH terminal opens SFTP, FlpyLink creates an isolated foreground `ssh-agent` per GUI process. The socket lives under a user-private (0700) runtime directory and is inherited only by its GUI-owned children, including the KIO SFTP worker. OpenSSH adds a private key to it only after successful user-authorized unlock. The agent stores only unlocked signing capability in memory, never writes decrypted key material to disk, and is terminated on GUI exit or Linux parent death. The user's existing SSH Agent remains unchanged and is still used for explicit SSH-Agent profile authentication. The agent socket, like every SSH Agent, is accessible to other processes running as the same user if its path is known; keep desktop user sessions trusted.
