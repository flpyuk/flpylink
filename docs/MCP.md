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

The MCP subprocess must run as the **same local desktop user** as RemminaQt. Existing GUI SSH tabs are accessible only when the agent also shares the GUI's D-Bus session. Profile-based SSH operations can run without the GUI, provided saved credentials and OpenSSH are available. Merely installing RemminaQt does not register it with AI clients; registration is always explicit.

On connection, `initialize.instructions` identifies RemminaQt and describes workflow and security requirements; `tools/list` publishes every tool with argument schema, guidance and read/write annotations. Agents do not need to find local documentation or invoke any other helper CLI.

## Available tools

| Tools | Behavior |
| --- | --- |
| `profile_list`, `profile_show` | Discover saved profiles and optionally their non-secret host/user metadata |
| `session_list`, `session_view` | Discover **existing GUI** SSH tabs and read their visible screen, not scrollback |
| `session_send`, `session_key` | Enter literal text or keys into an existing GUI tab; sending text does not press Enter |
| `ssh_exec` | Start a **new** SSH connection for one remote command, returning capped output and exit status |
| `ssh_pty_start`, `ssh_pty_read`, `ssh_pty_write`, `ssh_pty_close` | Manage an independent interactive SSH PTY owned by this MCP server process |
| `sftp_ls`, `sftp_stat`, `sftp_cat` | Query a remote directory/file via OpenSSH and remote shell utilities (no SSHFS) |
| `sftp_mkdir`, `sftp_rm`, `sftp_cp`, `sftp_mv` | Create/delete/copy/move **on the remote host**, with quoted paths |
| `sftp_get`, `sftp_put` | Explicit SCP download/upload between remote and **local filesystem** |

Use `session_list` before using a GUI tab ID, as IDs are ephemeral. An independent PTY ID is valid only for the lifetime of the particular MCP process. When the server exits, it terminates its standalone PTYs; this does not affect the user's GUI tabs.

Remote `cp -a` and `mv` work on the remote host, so no local relay occurs. `get` and `put` intentionally transfer through the local client. The latter use SCP, not an SSHFS mount. File transfer calls are synchronous and currently bounded to 120 seconds; long-running transfers may need a separate client.

## Security and limits

- Passwords and private-key passphrases are never parameters or results of MCP tools. Saved credentials stay in KWallet / Secret Service, accessed only by `remmina-qt-askpass`.
- Password-auth profiles **fail closed** if no saved password is available; the MCP server does not open a password dialog. SSH key authentication and configured ssh-agent are supported.
- Standalone commands use a default 30-second deadline (configurable up to 120 seconds); output is capped at **256 KiB**. An independent PTY buffers up to **128 KiB** between reads and reports lost output if it overflows. Up to 8 standalone PTYs per client.
- `ssh_exec`, `session_send/key`, PTY write and SFTP mutating tools can affect real systems. Register the server only with trusted AI clients and authorize potentially destructive actions.
- GUI sessions require the same per-user D-Bus context; no password recovery, external listener or privileged authentication channel is provided.
- MCP tool `sftp_cat` and `ssh_exec` may legitimately return *remote file/command content*; agents should not request sensitive remote data without authorization.

## Development tests

```sh
cmake --build <build-directory> --target remmina-qt remmina-qt-mcp
ctest --test-dir <build-directory> --output-on-failure -R 'remmina-mcp'
```

Hermetic tests use fake SSH/SCP executables, exercise authentication failure, timeouts, output limits, remote quoting and PTY lifecycle. The shared-GUI-session integration test uses an isolated D-Bus and offscreen Qt environment. Actual external SSH servers require additional integration tests.
