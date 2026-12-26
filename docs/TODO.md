# Development TODO

This file tracks concrete usability work that should survive individual chat sessions.

## 2026-12-26 SSH workspace requests

The Qt terminal already supports a paired SFTP browser through **同屏**.
Ctrl+Shift+S switches between terminal and files. In split view, Ctrl+Shift+L
switches layouts when the window is wide enough.

The following requests have no assigned release.

- [ ] **Port forwarding.** Add a **端口转发** action to the SSH session. Let users configure local, remote and dynamic SOCKS forwarding, inspect the listening address and destination, and start or stop one rule without closing the terminal. Show bind failures and server refusals. Verify that disconnecting releases the listeners.
- [ ] **Host performance.** Add a collapsible **性能** panel alongside the terminal and files. Show remote CPU, memory, disk usage and network rates. Keep monitoring separate from terminal input and scrollback. Stop sampling on disconnect and show unavailable metrics explicitly.

## 2026-10-17 GUI deployment / SFTP key follow-up

- [x] Fix busy toolbar widget visibility by controlling its QWidgetAction as well as the QProgressBar; automated listing/empty/cache regression passes.
- [x] Add Settings → AI / MCP with per-install executable detection and copyable stdio JSON.
- [x] In-GUI SSH askpass bridge with optional secret-store persistence for private-key passphrases (SSH terminal only).
- [x] Rename main and session window titles to FlpyLink.
- [x] Normalize packaged hicolor icon directory permissions to 0755 (needs next package/deployment).
- [x] **Share the unlocked key after GUI SSH login:** launch a per-FlpyLink temporary SSH Agent and add the selected private key with `AddKeysToAgent=yes`; inherit this agent in KIO SFTP worker. Does not modify global ssh config/agent or write plaintext secrets. Local agent lifecycle and GUI askpass tests pass.
- [x] **Real encrypted-key SFTP verification (2026-10-17):** on 0.18.0-5, released under the former RemminaQt name, reconnected BeroHost SSH, unlocked its encrypted private key once, verified it entered the GUI-only agent, then opened KIO SFTP. The KIO worker inherited the agent socket, no second password dialog appeared, and `kioclient --noninteractive cat sftp://…/etc/hostname` read a small remote file successfully (exit 0).
- [x] **Native SFTP private-key first open:** FlpyLink can prompt in the file tab, remember after local decryption, and reconnect with the saved credential after an application restart. The isolated loopback KIO test is `qt/tests/run-sftp-passphrase-loopback.sh <Qt build dir>`.
- [ ] **Further SFTP key UX:** concurrent password-only SFTP and key-based SFTP still share process-wide `SSH_AUTH_SOCK`; improve per-profile worker isolation.
- [ ] Confirm the user has fully stopped the old FlpyLink GUI process after upgrading: a pre-upgrade executable can remain active with `/proc/$pid/exe` marked `(deleted)`; all new GUI changes are invisible until complete restart.

## 2026-08-17 automation and session batch

- [x] Integrate saved Remmina profiles with MCP without copying credentials into `~/.ssh/config` (migrated to MCP-only on 2026-10-17).
- [x] Support profile-based SSH `exec`, interactive `shell`/`connect`, and non-interactive authentication through the existing askpass boundary.
- [x] Support remote file `ls`, `stat`, `cat`, `get`, `put`, `mkdir`, `rm`, `cp`, and `mv` operations.
- [x] Expose `pty` as the explicit standalone PTY mode for automation agents.
- [x] Let agents enumerate, view and operate an already-open GUI SSH tab through `session list/view/send/key` without creating another SSH connection.
- [x] Keep `session view` bounded to the current QTermWidget screen rather than scrollback/history.
- [x] Make same-host SFTP copy/move server-side-first and require explicit approval before a KIO copy relay fallback.
- [x] Ensure MCP automation never falls back to a password dialog and never accepts a password parameter.
- [x] Package the local `remmina-qt-mcp` stdio bridge beside `remmina-qt`; retire the standalone Agent CLI.
- [x] Enter opens the selected SFTP directory/file.
- [x] Switching to an SSH tab automatically restores terminal input focus.
- [x] Session windows can reopen the connection manager to start another session.
- [x] Current SSH/SFTP/RDP/VNC sessions can be cloned into a new tab.
- [x] Middle-clicking a session tab closes it.
- [x] Add rootless Podman SSH fixture and smoke coverage for CLI exec/transfers and SFTP Enter navigation.
