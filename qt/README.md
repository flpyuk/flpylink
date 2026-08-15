# Remmina Qt Shell

This directory contains the experimental Qt 6 / KDE frontend for Remmina.
It is built as a standalone target so the mature GTK/protocol implementation
can keep working while UI pieces are migrated incrementally.

## Current stage (0.10)

- Native Qt Widgets/Breeze main window with groups, search and sorting.
- Modern card-based connection list instead of the legacy spreadsheet-style table.
- Native `QMenuBar`, automatically exported to Plasma Global Menu.
- Native Qt preferences for common appearance and session behavior settings.
- Native KDE system tray with show/new/preferences/quit actions and `--tray` startup.
- Installable `.desktop` entry with New, Preferences and Start-in-Tray actions.
- Preference writes are allowlisted, atomic and backed up to `remmina.pref.qt.bak`.
- Qt profile editor for common connection fields.
- SSH advanced profile page: certificate, commands, ProxyCommand, compression, strict host keys, X11 and compatibility toggles.
- RDP advanced profile page: resolution, redirected folders, multi-monitor, RD Gateway metadata, clipboard/printer/smartcard and reconnect options.
- Profile writes enforce a hard allowlist; password/passphrase/gateway-password/PTH/PIN keys cannot be changed through this document API.
- Atomic profile saves with a `.bak` copy before editing existing profiles.
- Password/passphrase fields are preserved as opaque text and never parsed,
  displayed or changed by the Qt editor.
- Duplicate profiles and recoverable removal into `remmina/.trash`.
- KIO-powered SFTP session pages for SSH/SFTP profiles, integrated into the shared tabbed session window.
- Dolphin → SFTP drag-and-drop upload, including dropping onto subfolders.
- SFTP → external file-manager drag-out through a read-only SSHFS-backed local `file://` path; no remote `sftp://` credential handoff.
- SSH sessions are native Qt/QTermWidget tabs; RDP/VNC/SPICE still use the Remmina backend.
## Development

```bash
./dev/bootstrap-qt-deps.sh   # no sudo; also prepares private KIO headers
./dev/build-qt.sh
./dev/run-qt.sh
```

Useful entry points:

```bash
./dev/run-qt.sh --new
./dev/run-qt.sh --preferences
./dev/run-qt.sh --sftp ~/.local/share/remmina/example.remmina
```

Set `REMMINA_BACKEND=/path/to/remmina` to test another backend build.

## Current limitations

- RDP/VNC/SPICE session pages are not Qt yet; SSH and SFTP are native Qt tabs.
- Remmina libsecret passwords are reused by Qt SSH and SFTP; RDP/VNC credentials remain owned by the legacy backend.
- KIO SFTP currently supports direct SSH/SFTP profiles only; Remmina-specific
  SSH tunnel configuration is detected and refused instead of being bypassed.
- Protocol-specific advanced editor pages are still being migrated.
## Optional user-local install

The install build has an empty RPATH and uses the system Qt/KF6 runtime.
Nothing is installed automatically during development.

```bash
./dev/install-qt-user.sh
./dev/uninstall-qt-user.sh
```

- Single-instance D-Bus activation forwards normal launch/new/preferences/SFTP requests to the running Qt process.
- Installed desktop entry can open `.remmina` files directly.
- Removed profiles can be restored from the `.trash` directory via the File menu.

## 0.7 usability milestone

- Single-instance activation uses the session D-Bus; repeated launches are forwarded to the running Qt frontend.
- Direct `.remmina` file and supported Remmina URI forwarding is implemented without taking over system defaults.
- Qt frontend tray visibility is stored separately from the legacy Remmina backend tray preference.
- When the Qt tray is active, delegated Remmina sessions are launched with `--no-tray-icon` to avoid duplicate tray icons.
- User-local installation is validated with an empty RUNPATH and system Qt/KF6 runtime libraries.

## 0.7.1 crash fix

- Fixed a selection-change crash caused by assuming `selectedRows()` was non-empty whenever the selection model reported a selection.
- Added a regression test covering transient/non-column-zero selection states.

## Native Qt SSH sessions

SSH profiles now open in a Qt/QTermWidget session window instead of the GTK Remmina connection window. The session uses the system OpenSSH client and keeps copy/paste, search, zoom, fullscreen, reconnect and SFTP actions in the menu bar. RDP/VNC/SPICE still fall back to the mature Remmina backend.

For password-auth profiles, saved Remmina secrets are reused through the original `org.remmina.Password` Secret Service schema. SSH identity-file, agent, compression, X11 forwarding, proxy command, certificate and strict host-key options are mapped from the profile.

## Native session framework

- SSH sessions now run as native Qt pages backed by QTermWidget and system OpenSSH.
- Session windows use movable/closable Qt tabs and honor Remmina `tab_mode` grouping (group/protocol/all/separate).
- Existing Remmina passwords are reused through the same `org.remmina.Password` libsecret schema.
- SSH_ASKPASS keeps saved passwords out of argv, environment values, logs, and `.remmina` files.
- The Qt profile editor can replace/store passwords in the same Secret Service; leaving the field empty preserves the existing secret.
- RDP/VNC/SPICE still fall back to the legacy backend until their Qt session pages are implemented.

## 0.10 session integration

