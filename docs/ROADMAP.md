# Roadmap

Remmina Qt is being migrated incrementally. Compatibility with existing Remmina profiles and credentials is treated as a hard boundary while UI/session implementations are replaced protocol by protocol.

This roadmap describes direction, not a promise of release dates.

## Current baseline — v0.16

The Qt shell is usable as a daily SSH/SFTP client:

- Qt connection manager, profile editor, settings and tray;
- groups, Remmina-compatible `labels=` tags and search;
- single-instance D-Bus activation;
- shared movable/closable `SessionWindow` tabs honoring `tab_mode`;
- native SSH through QTermWidget + OpenSSH;
- native SFTP through KIO;
- transfer queue with speed/ETA/pause/resume/cancel;
- read-only SSHFS-backed external drag-out;
- Secret Service compatibility and safe profile duplication.
## Milestone 1 — native RDP MVP

Highest priority.

Acceptance criteria:

- `RdpSessionPage : QWidget` inside the existing `SessionWindow`;
- direct RDP connection through FreeRDP 3;
- framebuffer rendering with Qt paint/update scheduling;
- mouse and keyboard input;
- saved Remmina password reuse through Secret Service;
- certificate verification prompt;
- resize/reconnect/disconnect lifecycle;
- worker-thread FreeRDP event loop with GUI-thread-safe callbacks;
- no GTK window embedding or legacy Remmina process required.

The first RDP milestone intentionally focuses on direct connections. RD Gateway, advanced redirection and multi-monitor support can follow once the base session lifecycle is stable.
## Milestone 2 — RDP feature completeness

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

A generic session-page lifecycle should be extracted while RDP is added so future protocols do not require repeated type-specific code in `SessionWindow`.
## Milestone 3 — native VNC and SPICE

Once the generic session-page contract is proven by SSH/SFTP/RDP:

- native VNC page with Qt rendering and input;
- native SPICE page;
- consistent reconnect, fullscreen, scaling and clipboard controls across protocols;
- shared session toolbar/menu capabilities rather than protocol-specific window chrome.

## Milestone 4 — distribution and quality

- reproducible Debian packaging from the repository;
- CI for build and regression tests;
- release artifacts and checksums generated automatically;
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
