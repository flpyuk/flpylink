# RemminaQt — MCP integration

RemminaQt is an independent Qt-based fork of Remmina (`ifloppy/remmina-qt`), **not the GTK upstream application**. Its sole supported AI integration is the local `remmina-qt-mcp` executable; `remmina-qtctl` has been removed.

## Connecting an AI client

RemminaQt's MCP server runs over **local stdio JSON-RPC**. It does not open a TCP/HTTP/SSE endpoint. For a compatible MCP client, register a stdio server with the **actual installed executable path**. An Arch-style package installs:

```json
{
  "mcpServers": {
    "remmina-qt": {
      "command": "/usr/bin/remmina-qt-mcp"
    }
  }
}
```

The same configuration is available in **RemminaQt → 设置 → AI / MCP**, including a copy-to-clipboard button. This screen is for *human setup*, not an additional Agent API; MCP itself remains the only AI bridge.

The `/usr/bin` executable is a symlink to `/usr/libexec/remmina-qt/remmina-qt-mcp`. Client settings differ; adapt the entry to the specific client. For an uninstalled source build, use the absolute path to the built `remmina-qt-mcp` instead.

The MCP subprocess must run as the **same local desktop user** as RemminaQt. Desktop SSH sessions share a single Session Manager on the user's D-Bus session. If the GUI is not running, an MCP client with a graphical session starts a hidden host; no foreground window is opened. GUI and MCP binaries must be upgraded together. Noninteractive profile-based SSH operations still work headlessly. Merely installing RemminaQt does not register it with AI clients; registration is always explicit.

On connection, `initialize.instructions` identifies RemminaQt and describes workflow and security requirements; `tools/list` publishes every tool with argument schema, guidance and read/write annotations. Agents do not need to find local documentation or invoke any other helper CLI.

## Available tools

| Tools | Behavior |
| --- | --- |
| `profile_list`, `profile_show` | Discover saved profiles and optionally their non-secret host/user metadata |
| `session_list`, `session_view` | Discover all managed SSH sessions (GUI and MCP), including source, state, visibility and input owner; read their visible screen |
| `session_send`, `session_key` | Enter literal text or keys into the shared terminal; text does not implicitly press Enter; rejected during human takeover |
| `ssh_exec` | Start a **new** SSH connection for one remote command, returning capped output and exit status |
| `ssh_pty_start`, `ssh_pty_read`, `ssh_pty_write`, `ssh_pty_close` | Create/manage a shared desktop SSH terminal in the background; read retained MCP-origin output with a per-client cursor |
| `session_close`, `activity_list` | Close a managed session unless the human owns input; list current noninteractive tasks |
| `sftp_ls`, `sftp_stat`, `sftp_cat` | Query a remote directory/file via OpenSSH and remote shell utilities (no SSHFS) |
| `sftp_mkdir`, `sftp_rm`, `sftp_cp`, `sftp_mv` | Create/delete/copy/move **on the remote host**, with quoted paths |
| `sftp_get`, `sftp_put` | Explicit SCP download/upload between remote and **local filesystem** |

Use `session_list` to discover and reuse a session before opening another. The desktop host owns all interactive SSH processes, so the same session ID works across MCP clients and remains valid after an MCP client disconnects. IDs end with their tabs or the host process. Close unused AI sessions explicitly.

In the GUI, choose **活动会话 / Activity Sessions** (Ctrl+Shift+M in the connection manager, or the tray/session menu). The list shows origin, visibility, process state and input control. Open Terminal reveals the exact same live terminal; it does not reconnect. Human takeover blocks MCP text, keys and close calls. AI ownership disables local terminal input. GUI-origin sessions initially use shared input for compatibility; MCP-origin sessions initially use AI input. Concurrent AI clients are not individually leased. Native process state does not establish that authentication succeeded.

A graphical client fails closed if it cannot reach the desktop host; it never silently creates a separate PTY. For truly headless use only, explicitly set `REMMINA_QT_HEADLESS_PTY=1` to retain legacy process-local PTYs; these sessions are not attachable to the desktop and terminate on MCP exit. Without that opt-in use `ssh_exec` or start the desktop host. Short-lived exec and file tasks remain independent and are tracked in the GUI while a desktop host is available. The list excludes command text and credentials.

Remote `cp -a` and `mv` work on the remote host, so no local relay occurs. `get` and `put` intentionally transfer through the local client. The latter use SCP, not an SSHFS mount. File transfer calls are synchronous and currently bounded to 120 seconds; long-running transfers may need a separate client.

## Security and limits

- Passwords and private-key passphrases are never parameters or results of MCP tools. Saved credentials stay in KWallet / Secret Service, accessed only by `remmina-qt-askpass`.
- Password-auth profiles **fail closed** if no saved password is available; the MCP server does not open a password dialog. SSH key authentication and configured ssh-agent are supported.
- Standalone commands use a default 30-second deadline (configurable up to 120 seconds); output is capped at **256 KiB**. Managed MCP-origin terminals retain up to **128 KiB** of output, with independent per-client read cursors and an overflow flag; GUI-origin sessions expose only their visible screen. The native terminal does not expose an exit status, so managed PTY reads report -1 for unknown. Up to 8 MCP-origin sessions per desktop host; headless fallback retains its per-client cap.
- `ssh_exec`, `session_send/key`, PTY write and SFTP mutating tools can affect real systems. Register the server only with trusted AI clients and authorize potentially destructive actions.
- GUI sessions require the same per-user D-Bus context; no password recovery, external listener or privileged authentication channel is provided.
- MCP tool `sftp_cat` and `ssh_exec` may legitimately return *remote file/command content*; agents should not request sensitive remote data without authorization.

## Development tests

```sh
cmake --build <build-directory> --target remmina-qt remmina-qt-mcp
ctest --test-dir <build-directory> --output-on-failure -R 'remmina-mcp'
```

Hermetic tests use fake SSH/SCP executables, exercise authentication failure, timeouts, output limits, remote quoting and PTY lifecycle. The shared-session integration test uses an isolated D-Bus and offscreen Qt environment and verifies that independent MCP processes see, read, operate and close the same GUI-owned terminal. Actual external SSH servers require additional integration tests.
