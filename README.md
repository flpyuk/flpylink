# FlpyLink

<img src="qt/branding/flpylink.svg" width="76" height="76" alt="FlpyLink logo" />

[![Release](https://img.shields.io/github/v/release/flpyuk/flpylink?display_name=tag)](https://github.com/flpyuk/flpylink/releases)
[![FlpyLink Linux CI/CD](https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml/badge.svg)](https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml)
[![License](https://img.shields.io/badge/license-GPL--2.0%2B-blue)](COPYING)

**FlpyLink** is a Qt 6 / KDE remote desktop and SSH client for Linux. It brings terminals, remote files, host metrics and port forwarding into one tabbed window. You can also give a trusted AI client access to live sessions through MCP.

[中文说明](README.zh-CN.md) · [Download v0.22.0](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0) · [Release notes](docs/releases/v0.22.0.md) · [Installation and migration](docs/INSTALL.md)

FlpyLink is an independent fork of [Remmina](https://gitlab.com/Remmina/Remmina). It reuses existing profiles and desktop keyring entries. Run `flpylink` for the desktop app and `flpylink mcp` for the local MCP server.

## What’s new in 0.22.0

### SSH workspace

In an SSH tab, use the toolbar to toggle each panel independently. Drag the dividers to resize panels. Manual connections restore the previous panel selection for that saved profile. To focus on the terminal, press **Ctrl+Shift+P** and choose **收起所有面板** (Collapse all panels).

| Panel | How to use it |
| --- | --- |
| **性能** (Performance) | Track CPU, load, memory, root filesystem usage, network rates and uptime on Linux. CPU and network rates appear after the second sample. |
| **进程** (Processes) | Search up to 2,048 processes by name, user or PID. Check the process name and PID before confirming termination or a forced stop. |
| **端口转发** (Port forwarding) | Choose **新建** (New), select local, remote or dynamic SOCKS forwarding, then save the rule and click **启动** (Start). The default listen address is `127.0.0.1`. |
| **同屏** (Split view) | Open SFTP alongside the terminal. Switch between stacked and side-by-side layouts with **Ctrl+Shift+L**. The transfer queue collapses separately. |

Performance and process panels sample about every three seconds over the existing SSH connection. Hiding either panel pauses its sampling. Forwarding continues while the panel is closed until you stop the rule or disconnect. Only manual SSH connections can auto-start saved forwarding rules. See [SSH workspace details](docs/ARCHITECTURE.md#ssh-workspace) for remote Linux requirements.

After SSH login, SFTP checks whether FlpyLink’s private SSH agent can use the configured key. A match avoids a second passphrase prompt. SFTP still verifies the remote host. If you saved the passphrase only for the SSH terminal and open SFTP first after a restart, you may need to unlock the key once.

### Find and open connections

- In the connection manager, press **Ctrl+K** and combine space-separated search terms with an exact protocol filter, group or tag. **Down** or **Enter** selects the first result and **Up** selects the last. Press **Enter** in the list to connect.
- In the session window, press **Ctrl+Shift+P** to search tabs, actions and SSH snippets. **Ctrl+Tab** and **Ctrl+Shift+Tab** switch categories. Selecting a snippet copies it to the clipboard.
- The sidebar’s **AI / MCP** page lets you copy your installed client’s configuration and review file permissions. An agent can now open saved SSH, SFTP, FTP, RDP and VNC profiles with [`session_open`](docs/MCP.md#open-a-saved-connection).

## Install or upgrade

Download the [0.22.0 package](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0) for your system and run the matching command from the download directory. Read [Installation and migration](docs/INSTALL.md) before replacing Remmina. The packages conflict with upstream Remmina and replace the old `remmina-qt` package.

```bash
# Debian 13 amd64
sudo apt install ./flpylink_0.22.0_amd64.deb

# Arch Linux / CachyOS x86_64
sudo pacman -U ./flpylink-0.22.0-1-x86_64.pkg.tar.zst
```

Finish transfers and save edits before quitting FlpyLink from the tray. Reopen it after upgrading and reconnect your MCP client to load the updated tools. Use `flpylink --version` to check the installation.

## Native sessions

| Protocol | Support |
| --- | --- |
| SSH | QTermWidget and OpenSSH with search, reconnect, split view, host monitoring and forwarding |
| SFTP | KDE KIO file browser, cached editing and transfers without SSHFS |
| FTP | Directory browsing, editing and transfers in the same file browser |
| RDP | Direct FreeRDP 3 connections, display, keyboard, mouse, saved passwords and certificate prompts |
| VNC | LibVNCClient display, keyboard, mouse and saved passwords |

The Qt package ships without the GTK client. SPICE, X2Go, WWW, EXEC and advanced RDP channels remain outside the current feature set. See the [roadmap](docs/ROADMAP.md).

### Working with files

- Press **Ctrl+Shift+S** in SSH to open remote files. Mark a folder with **Ctrl+D** and return to it with **Ctrl+Shift+B**.
- Press **F4** to edit a text file. **Ctrl+Shift+D** compares the draft with the last synchronized snapshot. Use **F7** or **Shift+F7** to move between changes. If the server copy changed, review it before confirming an upload.
- Choose **Upload → Preview and upload folder contents** in FTP/SFTP to merge a site into the current directory. Review excludes hidden entries and keeps existing files by default. Manual uploads require no AI grant.
- SFTP moves use server-side rename on the same endpoint. Copies first try remote `cp -a`. FlpyLink asks before using a fallback that may relay data through your computer.
- If an FTP data connection stalls after login, FlpyLink can use a saved login to browse servers supporting Unix-style `STAT -la`. Refresh retries the normal listing. Transfers still require a working data connection.

### Per-profile proxies on Linux

Edit an SSH, SFTP, FTP, RDP or VNC profile and choose a proxy in the basic settings. Default preserves the existing connection behavior. Direct bypasses the system proxy. SOCKS5 and HTTP CONNECT accept a `host:port` endpoint without proxy authentication. Reopen the session to apply changes.

FTP uses the same route for control and passive data connections. For direct or proxied SFTP, use the actual hostname and verify the host key in `~/.ssh/known_hosts` first. These explicit modes skip SSH configuration aliases.

## AI integration via MCP

Open **AI / MCP → 复制 JSON** (Copy JSON) and register the configuration in a trusted MCP client. For separate fields, use `/usr/bin/flpylink` as the command and `["mcp"]` as the arguments. The server runs over local stdio. GUI sessions use the same desktop user and D-Bus session.

1. Check `tab_list` and `session_list` for sessions to reuse. To find a saved profile, call `profile_list` with optional filters such as `{"query":"prod east","protocol":"SSH"}`.
2. Call `session_open` with the exact profile name. If a required saved password or SFTP key file is unavailable, the desktop shows the profile file, group, labels and access scope. You have two minutes to connect or decline locally. The agent can check `session_open_status`. Complete any login prompts in FlpyLink.
3. Check login separately. For FTP/SFTP, wait for `file_session_ready` and check the tab’s grant before using `file_*`. Independent `sftp_*` tools open new SSH or SCP connections. RDP and VNC input stays with the user.

By default, file access requires a grant for each tab. The optional global setting grants local and remote `/` to all current and future FTP/SFTP tabs. Press **Ctrl+Shift+M** in the manager to review live sessions, take over SSH input or revoke a tab’s file grant. The AI activity filter shows current or recent activity. Choose **全部** (All) to find idle sessions. See [MCP integration](docs/MCP.md) for permissions and examples.

## Data compatibility

FlpyLink reuses `~/.local/share/remmina/*.remmina` profiles, `group=` and `labels=` metadata, `~/.config/remmina/remmina.pref` preferences and the `org.remmina.Password` Secret Service schema. The profile editor preserves unknown fields and makes a backup before editing. Profile duplication copies saved credentials inside Secret Service. See the [security model](docs/SECURITY.md).

## Build from source

The bootstrap scripts use repository-private dependency directories. KDE Plasma on Wayland is the primary desktop test environment.

```bash
git clone https://github.com/flpyuk/flpylink.git
cd flpylink
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
./dev/run-qt.sh
```

See [Architecture](docs/ARCHITECTURE.md), [Release policy](docs/RELEASES.md), [Development tasks](docs/TODO.md) and [Contributing](CONTRIBUTING.md).

## Upstream and license

FlpyLink retains Remmina’s history, copyright notices and [author credits](AUTHORS). It is distributed under **GNU GPL v2 or later**, subject to the notices and exceptions in [COPYING](COPYING), [LICENSE](LICENSE) and [LICENSE.OpenSSL](LICENSE.OpenSSL).
