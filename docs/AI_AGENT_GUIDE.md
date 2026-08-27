# AI Agent Integration Guide

Remmina Qt exposes a local automation interface through `remmina-qtctl`.
AI agents should use this CLI instead of scraping the GUI, reconstructing SSH commands, or copying credentials into their own configuration.

## Integration model

The recommended model is simple: run `remmina-qtctl` as the same desktop user that owns the Remmina profiles and GUI session.
A saved Remmina profile acts as a credential handle; passwords remain in Secret Service and are resolved by `remmina-qt-askpass`.

There are three execution modes:

1. **Shared GUI terminal** — operate the exact SSH tab the user is watching with `session list/view/send/key`.
2. **One-shot automation** — run a non-interactive remote command with `exec`.
3. **Standalone PTY** — open a separate interactive SSH connection with `pty` when no shared GUI tab is appropriate.

Do not create a second credential store. Do not pass passwords in argv, prompts, temporary files, generated SSH config, or agent context.

## Recommended decision flow

- If the user already has the target SSH tab open, prefer the shared GUI terminal.
- If the task is a single command with machine-readable output, prefer `exec`.
- If the task requires an independent interactive shell, use `pty`.
- For remote filesystem work, prefer `sftp cp/mv/ls/stat/...`; only use `get` or `put` when bytes must cross the client/server boundary.

## Shared GUI terminal

Discover live tabs instead of caching session IDs:

```bash
remmina-qtctl session list
remmina-qtctl session view <session-id>
```

`session view` intentionally returns only the currently visible terminal region and excludes scrollback.
To enter a command into the same PTY the user sees:

```bash
remmina-qtctl session send <session-id> -- 'systemctl status nginx'
remmina-qtctl session key <session-id> Enter
remmina-qtctl session view <session-id>
```

`send` does not press Enter implicitly. `session key` also supports keys such as `Ctrl+C`, `Escape`, `Tab`, arrows, Home/End, PageUp/PageDown and function keys.

A session ID is ephemeral and valid only for the lifetime of that GUI tab.
The shared-session bridge uses the per-user D-Bus session bus and does not open another SSH connection.

## One-shot commands and standalone PTY

```bash
remmina-qtctl exec "My server" -- uname -a
remmina-qtctl exec "My server" -- sh -c 'systemctl is-active nginx; df -h /'
remmina-qtctl pty "My server"
```

`exec` is preferred for a deterministic one-shot task. `pty` creates a separate SSH connection and therefore is not a substitute for shared GUI-terminal control.

## Remote filesystem operations

```bash
remmina-qtctl sftp ls    "My server" /srv/app
remmina-qtctl sftp stat  "My server" /srv/app/config.yml
remmina-qtctl sftp cat   "My server" /srv/app/config.yml
remmina-qtctl sftp mkdir "My server" /srv/app/backups
remmina-qtctl sftp cp    "My server" /srv/app/config.yml /srv/app/backups/config.yml
remmina-qtctl sftp mv    "My server" /srv/app/new.yml /srv/app/config.yml
remmina-qtctl sftp rm    "My server" /srv/app/old.yml
remmina-qtctl sftp get   "My server" /srv/app/log.txt ./log.txt
remmina-qtctl sftp put   "My server" ./config.yml /tmp/config.yml
```

`cp` and `mv` are remote-first operations: data stays on the server when source and destination are on the same endpoint.
`get` and `put` are explicit local transfers. Do not emulate a remote copy with `get` followed by `put`.

The GUI's Parallel SFTP Download feature is optimized for large user-initiated downloads and is documented separately in [SFTP_TRANSFERS.md](SFTP_TRANSFERS.md).
The current `remmina-qtctl sftp get` command remains a conventional explicit client transfer.

## Credential and safety rules

- Treat a profile name/path as the only credential reference an agent normally needs.
- Never request, print, log, copy, or persist a password merely to automate Remmina Qt.
- Never add a `--password` convention in an agent wrapper.
- Missing saved credentials must fail closed instead of opening an unexpected password dialog.
- Preserve host-key verification and the profile's proxy/key/certificate settings.
- Ask before destructive or privilege-changing operations when the surrounding agent policy requires confirmation.

See [SECURITY.md](SECURITY.md) for the full security contract.

## Integrating with an agent framework or MCP server

A generic agent only needs local process execution to use `remmina-qtctl`; a dedicated MCP server is not required.
If a tool-oriented integration is desired, expose a thin wrapper whose tools map to the CLI operations above rather than reimplementing SSH/SFTP.

Recommended wrapper boundaries:

- run under the same logged-in desktop user;
- expose profile selectors and remote paths, never raw credentials;
- keep the D-Bus shared-session bridge local to the user's session;
- return command output and exit status without adding an externally reachable control listener;
- preserve the remote-first behavior of `sftp cp` and `sftp mv`.

## Minimal instructions for an AI agent

An agent integration can use the following policy:

> Use `remmina-qtctl` for Remmina Qt profiles, SSH sessions and remote filesystem work. Prefer `session list/view/send/key` when the user already has the relevant GUI terminal open; otherwise use `exec` for one-shot commands or `pty` for a separate interactive shell. Prefer remote `sftp cp/mv` over download/re-upload. Never request or expose saved passwords, never generate plaintext credential files, and fail closed when saved authentication is unavailable.

## Troubleshooting

If `session list` cannot see a GUI tab, verify that the agent process runs as the same desktop user and has access to the same D-Bus session.
If profile automation fails authentication, verify the profile has usable saved credentials or key/agent configuration rather than injecting a password.
If a session ID stops working, rediscover it with `session list`; IDs are intentionally not stable across tab closure or application restart.
