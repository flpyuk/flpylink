# Remmina Qt agent guide

This repository is the Remmina Qt fork. Treat this file as the operating contract for coding agents and automation agents working in the tree.

## Project boundary

- The actively developed client is the Qt 6 frontend under `qt/`.
- Native Qt sessions currently cover SSH, SFTP, direct RDP and VNC. SPICE and advanced RDP channels remain incomplete.
- Reuse Remmina profiles and Secret Service credentials; do not create a parallel plaintext credential store.
- The primary Linux target is Debian 13 / KDE Plasma / Wayland.

Important entry points:

- `qt/src/mainwindow.*`: connection manager.
- `qt/src/sessionwindow.*`: native session tabs.
- `qt/src/sshsessionpage.*`: QTermWidget + OpenSSH SSH session.
- `qt/src/sftpsessionpage.*`: mount-free KIO SFTP browser, async directory listings, cached navigation, transfers and remote clipboard. Never reintroduce SSHFS.
- `qt/src/climain.cpp`: `remmina-qtctl` automation CLI.
- `qt/src/mcpserver.cpp`: local stdio MCP bridge for existing GUI SSH sessions.
- `qt/src/profileconnection.*`: safe profile-to-OpenSSH argument/environment adapter.
- `qt/src/secretaskpass.cpp`: Secret Service / askpass credential bridge.
- `docs/ARCHITECTURE.md` and `docs/SECURITY.md`: architecture and security invariants.

Do not edit generated/build directories such as `build-qt/`, `build-modern/`, `build-package/` or `dist/` unless the task is explicitly about generated artifacts. Do not delete unrelated untracked files.

## Build and tests

