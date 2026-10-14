# Security model

Remmina Qt inherits sensitive connection data from existing Remmina installations. Preserving that data without widening exposure is a core design constraint.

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

## Automation CLI

`remmina-qtctl` treats a profile name/path as a credential handle. It reads only the profile fields needed to configure OpenSSH and delegates saved-password lookup to `remmina-qt-askpass`. There is intentionally no `--password` option. Passwords and passphrases must never be copied into argv, command output or temporary profile fields.

The CLI sanitizes inherited Remmina secret-selection environment variables before launching OpenSSH. Missing password credentials fail before a connection attempt instead of requesting interactive input. File transfer uses system OpenSSH/SCP (SFTP protocol on modern OpenSSH) with the same profile authentication boundary.

Live GUI-session automation uses the existing per-user D-Bus service rather than exposing a network listener or a second credential channel. `session view` reads only the current QTermWidget screen and intentionally excludes scrollback; `session send/key` inject into the already-authenticated PTY and do not recover or print SSH credentials. Session IDs are random, ephemeral tab identifiers, not authentication secrets and not stable profile identifiers.

## MCP and remembered private-key passphrases

`remmina-qt-mcp` is a subprocess-only stdio server. It has no network
listener or separate credential endpoint; the existing D-Bus GUI session
still limits terminal access to the desktop session. The MCP client must be
trusted because sending keys/text can run commands on the remote host.

The optional private-key passphrase is saved under the pre-existing
`ssh_passphrase` secret key only in KWallet / Secret Service. The connection
file may contain `remmina_qt_remember_passphrase=1` and/or a non-secret
`ssh_passphrase=.` marker, never the passphrase itself. The custom Qt askpass
password dialog is interactive only; the existing non-interactive CLI
fail-closed behavior remains unchanged.

## Profile editing and duplication

`ProfileDocument` only updates allowlisted non-secret keys and preserves unknown lines. Existing profiles are backed up before edits.

Duplicating a profile copies secrets **inside Secret Service** from the source profile path to the new profile path. Secret values are not routed through the main-window UI and are not serialized into the copied profile.

## SFTP

KIO receives authenticated internal URLs only inside the process/job boundary. Displayed URLs, item-model URLs and external drag MIME must never include passwords.

SFTP no longer starts SSHFS or offers remote drag-out. Real local files are created only after explicit downloads or cached-open actions using KIO, while local-to-remote drops remain supported. External applications never receive authenticated remote URLs.

Password/keyboard-interactive SFTP temporarily isolates KIO/libssh from `SSH_AUTH_SOCK` to avoid slow or incorrect SSH-Agent authentication paths. Native SSH sessions retain the original agent socket. Same-host GUI copy prefers remote `cp -a`, and same-host move uses remote rename; if remote copy is unavailable, any KIO fallback that may relay payload through the client requires explicit user approval rather than silently changing the data path.
## RDP and VNC

Native RDP and VNC pages reuse the same Secret Service `password` entry as the profile editor. The protocol workers receive the password in process memory; it is not added to command-line arguments or serialized into profile URLs.

RDP performs certificate verification through FreeRDP and asks in the Qt UI before accepting an unknown certificate for the current session. `cert_ignore=1` deliberately disables this protection and should be limited to controlled test/LAN environments. The local Podman XRDP fixture uses it only for repeatable localhost smoke tests.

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
