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
- `qt/src/mcpserver.cpp`: sole AI bridge, stdio MCP protocol, tool schemas and GUI D-Bus session access.
- `qt/src/mcpoperations.*`: standalone SSH, SCP, filesystem and PTY operations exposed through MCP.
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
ctest --test-dir build-qt --output-on-failure -R remmina-mcp
```

Before finishing a code change, run at least the directly affected build/tests and `git diff --check`. Report tests that could not be run instead of claiming success.

## MCP-only AI automation contract

RemminaQt (`ifloppy/remmina-qt`) is **not** upstream GTK Remmina. `flpylink mcp` is the **only supported AI automation entry point**; do not reintroduce `remmina-qtctl`, a parallel credential store, agent-specific CLI, or an HTTP network bridge. An AI client explicitly launches the local **stdio** MCP server. The `initialize.instructions` and `tools/list` descriptions are the complete runtime discovery surface; an agent does **not** need to locate repository Markdown files.

Prefer existing, already-authenticated managed SSH sessions: `session_list` discovers ephemeral tab IDs, `session_view` reads only the current visible screen, `session_send` types literal text, and `session_key` presses keys (separate `Enter` required). These tools share the desktop user's D-Bus session and never initiate another SSH connection.

For independent remote work, `ssh_exec` runs one bounded noninteractive SSH command; `ssh_pty_start/read/write/close` creates and operates a background SSH terminal owned by the desktop Session Manager. Use the same ID across MCP clients and GUI. Close unused sessions explicitly; human input takeover blocks AI input and close. A desktop host starts hidden if needed; fail closed if unavailable. Only explicitly opted-in `REMMINA_QT_HEADLESS_PTY=1` clients may use legacy process-local PTYs without a graphical host. Neither mode may request plaintext credentials from the agent.

The `sftp_ls/stat/cat/mkdir/rm/cp/mv` MCP tools run safely quoted commands through OpenSSH; `sftp_cp/mv` operate on the **remote host**, not through local download/re-upload. Explicit `sftp_get/put` use system SCP; `get` has a LOCAL destination, and `put` has a LOCAL source. Filesystem tools do not require SSHFS/FUSE and may modify remote hosts; agents should obtain user authorization when relevant.

All subprocesses inherit only the configured credential-store/askpass boundary (`SSH_ASKPASS`, `REMMINA_ASKPASS_NO_PROMPT=1`). Missing password credentials fail closed without a dialog; never expose passwords via argv, command output, clipboard, `.remmina` fields, or MCP tool results. SSH/SCP invocations have bounded time and output. Avoid reintroducing unbounded command buffers or implicit credential prompts.

MCP has **no network listener**. `tools/list` self-describes arguments and risk hints. GUI operations require the same desktop user and user-session D-Bus. `profile_list`/`profile_show` reveal only non-secret profile metadata. Only register the server with trusted AI clients: terminal-control and file-operation tools can affect real remote systems. Human setup and maintenance notes are in [MCP integration](docs/MCP.md); they are not a runtime prerequisite for an agent.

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
