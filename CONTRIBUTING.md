# Contributing to FlpyLink

[Documentation](docs/README.md) / Contributing

FlpyLink develops the Qt 6 desktop client and its local MCP server in [`qt/`](qt/README.md).
Send changes to [flpyuk/flpylink](https://github.com/flpyuk/flpylink) on GitHub.

[Report a bug](CONTACT.md) · [Build the client](qt/README.md#build) · [Run the checks](ci/README.md) · [Explore the roadmap](docs/ROADMAP.md)

## Start a change

1. **Find the code.** Use the [source map](qt/README.md#source-map) to locate the feature. For a change that spans sessions, profiles or processes, read the [architecture guide](docs/ARCHITECTURE.md).
2. **Create a focused branch** from the latest `main` in your fork. For a bug fix, capture the failing case with a synthetic profile, local fixture or regression test.
3. **Build and test** from the repository root using the [Qt build instructions](qt/README.md#build). The release targets are Debian 13 and Arch Linux. For desktop issues, mention whether you used Wayland or X11.

## Design constraints

| Area | What to preserve |
| --- | --- |
| Profiles | Keep unknown `.remmina` keys, `group=` and `labels=` intact. Preserve atomic saves and the existing `.bak` backup. Document how to reverse any migration. |
| Credentials | Use the desktop wallet and askpass helper. Keep passwords and passphrases out of profiles, command lines, logs, URLs and test output. Copy secrets within the wallet when duplicating a profile. |
| Session UI | Host native pages in `SessionWindow`. Keep blocking protocol work off the GUI thread and handle widget updates on it. |
| Remote files | Use asynchronous KIO jobs without SSHFS. Keep same-server operations remote when possible. Ask before falling back to a copy through the client. |
| Automation | Extend `flpylink mcp` over local stdio. Keep tool schemas, runtime guidance, tests and [MCP documentation](docs/MCP.md) in sync. Unattended requests must never prompt for credentials. |

Read the [security model](docs/SECURITY.md) before changing authentication, profile storage, file access or URL handling.

## Prepare a pull request

- [ ] Explain the user-visible change, how to reproduce it and how to verify the result.
- [ ] Run the [relevant tests](qt/README.md#tests), the regression suite and `git diff --check`. List the commands, results and any checks you could not run.
- [ ] Use synthetic data for screenshots. For layout fixes, include the window size, display scale and font if they affect the result.
- [ ] Update the affected guides and document new profile fields, protocol behavior or credential paths.
- [ ] Keep commits focused and leave generated build files and packages out of the diff.

Open a pull request against [`flpyuk/flpylink:main`](https://github.com/flpyuk/flpylink/pulls).
The [Linux workflow](ci/README.md#linux-workflow) checks both distribution packages on pull requests.

## Upstream attribution

FlpyLink is an independent fork of [Remmina](https://gitlab.com/Remmina/Remmina).
Keep inherited copyright notices, [author credits](AUTHORS) and [license terms](COPYING) intact.
If a fix also applies to the upstream GTK client, consider sending the corresponding change upstream.
