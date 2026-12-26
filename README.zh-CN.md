<h1 align="center">
  <img src="docs/assets/flpylink.svg" width="100%" alt="FlpyLink">
</h1>

<p align="center">
  <strong>在 Linux 上统一管理 SSH、文件和远程桌面。</strong><br>
  Qt 6 与 KDE 原生界面，支持通过 MCP 共享会话。
</p>

<p align="center">
  <a href="https://github.com/flpyuk/flpylink/releases/latest"><img alt="最新版本" src="https://img.shields.io/github/v/release/flpyuk/flpylink?display_name=tag&amp;color=287f76"></a>
  <a href="https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml"><img alt="Linux 构建和测试" src="https://img.shields.io/github/actions/workflow/status/flpyuk/flpylink/debian13.yml?branch=main&amp;label=Linux"></a>
  <a href="COPYING"><img alt="GPL v2 或更高版本" src="https://img.shields.io/badge/license-GPL--2.0%2B-4166a1"></a>
</p>

<p align="center">
  <a href="README.md">English</a> ·
  <a href="#安装">安装</a> ·
  <a href="docs/README.md">文档中心</a> ·
  <a href="docs/MCP.md">MCP</a> ·
  <a href="docs/releases/v0.22.0.md">更新日志</a>
</p>

[![FlpyLink SSH 工作区，左侧显示主机性能，下方显示远端进程，右上方为终端](docs/assets/ssh-workspace.png)](docs/WORKSPACE.zh-CN.md)

*SSH 工作区演示。面板可折叠、可调整大小。*

## 安装

从 [v0.22.0 正式版](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0) 下载对应的安装包和校验文件，放在同一目录下。

| 系统 | 安装包 | 校验 |
| --- | --- | --- |
| Debian 13 · amd64 | [.deb](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink_0.22.0_amd64.deb) | [SHA‑256](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink_0.22.0_amd64.deb.sha256) |
| Arch Linux / CachyOS · x86_64 | [.pkg.tar.zst](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink-0.22.0-1-x86_64.pkg.tar.zst) | [SHA‑256](https://github.com/flpyuk/flpylink/releases/download/v0.22.0/flpylink-0.22.0-1-x86_64.pkg.tar.zst.sha256) |

> [!IMPORTANT]
> FlpyLink 是 [Remmina](https://gitlab.com/Remmina/Remmina) 的独立分支，沿用已有连接配置和系统凭据库。安装包与上游 Remmina 冲突，会替换旧版 `remmina-qt`。升级前请保存编辑、完成传输，并从托盘退出客户端。[查看迁移说明](docs/INSTALL.md#upgrade)

<details>
<summary>在下载目录中校验并安装</summary>

**Debian 13**

```bash
sha256sum --check flpylink_0.22.0_amd64.deb.sha256 &&
  sudo apt install ./flpylink_0.22.0_amd64.deb
```

**Arch Linux / CachyOS**

```bash
sha256sum --check flpylink-0.22.0-1-x86_64.pkg.tar.zst.sha256 &&
  sudo pacman -U ./flpylink-0.22.0-1-x86_64.pkg.tar.zst
```

安装后运行 `flpylink --version` 核对版本。升级后重新打开 FlpyLink，并让 MCP 客户端重新连接。

</details>

## 第一次连接

1. 从应用菜单打开 **FlpyLink**，或运行 `flpylink`。按 <kbd>Ctrl</kbd>+<kbd>K</kbd> 搜索已保存的连接，也可以点「新建连接」。
2. 打开 SSH，点「性能」看 Linux 主机负载，点「进程」查找远程进程，或点「端口转发」管理本地、远程和动态 SOCKS 转发。
3. 点「同屏」在终端旁打开 SFTP。文件管理器会复用 SSH 已解锁的同一把私钥。选中文本文件，按 <kbd>F4</kbd> 即可编辑。

| 常用操作 | 相关指南 |
| --- | --- |
| 切换标签页、调整面板和终端外观 | [SSH 工作区与快捷键](docs/WORKSPACE.zh-CN.md) |
| 把远程数据库端口转发到本机 | [本地转发示例](docs/WORKSPACE.zh-CN.md#端口转发) |
| 对比文件、预览目录上传、在服务器内复制 | [文件管理](docs/WORKSPACE.zh-CN.md#文件管理) · [传输详解](docs/SFTP_TRANSFERS.md) |
| 连接远程桌面 | [RDP 直连与 VNC](docs/WORKSPACE.zh-CN.md#远程桌面) |

目前尚不支持 SPICE、RD Gateway 和部分 RDP 高级通道，迁移前请查看[路线图](docs/ROADMAP.md)。

## 接入 AI 客户端

在侧栏打开 **AI / MCP**，点「复制 JSON」，把配置加入可信 MCP 客户端的本地 stdio 服务。重新连接后，调用 `tab_list` 查看当前标签页。

<details>
<summary>查看 Linux 配置示例和设置截图</summary>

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

![AI / MCP 设置页，显示 Linux 启动命令和默认逐页授权](docs/assets/mcp-settings.png)

</details>

AI 可以用 [`session_open`](docs/MCP.md#open-a-saved-connection) 打开五种协议的已保存连接。在连接管理器按 <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>M</kbd> 打开「活动会话」，可接管 SSH 输入或撤销单个文件标签页的授权。RDP 和 VNC 的键鼠仍由你操作。

文件默认逐页授权。开启全局授权后，当前和新开的 FTP/SFTP 标签页都会授权本地和远端根目录 `/`。该开关不限制独立的 SSH 或 SCP 操作。接入前请了解[授权范围](docs/WORKSPACE.zh-CN.md#ai-与会话授权)。

## 开发与反馈

[构建与测试](qt/README.md) · [架构说明](docs/ARCHITECTURE.md) · [参与贡献](CONTRIBUTING.md) · [反馈问题](CONTACT.md) · [私下报告安全问题](docs/SECURITY.md#reporting-security-issues)

FlpyLink 保留 Remmina 的[作者署名](AUTHORS)和版权历史。**GPL v2 或更高版本** · [许可证](COPYING) · [相关声明](LICENSE) · [OpenSSL 例外条款](LICENSE.OpenSSL)