- SFTP now opens as a tab in the shared Qt SessionWindow instead of a separate window.
- SFTP reuses the profile username and existing Remmina Secret Service password without exposing the password in the address bar or drag URLs.
- The packaged QTermWidget color-scheme directory is explicitly registered; the default terminal uses the dark BreezeModified/Konsole-like palette.
- A live read-only SFTP authentication smoke test confirms the saved 8SE credentials can list the remote root without another password prompt.

## 0.10.1 stability fixes

- Disables QTermWidget terminal drop targets to avoid the Qt6/Wayland selected-text drag crash path.
- Adds a Konsole-style SSH terminal context menu for copy, paste, search, clear, SFTP and reconnect.
- Uses a fixed-pitch Hack terminal font and keeps the BreezeModified dark color scheme.
- Removes the KIO automatic UI delegate from SFTP jobs; saved Remmina credentials are supplied directly and failures stay inside the session tab.
- Adds a page-level SFTP smoke test so the actual SftpSessionPage authentication path can be verified.

## 0.11 SFTP file-manager milestone

- SFTP opens the remote account home directory by default and shows `~/` in the location bar.
- Back/forward/up/home navigation is available; mouse Back/Forward side buttons work over the SFTP page.
- SFTP has a File menu, upload toolbar button, and context menu for open/download/upload/new-folder/rename/delete/refresh.
- Double-clicking a remote file downloads it through Remmina's authenticated KIO path to a local cache, then opens the local copy, avoiding a second SFTP authentication prompt from external file managers.
- Remote delete is permanent and always asks for confirmation.

## 0.12 SFTP transfer and terminal input fixes

- Bundled QTermWidget now falls back to the application-private `kb-layouts` directory on Linux, restoring the full default keytab for arrows, navigation/function keys and keypad/NumLock semantics.
- SFTP remote rows are no longer drag sources; local-to-remote drop upload remains supported without leaking an `sftp://` URL to external KIO/Dolphin.
- SFTP transfers are tracked in an in-window queue with progress plus pause, resume, cancel and clear-completed controls.
- Download/open paths keep authentication and remote transfer inside Remmina Qt; only the completed local cached file is handed to the system opener.

## 0.13 external SFTP drag-out milestone

- Restores remote → Dolphin/file-manager drag-out without exposing an `sftp://` URL to the drop target.
- Each direct SSH/SFTP profile gets a read-only SSHFS mount under the user runtime directory, owned by a transient `systemd --user` service.
- Remote drag MIME contains only a local `file://.../remmina-qt/sshfs/...` path, so Dolphin and other applications do not perform a second SFTP authentication.
- SSHFS authentication reuses the existing Remmina libsecret credential via `remmina-qt-askpass`; the password is never placed in argv or a systemd unit environment variable.
- Saved credentials are now returned by askpass before `QApplication` initialization, allowing headless/transient SSH and SSHFS authentication while preserving Qt dialogs for genuinely interactive prompts.
- SSHFS mounts are read-only: explicit uploads, renames and deletes continue through Remmina Qt's authenticated KIO transfer path.
- The mount is profile-level and intentionally survives closing an SFTP tab so an external copy is not interrupted; the user service lifetime naturally ends at logout.
- If `sshfs` or user-systemd is unavailable, browsing/open/download/upload continue to work and remote drag-out remains disabled.

## 0.13.1 SFTP authentication reliability

- Password/keyboard-interactive SFTP pages isolate KF6/libssh from `SSH_AUTH_SOCK`, preventing GCR SSH Agent probing from delaying the connection and eventually producing a false authentication failure.
- Native SSH terminals preserve the original agent socket for agent/key-based SSH sessions even while a password SFTP tab is open.
- SFTP status text now appears only in the SessionWindow status bar; the duplicate page-level status label was removed.
- Initial SFTP loading is deferred until the page is attached to the SessionWindow, so the bottom status bar receives the first “正在读取…” message.

## 0.14 transfer metrics

- The SFTP transfer queue now shows total size, transferred bytes, live transfer speed, ETA, percentage progress and state for uploads, downloads and cached-open downloads.
- Metrics come directly from KJob/KIO byte counters and speed signals rather than UI-side polling; ETA is recalculated from remaining bytes and current throughput.
- Pausing clears the live speed/ETA display, resuming restarts measurement, and completed jobs retain final size/transferred/progress information.

## 0.15 profile duplication and resizable transfer pane

- Duplicating a connection now copies its Remmina Secret Service credentials to the new profile path without exposing secret values through the main UI, logs, or profile file.
- Password, SSH private-key passphrase, and RDP gateway password entries are copied when present; duplicating a profile with no saved secret continues to work normally.
- The SFTP file list and transfer queue now use a vertical splitter, so the transfer pane can be resized interactively instead of being capped at a fixed height.
- The chosen SFTP transfer-pane split position is persisted through Qt settings and restored for future SFTP tabs.

## 0.16 Remmina-compatible profile labels

- Restored upstream Remmina `labels=` support in the Qt profile model and editor. Multiple tags remain comma-separated for full compatibility with legacy Remmina profiles.
- Connection cards render labels as compact badges, and the main search now matches labels in addition to name, server, protocol and group.
- The sidebar now exposes an independent label filter that can be combined with the existing group filter.
- Tag input is normalized on save by trimming whitespace, removing empty entries and de-duplicating labels case-insensitively while preserving the first spelling.
