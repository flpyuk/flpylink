# Roadmap

[Documentation](README.md) / Roadmap

[Shipped in 0.22.0](releases/v0.22.0.md) · [Completed work](TODO.md) · [Release policy](RELEASES.md)

The milestones below describe priorities without assigning release dates. Each stage keeps existing Remmina profiles and desktop wallet entries usable.

## Current baseline · 0.22.0

| Area | Available today | Next work |
| --- | --- | --- |
| [SSH workspace](WORKSPACE.md) | Terminal, files, Linux metrics, process controls and port forwarding | Session lifecycle and keyboard accessibility |
| [Files](SFTP_TRANSFERS.md) | FTP and SFTP browsing, draft comparison, reviewed uploads and cached editing | Broader desktop and scaling coverage |
| [Desktops](WORKSPACE.md#remote-desktops) | Direct RDP and VNC with keyboard, mouse and saved passwords | RDP channels, VNC improvements and native SPICE |
| [MCP](MCP.md) | Open saved profiles, share SSH input and work in approved file tabs | Maintain compatibility and test session ownership |
| [Platforms](INSTALL.md) | Debian 13 and Arch Linux packages | Wider Linux testing and a separate [macOS candidate](MACOS.md) |

## Milestone 1 — RDP and VNC feature completeness

- RD Gateway and gateway credentials
- clipboard integration
- audio and microphone redirection
- redirected local folders / drives
- printer and smart-card redirection where practical
- multi-monitor, span and monitor selection
- dynamic resolution and scaling modes
- client name, remote app / startup program options
- reconnect and network-change behavior
- parity checks against the Remmina profile keys already preserved by the Qt editor.

A shared session-page lifecycle would reduce repeated protocol-specific code in `SessionWindow`.

## Milestone 2 — native SPICE and shared session capabilities

- native SPICE page
- VNC clipboard, scaling and connection-quality polish
- consistent reconnect, fullscreen, scaling and clipboard controls across protocols
- shared session toolbar/menu capabilities rather than protocol-specific window chrome.

## Milestone 3 — distribution and quality

- reproducible Debian packaging from the repository
- crash reporting guidance and debug-symbol workflow
- accessibility and keyboard-navigation pass
- HiDPI/fractional-scaling testing on Wayland
- broader Debian/Ubuntu-family compatibility testing.

## 1.0 criteria

- no runtime dependency on the legacy GTK Remmina executable for supported core protocols
- native SSH, SFTP, RDP, VNC and SPICE session pages
- stable profile compatibility with existing Remmina data
- no plaintext credential migration
- upgrade/uninstall behavior documented and tested
- packaged builds that can be installed without a repository-local dependency bundle
- regression coverage for profile preservation, credentials, session grouping and protocol lifecycle
- documentation suitable for users who have never seen the original development branch.

## Later / not near-term

X2Go, WWW and EXEC are inherited Remmina capabilities but are not near-term migration targets. They should only be added after the core remote-desktop protocols and the generic session framework are stable.
