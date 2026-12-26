# FlpyLink

<img src="qt/branding/flpylink.svg" width="76" height="76" alt="FlpyLink logo" />

**FlpyLink** 是从 [Remmina](https://gitlab.com/Remmina/Remmina) 派生的 Qt 6 / KDE 前端项目。
目标是在尽量保持 Remmina 配置文件、凭据和使用习惯兼容的前提下，逐步把 GTK 界面和会话窗口迁移为原生 Qt 实现。

> FlpyLink（旧名 RemminaQt）是独立项目，**不是 Remmina 官方发布版本**。

桌面入口为 `flpylink`，AI 接口为 `flpylink mcp`。下载见 [Releases](https://github.com/flpyuk/flpylink/releases)。

目前已经原生完成：

- Qt 连接管理器、配置编辑器、设置、托盘和统一会话窗口；
- `flpylink mcp`：通过 MCP 自描述接口执行独立 SSH 命令、操作当前 GUI 终端和远端文件，密码不会出现在工具参数中；
- SSH：QTermWidget + 系统 OpenSSH，并可让 AI/自动化工具读取和操作用户正在看的同一个 PTY；
- SFTP：KIO 文件管理、传输队列、无 SSHFS 挂载的文件管理，同一服务器内复制/移动优先在服务器端完成；
- FTP 登录成功但目录数据连接超时时，FlpyLink 可用已保存的凭据通过控制连接浏览支持 Unix 格式 `STAT -la` 的服务器。点击刷新会重试标准目录读取。上传和下载仍需数据连接。
- Remmina `group=` 分组与 `labels=` 标签；
- 复用原 Remmina Secret Service 保存的密码。

## 0.21.0 新功能：从连接到部署

完整变更见[发布说明](docs/releases/v0.21.0.md)。

- **新建连接**：在空白 SSH / SFTP 表单里点「粘贴地址」，可从 `dev@example.org:2222` 或 `sftp://dev@example.org` 填好主机和用户名。不会自动保存或连接，不接受密码、路径和命令。
- **找连接**　按 Ctrl+K 输入几个关键词，用空格分隔。右边的协议菜单可以精确区分 FTP 和 SFTP，还能叠加分组、收藏和标签筛选。搜索框里按 ↓ 或 Enter 选中第一项，按 ↑ 选中最后一项，在列表里按 Enter 连接。Ctrl+Shift+P 将选中项收藏到本机。
- **上传静态站点**：打开 FTP/SFTP 目标目录，点「上传」旁的箭头，选「预览并上传目录内容」。先核对清单，不套外层目录，不含隐藏项，不删除额外文件，同名文件默认保留。想覆盖时需明确勾选；提交前如果清单变了会要求重新核对。手动上传不需要开 AI 授权。
- **调终端外观**：在 SSH 标签页右键选择「终端外观」，可预览配色、等宽字体、字号和光标闪烁。默认只改当前页，勾选后也会用于新终端。Ctrl+Shift+0 恢复当前页的设定字号。
- **切工作区**　在会话窗口按 Ctrl+Shift+P 搜标签页、操作或命令片段。各分类会显示匹配数，按 Ctrl+Tab 或 Ctrl+Shift+Tab 切换分类。选中命令片段按 Enter 只会复制到剪贴板。SSH 里按 Ctrl+Shift+S 切换文件页，打开「同屏」后用 Ctrl+Shift+L 切换上下或左右布局。工具栏显示当前文件页的实际 AI 授权范围。
- **SSH 面板**　在工具栏点「性能」「进程」「端口转发」可分别展开或收起，拖动分隔线调整大小。按 Ctrl+Shift+P 搜「收起所有面板」可只看终端。手动打开已保存的连接时，三个面板会恢复上次的展开状态。文件页仍通过「同屏」打开，底部的传输队列也能单独折叠。
- **性能和进程**　远端 Linux 主机每约 3 秒更新一次。CPU 和网速从第二次采样开始显示。隐藏标签或收起面板会暂停对应采样。进程列表可按名称、用户名或 PID 搜索，最多显示 2048 条。结束或强制结束进程前需核对名称和 PID 并确认。监控依赖远端的 `/proc`、`awk`、`df`，进程列表还需要 `ps`（procps）和 `getconf`。
- **端口转发**　在 SSH 标签页点「端口转发 → 新建」，选择本地、远程或动态 SOCKS，保存后选中规则点「启动」。默认监听回环地址。手动连接时可按规则自动启动，AI 发起的会话不会自动启用这些规则。收起面板仍会保留转发，可单独停止规则，断开 SSH 会释放对应监听端口。
- **SSH 私钥复用**　SSH 登录后，文件页会先检查 FlpyLink 专用代理中是否已经解锁该配置指定的私钥。验证匹配后无需重复输入口令。如果重启后直接打开 SFTP，且之前只记住了 SSH 终端的口令，首次打开文件页时仍可能需要解锁一次。
- **切目录**：在文件页按 Ctrl+D 标记已载入的位置，Ctrl+Shift+B 跳往常用目录或上级目录。每个标签最多保留 16 处，关掉就清除。Ctrl+L 编辑完整地址，Esc 撤销未提交的地址。
- **改远端文件**：选中文本文件按 F4。Ctrl+H 替换，Ctrl+G 跳到行，Ctrl+Shift+D 对比上次同步的本地快照，F7 / Shift+F7 逐处浏览改动，选「定位到草稿」继续编辑。Ctrl+S 只存草稿；上传时选「先对比…」不会写入远端，看完需重新发起上传并确认。若发现冲突，可选「对比远端…」检查刚读取的远端内容及换行格式，不会覆盖原文件。
- **人机交接**：在连接管理器按 Ctrl+Shift+M 查看活动会话，按 AI 活动、后台和文件授权筛选。可接管单个 SSH 终端输入，也可撤销某个标签的文件授权，不影响其他标签。接管不会停止已运行的命令，也不阻止 AI 读屏。
- **AI 文件权限**　默认按 FTP/SFTP 标签页授权。点侧栏「AI / MCP」可查看当前设置。勾选「全局授权 AI 读写根目录 /」并保存后，所有当前和新开的文件页将自动授权本地和远端根目录 `/`。关闭并保存会撤销自动授权、停止相关任务。这个开关不限制独立的 SSH 或 SCP 操作。
- **AI 批量处理**：已授权的 FTP/SFTP 页可用 `file_list_page` 续读同一份目录快照。整站传输优先用 `file_upload_tree` / `file_download_tree`，无需逐个文件询问。文件页直接显示这一批的预览、已写入、在传、跳过和错误数，点「停止」只取消本批次，不回滚已写入的文件。

## 协议状态

| 协议 | 当前状态 |
|---|---|
| SSH | ✅ Qt 原生 |
| SFTP | ✅ Qt 原生 |
| RDP | ✅ 原生 MVP：Qt + FreeRDP 3，支持直接连接、画面、键鼠、保存密码和证书确认 |
| VNC | ✅ 原生 MVP：Qt + LibVNCClient，支持画面、键鼠和保存密码 |
| SPICE | 🛠 计划中 |
| X2Go / WWW / EXEC | ⏳ 尚未迁移 |

Qt-only 包不会捆绑旧 GTK Remmina 后端。`main` 上 SSH、SFTP、直接 RDP 和 VNC 已经原生化；SPICE 与 RDP 高级通道功能仍待迁移。

## 每个连接单独设置代理

在 Linux 上，编辑 SSH、SFTP、FTP、RDP 或 VNC 配置，在基本设置中选择“代理服务器”。默认沿用原有连接方式。选择“直连”可跳过系统代理。SOCKS5 和 HTTP CONNECT 仅支持免认证代理，地址填写 `主机:端口`，例如 `127.0.0.1:7897`。保存后重新打开连接。

FTP 的控制和被动数据连接使用同一设置。SFTP 选择直连或自定义代理时，需要先核实并在 `~/.ssh/known_hosts` 中信任目标主机密钥，此模式不读取 SSH 配置别名。

## AI 自动化（仅 MCP）

AI 可以用 `profile_list` 查找已保存的连接，再用 [`session_open`](docs/MCP.md#open-a-saved-connection) 按原协议打开 SSH、SFTP、FTP、RDP 或 VNC 标签页。调用前先用 `tab_list` 查看现有会话。文件页沿用原有授权，远程桌面由你操作。创建标签页后仍需确认登录结果。

如果已有获授权的 FTP 或 SFTP 标签页，AI 可直接用 `file_*` 操作。`sftp_*` 会另建 SSH 连接。打开新会话时，如果缺少登录凭据，FlpyLink 会显示配置文件、分组和标签，供你在 2 分钟内选择「连接」或「拒绝」。AI 可用 `session_open_status` 查询结果。

FlpyLink 统一使用本地 **stdio MCP 服务** `flpylink mcp`，不再提供独立的 Agent CLI。AI 客户端可通过 MCP 自动发现连接配置、正在使用的 GUI SSH 终端、独立 SSH 命令与交互式 PTY、远端文件操作和 SCP 上传下载功能；工具参数和安全约束会在 MCP 协议中自描述，不需要另找 Agent 文档，也不暴露保存的密码。

从连接管理器侧栏或「设置」打开「AI / MCP」。选择「复制 JSON」即可取得当前安装配套的配置。如果客户端分栏填写，点「复制路径」填入命令栏，参数填 `mcp`。缺少配套组件时复制按钮会停用。

`profile_list` 支持按名称、分组和协议组合搜索。例如传入 `{"query":"上海 开发","protocol":"SSH"}`，只返回同时匹配两个关键词的 SSH 配置。调用参数有误时，可根据 `structuredContent.reason_code` 和 `tools/list` 修正。拼错 `preview` 会在执行前被拒绝。

在可信任的 MCP 客户端中注册 stdio 服务：命令 `/usr/bin/flpylink`，参数 `["mcp"]`。访问现有 GUI 终端须与 FlpyLink 使用同一桌面用户和 D-Bus 会话。详见 [MCP 文档](docs/MCP.md)。

## 安装

发布构建以 **Debian 13 amd64** 和 **Arch Linux x86_64** 为基线。CachyOS 使用 Arch 软件包，主要桌面测试环境是 **KDE Plasma / Wayland**。请用下载到的实际文件名替换下面的示例：

```bash
sudo apt install ./flpylink_VERSION_amd64.deb
# Arch Linux / CachyOS
sudo pacman -U ./flpylink-VERSION-REV-x86_64.pkg.tar.zst
```

新包会替换旧 `remmina-qt` 包；与上游 GTK Remmina 的兼容限制见安装文档。用户目录中的 `.remmina` 配置和 Secret Service 密码不会因为软件包替换而被删除。

升级前请先阅读 [安装与迁移说明](docs/INSTALL.md)。
## 数据兼容

FlpyLink 继续使用原版数据格式：

- 连接配置：`~/.local/share/remmina/*.remmina`
- 偏好设置：`~/.config/remmina/remmina.pref`
- 保存密码：Secret Service `org.remmina.Password`
- 分组：`group=`
- 标签：`labels=tag1,tag2`

密码不会迁移成明文。配置复制时，保存的密码、SSH 私钥口令和网关密码会在 Secret Service 内复制到新 profile，而不会写入 `.remmina` 文件。

## 主要特性

- 卡片式连接列表、分组 + Tag 组合筛选、全文搜索；
- 单实例、KDE 全局菜单与系统托盘；
- SSH 标签页、复制粘贴、搜索、重连和 SFTP 入口；切换标签自动恢复终端焦点，支持克隆会话和中键关闭标签，并可通过临时会话 ID 与 AI/自动化工具共享当前终端；
- 已连接的会话窗口可以直接呼出连接管理器，方便继续打开其他 profile；
- SFTP 前进/后退/Home、侧键、Enter 打开选中项、上传下载、重命名、删除和右键菜单；同一远端内复制/移动优先服务器端完成，避免无意义下载再上传；
- 远程文件本地编辑同步：打开的 SFTP 文件会监控本地内容变化，返回 Remmina 后询问是否上传覆盖，并在覆盖前检查远端是否也发生变化；
- 文件传输队列显示大小、已传输、速度、ETA、进度和状态，并支持暂停/继续/终止；
- SFTP 不再创建 SSHFS 挂载，远程文件拖出到 Dolphin 暂时禁用；请使用下载按钮将文件保存到本地；
- 编辑 profile 时保留未知 Remmina 字段并在修改前创建 `.bak`。
## 开发与路线图

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

RDP/VNC MVP 已经接入统一 `SessionWindow`。下一阶段优先补齐 RDP 剪贴板、音频、磁盘、RD Gateway、动态分辨率和多屏，再完善 VNC、迁移 SPICE，最终达到 Qt-only 1.0。

详细文档：

- [路线图](docs/ROADMAP.md)
- [架构说明](docs/ARCHITECTURE.md)
- [安装与迁移](docs/INSTALL.md)
- [安全模型](docs/SECURITY.md)
- [发布策略](docs/RELEASES.md)
- [开发代办](docs/TODO.md)

## 上游与许可证

本仓库保留 Remmina 上游历史、版权信息和许可证。上游项目：<https://gitlab.com/Remmina/Remmina>。

项目遵循 **GNU GPL v2 或更高版本**，具体以 [COPYING](COPYING)、[LICENSE](LICENSE) 和 [LICENSE.OpenSSL](LICENSE.OpenSSL) 为准。