Canonical local workflow:

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
ctest --test-dir build-qt --output-on-failure
```

For SSH/SFTP integration tests:

```bash
./dev/test-servers/up.sh
./dev/test-servers/cli-smoke.sh
```

Before finishing a code change, run at least the directly affected build/tests and `git diff --check`. Report tests that could not be run instead of claiming success.

## Automation CLI contract

Agents should prefer `remmina-qtctl` instead of reconstructing SSH commands or copying credentials into `~/.ssh/config`.

First discover/inspect a profile:

```bash
remmina-qtctl profile list
remmina-qtctl profile show "My server"
```

Use `--details` only when host/username details are actually needed:

```bash
remmina-qtctl profile show "My server" --details
```

A profile selector may be a saved profile name or profile path.

### Non-interactive remote commands

```bash
remmina-qtctl exec "My server" -- uname -a
remmina-qtctl exec "My server" -- sh -c 'command 1; command 2'
```

`exec` is the default for one-shot agent work. It does not create an interactive terminal session.

### Interactive terminal control

There are two distinct modes. Prefer the first one when the user already has a Remmina Qt SSH tab open.

#### Control the exact GUI terminal the user is looking at

```bash
remmina-qtctl session list
remmina-qtctl session view <session-id>
remmina-qtctl session send <session-id> -- 'command text'
remmina-qtctl session key <session-id> Enter
remmina-qtctl session key <session-id> Ctrl+C
```

`session list/view/send/key` talk to the running Remmina Qt process over the per-user D-Bus session bus. They do **not** open another SSH connection. Input is injected into the same `QTermWidget` / PTY that the user is viewing, so user and agent can observe and operate the same SSH session.

`session view` intentionally returns only the terminal's current screen-sized region. It does not dump scrollback/history. This keeps agent context bounded and makes the command describe what is currently on the terminal screen rather than everything printed earlier.

`session send` sends literal text and does not implicitly press Enter. Use a separate `session key ... Enter` when the command should be submitted. `session key` also supports common terminal keys and modifier forms such as `Ctrl+C`, `Escape`, `Tab`, arrows, Home/End, PageUp/PageDown and function keys.

The GUI session ID is ephemeral and belongs to that tab lifetime. Discover it with `session list` instead of caching it across Remmina restarts. These commands require the Remmina Qt GUI process to be running in the same desktop/session-bus user context as the agent.

#### Open a separate standalone PTY

```bash
remmina-qtctl pty "My server"
# `shell` and `connect` are compatible aliases.
```

`pty` launches a new OpenSSH connection with forced remote TTY allocation (`ssh -tt`). An agent host using this mode must retain its own PTY/process handle. This is useful when there is no GUI tab to share, but it is not the preferred mode for cooperating with a user in an already-open terminal.

Never pass passwords on argv, stdin scripts or environment variables invented by the agent. Saved password/passphrase authentication is resolved through `remmina-qt-askpass`; missing required saved credentials fail closed instead of opening a password prompt in automation mode.

## MCP integration

`remmina-qt-mcp` is a local, stdio-only MCP adapter for the existing D-Bus
session surface and saved-profile discovery. An agent must explicitly register
it with an MCP client; it is not a TCP service. Available tools are
`profile_list`, `profile_show`, `session_list`, `session_view`,
`session_send`, and `session_key`. There is deliberately no credential
lookup or arbitrary shell-execution MCP tool. Prefer `session_list` before
any session ID use, and `session_view` after sending Enter.

See [MCP integration](docs/MCP.md) and `remmina-qtctl help mcp`.

## Remote filesystem / SFTP CLI

Available operations:

```bash
remmina-qtctl sftp ls    "My server" /remote/path
remmina-qtctl sftp stat  "My server" /remote/file
remmina-qtctl sftp cat   "My server" /remote/file
remmina-qtctl sftp mkdir "My server" /remote/dir
remmina-qtctl sftp rm    "My server" /remote/file
remmina-qtctl sftp cp    "My server" /remote/source /remote/destination
remmina-qtctl sftp mv    "My server" /remote/source /remote/destination
remmina-qtctl sftp get   "My server" /remote/file ./local-file
remmina-qtctl sftp put   "My server" ./local-file /remote/file
remmina-qtctl sftp shell "My server"
```

Remote-first rule:

- `cp` executes `cp -a` on the remote host through SSH. File payload stays on the server.
- `mv` executes remote `mv`; file payload stays on the server.
- `ls`, `stat`, `cat`, `mkdir` and `rm` are also remote commands over the saved SSH profile.
- `get` and `put` are deliberate local transfers and are the only normal CLI operations that should move file payload between the client and server.
- `sftp shell` starts the system interactive SFTP client.

Prefer remote `cp`/`mv` over `get` + `put` when source and destination are on the same server. Do not emulate a remote copy by downloading and re-uploading unless the user explicitly asks for a local relay.

## SFTP navigation and drag-out policy

The Qt SFTP frontend must not start SSHFS/FUSE or background systemd mount services.
Remote drag-out is deliberately unavailable: use explicit Download / cached-open.
Local drag-in uploads and remote copy/cut/paste still work. Listing jobs remain
asynchronous with stale-result guards, short-lived cache and loading/empty/error UI.

## GUI SFTP copy / cut / paste semantics

The GUI also follows the remote-first rule:

- Cut + paste / move on the same SFTP endpoint uses `KIO::move`, which the SFTP worker implements as remote SFTP rename. Normal moves therefore do not download/re-upload file contents.
- Copy + paste first runs a remote `cp -a` through the profile's SSH connection, supporting files and directories without routing payload through the local machine.
- The remote-copy path refuses silent top-level overwrite when an item with the same destination name already exists.
- If remote shell copy cannot run, the GUI may offer an explicit KIO fallback. The warning must state that this fallback can stream data through the local machine, and the default choice is not to fall back.
- Never silently change a remote copy into a local download/re-upload path.

KIO's SFTP worker does not provide same-remote `copy()`; a generic KIO remote-to-remote copy can therefore fall back to `get` + `put`. Keep this limitation in mind when changing SFTP code.

## Security invariants

Changes involving profiles, SSH/SFTP or automation must preserve all of these:

1. No password/passphrase/gateway password in argv, logs, visible URLs or generated profile text.
2. No authenticated `sftp://user:password@host/...` in drag MIME, clipboard or desktop-service handoff.
3. Do not turn Secret Service values into plaintext `.remmina` fields.
4. Automation must not pop a password dialog when required saved credentials are missing.
5. Preserve unknown profile fields and existing profile compatibility.
6. Profile duplication must keep copying secrets inside Secret Service rather than exposing them to the main UI.

See `docs/SECURITY.md` before modifying credential or authenticated-URL code.

## Change discipline

- Keep behavior consistent between GUI, CLI and documentation when a capability is exposed in more than one place.
- Add or update smoke coverage for user-visible automation behavior.
- Prefer server-side filesystem operations when source and destination are on the same remote host.
- Do not weaken host-key checking, credential isolation or no-prompt automation behavior to make a test pass.
- Keep unrelated working-tree changes untouched.
