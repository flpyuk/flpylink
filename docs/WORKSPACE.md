# Desktop workspace

[Documentation](README.md) / Desktop workspace · [简体中文](WORKSPACE.zh-CN.md)

[Connections](#saved-connections) · [SSH panels](#ssh-panels) · [Port forwarding](#port-forwarding) · [Files](#files-and-drafts) · [Desktops](#remote-desktops) · [Shortcuts](#keyboard-shortcuts)

## Saved connections

Launch `flpylink` after [installing the Linux package](INSTALL.md). Choose **新建连接** (New connection), select a protocol, enter the server and save. For a new SSH or SFTP profile, **粘贴地址** can fill fields from a literal address such as `dev@demo.invalid:2222`. Review the fields before connecting.

![Connection manager with sample SSH, RDP and SFTP profiles grouped by project](assets/connections.png)

Press **Ctrl+K** and combine search terms with a protocol, group or tag. **Down** or **Enter** selects the first result and **Up** selects the last. In the results list, press **Enter** to connect. **Ctrl+Shift+P** pins the selected profile to favorites. Favorites are local to the profile path.

### Connection routes

On Linux, edit the profile’s **代理服务器** setting and reopen the connection. The default keeps the current route. Direct bypasses the system proxy. SOCKS5 and HTTP CONNECT accept a host and port such as `127.0.0.1:7897` without proxy credentials.

For SFTP with an explicit route, use the actual hostname and verify the host key in `~/.ssh/known_hosts` beforehand. Explicit routes bypass SSH configuration aliases. FTP uses the same route for control and passive data connections. A proxy does not encrypt plain FTP.

## SSH panels

Use the toolbar to open **性能** (Performance), **进程** (Processes) and **端口转发** (Port forwarding) independently. Drag a divider to resize a panel. To return to the terminal, press **Ctrl+Shift+P** in the session window and search for **收起所有面板**.

![SSH terminal with performance graphs and a searchable process list, using sample data](assets/ssh-workspace.png)

- **Performance** shows Linux CPU usage, load averages, memory, root filesystem usage, network rates and uptime. CPU and network rates appear after two samples.
- **Processes** lists up to 2,048 rows. Search by name, user or PID. Review the process name and PID before confirming a termination. A forced stop sends SIGKILL and can lose unsaved work.
- **Sampling** runs about every three seconds over the open SSH connection. Hiding a panel or switching tabs pauses the corresponding updates. The remote Linux host needs `/proc`, `awk` and `df`. Processes also require `ps` from procps and `getconf`.

Manual connections restore the saved panel selection. SSH tabs requested through MCP start with the panels collapsed.

## Port forwarding

Suppose PostgreSQL listens on the SSH server’s loopback interface at port `5432`. To connect from a database client on your laptop, sign in over SSH and choose **端口转发 → 新建**.

| Field | Value | Meaning |
| --- | --- | --- |
| 类型 | 本地转发 | Listen on the laptop. |
| 监听 IP / 监听端口 | `127.0.0.1` / `15432` | Address for the database client. |
| 目标主机 / 目标端口 | `127.0.0.1` / `5432` | Database address as seen by the SSH server. |

Choose **保存**, select the rule and click **启动**. Point the database client at `127.0.0.1:15432`. If the rule is running but the connection fails, check whether the SSH server can reach the destination.

For **远程转发** (Remote), the server listens and the laptop connects to the destination. For **动态代理 · SOCKS**, configure your local application to use the listener as its SOCKS proxy. The SSH server controls which requests it permits.

> [!NOTE]
> A non-loopback listener can expose the service to other machines. Collapsing the panel leaves rules running. Choose **停止** or disconnect SSH to release the port. Only manual SSH connections can start saved rules automatically.

## Files and drafts

Choose **同屏** to open SFTP beside the terminal. **Ctrl+Shift+L** switches between side-by-side and stacked views. **Ctrl+Shift+S** switches between the terminal and files. If SSH already unlocked the configured key, SFTP can [reuse it](SECURITY.md#sftp). Opening SFTP first after restarting FlpyLink may require one unlock.

1. Select a text file and press **F4**. Edit the local draft.
2. Press **Ctrl+Shift+D** to compare against the last synchronized snapshot. Use **F7** and **Shift+F7** to move between changes.
3. Review any newer server copy before confirming upload. A local comparison alone does not fetch the server file.

![Side-by-side comparison of a JSON draft and its last synchronized snapshot](assets/draft-comparison.png)

For directory merges, server-side copy and interrupted downloads, see [File transfers](SFTP_TRANSFERS.md). If an FTP data connection stalls after login, a saved login may still allow browsing on servers with Unix-style `STAT -la`. Refresh retries normal listing. Transfers require a working data connection.

## Remote desktops

Use a direct RDP or VNC profile for graphical access. Both support display, keyboard, mouse and saved passwords. Check the identity shown in certificate prompts before accepting. RD Gateway, SPICE and advanced RDP channels remain on the [roadmap](ROADMAP.md).

An MCP client can request a desktop tab. Only the desktop user operates it. For SSH input ownership and file grants, see [MCP access](MCP.md).

## Keyboard shortcuts

| Where | Keys | Action |
| --- | --- | --- |
| Manager | **Ctrl+K** | Search saved profiles |
| Manager | **Ctrl+Shift+P** | Toggle a favorite |
| Manager | **Ctrl+Shift+M** | Open Activity Sessions |
| Session window | **Ctrl+Shift+P** | Find tabs, actions or copy-only command snippets |
| Quick switcher | **Ctrl+Tab** / **Ctrl+Shift+Tab** | Change category |
| SSH | **Ctrl+Shift+0** | Reset zoom to the chosen terminal size |
| File browser | **Ctrl+L** | Edit the full address |
| File browser | **Ctrl+D** / **Ctrl+Shift+B** | Mark a folder or jump to a mark or parent directory |

Choose **视图 → 终端外观** in an SSH tab to preview fonts, colors and cursor blinking. Apply the result to this terminal or make it the default for new terminals. Closing a file tab clears its folder marks.
