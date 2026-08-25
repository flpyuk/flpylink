# Remmina Qt

**Remmina Qt** 是从 [Remmina](https://gitlab.com/Remmina/Remmina) 派生的 Qt 6 / KDE 前端项目。
目标是在尽量保持 Remmina 配置文件、凭据和使用习惯兼容的前提下，逐步把 GTK 界面和会话窗口迁移为原生 Qt 实现。

> 这是独立 fork，**不是 Remmina 官方发布版本**。

最新公开版本：**v0.16.0**；`main` 当前开发版：**0.18.0**。

目前已经原生完成：

- Qt 连接管理器、配置编辑器、设置、托盘和统一会话窗口；
- `remmina-qtctl`：直接按 Remmina profile 执行 SSH 命令、共享当前 GUI 终端和远程文件操作，密码不会出现在命令行参数中；
- SSH：QTermWidget + 系统 OpenSSH，并可让 AI/自动化工具读取和操作用户正在看的同一个 PTY；
- SFTP：KIO 文件管理、传输队列、SSHFS 外部拖放，同一服务器内复制/移动优先在服务器端完成；
- Remmina `group=` 分组与 `labels=` 标签；
- 复用原 Remmina Secret Service 保存的密码。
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

## 命令行自动化

`remmina-qtctl` 与 GUI 共用同一批 Remmina profile。密码仍由 Secret Service / askpass 边界管理：CLI 不接受 `--password` 之类的明文密码参数，自动化模式也不会在缺少密码时弹出输入框。

```bash
remmina-qtctl profile list
remmina-qtctl exec "我的服务器" -- uptime
remmina-qtctl session list
remmina-qtctl session view <会话ID>
remmina-qtctl session send <会话ID> -- 'systemctl status nginx'
remmina-qtctl session key <会话ID> Enter
remmina-qtctl pty "我的服务器"
remmina-qtctl sftp ls "我的服务器" /var/log
remmina-qtctl sftp cp "我的服务器" /srv/app/config.yml /srv/app/config.yml.bak
remmina-qtctl sftp mv "我的服务器" /srv/app/new.yml /srv/app/config.yml
remmina-qtctl sftp get "我的服务器" /var/log/example.log ./example.log
remmina-qtctl sftp put "我的服务器" ./config.yml /tmp/config.yml
```

如果用户已经打开 SSH 标签页，`session list/view/send/key` 会通过当前用户的 D-Bus 直接操作那个 QTermWidget/PTY，不会再开第二条 SSH：`view` 只返回当前屏幕、不包含上滚历史，`send`/`key` 的输入也会实时出现在用户眼前。没有可共享 GUI 会话时，可用 `pty`/`shell` 打开独立 PTY。

SSH/SFTP 命令会自动复用 profile 中的主机、端口、用户名、认证方式、私钥/证书、代理命令等设置。同服务器内 `cp`/`mv` 在远端执行；只有 `get`/`put` 明确经过本机传输。这样自动化工具只需要知道 profile 名称，不需要读取或复制真实凭据。

## 安装

CI/CD 现在以 **Debian 13 amd64** 为发行基线，并只使用 Debian 13 官方开发/运行库；主要桌面测试环境仍为 **KDE Plasma / Wayland**：

```bash
sudo apt install ./remmina-qt_0.16.0_amd64.deb
```

该包与 APT 的 `remmina` / `remmina-common` 冲突并会替换它们。用户目录中的 `.remmina` 配置和 Secret Service 密码不会因为软件包替换而被删除。

升级前请先阅读 [安装与迁移说明](docs/INSTALL.md)。
## 数据兼容

Remmina Qt 继续使用原版数据格式：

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
- SFTP 拖到 Dolphin 时通过只读 SSHFS 暴露本地 `file://`，避免二次认证；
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
