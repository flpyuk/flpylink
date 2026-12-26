# Connect an AI client to FlpyLink

[Documentation](https://github.com/flpyuk/flpylink/tree/main/docs) / MCP

[Setup](#connecting-an-ai-client) · [Open a connection](#open-a-saved-connection) · [SSH](#verify-an-ssh-session-on-the-desktop) · [File access](#approving-live-ftpsftp-transfers) · [Transfers](#flpylink-file-tabs) · [Tool index](#available-tools) · [Troubleshooting](#troubleshooting)

FlpyLink’s Model Context Protocol (MCP) server lets a trusted client open saved
connections, work in a shared SSH terminal and transfer files through an approved
FTP or SFTP tab. The desktop user can watch the session, take over terminal
input or revoke file access.

> [!IMPORTANT]
> Register only clients you trust to operate your remote systems. Keep passwords
> and private-key passphrases in the desktop wallet. Never put them in the MCP
> configuration, chat, tool arguments or terminal input.

## Connecting an AI client

1. Open **AI / MCP** in the connection manager sidebar or in **设置** (Settings).
2. Select **复制 JSON** (Copy JSON) and add the configuration to your client's
   local stdio servers. For separate fields, use **复制路径** (Copy path) for
   the command and enter `mcp` as its only argument.
3. Reconnect the client. Check that `tools/list` includes `tab_list`,
   `session_open` and `file_list`. Try `tab_list` to see the current desktop
   tabs without starting a connection.

Both Linux packages use this launcher. Install the GUI and helper together to
enable the copy buttons. Register FlpyLink in the client after copying.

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

For an uninstalled build, point `command` to the absolute path of `remmina-qt`
with `remmina-qt-mcp` beside it. Keep `["mcp"]` as the argument list. After
upgrades, quit FlpyLink from the tray, reopen it and reconnect your client.

`flpylink mcp` is the only supported AI entry point. The client starts a local
JSON-RPC process over stdio. It opens no HTTP, SSE or TCP listener. Desktop
tools use the same local account and D-Bus session as FlpyLink. A connection
request can start the desktop host in the background.

### Choose the right connection

| Goal | Start with | What happens |
| --- | --- | --- |
| Use an existing SSH terminal | `session_list` → `session_view` | Read the visible screen of the same terminal. |
| Browse or transfer files in an open tab | `tab_list` → `file_list` | Use the tab’s login, proxy and directory grants. |
| Open a saved profile | `profile_list` → `session_open` | Show a desktop tab. Matching FTP and SFTP tabs are reused. |
| Run a background shell | `ssh_pty_start` | Start a managed SSH terminal without taking focus. |
| Run an independent command or file operation | `ssh_exec` or `sftp_*` | Start a separate SSH or SCP process using a saved SSH/SFTP profile. |

Prefer an existing session. Independent tools cannot reuse a file tab’s login.
Never switch to them to bypass a denied grant. Reopen a tab after changing its
profile’s proxy settings.

## Find a saved profile

The examples below show the `params` object of a `tools/call` request.
Use the profile names and IDs returned by your client.

```json
{
  "name": "profile_list",
  "arguments": {"query": "prod east", "protocol": "SSH"}
}
```

With no filters, `profile_list` returns every saved name, group and protocol.
Each word in `query` must match part of one of those fields. Words can match
different fields. The `protocol` filter matches exactly, so `FTP` excludes
`SFTP`. Both filters ignore case and exclude hostnames, usernames and secrets.

Use `profile_show` with `profile` to inspect the authentication type.
Add `"details": true` only when you need the server, username and
`private_key_configured` flag.

## Open a saved connection

Check `tab_list` first and `session_list` for SSH. If a new connection is
authorized, pass the exact unique name or the absolute path of a `.remmina`
file discovered by FlpyLink. The saved profile determines the protocol.

```json
{
  "name": "session_open",
  "arguments": {"profile": "prod east"}
}
```

Read `structuredContent.state` before continuing.

| State | Next step |
| --- | --- |
| `starting` | Locate `tab_id` in `tab_list` and verify login. |
| `existing` | Check the selected file tab’s current grant. The tab keeps its ID, origin, grants and revocations. |
| `awaiting_confirmation` | Ask the user to review **AI 连接请求** in FlpyLink. Poll `session_open_status` every few seconds with the returned `request_id`. |

### When the desktop asks for confirmation

If the initial check cannot read a required saved password
(`credential_unavailable`) or the configured SFTP private key file
(`private_key_unavailable`), the desktop offers interactive login. Review the
profile name, protocol, server, group, labels, file path and access scope.
Choose **连接** (Connect) within two minutes or **拒绝** (Decline). Complete
any login prompts in FlpyLink.

```json
{
  "name": "session_open_status",
  "arguments": {"request_id": "<request ID>"}
}
```

This call only reads the decision. Stop polling when a `tab_id` or an error
arrives. Never retry a declined or expired request automatically. Only one
decision can be pending per desktop host. Repeated requests for that profile
share the same ID. The host keeps up to 16 completed results for five minutes.

### Verify login

A tab can open before authentication finishes. An automatically opened SSH
tab returns a result like this in both `structuredContent` and the text response.

<details>
<summary>Example SSH response before login completes</summary>

```json
{
  "ok": true,
  "protocol": "SSH",
  "session_id": "<session ID>",
  "tab_id": "<session ID>",
  "visibility": "visible",
  "source": "mcp",
  "managed": true,
  "reused": false,
  "state": "starting",
  "input_owner": "mcp"
}
```

</details>

| Protocol | How to continue |
| --- | --- |
| SSH | Only SSH returns `session_id` and `input_owner`. Read `session_view` using the returned ID. |
| FTP or SFTP | Wait for the first successful directory listing and check [file permissions](#flpylink-file-tabs). |
| RDP or VNC | The user operates the desktop. MCP has no screen, keyboard or mouse access to it. |

New tabs opened after local approval have `origin=gui` and `user_confirmed=true`
in `tab_list`. If login fails after the tab opens, inspect it locally and
update the profile as needed. Save the password in the profile editor for
password-protected VNC.

The host allows eight MCP-requested tabs across protocols, including locally
confirmed tabs and background SSH terminals. Reusing an existing file tab
uses no extra slot. Close unused SSH sessions with `session_close` when
authorized. Close other tabs in the GUI.

## Verify an SSH session on the desktop

1. Press **Ctrl+Shift+M** in the connection manager or choose **活动会话**
   (Activity Sessions) from the tray or session menu. Select **全部** (All)
   and clear the search box. **AI 创建** identifies the origin. **AI 活动**
   filters for current or recent activity and can hide idle terminals.
2. Match `id` in `session_list` to `tab_id` in `tab_list`. Check `running` and
   `visible`. A hidden terminal can still be running. Use **打开标签页** (Open
   tab) to reveal the same terminal without reconnecting.
3. Pass that ID as `session_id` to `session_view`. Check the visible screen
   before sending input. Leave the tab open for any agreed inspection.
   After **断开** (Disconnect), refresh both lists to confirm the ID is gone.
   Activity Sessions shows live work only.

### Input and ownership

Read the visible screen before typing. The same `session_id` works across
MCP clients until the tab or desktop host closes.

```json
{
  "name": "session_view",
  "arguments": {"session_id": "<session ID>"}
}
```

| `input_owner` | Meaning |
| --- | --- |
| `shared` | Local and MCP input are both available. This is the initial state for manual and locally confirmed terminals. |
| `mcp` | MCP controls input and local typing is disabled. Automatically opened SSH terminals start here. |
| `user` | **接管输入** (Take over) blocks MCP input and close requests. It leaves screen reads and running commands intact. |

Use `session_send` for literal text, then `session_key` with `"key": "Enter"`
to submit it. `session_send` adds no newline and accepts 1–65,536 UTF-8 bytes.
`session_key` also accepts keys such as `Tab`, `Escape` and `Ctrl+C`.
To change control in Activity Sessions, choose **共享输入** (Share input) or
**交给 AI** (Give control to AI).

Clients share input permissions. Disconnecting one leaves the terminal
running. Rediscover IDs after closing tabs or restarting FlpyLink.

MCP-requested SSH tabs start with the performance, process and forwarding
panels collapsed. Even after local confirmation, saved forwarding rules stay
stopped until the user starts them in the desktop panel.

### Background and headless sessions

`ssh_pty_start` accepts a saved SSH or SFTP profile. For MCP-origin terminals,
`ssh_pty_read` returns up to 128 KiB of retained output with a separate cursor
per client. Check `output_lost` for overflow. Native terminals use `exit_code=-1`
when the status is unknown. For GUI-origin terminals, `session_view` returns
only the visible screen. `ssh_pty_write` accepts 1–8,192 UTF-8 bytes and
requires an explicit newline to submit a command. Close with `ssh_pty_close`.

Without a graphical environment or desktop host, explicitly setting
`REMMINA_QT_HEADLESS_PTY=1` enables process-local PTYs. For
`source=mcp-headless`, use `ssh_pty_read`, `ssh_pty_write` and `ssh_pty_close`
in the same client. These sessions end with the MCP process and cannot attach
to the desktop. A graphical client that loses the desktop host reports an error.
`session_open` always requires the host. For a single headless command, use
`ssh_exec`.

## Approving live FTP/SFTP transfers

By default, approve one directory pair in one file tab.

1. Navigate to the desired remote folder. Choose **文件 → 允许 AI 传输文件…**
   (File → Allow AI file transfers).
2. Choose the local folder, verify both paths and select **允许传输** (Allow
   transfers). To approve all remote directories, check **授权整个远端根目录 /**
   even while the listing loads. Entering `/` for the local path grants the
   local root.
3. Review the toolbar label. **AI 传输已授权** indicates a directory pair,
   **AI 远端根目录已授权** includes the remote root and **AI 全局授权** indicates
   an automatic grant. In **文件**, choose the label ending in **查看或更改…**
   to review or change the paths.

To stop AI jobs and clear the grant, choose **文件 → 撤销 AI 文件传输权限**,
select **撤销文件授权** in Activity Sessions, or close the tab. Navigating to
another folder leaves the approved roots unchanged.

> [!WARNING]
> **设置 → AI / MCP → 全局授权 AI 读写根目录 /** grants every connected MCP client
> access to both roots (`/`) on current and future FTP/SFTP tabs after saving.
> Each client can read and write files accessible to your local and remote
> accounts, including hidden files. The setting persists across restarts.
> Login and the first directory listing must still succeed.

Turning off global access clears automatic grants and cancels their jobs.
A tab revoked individually stays off until manually authorized, reopened or
global access is enabled again.

## FlpyLink file tabs

Use `tab_list` to find the correct `tab_id` in desktop window and tab order.
The `file_*` tools use the tab’s authenticated Qt/KIO transport, including the
FTP control-channel listing fallback. KIO can reuse or open worker connections
as needed. No remote shell or desktop automation is required.

| Field in `tab_list` | What to check |
| --- | --- |
| `file_session_ready` | When present, wait for `true`. MCP and locally confirmed tabs include this field. Manually opened tabs omit it. |
| `file_agent_allowed` | Required for every file operation, including listing and metadata. |
| `file_agent_local_allowed` | Also required for uploads and downloads. |
| `file_agent_global` | Identifies an automatic grant. |
| `file_agent_remote_root` | Use **relative** `remote_path` values under this directory. Use `.` for the root where permitted. |
| `file_agent_local_root` | Use an **absolute** `local_path` inside this directory. |

For a configured SFTP key, a desktop SSH login can unlock that key in
FlpyLink’s private agent. The file tab checks for a match first. After a
restart, the SSH-only wallet entry may lack a key binding. To enable unattended
SFTP, open the file tab manually and choose to remember the passphrase when
prompted. Independent `sftp_*` operations use their own SSH or SCP process.

### List and inspect files

```json
{
  "name": "file_list",
  "arguments": {"tab_id": "<tab ID>", "remote_path": ".", "page_size": 100}
}
```

Poll `file_status` with the same `tab_id` and returned `job_id` while the job
is running. Use `file_stat` with a known `remote_path` for metadata.
`file_list` defaults to the approved root and 250 entries per page.

- While `has_more` is true, call `file_list_page` with both IDs and set
  `offset` to the previous `next_offset`. Each page reads the same in-memory
  snapshot immediately. Start a new listing to see changes or recover from
  `listing_expired`.
- `total_entries` counts entries observed. `truncated` indicates more pages
  or omitted entries. If `omitted_entries` is positive, the last page still
  leaves gaps. Never infer absence from an incomplete listing.

### Transfer one file

Use `file_upload` or `file_download` with both paths. For `file_mkdir`, pass
the new relative directory name under an existing parent. Set `"preview": true`
first and check the destination and any existing file. Apply by repeating the
call without `preview`. Only use `"overwrite": true` for explicitly authorized
file replacements.

### Deploy a directory with one batch job

This preview maps the **contents** of `dist` into `public` under the approved
remote directory. Omit `remote_path` or use `.` to target the root.

```json
{
  "name": "file_upload_tree",
  "arguments": {
    "tab_id": "<tab ID>",
    "local_path": "/home/me/project/dist",
    "remote_path": "public",
    "preview": true
  }
}
```

FlpyLink scans the local tree, compares each existing target directory at
most once, creates missing directories when applying and transfers up to four
files concurrently. A batch includes hidden files and empty folders. Extra
destination files remain untouched.

### Download a directory with one batch job

```json
{
  "name": "file_download_tree",
  "arguments": {
    "tab_id": "<tab ID>",
    "remote_path": "public",
    "local_path": "/home/me/downloads/public-backup",
    "preview": true
  }
}
```

The batch reads the remote directory directly, including hidden entries and
empty folders. No manual pagination is needed. It creates missing folders and
stages each file privately beside its target. The file appears at its destination
once complete. Temporary files are cleaned up on completion, failure or cancellation.

### Review, apply and monitor

Preview and execution each return a separate `job_id`. Poll every few seconds
with the original tab and the current job ID. Use `file_cancel` with the same
two IDs to stop that job.

```json
{
  "name": "file_status",
  "arguments": {"tab_id": "<tab ID>", "job_id": "<job ID>"}
}
```

1. **Review the preview.** Check `local_path`, `resolved_remote_path`,
   `files_skipped_existing` and `errors_total` for tree jobs. A preview writes
   nothing and cannot lock a changing destination.
2. **Apply the batch.** Repeat the call without `preview`, keeping the original
   relative `remote_path`. Existing regular files stay unchanged unless you
   explicitly authorize `"overwrite": true`. Neither direction deletes extras.
3. **Check the result.** Poll until `completed`, `partial`, `failed`, `timed_out`
   or `cancelled`. Review transferred files, directories, bytes, listing counts
   and error samples. `partial` can include skipped existing files. Stopping a
   job leaves completed writes in place.

The file pane shows the latest batch separately from the manual queue. Its
progress card tracks the phase, preview status, writes, in-flight files,
skips and errors from in-memory counters. **Stop** cancels that batch while
keeping the grant. Changing or revoking the scope clears the card.

## Available tools

The `initialize` result includes workflow guidance in `instructions`.
`tools/list` supplies each tool’s current input schema and read/write annotations.
The client can discover these at runtime without additional files or helper commands.

| Task | Tools |
| --- | --- |
| Find saved profiles | `profile_list`, `profile_show` |
| Discover tabs and manage connection requests | `tab_list`, `session_open`, `session_open_status` |
| Operate an SSH terminal | `session_list`, `session_view`, `session_send`, `session_key`, `session_close` |
| Manage a background SSH shell | `ssh_pty_start`, `ssh_pty_read`, `ssh_pty_write`, `ssh_pty_close` |
| Read an approved file tab | `file_list`, `file_list_page`, `file_stat` |
| Write or transfer in a file tab | `file_mkdir`, `file_upload`, `file_download`, `file_upload_tree`, `file_download_tree` |
| Monitor or cancel a file job | `file_status`, `file_cancel` |
| Run one independent command or inspect active tasks | `ssh_exec`, `activity_list` |
| Inspect remote files through SSH | `sftp_ls`, `sftp_stat`, `sftp_cat` |
| Change remote files through SSH | `sftp_mkdir`, `sftp_rm`, `sftp_cp`, `sftp_mv` |
| Transfer one file through SCP | `sftp_get`, `sftp_put` |

### Independent SSH and SCP calls

These synchronous calls use a saved SSH/SFTP `profile` and its proxy.
They require noninteractive authentication. If a required saved password is
missing, use `session_open` for desktop login and continue in the approved tab.
Approving the tab never replays the original command. The desktop tracks active
tasks in `activity_list` by ID, profile and kind without command text or credentials.

| Call | Arguments and effect |
| --- | --- |
| `ssh_exec` | Run one remote shell `command`. Check its output, timeout and exit code. |
| `sftp_ls`, `sftp_stat`, `sftp_cat` | List, inspect or read a remote `path`. Only `sftp_ls` defaults to `.`. |
| `sftp_mkdir`, `sftp_rm` | Create a remote directory and its parents or remove a single file at `path`. |
| `sftp_cp`, `sftp_mv` | Both `source` and `destination` are remote. The server runs `cp -a` or `mv` without relaying data through the client. |
| `sftp_get` | Download a remote `source` to a **local** `destination`. |
| `sftp_put` | Upload a **local** `source` to a remote `destination`. |

The `sftp_*` tools quote paths for remote shell commands or invoke system SCP.
They require no SSHFS mount. Check destinations before replacing files.

## Security and limits

Only perform authorized actions. Commands, terminal input and transfers can
change real systems. Screen contents, remote files and command output can
contain sensitive data. Ask before accessing sensitive content or making
destructive changes.

Saved credentials stay in KWallet or Secret Service. The private askpass
helper (`flpylink-askpass` on Arch, `remmina-qt-askpass` in Debian and source
builds) supplies them locally. Unattended requests cannot ask for passwords.
Only a local decision in the pending connection dialog can start interactive login.

File tabs reject absolute remote paths, URLs, parent traversal and symlinks
along the requested paths. Local grants use canonical directories. Tree jobs
reject links, incompatible target types and non-regular files. Use a jailed
server account for server-enforced boundaries during concurrent changes.

| Resource | Limit |
| --- | --- |
| Independent SSH / SCP | `timeout_ms` from 1,000 to 120,000, default 30,000. Output capped at 256 KiB. |
| Desktop sessions | Eight MCP-requested tabs per host across all protocols. MCP-origin terminals retain up to 128 KiB of output. |
| File jobs | Four active jobs per tab, 120 seconds each. One tree job takes all four slots for up to 30 minutes. |
| Directory transfer | Up to 30,000 source entries and 512 GiB of source data per job. |
| Directory listings | `page_size` from 1 to 250. Up to four multi-page snapshots per tab, subject to eviction and revocation. |
| Listing snapshot | Up to 8,192 rows and 2 MiB of metadata. Names over 400 UTF-16 units are omitted. |

## Troubleshooting

Read `isError` and, when available, `structuredContent.reason_code`. A
`desktop_unavailable` result from `tab_list` can accompany an empty tab list.
Check desktop connectivity before changing file access.

| Code | What to check |
| --- | --- |
| `desktop_unavailable`, `desktop_bus_unavailable` | Run both clients as the same desktop user. Check the user D-Bus session. |
| `session_open_unavailable`, `file_tab_api_unavailable`, `file_tab_operation_unavailable` | Check `tools/list`, update the GUI and MCP helper together, then restart both. |
| `desktop_unreachable`, `session_open_failed` | Check `tab_list` before retrying. A tab may have opened before the reply timed out. |
| `invalid_profile`, `profile_not_found`, `ambiguous_profile` | Match the exact name from `profile_list`. Use the saved file's absolute path to distinguish duplicates. |
| `invalid_endpoint`, `ssh_unavailable` | Check the server, port, proxy and local SSH executable. |
| `credential_helper_unavailable`, `credential_unavailable` | Repair the helper or check the wallet and profile. Look for `awaiting_confirmation` on desktop requests. |
| `confirmation_busy` | Finish the other pending decision in FlpyLink. |
| `connection_declined`, `confirmation_expired` | Stop. Do not retry automatically. |
| `profile_changed` | Review the updated profile and file permissions before requesting a connection. |
| `invalid_request_id`, `request_not_found` | Check the original ID and `tab_list`. The host may have restarted or dropped an old result. |
| `unsupported_protocol`, `unsupported_tunnel`, `unsupported_gateway` | Check native support. SPICE, Remmina SSH tunnels and RD Gateway are unsupported. Required routes cannot be bypassed. |
| `session_limit` | Reuse an existing session or close unused tabs with authorization. |
| `tab_not_found`, `not_file_tab` | Select a current FTP or SFTP tab from `tab_list`. |
| `file_session_not_ready` | Wait for login and the first listing. Inspect the tab for an error if it persists. |
| `file_access_off`, `local_access_off` | Check the selected tab’s grant. Ask the user to confirm the intended directories once. |
| `invalid_remote_path`, `invalid_local_path` | Check syntax and roots before requesting any change to permissions. |
| `listing_expired`, `invalid_offset` | Restart the listing if expired. Use the previous page’s `next_offset` for a continuation. |

Linux can recover a missing bus address on the same user’s desktop and locate
a single unambiguous Wayland display. FlpyLink respects explicit settings,
isolated home or runtime directories and headless mode. If discovery fails,
reconnect your client from the desktop session.

### Correct a rejected call

FlpyLink validates calls against `tools/list` before dispatch. A misspelled
`preview` prevents the transfer from starting. Refresh the tool list for
`unknown_tool`, compare argument names for `unexpected_argument` and check
the named field for `invalid_preview` or `invalid_timeout_ms`. Validation
messages omit submitted values. Use JSON booleans for `preview` and `overwrite`.

## Development tests

From the repository root, with a configured Qt build, run the focused suite.

```sh
cmake --build build-qt
ctest --test-dir build-qt --output-on-failure -R 'mcp|ssh-agent-shared-session'
```

The tests use fake SSH/SCP programs for authentication failures, timeouts,
output limits, path quoting and PTY lifecycle. An isolated D-Bus and offscreen Qt
test verifies that separate MCP processes can operate the same GUI terminal.
Real network endpoints require separate integration tests.
