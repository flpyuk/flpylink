# Roadmap

FlpyLink is being migrated incrementally. Compatibility with existing Remmina profiles and credentials is treated as a hard boundary while UI/session implementations are replaced protocol by protocol.

This roadmap describes direction, not a promise of release dates.

## Current source baseline · 0.21.0 candidate

The Qt shell is usable as a daily SSH/SFTP client and now exposes a credential-safe MCP-only automation bridge:

- Qt connection manager, profile editor, settings and tray;
- groups, Remmina-compatible `labels=` tags and search;
- single-instance D-Bus activation;
- shared movable/closable `SessionWindow` tabs honoring `tab_mode`, with cloning, middle-click close and terminal focus restoration;
- connection-manager access from active session windows;
- native SSH through QTermWidget + OpenSSH, isolated terminal style previews and optional local defaults;
- native SFTP through KIO, including keyboard Enter-to-open navigation;
- MCP-only profile-based SSH exec/PTY and remote file operations without plaintext credential arguments;
- transfer queue with speed/ETA/pause/resume/cancel;
- interactive FTP/SFTP directory-content merges with review and pre-write revalidation;
- mount-free KIO SFTP browsing, cached navigation, animated loading and explicit downloads;
- Secret Service compatibility and safe profile duplication;
- native direct RDP through FreeRDP 3 with framebuffer, mouse/keyboard, saved password and certificate handling;
- native VNC through LibVNCClient with framebuffer, mouse/keyboard and saved password;
- rootless Podman OpenSSH/XRDP/TigerVNC integration fixtures;
- native quick switching, split terminal/file layouts, per-tab folder marks, local draft comparison and bounded MCP listing pages;
- Debian 13 and Arch Linux builds, fresh installation and upgrade gates, with a separate internal macOS candidate. See the [package policy](RELEASES.md).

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

A generic session-page lifecycle should be extracted while RDP is added so future protocols do not require repeated type-specific code in `SessionWindow`.
## Milestone 2 — native SPICE and shared session capabilities

With SSH/SFTP/RDP/VNC all using the Qt session window:

- native SPICE page;
- VNC clipboard, scaling and connection-quality polish;
- consistent reconnect, fullscreen, scaling and clipboard controls across protocols;
- shared session toolbar/menu capabilities rather than protocol-specific window chrome.

## Milestone 3 — distribution and quality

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
