# Roadmap

FlpyLink is being migrated incrementally. Compatibility with existing Remmina profiles and credentials is treated as a hard boundary while UI/session implementations are replaced protocol by protocol.

This roadmap describes direction, not a promise of release dates.

## Current baseline · 0.22.0

See the [release notes](releases/v0.22.0.md) for changes since 0.21.0.

- **Connection manager** — Search saved profiles by group, tag or name. Clone and switch tabs, preview terminal styles and return to the manager from a session window.
- **SSH** — QTermWidget and OpenSSH support split terminal/file layouts and [collapsible panels](ARCHITECTURE.md#ssh-workspace) for Linux metrics, process management and local, remote or dynamic forwarding.
- **FTP and SFTP** — Browse files through KIO, mark folders, compare drafts and review directory merges before uploading. SFTP can [reuse a matching key](SECURITY.md#sftp) already unlocked in FlpyLink's private agent.
- **Desktop sessions** — Direct RDP uses FreeRDP 3 and VNC uses LibVNCClient. Both support remote display, keyboard, mouse and saved passwords.
- **MCP** — Agents can [open saved profiles](MCP.md#open-a-saved-connection) for all five protocols, share SSH terminals and work within approved file roots. Desktop confirmation can hand interactive login to the user. RDP and VNC remain under human control.
- **Distribution** — Debian 13 and Arch Linux packages go through automated builds, regression tests, clean installs and upgrade checks. macOS has a separate internal candidate. See the [release policy](RELEASES.md).

## Milestone 1 — RDP and VNC feature completeness

After the MVP is reliable:

- RD Gateway and gateway credentials;
- clipboard integration;
- audio and microphone redirection;
- redirected local folders / drives;
- printer and smart-card redirection where practical;
- multi-monitor, span and monitor selection;
- dynamic resolution and scaling modes;
- client name, remote app / startup program options;
- reconnect and network-change behavior;
- parity checks against the Remmina profile keys already preserved by the Qt editor.

A shared session-page lifecycle would reduce repeated protocol-specific code in `SessionWindow`.

## Milestone 2 — native SPICE and shared session capabilities

- native SPICE page;
- VNC clipboard, scaling and connection-quality polish;
- consistent reconnect, fullscreen, scaling and clipboard controls across protocols;
- shared session toolbar/menu capabilities rather than protocol-specific window chrome.

## Milestone 3 — distribution and quality

- reproducible Debian packaging from the repository;
- crash reporting guidance and debug-symbol workflow;
- accessibility and keyboard-navigation pass;
- HiDPI/fractional-scaling testing on Wayland;
- broader Debian/Ubuntu-family compatibility testing.

## 1.0 criteria

A 1.0 release should mean more than “the Qt shell starts”. The target is:

- no runtime dependency on the legacy GTK Remmina executable for supported core protocols;
- native SSH, SFTP, RDP, VNC and SPICE session pages;
- stable profile compatibility with existing Remmina data;
- no plaintext credential migration;
- upgrade/uninstall behavior documented and tested;
- packaged builds that can be installed without a repository-local dependency bundle;
- regression coverage for profile preservation, credentials, session grouping and protocol lifecycle;
- documentation suitable for users who have never seen the original development branch.

## Later / not near-term

X2Go, WWW and EXEC are inherited Remmina capabilities but are not near-term migration targets. They should only be added after the core remote-desktop protocols and the generic session framework are stable.
