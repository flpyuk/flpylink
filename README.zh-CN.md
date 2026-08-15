# Remmina Qt

**Remmina Qt** 是从 [Remmina](https://gitlab.com/Remmina/Remmina) 派生的 Qt 6 / KDE 前端项目。
目标是在尽量保持 Remmina 配置文件、凭据和使用习惯兼容的前提下，逐步把 GTK 界面和会话窗口迁移为原生 Qt 实现。

> 这是独立 fork，**不是 Remmina 官方发布版本**。

当前版本：**v0.16.0**。

目前已经原生完成：

- Qt 连接管理器、配置编辑器、设置、托盘和统一会话窗口；
- SSH：QTermWidget + 系统 OpenSSH；
- SFTP：KIO 文件管理、传输队列、SSHFS 外部拖放；
- Remmina `group=` 分组与 `labels=` 标签；
- 复用原 Remmina Secret Service 保存的密码。
## 协议状态

| 协议 | 当前状态 |
|---|---|
| SSH | ✅ Qt 原生 |
| SFTP | ✅ Qt 原生 |
| RDP | 🛠 下一阶段，计划使用 FreeRDP 3 原生实现 |
| VNC | 🛠 计划中 |
| SPICE | 🛠 计划中 |
| X2Go / WWW / EXEC | ⏳ 尚未迁移 |

首个 `.deb` **不会捆绑旧 GTK Remmina 后端**。因此安装该包后，RDP/VNC/SPICE 在原生页面完成之前暂时不可用。

## 安装

首个二进制包面向 **Debian Sid amd64**，主要测试环境为 **KDE Plasma / Wayland**：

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
- SSH 标签页、复制粘贴、搜索、重连和 SFTP 入口；
- SFTP 前进/后退/Home、侧键、上传下载、重命名、删除和右键菜单；
- 文件传输队列显示大小、已传输、速度、ETA、进度和状态，并支持暂停/继续/终止；
- SFTP 拖到 Dolphin 时通过只读 SSHFS 暴露本地 `file://`，避免二次认证；
- 编辑 profile 时保留未知 Remmina 字段并在修改前创建 `.bak`。
## 开发与路线图

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

接下来最高优先级是把 **RDP 作为原生 `RdpSessionPage` 接入统一 `SessionWindow`**，随后补齐 RDP 高级能力，再迁移 VNC、SPICE，最终达到不依赖 GTK 后端的 1.0。

详细文档：

- [路线图](docs/ROADMAP.md)
- [架构说明](docs/ARCHITECTURE.md)
- [安装与迁移](docs/INSTALL.md)
- [安全模型](docs/SECURITY.md)
- [发布策略](docs/RELEASES.md)

## 上游与许可证

本仓库保留 Remmina 上游历史、版权信息和许可证。上游项目：<https://gitlab.com/Remmina/Remmina>。

项目遵循 **GNU GPL v2 或更高版本**，具体以 [COPYING](COPYING)、[LICENSE](LICENSE) 和 [LICENSE.OpenSSL](LICENSE.OpenSSL) 为准。
