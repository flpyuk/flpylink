# FlpyLink documentation

[Project home](../README.md) · [中文首页](../README.zh-CN.md) · [中文使用指南](WORKSPACE.zh-CN.md) · [Download v0.22.0](https://github.com/flpyuk/flpylink/releases/tag/v0.22.0)

## Start here

| I want to… | Start with |
| --- | --- |
| Install FlpyLink or bring my Remmina profiles | [Linux packages](INSTALL.md) · [Migration](INSTALL.md#migrating-from-remminaqt) · [Backups](INSTALL.md#user-data) |
| Connect to a server and see its workload | [Desktop walkthrough](WORKSPACE.md) · [SSH panels](WORKSPACE.md#ssh-panels) |
| Reach a service through SSH | [Port forwarding](WORKSPACE.md#port-forwarding) · [Proxy settings](WORKSPACE.md#connection-routes) |
| Edit a site and review the upload | [Remote editing](WORKSPACE.md#files-and-drafts) · [Folder uploads](SFTP_TRANSFERS.md#upload-a-folder) |
| Let an agent use a session | [MCP setup](MCP.md#connecting-an-ai-client) · [File grants](MCP.md#approving-live-ftpsftp-transfers) · [Tool index](MCP.md#available-tools) |

## Troubleshooting

- **An upgrade still shows the old interface.** [Restart the desktop host](INSTALL.md#upgrade) and reconnect the MCP client.
- **SFTP requests a key passphrase after a restart.** Check [which credential the file tab can reuse](SECURITY.md#sftp).
- **An agent opened a session but I cannot see it.** [Check the session ID and activity filter](MCP.md#verify-an-ssh-session-on-the-desktop).
- **An upload stopped or a download was interrupted.** Check [folder review rules](SFTP_TRANSFERS.md#upload-a-folder) or [resume a parallel download](SFTP_TRANSFERS.md#resume-an-interrupted-download).
- **A connection request failed.** Look up the [MCP reason code](MCP.md#troubleshooting) or [report a bug](../CONTACT.md#report-a-bug).

## Build and maintain

| Area | References |
| --- | --- |
| Qt client | [Build and run](../qt/README.md) · [Source map](../qt/README.md#source-map) · [Architecture](ARCHITECTURE.md) |
| Testing | [Qt tests](../qt/README.md#tests) · [Local test servers](../dev/test-servers/README.md) · [CI checks](../ci/README.md) |
| Packaging | [Linux release policy](RELEASES.md) · [Arch](../Arch-Packaging.md) · [Ubuntu status](../Ubuntu-Packaging.md) · [Internal macOS candidate](MACOS.md) |
| Project | [Changelog](../CHANGELOG.md) · [Roadmap](ROADMAP.md) · [Completed work](TODO.md) · [Contributing](../CONTRIBUTING.md) |

See the [security model](SECURITY.md) for credential storage, SSH agent lifetime and remote file access. [Report sensitive issues privately](SECURITY.md#reporting-security-issues).
