# FlpyLink

<img src="qt/branding/flpylink.svg" width="76" height="76" alt="FlpyLink logo" />

[![Release](https://img.shields.io/github/v/release/flpyuk/flpylink?display_name=tag)](https://github.com/flpyuk/flpylink/releases)
[![FlpyLink Linux CI/CD](https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml/badge.svg)](https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml)
[![License](https://img.shields.io/badge/license-GPL--2.0%2B-blue)](COPYING)

**FlpyLink** 是面向 Linux 的 Qt 6 / KDE 远程桌面和 SSH 客户端。你可以在同一个会话窗口里操作终端、管理远端文件、查看主机性能和设置端口转发，也可以通过 MCP 让可信任的 AI 客户端使用当前会话。

[English](README.md) · [下载 v0.22.0](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0) · [发布说明](docs/releases/v0.22.0.md) · [安装与迁移](docs/INSTALL.md)

FlpyLink 是从 [Remmina](https://gitlab.com/Remmina/Remmina) 派生的独立项目，沿用已有连接配置和系统凭据库。运行 `flpylink` 启动桌面客户端，运行 `flpylink mcp` 启动本地 MCP 服务。

## 0.22.0 新功能

### SSH 工作区

在 SSH 标签页点击工具栏按钮，可以单独展开或收起各面板，拖动分隔线可调整大小。手动打开已保存的连接时，性能、进程和端口转发面板会恢复上次的展开状态。只想看终端时，按 **Ctrl+Shift+P** 搜索「收起所有面板」。

| 入口 | 用法 |
| --- | --- |
| **性能** | 查看 Linux 主机的 CPU、负载、内存、根分区占用、网络收发速率和运行时间。CPU 和网速从第二次采样开始显示。 |
| **进程** | 按名称、用户名或 PID 搜索，最多显示 2,048 条。结束或强制结束进程前，核对进程名称和 PID 并确认。 |
| **端口转发** | 点「新建」，选择本地转发、远程转发或动态 SOCKS 代理，保存后选中规则点「启动」。默认监听 `127.0.0.1`。 |
| **同屏** | 在终端旁打开 SFTP，按 **Ctrl+Shift+L** 切换上下或左右布局。底部的传输队列也能单独折叠。 |

性能和进程面板通过已有 SSH 连接约每 3 秒采样一次。收起面板或隐藏标签页会暂停对应采样。收起端口转发面板后，转发仍会继续，停止规则或断开 SSH 会释放对应的监听端口。只有手动打开的 SSH 连接可以自动启动已保存的转发规则。远端 Linux 主机所需的工具见 [SSH 工作区说明](docs/ARCHITECTURE.md#ssh-workspace)。

SSH 登录后，SFTP 会检查 FlpyLink 专用 SSH 代理中是否已解锁该配置指定的私钥。验证匹配后，无需重复输入口令，SFTP 仍会单独验证远端主机。如果重启后直接打开 SFTP，且之前只记住了 SSH 终端的口令，首次打开文件页时仍可能需要解锁一次。

### 查找和打开连接

- 在连接管理器按 **Ctrl+K**，用空格分隔多个关键词，还可以按协议、分组和标签筛选。按 **↓** 或 **Enter** 选中第一项，按 **↑** 选中最后一项，在列表中按 **Enter** 连接。
- 在会话窗口按 **Ctrl+Shift+P** 搜索标签页、操作或 SSH 命令片段。按 **Ctrl+Tab** 或 **Ctrl+Shift+Tab** 切换分类。选中命令片段按 Enter 只会复制到剪贴板。
- 侧栏的「AI / MCP」可以复制当前安装对应的配置并查看文件授权。AI 现在可用 [`session_open`](docs/MCP.md#open-a-saved-connection) 打开已保存的 SSH、SFTP、FTP、RDP 和 VNC 连接。

## 安装或升级

下载系统对应的 [0.22.0 安装包](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0)，在下载目录执行对应命令。FlpyLink 软件包与上游 Remmina 冲突，并会替换旧版 `remmina-qt` 包。替换前请阅读[安装与迁移说明](docs/INSTALL.md)。

```bash
# Debian 13 amd64
sudo apt install ./flpylink_0.22.0_amd64.deb

# Arch Linux / CachyOS x86_64
sudo pacman -U ./flpylink-0.22.0-1-x86_64.pkg.tar.zst
```

升级前先完成传输、保存改动，再从托盘退出 FlpyLink。升级后重新打开客户端，并让 MCP 客户端重新连接以加载新版工具。运行 `flpylink --version` 可检查安装版本。

## 原生会话

| 协议 | 支持情况 |
| --- | --- |
| SSH | QTermWidget 和 OpenSSH，支持搜索、重连、文件同屏、主机监控与端口转发 |
| SFTP | KDE KIO 文件管理、缓存编辑和传输，无需 SSHFS 挂载 |
| FTP | 与 SFTP 共用文件管理界面，支持目录浏览、编辑和传输 |
| RDP | FreeRDP 3 直连，支持画面、键鼠、保存密码和证书确认 |
| VNC | LibVNCClient，支持画面、键鼠和保存密码 |

Qt 软件包不含旧版 GTK 客户端。SPICE、X2Go、WWW、EXEC 和 RDP 高级通道尚未实现，后续计划见[路线图](docs/ROADMAP.md)。

### 文件管理

- 在 SSH 中按 **Ctrl+Shift+S** 打开远端文件。按 **Ctrl+D** 标记已载入的目录，按 **Ctrl+Shift+B** 跳转到常用位置。
- 选中文本文件按 **F4** 编辑。**Ctrl+Shift+D** 对比草稿与上次同步的快照，**F7** 和 **Shift+F7** 可逐处查看改动。若远端文件也有变化，可以先对比远端内容，再确认是否上传。
- 在 FTP/SFTP 目标目录点「上传」旁的箭头，选「预览并上传目录内容」，可直接合并站点文件。默认跳过隐藏项、保留同名文件，手动上传无需 AI 授权。
- 在同一 SFTP 服务器内移动文件使用远端重命名，复制时优先在服务器上运行 `cp -a`。如果需要通过本机中转，FlpyLink 会先征求同意。
- FTP 登录成功但数据连接超时时，FlpyLink 可用已保存的凭据浏览支持 Unix 格式 `STAT -la` 的服务器。点击刷新会重试标准目录读取。上传和下载仍需数据连接。

### 按连接设置代理

在 Linux 上，编辑 SSH、SFTP、FTP、RDP 或 VNC 配置，在基本设置中选择「代理服务器」。默认沿用原有连接方式，选择「直连」可跳过系统代理。SOCKS5 和 HTTP CONNECT 仅支持免认证代理，地址填写 `主机:端口`，例如 `127.0.0.1:7897`。保存后重新打开连接。

FTP 的控制和被动数据连接使用同一设置。SFTP 选择直连或自定义代理时，需要填写实际主机名，并先在 `~/.ssh/known_hosts` 中核实并信任目标主机密钥。这两种模式不读取 SSH 配置别名。

## 通过 MCP 使用 AI

打开「AI / MCP → 复制 JSON」，在可信任的 MCP 客户端中注册。如果客户端分栏填写，命令为 `/usr/bin/flpylink`，参数为 `["mcp"]`。服务使用本地 stdio。访问桌面会话需要与 FlpyLink 使用同一桌面用户和 D-Bus 会话。

1. 先用 `tab_list` 和 `session_list` 查看现有会话，优先复用。查找已保存的配置时，`profile_list` 可组合筛选条件，例如 `{"query":"上海 开发","protocol":"SSH"}`。
2. 用准确的配置名调用 `session_open`。如果缺少必需的已保存密码或 SFTP 私钥文件，桌面会显示配置文件、分组、标签和授权范围。你可以在两分钟内选择「连接」或「拒绝」，AI 可用 `session_open_status` 查询结果。登录提示请在 FlpyLink 中完成。
3. 标签页打开后还需检查登录结果。对于 FTP/SFTP，等到 `file_session_ready` 为真并核对授权范围，再使用 `file_*`。独立的 `sftp_*` 工具会另建 SSH 或 SCP 连接。RDP 和 VNC 的键鼠操作仍由你控制。

文件访问默认按标签页授权。开启「全局授权 AI 读写根目录 /」后，所有当前和新开的 FTP/SFTP 标签页会自动授权本地和远端根目录 `/`。在连接管理器按 **Ctrl+Shift+M** 可查看活动会话、接管 SSH 输入或撤销单个标签页的文件授权。「AI 活动」仅显示当前或近期有活动的会话，查找空闲会话时请选择「全部」。更多示例见 [MCP 文档](docs/MCP.md)。

## 数据兼容

FlpyLink 沿用 `~/.local/share/remmina/*.remmina` 连接配置、`group=` 分组、`labels=` 标签、`~/.config/remmina/remmina.pref` 偏好设置及 `org.remmina.Password` 凭据格式。编辑配置会保留未知字段并事先备份。复制配置时，保存的凭据会在 Secret Service 内复制，不会写入配置文件。详见[安全模型](docs/SECURITY.md)。

## 从源码构建

依赖安装脚本使用仓库内的独立目录。主要桌面测试环境为 KDE Plasma / Wayland。

```bash
git clone https://github.com/flpyuk/flpylink.git
cd flpylink
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

参阅[架构说明](docs/ARCHITECTURE.md)、[发布策略](docs/RELEASES.md)、[开发代办](docs/TODO.md)和[贡献指南](CONTRIBUTING.md)。

## 上游与许可证

FlpyLink 保留 Remmina 上游历史、版权信息和[作者署名](AUTHORS)。项目遵循 **GNU GPL v2 或更高版本**，具体以 [COPYING](COPYING)、[LICENSE](LICENSE) 和 [LICENSE.OpenSSL](LICENSE.OpenSSL) 为准。
