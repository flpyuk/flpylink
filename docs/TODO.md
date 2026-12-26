# Completed development work

[Documentation](README.md) / Development history

These checklists record completed work and the tests that cover it. See the [roadmap](ROADMAP.md) for future work or the [changelog](../CHANGELOG.md) for published versions.

## December 2026 · SSH workspace and desktop connections

- [x] Add independently collapsible performance, process and forwarding panels, draggable dividers and a terminal-only view. Keep the existing paired SFTP tab and transfer queue alive while folded.
- [x] Sample Linux CPU, load, memory, root filesystem and network rates. Pause sampling on hidden tabs. Provide a searchable process table and confirm signals against the recorded process start time.
- [x] Manage local, remote and dynamic SOCKS forwarding on the current SSH connection. Save rules per profile and support opt-in startup on manual connections. Check listener conflicts and release on disconnect.
- [x] Reuse the exact OpenSSH key unlocked by a desktop SSH terminal when opening SFTP. Test matching and unrelated agent keys, missing or stale `.pub` files, and unattended file tabs in the isolated loopback fixture.
- [x] Filter saved profiles through MCP and open SSH, SFTP, FTP, direct RDP and VNC tabs with [`session_open`](MCP.md#open-a-saved-connection). Support local confirmation for interactive login and expose the result through `session_open_status`.

See the [SSH workspace](ARCHITECTURE.md#ssh-workspace) for lifecycle and test coverage.

## October 2026 · Desktop packaging and SSH keys

- [x] Fix busy toolbar widget visibility by controlling its QWidgetAction as well as the QProgressBar; automated listing/empty/cache regression passes.
- [x] Add Settings → AI / MCP with per-install executable detection and copyable stdio JSON.
- [x] In-GUI SSH askpass bridge with optional secret-store persistence for private-key passphrases (SSH terminal only).
- [x] Rename main and session window titles to FlpyLink.
- [x] Normalize packaged hicolor icon directory permissions to 0755.
- [x] **Share the unlocked key after GUI SSH login:** launch a per-FlpyLink temporary SSH Agent and add the selected private key with `AddKeysToAgent=yes`; inherit this agent in KIO SFTP worker. Does not modify global ssh config/agent or write plaintext secrets. Local agent lifecycle and GUI askpass tests pass.
- [x] Verify encrypted-key SSH login followed by a KIO SFTP read using the GUI agent.
- [x] **Native SFTP private-key first open:** FlpyLink can prompt in the file tab, remember after local decryption, and reconnect with the saved credential after an application restart. The isolated loopback KIO test is `qt/tests/run-sftp-passphrase-loopback.sh <Qt build dir>`.
- [x] Isolate password, desktop-agent and private-key SFTP worker pools on Linux. See [authentication boundaries](SECURITY.md#sftp).
- [x] Document the [full desktop restart and MCP reconnection](INSTALL.md#upgrade) needed after replacing an installed executable.

## August 2026 · Automation and session management

- [x] Integrate saved Remmina profiles with MCP without copying credentials into `~/.ssh/config` (migrated to MCP-only on 2026-10-17).
- [x] Support profile-based `ssh_exec` and `ssh_pty_start` with non-interactive authentication through the existing askpass boundary.
- [x] Support remote file `ls`, `stat`, `cat`, `get`, `put`, `mkdir`, `rm`, `cp`, and `mv` operations.
- [x] Let agents enumerate, view and operate an already-open GUI SSH tab through `session_list`, `session_view`, `session_send` and `session_key` without creating another SSH connection.
- [x] Limit `session_view` to the current QTermWidget screen.
- [x] Make same-host SFTP copy/move server-side-first and require explicit approval before a KIO copy relay fallback.
- [x] Ensure MCP automation never falls back to a password dialog and never accepts a password parameter.
- [x] Package the local stdio bridge behind `flpylink mcp` and retire the standalone Agent CLI.
- [x] Enter opens the selected SFTP directory/file.
- [x] Switching to an SSH tab automatically restores terminal input focus.
- [x] Session windows can reopen the connection manager to start another session.
- [x] Clone the active session into a new tab.
- [x] Middle-clicking a session tab closes it.
- [x] Add rootless Podman SSH fixture and smoke coverage for CLI exec/transfers and SFTP Enter navigation.
