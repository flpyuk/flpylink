# FlpyLink — MCP integration

FlpyLink is an independent Qt-based fork of Remmina (`flpyuk/flpylink`), **not the GTK upstream application**. Its sole supported AI integration is the local `flpylink mcp` subcommand.

## Approving live FTP/SFTP transfers

By default each tab needs a grant. To grant both roots automatically, open **Settings → AI / MCP**, enable **全局授权 AI 读写根目录 /**, and save. This applies to existing and future FTP/SFTP tabs across restarts. Every connected MCP client can then read and write files accessible to your local and remote accounts, including hidden files. Turning the option off cancels jobs using automatic grants and clears those grants. Revoking a single tab keeps it off until manually authorized, reopened or global access is switched on again.

Global access covers directories in FTP/SFTP tabs. The desktop still needs to reach the server and log in. With global access on, use [`session_open`](#open-a-saved-connection) and the tab's `file_*` tools. Independent `sftp_*` tools start separate SSH or SCP connections and cannot reuse a tab's login.

For a narrower grant, open the target remote folder in its FlpyLink tab. Choose **File → Allow AI file transfers…** (文件 → 允许 AI 传输文件…), enter or choose a specific local folder and select **Allow transfers**. To select the remote root explicitly, check **授权整个远端根目录 /** even if the listing is still loading. You can also enter `/` as the local directory. The one confirmation applies to both shown directories for this tab. Files are not overwritten by default.

To review or change the grant, open **File** (文件) and choose the item ending in **Review or change…** (查看或更改…). The toolbar and **Activity Sessions** show the effective scope for each tab. For example, **AI 传输已授权** indicates a directory pair, **AI 远端根目录已授权** includes the remote root, and **AI 全局授权** indicates an automatic grant. To revoke access, choose **File → Revoke AI file transfer access** (文件 → 撤销 AI 文件传输权限) or close the tab.

## Connecting an AI client

FlpyLink's MCP server runs over **local stdio JSON-RPC**. It does not open a TCP/HTTP/SSE endpoint. For a compatible MCP client, register a stdio server with the **actual installed executable path**. An Arch-style package installs:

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

Open **AI / MCP** in the connection manager sidebar or in **设置**. Choose **复制 JSON** for the full configuration. For clients with separate fields, use **复制路径** for the command and enter `mcp` as its sole argument. Both buttons require an executable GUI/helper pair in the current installation. Copying neither starts the client nor registers FlpyLink.

The subcommand starts the existing headless MCP helper without launching the GUI. For an uninstalled source build, use the absolute path to the built `remmina-qt` and the same `["mcp"]` args, with `remmina-qt-mcp` built beside it.

The MCP subprocess must run as the **same local desktop user** as FlpyLink. Desktop SSH sessions share a single Session Manager on the user's D-Bus session. If the GUI is not running, the bridge can start the desktop host in the background. GUI and MCP binaries must be upgraded together. Noninteractive profile-based SSH operations still work headlessly. Registration with AI clients is always explicit.

On Linux, if the client omits the session bus address, FlpyLink can recover the same user's local bus and an unambiguous Wayland display. It respects explicit bus and display settings, isolated home or runtime directories and headless mode. If the client cannot access the user bus, reconnect it from the desktop session.

On connection, `initialize.instructions` identifies FlpyLink and describes workflow and security requirements; `tools/list` publishes every tool with argument schema, guidance and read/write annotations. Agents do not need to find local documentation or invoke any other helper CLI.

SSH, PTY and SCP operations use the saved profile's proxy selection. Live file operations use the open tab's route. Reopen the tab after changing the proxy.

## Available tools

| Tools | Behavior |
| --- | --- |
| `profile_list`, `profile_show` | Filter saved profiles by name, group and protocol. Inspect one profile with optional host and user details. |
| `tab_list`, `file_list`, `file_list_page`, `file_stat` | Discover live tabs and their grants. Browse an approved FTP/SFTP folder or inspect one path. |
| `file_mkdir`, `file_upload`, `file_download`, `file_upload_tree`, `file_download_tree` | Preview or apply changes in the selected tab’s approved directories. |
| `file_status`, `file_cancel` | Check or cancel a file job using its original tab and job IDs. |
| `session_list`, `session_view` | Discover all managed SSH sessions (GUI and MCP), including source, state, visibility and input owner; read their visible screen |
| [`session_open`](#open-a-saved-connection), `session_open_status` | Open a saved SSH, FTP, SFTP, RDP or VNC profile. Read the result if FlpyLink asks the user to confirm. |
| `session_send`, `session_key` | Enter literal text or keys into the shared terminal; text does not implicitly press Enter; rejected during human takeover |
| `ssh_exec` | Start a **new** SSH connection for one remote command, returning capped output and exit status |
| `ssh_pty_start`, `ssh_pty_read`, `ssh_pty_write`, `ssh_pty_close` | Create/manage a shared desktop SSH terminal in the background; read retained MCP-origin output with a per-client cursor |
| `session_close`, `activity_list` | Close a managed SSH session unless the human owns input. List current noninteractive tasks. |
| `sftp_ls`, `sftp_stat`, `sftp_cat` | Query a remote directory/file via OpenSSH and remote shell utilities (no SSHFS) |
| `sftp_mkdir`, `sftp_rm`, `sftp_cp`, `sftp_mv` | Create/delete/copy/move **on the remote host**, with quoted paths |
| `sftp_get`, `sftp_put` | Explicit SCP download/upload between remote and **local filesystem** |

Use `session_list` to discover and reuse a session before opening another. The desktop host owns all interactive SSH processes, so the same session ID works across MCP clients and remains valid after an MCP client disconnects. IDs end with their tabs or the host process. Close unused AI sessions explicitly.

In the GUI, choose **活动会话 / Activity Sessions** (Ctrl+Shift+M in the connection manager, or the tray/session menu). The list shows origin, visibility, process state and input control. The list can be filtered by AI activity, background state and file grants. Revoking a grant here affects only the selected file tab and stops its pending AI file jobs. Open Terminal reveals the exact same live terminal; it does not reconnect. Human takeover blocks MCP text, keys and close calls. AI ownership disables local terminal input. GUI-origin sessions initially use shared input for compatibility; MCP-origin sessions initially use AI input. Concurrent AI clients are not individually leased. Native process state does not establish that authentication succeeded.

A graphical client fails closed if it cannot reach the desktop host; it never silently creates a separate PTY. For truly headless use only, explicitly set `REMMINA_QT_HEADLESS_PTY=1` to retain legacy process-local PTYs; these sessions are not attachable to the desktop and terminate on MCP exit. Without that opt-in use `ssh_exec` or start the desktop host. Short-lived exec and file tasks remain independent and are tracked in the GUI while a desktop host is available. The list excludes command text and credentials.

When `session_list` reports `source=mcp-headless`, use `ssh_pty_read`, `ssh_pty_write` and `ssh_pty_close` in the same client. Desktop screen and key tools require a managed desktop session.

Remote `cp -a` and `mv` keep data on the remote host. The synchronous SCP transfers `sftp_get` and `sftp_put` have a maximum timeout of 120 seconds. In [FlpyLink file tabs](#flpylink-file-tabs), single-file jobs time out after 120 seconds and directory tree jobs after 30 minutes.

### Verify an SSH session on the desktop

1. In **活动会话** (Ctrl+Shift+M in the connection manager), select **全部** and clear the search box. **AI 创建** identifies who opened a tab. **AI 活动** filters for current or recent activity, so an idle AI terminal can disappear from that filter.
2. Match the SSH `id` in `session_list` to the `tab_id` in `tab_list`. Check `running` and `visible`. A hidden session can still be running. Pass the same ID as `session_id` to `session_view` to check the login result on the terminal screen.
3. If someone wants to inspect the connection, leave the tab open for the agreed check. After they choose **断开** and confirm, refresh both lists to verify that the ID is gone. The dialog shows live tabs and tasks and keeps no connection history.

### Find a saved profile

Calling `profile_list` without arguments returns the full array of names, groups
and protocols. Both filters are optional and ignore case. Each word in
`query` must match part of one of those three fields. Words can match
different fields. The `protocol` filter requires an exact match, so `FTP`
excludes `SFTP`. Neither filter searches hostnames, usernames or credentials.

For example, this call finds SSH profiles containing both “prod” and “east”.

```json
{
  "name": "profile_list",
  "arguments": {"query": "prod east", "protocol": "SSH"}
}
```

### Open a saved connection

Check `tab_list` and, for SSH, `session_list` first. Reuse an existing connection
when possible. With authorization, call `session_open` with the exact, unique
name from `profile_list` or the absolute path of a `.remmina` file discovered
by the desktop host. The saved profile determines the protocol. Never include
credentials in the call.

```json
{
  "name": "session_open",
  "arguments": {"profile": "prod east"}
}
```

Check `state` in `structuredContent`. An accepted request can still be waiting for a decision.

| State | Next step |
| --- | --- |
| `starting` | The desktop opened a tab. Verify login separately. |
| `existing` | The desktop selected a matching file tab. Check its current grant. |
| `awaiting_confirmation` | Ask the user to review the request in FlpyLink. Poll `session_open_status` with the returned `request_id` every few seconds. |

FlpyLink tries the saved connection first. If it cannot read a required saved
password (`credential_unavailable`) or the configured SFTP private key
(`private_key_unavailable`), it shows **AI 连接请求**. Review the protocol,
server, profile name, group, labels, file path and access scope. Choose
**连接** within two minutes to start the normal desktop login, or **拒绝**
to decline. Complete any login prompts locally. Never send a password to the agent.

While waiting, use this read-only call. It cannot approve or open a connection.

```json
{
  "name": "session_open_status",
  "arguments": {"request_id": "<request ID>"}
}
```

Stop polling when a `tab_id` or an error arrives. Do not retry a declined or
expired request automatically. For example, an SSH tab opened directly with
saved credentials returns the following JSON in both `structuredContent` and the text response.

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

Match the `tab_id` in `tab_list`. New tabs opened after local confirmation
have `origin=gui` and `user_confirmed=true`. These SSH terminals start with
shared input. See `session_view` for their visible screen.

| Saved protocol | What opens and how to continue |
| --- | --- |
| SSH | A new terminal. Only SSH returns `session_id` (equal to `tab_id`) and `input_owner`. Verify login with `session_view` before sending input. Respect human takeover. |
| FTP or SFTP | A file browser. FlpyLink reuses a matching tab for the same profile and preserves its ID, source (`gui` or `mcp`), grants and revocations. The response then has `reused=true` and `state=existing`. New tabs follow the current per-tab or global policy. Check [readiness and access](#flpylink-file-tabs) before using `file_*`. |
| RDP or VNC | A new remote desktop for the user. MCP cannot inspect the screen or control the keyboard or mouse. |

Use `ssh_pty_start` for a background SSH shell, including with an SFTP profile.
`session_open` always requires a desktop host, even with `REMMINA_QT_HEADLESS_PTY=1`.
Each host allows eight MCP-requested tabs across all protocols, including
locally confirmed tabs and background SSH sessions. Reuse consumes no additional slot.
Close unused SSH sessions with `session_close` when authorized. Other tabs
are closed in the GUI.

Confirmation is available during the initial credential checks. If login fails
after a tab opens, check the desktop and update the profile as needed. For
password-protected VNC, save the password in the profile editor.

For a saved SFTP profile with an explicit key, the desktop can reuse that
key after a manual or MCP-managed SSH terminal has unlocked it in the same
FlpyLink process. To use SFTP unattended after a restart, open the file tab
manually once and choose to remember the passphrase for that key. The original
SSH-only wallet entry may lack a key binding. Independent `sftp_*` calls use
their own SSH or SCP process and do not inherit the desktop’s private agent.

SSH tabs opened through MCP start with the performance, process and port
forwarding panels collapsed. Saved forwarding rules never start automatically
for these tabs, even after local confirmation. A user can open the panel and
start a rule from the desktop.

If opening fails, check `structuredContent.reason_code`.

| Code | Next step |
| --- | --- |
| `invalid_profile`, `profile_not_found`, `ambiguous_profile` | Check the exact name in `profile_list`. Use the saved file's absolute path to distinguish duplicates. |
| `invalid_endpoint`, `ssh_unavailable` | Check the saved server, port and proxy or the local SSH executable. |
| `confirmation_busy` | Finish the other pending decision in FlpyLink. |
| `connection_declined`, `confirmation_expired` | Stop. The user declined or the two-minute window closed. |
| `profile_changed` | Review the profile and file access setting again. The earlier request no longer applies. |
| `invalid_request_id`, `request_not_found` | Check the original ID and `tab_list`. The desktop may have restarted or dropped an old result. |
| `unsupported_protocol`, `unsupported_tunnel`, `unsupported_gateway` | Check native support in this build. SPICE, Remmina SSH tunnels and RD Gateway are unsupported. FlpyLink refuses to bypass a required route. |
| `session_limit` | Reuse an existing session or close unused tabs. |
| `desktop_unavailable`, `session_open_unavailable` | Check the desktop user and D-Bus session. Reopen FlpyLink with the matching GUI and MCP helper. |
| `desktop_unreachable`, `session_open_failed` | Check `tab_list` before retrying. The desktop may have opened a tab before the reply timed out. |

For **independent SSH and SCP operations**, `desktop_bus_unavailable` means
the MCP process cannot reach the Linux user bus. Reconnect in the user's
desktop session. For `credential_helper_unavailable`, repair the FlpyLink
installation. For `credential_unavailable`, check the wallet and profile.
If desktop login is needed, use `session_open` and continue in the approved
tab. An independent operation is never replayed on approval.

### Correct a rejected call

FlpyLink checks the arguments published by `tools/list` before dispatch.
If a client misspells `preview`, the transfer never starts. Check
`isError` and `structuredContent.reason_code`. Use `tools/list` for
`unknown_tool`, compare keys for `unexpected_argument`, and check the
named field for codes such as `invalid_preview` or `invalid_timeout_ms`.
The validation message includes the expected fields or type and omits the
submitted values. Keep `preview` and `overwrite` as JSON booleans.

## Security and limits

- Passwords and private-key passphrases are never parameters or results of MCP tools. Saved credentials stay in KWallet / Secret Service, accessed through the private askpass helper (`flpylink-askpass` on Arch, `remmina-qt-askpass` in source builds and Debian packages).
- Standalone SSH, SCP and background PTY tools stop if a required password is unavailable. Only the local user can start an interactive login from a pending `session_open` request.
- Standalone commands use a default 30-second deadline (configurable up to 120 seconds) and cap output at **256 KiB**. Managed MCP-origin terminals retain up to **128 KiB** of output, with independent per-client read cursors and an overflow flag. GUI-origin sessions expose only their visible screen. The native terminal does not expose an exit status, so managed PTY reads report -1 for unknown. Headless PTYs retain their per-client cap.
- `ssh_exec`, `session_send/key`, PTY write and SFTP mutating tools can affect real systems. Register the server only with trusted AI clients and authorize potentially destructive actions.
- GUI sessions require the same per-user D-Bus context; no password recovery, external listener or privileged authentication channel is provided.
- MCP tool `sftp_cat` and `ssh_exec` may legitimately return *remote file/command content*; agents should not request sensitive remote data without authorization.

## Development tests

```sh
cmake --build <build-directory> --target remmina-qt remmina-qt-mcp
ctest --test-dir <build-directory> --output-on-failure -R 'remmina-mcp'
```

Hermetic tests use fake SSH/SCP executables, exercise authentication failure, timeouts, output limits, remote quoting and PTY lifecycle. The shared-session integration test uses an isolated D-Bus and offscreen Qt environment and verifies that independent MCP processes see, read, operate and close the same GUI-owned terminal. Actual external SSH servers require additional integration tests.

## FlpyLink file tabs

Prefer these tools to the legacy profile-based shell/SCP tools when someone
already has a GUI FTP/SFTP tab open. Follow [the one-step approval](#approving-live-ftpsftp-transfers)
in that exact tab. With global access off, opening a tab, discovering profiles or logging in does not grant AI access. Local grants are canonical, reject symbolic-link
traversal, and clear with remote revocation or tab close.
File jobs use the same Qt/KIO transport and tab authentication as the GUI, including the FTP control-channel listing fallback, without shell access, mouse control, credentials in arguments, or
an externally listening API. KIO can reuse or open a worker connection as
needed; this is not a promise of reusing the TCP socket.

The file pane shows the latest recursive batch separately from the manual
queue: preview mode, current phase, completed writes, in-flight files,
skips and errors. The progress card observes in-memory job counters. It does
not add MCP calls, directory listings or file names to the UI. **Stop** cancels
that batch without changing the grant or reverting completed writes. Changing
or revoking the scope clears the card.

1. `tab_list`: Discover tabs in the same window and tab order as the GUI.
   For a tab with `origin=mcp` or `user_confirmed=true`, wait for
   `file_session_ready=true` after the first successful directory listing.
   This also applies with global access enabled. If `file_session_not_ready`
   persists, inspect the file tab in FlpyLink for a listing or login error.
   Tabs opened independently by the user omit `file_session_ready`.
   Every file operation requires `file_agent_allowed` on the selected `tab_id`.
   Transfers also require `file_agent_local_allowed`. The `file_agent_global` flag identifies an automatic grant. The approved directories, when present, are
   `file_agent_remote_root` and `file_agent_local_root`. They belong to that
   tab and do not follow later navigation. An empty tab list with
   `structuredContent.reason_code = desktop_unavailable` means the bridge
   cannot see the running GUI in this desktop session, not that a grant is off.
   If a tool is missing, compare the live `tools/list` and ensure the running
   GUI and MCP helper are from the same release before changing any grants.
   On `invalid_remote_path` or `invalid_local_path`, check the path syntax and
   scope against the selected tab’s roots first. A bad path is not a request
   for another grant. `file_access_off` and `local_access_off` mean the
   corresponding permission is missing.
2. `file_list` / `file_stat`: Read structured directory entries and metadata.
   Specify `remote_path` relative to the approved directory (`.` for the
   directory itself). Optional `page_size` is an integer from 1 to 250 (default
   250). Poll `file_status` until completed for the first page. While `has_more`,
   call `file_list_page` with the **same tab_id and job_id** and set `offset` to
   the previous `next_offset`. Pages are immediate, stable for this job and
   do not issue another remote read. The snapshot is listing order, not a
   transaction: start a new list to see later changes. The tab retains at most
   four multi-page snapshots, subject to job eviction and scope revocation.
   Restart on `listing_expired`. Each snapshot stores up to 8,192 rows and
   2 MiB of metadata; names over 400 UTF-16 units are not retained.
   `total_entries` counts observations; `omitted_entries` counts entries not
   retained. If the latter is nonzero, even the last page is incomplete.
   `truncated` indicates more pages or omitted entries. Never infer absence
   from an incomplete list. Use `file_stat` for known paths.
3. `file_mkdir`: Create a directory (parent must exist).
   `file_upload` / `file_download`: Transfer one file, with an explicit
   absolute local path and a remote path relative to the approved directory.
   Run with `preview: true` and inspect the resolved path and destination
   existence before applying changes. Existing files are never replaced
   unless `overwrite: true` is requested explicitly. Re-check the job result;
   preview is not a lock or a guarantee against concurrent remote writes.
4. `file_status` / `file_cancel`: Use the same `tab_id` and `job_id`.
   Every actual start returns quickly; poll until `completed`, `partial`,
   `failed`, `timed_out` or `cancelled`. Single-file jobs are bounded by
   four active jobs per tab and 120 seconds each; a tree job owns those
   transfer slots for up to 30 minutes. Jobs light the tab's AI indicator while they are active.

No remote absolute paths, parent traversal, redirected tab credentials, or
pre-existing symbolic-link traversal are accepted by these tools. Server-side
concurrent changes are not a security sandbox; use a jailed SFTP/FTP account
when the remote OS must enforce filesystem restrictions independently.
The old `sftp_*` remain for compatibility, but are not attached to GUI tabs.
Do not switch to those tools after a GUI grant denial; check the selected tab
and ask the user to confirm the intended scope instead.

### Deploy a directory with one batch job

Select the FTP/SFTP tab with `tab_list`. In its desktop window, use
**文件 → 允许 AI 传输文件…** to approve the exact local and remote directories.
This permission is per tab; it does not authorize any other connection.

```json
{
  "name": "file_upload_tree",
  "arguments": {
    "tab_id": "<tab ID from tab_list>",
    "local_path": "/home/me/project/dist",
    "remote_path": "public",
    "preview": true
  }
}
```

The example maps the **contents** of `dist` into `public` under the approved
remote directory. Use `remote_path: "."` (the default) to deploy directly in the
authorized remote directory. After checking the preview, submit the same
call without `preview`. Both calls return a `job_id`. Poll
`file_status { "tab_id": "...", "job_id": "..." }` every few seconds for the
whole batch; use `file_cancel` with the same two IDs to stop it. Do not start
one MCP operation per file.

- The client scans and validates the local tree, compares each existing
  target directory at most once, creates missing directories (including
  empty subdirectories), then transfers up to four files concurrently.
  Other file operations in that tab can start again after the job ends.
- The result shows phase, planned/completed files and folders, aggregate
  bytes, number of directory listings and bounded path/reason samples.
  For both tree directions, a preview includes `local_path` and the resolved
  `resolved_remote_path` (path only, no connection details). Keep using the
  original relative `remote_path` for the actual call. Check
  `files_skipped_existing` and `errors_total`; `partial` is not full success.
  Preview performs no writes; a preview followed by a real upload is two
  independent snapshots, not a reservation or an atomic transaction.
- Hidden static files are included. Symbolic links are never intentionally
  followed; local links are rejected during planning, existing remote links
  or wrong types are not overwritten. Use a jailed server account where
  the server must enforce scope against concurrent changes.
- Existing regular files stay unchanged unless `overwrite: true` is
  explicitly authorized. Remote files absent from the source are not
  deleted. `partial` means the request was not fully applied (including
  skipped existing files); `failed`, `cancelled` and `timed_out` are never
  reported as success. Completed writes are not rolled back; inspect the
  counts and destination before resuming.
- One active tree per tab, at most 30,000 source entries, 512 GiB of source
  data and 30 minutes per job. Closing the tab or revoking the permission
  stops work and removes the active AI badge.


### Download a directory with one batch job

`file_download_tree` uses the same tab and permission as uploads. It reads
the contents of a relative remote directory (`.` defaults to the approved
root) into an absolute directory inside the approved local scope, creating
missing directories and preserving empty and hidden entries. For example:

```json
{
  "name": "file_download_tree",
  "arguments": {
    "tab_id": "<tab ID from tab_list>",
    "remote_path": "public",
    "local_path": "/home/me/downloads/public-backup",
    "preview": true
  }
}
```

Check the preview, then submit without `preview`. Use one `file_status`
call every few seconds with the returned `job_id`, or `file_cancel` to stop.
The job scans directory entries directly, including directories with more
than 250 entries; there is no need to paginate through `file_list`.

Local files are published only after their transfer completes; the
application creates private temporary files beside the targets and removes
them on completion, failure or cancellation. Existing files are left alone
unless `overwrite: true` is set, and extras are never removed. Non-regular
files, symbolic links and targets outside the authorized roots are rejected.
A preview does not lock a changing server; use a jailed FTP/SFTP account
when the server itself must enforce boundaries. Completed files may remain
after a partial failure or cancellation. Review the counts and per-path error
samples rather than treating `partial` as a full copy. The same 30,000-entry,
512 GiB, four-transfer and 30-minute bounds apply.
