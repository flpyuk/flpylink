# Development TODO

This file tracks concrete usability work that should survive individual chat sessions.

## 2026-08-17 automation and session batch

- [x] Add `remmina-qtctl` so automation can resolve Remmina profiles without copying credentials into `~/.ssh/config`.
- [x] Support profile-based SSH `exec`, interactive `shell`/`connect`, and non-interactive authentication through the existing askpass boundary.
- [x] Support remote file `ls`, `stat`, `cat`, `get`, `put`, `mkdir`, `rm`, `cp`, and `mv` operations.
- [x] Expose `pty` as the explicit standalone PTY mode for automation agents.
- [x] Let agents enumerate, view and operate an already-open GUI SSH tab through `session list/view/send/key` without creating another SSH connection.
- [x] Keep `session view` bounded to the current QTermWidget screen rather than scrollback/history.
- [x] Make same-host SFTP copy/move server-side-first and require explicit approval before a KIO copy relay fallback.
- [x] Ensure CLI automation never falls back to a password dialog and never accepts a password on argv.
- [x] Package `remmina-qtctl` beside `remmina-qt` and expose it from `/usr/bin` in Debian packages.
- [x] Enter opens the selected SFTP directory/file.
- [x] Switching to an SSH tab automatically restores terminal input focus.
- [x] Session windows can reopen the connection manager to start another session.
- [x] Current SSH/SFTP/RDP/VNC sessions can be cloned into a new tab.
- [x] Middle-clicking a session tab closes it.
- [x] Add rootless Podman SSH fixture and smoke coverage for CLI exec/transfers and SFTP Enter navigation.
