<h1 align="center">
  <img src="docs/assets/flpylink.svg" width="100%" alt="FlpyLink">
</h1>

<p align="center">
  <strong>SSH, remote files and desktops in one native Linux workspace.</strong><br>
  Built with Qt 6 and KDE. Share live sessions with a trusted AI client over MCP.
</p>

<p align="center">
  <a href="https://github.com/flpyuk/flpylink/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/flpyuk/flpylink?display_name=tag&amp;color=287f76"></a>
  <a href="https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml"><img alt="Linux build and tests" src="https://img.shields.io/github/actions/workflow/status/flpyuk/flpylink/debian13.yml?branch=main&amp;label=Linux"></a>
  <a href="COPYING"><img alt="GPL v2 or later" src="https://img.shields.io/badge/license-GPL--2.0%2B-4166a1"></a>
</p>

<p align="center">
  <a href="README.zh-CN.md">中文</a> ·
  <a href="#install">Install</a> ·
  <a href="docs/README.md">Docs</a> ·
  <a href="docs/MCP.md">MCP</a> ·
  <a href="docs/releases/v0.22.0.md">Releases</a>
</p>

[![SSH terminal with CPU, memory, disk, network and process panels in FlpyLink](docs/assets/ssh-workspace.png)](docs/WORKSPACE.md)

*SSH workspace with sample data. Resize or collapse each panel independently.*

## Install

Choose a **[v0.22.0 release](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0)** package and its checksum. Follow the [installation guide](docs/INSTALL.md) to verify and install the download.

| System | Package | Verify and install |
| --- | --- | --- |
| Debian 13 · amd64 | [.deb](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink_0.22.0_amd64.deb) | [SHA‑256](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink_0.22.0_amd64.deb.sha256) · [APT steps](docs/INSTALL.md#debian-13) |
| Arch Linux / CachyOS · x86_64 | [.pkg.tar.zst](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink-0.22.0-1-x86_64.pkg.tar.zst) | [SHA‑256](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink-0.22.0-1-x86_64.pkg.tar.zst.sha256) · [pacman steps](docs/INSTALL.md#arch-linux--cachyos) |

> [!IMPORTANT]
> FlpyLink is an independent fork of [Remmina](https://gitlab.com/Remmina/Remmina). It reuses existing profiles and desktop wallet entries. The packages conflict with upstream Remmina and replace the old `remmina-qt` package. [Check compatibility before switching](docs/INSTALL.md#upgrade).

## Your first connection

1. Launch **FlpyLink** or run `flpylink`. Press <kbd>Ctrl</kbd>+<kbd>K</kbd> to search saved connections, or choose **新建连接** (New connection).
2. Open an SSH profile. Choose **性能** for Linux host metrics, **进程** to inspect processes or **端口转发** to manage local, remote and dynamic SOCKS forwards.
3. Choose **同屏** to browse SFTP beside the terminal. The file browser can reuse the matching key unlocked by SSH. Select a text file and press <kbd>F4</kbd> to edit it.

| Task | Guide |
| --- | --- |
| Switch tabs, resize panels or change terminal appearance | [SSH workspace and shortcuts](docs/WORKSPACE.md) |
| Forward a database port to your laptop | [Local forwarding example](docs/WORKSPACE.md#port-forwarding) |
| Preview a folder upload, resume a download or copy on the server | [SFTP and FTP transfers](docs/SFTP_TRANSFERS.md) |
| Open a remote desktop | [Direct RDP and VNC](docs/WORKSPACE.md#remote-desktops) |

Need SPICE, RD Gateway or advanced RDP channels? Check the [roadmap](docs/ROADMAP.md) before migrating.

## Connect an AI client

Open **AI / MCP** in the sidebar and choose **复制 JSON** (Copy JSON). Register the local stdio server with a trusted MCP client, reconnect and call `tab_list` to see open tabs.

<details>
<summary>Linux configuration and settings screenshot</summary>

```json
{
  "mcpServers": {
    "flpylink": {
      "command": "/usr/bin/flpylink",
      "args": ["mcp"]
    }
  }
}
```

![AI / MCP settings with the Linux launcher and per-tab access](docs/assets/mcp-settings.png)

</details>

An agent can [open saved profiles](docs/MCP.md#open-a-saved-connection) for all five protocols. You can take over SSH input or revoke a file grant in **活动会话** (Activity Sessions) with <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>M</kbd>. RDP and VNC stay under your control.

File tabs require individual approval by default. Global access grants both local and remote root directories on current and future FTP/SFTP tabs. Independent SSH and SCP tools have separate access. [Review permissions](docs/MCP.md#approving-live-ftpsftp-transfers) before enabling a client.

## Development

Start with the [Qt build and test guide](qt/README.md), explore the [architecture](docs/ARCHITECTURE.md) or read [how to contribute](CONTRIBUTING.md). For help, [report a problem](CONTACT.md) or [disclose a security issue privately](docs/SECURITY.md#reporting-security-issues).

FlpyLink preserves Remmina’s [author credits](AUTHORS) and copyright history. **GPL v2 or later** · [License](COPYING) · [Notices](LICENSE) · [OpenSSL exception](LICENSE.OpenSSL)
