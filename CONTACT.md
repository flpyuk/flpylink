# Support and feedback

[Documentation](docs/README.md) / Support

Use [FlpyLink issues](https://github.com/flpyuk/flpylink/issues) for the Qt client, its Linux packages and the MCP integration. Search for the error message or feature name before opening a new issue.

> [!IMPORTANT]
> For a suspected security vulnerability, follow the [private reporting guidance](docs/SECURITY.md#reporting-security-issues). Keep credentials, private keys, customer data and sensitive reproduction steps out of public reports.

## Find help

| Topic | Start here |
| --- | --- |
| Installing, upgrading or moving from Remmina | [Installation and migration](docs/INSTALL.md) |
| Connecting an AI client or finding a desktop session | [MCP setup and troubleshooting](docs/MCP.md) |
| Uploads, downloads and interrupted transfers | [SFTP and FTP transfers](docs/SFTP_TRANSFERS.md) |
| Supported protocols and planned features | [Roadmap](docs/ROADMAP.md) |
| Building the client or submitting a fix | [Contributing](CONTRIBUTING.md) |

## Report a bug

Copy the relevant lines into a [new issue](https://github.com/flpyuk/flpylink/issues/new).
A small example using a test profile is often enough.

```text
FlpyLink version or source commit
Distribution and package source
Desktop, Wayland or X11, display scale
Protocol and sign-in method
Steps to reproduce
Expected behavior
Observed behavior and redacted error message
```

Run `flpylink --version` to check the installed version. For an MCP issue, include the client name, tool name and any `reason_code`. For a layout issue, include a screenshot using synthetic data.

Before posting, check terminal output, screenshots and file paths for identifying details. Use placeholders such as `demo@example.org`. Keep raw profiles, wallet exports and session transcripts private.

## Suggest a feature

Describe the task you want to complete, where the current workflow gets in the way and what a successful result would look like. Include the protocol and whether you work through the desktop, MCP or both.

FlpyLink and [upstream Remmina](https://gitlab.com/Remmina/Remmina) have separate maintainers. Report FlpyLink behavior in this project's GitHub issues, even when using a profile originally created in Remmina.
